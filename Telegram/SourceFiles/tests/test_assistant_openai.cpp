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
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

using namespace Ayu::Assistant;

namespace {

class HttpServer final {
public:
	bool start() {
		if (!_server.listen(QHostAddress::LocalHost, 0)) {
			return false;
		}
		QObject::connect(&_server, &QTcpServer::newConnection, &_server, [=, this] {
			const auto socket = _server.nextPendingConnection();
			const auto buffer = std::make_shared<QByteArray>();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [=, this] {
				buffer->append(socket->readAll());
				const auto headerEnd = buffer->indexOf("\r\n\r\n");
				if (headerEnd < 0) {
					return;
				}
				const auto head = buffer->left(headerEnd).toLower();
				const auto lengthPosition = head.indexOf("content-length:");
				const auto length = lengthPosition < 0
					? 0
					: head.mid(lengthPosition + 15).split('\r').first().trimmed().toInt();
				if (buffer->size() < headerEnd + 4 + length) {
					return;
				}
				requests.push_back(*buffer);
				if (responses.empty() && holdWhenResponsesEmpty) {
					held.push_back(socket);
					return;
				}
				const auto response = responses.empty()
					? Response(200, QByteArray(R"({"choices":[{"message":{"content":"ok"}}]})"))
					: takeResponse();
				auto bytes = QByteArray("HTTP/1.1 ")
					+ QByteArray::number(response.status)
					+ " status\r\nContent-Type: application/json\r\nContent-Length: "
					+ QByteArray::number(response.body.size())
					+ "\r\n\r\n"
					+ response.body;
				socket->write(bytes);
				socket->flush();
				socket->waitForBytesWritten(1000);
				socket->disconnectFromHost();
			});
		});
		return true;
	}

	struct Response {
		int status = 200;
		QByteArray body;
	};

	void enqueue(int status, QByteArray body) {
		responses.push_back({ status, std::move(body) });
	}

	[[nodiscard]] Response takeResponse() {
		const auto result = responses.front();
		responses.erase(responses.begin());
		return result;
	}

	void respondHeld(int status, QByteArray body) {
		for (const auto &socket : held) {
			if (!socket) {
				continue;
			}
			auto bytes = QByteArray("HTTP/1.1 ")
				+ QByteArray::number(status)
				+ " status\r\nContent-Type: application/json\r\nContent-Length: "
				+ QByteArray::number(body.size())
				+ "\r\n\r\n"
				+ body;
			socket->write(bytes);
			socket->flush();
			socket->disconnectFromHost();
		}
		held.clear();
	}

	[[nodiscard]] QString baseUrl() const {
		return u"http://127.0.0.1:"_q + QString::number(_server.serverPort()) + u"/v1"_q;
	}

	std::vector<QByteArray> requests;
	bool holdWhenResponsesEmpty = false;

private:
	QTcpServer _server;
	std::vector<Response> responses;
	std::vector<QPointer<QTcpSocket>> held;
};

[[nodiscard]] ModelOutput Complete(
		OpenAiCompatibleProvider &provider,
		const ModelInput &input,
		int timeoutMs = 5000) {
	auto output = ModelOutput{ .error = u"completion timed out"_q };
	auto received = false;
	auto loop = QEventLoop();
	QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
	provider.complete(input, [&](ModelOutput result) {
		received = true;
		output = std::move(result);
		loop.quit();
	});
	loop.exec();
	return received ? output : ModelOutput{ .error = u"completion timed out"_q };
}

[[nodiscard]] std::pair<QStringList, QString> ListModels(
		OpenAiCompatibleProvider &provider,
		int timeoutMs = 5000) {
	auto models = QStringList();
	auto error = u"model list timed out"_q;
	auto received = false;
	auto loop = QEventLoop();
	QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
	provider.listModels([&](QStringList result, QString resultError) {
		received = true;
		models = std::move(result);
		error = std::move(resultError);
		loop.quit();
	});
	loop.exec();
	return { models, received ? error : u"model list timed out"_q };
}

[[nodiscard]] OpenAiProviderConfig LocalConfig(const QString &baseUrl) {
	return {
		.baseUrl = baseUrl,
		.model = u"gemma4:e4b"_q,
		.local = true,
	};
}

[[nodiscard]] QString OpenAiValidationAndCredentialPersistence() {
	if (!OpenAiConfigValid({
		.baseUrl = DefaultOllamaBaseUrl(),
		.model = u"gemma4:e4b"_q,
		.local = true,
	})) {
		return u"local ollama config without key rejected"_q;
	}
	if (!OpenAiConfigValid({
		.baseUrl = u"https://api.example.com/v1"_q,
		.model = u"model"_q,
		.apiKey = u"session-key"_q,
	})) {
		return u"https cloud config with session key rejected"_q;
	}
	if (OpenAiConfigValid({
		.baseUrl = u"https://api.example.com/v1"_q,
		.model = u"model"_q,
	}) || OpenAiConfigValid({
		.baseUrl = u"http://api.example.com/v1"_q,
		.model = u"model"_q,
		.apiKey = u"session-key"_q,
	}) || OpenAiConfigValid({
		.baseUrl = u"https://user:key@api.example.com/v1"_q,
		.model = u"model"_q,
		.apiKey = u"session-key"_q,
	}) || OpenAiConfigValid({
		.baseUrl = u"https://api.example.com/v1?key=x"_q,
		.model = u"model"_q,
		.apiKey = u"session-key"_q,
	})) {
		return u"unsafe or incomplete cloud config accepted"_q;
	}
	const auto original = OpenAiProviderConfig{
		.baseUrl = u"https://api.example.com/v1"_q,
		.model = u"model"_q,
		.apiKey = u"session-key"_q,
	};
	auto edited = original;
	edited.apiKey.clear();
	edited.model = u"replacement model"_q;
	if (WithSessionCredential(edited, original).apiKey != original.apiKey) {
		return u"editing the current provider lost its session key"_q;
	}
	edited.baseUrl = u"https://different.example.org/v1"_q;
	if (!WithSessionCredential(edited, original).apiKey.isEmpty()) {
		return u"changing provider reused the previous session key"_q;
	}
	edited.apiKey = u"replacement-key"_q;
	if (WithSessionCredential(edited, original).apiKey != edited.apiKey) {
		return u"explicit replacement credential was ignored"_q;
	}
	edited.local = true;
	if (!WithSessionCredential(edited, original).apiKey.isEmpty()) {
		return u"local model retained a cloud credential"_q;
	}
	const auto persisted = PersistedOpenAiConfig(original);
	if (!persisted.apiKey.isEmpty() || original.apiKey.isEmpty()) {
		return u"api key was not confined to transient memory"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiRoundTripUsesBoundedStandardJson() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	const auto body = QByteArray(R"({"choices":[{"message":{"role":"assistant","content":"useful synthetic answer"}}]})");
	server.enqueue(200, body);
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	auto input = ModelInput{
		.prompt = u"synthetic summarize permitted context"_q,
		.target = u"alice"_q,
	};
	for (auto i = 0; i < 25; ++i) {
		input.chats.push_back({
			.accountId = 11,
			.peerId = uint64(100 + i),
			.title = u"Alice "_q + QString::number(i),
			.username = u"alice"_q + QString::number(i),
			.unreadCount = i,
		});
	}
	for (auto i = 0; i < 12; ++i) {
		input.messages.push_back({
			.accountId = 11,
			.peerId = 101,
			.messageId = uint64(500 + i),
			.text = u"synthetic context "_q + QString::number(i),
		});
	}
	const auto output = Complete(provider, input);
	if (!output.error.isEmpty()
		|| output.text != u"useful synthetic answer"_q
		|| output.source != u"Ollama/gemma4:e4b"_q) {
		return u"standard completion was not parsed with source"_q;
	}
	if (server.requests.size() != 1) {
		return u"completion did not execute exactly one request"_q;
	}
	const auto raw = server.requests.front();
	if (raw.contains("accountId")
		|| raw.contains("peerId")
		|| raw.contains("messageId")
		|| raw.contains("Authorization")) {
		return u"request leaked internal identifiers or local credentials"_q;
	}
	const auto headerEnd = raw.indexOf("\r\n\r\n");
	const auto document = QJsonDocument::fromJson(raw.mid(headerEnd + 4));
	const auto object = document.object();
	if (object.value(u"model"_q).toString() != u"gemma4:e4b"_q
		|| object.value(u"stream"_q).toBool()
		|| object.value(u"max_tokens"_q).toInt() != 700) {
		return u"request does not use standard bounded chat completions"_q;
	}
	const auto messages = object.value(u"messages"_q).toArray();
	if (messages.size() != 2) {
		return u"request does not contain system and user messages"_q;
	}
	const auto content = messages[1].toObject().value(u"content"_q).toString();
	const auto marker = content.indexOf(u"Context JSON:\n"_q);
	if (marker < 0) {
		return u"request omitted structured context"_q;
	}
	const auto context = QJsonDocument::fromJson(
		content.mid(marker + 14).toUtf8()).object();
	if (context.value(u"messages"_q).toArray().size() != 8
		|| context.value(u"chats"_q).toArray().size() != 20) {
		return u"context bounds were not enforced before sending"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiWritingProducesDraftOnly() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.enqueue(200, QByteArray(R"({"choices":[{"message":{"content":"exact reviewed draft"}}]})"));
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	const auto output = Complete(provider, {
		.prompt = u"draft reply to alice"_q,
		.writing = true,
	});
	if (output.draft != u"exact reviewed draft"_q
		|| !output.error.isEmpty()
		|| !output.text.contains(u"Ollama/gemma4:e4b"_q)) {
		return u"writing completion did not produce exact reviewed draft"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiRetriesTransientFailureOnce() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.enqueue(500, QByteArray(R"({"error":{"message":"temporary"}}")"));
	server.enqueue(200, QByteArray(R"({"choices":[{"message":{"content":"after retry"}}]})"));
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	const auto output = Complete(provider, { .prompt = u"synthetic"_q });
	if (output.text != u"after retry"_q || server.requests.size() != 2) {
		return u"transient failure was not retried exactly once"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiCancelStopsRetriedCompletion() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.enqueue(500, QByteArray(R"({"error":{"message":"temporary"}}")"));
	server.holdWhenResponsesEmpty = true;
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	auto completed = false;
	provider.complete({ .prompt = u"synthetic"_q }, [&](ModelOutput) {
		completed = true;
	});
	const auto processFor = [](int milliseconds) {
		auto loop = QEventLoop();
		QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
		loop.exec();
	};
	processFor(500);
	if (server.requests.size() != 2) {
		return u"retry request did not reach the loopback server"_q;
	}
	provider.cancel();
	processFor(300);
	if (completed) {
		return u"cancelled retry invoked completion"_q;
	}
	if (server.requests.size() != 2) {
		return u"cancelled operation submitted another request"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiCancelBeforeFailurePreventsRetry() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.holdWhenResponsesEmpty = true;
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	auto completed = false;
	provider.complete({ .prompt = u"synthetic"_q }, [&](ModelOutput) {
		completed = true;
	});
	const auto processFor = [](int milliseconds) {
		auto loop = QEventLoop();
		QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
		loop.exec();
	};
	processFor(500);
	if (server.requests.size() != 1) {
		return u"first request did not reach the loopback server"_q;
	}
	provider.cancel();
	server.respondHeld(500, QByteArray(R"({"error":{"message":"temporary"}}")"));
	processFor(700);
	if (completed) {
		return u"cancelled first request invoked completion"_q;
	}
	if (server.requests.size() != 1) {
		return u"cancelled operation submitted a retry request"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiFailureIsTerminalAndRedactsCredential() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.enqueue(400, QByteArray(R"({"error":{"message":"bad key session-key in upstream"}}")"));
	auto config = LocalConfig(server.baseUrl());
	config.apiKey = u"session-key"_q;
	auto provider = OpenAiCompatibleProvider(config);
	const auto output = Complete(provider, { .prompt = u"synthetic"_q });
	if (server.requests.size() != 1
		|| output.error.isEmpty()
		|| output.error.contains(u"session-key"_q)) {
		return u"permanent failure did not stay terminal or protect credential: "_q
			+ QString::number(server.requests.size())
			+ u" / "_q
			+ output.error;
	}
	const auto raw = server.requests.front();
	if (!raw.contains("Authorization: Bearer session-key")) {
		return u"session credential was not used only for this transport"_q;
	}
	if (RedactProviderCredential(u"bad key session-key"_q, u"session-key"_q)
		!= u"bad key [redacted]"_q) {
		return u"credential redaction helper failed"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiRedirectIsNotFollowed() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.enqueue(302, QByteArray());
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	const auto output = Complete(provider, { .prompt = u"synthetic"_q });
	if (server.requests.size() != 1
		|| output.error.isEmpty()
		|| !output.error.contains(u"HTTP 302"_q)) {
		return u"redirect was followed or hidden"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiResponseLimitAppliesDuringReceipt() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.enqueue(200, QByteArray(70 * 1024, 'x'));
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	const auto output = Complete(provider, { .prompt = u"synthetic"_q });
	if (!output.error.contains(u"too large"_q)) {
		return u"oversized response was not rejected during receipt"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiModelEnumerationIsReadOnly() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.enqueue(200, QByteArray(R"({"data":[{"id":"qwythos:latest"},{"id":"gemma4:e4b"}]})"));
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	const auto [models, error] = ListModels(provider);
	if (!error.isEmpty()
		|| models != QStringList{ u"qwythos:latest"_q, u"gemma4:e4b"_q }) {
		return u"models were not enumerated exactly"_q;
	}
	if (server.requests.size() != 1
		|| !server.requests.front().startsWith("GET /v1/models")) {
		return u"model enumeration was not a read-only GET"_q;
	}
	return {};
}

[[nodiscard]] QString OpenAiCancelStopsModelEnumeration() {
	auto server = HttpServer();
	if (!server.start()) {
		return u"loopback server did not start"_q;
	}
	server.holdWhenResponsesEmpty = true;
	auto provider = OpenAiCompatibleProvider(LocalConfig(server.baseUrl()));
	auto completed = false;
	provider.listModels([&](QStringList, QString) {
		completed = true;
	});
	const auto processFor = [](int milliseconds) {
		auto loop = QEventLoop();
		QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
		loop.exec();
	};
	processFor(250);
	if (server.requests.size() != 1) {
		return u"model enumeration did not reach the loopback server"_q;
	}
	provider.cancel();
	processFor(250);
	return completed
		? u"cancelled model enumeration invoked its callback"_q
		: QString();
}

[[nodiscard]] QString RealOllamaProductionAdapterReachable() {
	if (!qEnvironmentVariableIsSet("AYU_ASSISTANT_TEST_OLLAMA")) {
		return {};
	}
	auto config = OpenAiProviderConfig{
		.baseUrl = DefaultOllamaBaseUrl(),
		.model = u"qwythos:latest"_q,
		.local = true,
	};
	if (qEnvironmentVariableIsSet("AYU_ASSISTANT_OLLAMA_MODEL")) {
		config.model = QString::fromUtf8(qgetenv("AYU_ASSISTANT_OLLAMA_MODEL"));
	}
	auto provider = std::make_unique<OpenAiCompatibleProvider>(config);
	const auto [models, modelsError] = ListModels(*provider, 10000);
	if (!modelsError.isEmpty() || models.isEmpty()) {
		return u"real ollama model enumeration failed: "_q + modelsError;
	}
	if (!models.contains(config.model)) {
		config.model = models.front();
		provider = std::make_unique<OpenAiCompatibleProvider>(config);
	}
	const auto output = Complete(*provider, {
		.prompt = u"In one useful sentence, explain why reviewed sends are safer than automatic sends. This is a synthetic adapter test."_q,
	}, 90000);
	if (!output.error.isEmpty()
		|| output.text.size() < 20
		|| !output.source.startsWith(u"Ollama/"_q)) {
		return u"real ollama completion failed: "_q + output.error;
	}
	return {};
}

} // namespace

int main(int argc, char **argv) {
	auto application = QCoreApplication(argc, argv);
	using Test::NamedChecks::Check;
	return Test::NamedChecks::Run({
		{ "openai validation and credential persistence", &OpenAiValidationAndCredentialPersistence },
		{ "openai roundtrip uses bounded standard json", &OpenAiRoundTripUsesBoundedStandardJson },
		{ "openai writing produces draft only", &OpenAiWritingProducesDraftOnly },
		{ "openai retries transient failure once", &OpenAiRetriesTransientFailureOnce },
		{ "openai cancel stops retried completion", &OpenAiCancelStopsRetriedCompletion },
		{ "openai cancel before failure prevents retry", &OpenAiCancelBeforeFailurePreventsRetry },
		{ "openai failure terminal and redacts credential", &OpenAiFailureIsTerminalAndRedactsCredential },
		{ "openai redirect is not followed", &OpenAiRedirectIsNotFollowed },
		{ "openai response limit applies during receipt", &OpenAiResponseLimitAppliesDuringReceipt },
		{ "openai model enumeration is read only", &OpenAiModelEnumerationIsReadOnly },
		{ "openai cancel stops model enumeration", &OpenAiCancelStopsModelEnumeration },
		{ "real ollama production adapter reachable", &RealOllamaProductionAdapterReachable },
	});
}
