// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/assistant/assistant_session.h"

#include "ayu/features/assistant/assistant_controller.h"
#include "ayu/features/assistant/assistant_provider.h"
#include "ayu/features/assistant/assistant_session_environment.h"
#include "main/main_session.h"
#include "storage/storage_account.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Ayu::Assistant {
namespace {

constexpr auto kGrantsPref = "assistant/grants";
constexpr auto kRevisionPref = "assistant/grants_revision";
constexpr auto kProviderPref = "assistant/provider";
constexpr auto kEndpointPref = "assistant/provider_endpoint";
constexpr auto kProviderBaseUrlPref = "assistant/provider_base_url";
constexpr auto kProviderModelPref = "assistant/provider_model";
constexpr auto kDictatorBotPref = "assistant/dictator_bot_peer";
constexpr auto kHistoryPref = "assistant/history";
constexpr auto kMaxStoredEntries = 50;
constexpr auto kMaxStoredText = 4000;

[[nodiscard]] QByteArray EncodeEntries(
		const std::vector<ConversationEntry> &entries) {
	auto array = QJsonArray();
	const auto begin = entries.size() > kMaxStoredEntries
		? entries.end() - kMaxStoredEntries
		: entries.begin();
	for (auto i = begin; i != entries.end(); ++i) {
		if (i->proposal || i->kind == EntryKind::Action) {
			continue;
		}
		auto object = QJsonObject();
		object.insert(u"kind"_q, int(i->kind));
		object.insert(u"status"_q, int(i->status));
		object.insert(u"text"_q, i->text.left(kMaxStoredText));
		object.insert(u"source"_q, i->source.left(200));
		array.push_back(object);
	}
	return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

[[nodiscard]] std::vector<ConversationEntry> DecodeEntries(
		const QByteArray &data) {
	auto result = std::vector<ConversationEntry>();
	const auto document = QJsonDocument::fromJson(data);
	if (!document.isArray()) {
		return result;
	}
	auto id = quint64(1);
	for (const auto value : document.array()) {
		const auto object = value.toObject();
		const auto kind = object.value(u"kind"_q).toInt(-1);
		const auto status = object.value(u"status"_q).toInt(-1);
		const auto text = object.value(u"text"_q).toString().left(kMaxStoredText);
		const auto source = object.value(u"source"_q).toString().left(200);
		if (kind < int(EntryKind::User)
			|| kind > int(EntryKind::Error)
			|| status < int(EntryStatus::Complete)
			|| status > int(EntryStatus::Cancelled)
			|| text.isEmpty()) {
			continue;
		}
		result.push_back({
			.id = id++,
			.kind = EntryKind(kind),
			.status = EntryStatus(status),
			.text = text,
			.source = source,
		});
		if (int(result.size()) >= kMaxStoredEntries) {
			break;
		}
	}
	return result;
}

[[nodiscard]] int EncodeGrants(const Grants &grants) {
	return (grants.searchChats ? 1 : 0)
		| (grants.readMessages ? 2 : 0)
		| (grants.drafts ? 4 : 0)
		| (grants.sendMessages ? 8 : 0);
}

[[nodiscard]] Grants DecodeGrants(int value, quint64 revision) {
	return {
		.searchChats = (value & 1) != 0,
		.readMessages = (value & 2) != 0,
		.drafts = (value & 4) != 0,
		.sendMessages = (value & 8) != 0,
		.revision = revision,
	};
}


[[nodiscard]] int EncodeProviderKind(ProviderKind kind) {
	switch (kind) {
	case ProviderKind::Local: return 0;
	case ProviderKind::CustomEndpoint: return 1;
	case ProviderKind::Ollama: return 2;
	case ProviderKind::OpenAiCompatible: return 3;
	}
	return 0;
}

[[nodiscard]] ProviderKind DecodeProviderKind(int value) {
	switch (value) {
	case 1: return ProviderKind::CustomEndpoint;
	case 2: return ProviderKind::Ollama;
	case 3: return ProviderKind::OpenAiCompatible;
	}
	return ProviderKind::Local;
}

[[nodiscard]] std::shared_ptr<Provider> MakeProvider(
		ProviderKind kind,
		const QString &endpoint,
		const OpenAiProviderConfig &openAiConfig) {
	if (kind == ProviderKind::CustomEndpoint) {
		return std::make_shared<HttpAssistantProvider>(endpoint);
	}
	if (kind == ProviderKind::Ollama || kind == ProviderKind::OpenAiCompatible) {
		auto config = openAiConfig;
		config.local = kind == ProviderKind::Ollama;
		return std::make_shared<OpenAiCompatibleProvider>(std::move(config));
	}
	return std::make_shared<LocalAssistantProvider>();
}

} // namespace

Session::Session(not_null<Main::Session*> session)
: _session(session)
, _environment(std::make_shared<SessionEnvironment>(session)) {
	const auto revision = _session->local().readPref<quint64>(
		kRevisionPref,
		1);
	_grants = DecodeGrants(
		_session->local().readPref<int>(kGrantsPref, 0),
		revision);
	_providerKind = DecodeProviderKind(
		_session->local().readPref<int>(kProviderPref, 0));
	_customEndpoint = _session->local().readPref<QString>(kEndpointPref, QString());
	if (_providerKind == ProviderKind::CustomEndpoint) {
		_providerKind = ProviderKind::Local;
		_session->local().writePref<int>(kProviderPref, EncodeProviderKind(_providerKind));
		_session->local().writePref<QString>(kEndpointPref, QString());
		_customEndpoint.clear();
	}
	_providerBaseUrl = _session->local().readPref<QString>(
		kProviderBaseUrlPref,
		DefaultOllamaBaseUrl());
	_providerModel = _session->local().readPref<QString>(
		kProviderModelPref,
		QString());
	_dictatorBotPeerId = _session->local().readPref<quint64>(
		kDictatorBotPref,
		0);
	_provider = MakeProvider(
		_providerKind,
		_customEndpoint,
		{
			.baseUrl = _providerBaseUrl,
			.model = _providerModel,
			.local = _providerKind == ProviderKind::Ollama,
		});
	_controller = std::make_unique<Controller>(
		_environment,
		_provider,
		_grants);
	restoreEntries();
	_listenerToken = _controller->addOnChanged([=] {
		if (!_restoring) {
			saveEntries();
		}
	});
}

Session::~Session() = default;

Controller &Session::controller() const {
	return *_controller;
}

Grants Session::grants() const {
	return _grants;
}

void Session::setGrants(Grants grants) {
	grants.revision = _grants.revision + 1;
	_grants = grants;
	_session->local().writePref<int>(kGrantsPref, EncodeGrants(grants));
	_session->local().writePref<quint64>(kRevisionPref, grants.revision);
	_controller->setGrants(grants);
}

ProviderKind Session::providerKind() const {
	return _providerKind;
}

void Session::setProviderKind(ProviderKind kind) {
	if (_providerKind == kind) {
		return;
	}
	_providerKind = kind;
	_session->local().writePref<int>(
		kProviderPref,
		EncodeProviderKind(kind));
	_provider = MakeProvider(
		kind,
		_customEndpoint,
		{
			.baseUrl = _providerBaseUrl,
			.model = _providerModel,
			.apiKey = _providerApiKey,
			.local = kind == ProviderKind::Ollama,
		});
	_controller->setProvider(_provider);
}

QString Session::customEndpoint() const {
	return _customEndpoint;
}

bool Session::setCustomEndpoint(const QString &endpoint) {
	if (!AssistantEndpointValid(endpoint)) {
		return false;
	}
	_customEndpoint = endpoint.trimmed();
	_session->local().writePref<QString>(kEndpointPref, _customEndpoint);
	if (_providerKind == ProviderKind::CustomEndpoint) {
		_provider = MakeProvider(
			_providerKind,
			_customEndpoint,
			{ .local = false });
		_controller->setProvider(_provider);
	}
	return true;
}

OpenAiProviderConfig Session::openAiProviderConfig() const {
	return {
		.baseUrl = _providerBaseUrl,
		.model = _providerModel,
		.apiKey = _providerApiKey,
		.local = _providerKind == ProviderKind::Ollama,
	};
}

bool Session::setOpenAiProviderConfig(
		ProviderKind kind,
		OpenAiProviderConfig config) {
	if (kind != ProviderKind::Ollama && kind != ProviderKind::OpenAiCompatible) {
		return false;
	}
	config.local = kind == ProviderKind::Ollama;
	config.baseUrl = config.baseUrl.trimmed();
	config.model = config.model.trimmed();
	config = WithSessionCredential(std::move(config), openAiProviderConfig());
	if (!OpenAiConfigValid(config)) {
		return false;
	}
	const auto persisted = PersistedOpenAiConfig(config);
	_providerBaseUrl = persisted.baseUrl;
	_providerModel = persisted.model;
	_providerApiKey = config.local ? QString() : config.apiKey;
	_session->local().writePref<QString>(kProviderBaseUrlPref, persisted.baseUrl);
	_session->local().writePref<QString>(kProviderModelPref, persisted.model);
	if (_providerKind == kind) {
		_provider = MakeProvider(kind, _customEndpoint, config);
		_controller->setProvider(_provider);
	}
	return true;
}

uint64 Session::dictatorBotPeerId() const {
	return _dictatorBotPeerId;
}

void Session::setDictatorBotPeerId(uint64 peerId) {
	_dictatorBotPeerId = peerId;
	_session->local().writePref<quint64>(kDictatorBotPref, peerId);
}

void Session::forgetDictatorBot() {
	setDictatorBotPeerId(0);
}

void Session::saveEntries() {
	_session->local().writePref<QByteArray>(
		kHistoryPref,
		EncodeEntries(_controller->entries()));
}

void Session::restoreEntries() {
	const auto data = _session->local().readPref<QByteArray>(
		kHistoryPref,
		QByteArray());
	if (data.isEmpty()) {
		return;
	}
	_restoring = true;
	_controller->restoreEntries(DecodeEntries(data));
	_restoring = false;
}

} // namespace Ayu::Assistant
