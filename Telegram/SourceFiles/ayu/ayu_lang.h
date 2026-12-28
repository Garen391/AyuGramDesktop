// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "rpl/lifetime.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QObject>

class AyuLanguage : public QObject {
	Q_OBJECT
	Q_DISABLE_COPY(AyuLanguage)

public:
	static AyuLanguage *currentInstance();
	static void init();
	static AyuLanguage *instance;

	// Only the locally cached language pack is used. Downloading language
	// packs from AyuGram's CDN has been removed.
	void applyLanguageJson(const QJsonDocument &doc);

private:
	AyuLanguage();
	~AyuLanguage() override = default;

	void reloadLanguage();
	void loadCachedLanguage();
	void saveCachedLanguage(const QByteArray &json, const QString &langId);
	[[nodiscard]] QString getCacheDir() const;
	[[nodiscard]] QString getCachePath(const QString &langId) const;

	rpl::lifetime _lifetime;

};
