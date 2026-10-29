// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

namespace AyuMetadata {

struct PluginMetadata {
	QString id;
	QString name;
	QString description;
	QString author;
	QString version;
	QString icon;
	QString minVersion;
	QStringList requirements;
};

struct GeoPoint {
	float64 latitude = 0.;
	float64 longitude = 0.;
};

struct MediaDetails {
	QString platform;
	std::optional<GeoPoint> location;
};

[[nodiscard]] bool IsPluginFile(const QString &filename);
[[nodiscard]] PluginMetadata ParsePlugin(
	const QString &filename,
	const QByteArray &data);
[[nodiscard]] QString PipPackageName(const QString &requirement);

[[nodiscard]] MediaDetails ParsePhoto(const QByteArray &data);
[[nodiscard]] MediaDetails ParseVoice(const QByteArray &data);
[[nodiscard]] MediaDetails ParseRoundVideo(const QByteArray &data);

} // namespace AyuMetadata
