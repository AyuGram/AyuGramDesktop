// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "tests/test_named_checks.hpp"

#include "ayu/features/assistant/assistant_companion.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>

using namespace Ayu::Assistant;

namespace {

struct ServerReply {
	QByteArray request;
};

[[nodiscard]] std::shared_ptr<ServerReply> ServeOne(
		QLocalServer &server,
		const QByteArray &payload,
		int status = 200) {
	auto result = std::make_shared<ServerReply>();
	QObject::connect(&server, &QLocalServer::newConnection, &server, [=, &server] {
		const auto socket = server.nextPendingConnection();
		QObject::connect(socket, &QLocalSocket::readyRead, socket, [=] {
			result->request += socket->readAll();
			if (!result->request.contains("\r\n\r\n")) {
				return;
			}
			auto response = QByteArray("HTTP/1.1 ")
				+ QByteArray::number(status)
				+ " status\r\nContent-Type: application/json\r\nContent-Length: "
				+ QByteArray::number(payload.size())
				+ "\r\nConnection: close\r\n\r\n"
				+ payload;
			socket->write(response);
			socket->flush();
			socket->disconnectFromServer();
		});
	});
	return result;
}

[[nodiscard]] bool WaitForStatus(
		CompanionStatus &status,
		const QString &path) {
	auto received = false;
	auto loop = QEventLoop();
	QTimer::singleShot(3000, &loop, &QEventLoop::quit);
	FetchCompanionStatus(path, [&](CompanionStatus result) {
		received = true;
		status = std::move(result);
		loop.quit();
	});
	loop.exec();
	return received;
}

[[nodiscard]] QString UnsignedCompanionPeerFailsClosedBeforeRequest() {
	auto directory = QTemporaryDir();
	if (!directory.isValid()) {
		return u"temporary socket directory unavailable"_q;
	}
	const auto path = directory.filePath(u"agent.sock"_q);
	auto server = QLocalServer();
	if (!server.listen(path)) {
		return u"synthetic companion socket did not start"_q;
	}
	const auto served = ServeOne(
		server,
		R"({"phase":"ready","ready":true,"paired":false,"pairing":"unpaired","providerTitle":"Synthetic Provider","model":"synthetic-model","voice":true,"plugins":["telegram"]})");
	auto status = CompanionStatus();
	if (!WaitForStatus(status, path)) {
		return u"companion status timed out"_q;
	}
	if (status.available
		|| !status.error.contains(u"code-signing verification"_q)
		|| !served->request.isEmpty()) {
		return u"unsigned companion peer was not rejected before status access: "_q
			+ status.error;
	}
	return {};
}

[[nodiscard]] QString CompanionStatusRefusalIsVisible() {
	auto directory = QTemporaryDir();
	const auto path = directory.filePath(u"agent.sock"_q);
	auto server = QLocalServer();
	if (!server.listen(path)) {
		return u"synthetic companion socket did not start"_q;
	}
	const auto served = ServeOne(server, R"({"error":"forbidden"})", 403);
	auto status = CompanionStatus();
	if (!WaitForStatus(status, path)) {
		return u"companion refusal timed out"_q;
	}
	if (status.available
		|| !status.error.contains(u"code-signing verification"_q)
		|| !served->request.isEmpty()) {
		return u"unsigned refusal peer was not rejected before status access: "_q + status.error;
	}
	return {};
}

[[nodiscard]] QString InvalidCompanionDescriptorFailsClosed() {
	return CompanionPeerVerified(-1)
		? u"invalid companion descriptor was accepted"_q
		: QString();
}

[[nodiscard]] QString MissingCompanionIsUnavailableNotCompatible() {
	auto directory = QTemporaryDir();
	auto status = CompanionStatus();
	if (!WaitForStatus(status, directory.filePath(u"missing.sock"_q))) {
		return u"missing companion did not finish"_q;
	}
	if (status.available || status.error.isEmpty()) {
		return u"missing companion was misrepresented as compatible"_q;
	}
	return {};
}


[[nodiscard]] QByteArray HttpResponse(
		int status,
		const QByteArray &payload) {
	return QByteArray("HTTP/1.1 ")
		+ QByteArray::number(status)
		+ " status\r\nContent-Type: application/json\r\nContent-Length: "
		+ QByteArray::number(payload.size())
		+ "\r\nConnection: close\r\n\r\n"
		+ payload;
}

[[nodiscard]] QString PositiveCompanionStatusParsesAuthenticatedShape() {
	const auto status = ParseCompanionStatusResponse(HttpResponse(
		200,
		R"({"phase":"ready","ready":true,"paired":true,"pairing":"verified","pairingRequested":false,"providerTitle":"Synthetic Provider","model":"synthetic-model","voice":true,"detail":"synthetic detail","plugins":["telegram","assistant"]})"));
	if (!status.available
		|| !status.ready
		|| !status.paired
		|| status.pairingRequested
		|| !status.voice
		|| !status.error.isEmpty()) {
		return u"positive authenticated status shape was not accepted"_q;
	}
	if (status.phase != u"ready"_q
		|| status.detail != u"synthetic detail"_q
		|| status.providerTitle != u"Synthetic Provider"_q
		|| status.model != u"synthetic-model"_q
		|| status.plugins != QStringList{ u"telegram"_q, u"assistant"_q }) {
		return u"positive status fields were not preserved exactly"_q;
	}
	return {};
}

[[nodiscard]] QString CompanionRefusalStatusParsesAsError() {
	const auto status = ParseCompanionStatusResponse(
		HttpResponse(403, R"({"error":"forbidden"})"));
	return !status.available && status.error.contains(u"HTTP 403"_q)
		? QString()
		: u"authenticated refusal status was not a visible error"_q;
}

[[nodiscard]] QString MalformedCompanionStatusParsesAsError() {
	const auto malformedJson = ParseCompanionStatusResponse(
		HttpResponse(200, "not json"));
	const auto malformedHttp = ParseCompanionStatusResponse("not http");
	if (!malformedJson.error.contains(u"malformed status JSON"_q)
		|| malformedJson.available) {
		return u"malformed status JSON was accepted"_q;
	}
	if (!malformedHttp.error.contains(u"malformed response"_q)
		|| malformedHttp.available) {
		return u"malformed HTTP response was accepted"_q;
	}
	return {};
}

[[nodiscard]] QString OversizeCompanionStatusParsesAsError() {
	auto payload = QByteArray(64 * 1024 + 1, 'x');
	const auto status = ParseCompanionStatusResponse(
		HttpResponse(200, payload));
	return !status.available && status.error.contains(u"too large"_q)
		? QString()
		: u"oversize status response was accepted"_q;
}

} // namespace

int main(int argc, char **argv) {
	auto application = QCoreApplication(argc, argv);
	using Test::NamedChecks::Check;
	return Test::NamedChecks::Run({
		{ "unsigned companion peer fails closed before request", &UnsignedCompanionPeerFailsClosedBeforeRequest },
		{ "companion status refusal is visible", &CompanionStatusRefusalIsVisible },
		{ "invalid companion descriptor fails closed", &InvalidCompanionDescriptorFailsClosed },
		{ "missing companion is unavailable not compatible", &MissingCompanionIsUnavailableNotCompatible },
		{ "positive companion status parses authenticated shape", &PositiveCompanionStatusParsesAuthenticatedShape },
		{ "companion refusal status parses as error", &CompanionRefusalStatusParsesAsError },
		{ "malformed companion status parses as error", &MalformedCompanionStatusParsesAsError },
		{ "oversize companion status parses as error", &OversizeCompanionStatusParsesAsError },
	});
}
