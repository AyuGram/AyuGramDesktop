// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/ayu_logo.h"

#include "ayu/ayu_settings.h"
#include "ui/rect.h"

#include "styles/style_ayu_styles.h"

#include <QSvgRenderer>

namespace AyuAssets {
namespace {

constexpr auto kLogoSize = 256;
constexpr auto kLogoPadding = 12;

QString LastLoadedName;
QImage LastLoaded;
QImage LastLoadedPad;

[[nodiscard]] QImage CreateImage(
		const QString &name,
		const QSize resultImageSize,
		const int padding = 0) {
	const auto iconSize = resultImageSize.shrunkBy(
		QMargins(padding, padding, padding, padding));
	const auto iconRect = QRect(
		padding,
		padding,
		iconSize.width(),
		iconSize.height());

	const auto pngPath = u":/gui/art/ayu/%1/app.png"_q.arg(name);
	if (QFile::exists(pngPath)) {
		const auto loaded = QImage(pngPath).scaled(
			iconSize,
			Qt::KeepAspectRatio,
			Qt::SmoothTransformation);
		auto res = QImage(
			resultImageSize * style::DevicePixelRatio(),
			QImage::Format_ARGB32_Premultiplied);
		res.setDevicePixelRatio(style::DevicePixelRatio());
		res.fill(Qt::transparent);
		{
			auto p = QPainter(&res);
			p.drawImage(iconRect, loaded);
		}
		return res;
	}

	const auto svgPath = u":/gui/art/ayu/%1/app.svg"_q.arg(name);
	if (!QFile::exists(svgPath)) {
		return {};
	}

	auto svg = QSvgRenderer(svgPath);
	auto image = QImage(
		resultImageSize * style::DevicePixelRatio(),
		QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(style::DevicePixelRatio());
	image.fill(Qt::transparent);
	{
		auto p = QPainter(&image);

		auto path = QPainterPath();
		path.addRoundedRect(
			iconRect,
			iconSize.width() / 2.0f,
			iconSize.height() / 2.0f);

		p.save();

		p.setRenderHint(QPainter::Antialiasing, true);
		p.setClipPath(path);
		p.setRenderHint(QPainter::Antialiasing, false);

		svg.render(&p, iconRect);

		p.restore();
	}
	return image;
}

void LoadIcons() {
	const auto &settings = AyuSettings::getInstance();
	if (LastLoadedName != settings.appIcon()) {
		LastLoadedName = settings.appIcon();
		LastLoaded = CreateImage(settings.appIcon(), Size(kLogoSize));
		LastLoadedPad = CreateImage(
			settings.appIcon(),
			Size(kLogoSize),
			kLogoPadding);
	}
}

} // namespace

QString appIcoPath() {
	const auto &settings = AyuSettings::getInstance();
	return cWorkingDir()
		+ u"tdata/AyuGram-"_q
		+ settings.appIcon()
		+ u".ico"_q;
}

void loadAppIco() {
	const auto &settings = AyuSettings::getInstance();
	const auto iconPath = appIcoPath();

	auto f = QFile(iconPath);
	if (f.exists()) {
		f.setPermissions(QFile::WriteOther);
		f.remove();
	}
	f.close();
	QFile::copy(
		u":/gui/art/ayu/%1/app_icon.ico"_q.arg(settings.appIcon()),
		iconPath);
}

QImage loadPreview(const QString &name) {
	return CreateImage(
		name,
		Size(st::iconPickerIconSize),
		st::iconPickerImagePadding);
}

QString currentAppLogoName() {
	return LastLoadedName;
}

QImage currentAppLogo() {
	LoadIcons();
	return LastLoaded;
}

QImage currentAppLogoPad() {
	LoadIcons();
	return LastLoadedPad;
}

} // namespace AyuAssets
