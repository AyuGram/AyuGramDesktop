// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/settings/settings_other.h"

#include "lang_auto.h"
#include "ayu/ui/boxes/donate_qr_box.h"
#include "ayu/ui/settings/ayu_builder.h"
#include "ayu/ui/settings/settings_ayu_utils.h"
#include "ayu/ui/settings/settings_main.h"
#include "ayu/ayu_settings.h"
#include "boxes/abstract_box.h"
#include "core/application.h"
#include "lang/lang_text_entity.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/integration.h"
#include "ui/painter.h"
#include "ui/rect.h"
#include "ui/vertical_list.h"
#include "window/themes/window_theme.h"
#include "window/window_session_controller.h"

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QDesktopServices>
#include <QGuiApplication>
#include <QSvgRenderer>

namespace Settings {

using namespace Builder;
using namespace AyuBuilder;

namespace {

struct Asset {
	QString icon;
	QColor background;
};

[[nodiscard]] Asset GetAsset(const QString &name) {
	const auto isNightMode = Window::Theme::IsNightMode();
	const auto normalized = name.toLower();
	return {
		.icon = u":/gui/icons/ayu/donates/%1.svg"_q.arg(normalized),
		.background = isNightMode ? QColor(0xEEEEEE) : QColor(0x242B2C),
	};
}

[[nodiscard]] QImage GetImage(const QString &name) {
	const auto iconData = GetAsset(name);

	const auto factor = style::DevicePixelRatio();
	const auto size = st::menuIconLink.size();
	auto image = QImage(
		size * factor,
		QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(factor);
	image.fill(Qt::transparent);
	{
		auto p = QPainter(&image);
		auto hq = PainterHighQualityEnabler(p);

		p.setPen(Qt::NoPen);
		p.setBrush(iconData.background);
		p.drawRoundedRect(Rect(size), size.width() / 4., size.height() / 4.);
		p.setBrush(Qt::transparent);

		auto svgIcon = QSvgRenderer(iconData.icon);
		svgIcon.render(&p, Rect(size));
	}

	return image;
}

[[nodiscard]] not_null<Ui::SettingsButton*> AddDonate(
		not_null<Ui::SettingsButton*> button,
		const QString &name) {
	const auto btnContainer = Ui::CreateChild<Ui::RpWidget>(button);
	const auto &buttonSt = button->st();
	const auto fullHeight = buttonSt.height
		+ rect::m::sum::v(buttonSt.padding);

	const auto iconWidget = Ui::CreateChild<Ui::RpWidget>(button.get());

	const auto icon = GetImage(name);
	iconWidget->resize(icon.size() / style::DevicePixelRatio());
	iconWidget->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(iconWidget);
		p.drawImage(0, 0, icon);
	}, iconWidget->lifetime());

	button->sizeValue(
	) | rpl::on_next([=](const QSize &s) {
		iconWidget->moveToLeft(
			button->st().iconLeft
				+ (st::menuIconShop.width() - iconWidget->width()) / 2,
			(s.height() - iconWidget->height()) / 2);
		btnContainer->moveToLeft(
			iconWidget->x() - (fullHeight - iconWidget->height()) / 2,
			0);
	}, iconWidget->lifetime());

	btnContainer->resize(fullHeight, fullHeight);

	return button;
}

void AddCryptoDonate(
		not_null<Window::SessionController*> controller,
		const QString &name,
		const QString &address,
		not_null<Ui::VerticalLayout*> container) {
	const auto button = AddDonate(
		AddButtonWithIcon(
			container,
			rpl::single(name),
			st::settingsButton),
		name);
	button->setClickedCallback([=] {
		auto box = Box(
			Ui::FillDonateQrBox,
			address,
			GetAsset(name).icon);
		controller->show(std::move(box));
	});
}

void BuildDonations(SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.add([=](const BuildContext &ctx) {
		v::match(ctx, [&](const WidgetContext &wctx) {
			const auto container = wctx.container;

			AddSubsectionTitle(container, tr::ayu_SupportHeader());
			AddDonate(
				AddButtonWithIcon(
					container,
					rpl::single(u"Boosty"_q),
					st::settingsButton),
				u"boosty"_q
			)->setClickedCallback([=] {
				QDesktopServices::openUrl(
					QUrl(u"https://boosty.to/alexeyzavar"_q));
			});
			AddCryptoDonate(
				controller,
				u"TON"_q,
				u"UQA4i8U8vP3mYUZSV3KqDQEHPwmhninEqCkkKc7BITQ652de"_q,
				container);
			AddCryptoDonate(
				controller,
				u"Bitcoin"_q,
				u"bc1qdk6qq4mzq5yap3fpy0qau3246w3m3uwac9f0xd"_q,
				container);
			AddCryptoDonate(
				controller,
				u"Ethereum"_q,
				u"0x405589857C8DFAb45B2027c68ad1e58877FDa347"_q,
				container);
			AddCryptoDonate(
				controller,
				u"Solana"_q,
				u"8ZHQpPxpsdRjsWoBcF1dmvRM5dB6zEhJ3jMBFZjYfyHs"_q,
				container);
			AddCryptoDonate(
				controller,
				u"Tron"_q,
				u"TRpbajq38qU8joThgAfKJLyEPbNjzsdPJ1"_q,
				container);
			AddSkip(container);

			AddDividerText(
				container,
				tr::ayu_SupportDescription2(
					lt_item,
					tr::ayu_SupportDescription1(tr::url(u"tg://support"_q)),
					tr::marked));
		}, [&](const SearchContext &sctx) {
			sctx.entries->push_back({
				.id = u"ayu/donate"_q,
				.title = tr::ayu_SupportHeader(tr::now),
				.section = sctx.sectionId,
			});
		});
	});
}

void BuildCrashReporting(SectionBuilder &builder, AyuSectionBuilder &ayu) {
#ifndef TDESKTOP_DISABLE_AUTOUPDATE
	ayu.addSettingToggle({
		.id = u"ayu/crashReporting"_q,
		.altIds = { u"ayu/crashlytics"_q },
		.title = tr::ayu_CrashReporting(),
		.getter = &AyuSettings::crashReporting,
		.setter = &AyuSettings::setCrashReporting,
		.icon = { &st::menuIconReport },
	});
	builder.addSkip();
	builder.addDividerText(tr::ayu_CrashReportingDescription());
	builder.addSkip();
#endif // !TDESKTOP_DISABLE_AUTOUPDATE
}

void BuildReduceNetworkActivity(
		SectionBuilder &builder,
		AyuSectionBuilder &ayu) {
	ayu.addSettingToggle({
		.id = u"ayu/reduceNetworkActivity"_q,
		.title = tr::ayu_ReduceNetworkActivity(),
		.getter = &AyuSettings::reduceNetworkActivity,
		.setter = &AyuSettings::setReduceNetworkActivity,
		.icon = { &st::menuIconNetwork },
	});
	builder.addSkip();
	builder.add([](const BuildContext &ctx) {
		v::match(ctx, [&](const WidgetContext &wctx) {
			AddDividerText(
				wctx.container,
				tr::ayu_ReduceNetworkActivityDescription(
					lt_updates,
					tr::ayu_ReduceNetworkActivityUpdates(tr::url(
						u"tg://settings/advanced?highlight=advanced/auto_update"_q)),
					lt_translator,
					tr::ayu_ReduceNetworkActivityTranslator(tr::url(
						u"tg://ayusettings?s=translationProvider"_q)),
					tr::marked));
		}, [](const SearchContext &) {
		});
	});
}

void BuildOtherThings(SectionBuilder &builder) {
	const auto controller = builder.controller();

	builder.addSkip();
	builder.addButton({
		.id = u"ayu/registerUrlScheme"_q,
		.title = tr::ayu_RegisterURLScheme(),
		.icon = { &st::menuIconLink },
		.onClick = [=] {
			Core::Application::RegisterUrlScheme();
			controller->showToast(tr::lng_box_done(tr::now));
		},
	});
	builder.addButton({
		.id = u"ayu/resetSettings"_q,
		.title = tr::ayu_ResetSettings(),
		.icon = { &st::menuIconRestore },
		.onClick = [=] {
			controller->show(Ui::MakeConfirmBox({
				.text = tr::ayu_ResetSettingsConfirmation(tr::rich),
				.confirmed = [=](Fn<void()> &&close) {
					AyuSettings::reset();
					controller->showToast(tr::lng_box_done(tr::now));
					close();
				},
				.confirmText = tr::lng_box_yes(),
			}));
		},
	});
	builder.addSkip();
}

const auto kMeta = BuildHelper({
	.id = AyuOther::Id(),
	.parentId = AyuMain::Id(),
	.title = &tr::ayu_CategoryOther,
	.icon = &st::menuIconFave,
}, [](SectionBuilder &builder) {
	auto ayu = AyuSectionBuilder(builder);

	builder.addSkip();
	BuildDonations(builder);
	builder.addSkip();
	builder.addSubsectionTitle(tr::ayu_CategoryOther());
	BuildCrashReporting(builder, ayu);
	BuildReduceNetworkActivity(builder, ayu);
	BuildOtherThings(builder);
});

} // namespace

rpl::producer<QString> AyuOther::title() {
	return tr::ayu_CategoryOther();
}

AyuOther::AyuOther(
		QWidget *parent,
		not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

void AyuOther::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kMeta.build);
	Ui::ResizeFitChild(this, content);
}

Type AyuOtherId() {
	return AyuOther::Id();
}

} // namespace Settings
