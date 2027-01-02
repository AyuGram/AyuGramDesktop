// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "history/history_item.h"

#include "data/data_peer.h"
#include "exd/exd_config.h"
#include "exd/exd_plugins.h"
#include "exd/exd_plugins_ui.h"
#include "lang/lang_instance.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include "styles/style_widgets.h"

namespace Exd {
namespace {

rpl::event_stream<QString> &Changes() {
	static auto result = rpl::event_stream<QString>();
	return result;
}

} // namespace

Config &Config::Instance() {
	static auto result = Config();
	return result;
}

bool Config::boolValue(const QString &) {
	return false;
}

int Config::intValue(const QString &) {
	return 0;
}

void Config::setBool(const QString &, bool) {
}

void Config::setInt(const QString &, int) {
}

void Config::saveNow() {
}

rpl::producer<bool> Config::boolChanges(const QString &) {
	return rpl::never<bool>();
}

rpl::producer<int> Config::intChanges(const QString &) {
	return rpl::never<int>();
}

QJsonValue Config::value(const QString &) {
	return QJsonValue();
}

void Config::set(const QString &, QJsonValue) {
}

void Config::load() {
}

bool Bool(const QString &key) {
	return Config::Instance().boolValue(key);
}

int Int(const QString &key) {
	return Config::Instance().intValue(key);
}

QString Text(const char *russian, const char *english) {
	return QString::fromUtf8(
		Lang::Id().startsWith(u"ru"_q) ? russian : english);
}

} // namespace Exd

namespace Exd::Plugins {

void Start() {
}

int RunPortCheck(const QString &, const QString &) {
	return 1;
}

void Shutdown() {
}

int ExportAll(const QString &) {
	return 0;
}

bool Available() {
	return false;
}

bool IsPluginFile(const QString &) {
	return false;
}

bool Started() {
	return false;
}

QJsonArray ProfileRows(int64, const QString &, const QString &, const QString &) {
	return {};
}

QString RuntimeError() {
	return Text("Плагины не собраны в этой сборке.", "Plugins are not included in this build.");
}

QJsonValue Call(const QString &, const QJsonObject &) {
	return {};
}

void CallAsync(const QString &, const QJsonObject &, Fn<void(QJsonValue)> done) {
	if (done) {
		done(QJsonValue());
	}
}

QJsonValue SandboxQuery(
		const QString &,
		const QString &,
		const QString &,
		const QString &,
		const QStringList &) {
	return {};
}

bool Bypassing() {
	return false;
}

SendResult OnSendMessage(not_null<History*>, const QString &, MsgId) {
	return {};
}

std::vector<MenuItem> MenuItems(const QString &, QJsonObject) {
	return {};
}

void ClickMenuItem(const QString &, QJsonObject) {
}

void NotifyNewMessage(not_null<HistoryItem*>) {
}

void NotifyMessageRemoved(not_null<HistoryItem*>) {
}

void NotifyAppEvent(const QString &) {
}

void NotifyScreen(const QString &, int64, int64) {
}

bool InterceptLocalUrl(const QString &) {
	return false;
}

bool InterceptUrl(const QString &) {
	return false;
}

bool InterceptFileOpen(const QString &, HistoryItem *) {
	return false;
}

bool HasUiHook(const QString &) {
	return false;
}

int UiHookGeneration() {
	return 0;
}

void RefreshInterface() {
}

rpl::producer<> InterfaceChanges() {
	return rpl::never<>();
}

void EditRecordedFrame(int16 *, int) {
}

QJsonObject ChatHeaderLayout(PeerData *, QJsonObject input) {
	return input;
}

void NotifyPlayback(bool, HistoryItem *, uint64, int64, int64, bool, bool) {
}

std::optional<int64> PlaylistNeighbor(HistoryItem *, int, bool, bool) {
	return std::nullopt;
}

std::optional<double> FilterPlayerSeek(HistoryItem *, double) {
	return std::nullopt;
}

void NotifyPlayerShown(bool) {
}

QJsonObject UpdatePlayerLayout(QJsonObject layout) {
	return layout;
}

bool PlayerTouch(QJsonObject) {
	return false;
}

QJsonObject PlayerDisplay(
		const QString &,
		const QString &,
		int64,
		int64,
		bool) {
	return {};
}

void RegisterComposeField(
		QObject *,
		Fn<QString()>,
		Fn<void(const QString &, bool)>,
		Fn<QJsonObject()>,
		Fn<bool(const QString &, int64)>) {
}

std::vector<std::pair<int, QString>> PlayerMenuItems() {
	return {};
}

void PlayerMenuClick(int) {
}

std::optional<QString> UiHookText(
		const QString &,
		HistoryItem *,
		PeerData *,
		const QString &) {
	return std::nullopt;
}

QJsonObject MessageLayout(not_null<HistoryItem*>) {
	return {};
}

TextWithEntities VoiceTranscription(not_null<HistoryItem*>, const QString &text) {
	return { text };
}

bool InterceptClientEvent(const QString &, HistoryItem *, QJsonObject) {
	return false;
}

QJsonObject RunSite(const QString &, QJsonObject, HistoryItem *) {
	return {};
}

bool SiteCancelled(const QString &, QJsonObject, HistoryItem *) {
	return false;
}

void NotifySite(const QString &, QJsonObject, HistoryItem *) {
}

QJsonValue SiteValue(
		const QString &,
		const QJsonValue &value,
		QJsonObject,
		HistoryItem *) {
	return value;
}

std::vector<not_null<HistoryItem*>> LoadedItems(not_null<History*>, int) {
	return {};
}

void SetSelection(int64, const std::vector<FullMsgId> &) {
}

void FillSendMenuExtra(not_null<Ui::PopupMenu*>) {
}

int64 DialogId(not_null<PeerData*> peer) {
	return peer->id.value;
}

int64 CurrentDialogId() {
	return 0;
}

rpl::producer<> listChanges() {
	return rpl::never<>();
}

rpl::producer<QString> settingsChanges() {
	return rpl::never<QString>();
}

rpl::producer<> FilterTabsChanges() {
	return rpl::never<>();
}

QJsonObject FilterTabsEvent(QJsonObject) {
	return {};
}

rpl::producer<QJsonObject> ViewerCommands() {
	return rpl::never<QJsonObject>();
}

QJsonArray ViewerEvent(QJsonObject, HistoryItem *) {
	return {};
}

rpl::producer<QJsonObject> MentionUpdates() {
	return rpl::never<QJsonObject>();
}

QJsonObject MentionEvent(const QJsonObject &) {
	return {};
}

void notifyListChanged() {
}

void FillPluginsPage(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*>) {
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(RuntimeError()),
			st::boxDividerLabel),
		st::defaultBoxDividerLabelPadding);
}

void ShowPluginsWindow(not_null<Window::SessionController*>) {
}

void ShowPluginSettings(not_null<Window::SessionController*>, const QString &) {
}

void ShowInstallBox(
		not_null<Window::SessionController*>,
		const QString &,
		bool) {
}

void ChooseAndInstall(not_null<Window::SessionController*>) {
}

void SharePluginFile(not_null<Window::SessionController*>, const QString &) {
}

void ShowPermissionAlert(
		not_null<Window::SessionController*>,
		const QJsonObject &,
		Fn<void(QJsonValue)> answer) {
	if (answer) {
		answer(false);
	}
}

const style::icon *PluginMenuIcon(const QString &) {
	return nullptr;
}

void AddChatSubmenu(const Ui::Menu::MenuCallback &, not_null<PeerData*>) {
}

void AddProfileSubmenu(const Ui::Menu::MenuCallback &, not_null<PeerData*>) {
}

void AddDrawerMenuItems(const AddMenuItem &) {
}

void AddMessageMenuItems(not_null<Ui::PopupMenu*>, not_null<HistoryItem*>) {
}

} // namespace Exd::Plugins
