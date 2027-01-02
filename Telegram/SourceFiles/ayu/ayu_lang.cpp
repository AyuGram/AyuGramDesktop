// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ayu_lang.h"

#include "ayu/ayu_settings.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "lang/lang_instance.h"
#include "storage/localstorage.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace {

constexpr auto kNotFoundStatusCode = 404;

constexpr auto kPostfixes = {
	"zero",
	"one",
	"two",
	"few",
	"many",
	"other"
};

// hard-coded languages
[[nodiscard]] QString MapLangId(const QString &id) {
	static const auto mapping = std::map<QString, QString>{
		{ u"pt-br"_q, u"pt"_q },
		{ u"zh-hans-beta"_q, u"zh-hans"_q },
		{ u"zh-hant-beta"_q, u"zh-hant"_q },
		{ u"zh-hans-raw"_q, u"zh-hans"_q },
		{ u"zh-hant-raw"_q, u"zh-hant"_q },
	};
	const auto i = mapping.find(id);
	return (i != mapping.end()) ? i->second : id;
}

} // namespace

AyuLanguage *AyuLanguage::instance = nullptr;

AyuLanguage::AyuLanguage() {
	Lang::GetInstance().idChanges(
	) | rpl::on_next([=] {
		reloadLanguage();
	}, _lifetime);
}

void AyuLanguage::init() {
	if (!instance) {
		instance = new AyuLanguage;
	}
	instance->loadCachedLanguage();
}

AyuLanguage *AyuLanguage::currentInstance() {
	return instance;
}

void AyuLanguage::reloadLanguage() {
	if (const auto reply = base::take(_chkReply)) {
		reply->abort();
	}
	_needFallback = false;
	loadCachedLanguage();
	fetchLanguage(Lang::GetInstance().id(), Lang::GetInstance().baseId());
}

QString AyuLanguage::getCacheDir() const {
	return cWorkingDir() + u"tdata/ayu/languages/"_q;
}

QString AyuLanguage::getCachePath(const QString &langId) const {
	return getCacheDir() + langId + u".json"_q;
}

void AyuLanguage::loadCachedLanguage() {
	const auto langPackId = Lang::GetInstance().id();
	const auto langPackBaseId = MapLangId(Lang::GetInstance().baseId());
	auto finalLangPackId = MapLangId(langPackId);

	if (finalLangPackId.isEmpty()) {
		finalLangPackId = langPackBaseId;
	}
	if (finalLangPackId.isEmpty()) {
		return;
	}

	const auto cachePath = getCachePath(finalLangPackId);
	auto file = QFile(cachePath);
	if (!file.exists()) {
		const auto basePath = getCachePath(langPackBaseId);
		if (!QFile::exists(basePath)) {
			return;
		}
		file.setFileName(basePath);
	}

	if (file.open(QIODevice::ReadOnly)) {
		const auto data = file.readAll();
		file.close();

		auto error = QJsonParseError();
		const auto doc = QJsonDocument::fromJson(data, &error);
		if (error.error == QJsonParseError::NoError) {
			LOG(("Loading cached AyuGram language: %1").arg(finalLangPackId));
			applyLanguageJson(doc);
		}
	}
}

void AyuLanguage::saveCachedLanguage(
		const QByteArray &json,
		const QString &langId) {
	const auto cacheDir = getCacheDir();
	QDir().mkpath(cacheDir);

	const auto cachePath = getCachePath(langId);
	auto file = QFile(cachePath);
	if (file.open(QIODevice::WriteOnly)) {
		file.write(json);
		file.close();
		LOG(("Cached AyuGram language: %1").arg(langId));
	}
}

void AyuLanguage::fetchLanguage(const QString &id, const QString &baseId) {
	if (AyuSettings::getInstance().reduceNetworkActivity()) {
		return;
	}
	const auto finalLangPackId = MapLangId(id);
	const auto mappedBaseId = MapLangId(baseId);
	_currentLangId = finalLangPackId.isEmpty() ? mappedBaseId : finalLangPackId;

	const auto &proxySettings = Core::App().settings().proxy();
	auto networkProxy = QNetworkProxy(QNetworkProxy::DefaultProxy);
	if (proxySettings.isEnabled()) {
		const auto proxy = proxySettings.selected();
		if (proxy.type == MTP::ProxyData::Type::Socks5
			|| proxy.type == MTP::ProxyData::Type::Http) {
			networkProxy = ToNetworkProxy(ToDirectIpProxy(proxy));
		}
	}
	_networkManager.setProxy(networkProxy);

	// using `jsdelivr` since China (...and maybe other?) users have some problems with GitHub
	// https://crowdin.com/project/ayugram/discussions/6
	const auto requestId = _needFallback ? mappedBaseId : finalLangPackId;
	const auto url = QUrl(
		u"https://cdn.jsdelivr.net/gh/AyuGram/Languages@l10n_main/values/langs/%1/Shared.json"_q.arg(
			requestId));
	const auto reply = _networkManager.get(QNetworkRequest(url));
	_chkReply = reply;
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		if (_chkReply != reply) {
			return;
		}
		_chkReply = nullptr;
		fetchFinished(reply);
	});
}

void AyuLanguage::fetchFinished(not_null<QNetworkReply*> reply) {
	const auto langPackBaseId = Lang::GetInstance().baseId();
	const auto langPackId = Lang::GetInstance().id();
	const auto statusCode = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();

	if (statusCode == kNotFoundStatusCode
		&& !langPackId.isEmpty()
		&& !langPackBaseId.isEmpty()
		&& !_needFallback) {
		LOG(("AyuGram Language not found! Fallback to main language: %1...")
			.arg(langPackBaseId));
		_needFallback = true;
		fetchLanguage(QString(), langPackBaseId);
		return;
	} else if (reply->error() != QNetworkReply::NoError) {
		LOG(("AyuGram Language network error: %1").arg(reply->error()));
		return;
	}

	const auto result = reply->readAll().trimmed();
	auto error = QJsonParseError();
	const auto doc = QJsonDocument::fromJson(result, &error);
	if (error.error == QJsonParseError::NoError) {
		saveCachedLanguage(result, _currentLangId);
		applyLanguageJson(doc);
		Lang::GetInstance().notifyUpdated();
	} else {
		LOG(("Incorrect language JSON File."));
	}
}

void AyuLanguage::applyLanguageJson(const QJsonDocument &doc) {
	const auto json = doc.object();
	const auto pcSuffix = u"_PC"_q;
	for (const auto &brokenKey : json.keys()) {
		auto key = u"ayu_"_q + brokenKey;
		auto val = json.value(brokenKey).toString().replace(
			u"&amp;"_q,
			u"&"_q);

		if (key.endsWith(u"_Android"_q)) {
			continue;
		}

		for (const auto postfix : kPostfixes) {
			const auto suffix = u"_"_q + postfix;
			if (key.endsWith(suffix)) {
				key.chop(suffix.size());
				key += u"#"_q + postfix;
				break;
			}
		}

		if (key.endsWith(pcSuffix)) {
			key.chop(pcSuffix.size());
		}

		const auto hasD1 = val.contains(u"%1$d"_q);
		const auto hasD2 = val.contains(u"%2$d"_q);
		const auto hasS1 = val.contains(u"%1$s"_q);
		const auto hasS2 = val.contains(u"%2$s"_q);
		if (hasD1 && !hasD2) {
			val.replace(u"%1$d"_q, u"{count}"_q);
		} else if (hasD1 && hasD2) {
			val.replace(u"%1$d"_q, u"{count1}"_q);
			val.replace(u"%2$d"_q, u"{count2}"_q);
		} else if (hasS1 && !hasS2) {
			val.replace(u"%1$s"_q, u"{item}"_q);
		} else if (hasS1 && hasS2) {
			val.replace(u"%1$s"_q, u"{item1}"_q);
			val.replace(u"%2$s"_q, u"{item2}"_q);
		}

		Lang::GetInstance().resetValue(key.toUtf8());
		Lang::GetInstance().applyValue(key.toUtf8(), val.toUtf8());
	}
	Lang::GetInstance().updatePluralRules();
}
