// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/components/icon_picker.h"

#include "ayu/ui/ayu_logo.h"
#include "ayu/ayu_settings.h"
#include "core/application.h"
#include "main/main_domain.h"
#include "tray.h"
#include "ui/painter.h"
#include "window/main_window.h"

#include "styles/style_ayu_styles.h"

#ifdef Q_OS_WIN
#include "ayu/utils/windows_utils.h"
#endif // Q_OS_WIN

namespace {

constexpr auto kSelectDuration = crl::time(200);

const auto kIcons = std::vector<QString>{
	AyuAssets::DEFAULT_ICON,
	AyuAssets::ALT_ICON,
	AyuAssets::DISCORD_ICON,
	AyuAssets::SPOTIFY_ICON,
	AyuAssets::EXTERA_ICON,
	AyuAssets::NOTHING_ICON,
	AyuAssets::BARD_ICON,
	AyuAssets::YAPLUS_ICON,
	AyuAssets::WIN95_ICON,
	AyuAssets::CHIBI_ICON,
	AyuAssets::CHIBI2_ICON,
	AyuAssets::EXTERA2_ICON,
};

const auto kRows = int(kIcons.size()) / IconPicker::kColumns
	+ std::min(1, int(kIcons.size()) % IconPicker::kColumns);

void ApplyIcon() {
#ifdef Q_OS_WIN
	AyuAssets::loadAppIco();
	reloadAppIconFromTaskBar();
#endif // Q_OS_WIN

	Window::OverrideApplicationIcon(AyuAssets::currentAppLogo());
	Core::App().refreshApplicationIcon();
	Core::App().tray().updateIconCounters();
	Core::App().domain().notifyUnreadBadgeChanged();
}

[[nodiscard]] int ColumnsInRow(int row) {
	return std::min(
		IconPicker::kColumns,
		int(kIcons.size()) - row * IconPicker::kColumns);
}

} // namespace

IconPicker::IconPicker(QWidget *parent)
: RpWidget(parent) {
	widthValue() | rpl::on_next([=](int w) {
		const auto cell = w / kColumns;
		const auto iconSize = st::iconPickerIconSize;
		const auto contentSize = iconSize + st::iconPickerImagePadding * 2;
		const auto h = kRows * cell - (cell - contentSize);
		resize(w, h);
	}, lifetime());
}

void IconPicker::drawIcon(
		QPainter &p,
		const QImage &icon,
		int x,
		int y,
		float strokeOpacity) {
	{
		auto hq = PainterHighQualityEnabler(p);
		p.save();
		p.setPen(QPen(st::boxDividerBg, 0));
		p.setBrush(QBrush(st::boxDividerBg));
		p.setOpacity(strokeOpacity);
		p.drawRoundedRect(
			x + st::iconPickerSelectedPadding,
			y + st::iconPickerSelectedPadding,
			st::iconPickerIconSize + st::iconPickerSelectedPadding * 2,
			st::iconPickerIconSize + st::iconPickerSelectedPadding * 2,
			st::iconPickerSelectedRounding,
			st::iconPickerSelectedRounding);
		p.restore();
	}

	const auto rect = QRect(
		x + st::iconPickerImagePadding,
		y + st::iconPickerImagePadding,
		st::iconPickerIconSize,
		st::iconPickerIconSize);
	p.drawImage(rect, icon);
}

int IconPicker::cellWidth() const {
	return width() / kColumns;
}

void IconPicker::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	const auto cell = cellWidth();
	const auto iconSize = st::iconPickerIconSize;

	for (auto row = 0; row < kRows; ++row) {
		const auto columns = ColumnsInRow(row);
		for (auto i = 0; i < columns; ++i) {
			const auto &iconName = kIcons[i + row * kColumns];
			if (iconName.isEmpty()) {
				continue;
			}
			auto cached = _cachedIcons.find(iconName);
			if (cached == _cachedIcons.end()) {
				cached = _cachedIcons.emplace(
					iconName,
					AyuAssets::loadPreview(iconName)).first;
			}
			auto opacity = 0.0f;
			if (iconName == _wasSelected) {
				opacity = 1.0f - _animation.value(1.0f);
			} else if (iconName == AyuAssets::currentAppLogoName()) {
				opacity = _wasSelected.isEmpty()
					? 1.0f
					: _animation.value(1.0f);
			}

			const auto x = i * cell + (cell - iconSize) / 2;
			const auto y = row * cell;

			drawIcon(p, cached->second, x, y, opacity);
		}
	}
}

void IconPicker::mousePressEvent(QMouseEvent *e) {
	auto &settings = AyuSettings::getInstance();
	auto changed = false;

	const auto cell = cellWidth();
	const auto iconSize = st::iconPickerIconSize;

	for (auto row = 0; row < kRows; ++row) {
		const auto columns = ColumnsInRow(row);
		for (auto i = 0; i < columns; ++i) {
			const auto x = i * cell + (cell - iconSize) / 2;
			const auto y = row * cell;

			if (e->pos().x() >= x && e->pos().x() <= x + iconSize
				&& e->pos().y() >= y && e->pos().y() <= y + iconSize) {
				const auto &iconName = kIcons[i + row * kColumns];
				if (iconName.isEmpty()) {
					break;
				}

				if (settings.appIcon() != iconName) {
					_wasSelected = settings.appIcon();
					_animation.start(
						[=] { update(); },
						0.0,
						1.0,
						kSelectDuration,
						anim::easeOutCubic);

					settings.setAppIcon(iconName);
					changed = true;
					break;
				}
			}
		}
	}

	if (changed) {
		ApplyIcon();

		repaint();
	}
}
