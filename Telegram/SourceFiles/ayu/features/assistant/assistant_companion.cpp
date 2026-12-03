// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/assistant/assistant_companion.h"

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalSocket>

#if defined Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <bsm/libbsm.h>
#include <sys/socket.h>
#include <sys/un.h>
#endif

namespace Ayu::Assistant {
namespace {

constexpr auto kMaxResponseBytes = 64 * 1024;

struct RequestState {
	QByteArray response;
	bool finished = false;
};

[[nodiscard]] QString DefaultSocketPathUnchecked() {
#if defined Q_OS_MACOS
	const auto home = QDir::homePath();
	const auto candidates = QStringList{
		home + u"/Library/Application Support/AgentHarness/agent.sock"_q,
		home + u"/Library/Group Containers/6N38VWS5BX.ru.keepcoder.Telegram/agent-harness.sock"_q,
	};
	for (const auto &path : candidates) {
		if (QFileInfo::exists(path)) {
			return path;
		}
	}
#endif
	return QString();
}

[[nodiscard]] CompanionStatus ParseCompanionStatusResponseImpl(
		const QByteArray &response) {
	const auto separator = response.indexOf("\r\n\r\n");
	if (separator < 0) {
		return { .error = u"The companion returned a malformed response."_q };
	}
	const auto head = response.left(separator);
	const auto firstLine = head.split('\r').first();
	const auto parts = firstLine.split(' ');
	if (parts.size() < 2) {
		return { .error = u"The companion returned a malformed status line."_q };
	}
	const auto statusCode = parts[1].toInt();
	if (statusCode != 200) {
		return { .error = u"The companion refused the read-only status request with HTTP "_q
			+ QString::number(statusCode)
			+ u"."_q };
	}
	const auto body = response.mid(separator + 4);
	if (body.size() > kMaxResponseBytes) {
		return { .error = u"The companion status response is too large."_q };
	}
	const auto document = QJsonDocument::fromJson(body);
	if (!document.isObject()) {
		return { .error = u"The companion returned malformed status JSON."_q };
	}
	const auto object = document.object();
	auto plugins = QStringList();
	for (const auto value : object.value(u"plugins"_q).toArray()) {
		const auto plugin = value.toString();
		if (!plugin.isEmpty()) {
			plugins.push_back(plugin);
		}
	}
	auto result = CompanionStatus{
		.available = true,
		.ready = object.value(u"ready"_q).toBool(),
		.paired = object.value(u"paired"_q).toBool()
			&& object.value(u"pairing"_q).toString() != u"unverified"_q,
		.pairingRequested = object.value(u"pairingRequested"_q).toBool(),
		.voice = object.value(u"voice"_q).toBool(),
		.phase = object.value(u"phase"_q).toString(),
		.detail = object.value(u"detail"_q).toString(),
		.providerTitle = object.value(u"providerTitle"_q).toString(),
		.model = object.value(u"model"_q).toString(),
		.plugins = plugins,
	};
	if (result.phase.isEmpty()) {
		result.phase = result.ready ? u"ready"_q : u"unknown"_q;
	}
	return result;
}

[[nodiscard]] QByteArray StatusRequestBytes() {
	return QByteArray(
		"GET /v1/status HTTP/1.1\r\n"
		"Host: agent-harness\r\n"
		"Connection: close\r\n"
		"Content-Type: application/json\r\n"
		"Content-Length: 0\r\n"
		"\r\n");
}

} // namespace

QString DefaultCompanionSocketPath() {
	return DefaultSocketPathUnchecked();
}

CompanionStatus ParseCompanionStatusResponse(const QByteArray &response) {
	return ParseCompanionStatusResponseImpl(response);
}

bool CompanionPeerVerified(qintptr socketDescriptor) {
#if defined Q_OS_MACOS
	if (socketDescriptor < 0) {
		return false;
	}
	auto token = audit_token_t();
	auto length = socklen_t(sizeof(token));
	if (getsockopt(
		int(socketDescriptor),
		SOL_LOCAL,
		LOCAL_PEERTOKEN,
		&token,
		&length) != 0 || length != sizeof(token)) {
		return false;
	}
	const auto audit = CFDataCreate(
		nullptr,
		reinterpret_cast<const UInt8*>(&token),
		sizeof(token));
	if (!audit) {
		return false;
	}
	const void *keys[] = { kSecGuestAttributeAudit };
	const void *values[] = { audit };
	const auto attributes = CFDictionaryCreate(
		nullptr,
		keys,
		values,
		1,
		&kCFTypeDictionaryKeyCallBacks,
		&kCFTypeDictionaryValueCallBacks);
	CFRelease(audit);
	if (!attributes) {
		return false;
	}
	auto code = SecCodeRef();
	const auto copied = SecCodeCopyGuestWithAttributes(
		nullptr,
		attributes,
		kSecCSDefaultFlags,
		&code);
	CFRelease(attributes);
	if (copied != errSecSuccess || !code) {
		return false;
	}
	const auto requirementText = CFSTR(
		"anchor apple generic and identifier \"org.telegram.agent-harness\" and certificate leaf[subject.OU] = \"6N38VWS5BX\"");
	auto requirement = SecRequirementRef();
	const auto created = SecRequirementCreateWithString(
		requirementText,
		kSecCSDefaultFlags,
		&requirement);
	auto valid = false;
	if (created == errSecSuccess && requirement) {
		valid = SecCodeCheckValidity(
			code,
			kSecCSDefaultFlags,
			requirement) == errSecSuccess;
		CFRelease(requirement);
	}
	CFRelease(code);
	return valid;
#else
	return false;
#endif
}

void FetchCompanionStatus(
		const QString &socketPath,
		std::function<void(CompanionStatus)> done,
		int timeoutMs) {
	if (socketPath.isEmpty()) {
		done({ .error = u"The Dictator companion socket was not found."_q });
		return;
	}
	const auto socket = new QLocalSocket();
	const auto state = std::make_shared<RequestState>();
	const auto finish = [=](CompanionStatus result) {
		if (state->finished) {
			return;
		}
		state->finished = true;
		socket->abort();
		done(std::move(result));
		socket->deleteLater();
	};
	QObject::connect(
		socket,
		&QLocalSocket::connected,
		socket,
		[=] {
			if (!CompanionPeerVerified(socket->socketDescriptor())) {
				finish({ .error = u"The Dictator companion peer failed code-signing verification."_q });
				return;
			}
			socket->write(StatusRequestBytes());
		});
	QObject::connect(
		socket,
		&QLocalSocket::readyRead,
		socket,
		[=] {
			state->response += socket->readAll();
			if (state->response.size() > kMaxResponseBytes) {
				finish({ .error = u"The companion status response is too large."_q });
			}
		});
	QObject::connect(
		socket,
		&QLocalSocket::disconnected,
		socket,
		[=] {
			finish(ParseCompanionStatusResponse(state->response));
		});
	QObject::connect(
		socket,
		&QLocalSocket::errorOccurred,
		socket,
		[=](QLocalSocket::LocalSocketError) {
			if (!state->response.isEmpty()) {
				finish(ParseCompanionStatusResponse(state->response));
			} else {
				finish({ .error = u"The Dictator companion is unavailable."_q });
			}
		});
	QTimer::singleShot(timeoutMs, socket, [=] {
		finish({ .error = u"The Dictator companion status request timed out."_q });
	});
	socket->connectToServer(socketPath, QIODevice::ReadWrite);
}

} // namespace Ayu::Assistant
