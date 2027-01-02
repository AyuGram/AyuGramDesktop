// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
//
// Small replacements for exDesktop modules that are not ported: its update
// channel, badges, crash reports and the widget level interface hooks.
#pragma once

namespace Exd::CrashLog {

void SetPluginContext(const QString &method, const QString &plugin);
[[nodiscard]] QString CurrentPluginId();
void EnterPluginUi(const QString &plugin);
void LeavePluginUi();

} // namespace Exd::CrashLog

namespace Exd::Update {

// Plugins compare this with the exDesktop version they were made for.
[[nodiscard]] QString VersionText();

} // namespace Exd::Update

namespace Exd::Widgets {

[[nodiscard]] QByteArray Command(const QByteArray &payload);
[[nodiscard]] int64 WidgetId(not_null<QWidget*> widget);

} // namespace Exd::Widgets
