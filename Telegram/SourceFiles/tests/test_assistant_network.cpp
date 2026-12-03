// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "tests/test_named_checks.hpp"

#include "ayu/features/assistant/assistant_provider.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

using namespace Ayu::Assistant;

namespace {

[[nodiscard]] QString EndpointValidationRejectsUnsafeValues() {
	if (!AssistantEndpointValid(u"https://assistant.example.com/v1/complete"_q)) {
		return u"valid https endpoint rejected"_q;
	}
	if (!AssistantEndpointValid(u"http://127.0.0.1:8080/complete"_q)) {
		return u"localhost http endpoint rejected"_q;
	}
	if (AssistantEndpointValid(u"http://assistant.example.com/complete"_q)
		|| AssistantEndpointValid(u"file:///tmp/assistant"_q)
		|| AssistantEndpointValid(u"javascript:alert(1)"_q)
		|| AssistantEndpointValid(u"https://user:secret@example.com/complete"_q)
		|| AssistantEndpointValid(u"https://example.com/complete?token=secret"_q)) {
		return u"unsafe endpoint accepted"_q;
	}
	return {};
}

[[nodiscard]] QString HttpProviderRoundTripUsesDocumentedJson() {
	auto server = QTcpServer();
	if (!server.listen(QHostAddress::LocalHost, 0)) {
		return u"loopback test server did not start"_q;
	}
	auto requestBody = std::make_shared<QByteArray>();
	auto answered = std::make_shared<bool>(false);
	QObject::connect(&server, &QTcpServer::newConnection, &server, [=, &server] {
		const auto socket = server.nextPendingConnection();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [=] {
			if (*answered) {
				return;
			}
			requestBody->append(socket->readAll());
			const auto headerEnd = requestBody->indexOf("\r\n\r\n");
			if (headerEnd < 0) {
				return;
			}
			const auto lowered = requestBody->left(headerEnd).toLower();
			const auto lengthPosition = lowered.indexOf("content-length:");
			if (lengthPosition < 0) {
				return;
			}
			const auto length = lowered.mid(lengthPosition + 15)
				.split('\r')
				.first()
				.trimmed()
				.toInt();
			if (requestBody->size() < headerEnd + 4 + length) {
				return;
			}
			*answered = true;
			const auto payload = QByteArray(R"({"text":"endpoint answer","draft":"endpoint draft"})");
			auto response = QByteArray("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: ");
			response += QByteArray::number(payload.size());
			response += "\r\nConnection: close\r\n\r\n";
			response += payload;
			socket->write(response);
			socket->flush();
			socket->disconnectFromHost();
		});
	});
	auto provider = HttpAssistantProvider(
		u"http://127.0.0.1:"_q
		+ QString::number(server.serverPort())
		+ u"/v1/complete"_q);
	auto output = ModelOutput();
	auto received = false;
	auto loop = QEventLoop();
	QTimer::singleShot(3000, &loop, &QEventLoop::quit);
	provider.complete({
		.prompt = u"draft reply to alice"_q,
		.target = u"alice"_q,
		.chats = {{
			.accountId = 11,
			.peerId = 101,
			.title = u"Alice Example"_q,
			.username = u"alice"_q,
			.unreadCount = 2,
		}},
		.messages = {{
			.accountId = 11,
			.peerId = 101,
			.messageId = 501,
			.text = u"permitted context"_q,
		}},
		.writing = true,
	}, [&](ModelOutput result) {
		received = true;
		output = std::move(result);
		loop.quit();
	});
	loop.exec();
	if (!received) {
		return u"provider completion timed out"_q;
	}
	if (output.text != u"endpoint answer"_q
		|| output.draft != u"endpoint draft"_q
		|| !output.error.isEmpty()) {
		return u"provider response was not parsed exactly"_q;
	}
	if (!requestBody->contains("\"prompt\":\"draft reply to alice\"")
		|| !requestBody->contains("\"permitted context\"")
		|| !requestBody->contains("\"writing\":true")) {
		return u"provider request omitted documented fields"_q;
	}
	if (requestBody->contains("accountId")
		|| requestBody->contains("peerId")
		|| requestBody->contains("messageId")
		|| requestBody->contains("501")) {
		return u"provider request leaked internal identifiers"_q;
	}
	return {};
}

[[nodiscard]] QString HttpProviderFailureIsTerminalAndVisible() {
	auto provider = HttpAssistantProvider(u"http://example.com/complete"_q);
	auto output = ModelOutput();
	auto received = false;
	provider.complete({}, [&](ModelOutput result) {
		received = true;
		output = std::move(result);
	});
	if (!received
		|| output.error.isEmpty()
		|| output.error.contains(u"secret"_q)) {
		return u"invalid endpoint failure missing or unsafe"_q;
	}
	return {};
}

} // namespace

int main(int argc, char **argv) {
	auto application = QCoreApplication(argc, argv);
	using Test::NamedChecks::Check;
	return Test::NamedChecks::Run({
		{ "endpoint validation rejects unsafe values", &EndpointValidationRejectsUnsafeValues },
		{ "http provider round trip uses documented json", &HttpProviderRoundTripUsesDocumentedJson },
		{ "http provider failure is terminal and visible", &HttpProviderFailureIsTerminalAndVisible },
	});
}
