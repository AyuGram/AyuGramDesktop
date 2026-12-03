// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/assistant/assistant_provider.h"
#include "ayu/features/assistant/assistant_types.h"

#include <memory>

namespace Main {
class Session;
} // namespace Main

namespace Ayu::Assistant {

class Controller;
class Environment;
class Provider;

class Session final {
public:
	explicit Session(not_null<Main::Session*> session);
	~Session();

	[[nodiscard]] Controller &controller() const;
	[[nodiscard]] Grants grants() const;
	void setGrants(Grants grants);
	[[nodiscard]] ProviderKind providerKind() const;
	void setProviderKind(ProviderKind kind);
	[[nodiscard]] QString customEndpoint() const;
	[[nodiscard]] bool setCustomEndpoint(const QString &endpoint);
	[[nodiscard]] OpenAiProviderConfig openAiProviderConfig() const;
	[[nodiscard]] bool setOpenAiProviderConfig(
		ProviderKind kind,
		OpenAiProviderConfig config);
	[[nodiscard]] uint64 dictatorBotPeerId() const;
	void setDictatorBotPeerId(uint64 peerId);
	void forgetDictatorBot();

private:
	void saveEntries();
	void restoreEntries();

	const not_null<Main::Session*> _session;
	std::shared_ptr<Environment> _environment;
	std::shared_ptr<Provider> _provider;
	std::unique_ptr<Controller> _controller;
	Grants _grants;
	ProviderKind _providerKind = ProviderKind::Local;
	QString _customEndpoint;
	QString _providerBaseUrl;
	QString _providerModel;
	QString _providerApiKey;
	uint64 _dictatorBotPeerId = 0;
	bool _restoring = false;
	std::shared_ptr<bool> _listenerToken;
};

} // namespace Ayu::Assistant
