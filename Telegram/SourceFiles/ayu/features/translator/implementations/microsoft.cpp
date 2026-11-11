// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
//
// Ported from exteraGram
#include "ayu/features/translator/implementations/microsoft.h"

#include "ayu/features/translator/html_parser.h"
#include "lang/lang_text_entity.h"

#include <memory>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLocale>
#include <QtCore/QMessageAuthenticationCode>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QUuid>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Ayu::Translator {
namespace {

constexpr auto kSigningKey = "oik6PdDdMnOXemTbwvMn9de/h9lFnfBaCWbGMMZqqoSaQaqUOqjVGm5NqsmjcBI1x+sS9ugjB55HEJWRiFXYFw";
constexpr auto kEndpointPath = "api.cognitive.microsofttranslator.com/translate?api-version=3.0&from=";
constexpr auto kSignatureScheme = "MSTranslatorAndroidApp";
constexpr auto kUserAgent = "okhttp/4.5.0";
constexpr auto kRequestTimeout = 15 * 1000;

[[nodiscard]] QByteArray Signature(const QString &path) {
	const auto nonce = QUuid::createUuid().toString(
		QUuid::WithoutBraces).remove('-');
	const auto date = QLocale::c().toString(
		QDateTime::currentDateTimeUtc(),
		u"ddd, dd MMM yyyy HH:mm:ss"_q).toLower() + u"GMT"_q;
	const auto scheme = QString::fromLatin1(kSignatureScheme);

	const auto payload = (scheme
		+ QString::fromLatin1(QUrl::toPercentEncoding(path))
		+ date
		+ nonce).toLower().toUtf8();
	const auto hmac = QMessageAuthenticationCode::hash(
		payload,
		QByteArray::fromBase64(QByteArray(kSigningKey)),
		QCryptographicHash::Sha256).toBase64();

	return (scheme
		+ u"::"_q
		+ QString::fromLatin1(hmac)
		+ u"::"_q
		+ date
		+ u"::"_q
		+ nonce).toUtf8();
}

[[nodiscard]] std::optional<QString> ParseResponse(const QByteArray &body) {
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(body, &error);
	if (error.error != QJsonParseError::NoError || !document.isArray()) {
		return std::nullopt;
	}
	const auto root = document.array();
	if (root.size() != 1) {
		return std::nullopt;
	}
	const auto translations = root.at(0).toObject().value(
		u"translations"_q).toArray();
	if (translations.isEmpty()) {
		return std::nullopt;
	}
	const auto translated = translations.at(0).toObject().value(
		u"text"_q).toString();
	if (translated.trimmed().isEmpty()) {
		return std::nullopt;
	}
	return translated;
}

} // namespace

MicrosoftTranslator &MicrosoftTranslator::Instance() {
	static const auto instance = new MicrosoftTranslator();
	return *instance;
}

MicrosoftTranslator::MicrosoftTranslator(QObject *parent)
: MultiThreadTranslator(parent) {
}

QPointer<QNetworkReply> MicrosoftTranslator::startSingleTranslation(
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

	const auto fromTrimmed = fromLang.trimmed();
	const auto from = fromTrimmed.compare(u"auto"_q, Qt::CaseInsensitive)
		? fromTrimmed
		: QString();
	const auto to = toLang.trimmed();

	// EntitiesToHtml emits unescaped plain text, so html mode would mangle it
	const auto path = QString::fromLatin1(kEndpointPath)
		+ from
		+ u"&to="_q
		+ to
		+ u"&textType=plain"_q;

	auto requestRoot = QJsonArray();
	requestRoot.append(QJsonObject{
		{
			u"Text"_q,
			ShouldWrapInHtml() ? Html::EntitiesToHtml(text) : text.text,
		},
	});
	const auto body = QJsonDocument(requestRoot).toJson(
		QJsonDocument::Compact);

	auto request = QNetworkRequest(QUrl(u"https://"_q + path));
	request.setHeader(
		QNetworkRequest::UserAgentHeader,
		QString::fromLatin1(kUserAgent));
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json; charset=UTF-8"_q);
	request.setRawHeader("X-Mt-Signature", Signature(path));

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
