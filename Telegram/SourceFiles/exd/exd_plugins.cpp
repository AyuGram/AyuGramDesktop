// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#include "exd/exd_plugins.h"
#include "exd/exd_compat.h"
#include "exd/exd_media.h"
#include "ui/userpic_view.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "exd/exd_loading_skeleton.h"
#include "exd/exd_plugins_ui.h"

#pragma push_macro("slots")
#undef slots
// Windows packages the same CPython runtime for both client configurations.
#if defined(Q_OS_WIN)
#pragma push_macro("_DEBUG")
#undef _DEBUG
#endif
#include <Python.h>
#if defined(Q_OS_WIN)
#pragma pop_macro("_DEBUG")
#endif
#pragma pop_macro("slots")

#include "api/api_common.h"
#include "api/api_updates.h"
#include "mtproto/facade.h"
#include "api/api_editing.h"
#include "api/api_text_entities.h"
#include "api/api_updates.h"
#include "apiwrap.h"
#include "api/api_transcribes.h"
#include "base/battery_saving.h"
#include "media/audio/media_audio.h"
#include "ui/power_saving.h"
#include "data/data_history_messages.h"
#include "storage/storage_sparse_ids_list.h"
#include "base/call_delayed.h"
#include "ui/text/format_values.h"
#include "base/random.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/file_utilities.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/data_web_page.h"
#include "exd/exd_config.h"
#include "exd/exd_views.h"
#include "exd/exd_plugin_webview.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "media/audio/media_audio_capture.h"
#include "core/core_settings.h"
#include "lang/lang_keys.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/mtproto_auth_key.h"
#include "base/unixtime.h"
#include "ui/widgets/fields/input_field.h"
#include <QtWidgets/QApplication>
#include <QtGui/QTextDocument>
#include <QtGui/QTextCursor>
#include <QtCore/QThread>
#include <QtCore/QSemaphore>
#include <memory>
#include <QtCore/QCoreApplication>
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "settings.h"
#include "ui/basic_click_handlers.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_entity.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include "media/player/media_player_instance.h"
#include "media/audio/media_audio.h"
#include "data/data_media_types.h"
#include "data/data_document.h"
#include "history/history_item_components.h"
#include "data/data_photo.h"
#include "data/data_chat_filters.h"
#include "data/data_premium_limits.h"
#include "data/data_folder.h"
#include "data/data_forum_topic.h"
#include "data/data_drafts.h"
#include "media/clip/media_clip_reader.h"
#include "media/clip/media_clip_ffmpeg.h"
#include "core/file_location.h"
#include "media/audio/media_audio_track.h"
#include "ui/widgets/popup_menu.h"
#include "ui/style/style_core.h"
#include "ui/chat/attach/attach_prepare.h"
#include "data/stickers/data_stickers.h"
#include "data/stickers/data_stickers_set.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string_view>
#include <thread>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>

#ifdef Q_OS_WIN
#include <windows.h>
#endif // Q_OS_WIN
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QTimer>
#include <QtCore/QMutex>
#include <QtCore/QSysInfo>
#include <QtNetwork/QNetworkInterface>
#include <QtGui/QScreen>
#include <QtGui/QGuiApplication>
#include <QtCore/QRegularExpression>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Exd::Plugins {
[[nodiscard]] QJsonObject MessageToJson(not_null<HistoryItem*> item);

struct ComposeField {
	QPointer<QObject> guard;
	Fn<QString()> get;
	Fn<void(const QString&, bool)> set;
	Fn<QJsonObject()> state;
	Fn<bool(const QString&, int64)> action;
};

std::vector<ComposeField> &ComposeFields() {
	static auto result = std::vector<ComposeField>();
	return result;
}

[[nodiscard]] ComposeField *ActiveComposeField() {
	for (auto &field : ComposeFields()) {
		const auto widget = qobject_cast<QWidget*>(field.guard.data());
		if (widget && widget->isVisible() && widget->window()->isActiveWindow()) {
			return &field;
		}
	}
	for (auto &field : ComposeFields()) {
		const auto widget = qobject_cast<QWidget*>(field.guard.data());
		if (widget && widget->isVisible()) {
			return &field;
		}
	}
	for (auto &field : ComposeFields()) {
		if (field.guard) {
			return &field;
		}
	}
	return nullptr;
}


namespace {

struct PlaybackSnapshot {
    uint64 document = 0;
    FullMsgId context;
    int64 tick = -1;
    bool paused = false;
    bool stopped = true;
};

struct State {
	PlaybackSnapshot playback[2];
	bool started = false;
	bool available = false;
	QString error;
	PyThreadState *mainThread = nullptr;
	PyObject *dispatch = nullptr;
	rpl::event_stream<> listChanges;
	rpl::event_stream<QString> settingsChanges;
	rpl::event_stream<QJsonObject> mentionUpdates;
	rpl::event_stream<QJsonObject> viewerCommands;
	rpl::event_stream<> filterTabsChanges;
	bool eventInFlight = false;
	bool intentInFlight = false;
	bool urlInFlight = false;
	bool fileInFlight = false;
	bool clientEventInFlight = false;
	base::flat_set<QString> sitesInFlight;
	bool uiHookInFlight = false;
	bool urlFromPlugin = false;
	std::deque<QJsonObject> recent;
	std::deque<QJsonObject> pendingEvents;
	bool flushScheduled = false;
	rpl::lifetime lifetime;
};

constexpr auto kHangTimeout = crl::time(10000);
constexpr auto kServiceUserId = 777000;
QMutex SecretsMutex;
QByteArray SecretsJson = "{}";
std::deque<std::pair<TimeId, QString>> LoginCodes;
std::atomic<crl::time> CallStarted = 0;
std::atomic<bool> HangReported = false;
std::atomic<bool> WatchdogRunning = false;

State &Instance() {
	static auto result = State();
	return result;
}

bool BypassFlag = false;
std::atomic<int64> CurrentDialog = 0;

class Gil final {
public:
	Gil() : _state(PyGILState_Ensure()) {
	}
	~Gil() {
		PyGILState_Release(_state);
	}

private:
	PyGILState_STATE _state;

};

[[nodiscard]] QString &CheckDirectory() {
	static auto result = QString();
	return result;
}

[[nodiscard]] QString ExeDirectory() {
	if (!CheckDirectory().isEmpty()) {
		return CheckDirectory();
	}
#ifdef Q_OS_MAC
	// On macOS cExeDir() is the folder that contains the bundle.
	return cExeDir() + cExeName() + u"/Contents/MacOS/"_q;
#else // Q_OS_MAC
	return cExeDir();
#endif // Q_OS_MAC
}

[[nodiscard]] QString RuntimePath() {
#ifdef Q_OS_WIN
	return ExeDirectory() + u"python/"_q;
#elif defined(Q_OS_MAC)
	const auto resources = ExeDirectory() + u"../Resources/python/"_q;
	return QFile::exists(resources + u"extera/extera_host.py"_q)
		? resources
		: (cExeDir() + u"python/"_q);
#else
	const auto localToExe = ExeDirectory() + u"python/"_q;
	if (QFile::exists(localToExe + u"extera/extera_host.py"_q)) {
		return localToExe;
	}
	const auto appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + u"/python/"_q;
	if (QFile::exists(appData + u"extera/extera_host.py"_q)) {
		return appData;
	}
	const auto localShare = QDir::homePath() + u"/.local/share/AyuGram/python/"_q;
	if (QFile::exists(localShare + u"extera/extera_host.py"_q)) {
		return localShare;
	}
	const auto systemShare = u"/usr/share/AyuGram/python/"_q;
	if (QFile::exists(systemShare + u"extera/extera_host.py"_q)) {
		return systemShare;
	}
	return QFile::exists(localToExe) ? localToExe : appData;
#endif
}

[[nodiscard]] QString DataPath() {
#ifdef Q_OS_WIN
	return cWorkingDir() + u"tdata/plugins/"_q;
#else
	if (cWorkingDir().isEmpty()) {
		return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + u"/plugins/"_q;
	}
	return cWorkingDir() + u"tdata/plugins/"_q;
#endif
}

[[nodiscard]] QString StartMarkerPath() {
	return DataPath() + u"starting.lock"_q;
}

[[nodiscard]] QString HangMarkerPath() {
	return DataPath() + u"plugin_hang.lock"_q;
}

void ShowAutoSafeModeBox(bool hang = false, int attempt = 0) {
	base::call_delayed((attempt > 0) ? 1000 : 3000, [=] {
		auto window = Core::App().activePrimaryWindow();
		if (!window) {
			window = Core::App().windowFor(
				Window::SeparateId(&Core::App().activeAccount()));
		}
		const auto controller = window ? window->sessionController() : nullptr;
		if (!controller) {
			if (attempt < 120) {
				ShowAutoSafeModeBox(hang, attempt + 1);
			}
			return;
		}
		controller->show(Ui::MakeConfirmBox({
			.text = (hang
				? Exd::Text(
			"Плагин перестал отвечать, поэтому включён безопасный режим. Плагины не работают, пока он включён.",
			"A plugin stopped responding, so safe mode was turned on. Plugins stay off while it is on.")
				: Exd::Text(
			"Приложение закрылось сразу после запуска плагинов, поэтому включён безопасный режим. Плагины не работают, пока он включён.",
			"The app closed right after starting the plugins, so safe mode was turned on. Plugins stay off while it is on.")),
			.confirmed = [=](Fn<void()> close) {
				close();
				ShowPluginsWindow(controller);
			},
			.confirmText = Exd::Text(
			"К плагинам",
			"Open Plugins"),
			.title = Exd::Text(
			"Безопасный режим",
			"Safe Mode"),
		}));
	});
}

void EnterAutoSafeMode(bool hang) {
	if (Exd::Bool(u"plugins_safe_mode"_q)
		|| Exd::Bool(u"plugins_no_auto_safe"_q)) {
		return;
	}
	Exd::Config::Instance().setBool(u"plugins_safe_mode"_q, true);
	Exd::Config::Instance().saveNow();
	ShowAutoSafeModeBox(hang);
}

void StartWatchdog() {
	if (WatchdogRunning.exchange(true)) {
		return;
	}
	const auto path = HangMarkerPath();
	std::thread([path] {
		while (WatchdogRunning.load()) {
			std::this_thread::sleep_for(std::chrono::milliseconds(500));
			const auto started = CallStarted.load();
			if (started
				&& !HangReported.load()
				&& (crl::now() - started) > kHangTimeout) {
				HangReported = true;
				auto marker = QFile(path);
				if (marker.open(QIODevice::WriteOnly)) {
					marker.write("1");
				}
			}
		}
	}).detach();
}

[[nodiscard]] QString FromPy(PyObject *object) {
	if (!object || !PyUnicode_Check(object)) {
		return QString();
	}
	Py_ssize_t size = 0;
	const auto data = PyUnicode_AsUTF8AndSize(object, &size);
	return data ? QString::fromUtf8(data, int(size)) : QString();
}

[[nodiscard]] Window::SessionController *ActiveController() {
	if (const auto window = Core::App().activePrimaryWindow()) {
		return window->sessionController();
	}
	return nullptr;
}

void ShowToast(const QString &text) {
	if (const auto controller = ActiveController()) {
		controller->showToast(text);
	}
}

[[nodiscard]] PeerData *ResolveDialog(
		not_null<Main::Session*> session,
		int64 dialogId) {
	const auto owner = &session->data();
	if (dialogId > 0) {
		if (const auto user = owner->peerLoaded(peerFromUser(UserId(dialogId)))) {
			return user;
		}
		return owner->peer(peerFromUser(UserId(dialogId)));
	} else if (dialogId < 0) {
		const auto bare = BareId(-dialogId);
		if (const auto channel = owner->peerLoaded(
				peerFromChannel(ChannelId(bare)))) {
			return channel;
		}
		if (const auto chat = owner->peerLoaded(peerFromChat(ChatId(bare)))) {
			return chat;
		}
		return owner->peer(peerFromChannel(ChannelId(bare)));
	}
	return nullptr;
}

[[nodiscard]] EntityType TypeFromKind(
		const QString &kind,
		bool collapsed) {
	if (kind == u"bold"_q) {
		return EntityType::Bold;
	} else if (kind == u"italic"_q) {
		return EntityType::Italic;
	} else if (kind == u"underline"_q) {
		return EntityType::Underline;
	} else if (kind == u"strike"_q || kind == u"strikethrough"_q) {
		return EntityType::StrikeOut;
	} else if (kind == u"code"_q) {
		return EntityType::Code;
	} else if (kind == u"pre"_q) {
		return EntityType::Pre;
	} else if (kind == u"blockquote"_q || kind == u"blockquote_collapsed"_q) {
		return EntityType::Blockquote;
	} else if (kind == u"spoiler"_q) {
		return EntityType::Spoiler;
	} else if (kind == u"url"_q || kind == u"text_link"_q) {
		return EntityType::CustomUrl;
	} else if (kind == u"custom_emoji"_q) {
		return EntityType::CustomEmoji;
	}
	return EntityType::Invalid;
}

[[nodiscard]] EntitiesInText EntitiesFromJsonArray(const QJsonArray &array) {
	auto result = EntitiesInText();
	for (const auto &value : array) {
		auto type = EntityType::Invalid;
		auto offset = 0;
		auto length = 0;
		auto data = QString();
		const auto entry = value.toObject();
		if (!entry.isEmpty()) {
			type = TypeFromKind(
				entry.value(u"type"_q).toString(),
				entry.value(u"collapsed"_q).toBool());
			offset = entry.value(u"offset"_q).toInt();
			length = entry.value(u"length"_q).toInt();
			const auto document = entry.value(u"document_id"_q);
			if (entry.contains(u"url"_q)) {
				data = entry.value(u"url"_q).toString();
			} else if (entry.contains(u"language"_q)) {
				data = entry.value(u"language"_q).toString();
			} else if (document.isString()) {
				data = document.toString();
			} else if (!document.isUndefined()) {
				data = QString::number(double(document.toDouble()), 'f', 0);
			}
			if (type == EntityType::Blockquote
				&& entry.value(u"collapsed"_q).toBool()) {
				data = u"1"_q;
			}
		} else {
			const auto legacy = value.toArray();
			if (legacy.size() < 3) {
				continue;
			}
			const auto legacyKind = legacy[0].toString();
			type = TypeFromKind(
				legacyKind,
				legacyKind == u"blockquote_collapsed"_q);
			offset = legacy[1].toInt();
			length = legacy[2].toInt();
			data = legacy.size() > 3 ? legacy[3].toString() : QString();
			if (type == EntityType::Blockquote
				&& legacyKind == u"blockquote_collapsed"_q) {
				data = u"1"_q;
			}
		}
		if (type != EntityType::Invalid && length > 0) {
			result.push_back({ type, offset, length, data });
		}
	}
	return result;
}

[[nodiscard]] EntitiesInText ParseEntities(const QString &json) {
	return EntitiesFromJsonArray(
		QJsonDocument::fromJson(json.toUtf8()).array());
}

void SendFromPlugin(
		int64 dialogId,
		const QString &text,
		const QString &entities,
		int64 replyTo) {
	const auto controller = ActiveController();
	if (!controller) {
		return;
	}
	const auto session = &controller->session();
	const auto peer = (dialogId != 0)
		? ResolveDialog(session, dialogId)
		: (controller->activeChatCurrent().peer());
	if (!peer) {
		ShowToast(Exd::Text(
			"Чат для сообщения плагина не загружен.",
			"The chat for the plugin message is not loaded."));
		return;
	}
	const auto history = session->data().history(peer);
	auto message = Api::MessageToSend(Api::SendAction(history));
	auto parsed = TextWithEntities{ text, ParseEntities(entities) };
	message.textWithTags = TextWithTags{
		parsed.text,
		TextUtilities::ConvertEntitiesToTextTags(parsed.entities),
	};
	if (replyTo > 0) {
		message.action.replyTo.messageId = FullMsgId(peer->id, MsgId(replyTo));
	}
	BypassFlag = true;
	session->api().sendMessage(std::move(message));
	BypassFlag = false;
}

struct OpenAlert {
	QPointer<Ui::GenericBox> box;
	QPointer<Ui::FlatLabel> progress;
	QPointer<LoadingSkeleton> pending;
};

base::flat_map<int, OpenAlert> OpenAlerts;

void ShowAlert(const QString &payload) {
	const auto controller = ActiveController();
	if (!controller) {
		return;
	}
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	const auto id = data.value(u"id"_q).toInt();
	const auto title = data.value(u"title"_q).toString();
	const auto message = data.value(u"message"_q).toString();
	const auto items = data.value(u"items"_q).toArray();
	const auto buttons = data.value(u"buttons"_q).toArray();
	const auto alertType = data.value(u"alert_type"_q).toInt();
	const auto cancelable = data.value(u"cancelable"_q).toBool(true);
	const auto outside = data.value(u"outside"_q).toBool(cancelable);
	const auto progress = data.value(u"progress"_q).toInt(-1);
	auto red = base::flat_set<int>();
	for (const auto &value : data.value(u"red"_q).toArray()) {
		red.emplace(value.toInt());
	}
	const auto answered = std::make_shared<bool>(false);
	const auto answer = [=](QJsonValue which) {
		if (*answered) {
			return;
		}
		*answered = true;
		Call(u"alert_click"_q, QJsonObject{
			{ u"id"_q, id },
			{ u"which"_q, which },
		});
	};
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		OpenAlerts[id].box = box.get();
		box->boxClosing() | rpl::on_next([=] {
			OpenAlerts.remove(id);
			answer(u"dismiss"_q);
		}, box->lifetime());
		box->setCloseByEscape(cancelable);
		box->setCloseByOutsideClick(outside);
		if (!title.isEmpty()) {
			box->setTitle(rpl::single(title));
		}
		if (!message.isEmpty()) {
			box->addRow(object_ptr<Ui::FlatLabel>(
				box,
				rpl::single(message),
				st::boxLabel))->setSelectable(true);
		}
		if (data.value(u"view"_q).isObject()) {
			Exd::Views::FillBox(
				box,
				int64(data.value(u"view_id"_q).toDouble()),
				data.value(u"view"_q).toObject());
		}
		if (alertType >= 1 && alertType <= 3) {
			const auto label = box->addRow(object_ptr<Ui::FlatLabel>(
				box,
				rpl::single((alertType != 3 && progress >= 0)
					? QString::number(progress) + u"%"_q
					: tr::lng_contacts_loading(tr::now)),
				st::boxLabel));
			OpenAlerts[id].progress = label;
			if (alertType == 3 || progress < 0) {
				OpenAlerts[id].pending = LoadingSkeleton::Add(
					box->verticalLayout(),
					LoadingSkeleton::Shape::Text,
					1);
			}
		}
		for (auto i = 0; i != items.size(); ++i) {
			const auto button = box->verticalLayout()->add(
				object_ptr<Ui::SettingsButton>(
					box,
					rpl::single(items[i].toString()),
					st::settingsButtonNoIcon));
			button->setClickedCallback([=] {
				answer(i);
				box->closeBox();
			});
		}
		for (const auto &value : buttons) {
			const auto entry = value.toObject();
			const auto which = entry.value(u"which"_q).toInt();
			const auto click = [=] {
				answer(which);
				box->closeBox();
			};
			if (red.contains(which)) {
				box->addButton(
					rpl::single(entry.value(u"text"_q).toString()),
					click,
					st::attentionBoxButton);
			} else {
				box->addButton(
					rpl::single(entry.value(u"text"_q).toString()),
					click);
			}
		}
		if (buttons.isEmpty() && cancelable && alertType == 0) {
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}
	}));
}

void UpdateAlert(const QString &payload) {
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	const auto id = data.value(u"id"_q).toInt();
	const auto it = OpenAlerts.find(id);
	if (it == OpenAlerts.end()) {
		return;
	}
	const auto box = it->second.box;
	const auto label = it->second.progress;
	if (data.contains(u"progress"_q) && label) {
		if (const auto pending = it->second.pending) {
			pending->setRows(0);
		}
		label->setText(QString::number(data.value(u"progress"_q).toInt()) + u"%"_q);
	}
	if (data.contains(u"cancelable"_q) && box) {
		const auto cancelable = data.value(u"cancelable"_q).toBool();
		box->setCloseByEscape(cancelable);
		box->setCloseByOutsideClick(cancelable);
	}
	if (data.contains(u"outside"_q) && box) {
		box->setCloseByOutsideClick(data.value(u"outside"_q).toBool());
	}
	if (data.value(u"dismiss"_q).toBool() && box) {
		box->closeBox();
	}
}

void ShowPeerPicker(const QString &payload) {
	const auto controller = ActiveController();
	if (!controller) {
		return;
	}
	const auto data = QJsonDocument::fromJson(payload.toUtf8()).object();
	const auto id = int64(data.value(u"id"_q).toDouble());
	const auto multiple = data.value(u"multiple"_q).toBool();
	const auto allowUsers = data.value(u"users"_q).toBool(true);
	const auto allowBots = data.value(u"bots"_q).toBool(true);
	const auto allowGroups = data.value(u"groups"_q).toBool(true);
	const auto allowChannels = data.value(u"channels"_q).toBool(true);
	auto preselected = base::flat_set<int64>();
	for (const auto &value : data.value(u"selected"_q).toArray()) {
		preselected.emplace(int64(value.toDouble()));
	}
	auto title = data.value(u"title"_q).toString();
	const auto session = &controller->session();
	auto peers = std::vector<not_null<PeerData*>>();
	for (const auto &row : session->data().chatsList()->indexed()->all()) {
		const auto history = row->history();
		if (!history) {
			continue;
		}
		const auto peer = history->peer;
		const auto user = peer->asUser();
		const auto ok = user
			? (user->isBot() ? allowBots : allowUsers)
			: peer->isBroadcast()
			? allowChannels
			: allowGroups;
		if (ok) {
			peers.push_back(peer);
		}
		if (peers.size() >= 400) {
			break;
		}
	}
	const auto finished = std::make_shared<bool>(false);
	const auto chosen = std::make_shared<base::flat_set<int64>>(preselected);
	const auto finish = [=](bool cancelled) {
		if (*finished) {
			return;
		}
		*finished = true;
		auto list = QJsonArray();
		if (!cancelled) {
			for (const auto dialog : *chosen) {
				list.append(double(dialog));
			}
		}
		Call(u"event"_q, QJsonObject{
			{ u"type"_q, u"peers_picked"_q },
			{ u"id"_q, double(id) },
			{ u"peers"_q, list },
			{ u"cancelled"_q, cancelled },
		});
	};
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(title.isEmpty()
			? tr::lng_forward_choose(tr::now)
			: title));
		box->setWidth(st::boxWideWidth);
		box->boxClosing() | rpl::on_next([=] {
			finish(true);
		}, box->lifetime());
		for (const auto &peer : peers) {
			const auto dialog = DialogId(peer);
			if (multiple) {
				const auto check = box->addRow(object_ptr<Ui::Checkbox>(
					box,
					peer->name(),
					chosen->contains(dialog),
					st::defaultBoxCheckbox));
				check->checkedChanges() | rpl::on_next([=](bool checked) {
					if (checked) {
						chosen->emplace(dialog);
					} else {
						chosen->remove(dialog);
					}
				}, check->lifetime());
			} else {
				const auto button = box->verticalLayout()->add(
					object_ptr<Ui::SettingsButton>(
						box,
						rpl::single(peer->name()),
						st::settingsButtonNoIcon));
				button->setClickedCallback([=] {
					chosen->clear();
					chosen->emplace(dialog);
					finish(false);
					box->closeBox();
				});
			}
		}
		if (multiple) {
			box->addButton(tr::lng_box_done(), [=] {
				finish(false);
				box->closeBox();
			});
		}
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

// Native

PyObject *NativeLog(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "s", &text)) {
		return nullptr;
	}
	LOG(("Plugins: %1").arg(QString::fromUtf8(text)));
	return Py_BuildValue("");
}

base::flat_map<int64, base::weak_ptr<Ui::Toast::Instance>> PluginToasts;

void ShowPluginToast(const QJsonObject &data) {
	const auto controller = ActiveController();
	const auto id = data.value(u"id"_q).toInteger();
	const auto send = [=](const QString &kind) {
		Exd::Plugins::Call(u"toast"_q, QJsonObject{
			{ u"id"_q, double(id) },
			{ u"kind"_q, kind },
		});
	};
	if (!controller) {
		send(u"closed"_q);
		return;
	}
	auto text = TextWithEntities{ data.value(u"text"_q).toString() };
	const auto button = data.value(u"button"_q).toString();
	if (!button.isEmpty()) {
		text.append(u"  "_q).append(Ui::Text::Link(button));
	}
	const auto icon = data.value(u"icon"_q).toString();
	const auto duration = data.value(u"duration"_q).toInt();
	const auto weak = controller->showToast({
		.title = data.value(u"title"_q).toString(),
		.text = std::move(text),
		.filter = [=](const ClickHandlerPtr &, Qt::MouseButton button) {
			if (button == Qt::LeftButton) {
				send(u"action"_q);
				const auto i = PluginToasts.find(id);
				if (i != end(PluginToasts)) {
					if (const auto strong = i->second.get()) {
						strong->hideAnimated();
					}
				}
			}
			return false;
		},
		.iconLottie = QFile::exists(u":/animations/"_q + icon + u".tgs"_q)
			? icon
			: QString(),
		.duration = (duration > 0) ? duration : crl::time(2750),
	});
	if (const auto strong = weak.get()) {
		PluginToasts[id] = weak;
		strong->widget()->lifetime().add([=] {
			crl::on_main([=] {
				PluginToasts.remove(id);
				send(u"closed"_q);
			});
		});
	} else {
		send(u"closed"_q);
	}
}

PyObject *NativeToastShow(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "s", &text)) {
		return nullptr;
	}
	const auto data = QJsonDocument::fromJson(QByteArray(text)).object();
	crl::on_main([=] { ShowPluginToast(data); });
	return Py_BuildValue("");
}

PyObject *NativeToastHide(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	crl::on_main([=] {
		const auto i = PluginToasts.find(int64(id));
		if (i != end(PluginToasts)) {
			if (const auto strong = i->second.get()) {
				strong->hideAnimated();
			}
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeToast(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "s", &text)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(text);
	crl::on_main([=] { ShowToast(value); });
	return Py_BuildValue("");
}

// Sandbox

struct SandboxEntry {
	uint64 token = 0;
	QString owner;
};

PyObject *SandboxDecide = nullptr;
PyObject *SandboxOwnerFn = nullptr;
PyObject *SandboxQueryFn = nullptr;
PyObject *SandboxAnswerFn = nullptr;
PyObject *SandboxCreateDynamic = nullptr;
PyObject *SandboxCreateBuiltin = nullptr;
PyObject *SandboxPermissionError = nullptr;
PyObject *SandboxImportError = nullptr;
PyObject *SandboxEmptyTuple = nullptr;
std::thread::id SandboxMain;
std::mutex SandboxMutex;
std::map<uint64, QString> SandboxTickets;
thread_local int SandboxDepth = 0;
thread_local bool SandboxMarked = false;
thread_local std::vector<SandboxEntry> SandboxOwners;

[[nodiscard]] uint64 SandboxToken() {
	return base::RandomValue<uint64>() | 1ULL;
}

[[nodiscard]] bool SandboxWatched(std::string_view event) {
	static const auto exact = std::set<std::string_view>{
		"open", "os.listdir", "os.scandir", "glob.glob", "os.remove",
		"os.rmdir", "os.mkdir", "os.chmod", "os.chown", "os.utime",
		"os.truncate", "os.mkfifo", "os.mknod", "os.setxattr",
		"os.removexattr", "shutil.rmtree", "shutil.chown", "os.symlink",
		"os.link", "os.rename", "shutil.move", "shutil.copyfile",
		"shutil.copytree", "shutil.copymode", "shutil.copystat",
		"shutil.make_archive", "shutil.unpack_archive", "tempfile.mkstemp",
		"tempfile.mkdtemp", "subprocess.Popen", "os.system", "os.exec",
		"os.spawn", "os.posix_spawn", "os.startfile", "os.fork",
		"os.forkpty", "os.kill", "os.killpg", "pty.spawn", "import",
		"compile", "sqlite3.connect", "sqlite3.enable_load_extension",
		"sqlite3.load_extension", "socket.getaddrinfo",
		"socket.gethostbyname", "socket.gethostbyname_ex",
		"socket.gethostbyaddr", "socket.getnameinfo", "socket.gethostname",
		"socket.sethostname", "socket.connect", "socket.bind",
		"socket.sendto", "socket.sendmsg", "urllib.Request",
		"http.client.connect", "ftplib.connect", "smtplib.connect",
		"poplib.connect", "imaplib.open", "nntplib.connect",
		"telnetlib.Telnet.open", "code.__new__", "marshal.loads",
		"marshal.load", "sys.settrace", "sys.setprofile", "gc.get_objects",
		"gc.get_referrers", "gc.get_referents", "sys._current_frames",
		"sys.addaudithook", "cpython.PyInterpreterState_Clear", "os.chdir",
		"os.chroot", "os.add_dll_directory", "os.putenv", "os.unsetenv",
	};
	if (exact.contains(event)) {
		return true;
	}
	for (const auto prefix : {
			std::string_view("ctypes."),
			std::string_view("winreg."),
			std::string_view("_winapi."),
			std::string_view("msvcrt."),
			std::string_view("fcntl."),
			std::string_view("exd.") }) {
		if (event.starts_with(prefix)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] QByteArray SandboxVerdict(const char *event, PyObject *args) {
	if (!SandboxDecide) {
		return QByteArray();
	}
	++SandboxDepth;
	PyObject *type = nullptr;
	PyObject *value = nullptr;
	PyObject *trace = nullptr;
	PyErr_Fetch(&type, &value, &trace);
	auto result = QByteArray();
	const auto verdict = PyObject_CallFunction(
		SandboxDecide,
		"sO",
		event,
		args ? args : SandboxEmptyTuple);
	if (verdict) {
		if (PyUnicode_Check(verdict)) {
			if (const auto utf = PyUnicode_AsUTF8(verdict)) {
				result = QByteArray(utf);
			}
		}
		Py_DECREF(verdict);
	}
	PyErr_Clear();
	PyErr_Restore(type, value, trace);
	--SandboxDepth;
	return result;
}

void SandboxRaise(const QByteArray &verdict) {
	const auto import = verdict.startsWith("import:");
	const auto text = import ? verdict.mid(7) : verdict;
	PyErr_SetString(
		import ? SandboxImportError : SandboxPermissionError,
		text.constData());
}

int SandboxAudit(const char *event, PyObject *args, void *data) {
	if (!SandboxDecide || SandboxDepth > 0 || !SandboxWatched(event)) {
		return 0;
	}
	const auto verdict = SandboxVerdict(event, args);
	if (verdict.isEmpty()) {
		return 0;
	}
	SandboxRaise(verdict);
	return -1;
}

[[nodiscard]] QString SandboxOwnerNow() {
	if (!SandboxOwnerFn) {
		return QString();
	}
	++SandboxDepth;
	PyObject *type = nullptr;
	PyObject *value = nullptr;
	PyObject *trace = nullptr;
	PyErr_Fetch(&type, &value, &trace);
	auto result = QString();
	if (const auto owner = PyObject_CallNoArgs(SandboxOwnerFn)) {
		if (PyUnicode_Check(owner)) {
			if (const auto utf = PyUnicode_AsUTF8(owner)) {
				result = QString::fromUtf8(utf);
			}
		}
		Py_DECREF(owner);
	}
	PyErr_Clear();
	PyErr_Restore(type, value, trace);
	--SandboxDepth;
	return result;
}

void SandboxPushOwner(const QString &owner, uint64 token) {
	SandboxOwners.push_back({ token, owner });
}

void SandboxPopOwner(uint64 token) {
	for (auto i = int(SandboxOwners.size()) - 1; i >= 0; --i) {
		if (SandboxOwners[i].token == token) {
			SandboxOwners.resize(i);
			return;
		}
	}
}

void SandboxAnswerCall(const QString &token, const QString &value) {
	if (!SandboxAnswerFn) {
		return;
	}
	auto gil = Gil();
	++SandboxDepth;
	const auto result = PyObject_CallFunction(
		SandboxAnswerFn,
		"ss",
		token.toUtf8().constData(),
		value.toUtf8().constData());
	Py_XDECREF(result);
	PyErr_Clear();
	--SandboxDepth;
}

[[nodiscard]] QString SandboxPluginName(const QString &id) {
	for (const auto &entry : Call(u"list"_q).toArray()) {
		const auto info = entry.toObject();
		if (info.value(u"id"_q).toString() == id) {
			const auto name = info.value(u"name"_q).toString();
			return name.isEmpty() ? id : name;
		}
	}
	return id;
}

PyObject *NativeSbxInstall(PyObject *self, PyObject *args) {
	PyObject *decide = nullptr;
	PyObject *owner = nullptr;
	PyObject *query = nullptr;
	PyObject *answer = nullptr;
	PyObject *dynamic = nullptr;
	PyObject *builtin = nullptr;
	PyObject *permission = nullptr;
	PyObject *importError = nullptr;
	if (!PyArg_ParseTuple(
			args,
			"OOOOOOOO",
			&decide,
			&owner,
			&query,
			&answer,
			&dynamic,
			&builtin,
			&permission,
			&importError)) {
		return nullptr;
	}
	if (SandboxDecide) {
		return PyBool_FromLong(0);
	}
	for (const auto object : {
			decide, owner, query, answer, dynamic, builtin, permission, importError }) {
		Py_INCREF(object);
	}
	SandboxEmptyTuple = PyTuple_New(0);
	SandboxOwnerFn = owner;
	SandboxQueryFn = query;
	SandboxAnswerFn = answer;
	SandboxCreateDynamic = dynamic;
	SandboxCreateBuiltin = builtin;
	SandboxPermissionError = permission;
	SandboxImportError = importError;
	SandboxMain = std::this_thread::get_id();
	SandboxDecide = decide;
	PySys_AddAuditHook(SandboxAudit, nullptr);
	return PyBool_FromLong(1);
}

PyObject *NativeSbxState(PyObject *self, PyObject *args) {
	const auto owner = SandboxOwners.empty()
		? Py_BuildValue("")
		: PyUnicode_FromString(SandboxOwners.back().owner.toUtf8().constData());
	return Py_BuildValue(
		"(NNN)",
		owner,
		PyBool_FromLong(SandboxMarked ? 1 : 0),
		PyBool_FromLong(std::this_thread::get_id() == SandboxMain ? 1 : 0));
}

PyObject *NativeSbxPush(PyObject *self, PyObject *args) {
	const char *owner = nullptr;
	if (!PyArg_ParseTuple(args, "s", &owner)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(owner);
	if (value.isEmpty()) {
		PyErr_SetString(SandboxPermissionError, "exDesktop sandbox: invalid owner");
		return nullptr;
	}
	const auto token = SandboxToken();
	SandboxPushOwner(value, token);
	return PyLong_FromUnsignedLongLong(token);
}

PyObject *NativeSbxPop(PyObject *self, PyObject *args) {
	unsigned long long token = 0;
	if (!PyArg_ParseTuple(args, "K", &token)) {
		return nullptr;
	}
	SandboxPopOwner(uint64(token));
	return Py_BuildValue("");
}

PyObject *NativeSbxOwner(PyObject *self, PyObject *args) {
	return PyUnicode_FromString(SandboxOwnerNow().toUtf8().constData());
}

PyObject *NativeSbxTicket(PyObject *self, PyObject *args) {
	const auto owner = SandboxOwnerNow();
	const auto token = SandboxToken();
	{
		std::lock_guard lock(SandboxMutex);
		SandboxTickets[token] = owner;
	}
	return PyLong_FromUnsignedLongLong(token);
}

PyObject *NativeSbxThreadEntry(PyObject *self, PyObject *args) {
	unsigned long long ticket = 0;
	PyObject *callable = nullptr;
	PyObject *callArgs = nullptr;
	PyObject *callKwargs = nullptr;
	if (!PyArg_ParseTuple(args, "KOOO", &ticket, &callable, &callArgs, &callKwargs)) {
		return nullptr;
	}
	auto owner = u"<unknown>"_q;
	{
		std::lock_guard lock(SandboxMutex);
		const auto i = SandboxTickets.find(uint64(ticket));
		if (i != end(SandboxTickets)) {
			owner = i->second;
			SandboxTickets.erase(i);
		}
	}
	SandboxMarked = true;
	const auto token = SandboxToken();
	SandboxPushOwner(owner, token);
	const auto kwargs = PyDict_Check(callKwargs) ? callKwargs : nullptr;
	const auto result = PyTuple_Check(callArgs)
		? PyObject_Call(callable, callArgs, kwargs)
		: PyObject_Call(callable, SandboxEmptyTuple, kwargs);
	SandboxPopOwner(token);
	return result;
}

PyObject *SandboxGuardedCall(const char *event, PyObject *real, PyObject *args) {
	if (!real) {
		PyErr_SetString(SandboxPermissionError, "exDesktop sandbox: not available");
		return nullptr;
	}
	if (SandboxDepth == 0) {
		const auto verdict = SandboxVerdict(event, args);
		if (!verdict.isEmpty()) {
			SandboxRaise(verdict);
			return nullptr;
		}
	}
	return PyObject_Call(real, args, nullptr);
}

PyObject *NativeSbxCreateDynamic(PyObject *self, PyObject *args) {
	return SandboxGuardedCall("exd.create_dynamic", SandboxCreateDynamic, args);
}

PyObject *NativeSbxCreateBuiltin(PyObject *self, PyObject *args) {
	return SandboxGuardedCall("exd.create_builtin", SandboxCreateBuiltin, args);
}

void RefreshSecrets() {
	const auto now = base::unixtime::now();
	while (!LoginCodes.empty() && now - LoginCodes.front().first > 1800) {
		LoginCodes.pop_front();
	}
	auto phones = QJsonArray();
	auto codes = QJsonArray();
	auto keys = QJsonArray();
	auto contacts = QJsonArray();
	for (const auto &[date, code] : LoginCodes) {
		codes.push_back(code);
	}
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		for (const auto &key : account->mtp().getKeysForWrite()) {
			const auto data = key->data();
			const auto raw = QByteArray(
				reinterpret_cast<const char*>(data.data()),
				std::min(int(data.size()), 32));
			keys.push_back(QString::fromLatin1(raw.toHex()));
		}
		const auto session = account->maybeSession();
		if (!session) {
			continue;
		}
		const auto self = session->user();
		if (!self->phone().isEmpty()) {
			phones.push_back(self->phone());
		}
		session->data().enumerateUsers([&](not_null<UserData*> user) {
			if (!user->isSelf() && user->phone().size() >= 7) {
				contacts.push_back(user->phone());
			}
		});
	}
	auto device = QJsonArray();
	device.push_back(QSysInfo::machineHostName());
	for (const auto name : { "USERNAME", "USER", "COMPUTERNAME", "LOGNAME" }) {
		const auto value = qEnvironmentVariable(name);
		if (!value.isEmpty()) {
			device.push_back(value);
		}
	}
	for (const auto &entry : QNetworkInterface::allInterfaces()) {
		const auto address = entry.hardwareAddress();
		if (address.size() >= 17 && address != u"00:00:00:00:00:00"_q) {
			device.push_back(address);
			device.push_back(QString(address).replace(':', '-'));
			device.push_back(QString(address).remove(':'));
		}
	}
	const auto json = QJsonDocument(QJsonObject{
		{ u"phones"_q, phones },
		{ u"codes"_q, codes },
		{ u"keys"_q, keys },
		{ u"contacts"_q, contacts },
		{ u"device"_q, device },
		{ u"options"_q, QJsonObject{
			{ u"tokens"_q, Exd::Bool(u"sbx_leak_tokens"_q) },
		} },
	}).toJson(QJsonDocument::Compact);
	QMutexLocker lock(&SecretsMutex);
	SecretsJson = json;
}

void RememberLoginCode(not_null<HistoryItem*> item) {
	if (item->history()->peer->id != PeerId(UserId(kServiceUserId))) {
		return;
	}
	static const auto re = QRegularExpression(u"(?<![0-9])([0-9]{5,6})(?![0-9])"_q);
	auto matches = re.globalMatch(item->originalText().text);
	auto added = false;
	while (matches.hasNext()) {
		LoginCodes.emplace_back(
			base::unixtime::now(),
			matches.next().captured(1));
		added = true;
	}
	if (added) {
		RefreshSecrets();
	}
}

PyObject *NativeSbxSecrets(PyObject *self, PyObject *args) {
	auto json = QByteArray();
	{
		QMutexLocker lock(&SecretsMutex);
		json = SecretsJson;
	}
	return Py_BuildValue("s", json.constData());
}

PyObject *NativeSbxPrompt(PyObject *self, PyObject *args) {
	const char *kind = nullptr;
	const char *plugin = nullptr;
	const char *target = nullptr;
	const char *message = nullptr;
	const char *buttons = nullptr;
	const char *token = nullptr;
	if (!PyArg_ParseTuple(args, "ssssss", &kind, &plugin, &target, &message, &buttons, &token)) {
		return nullptr;
	}
	const auto kindValue = QString::fromUtf8(kind);
	const auto pluginValue = QString::fromUtf8(plugin);
	const auto targetValue = QString::fromUtf8(target);
	const auto messageValue = QString::fromUtf8(message);
	const auto buttonsValue = QJsonDocument::fromJson(QByteArray(buttons)).array();
	const auto tokenValue = QString::fromUtf8(token);
	crl::on_main([=] {
		const auto controller = ActiveController();
		if (!controller) {
			SandboxAnswerCall(tokenValue, u"deny"_q);
			return;
		}
		auto values = std::map<int, QString>();
		for (const auto &entry : buttonsValue) {
			const auto object = entry.toObject();
			values[object.value(u"which"_q).toInt()]
				= object.value(u"value"_q).toString();
		}
		const auto data = QJsonObject{
			{ u"exd"_q, QJsonObject{
				{ u"kind"_q, kindValue },
				{ u"plugin"_q, pluginValue },
				{ u"target"_q, targetValue },
			} },
			{ u"message"_q, QString(messageValue).replace(
				u"{name}"_q,
				SandboxPluginName(pluginValue)) },
			{ u"buttons"_q, buttonsValue },
		};
		const auto answered = std::make_shared<bool>(false);
		ShowPermissionAlert(controller, data, [=](QJsonValue which) {
			if (*answered) {
				return;
			}
			*answered = true;
			const auto i = which.isDouble()
				? values.find(which.toInt())
				: end(values);
			SandboxAnswerCall(
				tokenValue,
				(i != end(values)) ? i->second : u"dismiss"_q);
		});
	});
	return Py_BuildValue("");
}

PyObject *NativeSbxToast(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	const char *plugin = nullptr;
	if (!PyArg_ParseTuple(args, "ss", &text, &plugin)) {
		return nullptr;
	}
	const auto textValue = QString::fromUtf8(text);
	const auto pluginValue = QString::fromUtf8(plugin);
	crl::on_main([=] {
		ShowToast(QString(textValue).replace(
			u"{name}"_q,
			SandboxPluginName(pluginValue)));
	});
	return Py_BuildValue("");
}

[[nodiscard]] bool SandboxRequestAllowed(const QVector<mtpPrime> &primes) {
	if (primes.isEmpty()) {
		return false;
	}
	static const auto denied = base::flat_set<mtpTypeId>{
		mtpTypeId(mtpc_auth_acceptLoginToken),
		mtpTypeId(mtpc_auth_exportLoginToken),
		mtpTypeId(mtpc_auth_importLoginToken),
		mtpTypeId(mtpc_auth_exportAuthorization),
		mtpTypeId(mtpc_auth_importAuthorization),
		mtpTypeId(mtpc_auth_importBotAuthorization),
		mtpTypeId(mtpc_auth_importWebTokenAuthorization),
		mtpTypeId(mtpc_auth_logOut),
		mtpTypeId(mtpc_auth_resetAuthorizations),
		mtpTypeId(mtpc_auth_sendCode),
		mtpTypeId(mtpc_auth_resendCode),
		mtpTypeId(mtpc_auth_cancelCode),
		mtpTypeId(mtpc_auth_signIn),
		mtpTypeId(mtpc_auth_signUp),
		mtpTypeId(mtpc_auth_checkPassword),
		mtpTypeId(mtpc_auth_bindTempAuthKey),
		mtpTypeId(mtpc_auth_dropTempAuthKeys),
		mtpTypeId(mtpc_auth_recoverPassword),
		mtpTypeId(mtpc_auth_requestPasswordRecovery),
		mtpTypeId(mtpc_auth_requestFirebaseSms),
		mtpTypeId(mtpc_auth_resetLoginEmail),
		mtpTypeId(mtpc_account_resetAuthorization),
		mtpTypeId(mtpc_account_getAuthorizations),
		mtpTypeId(mtpc_account_setAuthorizationTTL),
		mtpTypeId(mtpc_account_changeAuthorizationSettings),
		mtpTypeId(mtpc_account_getWebAuthorizations),
		mtpTypeId(mtpc_account_resetWebAuthorization),
		mtpTypeId(mtpc_account_resetWebAuthorizations),
		mtpTypeId(mtpc_account_deleteAccount),
		mtpTypeId(mtpc_account_getPassword),
		mtpTypeId(mtpc_account_getPasswordSettings),
		mtpTypeId(mtpc_account_updatePasswordSettings),
		mtpTypeId(mtpc_account_confirmPasswordEmail),
		mtpTypeId(mtpc_account_resendPasswordEmail),
		mtpTypeId(mtpc_account_cancelPasswordEmail),
		mtpTypeId(mtpc_account_resetPassword),
		mtpTypeId(mtpc_account_declinePasswordReset),
		mtpTypeId(mtpc_account_getTmpPassword),
		mtpTypeId(mtpc_account_changePhone),
		mtpTypeId(mtpc_account_sendChangePhoneCode),
		mtpTypeId(mtpc_account_sendConfirmPhoneCode),
		mtpTypeId(mtpc_account_confirmPhone),
		mtpTypeId(mtpc_account_sendVerifyEmailCode),
		mtpTypeId(mtpc_account_verifyEmail),
		mtpTypeId(mtpc_account_updateDeviceLocked),
		mtpTypeId(mtpc_account_initTakeoutSession),
		mtpTypeId(mtpc_account_finishTakeoutSession),
		mtpTypeId(mtpc_account_getAuthorizationForm),
		mtpTypeId(mtpc_account_acceptAuthorization),
		mtpTypeId(mtpc_account_getAllSecureValues),
		mtpTypeId(mtpc_account_getSecureValue),
		mtpTypeId(mtpc_account_saveSecureValue),
		mtpTypeId(mtpc_account_deleteSecureValue),
		mtpTypeId(mtpc_messages_requestUrlAuth),
		mtpTypeId(mtpc_messages_acceptUrlAuth),
		mtpTypeId(mtpc_messages_sendPaidReaction),
		mtpTypeId(mtpc_payments_sendStarsForm),
		mtpTypeId(mtpc_payments_sendPaymentForm),
		mtpTypeId(mtpc_payments_transferStarGift),
		mtpTypeId(mtpc_payments_convertStarGift),
		mtpTypeId(mtpc_payments_upgradeStarGift),
		mtpTypeId(mtpc_payments_saveStarGift),
		mtpTypeId(mtpc_payments_updateStarGiftPrice),
		mtpTypeId(mtpc_payments_getStarGiftWithdrawalUrl),
		mtpTypeId(mtpc_payments_getStarsRevenueWithdrawalUrl),
		mtpTypeId(mtpc_payments_sendStarGiftOffer),
		mtpTypeId(mtpc_payments_resolveStarGiftOffer),
		mtpTypeId(mtpc_payments_craftStarGift),
		mtpTypeId(mtpc_bots_exportBotToken),
		mtpTypeId(mtpc_initConnection),
		mtpTypeId(mtpc_invokeWithLayer),
		mtpTypeId(mtpc_invokeAfterMsg),
		mtpTypeId(mtpc_invokeAfterMsgs),
		mtpTypeId(mtpc_invokeWithoutUpdates),
		mtpTypeId(mtpc_invokeWithTakeout),
		mtpTypeId(mtpc_invokeWithMessagesRange),
		mtpTypeId(mtpc_invokeWithBusinessConnection),
		mtpTypeId(mtpc_invokeWithGooglePlayIntegrity),
		mtpTypeId(mtpc_invokeWithApnsSecret),
		mtpTypeId(mtpc_invokeWithReCaptcha),
	};
	return !denied.contains(mtpTypeId(primes[0]));
}

PyObject *NativeOpenUrl(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "s", &text)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(text);
	const auto owner = SandboxOwnerNow();
	const auto trusted = !owner.isEmpty()
		&& owner != u"<unknown>"_q
		&& SandboxQuery(u"extra_allowed"_q, owner, u"links"_q).toBool();
	crl::on_main([=] {
		Instance().urlFromPlugin = true;
		if (trusted) {
			UrlClickHandler::Open(value);
		} else {
			HiddenUrlClickHandler::Open(value);
		}
		Instance().urlFromPlugin = false;
	});
	return Py_BuildValue("");
}

PyObject *NativePickFile(PyObject *self, PyObject *args) {
	const char *token = nullptr;
	const char *title = nullptr;
	const char *filter = nullptr;
	int multiple = 0;
	if (!PyArg_ParseTuple(args, "sssi", &token, &title, &filter, &multiple)) {
		return nullptr;
	}
	const auto tokenValue = QString::fromUtf8(token);
	const auto titleValue = QString::fromUtf8(title);
	const auto filterValue = QString::fromUtf8(filter);
	const auto owner = SandboxOwnerNow();
	crl::on_main([=] {
		const auto finish = [=](QStringList paths) {
			auto list = QJsonArray();
			for (const auto &path : paths) {
				list.push_back(path);
			}
			if (!owner.isEmpty() && owner != u"<unknown>"_q && !paths.isEmpty()) {
				SandboxQuery(u"grant"_q, owner, QString(), QString(), paths);
			}
			Call(u"file_picked"_q, QJsonObject{
				{ u"token"_q, tokenValue },
				{ u"paths"_q, list },
			});
		};
		const auto callback = [=](FileDialog::OpenResult &&result) {
			finish(result.paths);
		};
		const auto fail = [=] {
			finish({});
		};
		const auto caption = titleValue.isEmpty()
			? tr::lng_choose_file(tr::now)
			: titleValue;
		const auto filters = filterValue.isEmpty()
			? FileDialog::AllFilesFilter()
			: filterValue;
		if (multiple) {
			FileDialog::GetOpenPaths(
				Core::App().getFileDialogParent(),
				caption,
				filters,
				callback,
				fail);
		} else {
			FileDialog::GetOpenPath(
				Core::App().getFileDialogParent(),
				caption,
				filters,
				callback,
				fail);
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeCopy(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "s", &text)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(text);
	crl::on_main([=] { QGuiApplication::clipboard()->setText(value); });
	return Py_BuildValue("");
}

PyObject *NativeSendMessage(PyObject *self, PyObject *args) {
	long long dialog = 0;
	const char *text = nullptr;
	const char *entities = nullptr;
	long long reply = 0;
	if (!PyArg_ParseTuple(args, "LssL", &dialog, &text, &entities, &reply)) {
		return nullptr;
	}
	const auto textValue = QString::fromUtf8(text);
	const auto entitiesValue = QString::fromUtf8(entities);
	crl::on_main([=] {
		SendFromPlugin(dialog, textValue, entitiesValue, reply);
	});
	return Py_BuildValue("");
}

PyObject *NativeRunOnMain(PyObject *self, PyObject *args) {
	PyObject *callable = nullptr;
	int delay = 0;
	if (!PyArg_ParseTuple(args, "O|i", &callable, &delay)) {
		return nullptr;
	}
	if (!PyCallable_Check(callable)) {
		return Py_BuildValue("");
	}
	Py_INCREF(callable);
	const auto owner = SandboxOwnerNow();
	const auto run = [=] {
		auto gil = Gil();
		const auto token = SandboxToken();
		if (!owner.isEmpty()) {
			SandboxPushOwner(owner, token);
		}
		const auto result = PyObject_CallNoArgs(callable);
		if (!owner.isEmpty()) {
			SandboxPopOwner(token);
		}
		if (!result) {
			PyErr_Print();
		}
		Py_XDECREF(result);
		Py_DECREF(callable);
	};
	if (delay > 0) {
		crl::on_main([=] { base::call_delayed(delay, run); });
	} else {
		crl::on_main(run);
	}
	return Py_BuildValue("");
}

PyObject *NativeShowAlert(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(payload);
	crl::on_main([=] { ShowAlert(value); });
	return Py_BuildValue("");
}

PyObject *NativeUpdateAlert(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(payload);
	crl::on_main([=] { UpdateAlert(value); });
	return Py_BuildValue("");
}

PyObject *NativeWebviewOpen(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	auto data = QJsonDocument::fromJson(QByteArray(payload)).object();
	const auto owner = SandboxOwnerNow();
	auto netOff = owner.isEmpty() || owner == u"<unknown>"_q;
	if (!netOff) {
		const auto rules = SandboxQuery(u"permissions"_q, owner).toString();
		const auto net = QJsonDocument::fromJson(rules.toUtf8()).object().value(u"net"_q).toArray();
		for (const auto &rule : net) {
			const auto entry = rule.toObject();
			if (entry.value(u"key"_q).toString() == u"*"_q
				&& entry.value(u"rule"_q).toString() == u"deny"_q) {
				netOff = true;
			}
		}
	}
	data.insert(u"owner"_q, owner);
	data.insert(u"net_off"_q, netOff);
	const auto value = QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
	crl::on_main([=] { Exd::PluginWeb::Open(value); });
	return Py_BuildValue("");
}

PyObject *NativeWebviewEval(PyObject *self, PyObject *args) {
	long long id = 0;
	const char *script = nullptr;
	if (!PyArg_ParseTuple(args, "Ls", &id, &script)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(script);
	const auto owner = SandboxOwnerNow();
	crl::on_main([=] {
		if (Exd::PluginWeb::Owns(int64(id), owner)) {
			Exd::PluginWeb::Eval(int64(id), value);
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeWebviewClose(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	const auto owner = SandboxOwnerNow();
	crl::on_main([=] {
		if (Exd::PluginWeb::Owns(int64(id), owner)) {
			Exd::PluginWeb::Close(int64(id));
		}
	});
	return Py_BuildValue("");
}

base::flat_set<QString> UiHooks;
int UiHooksGeneration = 1;
std::atomic<bool> RecordedFrameHook = false;

[[nodiscard]] rpl::event_stream<> &InterfaceStream();

void RefreshMessageViews() {
	static auto Scheduled = false;
	if (Scheduled) {
		return;
	}
	Scheduled = true;
	base::call_delayed(crl::time(300), QCoreApplication::instance(), [] {
		Scheduled = false;
		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (account->sessionExists()) {
				account->session().data().exdRefreshAllViews();
			}
		}
	});
}

[[nodiscard]] rpl::event_stream<> &InterfaceStream() {
	static auto result = rpl::event_stream<>();
	return result;
}

PyObject *NativeRefreshMessages(PyObject *self, PyObject *args) {
	crl::on_main([] {
		if (Instance().started) {
			RefreshMessageViews();
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeSetUiHooks(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	auto kinds = base::flat_set<QString>();
	for (const auto &value : QJsonDocument::fromJson(QByteArray(payload)).array()) {
		kinds.emplace(value.toString());
	}
	crl::on_main([kinds = std::move(kinds)]() mutable {
		if (UiHooks != kinds) {
			const auto refreshTabs = UiHooks.contains(u"filter_tab"_q)
				|| kinds.contains(u"filter_tab"_q);
			const auto refreshViews = ranges::any_of(std::array{
				u"message_text"_q,
				u"admin_rank"_q,
				u"author_name"_q,
				u"author_badge"_q,
				u"message_time"_q,
				u"service_text"_q,
				u"service_visible"_q,
				u"reactions"_q,
				u"reply_name"_q,
				u"emoji_status"_q,
				u"media_spoiler"_q,
			}, [&](const QString &kind) {
				return UiHooks.contains(kind) != kinds.contains(kind);
			});
			RecordedFrameHook = kinds.contains(u"record_frame"_q);
			UiHooks = std::move(kinds);
			++UiHooksGeneration;
			base::call_delayed(0, QCoreApplication::instance(), [] {
				InterfaceStream().fire({});
			});
			if (refreshViews && Instance().started) {
				RefreshMessageViews();
			}
			if (refreshTabs) {
				Instance().filterTabsChanges.fire({});
			}
		}
	});
	return Py_BuildValue("");
}

[[nodiscard]] std::vector<not_null<History*>> AllHistories(
		not_null<Main::Session*> session) {
	auto result = std::vector<not_null<History*>>();
	const auto collect = [&](not_null<Dialogs::MainList*> list) {
		for (const auto &row : list->indexed()->all()) {
			if (const auto history = row->history()) {
				result.push_back(history);
			}
		}
	};
	collect(session->data().chatsList());
	if (const auto folder = session->data().folderLoaded(Data::Folder::kId)) {
		collect(folder->chatsList());
	}
	return result;
}

// Only pass copied inputs and plain C++ results across the thread boundary.
// A plugin worker can be joined by a UI callback, so keep the wait bounded.
template <typename Result, typename Read>
Result ReadPluginSnapshot(Result fallback, Read read) {
	const auto app = QCoreApplication::instance();
	if (!app || QCoreApplication::closingDown()) {
		return fallback;
	}
	if (QThread::currentThread() == app->thread()) {
		return read();
	}
	struct Pending {
		QSemaphore ready;
		Result result;
	};
	const auto pending = std::make_shared<Pending>();
	crl::on_main([weak = std::weak_ptr<Pending>(pending), read = std::move(read)] {
		if (const auto data = weak.lock()) {
			data->result = read();
			data->ready.release();
		}
	});
	const auto state = PyEval_SaveThread();
	const auto done = pending->ready.tryAcquire(1, 750);
	PyEval_RestoreThread(state);
	return done ? std::move(pending->result) : std::move(fallback);
}

PyObject *NativeDialogsList(PyObject *self, PyObject *args) {
	const auto bytes = ReadPluginSnapshot(QByteArray("[]"), [] {
	auto list = QJsonArray();
	if (const auto controller = ActiveController()) {
		for (const auto &history : AllHistories(&controller->session())) {
			const auto last = history->lastMessage();
			list.push_back(QJsonObject{
				{ u"id"_q, double(DialogId(history->peer)) },
				{ u"name"_q, history->peer->name() },
				{ u"unread"_q, history->unreadCount() },
                { u"unread_mark"_q, history->unreadMark() },
				{ u"pinned"_q, history->isPinnedDialog(FilterId()) },
				{ u"folder_id"_q, history->folder() ? history->folder()->id() : 0 },
				{ u"top_message"_q, last ? double(last->id.bare) : 0. },
				{ u"date"_q, double(history->chatListTimeId()) },
				{ u"muted"_q, history->muted() },
			});
		}
	}
	return QJsonDocument(list).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

// Cursor offsets in the document count an inline emoji as one object.
// Android exposes offsets in the expanded UTF-16 text instead.
[[nodiscard]] int ComposeTextOffset(Ui::InputField *field, int position) {
    return position <= 0 ? 0 : int(field->getTextWithTagsPart(0, position).text.size());
}

[[nodiscard]] int ComposeDocumentOffset(Ui::InputField *field, int offset) {
    auto left = 0;
    auto right = std::max(0, field->textCursor().document()->characterCount() - 1);
    while (left < right) {
        const auto middle = left + (right - left) / 2;
        if (ComposeTextOffset(field, middle) < offset) {
            left = middle + 1;
        } else {
            right = middle;
        }
    }
    return left;
}

PyObject *NativeDialogFilters(PyObject *self, PyObject *args) {
	const auto bytes = ReadPluginSnapshot(QByteArray("[]"), [] {
	auto list = QJsonArray();
	if (const auto controller = ActiveController()) {
		const auto session = &controller->session();
		const auto histories = AllHistories(session);
		const auto ids = [](const auto &entries) {
            auto result = QJsonArray();
            for (const auto &history : entries) {
                result.push_back(double(DialogId(history->peer)));
            }
            return result;
        };
        const auto limit = 1 + Data::PremiumLimits(session).dialogFiltersCurrent();
        for (const auto &filter : session->data().chatsFilters().list()) {
            auto chats = QJsonArray();
            for (const auto &history : histories) {
                if (filter.id() ? filter.contains(history) : !history->folder()) {
                    chats.push_back(double(DialogId(history->peer)));
                }
            }
            using Flag = Data::ChatFilter::Flag;
            const auto flags = filter.flags();
            const auto rules = ((flags & Flag::Contacts) ? 1 : 0)
                | ((flags & Flag::NonContacts) ? 2 : 0)
                | ((flags & Flag::Groups) ? 4 : 0)
                | ((flags & Flag::Channels) ? 8 : 0)
                | ((flags & Flag::Bots) ? 16 : 0)
                | ((flags & Flag::NoMuted) ? 32 : 0)
                | ((flags & Flag::NoRead) ? 64 : 0)
                | ((flags & Flag::NoArchived) ? 128 : 0);
            list.push_back(QJsonObject{
                { u"id"_q, double(filter.id()) },
                { u"title"_q, filter.id() ? filter.title().text.text : tr::lng_filters_all(tr::now) },
                { u"locked"_q, filter.id() != 0 && list.size() >= limit },
                { u"selected"_q, controller->activeChatsFilterCurrent() == filter.id() },
                { u"emoji"_q, filter.iconEmoji() },
                { u"flags"_q, rules },
                { u"chatlist"_q, filter.chatlist() },
                { u"has_my_links"_q, filter.hasMyLinks() },
                { u"color"_q, int(filter.colorIndex().value_or(255)) },
                { u"always"_q, ids(filter.always()) },
                { u"never"_q, ids(filter.never()) },
                { u"pinned"_q, ids(filter.pinned()) },
                { u"chats"_q, chats },
            });
        }
    }
    return QJsonDocument(list).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeSelectDialogFilter(PyObject *, PyObject *args) {
	int id = 0;
	if (!PyArg_ParseTuple(args, "i", &id)) {
		return nullptr;
	}
	crl::on_main([=] {
		const auto controller = ActiveController();
		if (!controller || controller->activeChatsFilterCurrent() == id) {
			return;
		}
		const auto session = &controller->session();
		const auto limit = 1 + Data::PremiumLimits(session).dialogFiltersCurrent();
		auto position = 0;
		for (const auto &filter : session->data().chatsFilters().list()) {
			if (filter.id() == id) {
				if (!id || position < limit) {
					controller->setActiveChatsFilter(filter.id());
				}
				return;
			}
			++position;
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeComposeGet(PyObject *, PyObject *) {
	const auto bytes = ReadPluginSnapshot(QByteArray(), [] {
		const auto field = ActiveComposeField();
		return field ? field->get().toUtf8() : QByteArray();
	});
	return Py_BuildValue("s", bytes.constData());
}

struct SelectionState {
	int64 dialog = 0;
	std::vector<FullMsgId> ids;
};

[[nodiscard]] SelectionState &Selection() {
	static auto result = SelectionState();
	return result;
}

PyObject *NativeSelectedMessages(PyObject *, PyObject *) {
	const auto bytes = ReadPluginSnapshot(QByteArray("{}"), [] {
		const auto &selection = Selection();
		const auto controller = ActiveController();
		auto list = QJsonArray();
		if (controller) {
			for (const auto &id : selection.ids) {
				if (const auto item = controller->session().data().message(id)) {
					list.push_back(MessageToJson(item));
				}
			}
		}
		return QJsonDocument(QJsonObject{
			{ u"dialog_id"_q, double(selection.dialog) },
			{ u"messages"_q, list },
		}).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeComposeInfo(PyObject *, PyObject *) {
	const auto bytes = ReadPluginSnapshot(QByteArray("[]"), [] {
		auto list = QJsonArray();
		for (const auto &field : ComposeFields()) {
			const auto widget = qobject_cast<QWidget*>(field.guard.data());
			auto info = widget ? field.state() : QJsonObject();
			info.insert(u"alive"_q, bool(widget));
			info.insert(u"visible"_q, widget && widget->isVisible());
			info.insert(u"text"_q, widget ? field.get() : QString());
			list.push_back(info);
		}
		return QJsonDocument(list).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeComposeCursor(PyObject *, PyObject *) {
	const auto bytes = ReadPluginSnapshot(QByteArray("{}"), [=] {
	    const auto entry = ActiveComposeField();
	    const auto field = entry ? static_cast<Ui::InputField*>(entry->guard.data()) : nullptr;
	    if (!field || !field->isVisible()) {
	        return QByteArray("{}");
	    }
	    const auto cursor = field->textCursor();
	    const auto focused = field->hasFocus()
	        || (QApplication::focusWidget() && field->isAncestorOf(QApplication::focusWidget()));
	    auto info = entry->state();
	    info.insert(u"start"_q, ComposeTextOffset(field, cursor.selectionStart()));
	    info.insert(u"end"_q, ComposeTextOffset(field, cursor.selectionEnd()));
	    info.insert(u"focused"_q, focused);
	    info.insert(u"hint"_q, field->accessibilityName());
	    info.insert(u"visible"_q, true);
	    return QJsonDocument(info).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeComposeEdit(PyObject *, PyObject *args) {
    const char *payload = nullptr;
    if (!PyArg_ParseTuple(args, "s", &payload)) {
        return nullptr;
    }
    const auto data = QJsonDocument::fromJson(QByteArray(payload)).object();
    const auto op = data.value(u"op"_q).toString();
    if (op != u"focus"_q && op != u"blur"_q && op != u"select"_q
        && op != u"replace"_q && op != u"hint"_q
        && op != u"reply"_q && op != u"hide_popup"_q && op != u"refresh_send"_q && op != u"submit"_q) {
        return PyBool_FromLong(0);
    }
    const auto apply = [=] {
        const auto entry = ActiveComposeField();
        const auto field = entry ? static_cast<Ui::InputField*>(entry->guard.data()) : nullptr;
        if (!field || !field->isVisible()) {
            return false;
        }
        const auto dialog = data.value(u"dialog_id"_q).toDouble();
        if (dialog && entry->state().value(u"dialog_id"_q).toDouble() != dialog) {
            return false;
        }
        if (op == u"submit"_q) {
            const auto expected = data.value(u"expected"_q).toString();
            if (!dialog || !field->window()->isActiveWindow()
                || expected.trimmed().isEmpty() || entry->get() != expected) {
                return false;
            }
            const auto action = entry->action;
            return action(op, 0);
        }
        if (op == u"reply"_q || op == u"hide_popup"_q || op == u"refresh_send"_q) {
            return entry->action(op, int64(data.value(u"id"_q).toDouble()));
        }
        if (op == u"focus"_q) {
            field->setFocus();
        } else if (op == u"blur"_q) {
            const auto focus = QApplication::focusWidget();
            if (focus && (focus == field || field->isAncestorOf(focus))) {
                focus->clearFocus();
            }
        } else if (op == u"hint"_q) {
            field->setPlaceholder(rpl::single(data.value(u"text"_q).toString()));
        } else {
            const auto start = data.value(u"start"_q).toInt(-1);
            const auto end = data.value(u"end"_q).toInt(-1);
            const auto source = entry->get();
            if (start < 0 || end < 0 || start > source.size() || end > source.size()
                || (data.contains(u"expected"_q) && data.value(u"expected"_q).toString() != source)) {
                return false;
            }
            auto cursor = field->textCursor();
            cursor.setPosition(ComposeDocumentOffset(field, start));
            cursor.setPosition(ComposeDocumentOffset(field, end), QTextCursor::KeepAnchor);
            field->setTextCursor(cursor);
            if (op == u"replace"_q) {
                const auto text = data.value(u"text"_q).toString();
                if (text.isEmpty()) {
                    cursor.removeSelectedText();
                } else {
                    field->insertTag(text);
                }
            }
        }
        return true;
    };
    if (op == u"submit"_q) {
        crl::on_main([=] { apply(); });
        return PyBool_FromLong(1);
    }
    if (QThread::currentThread() == QCoreApplication::instance()->thread()) {
        return PyBool_FromLong(apply());
    }
    crl::on_main([=] { apply(); });
    return PyBool_FromLong(1);
}

PyObject *NativeComposeSet(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	int append = 0;
	if (!PyArg_ParseTuple(args, "s|i", &text, &append)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(text);
	crl::on_main([=] {
		if (const auto field = ActiveComposeField()) {
			field->set(value, append != 0);
		}
	});
	return Py_BuildValue("");
}

PyObject *NativePlayerPlaylist(PyObject *, PyObject *) {
	const auto bytes = ReadPluginSnapshot(QByteArray("[]"), [=] {
	    using Type = AudioMsgId::Type;
	    const auto instance = Media::Player::instance();
	    const auto type = instance->current(Type::Song).audio() ? Type::Song : Type::Voice;
	    const auto document = instance->current(type).audio();
	    auto list = QJsonArray();
	    if (document) {
	        const auto controller = ActiveController();
	        if (controller && &controller->session() == &document->session()) {
	            for (const auto &id : instance->loadedPlaylist(type)) {
	                if (const auto item = document->session().data().message(id)) {
	                    list.push_back(MessageToJson(item));
	                }
	            }
	        }
	    }
		return QJsonDocument(list).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativePlayerState(PyObject *self, PyObject *args) {
	const auto bytes = ReadPluginSnapshot(QByteArray("{}"), [=] {
		using Type = AudioMsgId::Type;
		const auto &settings = Core::App().settings();
	    const auto repeat = settings.playerRepeatMode();
	    const auto capture = Media::Capture::instance();
	    auto info = QJsonObject{
	        { u"recording"_q, capture && capture->started() },
	        { u"shuffle"_q, settings.playerOrderMode() == Media::OrderMode::Shuffle },
	        { u"repeat"_q, repeat == Media::RepeatMode::One ? 2 : repeat == Media::RepeatMode::All ? 1 : 0 },
	        { u"voice_speed"_q, settings.voicePlaybackSpeed() },
	        { u"audio_speed"_q, settings.audioPlaybackSpeed() },
	    };
	    const auto instance = Media::Player::instance();
		for (const auto type : { Type::Song, Type::Voice }) {
			const auto current = instance->current(type);
			const auto document = current.audio();
			if (!document) {
				continue;
			}
			info.insert(u"loading"_q, document->loading());
	        info.insert(u"download_progress"_q, document->progress());
	        const auto state = instance->getState(type);
			info.insert(u"type"_q, type == Type::Song ? u"song"_q : u"voice"_q);
			info.insert(u"playing"_q, !Media::Player::IsStoppedOrStopping(state.state)
				&& !Media::Player::IsPausedOrPausing(state.state));
			info.insert(u"paused"_q, Media::Player::IsPausedOrPausing(state.state));
			info.insert(u"position_ms"_q, state.frequency
				? double(state.position * 1000 / state.frequency)
				: 0.);
			info.insert(u"duration_ms"_q, state.frequency
				? double(state.length * 1000 / state.frequency)
				: double(document->duration()));
			info.insert(u"has_next"_q, instance->nextAvailable(type));
			info.insert(u"has_prev"_q, instance->previousAvailable(type));
			if (const auto song = document->song()) {
				info.insert(u"title"_q, song->title);
				info.insert(u"performer"_q, song->performer);
			}
			info.insert(u"file_name"_q, document->filename());
			info.insert(u"document_id"_q, QString::number(document->id));
			const auto session = &document->session();
			if (const auto item = session->data().message(current.contextId())) {
				info.insert(u"message"_q, MessageToJson(item));
			}
			break;
		}
		return QJsonDocument(info).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativePlayerAction(PyObject *self, PyObject *args) {
	const char *name = nullptr;
	double value = 0.;
	long long dialog = 0;
	if (!PyArg_ParseTuple(args, "s|dL", &name, &value, &dialog)) {
		return nullptr;
	}
	const auto action = QString::fromUtf8(name);
	crl::on_main([=] {
		using Type = AudioMsgId::Type;
		const auto instance = Media::Player::instance();
		if (action == u"play_msg"_q) {
			const auto controller = ActiveController();
			const auto peer = controller
				? ResolveDialog(&controller->session(), dialog)
				: nullptr;
			const auto item = peer
				? controller->session().data().message(
					peer->id,
					MsgId(int64(value)))
				: nullptr;
			const auto document = (item && item->media())
				? item->media()->document()
				: nullptr;
			if (document && (document->isAudioFile()
				|| document->isVoiceMessage()
				|| document->isVideoMessage())) {
				instance->playPause({ document, item->fullId() });
			}
			return;
		}
		const auto type = instance->current(Type::Song).audio()
			? Type::Song
			: Type::Voice;
		if (action == u"play"_q) {
			instance->play(type);
		} else if (action == u"pause"_q) {
			instance->pause(type);
		} else if (action == u"toggle"_q) {
			instance->playPause(type);
		} else if (action == u"next"_q) {
			instance->next(type);
		} else if (action == u"prev"_q) {
			instance->previous(type);
		} else if (action == u"stop"_q) {
			instance->stop(type);
		} else if (action == u"close"_q) {
			instance->stopAndClose();
		} else if (action == u"seek"_q) {
			instance->startSeeking(type);
			instance->finishSeeking(type, std::clamp(value, 0., 1.));
		}
	});
	return Py_BuildValue("");
}

PyObject *NativePickPeers(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(payload);
	crl::on_main([=] { ShowPeerPicker(value); });
	return Py_BuildValue("");
}

PyObject *NativeMentionResults(PyObject *, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "s", &text)) {
		return nullptr;
	}
	const auto payload = QJsonDocument::fromJson(QByteArray(text)).object();
	if (!payload.value(u"token"_q).toString().isEmpty()
		&& (payload.value(u"ids"_q).isArray() || payload.value(u"commands"_q).isArray())) {
		crl::on_main([=] { Instance().mentionUpdates.fire_copy(payload); });
	}
	return Py_BuildValue("");
}

PyObject *NativeSettingsChanged(PyObject *self, PyObject *args) {
	const char *id = nullptr;
	if (!PyArg_ParseTuple(args, "s", &id)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(id);
	crl::on_main([=] { Instance().settingsChanges.fire_copy(value); });
	return Py_BuildValue("");
}

PyObject *NativeOpenPluginSettings(PyObject *self, PyObject *args) {
	const char *id = nullptr;
	if (!PyArg_ParseTuple(args, "s", &id)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(id);
	crl::on_main([=] {
		if (const auto controller = ActiveController()) {
			ShowPluginSettings(controller, value);
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeInstallFile(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	if (!PyArg_ParseTuple(args, "s", &path)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(path);
	crl::on_main([=] {
		if (const auto controller = ActiveController()) {
			if (QFile::exists(value)) {
				ShowInstallBox(controller, value, false);
			}
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeSharePlugin(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	if (!PyArg_ParseTuple(args, "s", &path)) {
		return nullptr;
	}
	const auto value = QString::fromUtf8(path);
	crl::on_main([=] {
		if (const auto controller = ActiveController()) {
			SharePluginFile(controller, value);
		}
	});
	return Py_BuildValue("");
}

PyObject *NativePluginsChanged(PyObject *self, PyObject *args) {
	crl::on_main([] { notifyListChanged(); });
	return Py_BuildValue("");
}

PyObject *NativePeerByUsername(PyObject *self, PyObject *args) {
	const char *name = nullptr;
	if (!PyArg_ParseTuple(args, "s", &name)) {
		return nullptr;
	}
	auto value = QString::fromUtf8(name).trimmed();
	if (value.startsWith('@')) {
		value = value.mid(1);
	}
	if (const auto controller = ActiveController()) {
		if (const auto peer = controller->session().data().peerByUsername(value)) {
			return PyLong_FromLongLong(DialogId(peer));
		}
	}
	return PyLong_FromLongLong(0);
}

PyObject *NativeDownloadDocument(PyObject *self, PyObject *args) {
	long long id = 0;
	const char *path = nullptr;
	if (!PyArg_ParseTuple(args, "Ls", &id, &path)) {
		return nullptr;
	}
	const auto controller = ActiveController();
	if (!controller || !id) {
		return PyBool_FromLong(0);
	}
	const auto document = controller->session().data().document(
		DocumentId(id));
	if (document->isNull() || !document->size) {
		return PyBool_FromLong(0);
	}
	const auto target = QString::fromUtf8(path);
	crl::on_main([=] {
		QDir().mkpath(QFileInfo(target).absolutePath());
		document->save(Data::FileOrigin(), target);
	});
	return PyBool_FromLong(1);
}

PyObject *NativeDocumentProgress(PyObject *, PyObject *args) {
    long long id = 0;
    if (!PyArg_ParseTuple(args, "L", &id)) {
        return nullptr;
    }
	struct Progress {
		long long offset = 0;
		long long size = 0;
		bool loading = false;
		bool cancelled = false;
		bool valid = false;
	};
	const auto result = ReadPluginSnapshot(Progress(), [=] {
		const auto controller = ActiveController();
		if (!controller || !id) {
			return Progress();
		}
		const auto document = controller->session().data().document(DocumentId(id));
		if (document->isNull()) {
			return Progress();
		}
		return Progress{
			static_cast<long long>(document->loadOffset()),
			static_cast<long long>(document->size),
			document->loading(),
			document->cancelled(),
			true,
		};
	});
	if (!result.valid) {
		return Py_BuildValue("");
	}
	return Py_BuildValue("(LLii)", result.offset, result.size,
		int(result.loading), int(result.cancelled));
}

PyObject *NativeDocumentState(PyObject *self, PyObject *args) {
	long long id = 0;
	int cancel = 0;
	if (!PyArg_ParseTuple(args, "L|i", &id, &cancel)) {
		return nullptr;
	}
	const auto result = ReadPluginSnapshot(0, [=] {
		const auto controller = ActiveController();
		if (!controller || !id) {
			return 0;
		}
		const auto document = controller->session().data().document(DocumentId(id));
		if (cancel) {
			document->cancel();
			return 0;
		}
		return document->loading() ? 1 : document->cancelled() ? 2 : 0;
	});
	return PyLong_FromLong(result);
}

PyObject *NativeComposeReply(PyObject *self, PyObject *args) {
	const auto result = ReadPluginSnapshot(0LL, []() -> long long {
		if (const auto entry = ActiveComposeField()) {
			const auto widget = qobject_cast<QWidget*>(entry->guard.data());
			if (widget && widget->isVisible()) {
				return entry->state().value(u"reply"_q).toInteger();
			}
		}
		const auto controller = ActiveController();
		if (!controller) {
			return 0;
		}
		const auto key = controller->activeChatCurrent();
		const auto history = key.history();
		if (!history) {
			return 0;
		}
		const auto topic = key.topic();
		const auto root = topic ? topic->rootId() : MsgId();
		if (const auto draft = history->localDraft(root, PeerId())) {
			if (draft->reply.messageId.peer == history->peer->id) {
				return draft->reply.messageId.msg.bare;
			}
		}
		return 0;
	});
	return PyLong_FromLongLong(result);
}

PyObject *NativeMessageInfo(PyObject *self, PyObject *args) {
	long long dialog = 0;
	long long id = 0;
	if (!PyArg_ParseTuple(args, "LL", &dialog, &id)) {
		return nullptr;
	}
	const auto bytes = ReadPluginSnapshot(QByteArray("{}"), [=] {
		const auto controller = ActiveController();
		const auto peer = controller
			? ResolveDialog(&controller->session(), dialog)
			: nullptr;
		const auto item = peer
			? controller->session().data().message(peer->id, MsgId(id))
			: nullptr;
		return item
			? QJsonDocument(MessageToJson(item)).toJson(QJsonDocument::Compact)
			: QByteArray("{}");
	});
	return Py_BuildValue("s", bytes.constData());
}

[[nodiscard]] base::flat_set<mtpRequestId> &PluginRequests();

PyObject *NativeCancelRequest(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	if (id > 0) {
		crl::on_main([=] {
			const auto request = mtpRequestId(id);
			if (!PluginRequests().contains(request)) {
				return;
			}
			PluginRequests().remove(request);
			if (const auto controller = ActiveController()) {
				controller->session().api().request(request).cancel();
			}
		});
	}
	return Py_BuildValue("");
}

[[nodiscard]] QJsonObject StickerSetToJson(not_null<Data::StickersSet*> set) {
	auto documents = QJsonArray();
	for (const auto document : set->stickers) {
		const auto sticker = document->sticker();
		documents.push_back(QJsonObject{
			{ u"id"_q, QString::number(document->id) },
			{ u"size"_q, double(document->size) },
			{ u"mime"_q, document->mimeString() },
			{ u"emoji"_q, sticker ? sticker->alt : QString() },
		});
	}
	return QJsonObject{
		{ u"id"_q, QString::number(set->id) },
		{ u"access_hash"_q, QString::number(set->accessHash) },
		{ u"title"_q, set->title },
		{ u"short_name"_q, set->shortName },
		{ u"count"_q, set->count },
		{ u"documents"_q, documents },
	};
}

PyObject *NativeStickerSet(PyObject *self, PyObject *args) {
	const char *key = nullptr;
	if (!PyArg_ParseTuple(args, "s", &key)) {
		return nullptr;
	}
	const auto controller = ActiveController();
	if (!controller) {
		return Py_BuildValue("s", "{}");
	}
	const auto session = &controller->session();
	const auto value = QString::fromUtf8(key).trimmed();
	auto ok = false;
	const auto id = value.toULongLong(&ok);
	for (const auto &[setId, set] : session->data().stickers().sets()) {
		const auto match = ok
			? (setId == id)
			: (set->shortName.compare(value, Qt::CaseInsensitive) == 0);
		if (match && !set->stickers.empty()) {
			return Py_BuildValue("s", QJsonDocument(StickerSetToJson(set.get())).toJson(
				QJsonDocument::Compact).constData());
		}
	}
	if (!ok && !value.isEmpty()) {
		crl::on_main([=] {
			if (const auto controller = ActiveController()) {
				const auto session = &controller->session();
				session->api().request(MTPmessages_GetStickerSet(
					MTP_inputStickerSetShortName(MTP_string(value)),
					MTP_int(0)
				)).done([=](const MTPmessages_StickerSet &result) {
					result.match([&](const MTPDmessages_stickerSet &data) {
						session->data().stickers().feedSetFull(data);
					}, [](const auto &) {
					});
				}).send();
			}
		});
	}
	return Py_BuildValue("s", "{}");
}

[[nodiscard]] std::map<int64, std::unique_ptr<::Media::Audio::Track>> &PluginTracks() {
	static auto result = std::map<int64, std::unique_ptr<::Media::Audio::Track>>();
	return result;
}

void RefreshPluginTrackState(int64 id);

PyObject *NativeAudioPlay(PyObject *self, PyObject *args) {
	long long id = 0;
	const char *path = nullptr;
	int loop = 0;
	double volume = -1.;
	long long start = 0;
	if (!PyArg_ParseTuple(args, "Ls|idL", &id, &path, &loop, &volume, &start)) {
		return nullptr;
	}
	const auto file = QString::fromUtf8(path);
	if (!QFile::exists(file)) {
		return PyBool_FromLong(0);
	}
	crl::on_main([=] {
		auto &tracks = PluginTracks();
		auto track = ::Media::Audio::Current().createTrack();
		track->fillFromFile(file);
		if (track->failed()) {
			tracks.erase(id);
			return;
		}
		if (loop) {
			track->playInLoop(volume);
		} else {
			track->playOnce(volume);
		}
		if (start > 0) {
			track->exdSeek(start);
		}
		tracks[id] = std::move(track);
		RefreshPluginTrackState(id);
	});
	return PyBool_FromLong(1);
}

PyObject *NativeAudioStop(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	crl::on_main([=] {
		PluginTracks().erase(id);
		RefreshPluginTrackState(id);
	});
	return Py_BuildValue("");
}

std::mutex PluginTrackStatesMutex;
std::map<int64, QJsonObject> PluginTrackStates;

void RefreshPluginTrackState(int64 id) {
	auto &tracks = PluginTracks();
	const auto i = tracks.find(id);
	auto info = QJsonObject();
	if (i != tracks.end()) {
		i->second->updateState();
		info = QJsonObject{
			{ u"active"_q, i->second->isActive() },
			{ u"failed"_q, i->second->failed() },
			{ u"length_ms"_q, double(i->second->getLengthMs()) },
			{ u"position_ms"_q, double(i->second->exdPosition()) },
		};
	}
	std::lock_guard lock(PluginTrackStatesMutex);
	PluginTrackStates[id] = info;
}

PyObject *NativeAudioState(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	auto info = QJsonObject();
	{
		std::lock_guard lock(PluginTrackStatesMutex);
		const auto i = PluginTrackStates.find(id);
		if (i != PluginTrackStates.end()) {
			info = i->second;
		}
	}
	crl::on_main([=] {
		RefreshPluginTrackState(id);
	});
	return Py_BuildValue("s", QJsonDocument(info).toJson(
		QJsonDocument::Compact).constData());
}

PyObject *NativeReleaseCanvas(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	Exd::Views::ReleaseCanvas(id);
	return Py_BuildValue("");
}

PyObject *NativeFramesInfo(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	if (!PyArg_ParseTuple(args, "s", &path)) {
		return nullptr;
	}
	const auto file = QString::fromUtf8(path);
	auto result = QString();
	Py_BEGIN_ALLOW_THREADS
	result = Exd::Views::FramesInfo(file);
	Py_END_ALLOW_THREADS
	return Py_BuildValue("s", result.toUtf8().constData());
}

PyObject *NativeRenderFrame(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	auto index = 0;
	auto width = 0;
	auto height = 0;
	long long id = 0;
	if (!PyArg_ParseTuple(args, "siiiL", &path, &index, &width, &height, &id)) {
		return nullptr;
	}
	const auto file = QString::fromUtf8(path);
	auto result = false;
	Py_BEGIN_ALLOW_THREADS
	result = Exd::Views::RenderFrame(file, index, QSize(width, height), id);
	Py_END_ALLOW_THREADS
	return PyBool_FromLong(result ? 1 : 0);
}

void RenderPeerPhoto(int64 dialog, int size, int64 id, bool wait) {
	const auto controller = ActiveController();
	const auto peer = controller
		? ResolveDialog(&controller->session(), dialog)
		: nullptr;
	if (!peer) {
		return;
	}
	auto view = peer->createUserpicView();
	peer->loadUserpic();
	Exd::Views::StoreCanvas(id, PeerData::GenerateUserpicImage(
		peer,
		view,
		size,
		0).convertToFormat(QImage::Format_ARGB32_Premultiplied));
	Exd::Plugins::Call(u"peer_photo"_q, QJsonObject{
		{ u"id"_q, double(id) },
	});
	if (wait && peer->hasUserpic() && Ui::PeerUserpicLoading(view)) {
		const auto lifetime = std::make_shared<rpl::lifetime>();
		const auto strong = std::make_shared<Ui::PeerUserpicView>(view);
		peer->session().downloaderTaskFinished(
		) | rpl::on_next([=] {
			if (!Ui::PeerUserpicLoading(*strong)) {
				crl::on_main([=] {
					lifetime->destroy();
					RenderPeerPhoto(dialog, size, id, false);
				});
			}
		}, *lifetime);
		peer->session().lifetime().add([=] { lifetime->destroy(); });
	}
}

PyObject *NativePeerPhoto(PyObject *self, PyObject *args) {
	long long dialog = 0;
	auto size = 0;
	long long id = 0;
	if (!PyArg_ParseTuple(args, "LiL", &dialog, &size, &id)) {
		return nullptr;
	}
	crl::on_main([=] {
		RenderPeerPhoto(dialog, std::clamp(size, 8, 1024), id, true);
	});
	return Py_BuildValue("");
}

PyObject *NativeAudioSeek(PyObject *self, PyObject *args) {
	long long id = 0;
	long long position = 0;
	if (!PyArg_ParseTuple(args, "LL", &id, &position)) {
		return nullptr;
	}
	crl::on_main([=] {
		auto &tracks = PluginTracks();
		const auto i = tracks.find(id);
		if (i != tracks.end()) {
			i->second->exdSeek(position);
			RefreshPluginTrackState(id);
		}
	});
	return Py_BuildValue("");
}

PyObject *NativeMediaPackets(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	if (!PyArg_ParseTuple(args, "s", &path)) {
		return nullptr;
	}
	const auto file = QString::fromUtf8(path);
	auto result = QByteArray();
	Py_BEGIN_ALLOW_THREADS
	result = Exd::MediaFiles::ReadPackets(file);
	Py_END_ALLOW_THREADS
	return Py_BuildValue(
		"y#",
		result.constData(),
		Py_ssize_t(result.size()));
}

PyObject *NativeMediaMux(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	const char *description = nullptr;
	const char *data = nullptr;
	Py_ssize_t size = 0;
	if (!PyArg_ParseTuple(args, "ssy#", &path, &description, &data, &size)) {
		return nullptr;
	}
	const auto file = QString::fromUtf8(path);
	const auto text = QByteArray(description);
	const auto bytes = QByteArray(data, size);
	auto error = QString();
	Py_BEGIN_ALLOW_THREADS
	error = Exd::MediaFiles::WritePackets(file, text, bytes);
	Py_END_ALLOW_THREADS
	return Py_BuildValue("s", error.toUtf8().constData());
}

PyObject *NativeMediaViewShown(PyObject *self, PyObject *args) {
	const auto shown = ReadPluginSnapshot(false, [] {
		return Core::App().exdMediaViewVisible();
	});
	return PyBool_FromLong(shown ? 1 : 0);
}

PyObject *NativeMediaViewAction(PyObject *, PyObject *args) {
	const char *token = nullptr;
	const char *action = nullptr;
	auto value = 0;
	if (!PyArg_ParseTuple(args, "ssi", &token, &action, &value)) {
		return nullptr;
	}
	const auto data = QJsonObject{
		{ u"token"_q, QString::fromUtf8(token) },
		{ u"action"_q, QString::fromUtf8(action) },
		{ u"value"_q, value },
	};
	crl::on_main([=] { Instance().viewerCommands.fire_copy(data); });
	return Py_BuildValue("");
}

PyObject *NativeRecentStickers(PyObject *self, PyObject *args) {
	const char *kind = nullptr;
	if (!PyArg_ParseTuple(args, "s", &kind)) {
		return nullptr;
	}
	const auto controller = ActiveController();
	if (!controller) {
		return Py_BuildValue("s", "[]");
	}
	const auto session = &controller->session();
	auto &stickers = session->data().stickers();
	const auto which = QString::fromUtf8(kind);
	auto list = std::vector<not_null<DocumentData*>>();
	if (which == u"gifs"_q) {
		for (const auto document : stickers.savedGifs()) {
			list.push_back(document);
		}
	} else {
		const auto setId = (which == u"faved"_q)
			? Data::Stickers::FavedSetId
			: Data::Stickers::CloudRecentSetId;
		const auto &sets = stickers.sets();
		const auto i = sets.find(setId);
		if (i != sets.end()) {
			for (const auto document : i->second->stickers) {
				list.push_back(document);
			}
		}
		if (list.empty() && which != u"faved"_q) {
			for (const auto &[document, index] : stickers.getRecentPack()) {
				list.push_back(document);
			}
		}
	}
	if (list.empty()) {
		const auto gifs = (which == u"gifs"_q);
		crl::on_main(session, [=] {
			if (gifs) {
				session->api().updateSavedGifs();
			} else {
				session->api().updateStickers();
			}
		});
	}
	auto result = QJsonArray();
	for (const auto document : list) {
		const auto sticker = document->sticker();
		result.push_back(QJsonObject{
			{ u"id"_q, QString::number(document->id) },
			{ u"size"_q, double(document->size) },
			{ u"mime"_q, document->mimeString() },
			{ u"emoji"_q, sticker ? sticker->alt : QString() },
		});
	}
	return Py_BuildValue("s", QJsonDocument(result).toJson(
		QJsonDocument::Compact).constData());
}

PyObject *NativeVideoFrame(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	const char *frame = nullptr;
	long long position = 0;
	if (!PyArg_ParseTuple(args, "sLs", &path, &position, &frame)) {
		return nullptr;
	}
	auto location = Core::FileLocation(QString::fromUtf8(path));
	auto data = QByteArray();
	auto reader = std::make_unique<::Media::Clip::internal::FFMpegReaderImplementation>(
		&location,
		&data);
	auto start = crl::time(0);
	using Mode = ::Media::Clip::internal::ReaderImplementation::Mode;
	using ReadResult = ::Media::Clip::internal::ReaderImplementation::ReadResult;
	if (!reader->start(Mode::Inspecting, start)) {
		return PyBool_FromLong(0);
	}
	auto target = crl::time(std::max(position, 0LL));
	const auto duration = reader->durationMs();
	if (duration > 0 && target >= duration) {
		target = std::max(duration - 1, crl::time(0));
	}
	if (target > 0 && !reader->inspectAt(target)) {
		return PyBool_FromLong(0);
	}
	auto image = QImage();
	auto hasAlpha = false;
	auto index = 0;
	if (reader->readFramesTill(-1, crl::now()) != ReadResult::Success
		|| !reader->renderFrame(image, hasAlpha, index, QSize())
		|| image.isNull()) {
		return PyBool_FromLong(0);
	}
	const auto out = QString::fromUtf8(frame);
	QDir().mkpath(QFileInfo(out).absolutePath());
	return PyBool_FromLong(image.save(out, "PNG") ? 1 : 0);
}

PyObject *NativeStickerSets(PyObject *self, PyObject *args) {
	auto list = QJsonArray();
	if (const auto controller = ActiveController()) {
		const auto &stickers = controller->session().data().stickers();
		for (const auto setId : stickers.setsOrder()) {
			const auto i = stickers.sets().find(setId);
			if (i != stickers.sets().end()) {
				list.push_back(StickerSetToJson(i->second.get()));
			}
		}
	}
	return Py_BuildValue("s", QJsonDocument(list).toJson(
		QJsonDocument::Compact).constData());
}

PyObject *NativeMediaInfo(PyObject *self, PyObject *args) {
	const char *path = nullptr;
	const char *frame = nullptr;
	if (!PyArg_ParseTuple(args, "ss", &path, &frame)) {
		return nullptr;
	}
	const auto source = QString::fromUtf8(path);
	const auto target = QString::fromUtf8(frame);
	if (!QFile::exists(source)) {
		return Py_BuildValue("s", "{}");
	}
	const auto prepared = ::Media::Clip::PrepareForSending(source, QByteArray());
	auto info = QJsonObject{ { u"mime"_q, prepared.filemime } };
	using Info = Ui::PreparedFileInformation;
	if (const auto video = std::get_if<Info::Video>(&prepared.media)) {
		info.insert(u"type"_q, u"video"_q);
		info.insert(u"duration_ms"_q, double(video->duration));
		info.insert(u"width"_q, video->thumbnail.width());
		info.insert(u"height"_q, video->thumbnail.height());
		info.insert(u"audio"_q, video->hasAudio);
		if (!target.isEmpty() && !video->thumbnail.isNull()) {
			QDir().mkpath(QFileInfo(target).absolutePath());
			if (video->thumbnail.save(target, "PNG")) {
				info.insert(u"frame"_q, target);
			}
		}
	} else if (const auto song = std::get_if<Info::Song>(&prepared.media)) {
		info.insert(u"type"_q, u"audio"_q);
		info.insert(u"duration_ms"_q, double(song->duration));
		info.insert(u"title"_q, song->title);
		info.insert(u"performer"_q, song->performer);
		if (!target.isEmpty() && !song->cover.isNull()) {
			QDir().mkpath(QFileInfo(target).absolutePath());
			if (song->cover.save(target, "PNG")) {
				info.insert(u"frame"_q, target);
			}
		}
	} else if (const auto image = std::get_if<Info::Image>(&prepared.media)) {
		info.insert(u"type"_q, u"image"_q);
		info.insert(u"width"_q, image->data.width());
		info.insert(u"height"_q, image->data.height());
	}
	return Py_BuildValue("s", QJsonDocument(info).toJson(
		QJsonDocument::Compact).constData());
}

PyObject *NativeCurrentTopic(PyObject *self, PyObject *args) {
	if (const auto controller = ActiveController()) {
		if (const auto topic = controller->activeChatCurrent().topic()) {
			return PyLong_FromLongLong(topic->rootId().bare);
		}
	}
	return PyLong_FromLongLong(0);
}

int64 ActiveDialogId() {
	if (const auto controller = ActiveController()) {
		if (const auto peer = controller->activeChatCurrent().peer()) {
			return DialogId(peer);
		}
	}
	return CurrentDialog.load();
}

PyObject *NativeCurrentPeer(PyObject *self, PyObject *args) {
	if (const auto controller = ActiveController()) {
		if (const auto peer = controller->activeChatCurrent().peer()) {
			return PyLong_FromLongLong(DialogId(peer));
		}
	}
	return PyLong_FromLongLong(CurrentDialog.load());
}

PyObject *NativeSelfId(PyObject *self, PyObject *args) {
	if (const auto controller = ActiveController()) {
		return PyLong_FromLongLong(
			int64(controller->session().userId().bare));
	}
	return PyLong_FromLongLong(0);
}

PyObject *NativeConnectionState(PyObject*, PyObject*) {
	// ConnectionsManager states use different values from MTP::State.
	const auto state = ReadPluginSnapshot(2, [] {
		const auto controller = ActiveController();
		if (!controller) {
			return 2;
		}
		auto &session = controller->session();
		const auto dc = session.account().mtp().dcstate();
		if (dc == MTP::ConnectedState) {
			return session.updates().requestingDifference() ? 5 : 3;
		} else if (dc == MTP::DisconnectedState) {
			return 2;
		}
		return Core::App().settings().proxy().isEnabled() ? 4 : 1;
	});
	return PyLong_FromLong(state);
}

PyObject *NativeSystemState(PyObject*, PyObject*) {
	const auto bytes = ReadPluginSnapshot(QByteArray("{}"), [] {
		auto &app = Core::App();
		const auto screen = QGuiApplication::primaryScreen();
		auto result = QJsonObject{
			{ u"song_volume"_q, app.settings().songVolume() },
			{ u"notifications"_q, app.settings().desktopNotify() },
			{ u"passcode"_q, app.passcodeLocked() },
			{ u"active"_q, QGuiApplication::applicationState()
				== Qt::ApplicationActive },
			{ u"refresh_rate"_q, screen ? screen->refreshRate() : 60. },
			{ u"power_saving"_q, int(PowerSaving::Current()) },
			{ u"battery_saving"_q, app.batterySaving().enabled().value_or(
				false) },
			{ u"rtl"_q, style::RightToLeft() },
		};
#ifdef Q_OS_WIN
		auto memory = MEMORYSTATUSEX{ .dwLength = sizeof(MEMORYSTATUSEX) };
		if (GlobalMemoryStatusEx(&memory)) {
			result.insert(u"memory_total"_q, double(memory.ullTotalPhys));
			result.insert(u"memory_free"_q, double(memory.ullAvailPhys));
		}
		auto power = SYSTEM_POWER_STATUS();
		if (GetSystemPowerStatus(&power)) {
			result.insert(u"battery"_q, (power.BatteryFlag & 128)
				? -1
				: int(power.BatteryLifePercent));
			result.insert(u"charging"_q, power.ACLineStatus == 1);
		}
#endif // Q_OS_WIN
		auto transport = QString();
		for (const auto &entry : QNetworkInterface::allInterfaces()) {
			const auto flags = entry.flags();
			if (!(flags & QNetworkInterface::IsRunning)
				|| (flags & QNetworkInterface::IsLoopBack)) {
				continue;
			} else if (entry.type() == QNetworkInterface::Wifi) {
				transport = u"wifi"_q;
			} else if (transport.isEmpty()
				&& entry.type() == QNetworkInterface::Ethernet) {
				transport = u"ethernet"_q;
			}
		}
		result.insert(u"transport"_q, transport);
		return QJsonDocument(result).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeUiCommand(PyObject*, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	const auto bytes = ReadPluginSnapshot(
		QByteArray("{\"error\":\"timeout\"}"),
		[data = QByteArray(payload)] {
			return Exd::Widgets::Command(data);
		});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeSetSongVolume(PyObject*, PyObject *args) {
	auto value = 0.;
	if (!PyArg_ParseTuple(args, "d", &value)) {
		return nullptr;
	}
	crl::on_main([volume = std::clamp(value, 0., 1.)] {
		Media::Player::mixer()->setSongVolume(volume);
		Core::App().settings().setSongVolume(volume);
		Core::App().saveSettingsDelayed();
	});
	return Py_BuildValue("");
}

PyObject *NativeServerTime(PyObject*, PyObject*) {
	const auto before = QDateTime::currentMSecsSinceEpoch();
	const auto seconds = int64(base::unixtime::now());
	const auto after = QDateTime::currentMSecsSinceEpoch();
	const auto millis = (before / 1000 == after / 1000) ? after % 1000 : 0;
	return PyLong_FromLongLong(seconds * 1000 + millis);
}

PyObject *NativeGetSelectedAccount(PyObject *self, PyObject *args) {
	return PyLong_FromLongLong(0);
}

PyObject *NativePeerInfo(PyObject *self, PyObject *args) {
	long long dialog = 0;
	if (!PyArg_ParseTuple(args, "L", &dialog)) {
		return nullptr;
	}
	const auto bytes = ReadPluginSnapshot(QByteArray("{}"), [=] {
	const auto controller = ActiveController();
	const auto peer = controller ? ResolveDialog(&controller->session(), dialog) : nullptr;
	if (!peer) {
		return QByteArray("{}");
	}
	auto info = QJsonObject{
		{ u"id"_q, double(dialog) },
		{ u"dialog_id"_q, double(dialog) },
		{ u"type"_q, peer->isUser()
			? u"user"_q
			: peer->isChat() ? u"chat"_q : u"channel"_q },
		{ u"name"_q, peer->name() },
		{ u"username"_q, peer->username() },
		{ u"about"_q, peer->about() },
		{ u"blocked"_q, peer->isBlocked() },
	};
	if (const auto user = peer->asUser()) {
		info.insert(u"common_chats"_q, user->commonChatsCount());
		info.insert(u"phone"_q, user->phone());
		info.insert(u"bot"_q, user->isBot());
		info.insert(u"premium"_q, user->isPremium());
		info.insert(u"verified"_q, user->isVerified());
		info.insert(u"scam"_q, user->isScam());
		info.insert(u"fake"_q, user->isFake());
		info.insert(u"contact"_q, user->isContact());
		info.insert(u"deleted"_q, user->isInaccessible());
		info.insert(u"support"_q, user->isSupport());
		info.insert(u"bare_id"_q, QString::number(peerToUser(peer->id).bare));
		info.insert(u"access_hash"_q, QString::number(user->accessHash()));
		info.insert(u"self"_q, user->isSelf());
	} else if (const auto channel = peer->asChannel()) {
		info.insert(u"bare_id"_q, QString::number(peerToChannel(peer->id).bare));
		info.insert(u"access_hash"_q, QString::number(channel->accessHash()));
		info.insert(u"megagroup"_q, channel->isMegagroup());
		info.insert(u"forum"_q, channel->isForum());
		info.insert(u"verified"_q, channel->isVerified());
		info.insert(u"members"_q, channel->membersCount());
		info.insert(u"creator"_q, channel->amCreator());
		info.insert(u"left"_q, channel->haveLeft());
		info.insert(u"forbidden"_q, channel->isForbidden());
		info.insert(u"scam"_q, channel->isScam());
		info.insert(u"fake"_q, channel->isFake());
		info.insert(u"admin"_q, channel->amCreator() || channel->hasAdminRights());
	} else if (const auto chat = peer->asChat()) {
		info.insert(u"bare_id"_q, QString::number(peerToChat(peer->id).bare));
		info.insert(u"members"_q, chat->count);
		info.insert(u"creator"_q, chat->amCreator());
		info.insert(u"left"_q, chat->haveLeft());
		info.insert(u"forbidden"_q, chat->isForbidden());
		info.insert(u"admin"_q, chat->amCreator() || chat->hasAdminRights());
	}
	if (const auto history = peer->owner().historyLoaded(peer->id)) {
		info.insert(u"muted"_q, history->muted());
		info.insert(u"unread"_q, history->unreadCount());
		info.insert(
			u"typing"_q,
			history->sendActionPainter()->actionText());
	}
	return QJsonDocument(info).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeGetHistory(PyObject *self, PyObject *args) {
	long long dialog = 0;
	int limit = 20;
	if (!PyArg_ParseTuple(args, "L|i", &dialog, &limit)) {
		return nullptr;
	}
	limit = std::clamp(limit, 1, 500);
	const auto bytes = ReadPluginSnapshot(QByteArray("[]"), [=] {
		auto array = QJsonArray();
	    const auto controller = ActiveController();
	    const auto peer = controller ? ResolveDialog(&controller->session(), dialog) : nullptr;
	    const auto history = peer ? peer->owner().historyLoaded(peer->id) : nullptr;
	    if (history) {
	        auto seen = base::flat_set<int64>();
	        const auto add = [&](not_null<HistoryItem*> item) {
	            if (item->isRegular() && seen.emplace(item->id.bare).second) {
	                array.append(MessageToJson(item));
	            }
	        };
	        for (const auto &item : LoadedItems(history, limit)) {
	            add(item);
	        }
	        const auto &recent = Instance().recent;
	        for (auto it = recent.rbegin(); it != recent.rend() && array.size() < limit; ++it) {
	            if (it->value(u"dialog_id"_q).toInteger() != dialog) {
	                continue;
	            }
	            const auto id = MsgId(it->value(u"id"_q).toInteger());
	            if (const auto item = peer->owner().message(peer->id, id)) {
	                add(item);
	            }
	        }
	    }
		return QJsonDocument(array).toJson(QJsonDocument::Compact);
	});
	return Py_BuildValue("s", bytes.constData());
}

PyObject *NativeSendMedia(PyObject *self, PyObject *args) {
	long long dialog = 0;
	const char *kind = nullptr;
	const char *path = nullptr;
	const char *caption = nullptr;
	const char *entities = nullptr;
	long long reply = 0;
	int highQuality = 0;
	if (!PyArg_ParseTuple(args, "LssssLp",
			&dialog, &kind, &path, &caption, &entities, &reply, &highQuality)) {
		return nullptr;
	}
	const auto kindValue = QString::fromUtf8(kind);
	const auto pathValue = QString::fromUtf8(path);
	const auto captionValue = QString::fromUtf8(caption);
	const auto entitiesValue = QString::fromUtf8(entities);
	crl::on_main([=] {
		const auto controller = ActiveController();
		if (!controller) {
			return;
		}
		const auto session = &controller->session();
		const auto peer = ResolveDialog(session, dialog);
		if (!peer) {
			ShowToast(Exd::Text(
			"Чат для сообщения плагина не загружен.",
			"The chat for the plugin message is not loaded."));
			return;
		}
		auto file = Ui::PreparedFile(pathValue);
		file.caption = TextWithTags{
			captionValue,
			TextUtilities::ConvertEntitiesToTextTags(ParseEntities(entitiesValue)),
		};
		crl::async([=, file = std::move(file)]() mutable {
			Storage::PrepareDetails(file, 320, PhotoSideLimit());
			crl::on_main([=, file = std::move(file)]() mutable {
				const auto controller = ActiveController();
				if (!controller) {
					return;
				}
				const auto session = &controller->session();
				const auto peer = ResolveDialog(session, dialog);
				if (!peer) {
					return;
				}
				auto list = Ui::PreparedList();
				list.files.push_back(std::move(file));
				auto action = Api::SendAction(session->data().history(peer));
				if (reply > 0) {
					action.replyTo.messageId = FullMsgId(peer->id, MsgId(reply));
				}
				const auto photo = kindValue == u"photo"_q && !highQuality;
				BypassFlag = true;
				session->api().sendFiles(
					std::move(list),
					photo ? SendMediaType::Photo : SendMediaType::File,
					nullptr,
					action);
				BypassFlag = false;
			});
		});
	});
	return Py_BuildValue("");
}

PyObject *NativeEditMessage(PyObject *self, PyObject *args) {
	long long dialog = 0;
	long long msgId = 0;
	const char *text = nullptr;
	const char *entities = nullptr;
	if (!PyArg_ParseTuple(args, "LLss", &dialog, &msgId, &text, &entities)) {
		return nullptr;
	}
	const auto textValue = QString::fromUtf8(text);
	const auto entitiesValue = QString::fromUtf8(entities);
	crl::on_main([=] {
		const auto controller = ActiveController();
		if (!controller) {
			return;
		}
		const auto session = &controller->session();
		const auto peer = ResolveDialog(session, dialog);
		if (!peer) {
			return;
		}
		const auto item = session->data().message(FullMsgId(peer->id, MsgId(msgId)));
		if (!item) {
			ShowToast(u"Message not found"_q);
			return;
		}
		Api::EditTextMessage(
			item,
			TextWithEntities{ textValue, ParseEntities(entitiesValue) },
			{},
			{},
			[](mtpRequestId) {},
			[](const QString &error, mtpRequestId) {
				LOG(("Plugins: edit message failed %1").arg(error));
			},
			Api::MediaEdit{ .spoilered = item->media()
				&& item->media()->hasSpoiler() });
	});
	return Py_BuildValue("");
}

class RawRequestBare {
public:
	RawRequestBare() = default;
	explicit RawRequestBare(QVector<mtpPrime> data) : _data(std::move(data)) {
	}

	[[nodiscard]] uint32 type() const {
		return _data.isEmpty() ? 0 : uint32(_data[0]);
	}

	template <typename Accumulator>
	void write(Accumulator &to) const {
		for (auto i = 1; i < _data.size(); ++i) {
			tl::Writer<Accumulator>::Put(to, uint32(_data[i]));
		}
	}

	template <typename Prime>
	[[nodiscard]] bool read(
			const Prime *&from,
			const Prime *end,
			uint32 cons = 0) {
		_data.clear();
		_data.push_back(mtpPrime(cons));
		while (from < end) {
			_data.push_back(mtpPrime(*from++));
		}
		return true;
	}

	[[nodiscard]] const QVector<mtpPrime> &primes() const {
		return _data;
	}

	[[nodiscard]] QByteArray bytes() const {
		return QByteArray(
			reinterpret_cast<const char*>(_data.constData()),
			_data.size() * sizeof(mtpPrime));
	}

	using ResponseType = tl::boxed<RawRequestBare>;

private:
	QVector<mtpPrime> _data;

};

using RawRequest = tl::boxed<RawRequestBare>;

[[nodiscard]] base::flat_set<mtpRequestId> &PluginRequests() {
	static auto result = base::flat_set<mtpRequestId>();
	return result;
}

mtpRequestId RememberPluginRequest(mtpRequestId id) {
	if (id) {
		auto &list = PluginRequests();
		if (list.size() > 4096) {
			list.erase(list.begin(), list.begin() + 2048);
		}
		list.emplace(id);
	}
	return id;
}

void ApplyRawUpdates(
		not_null<Main::Session*> session,
		const QVector<mtpPrime> &primes) {
	if (primes.isEmpty()) {
		return;
	}
	switch (mtpTypeId(primes[0])) {
	case mtpc_updateShortSentMessage:
		session->updates().getDifference();
		return;
	case mtpc_updatesTooLong:
	case mtpc_updateShortMessage:
	case mtpc_updateShortChatMessage:
	case mtpc_updateShort:
	case mtpc_updatesCombined:
	case mtpc_updates: break;
	default: return;
	}
	auto updates = MTPUpdates();
	auto from = primes.constData();
	if (updates.read(from, from + primes.size())) {
		session->api().applyUpdates(updates);
	}
}

PyObject *NativeSendRawRequest(PyObject *self, PyObject *args) {
	const char *encoded = nullptr;
	const char *callbackId = nullptr;
	if (!PyArg_ParseTuple(args, "ss", &encoded, &callbackId)) {
		return nullptr;
	}
	const auto bytes = QByteArray::fromBase64(QByteArray(encoded));
	const auto callback = QString::fromUtf8(callbackId);
	const auto controller = ActiveController();
	if (!controller || bytes.size() < 4 || (bytes.size() % 4) != 0) {
		return PyLong_FromLongLong(0);
	}
	auto primes = QVector<mtpPrime>(bytes.size() / 4);
	memcpy(primes.data(), bytes.constData(), bytes.size());
	if (!SandboxRequestAllowed(primes)) {
		LOG(("Plugins: blocked request %1").arg(uint32(primes[0]), 8, 16, QChar('0')));
		crl::on_main([=] {
			Call(u"request_callback"_q, QJsonObject{
				{ u"id"_q, callback },
				{ u"error"_q, u"REQUEST_BLOCKED_BY_EXDESKTOP"_q },
				{ u"code"_q, 403 },
			});
		});
		return PyLong_FromLongLong(0);
	}
	const auto session = &controller->session();
	const auto id = session->api().request(
		RawRequest(RawRequestBare(std::move(primes)))
	).done([=](const RawRequest &result) {
		ApplyRawUpdates(session, result.primes());
		Call(u"request_callback"_q, QJsonObject{
			{ u"id"_q, callback },
			{ u"raw"_q, QString::fromLatin1(result.bytes().toBase64()) },
		});
	}).fail([=](const MTP::Error &error) {
		Call(u"request_callback"_q, QJsonObject{
			{ u"id"_q, callback },
			{ u"error"_q, error.type() },
			{ u"code"_q, error.code() },
		});
	}).send();
	return PyLong_FromLongLong(RememberPluginRequest(id));
}

PyObject *NativeSendRequest(PyObject *self, PyObject *args) {
	const char *requestJson = nullptr;
	const char *callbackId = nullptr;
	if (!PyArg_ParseTuple(args, "ss", &requestJson, &callbackId)) {
		return nullptr;
	}
	const auto payload = QJsonDocument::fromJson(
		QString::fromUtf8(requestJson).toUtf8()).object();
	const auto name = payload.value(u"request"_q).toString();
	const auto params = payload.value(u"params"_q).toObject();
	const auto callback = QString::fromUtf8(callbackId);
	const auto finish = [=](const QJsonObject &response, const QString &error) {
		Call(u"request_callback"_q, QJsonObject{
			{ u"id"_q, callback },
			{ u"response"_q, response },
			{ u"error"_q, error },
		});
	};
	const auto controller = ActiveController();
	if (!controller || name.isEmpty()) {
		return PyLong_FromLongLong(0);
	}
	const auto session = &controller->session();
	if (name == u"messages_setTyping"_q || name == u"setTyping"_q) {
		const auto peer = ResolveDialog(
			session,
			int64(params.value(u"peer"_q).toDouble()));
		if (!peer) {
			finish({}, u"peer not found"_q);
			return PyLong_FromLongLong(0);
		}
		const auto id = session->api().request(MTPmessages_SetTyping(
			MTP_flags(MTPmessages_SetTyping::Flag(0)),
			peer->input(),
			MTP_int(0),
			MTP_sendMessageTypingAction()
		)).done([=](const MTPBool &result) {
			finish({}, QString());
		}).fail([=](const MTP::Error &error) {
			finish({}, error.type());
		}).send();
		return PyLong_FromLongLong(RememberPluginRequest(id));
	}
	if (name == u"account_updateStatus"_q || name == u"updateStatus"_q) {
		const auto offline = params.value(u"offline"_q).toBool();
		const auto id = session->api().request(MTPaccount_UpdateStatus(
			MTP_bool(offline)
		)).done([=](const MTPBool &result) {
			finish({}, QString());
		}).fail([=](const MTP::Error &error) {
			finish({}, error.type());
		}).send();
		return PyLong_FromLongLong(RememberPluginRequest(id));
	}
	LOG(("Plugins: send_request: unknown request %1").arg(name));
	return PyLong_FromLongLong(0);
}

PyObject *NativeViewsShowSheet(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	Exd::Views::ShowSheet(QString::fromUtf8(payload));
	return Py_BuildValue("");
}

PyObject *NativeViewsUpdate(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	Exd::Views::Update(QString::fromUtf8(payload));
	return Py_BuildValue("");
}

PyObject *NativeViewsDismissSheet(PyObject *self, PyObject *args) {
	long long sheetId = 0;
	if (!PyArg_ParseTuple(args, "L", &sheetId)) {
		return nullptr;
	}
	Exd::Views::DismissSheet(sheetId);
	return Py_BuildValue("");
}

PyObject *NativeViewsShowOverlay(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	Exd::Views::ShowOverlay(QString::fromUtf8(payload));
	return Py_BuildValue("");
}

PyObject *NativeViewsUpdateOverlay(PyObject *self, PyObject *args) {
	const char *payload = nullptr;
	if (!PyArg_ParseTuple(args, "s", &payload)) {
		return nullptr;
	}
	Exd::Views::UpdateOverlay(QString::fromUtf8(payload));
	return Py_BuildValue("");
}

PyObject *NativeViewsRemoveOverlay(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	Exd::Views::RemoveOverlay(id);
	return Py_BuildValue("");
}

PyObject *NativeViewsRenderCanvas(PyObject *self, PyObject *args) {
	long long canvasId = 0;
	int width = 0;
	int height = 0;
	const char *ops = nullptr;
	if (!PyArg_ParseTuple(args, "Liis", &canvasId, &width, &height, &ops)) {
		return nullptr;
	}
	Exd::Views::RenderCanvas(
		canvasId, width, height, QString::fromUtf8(ops));
	return Py_BuildValue("");
}

PyObject *NativeMeasureText(PyObject *self, PyObject *args) {
	const char *text = nullptr;
	int size = 16;
	int bold = 0;
	if (!PyArg_ParseTuple(args, "sii", &text, &size, &bold)) {
		return nullptr;
	}
	return PyFloat_FromDouble(Exd::Views::MeasureText(
		QString::fromUtf8(text), size, bool(bold)));
}

PyObject *NativeUiMetrics(PyObject *self, PyObject *args) {
	return Py_BuildValue("s", Exd::Views::UiMetrics().toUtf8().constData());
}

PyObject *NativeViewGeometry(PyObject *self, PyObject *args) {
	long long id = 0;
	if (!PyArg_ParseTuple(args, "L", &id)) {
		return nullptr;
	}
	return Py_BuildValue(
		"s",
		Exd::Views::ViewGeometry(id).toUtf8().constData());
}

PyObject *NativeThemeColor(PyObject *self, PyObject *args) {
	const char *name = nullptr;
	if (!PyArg_ParseTuple(args, "s", &name)) {
		return nullptr;
	}
	return PyLong_FromLongLong(Exd::Views::ThemeColor(QString::fromUtf8(name)));
}

PyMethodDef NativeMethods[] = {
	{ "log", NativeLog, METH_VARARGS, nullptr },
	{ "toast_show", NativeToastShow, METH_VARARGS, nullptr },
	{ "toast_hide", NativeToastHide, METH_VARARGS, nullptr },
	{ "toast", NativeToast, METH_VARARGS, nullptr },
	{ "open_url", NativeOpenUrl, METH_VARARGS, nullptr },
	{ "copy", NativeCopy, METH_VARARGS, nullptr },
	{ "pick_file", NativePickFile, METH_VARARGS, nullptr },
	{ "send_message", NativeSendMessage, METH_VARARGS, nullptr },
	{ "run_on_main", NativeRunOnMain, METH_VARARGS, nullptr },
	{ "show_alert", NativeShowAlert, METH_VARARGS, nullptr },
	{ "update_alert", NativeUpdateAlert, METH_VARARGS, nullptr },
	{ "webview_open", NativeWebviewOpen, METH_VARARGS, nullptr },
	{ "set_ui_hooks", NativeSetUiHooks, METH_VARARGS, nullptr },
	{ "refresh_messages", NativeRefreshMessages, METH_NOARGS, nullptr },
	{ "pick_peers", NativePickPeers, METH_VARARGS, nullptr },
	{ "player_state", NativePlayerState, METH_VARARGS, nullptr },
    { "player_playlist", NativePlayerPlaylist, METH_NOARGS, nullptr },
	{ "dialogs_list", NativeDialogsList, METH_VARARGS, nullptr },
	{ "compose_get", NativeComposeGet, METH_VARARGS, nullptr },
	{ "compose_set", NativeComposeSet, METH_VARARGS, nullptr },
    { "compose_cursor", NativeComposeCursor, METH_NOARGS, nullptr },
    { "selected_messages", NativeSelectedMessages, METH_NOARGS, nullptr },
    { "compose_edit", NativeComposeEdit, METH_VARARGS, nullptr },
	{ "compose_info", NativeComposeInfo, METH_VARARGS, nullptr },
	{ "select_dialog_filter", NativeSelectDialogFilter, METH_VARARGS, nullptr },
	{ "dialog_filters", NativeDialogFilters, METH_VARARGS, nullptr },
	{ "player_action", NativePlayerAction, METH_VARARGS, nullptr },
	{ "webview_eval", NativeWebviewEval, METH_VARARGS, nullptr },
	{ "webview_close", NativeWebviewClose, METH_VARARGS, nullptr },
	{ "settings_changed", NativeSettingsChanged, METH_VARARGS, nullptr },
	{ "plugins_changed", NativePluginsChanged, METH_VARARGS, nullptr },
	{ "open_plugin_settings", NativeOpenPluginSettings, METH_VARARGS, nullptr },
	{ "install_file", NativeInstallFile, METH_VARARGS, nullptr },
	{ "share_plugin", NativeSharePlugin, METH_VARARGS, nullptr },
	{ "peer_by_username", NativePeerByUsername, METH_VARARGS, nullptr },
	{ "current_topic", NativeCurrentTopic, METH_VARARGS, nullptr },
	{ "media_info", NativeMediaInfo, METH_VARARGS, nullptr },
	{ "sticker_set", NativeStickerSet, METH_VARARGS, nullptr },
	{ "sticker_sets", NativeStickerSets, METH_VARARGS, nullptr },
	{ "recent_stickers", NativeRecentStickers, METH_VARARGS, nullptr },
	{ "media_view_action", NativeMediaViewAction, METH_VARARGS, nullptr },
	{ "media_view_shown", NativeMediaViewShown, METH_VARARGS, nullptr },
	{ "audio_play", NativeAudioPlay, METH_VARARGS, nullptr },
	{ "audio_stop", NativeAudioStop, METH_VARARGS, nullptr },
	{ "views_release_canvas", NativeReleaseCanvas, METH_VARARGS, nullptr },
	{ "frames_info", NativeFramesInfo, METH_VARARGS, nullptr },
	{ "frames_render", NativeRenderFrame, METH_VARARGS, nullptr },
	{ "peer_photo", NativePeerPhoto, METH_VARARGS, nullptr },
	{ "audio_seek", NativeAudioSeek, METH_VARARGS, nullptr },
	{ "media_packets", NativeMediaPackets, METH_VARARGS, nullptr },
	{ "media_mux", NativeMediaMux, METH_VARARGS, nullptr },
	{ "audio_state", NativeAudioState, METH_VARARGS, nullptr },
	{ "video_frame", NativeVideoFrame, METH_VARARGS, nullptr },
	{ "views_show_overlay", NativeViewsShowOverlay, METH_VARARGS, nullptr },
	{ "views_update_overlay", NativeViewsUpdateOverlay, METH_VARARGS, nullptr },
	{ "views_remove_overlay", NativeViewsRemoveOverlay, METH_VARARGS, nullptr },
	{ "cancel_request", NativeCancelRequest, METH_VARARGS, nullptr },
	{ "compose_reply", NativeComposeReply, METH_VARARGS, nullptr },
	{ "message_info", NativeMessageInfo, METH_VARARGS, nullptr },
	{ "download_document", NativeDownloadDocument, METH_VARARGS, nullptr },
    { "document_progress", NativeDocumentProgress, METH_VARARGS, nullptr },
	{ "document_state", NativeDocumentState, METH_VARARGS, nullptr },
	{ "current_peer", NativeCurrentPeer, METH_VARARGS, nullptr },
	{ "mention_results", NativeMentionResults, METH_VARARGS, nullptr },
	{ "get_selected_account", NativeGetSelectedAccount, METH_VARARGS, nullptr },
	{ "self_id", NativeSelfId, METH_VARARGS, nullptr },
	{ "connection_state", NativeConnectionState, METH_NOARGS, nullptr },
	{ "server_time_ms", NativeServerTime, METH_NOARGS, nullptr },
	{ "system_state", NativeSystemState, METH_NOARGS, nullptr },
	{ "set_song_volume", NativeSetSongVolume, METH_VARARGS, nullptr },
	{ "ui_command", NativeUiCommand, METH_VARARGS, nullptr },
	{ "peer_info", NativePeerInfo, METH_VARARGS, nullptr },
	{ "get_history", NativeGetHistory, METH_VARARGS, nullptr },
	{ "send_media", NativeSendMedia, METH_VARARGS, nullptr },
	{ "edit_message", NativeEditMessage, METH_VARARGS, nullptr },
	{ "send_request", NativeSendRequest, METH_VARARGS, nullptr },
	{ "send_raw_request", NativeSendRawRequest, METH_VARARGS, nullptr },
	{ "views_show_sheet", NativeViewsShowSheet, METH_VARARGS, nullptr },
	{ "views_update", NativeViewsUpdate, METH_VARARGS, nullptr },
	{ "views_dismiss_sheet", NativeViewsDismissSheet, METH_VARARGS, nullptr },
	{ "views_render_canvas", NativeViewsRenderCanvas, METH_VARARGS, nullptr },
	{ "measure_text", NativeMeasureText, METH_VARARGS, nullptr },
	{ "ui_metrics", NativeUiMetrics, METH_VARARGS, nullptr },
	{ "view_geometry", NativeViewGeometry, METH_VARARGS, nullptr },
	{ "theme_color", NativeThemeColor, METH_VARARGS, nullptr },
	{ "sbx_install", NativeSbxInstall, METH_VARARGS, nullptr },
	{ "sbx_state", NativeSbxState, METH_NOARGS, nullptr },
	{ "sbx_push", NativeSbxPush, METH_VARARGS, nullptr },
	{ "sbx_pop", NativeSbxPop, METH_VARARGS, nullptr },
	{ "sbx_owner", NativeSbxOwner, METH_NOARGS, nullptr },
	{ "sbx_ticket", NativeSbxTicket, METH_NOARGS, nullptr },
	{ "sbx_thread_entry", NativeSbxThreadEntry, METH_VARARGS, nullptr },
	{ "sbx_create_dynamic", NativeSbxCreateDynamic, METH_VARARGS, nullptr },
	{ "sbx_create_builtin", NativeSbxCreateBuiltin, METH_VARARGS, nullptr },
	{ "sbx_prompt", NativeSbxPrompt, METH_VARARGS, nullptr },
	{ "sbx_toast", NativeSbxToast, METH_VARARGS, nullptr },
	{ "sbx_secrets", NativeSbxSecrets, METH_NOARGS, nullptr },
	{ nullptr, nullptr, 0, nullptr },
};

PyModuleDef NativeModule = {
	PyModuleDef_HEAD_INIT,
	"_extera",
	nullptr,
	-1,
	NativeMethods,
};

PyObject *InitNativeModule() {
	return PyModule_Create(&NativeModule);
}

[[nodiscard]] QString PythonErrorText() {
	PyObject *type = nullptr;
	PyObject *value = nullptr;
	PyObject *trace = nullptr;
	PyErr_Fetch(&type, &value, &trace);
	if (!type) {
		return u"Unknown Python error"_q;
	}
	PyErr_NormalizeException(&type, &value, &trace);
	auto result = QString();
	if (const auto module = PyImport_ImportModule("traceback")) {
		if (const auto format = PyObject_GetAttrString(module, "format_exception")) {
			const auto none = Py_BuildValue("");
			const auto lines = PyObject_CallFunctionObjArgs(
				format,
				type,
				value ? value : none,
				trace ? trace : none,
				nullptr);
			Py_XDECREF(none);
			if (lines) {
				const auto count = PyList_Check(lines) ? PyList_Size(lines) : 0;
				for (auto i = Py_ssize_t(0); i != count; ++i) {
					if (const auto text = PyUnicode_AsUTF8(PyList_GetItem(lines, i))) {
						result += QString::fromUtf8(text);
					}
				}
				Py_DECREF(lines);
			}
			Py_DECREF(format);
		}
		Py_DECREF(module);
	}
	if (result.isEmpty() && value) {
		if (const auto text = PyObject_Str(value)) {
			if (const auto utf = PyUnicode_AsUTF8(text)) {
				result = QString::fromUtf8(utf);
			}
			Py_DECREF(text);
		}
	}
	PyErr_Clear();
	Py_XDECREF(type);
	Py_XDECREF(value);
	Py_XDECREF(trace);
	return result.trimmed();
}

[[nodiscard]] bool InitInterpreter(const QString &runtime) {
	auto config = PyConfig();
	PyConfig_InitIsolatedConfig(&config);
	const auto finish = [&](PyStatus status) {
		if (PyStatus_Exception(status)) {
			Instance().error = QString::fromUtf8(status.err_msg
				? status.err_msg
				: "Python init failed");
			PyConfig_Clear(&config);
			return false;
		}
		return true;
	};
#ifdef Q_OS_WIN
	const auto home = QDir::toNativeSeparators(runtime).toStdWString();
	if (!finish(PyConfig_SetString(&config, &config.home, home.c_str()))) {
		return false;
	}
	config.module_search_paths_set = 1;
	const auto paths = QStringList{
		runtime + u"python311.zip"_q,
		runtime + u"extera"_q,
		runtime,
		runtime + u"Lib/site-packages"_q,
	};
	for (const auto &path : paths) {
		const auto value = QDir::toNativeSeparators(path).toStdWString();
		if (!finish(PyWideStringList_Append(
				&config.module_search_paths,
				value.c_str()))) {
			return false;
		}
	}
#else
	{
		const auto executable = QFileInfo(CheckDirectory().isEmpty()
			? (cExeDir() + cExeName())
			: QCoreApplication::applicationFilePath()).absoluteFilePath().toStdWString();
		if (!finish(PyConfig_SetString(
				&config,
				&config.executable,
				executable.c_str()))) {
			return false;
		}
	}
	for (const auto &candidate : {
			ExeDirectory() + u"../Resources/python311"_q,
#ifdef Q_OS_MAC
			cExeDir() + u"python311"_q }) {
#else // Q_OS_MAC
			ExeDirectory() + u"python311"_q }) {
#endif // Q_OS_MAC
		if (QDir(candidate).exists(u"lib"_q)) {
			const auto home = QDir(candidate).absolutePath().toStdWString();
			if (!finish(PyConfig_SetString(
					&config,
					&config.home,
					home.c_str()))) {
				return false;
			}
			if (!QDir(candidate).exists(u"lib64"_q)
				&& !finish(PyConfig_SetString(
					&config,
					&config.platlibdir,
					L"lib"))) {
				return false;
			}
			break;
		}
	}
#endif
	const auto cache = QDir(cWorkingDir()).absoluteFilePath(
		CheckDirectory().isEmpty()
			? u"tdata/plugins/settings/_bytecode"_q
			: u"../../settings/_bytecode"_q);
	QDir().mkpath(cache);
	config.write_bytecode = 1;
	config.install_signal_handlers = 0;
	if (!finish(PyConfig_SetString(
			&config,
			&config.pycache_prefix,
			QDir::toNativeSeparators(cache).toStdWString().c_str()))) {
		return false;
	}
	if (!finish(Py_InitializeFromConfig(&config))) {
		return false;
	}
	PyConfig_Clear(&config);

#ifndef Q_OS_WIN
	PyObject *sysPath = PySys_GetObject("path");
	if (sysPath && PyList_Check(sysPath)) {
		const auto extraPaths = QStringList{
			runtime + u"extera"_q,
			runtime,
			runtime + u"site-packages"_q,
			DataPath() + u"plugins"_q,
			QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + u"/python/extera"_q,
			QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + u"/python"_q,
		};
		for (auto it = extraPaths.rbegin(); it != extraPaths.rend(); ++it) {
			const auto &path = *it;
			const auto uPath = QDir::toNativeSeparators(path).toUtf8();
			if (PyObject *pPath = PyUnicode_FromString(uPath.constData())) {
				PyList_Insert(sysPath, 0, pPath);
				Py_DECREF(pPath);
			}
		}
	}
#endif

	return true;
}

} // namespace

bool IsPluginFile(const QString &path) {
	for (const auto &extension : {
			u".plugin"_q,
			u".elyx"_q,
			u".eaf"_q,
			u".elyx.zip"_q,
			u".eaf.zip"_q }) {
		if (path.endsWith(extension, Qt::CaseInsensitive)) {
			return true;
		}
	}
	return false;
}

bool Available() {
#ifdef Q_OS_WIN
	return QFile::exists(RuntimePath() + u"python311.dll"_q)
		&& QFile::exists(RuntimePath() + u"extera/extera_host.py"_q);
#else // Q_OS_WIN
	return QFile::exists(RuntimePath() + u"extera/extera_host.py"_q);
#endif // Q_OS_WIN
}

bool Started() {
	return Instance().started;
}

QString RuntimeError() {
	return Instance().error;
}

int RunPortCheck(const QString &directory, const QString &folder) {
	CheckDirectory() = directory;
	cSetWorkingDir(folder + '/');
#ifdef Q_OS_WIN
	const auto dll = QDir::toNativeSeparators(
		RuntimePath() + u"python311.dll"_q).toStdWString();
	if (!LoadLibraryExW(
			dll.c_str(),
			nullptr,
			LOAD_WITH_ALTERED_SEARCH_PATH)) {
		return 2;
	}
#endif // Q_OS_WIN
	if (!InitInterpreter(RuntimePath())) {
		return 3;
	}
	const auto module = PyImport_ImportModule("exd_port_run");
	if (!module) {
		return 4;
	}
	const auto path = folder.toUtf8();
	const auto result = PyObject_CallMethod(
		module,
		"main",
		"s",
		path.constData());
	return result ? 0 : 5;
}

void Start() {
	auto &state = Instance();
	if (state.started || !Exd::Bool(u"plugins_enabled"_q)) {
		return;
	}
	if (!Available()) {
		state.error = Exd::Text(
			"Рядом с приложением нет Python для плагинов.",
			"Python runtime was not found in the application.");
		return;
	}
#ifdef Q_OS_WIN
	const auto dll = QDir::toNativeSeparators(
		RuntimePath() + u"python311.dll"_q).toStdWString();
	if (!LoadLibraryExW(
			dll.c_str(),
			nullptr,
			LOAD_WITH_ALTERED_SEARCH_PATH)) {
		const auto code = GetLastError();
		state.error = tr::lng_exd_plugins_dll_failed(
			tr::now,
			lt_code,
			QString::number(code));
		return;
	}
#endif // Q_OS_WIN
	if (PyImport_AppendInittab("_extera", InitNativeModule) == -1) {
		state.error = u"Native module registration failed"_q;
		return;
	}
	LOG(("Plugins: runtime %1").arg(RuntimePath()));
	if (!InitInterpreter(RuntimePath())) {
		LOG(("Plugins Error: %1").arg(state.error));
		return;
	}
	const auto module = PyImport_ImportModule("extera_host");
	if (!module) {
		const auto details = PythonErrorText();
		LOG(("Plugins Error: extera_host import failed: %1").arg(details));
		state.error = u"extera_host import failed: "_q
			+ details.split('\n').last();
		state.mainThread = PyEval_SaveThread();
		return;
	}
	state.dispatch = PyObject_GetAttrString(module, "dispatch");
	Py_DECREF(module);
	state.mainThread = PyEval_SaveThread();
	state.started = (state.dispatch != nullptr);
	if (!state.started) {
		return;
	}
	QDir().mkpath(DataPath() + u"plugins"_q);
	style::PaletteChanged() | rpl::on_next([] {
		[[maybe_unused]] const auto ignored = InterceptClientEvent(
			u"theme_changed"_q,
			nullptr);
	}, state.lifetime);
	Lang::Updated() | rpl::on_next([last = Lang::Id()]() mutable {
		const auto id = Lang::Id();
		if (std::exchange(last, id) != id) {
			Call(u"event"_q, QJsonObject{
				{ u"type"_q, u"language"_q },
				{ u"lang"_q, id },
			});
		}
	}, state.lifetime);
	RefreshSecrets();
	[[maybe_unused]] static const auto secretsTimer = [] {
		const auto timer = new QTimer(QCoreApplication::instance());
		QObject::connect(timer, &QTimer::timeout, [] { RefreshSecrets(); });
		timer->start(30000);
		return timer;
	}();
	if (QFile::exists(HangMarkerPath())) {
		QFile::remove(HangMarkerPath());
		EnterAutoSafeMode(true);
	}
	if (QFile::exists(StartMarkerPath())
		&& !Exd::Bool(u"plugins_safe_mode"_q)
		&& !Exd::Bool(u"plugins_no_auto_safe"_q)) {
		Exd::Config::Instance().setBool(u"plugins_safe_mode"_q, true);
		Exd::Config::Instance().saveNow();
		ShowAutoSafeModeBox();
	}
	{
		auto marker = QFile(StartMarkerPath());
		if (marker.open(QIODevice::WriteOnly)) {
			marker.write("1");
		}
	}
	Call(u"init"_q, QJsonObject{
		{ u"plugins"_q, DataPath() + u"plugins"_q },
		{ u"settings"_q, DataPath() + u"settings"_q },
		{ u"safe_mode"_q, Exd::Bool(u"plugins_safe_mode"_q) },
		{ u"unknown_sources"_q, Exd::Bool(u"plugins_unknown_sources"_q) },
		{ u"sandbox_level"_q, Exd::Int(u"plugins_guard_level"_q) },
		{ u"lang"_q, Lang::Id() },
		{ u"client_version"_q, Exd::Update::VersionText() },
	});
	Exd::Config::Instance().intChanges(
		u"plugins_guard_level"_q
	) | rpl::on_next([](int level) {
		SandboxQuery(u"set_level"_q, QString::number(level));
	}, state.lifetime);
	Call(u"event"_q, QJsonObject{
		{ u"type"_q, u"app"_q },
		{ u"name"_q, u"app_start"_q },
	});
	// The window may have opened before the Python host registered its hooks.
	if (const auto controller = ActiveController()) {
		const auto peer = controller->activeChatCurrent().peer();
		NotifyScreen(u"chat"_q, peer ? DialogId(peer) : 0);
	}
	Exd::Config::Instance().boolChanges(
		u"plugins_safe_mode"_q
	) | rpl::on_next([](bool enabled) {
		Call(u"safe_mode"_q, QJsonObject{ { u"enabled"_q, enabled } });
		Instance().listChanges.fire({});
	}, state.lifetime);
	Exd::Config::Instance().boolChanges(
		u"plugins_unknown_sources"_q
	) | rpl::on_next([](bool enabled) {
		Call(u"unknown_sources"_q, QJsonObject{ { u"enabled"_q, enabled } });
		Instance().listChanges.fire({});
	}, state.lifetime);
	StartWatchdog();
	// Only a crash right after the start means that a plugin is to blame.
	base::call_delayed(20000, [] {
		QFile::remove(StartMarkerPath());
	});
	state.listChanges.fire({});
}

void Shutdown() {
	auto &state = Instance();
	if (!state.started) {
		return;
	}
	Call(u"event"_q, QJsonObject{
		{ u"type"_q, u"app"_q },
		{ u"name"_q, u"app_stop"_q },
	});
	Call(u"shutdown"_q);
	WatchdogRunning = false;
	state.started = false;
	state.pendingEvents.clear();
	QFile::remove(StartMarkerPath());
}

QJsonValue Call(const QString &method, const QJsonObject &args) {
	auto &state = Instance();
	if (!state.started) {
		return QJsonValue();
	}
	const auto payload = QJsonDocument(args).toJson(QJsonDocument::Compact);
	auto response = QString();
	const auto outer = (CallStarted.load() == 0);
	if (outer) {
		CallStarted = crl::now();
	}
	const auto callStart = crl::now();
	{
		auto gil = Gil();
		Exd::CrashLog::SetPluginContext(
			method,
			args.value(u"id"_q).toString());
		const auto result = PyObject_CallFunction(
			state.dispatch,
			"ss",
			method.toUtf8().constData(),
			payload.constData());
		if (result) {
			response = FromPy(result);
			Py_DECREF(result);
		} else {
			PyErr_Print();
		}
	}
	if (const auto spent = crl::now() - callStart; spent > 300) {
		LOG(("Plugins Warning: %1 took %2 ms").arg(method).arg(spent));
	}
	if (outer) {
		CallStarted = 0;
		if (HangReported.exchange(false)) {
			QFile::remove(HangMarkerPath());
			LOG(("Plugins Error: %1 blocked the interface").arg(method));
			EnterAutoSafeMode(true);
		}
	}
	if (response.isEmpty()) {
		return QJsonValue();
	}
	const auto object = QJsonDocument::fromJson(response.toUtf8()).object();
	if (!object.value(u"ok"_q).toBool()) {
		LOG(("Plugins Error: %1 failed: %2"
			).arg(method
			).arg(object.value(u"error"_q).toString()));
		return QJsonValue();
	}
	return object.value(u"result"_q);
}

void CallAsync(
		const QString &method,
		const QJsonObject &args,
		Fn<void(QJsonValue)> done) {
	const auto dispatch = Instance().dispatch;
	if (!Instance().started || !dispatch) {
		done(QJsonValue());
		return;
	}
	const auto name = method.toUtf8();
	const auto payload = QJsonDocument(args).toJson(QJsonDocument::Compact);
	crl::async([=] {
		auto response = QString();
		const auto gil = PyGILState_Ensure();
		++SandboxDepth;
		if (const auto result = PyObject_CallFunction(
				dispatch,
				"ss",
				name.constData(),
				payload.constData())) {
			response = FromPy(result);
			Py_DECREF(result);
		} else {
			PyErr_Clear();
		}
		--SandboxDepth;
		PyGILState_Release(gil);
		const auto object = QJsonDocument::fromJson(
			response.toUtf8()).object();
		const auto value = object.value(u"ok"_q).toBool()
			? object.value(u"result"_q)
			: QJsonValue();
		crl::on_main([=] { done(value); });
	});
}

QJsonValue SandboxQuery(
		const QString &method,
		const QString &first,
		const QString &second,
		const QString &third,
		const QStringList &paths) {
	auto &state = Instance();
	if (!state.started || !SandboxQueryFn) {
		return QJsonValue();
	}
	auto response = QByteArray();
	{
		auto gil = Gil();
		++SandboxDepth;
		const auto list = PyList_New(0);
		for (const auto &path : paths) {
			const auto item = PyUnicode_FromString(path.toUtf8().constData());
			PyList_Append(list, item);
			Py_XDECREF(item);
		}
		const auto result = PyObject_CallFunction(
			SandboxQueryFn,
			"ssssO",
			method.toUtf8().constData(),
			first.toUtf8().constData(),
			second.toUtf8().constData(),
			third.toUtf8().constData(),
			list);
		Py_XDECREF(list);
		if (result && PyUnicode_Check(result)) {
			if (const auto utf = PyUnicode_AsUTF8(result)) {
				response = QByteArray(utf);
			}
		}
		Py_XDECREF(result);
		PyErr_Clear();
		--SandboxDepth;
	}
	const auto document = QJsonDocument::fromJson(response);
	if (document.isObject()) {
		return document.object();
	} else if (document.isArray()) {
		return document.array();
	}
	return QJsonValue(response == "true");
}

bool Bypassing() {
	return BypassFlag;
}

int64 DialogId(not_null<PeerData*> peer) {
	if (const auto user = peer->asUser()) {
		return int64(peerToUser(user->id).bare);
	} else if (const auto chat = peer->asChat()) {
		return -int64(peerToChat(chat->id).bare);
	} else if (const auto channel = peer->asChannel()) {
		return -int64(peerToChannel(channel->id).bare);
	}
	return 0;
}

SendResult OnSendMessage(
		not_null<History*> history,
		const QString &text,
		MsgId replyTo) {
	if (!Instance().started || BypassFlag) {
		return {};
	}
	const auto dialog = DialogId(history->peer);
	CurrentDialog = dialog;
	const auto result = Call(u"send_hook"_q, QJsonObject{
		{ u"peer"_q, double(dialog) },
		{ u"text"_q, text },
		{ u"reply_to"_q, double(replyTo.bare) },
	}).toObject();
	const auto strategy = result.value(u"strategy"_q).toString();
	if (strategy == u"cancel"_q) {
		return { SendStrategy::Cancel };
	} else if (strategy == u"modify"_q) {
		return {
			SendStrategy::Modify,
			result.value(u"text"_q).toString(),
			EntitiesFromJsonArray(result.value(u"entities"_q).toArray()),
			result.value(u"quote"_q).toBool(),
		};
	}
	return {};
}

std::vector<MenuItem> MenuItems(
		const QString &type,
		QJsonObject context) {
	auto result = std::vector<MenuItem>();
	context.insert(u"type"_q, type);
	const auto list = Call(u"menu_list"_q, context).toArray();
	for (const auto &value : list) {
		const auto entry = value.toObject();
		result.push_back({
			entry.value(u"id"_q).toString(),
			entry.value(u"text"_q).toString(),
			entry.value(u"icon"_q).toString(),
		});
	}
	return result;
}

void ClickMenuItem(const QString &id, QJsonObject context) {
	if (context.contains(u"peer"_q)) {
		CurrentDialog = int64(context.value(u"peer"_q).toDouble());
	}
	Call(u"menu_click"_q, QJsonObject{
		{ u"id"_q, id },
		{ u"context"_q, context },
	});
}

rpl::producer<> listChanges() {
	return Instance().listChanges.events();
}

rpl::producer<> FilterTabsChanges() {
	return Instance().filterTabsChanges.events();
}

QJsonObject FilterTabsEvent(QJsonObject args) {
	auto &state = Instance();
	if (!state.started || state.uiHookInFlight || !HasUiHook(u"filter_tab"_q)) {
		return {};
	}
	state.uiHookInFlight = true;
	const auto result = Call(u"filter_tabs_event"_q, args);
	state.uiHookInFlight = false;
	return result.toObject();
}

rpl::producer<QJsonObject> ViewerCommands() {
	return Instance().viewerCommands.events();
}

QJsonArray ViewerEvent(QJsonObject args, HistoryItem *item) {
	auto &state = Instance();
	if (!state.started || state.uiHookInFlight || !HasUiHook(u"media_view_open"_q)) {
		return {};
	}
	if (item) {
		args.insert(u"message"_q, MessageToJson(item));
	}
	state.uiHookInFlight = true;
	const auto result = Call(u"viewer_event"_q, args);
	state.uiHookInFlight = false;
	return result.toArray();
}

rpl::producer<QJsonObject> MentionUpdates() {
	return Instance().mentionUpdates.events();
}

QJsonObject MentionEvent(const QJsonObject &args) {
	auto &state = Instance();
	if (!state.started || state.uiHookInFlight || !HasUiHook(u"mention_search"_q)) {
		return {};
	}
	state.uiHookInFlight = true;
	const auto result = Call(u"mention_event"_q, args);
	state.uiHookInFlight = false;
	return result.toObject();
}

rpl::producer<QString> settingsChanges() {
	return Instance().settingsChanges.events();
}

void notifyListChanged() {
	crl::on_main([] {
		Instance().listChanges.fire({});
	});
}

int ExportAll(const QString &folder) {
	auto count = 0;
	const auto source = QDir(DataPath() + u"plugins"_q);
	for (const auto &info : source.entryInfoList(
			{ u"*.plugin"_q, u"*.py"_q, u"*.elyx"_q, u"*.eaf"_q },
			QDir::Files)) {
		const auto target = QDir(folder).filePath(info.fileName());
		QFile::remove(target);
		if (QFile::copy(info.absoluteFilePath(), target)) {
			++count;
		}
	}
	return count;
}

[[nodiscard]] QString EntityName(EntityType type) {
	switch (type) {
	case EntityType::Url: return u"url"_q;
	case EntityType::CustomUrl: return u"text_link"_q;
	case EntityType::Email: return u"email"_q;
	case EntityType::Hashtag: return u"hashtag"_q;
	case EntityType::Cashtag: return u"cashtag"_q;
	case EntityType::Mention: return u"mention"_q;
	case EntityType::MentionName: return u"mention_name"_q;
	case EntityType::CustomEmoji: return u"custom_emoji"_q;
	case EntityType::BotCommand: return u"bot_command"_q;
	case EntityType::Phone: return u"phone"_q;
	case EntityType::BankCard: return u"bank_card"_q;
	case EntityType::Bold: return u"bold"_q;
	case EntityType::Semibold: return u"bold"_q;
	case EntityType::Italic: return u"italic"_q;
	case EntityType::Underline: return u"underline"_q;
	case EntityType::StrikeOut: return u"strikethrough"_q;
	case EntityType::Code: return u"code"_q;
	case EntityType::Pre: return u"pre"_q;
	case EntityType::Blockquote: return u"blockquote"_q;
	case EntityType::Spoiler: return u"spoiler"_q;
	default: return QString();
	}
}

[[nodiscard]] QString PeerTypeName(not_null<PeerData*> peer) {
	return peer->isUser()
		? u"user"_q
		: peer->isChat()
		? u"chat"_q
		: u"channel"_q;
}

[[nodiscard]] QJsonObject MediaToJson(not_null<HistoryItem*> item) {
	const auto media = item->media();
	if (!media) {
		return {};
	}
	auto result = QJsonObject{
        { u"spoiler"_q, media->hasSpoiler() },
        { u"ttl_seconds"_q, double(media->ttlSeconds()) },
        { u"single_view"_q, media->ttlSecondsSingleView() },
    };
    
	if (const auto page = media->webpage()) {
		result.insert(u"webpage"_q, QJsonObject{
			{ u"url"_q, page->url },
			{ u"site"_q, page->siteName },
			{ u"title"_q, page->title },
			{ u"description"_q, page->description.text },
			{ u"author"_q, page->author },
		});
	}
	if (const auto photo = media->photo()) {
		result.insert(u"type"_q, u"photo"_q);
		result.insert(u"photo_id"_q, QString::number(photo->id));
		result.insert(u"width"_q, photo->width());
		result.insert(u"height"_q, photo->height());
	} else if (const auto document = media->document()) {
		const auto type = document->sticker()
			? u"sticker"_q
			: document->isVideoMessage()
			? u"round"_q
			: document->isVoiceMessage()
			? u"voice"_q
			: document->isAudioFile()
			? u"audio"_q
			: document->isGifv() || document->isAnimation()
			? u"gif"_q
			: document->isVideoFile()
			? u"video"_q
			: u"document"_q;
		result.insert(u"type"_q, type);
		result.insert(u"document_id"_q, QString::number(document->id));
		result.insert(u"loading"_q, document->loading());
        result.insert(u"download_progress"_q, document->progress());
        if (const auto voice = document->voice(); voice && !voice->waveform.empty()) {
            auto samples = QJsonArray();
            for (const auto sample : voice->waveform) {
                samples.push_back(int(sample));
            }
            result.insert(u"waveform"_q, samples);
        }
        result.insert(u"file_name"_q, document->filename());
		result.insert(u"mime"_q, document->mimeString());
		result.insert(u"size"_q, double(document->size));
		result.insert(u"duration_ms"_q, double(std::max(document->duration(), crl::time(0))));
		result.insert(u"width"_q, document->dimensions.width());
		result.insert(u"height"_q, document->dimensions.height());
		if (const auto sticker = document->sticker()) {
			result.insert(u"emoji"_q, sticker->alt);
		}
		if (const auto song = document->song()) {
			result.insert(u"title"_q, song->title);
			result.insert(u"performer"_q, song->performer);
		}
	} else if (media->webpage()) {
		result.insert(u"type"_q, u"webpage"_q);
	} else if (media->poll()) {
		result.insert(u"type"_q, u"poll"_q);
	} else if (media->sharedContact()) {
		result.insert(u"type"_q, u"contact"_q);
	} else if (media->location()) {
		result.insert(u"type"_q, u"geo"_q);
	} else {
		result.insert(u"type"_q, u"other"_q);
	}
	return result;
}

thread_local auto SerializingMessage = 0;

[[nodiscard]] QJsonObject MessageToJson(not_null<HistoryItem*> item) {
	++SerializingMessage;
	const auto guard = gsl::finally([] { --SerializingMessage; });
	const auto peer = item->history()->peer;
	const auto from = item->from();
	const auto &text = item->originalText();
	auto entities = QJsonArray();
	for (const auto &entity : text.entities) {
		const auto name = EntityName(entity.type());
		if (name.isEmpty()) {
			continue;
		}
		auto value = QJsonObject{
			{ u"type"_q, name },
			{ u"offset"_q, entity.offset() },
			{ u"length"_q, entity.length() },
		};
		if (!entity.data().isEmpty()) {
			value.insert(u"data"_q, entity.data());
		}
		entities.push_back(value);
	}
	auto result = QJsonObject{
		{ u"id"_q, double(item->id.bare) },
		{ u"dialog_id"_q, double(DialogId(peer)) },
		{ u"out"_q, item->out() },
		{ u"date"_q, double(item->date()) },
		{ u"sender_id"_q, double(from ? DialogId(from) : 0) },
		{ u"text"_q, text.text },
		{ u"entities"_q, entities },
		{ u"service"_q, item->isService() },
		{ u"post"_q, item->isPost() },
		{ u"pinned"_q, item->isPinned() },
		{ u"unread"_q, item->unread(item->history()) },
        { u"media_unread"_q, item->isUnreadMedia() },
        { u"mentioned"_q, item->isUnreadMention() },
        { u"unread_reaction"_q, item->hasUnreadReaction() },
        { u"sending"_q, item->isSending() },
        { u"send_error"_q, item->hasFailed() },
        { u"scheduled"_q, item->isScheduled() },
        { u"from_scheduled"_q, item->isFromScheduled() },
        { u"ttl_covered"_q, item->isTtlCoveredMedia() },
        { u"destroy_at"_q, double(item->ttlDestroyAt()) },
        { u"can_forward"_q, item->allowsForward() },
        { u"can_delete"_q, item->canDelete() },
        { u"can_delete_everyone"_q, item->canDeleteForEveryone(base::unixtime::now()) },
        { u"can_edit"_q, item->allowsEdit(base::unixtime::now()) },
        { u"can_edit_media"_q, item->allowsEditMedia() },
        { u"views"_q, item->viewsCount() },
		{ u"reply_to"_q, double(item->replyToId().bare) },
		{ u"topic_id"_q, double(item->topicRootId().bare) },
		{ u"group_id"_q, QString::number(item->groupId().value) },
		{ u"peer_type"_q, PeerTypeName(peer) },
		{ u"sender_type"_q, from ? PeerTypeName(from) : QString() },
	};
	if (const auto media = MediaToJson(item); !media.isEmpty()) {
		result.insert(u"media"_q, media);
	}
	const auto &voice = item->history()->session().api().transcribes().entry(
		item);
	if (!voice.result.isEmpty() && !voice.pending && !voice.failed) {
		result.insert(u"transcription"_q, voice.result);
		result.insert(u"transcription_open"_q, voice.shown);
	}
	if (const auto edited = item->Get<HistoryMessageEdited>()) {
		result.insert(u"edit_date"_q, double(edited->date));
	}
	if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
		result.insert(u"fwd_date"_q, double(forwarded->originalDate));
		result.insert(u"fwd_from_id"_q, double(forwarded->originalSender
			? DialogId(forwarded->originalSender)
			: 0));
		result.insert(u"fwd_msg_id"_q, double(forwarded->originalId.bare));
	}
	if (const auto bot = item->viaBot()) {
		result.insert(u"via_bot_id"_q, double(DialogId(bot)));
	}
	if (const auto markup = item->inlineReplyMarkup()) {
		if (!markup->data.rows.empty()) {
			result.insert(u"has_markup"_q, true);
		}
	}
	if (!item->reactions().empty()) {
		result.insert(u"has_reactions"_q, true);
	}
	return result;
}

void QueueFlush();

void FlushEvents() {
	auto &state = Instance();
	state.flushScheduled = false;
	// Callbacks can navigate. Deliver new events on the next timer tick.
	auto remaining = state.pendingEvents.size();
	while (state.started && remaining && !state.pendingEvents.empty()) {
		--remaining;
		if (state.eventInFlight) {
			QueueFlush();
			return;
		}
		auto event = std::move(state.pendingEvents.front());
		state.pendingEvents.pop_front();
		state.eventInFlight = true;
		Call(u"event"_q, event);
		state.eventInFlight = false;
	}
	if (state.started && !state.pendingEvents.empty()) {
		QueueFlush();
	}
}

void QueueFlush() {
	auto &state = Instance();
	if (state.flushScheduled) {
		return;
	}
	state.flushScheduled = true;
	QTimer::singleShot(30, [] { FlushEvents(); });
}

void QueueEvent(QJsonObject event) {
	auto &state = Instance();
	state.pendingEvents.push_back(std::move(event));
	while (state.pendingEvents.size() > 1000) {
		state.pendingEvents.pop_front();
	}
	QueueFlush();
}

void NotifyMessageRemoved(not_null<HistoryItem*> item) {
	auto &state = Instance();
	if (!state.started || state.eventInFlight || !HasUiHook(u"messages_deleted"_q)) {
		return;
	}
	QueueEvent(QJsonObject{
		{ u"type"_q, u"update"_q },
		{ u"name"_q, u"updateDeleteMessages"_q },
		{ u"account"_q, 0 },
		{ u"update"_q, QJsonObject{
			{ u"id"_q, double(item->id.bare) },
			{ u"dialog_id"_q, double(DialogId(item->history()->peer)) },
		} },
	});
}

void NotifyNewMessage(not_null<HistoryItem*> item) {
	RememberLoginCode(item);
	auto &state = Instance();
	if (!state.started || state.eventInFlight) {
		return;
	}
	const auto json = MessageToJson(item);
	state.recent.push_back(json);
	while (state.recent.size() > 500) {
		state.recent.pop_front();
	}
	QueueEvent(QJsonObject{
		{ u"type"_q, u"update"_q },
		{ u"name"_q, u"updateNewMessage"_q },
		{ u"account"_q, 0 },
		{ u"update"_q, json },
	});
}

void NotifyScreen(const QString &screen, int64 dialogId, int64 viewId) {
	auto &state = Instance();
	if (!state.started) {
		return;
	}
	auto event = QJsonObject{
		{ u"type"_q, u"screen"_q },
		{ u"screen"_q, screen },
		{ u"dialog_id"_q, double(dialogId) },
		{ u"view_id"_q, double(viewId) },
	};
	const auto &pending = state.pendingEvents;
	if (pending.empty() || pending.back() != event) {
		QueueEvent(std::move(event));
	}
}

void NotifyAppEvent(const QString &name) {
	auto &state = Instance();
	if (!state.started || state.eventInFlight) {
		return;
	}
	state.eventInFlight = true;
	Call(u"event"_q, QJsonObject{
		{ u"type"_q, u"app"_q },
		{ u"name"_q, name },
	});
	state.eventInFlight = false;
}

bool InterceptUrl(const QString &url) {
	auto &state = Instance();
	if (!state.started || state.urlInFlight || state.urlFromPlugin) {
		return false;
	}
	state.urlInFlight = true;
	const auto handled = Call(u"open_url_hook"_q, QJsonObject{
		{ u"url"_q, url },
	}).toBool();
	state.urlInFlight = false;
	return handled;
}

bool InterceptFileOpen(const QString &path, HistoryItem *item) {
	auto &state = Instance();
	if (!state.started || state.fileInFlight || path.isEmpty()) {
		return false;
	}
	auto args = QJsonObject{
		{ u"path"_q, path },
		{ u"name"_q, QFileInfo(path).fileName() },
		{ u"place"_q, u"ChatActivity"_q },
	};
	if (item) {
		args.insert(u"message"_q, MessageToJson(item));
	}
	state.fileInFlight = true;
	const auto handled = Call(u"file_open_hook"_q, args).toBool();
	state.fileInFlight = false;
	return handled;
}

bool InterceptClientEvent(
		const QString &kind,
		HistoryItem *item,
		QJsonObject args) {
	auto &state = Instance();
	if (!state.started || state.clientEventInFlight || !HasUiHook(kind)) {
		return false;
	}
	args.insert(u"kind"_q, kind);
	if (item) {
		args.insert(u"message"_q, MessageToJson(item));
	}
	state.clientEventInFlight = true;
	const auto cancelled = Call(u"client_event"_q, args).toBool();
	state.clientEventInFlight = false;
	return cancelled;
}

std::vector<not_null<HistoryItem*>> LoadedItems(
		not_null<History*> history,
		int limit) {
	auto ids = base::flat_set<MsgId>();
	if (const auto messages = history->maybeMessages()) {
		const auto last = history->lastServerMessage();
		const auto around = last ? last->id : (ServerMaxMsgId - 1);
		for (const auto &id : messages->snapshot(
				Storage::SparseIdsListQuery(around, limit, 0)).messageIds) {
			ids.emplace(id);
		}
	}
	for (const auto &block : history->blocks) {
		for (const auto &view : block->messages) {
			ids.emplace(view->data()->id);
		}
	}
	auto result = std::vector<not_null<HistoryItem*>>();
	const auto owner = &history->owner();
	for (auto i = ids.rbegin(); i != ids.rend() && result.size() < limit; ++i) {
		if (const auto item = owner->message(history->peer, *i)) {
			result.push_back(item);
		}
	}
	return result;
}

void SetSelection(int64 dialogId, const std::vector<FullMsgId> &ids) {
	Selection() = { ids.empty() ? 0 : dialogId, ids };
}

int64 CurrentDialogId() {
	return ActiveDialogId();
}

[[nodiscard]] bool SiteAvailable(const QString &site) {
	const auto &state = Instance();
	return state.started
		&& !SerializingMessage
		&& (QThread::currentThread()
			== QCoreApplication::instance()->thread())
		&& HasUiHook(site)
		&& !state.sitesInFlight.contains(site);
}

QJsonObject RunSite(
		const QString &site,
		QJsonObject args,
		HistoryItem *item) {
	auto &state = Instance();
	if (!SiteAvailable(site)) {
		return {};
	}
	state.sitesInFlight.emplace(site);
	const auto guard = gsl::finally([&] {
		state.sitesInFlight.remove(site);
	});
	args.insert(u"site"_q, site);
	if (item) {
		args.insert(u"message"_q, MessageToJson(item));
	}
	return Call(u"hook_site"_q, args).toObject();
}

bool SiteCancelled(
		const QString &site,
		QJsonObject args,
		HistoryItem *item) {
	return HasUiHook(site)
		&& RunSite(site, std::move(args), item).value(u"cancel"_q).toBool();
}

void NotifySite(const QString &site, QJsonObject args, HistoryItem *item) {
	if (HasUiHook(site)) {
		RunSite(site, std::move(args), item);
	}
}

QJsonValue SiteValue(
		const QString &site,
		const QJsonValue &value,
		QJsonObject args,
		HistoryItem *item) {
	if (!SiteAvailable(site)) {
		return value;
	}
	struct Entry {
		QJsonValue value;
		crl::time till = 0;
		int generation = 0;
	};
	static auto cache = base::flat_map<QByteArray, Entry>();
	args.insert(u"default"_q, value);
	const auto key = site.toUtf8()
		+ (item ? QByteArray::number(quint64(quintptr(item))) : QByteArray())
		+ QJsonDocument(args).toJson(QJsonDocument::Compact);
	const auto now = crl::now();
	const auto generation = UiHookGeneration();
	if (const auto i = cache.find(key); i != end(cache)
		&& i->second.till > now
		&& i->second.generation == generation) {
		return i->second.value;
	}
	const auto result = RunSite(site, std::move(args), item);
	const auto now2 = result.value(u"changed"_q).toBool()
		? result.value(u"value"_q)
		: value;
	if (cache.size() > 4096) {
		cache.clear();
	}
	cache[key] = Entry{ now2, now + crl::time(1000), generation };
	return now2;
}

void FillSendMenuExtra(not_null<Ui::PopupMenu*> menu) {
	auto &state = Instance();
	if (!state.started || state.clientEventInFlight || !HasUiHook(u"send_menu"_q)) {
		return;
	}
	state.clientEventInFlight = true;
	const auto items = Call(u"send_menu"_q, QJsonObject()).toArray();
	state.clientEventInFlight = false;
	if (items.isEmpty()) {
		return;
	}
	menu->addSeparator();
	for (const auto &value : items) {
		const auto item = value.toObject();
		const auto id = item.value(u"id"_q).toInt();
		const auto text = item.value(u"text"_q).toString();
		if (text.isEmpty()) {
			continue;
		}
		menu->addAction(text, [=] {
			Call(u"send_menu_click"_q, QJsonObject{ { u"id"_q, id } });
		});
	}
}

void RegisterComposeField(
		QObject *guard,
		Fn<QString()> get,
		Fn<void(const QString&, bool)> set,
		Fn<QJsonObject()> state,
		Fn<bool(const QString&, int64)> action) {
	auto &list = ComposeFields();
	list.erase(ranges::remove_if(list, [](const ComposeField &field) {
		return !field.guard;
	}), list.end());
	list.push_back({ guard, std::move(get), std::move(set),
		std::move(state), std::move(action) });
}

void NotifyPlayback(
        bool voice,
        HistoryItem *item,
        uint64 documentId,
        int64 position,
        int64 duration,
        bool paused,
        bool stopped) {
    auto &state = Instance();
    if (!state.started || !HasUiHook(u"player_progress"_q)) {
        return;
    }
    auto &last = state.playback[voice ? 1 : 0];
    const auto context = item ? item->fullId() : FullMsgId();
    const auto track = documentId != last.document || context != last.context;
    const auto started = !stopped && (track || last.stopped);
    const auto changed = track || paused != last.paused || stopped != last.stopped;
    const auto tick = position / 250;
    if (!changed && (stopped || last.tick == tick)) {
        return;
    }
    last = { documentId, context, tick, paused, stopped };
    auto args = QJsonObject{
        { u"type"_q, u"playback"_q },
        { u"voice"_q, voice },
        { u"document_id"_q, QString::number(documentId) },
        { u"started"_q, started },
        { u"changed"_q, changed },
        { u"paused"_q, paused },
        { u"stopped"_q, stopped },
        { u"position_ms"_q, double(position) },
        { u"duration_ms"_q, double(duration) },
    };
    if (item) {
        args.insert(u"message"_q, MessageToJson(item));
    }
    QueueEvent(std::move(args));
}

std::optional<int64> PlaylistNeighbor(
		HistoryItem *item,
		int delta,
		bool shuffle,
		bool repeat) {
	auto &state = Instance();
	if (!item || !state.started || state.clientEventInFlight
		|| !HasUiHook(u"player_order"_q)) {
		return std::nullopt;
	}
	const auto controller = ActiveController();
	if (!controller || &controller->session() != &item->history()->session()) {
		return std::nullopt;
	}
	state.clientEventInFlight = true;
	const auto result = Call(u"playlist_neighbor"_q, QJsonObject{
		{ u"dialog"_q, double(DialogId(item->history()->peer)) },
		{ u"id"_q, double(item->id.bare) },
		{ u"delta"_q, delta },
		{ u"shuffle"_q, shuffle },
		{ u"repeat"_q, repeat },
	});
	state.clientEventInFlight = false;
	if (!result.isDouble()) {
		return std::nullopt;
	}
	return result.toInteger();
}

std::optional<double> FilterPlayerSeek(HistoryItem *item, double progress) {
    auto &state = Instance();
    if (!state.started || state.clientEventInFlight || !HasUiHook(u"player_seek"_q)) {
        return progress;
    }
    auto data = QJsonObject{ { u"progress"_q, progress } };
    if (item) {
        data.insert(u"message"_q, MessageToJson(item));
    }
    state.clientEventInFlight = true;
    const auto result = Call(u"player_seek"_q, data).toObject();
    state.clientEventInFlight = false;
    if (result.value(u"cancel"_q).toBool()) {
        return std::nullopt;
    }
    return std::clamp(result.value(u"progress"_q).toDouble(progress), 0., 1.);
}

QJsonObject UpdatePlayerLayout(QJsonObject layout) {
	if (!Instance().started || Instance().uiHookInFlight) {
		return {};
	}
	layout.insert(u"action"_q, u"layout"_q);
	Instance().uiHookInFlight = true;
	const auto result = Call(u"player_menu"_q, layout);
	Instance().uiHookInFlight = false;
	return result.toObject();
}

bool PlayerTouch(QJsonObject event) {
	if (!Instance().started || Instance().clientEventInFlight) {
		return false;
	}
	event.insert(u"action"_q, u"touch"_q);
	Instance().clientEventInFlight = true;
	const auto result = Call(u"player_menu"_q, event);
	Instance().clientEventInFlight = false;
	return result.toBool();
}

QJsonObject PlayerDisplay(
        const QString &title,
        const QString &performer,
        int64 positionMs,
        int64 durationMs,
        bool trackChanged) {
    if (!Instance().started) {
        return {};
    }
    return Call(u"player_menu"_q, QJsonObject{
        { u"action"_q, trackChanged ? u"track"_q : u"progress"_q },
        { u"title"_q, title },
        { u"performer"_q, performer },
        { u"position_ms"_q, double(positionMs) },
        { u"duration_ms"_q, double(durationMs) },
    }).toObject();
}

void NotifyPlayerShown(bool shown) {
	if (!Instance().started) {
		return;
	}
	Call(u"player_menu"_q, QJsonObject{
		{ u"action"_q, shown ? u"open"_q : u"close"_q },
	});
}

QJsonArray ProfileRows(
		int64 dialogId,
		const QString &phone,
		const QString &username,
		const QString &bio) {
	if (!Instance().started || !dialogId) {
		return {};
	}
	return Call(u"profile_rows"_q, QJsonObject{
		{ u"dialog_id"_q, double(dialogId) },
		{ u"phone"_q, phone },
		{ u"username"_q, username },
		{ u"bio"_q, bio },
	}).toArray();
}

std::vector<std::pair<int, QString>> PlayerMenuItems() {
	auto result = std::vector<std::pair<int, QString>>();
	if (!Instance().started) {
		return result;
	}
	const auto list = Call(u"player_menu"_q, QJsonObject{
		{ u"action"_q, u"items"_q },
	}).toArray();
	for (const auto &value : list) {
		const auto object = value.toObject();
		const auto text = object.value(u"text"_q).toString();
		if (!text.isEmpty()) {
			result.emplace_back(object.value(u"id"_q).toInt(), text);
		}
	}
	return result;
}

void PlayerMenuClick(int id) {
	if (!Instance().started) {
		return;
	}
	Call(u"player_menu"_q, QJsonObject{
		{ u"action"_q, u"click"_q },
		{ u"id"_q, id },
	});
}

rpl::producer<> InterfaceChanges() {
	return InterfaceStream().events();
}

void RefreshInterface() {
	++UiHooksGeneration;
	InterfaceStream().fire({});
	if (!Instance().started) {
		return;
	}
	RefreshMessageViews();
	base::call_delayed(crl::time(50), QCoreApplication::instance(), [] {
		for (const auto widget : QApplication::topLevelWidgets()) {
			widget->update();
			for (const auto child : widget->findChildren<QWidget*>()) {
				child->update();
			}
		}
	});
}

int UiHookGeneration() {
	return UiHooksGeneration;
}

bool HasUiHook(const QString &kind) {
	return !UiHooks.empty() && UiHooks.contains(kind) && Instance().started;
}

void EditRecordedFrame(int16 *data, int samples) {
	if (!RecordedFrameHook || samples <= 0) {
		return;
	}
	const auto size = samples * int(sizeof(int16));
	const auto result = Call(u"hook_site"_q, {
		{ u"site"_q, u"record_frame"_q },
		{ u"default"_q, QString::fromLatin1(QByteArray::fromRawData(
			reinterpret_cast<const char*>(data),
			size).toBase64()) },
	}).toObject();
	if (!result.value(u"changed"_q).toBool()) {
		return;
	}
	const auto bytes = QByteArray::fromBase64(
		result.value(u"value"_q).toString().toLatin1());
	if (bytes.size() == size) {
		memcpy(data, bytes.constData(), size);
	}
}

QJsonObject ChatHeaderLayout(PeerData *peer, QJsonObject input) {
	auto &state = Instance();
	if (!peer || state.uiHookInFlight || !HasUiHook(u"chat_layout"_q)) {
		return {};
	}
	input.insert(u"kind"_q, u"chat_layout"_q);
	input.insert(u"dialog_id"_q, double(DialogId(peer)));
	state.uiHookInFlight = true;
	const auto result = Call(u"ui_hook"_q, input);
	state.uiHookInFlight = false;
	return result.toObject();
}

static QJsonValue UiHookValue(
		const QString &kind,
		HistoryItem *item,
		PeerData *peer,
		const QString &text) {
	auto &state = Instance();
	if (!HasUiHook(kind) || state.uiHookInFlight) {
		return {};
	}
	auto args = QJsonObject{
		{ u"kind"_q, kind },
		{ u"text"_q, text },
	};
	if (item) {
		args.insert(u"message"_q, MessageToJson(item));
	}
	if (peer) {
		args.insert(u"dialog_id"_q, double(DialogId(peer)));
	}
	state.uiHookInFlight = true;
	const auto result = Call(u"ui_hook"_q, args);
	state.uiHookInFlight = false;
	return result;
}

std::optional<QString> UiHookText(
		const QString &kind,
		HistoryItem *item,
		PeerData *peer,
		const QString &text) {
	const auto result = UiHookValue(kind, item, peer, text);
	if (!result.isString()) {
		return std::nullopt;
	}
	return result.toString();
}

QJsonObject MessageLayout(not_null<HistoryItem*> item) {
	if (!HasUiHook(u"message_text"_q)) {
		return {};
	}
	const auto result = UiHookValue(
		u"message_layout"_q,
		item,
		item->history()->peer,
		item->originalText().text);
	return result.isObject() ? result.toObject() : QJsonObject();
}

TextWithEntities VoiceTranscription(
		not_null<HistoryItem*> item,
		const QString &text) {
	const auto result = UiHookValue(u"voice_text"_q, item, nullptr, text);
	if (!result.isObject()) {
		return { text };
	}
	const auto data = result.toObject();
	const auto value = data.value(u"text"_q).toString(text);
	auto entities = EntitiesFromJsonArray(data.value(u"entities"_q).toArray());
	for (const auto &entity : entities) {
		if (entity.offset() < 0 || entity.offset() > value.size()
			|| entity.length() > value.size() - entity.offset()) {
			return { text };
		}
	}
	return { value, std::move(entities) };
}

bool InterceptLocalUrl(const QString &url) {
	auto &state = Instance();
	if (!state.started || state.intentInFlight) {
		return false;
	}
	const auto parsed = QUrl(url);
	auto query = QJsonObject();
	const auto items = QUrlQuery(parsed).queryItems();
	for (const auto &[key, value] : items) {
		query.insert(key, value);
	}
	state.intentInFlight = true;
	const auto blocked = Call(u"event"_q, QJsonObject{
		{ u"type"_q, u"intent"_q },
		{ u"before"_q, true },
		{ u"context"_q, QJsonObject{
			{ u"url"_q, url },
			{ u"scheme"_q, parsed.scheme() },
			{ u"host"_q, parsed.host() },
			{ u"path"_q, parsed.path() },
			{ u"query_args"_q, query },
		} },
	}).toBool();
	state.intentInFlight = false;
	return blocked;
}

} // namespace Exd::Plugins
