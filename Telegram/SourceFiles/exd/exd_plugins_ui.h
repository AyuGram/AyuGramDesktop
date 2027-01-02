// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>

class PeerData;
class HistoryItem;

namespace Ui {
class PopupMenu;
class VerticalLayout;
} // namespace Ui

namespace Ui::Menu {
class MenuCallback;
} // namespace Ui::Menu

namespace Window {
class SessionController;
} // namespace Window

namespace Exd::Plugins {

using AddMenuItem = Fn<void(QString, Fn<void()>, const style::icon*)>;

void FillPluginsPage(
	not_null<Ui::VerticalLayout*> container,
	not_null<Window::SessionController*> controller);
void ShowPluginsWindow(not_null<Window::SessionController*> controller);
void ShowPluginSettings(
	not_null<Window::SessionController*> controller,
	const QString &id);
void ShowInstallBox(
	not_null<Window::SessionController*> controller,
	const QString &path,
	bool trusted);
void ChooseAndInstall(not_null<Window::SessionController*> controller);
void SharePluginFile(
	not_null<Window::SessionController*> controller,
	const QString &path);
void ShowPermissionAlert(
	not_null<Window::SessionController*> controller,
	const QJsonObject &data,
	Fn<void(QJsonValue)> answer);

[[nodiscard]] const style::icon *PluginMenuIcon(const QString &name);
void AddChatSubmenu(
	const Ui::Menu::MenuCallback &add,
	not_null<PeerData*> peer);
void AddProfileSubmenu(
	const Ui::Menu::MenuCallback &add,
	not_null<PeerData*> peer);
void AddDrawerMenuItems(const AddMenuItem &add);
void AddMessageMenuItems(
	not_null<Ui::PopupMenu*> menu,
	not_null<HistoryItem*> item);

} // namespace Exd::Plugins
