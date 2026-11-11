// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/translator/implementations/yandex.h"

#include "ayu/features/translator/html_parser.h"
#include "lang/lang_text_entity.h"

#include <memory>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtCore/QUuid>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Ayu::Translator {
namespace {

constexpr auto kRequestTimeout = 15 * 1000;

} // namespace

YandexTranslator &YandexTranslator::Instance() {
	static const auto instance = new YandexTranslator();
	return *instance;
}

YandexTranslator::YandexTranslator(QObject *parent)
: MultiThreadTranslator(parent)
, _uuid(QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-')) {
}

QSet<QString> YandexTranslator::supportedLanguages() const {
	static const auto languages = QSet<QString>{
		u"az"_q, u"sq"_q, u"am"_q, u"en"_q, u"ar"_q, u"hy"_q, u"af"_q,
		u"eu"_q, u"ba"_q, u"be"_q, u"bn"_q, u"my"_q, u"bg"_q, u"bs"_q,
		u"cv"_q, u"cy"_q, u"hu"_q, u"vi"_q, u"ht"_q, u"gl"_q, u"nl"_q,
		u"mrj"_q, u"el"_q, u"ka"_q, u"gu"_q, u"da"_q, u"he"_q, u"yi"_q,
		u"id"_q, u"ga"_q, u"it"_q, u"is"_q, u"es"_q, u"kk"_q, u"kn"_q,
		u"ca"_q, u"ky"_q, u"zh"_q, u"ko"_q, u"xh"_q, u"km"_q, u"lo"_q,
		u"la"_q, u"lv"_q, u"lt"_q, u"lb"_q, u"mg"_q, u"ms"_q, u"ml"_q,
		u"mt"_q, u"mk"_q, u"mi"_q, u"mr"_q, u"mhr"_q, u"mn"_q, u"de"_q,
		u"ne"_q, u"no"_q, u"pa"_q, u"pap"_q, u"fa"_q, u"pl"_q, u"pt"_q,
		u"ro"_q, u"ru"_q, u"ceb"_q, u"sr"_q, u"si"_q, u"sk"_q, u"sl"_q,
		u"sw"_q, u"su"_q, u"tg"_q, u"th"_q, u"tl"_q, u"ta"_q, u"tt"_q,
		u"te"_q, u"tr"_q, u"udm"_q, u"uz"_q, u"uk"_q, u"ur"_q, u"fi"_q,
		u"fr"_q, u"hi"_q, u"hr"_q, u"cs"_q, u"sv"_q, u"gd"_q, u"et"_q,
		u"eo"_q, u"jv"_q, u"ja"_q,
	};
	return languages;
}

QPointer<QNetworkReply> YandexTranslator::startSingleTranslation(
		const MultiThreadArgs &args) {
	const auto &text = args.parsedData.text;
	const auto &toLang = args.parsedData.toLang;
	const auto onSuccess = args.onSuccess;
	const auto onFail = args.onFail;

	if (text.empty() || toLang.isEmpty()) {
		if (onFail) {
			onFail();
		}
		return nullptr;
	}

	const auto to = toLang.trimmed();

	auto url = QUrl(u"https://translate.yandex.net/api/v1/tr.json/translate"_q);
	auto query = QUrlQuery();
	query.addQueryItem(u"srv"_q, u"android"_q);
	query.addQueryItem(u"id"_q, _uuid + u"-0-0"_q);
	url.setQuery(query);

	auto request = QNetworkRequest(url);
	request.setHeader(
		QNetworkRequest::UserAgentHeader,
		u"ru.yandex.translate/21.15.4.21402814 (Xiaomi Redmi K20 Pro; Android 11)"_q);
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/x-www-form-urlencoded"_q);

	auto postData = QUrlQuery();
	postData.addQueryItem(u"lang"_q, to);
	postData.addQueryItem(
		u"text"_q,
		ShouldWrapInHtml() ? Html::EntitiesToHtml(text) : text.text);
	const auto body = postData.toString(QUrl::FullyEncoded).toUtf8();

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

		if (reply->error() != QNetworkReply::NoError) {
			if (onFail) {
				onFail();
			}
			return;
		}

		auto ok = false;
		const auto translated = ParseJsonPath(
			reply->readAll(),
			u"text"_q,
			&ok);
		if (!ok) {
			if (onFail) {
				onFail();
			}
		} else if (onSuccess) {
			onSuccess(ShouldWrapInHtml()
				? Html::HtmlToEntities(translated)
				: tr::marked(translated));
		}
	});

	return reply;
}

} // namespace Ayu::Translator
