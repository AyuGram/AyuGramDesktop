// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/translator/implementations/google.h"

#include "ayu/features/translator/html_parser.h"
#include "lang/lang_text_entity.h"

#include <memory>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtGui/QTextDocument>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Ayu::Translator {
namespace {

constexpr auto kGoogleTranslateUrl = "https://translate-pa.googleapis.com/v1/translateHtml";
constexpr auto kGoogleContentType = "application/json+protobuf";
constexpr auto kGoogleDefaultApiKey = "AIzaSyATBXajvzQLTDHEQbcpq0Ihe0vWDHmO520";
constexpr auto kRequestTimeout = 15 * 1000;

[[nodiscard]] QString DecodeHtmlEntities(const QString &text) {
	auto document = QTextDocument();
	document.setHtml(text);
	return document.toPlainText();
}

[[nodiscard]] QStringList CollectStrings(const QJsonValue &value) {
	auto result = QStringList();
	if (value.isString()) {
		result.push_back(value.toString());
	} else if (value.isArray()) {
		for (const auto &item : value.toArray()) {
			result.append(CollectStrings(item));
		}
	} else if (value.isObject()) {
		const auto object = value.toObject();
		if (object.contains(u"text"_q)) {
			result.append(CollectStrings(object.value(u"text"_q)));
		}
		if (object.contains(u"trans"_q)) {
			result.append(CollectStrings(object.value(u"trans"_q)));
		}
	}
	return result;
}

[[nodiscard]] std::optional<QString> ParseResponse(const QByteArray &body) {
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(body, &error);
	if (error.error != QJsonParseError::NoError || !document.isArray()) {
		return std::nullopt;
	}
	const auto root = document.array();
	if (root.isEmpty()) {
		return std::nullopt;
	}
	const auto combined = CollectStrings(root.at(0)).join(u" "_q);
	if (combined.trimmed().isEmpty()) {
		return std::nullopt;
	}
	return DecodeHtmlEntities(combined);
}

} // namespace

GoogleTranslator &GoogleTranslator::Instance() {
	static const auto instance = new GoogleTranslator();
	return *instance;
}

GoogleTranslator::GoogleTranslator(QObject *parent)
: MultiThreadTranslator(parent) {
}

QPointer<QNetworkReply> GoogleTranslator::startSingleTranslation(
		const MultiThreadArgs &args) {
	const auto &text = args.parsedData.text;
	const auto &fromLang = args.parsedData.fromLang;
	const auto &toLang = args.parsedData.toLang;
	const auto onSuccess = args.onSuccess;
	const auto onFail = args.onFail;

	if (text.empty() || toLang.isEmpty()) {
		if (onFail) {
			onFail();
		}
		return nullptr;
	}

	const auto from = fromLang.trimmed().isEmpty()
		? u"auto"_q
		: fromLang.trimmed();
	const auto to = toLang.trimmed();

	const auto preparedText = text.text.toHtmlEscaped().replace(
		u"\n"_q,
		u"<br>"_q);
	auto requestText = QJsonArray();
	requestText.append(preparedText);
	auto requestPayload = QJsonArray();
	requestPayload.append(requestText);
	requestPayload.append(from);
	requestPayload.append(to);
	auto requestRoot = QJsonArray();
	requestRoot.append(requestPayload);
	requestRoot.append(u"wt_lib"_q);
	const auto body = QJsonDocument(requestRoot).toJson(
		QJsonDocument::Compact);

	auto request = QNetworkRequest(
		QUrl(QString::fromLatin1(kGoogleTranslateUrl)));
	request.setHeader(
		QNetworkRequest::UserAgentHeader,
		RandomDesktopUserAgent());
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		QString::fromLatin1(kGoogleContentType));
	request.setRawHeader("Accept", "application/json");
	request.setRawHeader("X-Goog-Api-Key", kGoogleDefaultApiKey);

	const auto reply = QPointer<QNetworkReply>(_nam.post(request, body));

	const auto timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(kRequestTimeout);
	QObject::connect(timer, &QTimer::timeout, reply, [=] {
		if (reply && reply->isRunning()) {
			reply->abort();
		}
	});
	timer->start();

	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		if (!reply) {
			return;
		}
		timer->stop();
		const auto guard = gsl::finally([&] {
			reply->deleteLater();
		});
		const auto result = (reply->error() == QNetworkReply::NoError)
			? ParseResponse(reply->readAll())
			: std::nullopt;
		if (!result) {
			if (onFail) {
				onFail();
			}
		} else if (onSuccess) {
			onSuccess(ShouldWrapInHtml()
				? Html::HtmlToEntities(*result)
				: tr::marked(*result));
		}
	});

	return reply;
}

} // namespace Ayu::Translator
