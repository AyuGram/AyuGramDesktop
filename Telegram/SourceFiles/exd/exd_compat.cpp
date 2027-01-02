// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#include "exd/exd_compat.h"

#include <QtCore/QVariant>
#include <QtWidgets/QWidget>

namespace Exd::CrashLog {
namespace {

QString ContextPlugin;
std::vector<QString> UiPlugins;

} // namespace

void SetPluginContext(const QString &method, const QString &plugin) {
	ContextPlugin = plugin;
}

QString CurrentPluginId() {
	return UiPlugins.empty() ? ContextPlugin : UiPlugins.back();
}

void EnterPluginUi(const QString &plugin) {
	UiPlugins.push_back(plugin);
}

void LeavePluginUi() {
	if (!UiPlugins.empty()) {
		UiPlugins.pop_back();
	}
}

} // namespace Exd::CrashLog

namespace Exd::Update {

QString VersionText() {
	return u"7.5.4.1"_q;
}

} // namespace Exd::Update

namespace Exd::Widgets {

QByteArray Command(const QByteArray &payload) {
	return "{\"error\":\"not supported by this client\"}";
}

int64 WidgetId(not_null<QWidget*> widget) {
	static auto last = int64();
	const auto was = widget->property("exdWidgetId").toLongLong();
	if (was) {
		return was;
	}
	widget->setProperty("exdWidgetId", qlonglong(++last));
	return last;
}

} // namespace Exd::Widgets
