// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/assistant/assistant_types.h"

#include <QtCore/QPointer>
#include <QtCore/QStringList>

class QNetworkAccessManager;
class QNetworkReply;

namespace Ayu::Assistant {

class LocalAssistantProvider final : public Provider {
public:
	void complete(
		ModelInput input,
		std::function<void(ModelOutput)> done) override;
};

[[nodiscard]] bool AssistantEndpointValid(const QString &endpoint);

struct OpenAiProviderConfig {
	QString baseUrl;
	QString model;
	QString apiKey;
	bool local = false;
};

[[nodiscard]] QString DefaultOllamaBaseUrl();
[[nodiscard]] bool OpenAiBaseUrlValid(
	const QString &baseUrl,
	bool local);
[[nodiscard]] bool OpenAiConfigValid(const OpenAiProviderConfig &config);
[[nodiscard]] OpenAiProviderConfig WithSessionCredential(
	OpenAiProviderConfig config,
	const OpenAiProviderConfig &previous);
[[nodiscard]] OpenAiProviderConfig PersistedOpenAiConfig(
	OpenAiProviderConfig config);
[[nodiscard]] QString RedactProviderCredential(QString text, const QString &credential);

class OpenAiCompatibleProvider final : public Provider {
public:
	explicit OpenAiCompatibleProvider(OpenAiProviderConfig config);
	~OpenAiCompatibleProvider();

	void complete(
		ModelInput input,
		std::function<void(ModelOutput)> done) override;
	void cancel() override;
	void listModels(
		std::function<void(QStringList, QString)> done);

private:
	struct OperationState;

	OpenAiProviderConfig _config;
	std::unique_ptr<QNetworkAccessManager> _network;
	std::shared_ptr<bool> _active;
	std::shared_ptr<quint64> _generationSource;
	std::vector<std::weak_ptr<OperationState>> _operations;
	std::vector<QPointer<QNetworkReply>> _modelReplies;
};

class HttpAssistantProvider final : public Provider {
public:
	explicit HttpAssistantProvider(QString endpoint);
	~HttpAssistantProvider();

	void complete(
		ModelInput input,
		std::function<void(ModelOutput)> done) override;
	void cancel() override;

private:
	QString _endpoint;
	std::unique_ptr<QNetworkAccessManager> _network;
	std::shared_ptr<bool> _active;
	std::shared_ptr<quint64> _generationSource;
	std::vector<QPointer<QNetworkReply>> _replies;
};

} // namespace Ayu::Assistant
