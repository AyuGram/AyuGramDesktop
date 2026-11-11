// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "rpl/lifetime.h"

#include <QtNetwork/QNetworkReply>
#include <QtXml/QDomDocument>

class AyuLanguage : public QObject {
	Q_OBJECT
	Q_DISABLE_COPY(AyuLanguage)

public:
	static AyuLanguage *currentInstance();
	static void init();
	static AyuLanguage *instance;

	void fetchLanguage(const QString &id, const QString &baseId);
	void applyLanguageJson(const QJsonDocument &doc);

private:
	AyuLanguage();
	~AyuLanguage() override = default;

	void reloadLanguage();
	void fetchFinished(not_null<QNetworkReply*> reply);
	void loadCachedLanguage();
	void saveCachedLanguage(const QByteArray &json, const QString &langId);
	[[nodiscard]] QString getCacheDir() const;
	[[nodiscard]] QString getCachePath(const QString &langId) const;

	QNetworkAccessManager _networkManager;
	QNetworkReply *_chkReply = nullptr;
	bool _needFallback = false;
	QString _currentLangId;
	rpl::lifetime _lifetime;

};
