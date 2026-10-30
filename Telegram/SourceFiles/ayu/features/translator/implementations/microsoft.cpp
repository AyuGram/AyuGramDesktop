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

QByteArray signature(const QString &path) {
	const auto nonce = QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');
	const auto date = QLocale::c().toString(
		QDateTime::currentDateTimeUtc(),
		QStringLiteral("ddd, dd MMM yyyy HH:mm:ss")).toLower() + QStringLiteral("GMT");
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
		+ QStringLiteral("::")
		+ QString::fromLatin1(hmac)
		+ QStringLiteral("::")
		+ date
		+ QStringLiteral("::")
		+ nonce).toUtf8();
}

} // namespace

MicrosoftTranslator &MicrosoftTranslator::instance() {
	static MicrosoftTranslator inst;
	return inst;
}

MicrosoftTranslator::MicrosoftTranslator(QObject *parent)
	: MultiThreadTranslator(parent) {
}

QPointer<QNetworkReply> MicrosoftTranslator::startSingleTranslation(
	const MultiThreadArgs &args
) {
	const auto &text = args.parsedData.text;
	const auto &fromLang = args.parsedData.fromLang;
	const auto &toLang = args.parsedData.toLang;
	const auto onSuccess = args.onSuccess;
	const auto onFail = args.onFail;

	if (text.empty() || toLang.isEmpty()) {
		if (onFail) onFail();
		return nullptr;
	}

	const auto fromTrimmed = fromLang.trimmed();
	const auto from = fromTrimmed.compare(QStringLiteral("auto"), Qt::CaseInsensitive) == 0
		? QString()
		: fromTrimmed;
	const auto to = toLang.trimmed();

	// entitiesToHtml emits unescaped plain text, so html mode would mangle it
	const auto path = QString::fromLatin1(kEndpointPath)
		+ from
		+ QStringLiteral("&to=")
		+ to
		+ QStringLiteral("&textType=plain");

	QJsonArray requestRoot;
	requestRoot.append(QJsonObject{
		{ QStringLiteral("Text"), shouldWrapInHtml() ? Html::entitiesToHtml(text) : text.text },
	});
	const auto body = QJsonDocument(requestRoot).toJson(QJsonDocument::Compact);

	QNetworkRequest req(QUrl(QStringLiteral("https://") + path));
	req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
	req.setHeader(QNetworkRequest::ContentTypeHeader,
				  QStringLiteral("application/json; charset=UTF-8"));
	req.setRawHeader(QByteArrayLiteral("X-Mt-Signature"), signature(path));

	QPointer<QNetworkReply> reply = _nam.post(req, body);

	auto timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(15000);
	QObject::connect(timer,
					 &QTimer::timeout,
					 reply,
					 [reply]
					 {
						 if (!reply) return;
						 if (reply->isRunning()) reply->abort();
					 });
	timer->start();

	QObject::connect(reply,
					 &QNetworkReply::finished,
					 reply,
					 [reply, onSuccess = onSuccess, onFail = onFail, timer]
					 {
						 if (!reply) return;
						 timer->stop();
						 const auto guard = std::unique_ptr<QNetworkReply, void(*)(QNetworkReply *)>(
							 reply,
							 [](QNetworkReply *r) { r->deleteLater(); });
						 if (reply->error() != QNetworkReply::NoError) {
							 if (onFail) onFail();
							 return;
						 }
						 const auto body = reply->readAll();
						 QJsonParseError parseError{};
						 const auto doc = QJsonDocument::fromJson(body, &parseError);
						 if (parseError.error != QJsonParseError::NoError || !doc.isArray()) {
							 if (onFail) onFail();
							 return;
						 }
						 const auto root = doc.array();
						 if (root.size() != 1) {
							 if (onFail) onFail();
							 return;
						 }
						 const auto translations = root.at(0).toObject()
							 .value(QStringLiteral("translations")).toArray();
						 if (translations.isEmpty()) {
							 if (onFail) onFail();
							 return;
						 }
						 const auto translated = translations.at(0).toObject()
							 .value(QStringLiteral("text")).toString();
						 if (translated.trimmed().isEmpty()) {
							 if (onFail) onFail();
							 return;
						 }
						 if (onSuccess) onSuccess(shouldWrapInHtml()
													  ? Html::htmlToEntities(translated)
													  : TextWithEntities{translated});
					 });

	return reply;
}

}
