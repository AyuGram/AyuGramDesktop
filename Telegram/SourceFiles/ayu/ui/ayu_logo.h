// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

namespace AyuAssets {

const auto DEFAULT_ICON = u"default"_q;
const auto ALT_ICON = u"alt"_q;
const auto DISCORD_ICON = u"discord"_q;
const auto SPOTIFY_ICON = u"spotify"_q;
const auto EXTERA_ICON = u"extera"_q;
const auto NOTHING_ICON = u"nothing"_q;
const auto BARD_ICON = u"bard"_q;
const auto YAPLUS_ICON = u"yaplus"_q;
const auto WIN95_ICON = u"win95"_q;
const auto CHIBI_ICON = u"chibi"_q;
const auto CHIBI2_ICON = u"chibi2"_q;
const auto EXTERA2_ICON = u"extera2"_q;

void loadAppIco();
[[nodiscard]] QString appIcoPath();

[[nodiscard]] QImage loadPreview(const QString &name);

[[nodiscard]] QString currentAppLogoName();
[[nodiscard]] QImage currentAppLogo();
[[nodiscard]] QImage currentAppLogoPad();

} // namespace AyuAssets
