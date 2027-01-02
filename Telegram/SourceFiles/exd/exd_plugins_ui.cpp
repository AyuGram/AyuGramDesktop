// Part of the plugin engine ported from exDesktop (GPL-3.0),

// https://github.com/metawka/exDesktop
#include <map>
#include "exd/exd_plugins_ui.h"

#include "ayu/ui/settings/settings_plugins.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_peer.h"
#include "exd/exd_config.h"
#include "exd/exd_plugins.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "window/window_controller.h"
#include "settings/settings_common.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Exd::Plugins {
namespace {

constexpr auto kAlertButtonsOrder = std::array{ -1, -3, -4, -2 };
constexpr auto kMaxEvidence = 3;

[[nodiscard]] rpl::producer<QString> Phrase(
		const char *russian,
		const char *english) {
	return rpl::single(Text(russian, english));
}

[[nodiscard]] QJsonObject FindPlugin(const QString &id) {
	for (const auto &value : Call(u"list"_q).toArray()) {
		const auto info = value.toObject();
		if (info.value(u"id"_q).toString() == id) {
			return info;
		}
	}
	return {};
}

[[nodiscard]] QString PluginName(const QJsonObject &info) {
	const auto name = info.value(u"name"_q).toString();
	return name.isEmpty() ? info.value(u"id"_q).toString() : name;
}

[[nodiscard]] QString PluginAbout(const QJsonObject &info) {
	auto parts = QStringList();
	const auto version = info.value(u"version"_q).toString();
	const auto author = info.value(u"author"_q).toString();
	if (!version.isEmpty()) {
		parts.push_back(u"v"_q + version);
	}
	if (!author.isEmpty()) {
		parts.push_back(author);
	}
	return parts.join(QString::fromUtf8(" \xE2\x80\xA2 "));
}

[[nodiscard]] QString PermissionTitle(const QString &key) {
	struct Title {
		const char *russian = nullptr;
		const char *english = nullptr;
	};
	static const auto titles = std::map<QString, Title>{
		{ u"messages.read"_q, { "Чтение сообщений", "Read messages" } },
		{ u"messages.send"_q, { "Отправка сообщений", "Send messages" } },
		{ u"network"_q, { "Интернет", "Internet" } },
		{ u"files"_q, { "Файлы", "Files" } },
		{ u"intents"_q, { "Открытие ссылок", "Open links" } },
		{ u"settings"_q, {
			"Настройки аккаунта и приложения",
			"Account and app settings" } },
		{ u"hooks"_q, { "Перехват функций", "Function interception" } },
		{ u"hooks.look"_q, { "Внешний вид", "Appearance" } },
		{ u"hooks.menu"_q, { "Меню и переходы", "Menus and navigation" } },
		{ u"hooks.read"_q, {
			"Перехват входящих сообщений",
			"Intercept incoming messages" } },
		{ u"hooks.write"_q, {
			"Изменение отправляемых сообщений",
			"Change outgoing messages" } },
		{ u"hooks.profile"_q, {
			"Профили и контакты",
			"Profiles and contacts" } },
		{ u"hooks.player"_q, { "Плеер и медиа", "Player and media" } },
		{ u"hooks.notify"_q, { "Уведомления", "Notifications" } },
		{ u"hooks.system"_q, { "Системные функции", "System functions" } },
		{ u"native"_q, { "Системные библиотеки", "Native libraries" } },
	};
	const auto i = titles.find(key);
	return (i != end(titles))
		? Text(i->second.russian, i->second.english)
		: key;
}

void AddAbout(
		not_null<Ui::VerticalLayout*> container,
		const QString &text) {
	const auto label = container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			rpl::single(text),
			st::boxDividerLabel),
		style::margins(
			st::settingsButtonNoIcon.padding.left(),
			0,
			st::settingsButtonNoIcon.padding.right(),
			st::settingsButtonNoIcon.padding.bottom()));
	label->setSelectable(true);
}

void ShowInput(
		not_null<Window::SessionController*> controller,
		const QString &title,
		const QString &value,
		bool multiline,
		Fn<void(QString)> done) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(title));
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			(multiline
				? Ui::InputField::Mode::MultiLine
				: Ui::InputField::Mode::SingleLine),
			rpl::single(QString()),
			value));
		box->setFocusCallback([=] { field->setFocusFast(); });
		const auto submit = [=] {
			done(field->getLastText().trimmed());
			box->closeBox();
		};
		field->submits() | rpl::on_next(submit, field->lifetime());
		box->addButton(tr::lng_settings_save(), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

[[nodiscard]] QString SliderText(double value) {
	const auto rounded = std::round(value);
	return (std::abs(value - rounded) < 0.001)
		? QString::number(int64(rounded))
		: QString::number(value, 'f', 2);
}

void AddSlider(
		not_null<Ui::VerticalLayout*> container,
		const QJsonObject &item,
		Fn<void(QJsonValue)> changed) {
	const auto min = item.value(u"min"_q).toDouble();
	const auto max = item.value(u"max"_q).toDouble();
	const auto step = std::max(item.value(u"step"_q).toDouble(), 0.001);
	if (max <= min) {
		return;
	}
	const auto count = std::clamp(
		int(std::round((max - min) / step)) + 1,
		2,
		2000);
	const auto valueAt = [=](int index) {
		return (index >= count - 1) ? max : (min + index * step);
	};
	const auto current = valueAt(std::clamp(
		int(std::round((item.value(u"value"_q).toDouble() - min) / step)),
		0,
		count - 1));
	const auto shown = container->lifetime().make_state<
		rpl::variable<QString>>(SliderText(current));
	const auto button = Settings::AddButtonWithLabel(
		container,
		rpl::single(item.value(u"text"_q).toString()),
		shown->value(),
		st::settingsButtonNoIcon);
	button->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto slider = container->add(
		object_ptr<Ui::MediaSlider>(container, st::settingsScale),
		st::settingsBigScalePadding);
	slider->resize(st::settingsScale.seekSize);
	slider->setPseudoDiscrete(
		count,
		valueAt,
		current,
		[=](double value) { *shown = SliderText(value); },
		[=](double value) {
			*shown = SliderText(value);
			changed(value);
		});
}

void FillSettings(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller,
		const QString &id) {
	const auto items = Call(
		u"settings"_q,
		QJsonObject{ { u"id"_q, id } }).toArray();
	if (items.isEmpty()) {
		Ui::AddSkip(container);
		AddAbout(container, FindPlugin(id).value(u"enabled"_q).toBool()
			? Text("У плагина нет настроек.", "This plugin has no settings.")
			: Text(
				"Включите плагин, чтобы открыть его настройки.",
				"Turn the plugin on to see its settings."));
		return;
	}
	Ui::AddSkip(container);
	for (const auto &value : items) {
		const auto item = value.toObject();
		const auto kind = item.value(u"kind"_q).toString();
		const auto text = item.value(u"text"_q).toString();
		const auto subtext = item.value(u"subtext"_q).toString();
		const auto index = item.value(u"index"_q).toInt();
		const auto changed = [=](QJsonValue now) {
			Call(u"setting_changed"_q, QJsonObject{
				{ u"id"_q, id },
				{ u"index"_q, index },
				{ u"value"_q, now },
			});
		};
		if (kind == u"header"_q) {
			Ui::AddSubsectionTitle(container, rpl::single(text));
		} else if (kind == u"divider"_q) {
			Ui::AddSkip(container);
			if (text.isEmpty()) {
				Ui::AddDivider(container);
			} else {
				Ui::AddDividerText(container, rpl::single(text));
			}
			Ui::AddSkip(container);
		} else if (kind == u"switch"_q) {
			const auto button = container->add(
				object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(text),
					st::settingsButtonNoIcon));
			button->toggleOn(rpl::single(item.value(u"value"_q).toBool()));
			button->toggledChanges() | rpl::on_next([=](bool now) {
				changed(now);
			}, button->lifetime());
		} else if (kind == u"selector"_q) {
			auto options = std::vector<QString>();
			for (const auto &option : item.value(u"items"_q).toArray()) {
				options.push_back(option.toString());
			}
			const auto current = container->lifetime().make_state<
				rpl::variable<int>>(item.value(u"value"_q).toInt());
			const auto button = Settings::AddButtonWithLabel(
				container,
				rpl::single(text),
				current->value() | rpl::map([=](int now) {
					return (now >= 0 && now < int(options.size()))
						? options[now]
						: QString();
				}),
				st::settingsButtonNoIcon);
			button->setClickedCallback([=] {
				controller->show(Box([=](not_null<Ui::GenericBox*> box) {
					SingleChoiceBox(box, {
						.title = rpl::single(text),
						.options = options,
						.initialSelection = current->current(),
						.callback = crl::guard(button, [=](int now) {
							*current = now;
							changed(now);
						}),
					});
				}));
			});
		} else if (kind == u"input"_q
			|| kind == u"edit_text"_q
			|| kind == u"edittext"_q) {
			const auto title = text.isEmpty()
				? item.value(u"hint"_q).toString()
				: text;
			const auto secret = item.value(u"key"_q).toString().contains(
				u"key"_q,
				Qt::CaseInsensitive);
			const auto multiline = item.value(u"multiline"_q).toBool();
			const auto current = container->lifetime().make_state<
				rpl::variable<QString>>(item.value(u"value"_q).toString());
			const auto button = Settings::AddButtonWithLabel(
				container,
				rpl::single(title),
				current->value() | rpl::map([=](const QString &now) {
					return (secret && !now.isEmpty())
						? QString(std::min(int(now.size()), 12), QChar(0x2022))
						: now.left(40).simplified();
				}),
				st::settingsButtonNoIcon);
			button->setClickedCallback([=] {
				ShowInput(
					controller,
					title,
					current->current(),
					multiline,
					crl::guard(button, [=](QString now) {
						*current = now;
						changed(now);
					}));
			});
		} else if (kind == u"slider"_q) {
			AddSlider(container, item, changed);
		} else if (kind == u"text"_q) {
			const auto clickable = !item.contains(u"clickable"_q)
				|| item.value(u"clickable"_q).toBool();
			const auto button = container->add(
				object_ptr<Ui::SettingsButton>(
					container,
					rpl::single(text),
					(item.value(u"red"_q).toBool()
						? st::settingsAttentionButton
						: st::settingsButtonNoIcon)));
			if (item.value(u"accent"_q).toBool()) {
				button->setColorOverride(st::windowActiveTextFg->c);
			}
			if (clickable) {
				button->setClickedCallback([=] {
					Call(u"setting_click"_q, QJsonObject{
						{ u"id"_q, id },
						{ u"index"_q, index },
					});
				});
			} else {
				button->setAttribute(Qt::WA_TransparentForMouseEvents);
			}
		}
		if (!subtext.isEmpty()) {
			AddAbout(container, subtext);
		}
	}
	Ui::AddSkip(container);
}

void FillAccess(
		not_null<Ui::VerticalLayout*> container,
		const QString &id) {
	const auto info = SandboxQuery(u"perm_info"_q, id).toObject();
	const auto level = info.value(u"level"_q).toInt(1);
	Ui::AddSkip(container);
	for (const auto &value : info.value(u"perms"_q).toArray()) {
		const auto item = value.toObject();
		const auto key = item.value(u"key"_q).toString();
		const auto allowed = (item.value(u"state"_q).toString() == u"allow"_q);
		if (key == u"native"_q || key == u"hooks"_q) {
			continue;
		}
		const auto button = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(PermissionTitle(key)),
				st::settingsButtonNoIcon));
		button->toggleOn(rpl::single(allowed));
		if (level != 1) {
			button->setToggleLocked(true);
			continue;
		}
		button->toggledChanges() | rpl::on_next([=](bool now) {
			SandboxQuery(
				u"set_rule"_q,
				id,
				u"extra"_q,
				u"p:"_q + key + (now ? u"=allow"_q : u"=deny"_q));
			Call(u"reload"_q, QJsonObject{ { u"id"_q, id } });
		}, button->lifetime());
	}
	Ui::AddSkip(container);
	Ui::AddDividerText(container, Phrase(
		"Плагин перезапускается после каждого изменения. Запуск программ и "
		"системные библиотеки всем плагинам запрещены.",
		"The plugin restarts after each change. Running programs and native "
		"libraries are off for all plugins."));
}

void ShowAccess(
		not_null<Window::SessionController*> controller,
		const QString &id) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Phrase("Доступ плагина", "Plugin access"));
		FillAccess(box->verticalLayout(), id);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowPlugin(
		not_null<Window::SessionController*> controller,
		const QString &id) {
	const auto info = FindPlugin(id);
	if (info.isEmpty()) {
		return;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(PluginName(info)));
		const auto container = box->verticalLayout();
		const auto about = PluginAbout(info);
		const auto description = info.value(u"description"_q).toString();
		const auto error = info.value(u"error"_q).toString();
		if (!about.isEmpty()) {
			AddAbout(container, about);
		}
		if (!description.isEmpty()) {
			AddAbout(container, description);
		}
		if (!error.isEmpty()) {
			AddAbout(container, Text("Ошибка: ", "Error: ") + error);
		}
		const auto enabled = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				Phrase("Включён", "Enabled"),
				st::settingsButtonNoIcon));
		enabled->toggleOn(
			rpl::single(info.value(u"enabled"_q).toBool()));
		enabled->toggledChanges() | rpl::on_next([=](bool now) {
			Call(u"set_enabled"_q, QJsonObject{
				{ u"id"_q, id },
				{ u"enabled"_q, now },
			});
			notifyListChanged();
		}, enabled->lifetime());
		const auto add = [&](
				const char *russian,
				const char *english,
				Fn<void()> callback,
				bool attention = false) {
			container->add(object_ptr<Ui::SettingsButton>(
				container,
				Phrase(russian, english),
				(attention
					? st::settingsAttentionButton
					: st::settingsButtonNoIcon))
			)->setClickedCallback(std::move(callback));
		};
		add("Настройки", "Settings", [=] {
			ShowPluginSettings(controller, id);
		});
		add("Доступ", "Access", [=] {
			ShowAccess(controller, id);
		});
		add("Перезапустить", "Restart", [=] {
			Call(u"reload"_q, QJsonObject{ { u"id"_q, id } });
			notifyListChanged();
			const auto failed = FindPlugin(id).value(u"error"_q).toString();
			controller->showToast(failed.isEmpty()
				? Text("Плагин перезапущен.", "The plugin was restarted.")
				: failed);
		});
		add("Показать файл", "Show file", [=] {
			SharePluginFile(controller, info.value(u"path"_q).toString());
		});
		add("Удалить", "Delete", [=] {
			controller->show(Ui::MakeConfirmBox({
				.text = Text(
					"Удалить плагин вместе с его файлом?",
					"Delete the plugin and its file?"),
				.confirmed = crl::guard(box, [=](Fn<void()> close) {
					Call(u"delete"_q, QJsonObject{ { u"id"_q, id } });
					notifyListChanged();
					close();
					box->closeBox();
				}),
				.confirmText = Text("Удалить", "Delete"),
				.confirmStyle = &st::attentionBoxButton,
			}));
		}, true);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void FillList(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	if (!Started()) {
		const auto error = RuntimeError();
		AddAbout(container, error.isEmpty()
			? Text("Плагины выключены.", "Plugins are turned off.")
			: error);
		return;
	}
	const auto list = Call(u"list"_q).toArray();
	if (list.isEmpty()) {
		AddAbout(container, Text(
			"Пока ничего не установлено. Выберите файл .plugin или нажмите "
			"на такой файл в любом чате.",
			"Nothing is installed yet. Choose a .plugin file or click one in "
			"any chat."));
		return;
	}
	for (const auto &value : list) {
		const auto info = value.toObject();
		const auto id = info.value(u"id"_q).toString();
		const auto state = info.value(u"installing"_q).toBool()
			? Text("установка...", "installing...")
			: !info.value(u"error"_q).toString().isEmpty()
			? Text("ошибка", "error")
			: info.value(u"enabled"_q).toBool()
			? Text("включён", "on")
			: Text("выключен", "off");
		Settings::AddButtonWithLabel(
			container,
			rpl::single(PluginName(info)),
			rpl::single(state),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowPlugin(controller, id);
		});
	}
}

struct Consent {
	QStringList shown;
	base::flat_set<QString> granted;
};

[[nodiscard]] std::shared_ptr<Consent> AddConsent(
		not_null<Ui::VerticalLayout*> container,
		const QJsonObject &meta) {
	static const auto keys = std::array{
		u"messages.read"_q,
		u"messages.send"_q,
		u"network"_q,
		u"files"_q,
		u"intents"_q,
		u"settings"_q,
		u"hooks.look"_q,
		u"hooks.menu"_q,
		u"hooks.read"_q,
		u"hooks.write"_q,
		u"hooks.profile"_q,
		u"hooks.player"_q,
		u"hooks.notify"_q,
		u"hooks.system"_q,
		u"native"_q,
	};
	const auto result = std::make_shared<Consent>();
	const auto capabilities = meta.value(u"capabilities"_q).toObject();
	auto declared = base::flat_set<QString>();
	for (const auto &value : meta.value(u"permissions"_q).toArray()) {
		declared.emplace(value.toString());
	}
	auto allowed = base::flat_set<QString>();
	auto fresh = true;
	const auto info = SandboxQuery(
		u"perm_info"_q,
		meta.value(u"id"_q).toString()).toObject();
	for (const auto &value : info.value(u"perms"_q).toArray()) {
		const auto item = value.toObject();
		const auto rule = item.value(u"rule"_q).toString();
		if (!rule.isEmpty()) {
			fresh = false;
		}
		if (rule == u"allow"_q) {
			allowed.emplace(item.value(u"key"_q).toString());
		}
	}
	for (const auto &key : keys) {
		if (declared.contains(key)
			|| capabilities.contains(key)
			|| allowed.contains(key)) {
			result->shown.push_back(key);
		}
	}
	if (result->shown.isEmpty()) {
		return result;
	}
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(
		container,
		Phrase("Что разрешить плагину", "What the plugin may do"));
	for (const auto &key : result->shown) {
		const auto locked = (key == u"native"_q);
		const auto hook = key.startsWith(u"hooks."_q);
		const auto on = !locked
			&& (allowed.contains(key)
				|| declared.contains(key)
				|| (hook && (declared.contains(u"hooks"_q)
					|| allowed.contains(u"hooks"_q)))
				|| (fresh
					&& (key == u"hooks.look"_q || key == u"hooks.menu"_q)));
		if (on) {
			result->granted.emplace(key);
		}
		const auto button = container->add(
			object_ptr<Ui::SettingsButton>(
				container,
				rpl::single(PermissionTitle(key)),
				st::settingsButtonNoIcon));
		button->toggleOn(rpl::single(on));
		if (locked) {
			button->setToggleLocked(true);
			AddAbout(container, Text(
				"Запрещено всем плагинам: это полный доступ к компьютеру.",
				"Off for all plugins: this is full access to the computer."));
			continue;
		}
		button->toggledChanges() | rpl::on_next([=](bool now) {
			if (now) {
				result->granted.emplace(key);
			} else {
				result->granted.remove(key);
			}
		}, button->lifetime());
		auto evidence = QStringList();
		for (const auto &item : capabilities.value(key).toArray()) {
			if (evidence.size() < kMaxEvidence) {
				evidence.push_back(item.toString());
			}
		}
		if (!evidence.isEmpty()) {
			AddAbout(
				container,
				Text("В коде: ", "In the code: ") + evidence.join(u", "_q));
		}
	}
	return result;
}

void Install(
		not_null<Window::SessionController*> controller,
		const QString &path,
		const Consent &consent) {
	// The user has seen the warning in the box and agreed to it. This does
	// not mark the file as trusted, so the sandbox still limits the plugin.
	if (!Bool(u"plugins_unknown_sources"_q)) {
		Config::Instance().setBool(u"plugins_unknown_sources"_q, true);
		Call(u"unknown_sources"_q, QJsonObject{ { u"enabled"_q, true } });
	}
	auto granted = QJsonArray();
	for (const auto &key : consent.granted) {
		granted.push_back(key);
	}
	const auto info = Call(u"install"_q, QJsonObject{
		{ u"path"_q, path },
		{ u"granted"_q, granted },
		{ u"shown"_q, QJsonArray::fromStringList(consent.shown) },
	}).toObject();
	notifyListChanged();
	const auto error = info.value(u"error"_q).toString();
	controller->showToast(info.isEmpty()
		? Text("Не удалось установить плагин.", "Could not install the plugin.")
		: !error.isEmpty()
		? error
		: info.value(u"installing"_q).toBool()
		? Text(
			"Докачиваю библиотеки для плагина.",
			"Downloading the libraries for the plugin.")
		: Text("Плагин установлен.", "The plugin was installed."));
}

void ShowInstall(
		not_null<Window::SessionController*> controller,
		const QString &path,
		const QJsonObject &meta) {
	const auto id = meta.value(u"id"_q).toString();
	if (id.isEmpty()) {
		const auto error = meta.value(u"error"_q).toString();
		controller->showToast(error.isEmpty()
			? Text("Это не похоже на плагин.", "This is not a plugin file.")
			: error);
		return;
	}
	const auto capabilities = meta.value(u"capabilities"_q).toObject();
	if (!capabilities.value(u"obfuscation"_q).toArray().isEmpty()) {
		controller->show(Ui::MakeInformBox(Text(
			"Код этого плагина специально запутан, поэтому проверить его "
			"нельзя. Установка закрыта.",
			"The code of this plugin is obfuscated and can't be checked, so "
			"it can't be installed.")));
		return;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(PluginName(meta)));
		const auto container = box->verticalLayout();
		const auto about = PluginAbout(meta);
		const auto description = meta.value(u"description"_q).toString();
		if (!about.isEmpty()) {
			AddAbout(container, about);
		}
		if (!description.isEmpty()) {
			AddAbout(container, description);
		}
		auto missing = QStringList();
		const auto compat = meta.value(u"compat"_q).toObject();
		for (const auto &value : compat.value(u"missing"_q).toArray()) {
			missing.push_back(value.toString());
		}
		if (!missing.isEmpty()) {
			AddAbout(container, Text(
				"Часть функций на компьютере не заработает: ",
				"Some functions won't work on desktop: ")
				+ missing.mid(0, 6).join(u", "_q));
		}
		const auto consent = AddConsent(container, meta);
		Ui::AddSkip(container);
		Ui::AddDividerText(container, Phrase(
			"Плагин — это чужой код, который работает внутри вашего "
			"Telegram. Ставьте только те, чьему автору доверяете.",
			"A plugin is someone else's code running inside your Telegram. "
			"Install only those whose author you trust."));
		const auto update = !FindPlugin(id).isEmpty();
		box->addButton((update
			? Phrase("Обновить", "Update")
			: Phrase("Установить", "Install")), [=] {
			const auto chosen = *consent;
			const auto window = controller;
			const auto file = path;
			box->closeBox();
			Install(window, file, chosen);
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void AddSubmenu(
		const Ui::Menu::MenuCallback &add,
		not_null<PeerData*> peer,
		const QString &type) {
	if (!Started()) {
		return;
	}
	auto items = MenuItems(type);
	if (items.empty()) {
		return;
	}
	const auto dialog = DialogId(peer);
	add({
		.text = Text("Плагины", "Plugins"),
		.handler = nullptr,
		.icon = &st::menuIconCustomize,
		.fillSubmenu = [=](not_null<Ui::PopupMenu*> menu) {
			for (const auto &item : items) {
				const auto id = item.id;
				menu->addAction(item.text, [=] {
					ClickMenuItem(id, QJsonObject{
						{ u"peer"_q, double(dialog) },
					});
				}, PluginMenuIcon(item.icon));
			}
		},
	});
}

} // namespace

void FillPluginsPage(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	Ui::AddSkip(container);
	Settings::AddButtonWithIcon(
		container,
		Phrase("Установить из файла", "Install from file"),
		st::settingsButton,
		{ &st::menuIconAdd }
	)->setClickedCallback([=] {
		ChooseAndInstall(controller);
	});
	const auto safe = Settings::AddButtonWithIcon(
		container,
		Phrase("Безопасный режим", "Safe mode"),
		st::settingsButton,
		{ &st::menuIconLock });
	safe->toggleOn(rpl::single(
		Bool(u"plugins_safe_mode"_q)
	) | rpl::then(
		Config::Instance().boolChanges(u"plugins_safe_mode"_q)));
	safe->toggledChanges() | rpl::filter([](bool now) {
		return (now != Bool(u"plugins_safe_mode"_q));
	}) | rpl::on_next([](bool now) {
		Config::Instance().setBool(u"plugins_safe_mode"_q, now);
		notifyListChanged();
	}, safe->lifetime());
	Ui::AddSkip(container);
	Ui::AddDividerText(container, Phrase(
		"В безопасном режиме плагины не запускаются. Он включается сам, если "
		"приложение закрылось сразу после запуска.",
		"Plugins don't run in safe mode. It turns on by itself if the app "
		"closed right after the start."));
	Ui::AddSkip(container);
	Ui::AddSubsectionTitle(container, Phrase("Установленные", "Installed"));
	const auto list = container->add(
		object_ptr<Ui::VerticalLayout>(container));
	const auto refill = [=] {
		list->clear();
		FillList(list, controller);
		list->resizeToWidth(container->width());
	};
	FillList(list, controller);
	listChanges() | rpl::on_next([=] {
		// The change may come from a click on a row of this list.
		crl::on_main(list, refill);
	}, list->lifetime());
	Ui::AddSkip(container);
	Ui::AddDividerText(container, Phrase(
		"Движок плагинов взят из exDesktop, формат плагинов — из exteraGram.",
		"The plugin engine comes from exDesktop, the plugin format comes "
		"from exteraGram."));
}

void ShowPluginsWindow(not_null<Window::SessionController*> controller) {
	controller->showSettings(Settings::AyuPluginsId());
}

void ShowPluginSettings(
		not_null<Window::SessionController*> controller,
		const QString &id) {
	const auto info = FindPlugin(id);
	if (info.isEmpty()) {
		return;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(PluginName(info)));
		box->setWidth(st::boxWideWidth);
		const auto container = box->verticalLayout()->add(
			object_ptr<Ui::VerticalLayout>(box->verticalLayout()));
		FillSettings(container, controller, id);
		settingsChanges() | rpl::filter([=](const QString &changed) {
			return (changed == id);
		}) | rpl::on_next([=] {
			crl::on_main(container, [=] {
				container->clear();
				FillSettings(container, controller, id);
				container->resizeToWidth(box->verticalLayout()->width());
			});
		}, container->lifetime());
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void ShowInstallBox(
		not_null<Window::SessionController*> controller,
		const QString &path,
		bool trusted) {
	if (!Started()) {
		const auto error = RuntimeError();
		controller->showToast(error.isEmpty()
			? Text("Плагины выключены.", "Plugins are turned off.")
			: error);
		return;
	}
	CallAsync(
		u"metadata"_q,
		QJsonObject{ { u"path"_q, path } },
		crl::guard(controller, [=](QJsonValue meta) {
			ShowInstall(controller, path, meta.toObject());
		}));
}

void ChooseAndInstall(not_null<Window::SessionController*> controller) {
	FileDialog::GetOpenPath(
		Core::App().getFileDialogParent(),
		Text("Выберите плагин", "Choose a plugin"),
		u"Plugins (*.plugin)"_q,
		crl::guard(controller, [=](const FileDialog::OpenResult &result) {
			if (!result.paths.isEmpty()) {
				ShowInstallBox(controller, result.paths.front(), false);
			}
		}));
}

void SharePluginFile(
		not_null<Window::SessionController*> controller,
		const QString &path) {
	File::ShowInFolder(path);
}

void ShowPermissionAlert(
		not_null<Window::SessionController*> controller,
		const QJsonObject &data,
		Fn<void(QJsonValue)> answer) {
	const auto extra = data.value(u"exd"_q).toObject();
	const auto id = extra.value(u"plugin"_q).toString();
	const auto info = FindPlugin(id);
	const auto message = data.value(u"message"_q).toString();
	const auto separator = message.indexOf(QChar(0x1F));
	const auto text = (separator >= 0) ? message.left(separator) : message;
	const auto code = (separator >= 0)
		? message.mid(separator + 1)
		: QString();
	const auto buttons = data.value(u"buttons"_q).toArray();
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto answered = box->lifetime().make_state<bool>(false);
		const auto finish = [=](QJsonValue value) {
			if (!std::exchange(*answered, true)) {
				answer(value);
			}
		};
		box->setTitle(rpl::single(info.isEmpty() ? id : PluginName(info)));
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			rpl::single(text),
			st::boxLabel))->setSelectable(true);
		if (!code.isEmpty()) {
			Ui::AddSkip(box->verticalLayout());
			box->addRow(object_ptr<Ui::FlatLabel>(
				box,
				rpl::single(code),
				st::boxDividerLabel))->setSelectable(true);
		}
		Ui::AddSkip(box->verticalLayout());
		for (const auto which : kAlertButtonsOrder) {
			for (const auto &value : buttons) {
				const auto button = value.toObject();
				if (button.value(u"which"_q).toInt() != which) {
					continue;
				}
				box->verticalLayout()->add(object_ptr<Ui::SettingsButton>(
					box->verticalLayout(),
					rpl::single(button.value(u"text"_q).toString()),
					st::settingsButtonNoIcon)
				)->setClickedCallback([=] {
					finish(which);
					box->closeBox();
				});
			}
		}
		box->boxClosing() | rpl::on_next([=] {
			finish(u"dismiss"_q);
		}, box->lifetime());
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

const style::icon *PluginMenuIcon(const QString &name) {
	static const auto map = base::flat_map<QString, const style::icon*>{
		{ u"2sv"_q, &st::menuIcon2SV },
		{ u"about"_q, &st::menuIconInfo },
		{ u"above"_q, &st::menuIconAbove },
		{ u"add"_q, &st::menuIconAdd },
		{ u"addaccount"_q, &st::menuIconAddAccount },
		{ u"addcontact"_q, &st::menuIconInvite },
		{ u"address"_q, &st::menuIconAddress },
		{ u"addtofolder"_q, &st::menuIconAddToFolder },
		{ u"adduser"_q, &st::menuIconInvite },
		{ u"admin"_q, &st::menuIconAdmin },
		{ u"ai"_q, &st::menuIconExperimental },
		{ u"antispam"_q, &st::menuIconAntispam },
		{ u"applewatch"_q, &st::menuIconAppleWatch },
		{ u"archive"_q, &st::menuIconArchive },
		{ u"archiveopen"_q, &st::menuIconArchiveOpen },
		{ u"article"_q, &st::menuIconArticle },
		{ u"asmessages"_q, &st::menuIconAsMessages },
		{ u"astopics"_q, &st::menuIconAsTopics },
		{ u"auctiondrop"_q, &st::menuIconAuctionDrop },
		{ u"audio"_q, &st::menuIconSoundOn },
		{ u"autodelete"_q, &st::menuIconTimer },
		{ u"below"_q, &st::menuIconBelow },
		{ u"block"_q, &st::menuIconBlock },
		{ u"blockattention"_q, &st::menuIconBlockAttention },
		{ u"blocksettings"_q, &st::menuIconBlockSettings },
		{ u"bookmark"_q, &st::menuIconFave },
		{ u"boosts"_q, &st::menuIconBoosts },
		{ u"bot"_q, &st::menuIconBot },
		{ u"botcommands"_q, &st::menuIconBotCommands },
		{ u"bots"_q, &st::menuIconBot },
		{ u"call"_q, &st::menuIconCallsReceive },
		{ u"calls"_q, &st::menuIconCallsReceive },
		{ u"callsreceive"_q, &st::menuIconCallsReceive },
		{ u"camera"_q, &st::menuIconVideoChat },
		{ u"cancel"_q, &st::menuIconCancel },
		{ u"cancelattention"_q, &st::menuIconCancelAttention },
		{ u"cancelfee"_q, &st::menuIconCancelFee },
		{ u"captionhide"_q, &st::menuIconCaptionHide },
		{ u"captionshow"_q, &st::menuIconCaptionShow },
		{ u"changecolors"_q, &st::menuIconChangeColors },
		{ u"changeorder"_q, &st::menuIconChangeOrder },
		{ u"channel"_q, &st::menuIconChannel },
		{ u"chart"_q, &st::menuIconStats },
		{ u"chatbubble"_q, &st::menuIconChatBubble },
		{ u"chatdiscuss"_q, &st::menuIconChatDiscuss },
		{ u"chats"_q, &st::menuIconChats },
		{ u"chatsadd"_q, &st::menuIconChatsAdd },
		{ u"chatsremoveattention"_q, &st::menuIconChatsRemoveAttention },
		{ u"clear"_q, &st::menuIconClear },
		{ u"clearcache"_q, &st::menuIconClear },
		{ u"clock"_q, &st::menuIconTimer },
		{ u"code"_q, &st::menuIconBotCommands },
		{ u"collapse"_q, &st::menuIconCollapse },
		{ u"color"_q, &st::menuIconPalette },
		{ u"colors"_q, &st::menuIconPalette },
		{ u"comments"_q, &st::menuIconDiscussion },
		{ u"community"_q, &st::menuIconCommunity },
		{ u"communityremoveattention"_q, &st::menuIconCommunityRemoveAttention },
		{ u"contacts"_q, &st::menuIconProfile },
		{ u"copy"_q, &st::menuIconCopy },
		{ u"copyright"_q, &st::menuIconCopyright },
		{ u"craft"_q, &st::menuIconCraft },
		{ u"craftchance"_q, &st::menuIconCraftChance },
		{ u"crafttraits"_q, &st::menuIconCraftTraits },
		{ u"createpoll"_q, &st::menuIconCreatePoll },
		{ u"createtodolist"_q, &st::menuIconCreateTodoList },
		{ u"customize"_q, &st::menuIconCustomize },
		{ u"delete"_q, &st::menuIconDelete },
		{ u"deleteattention"_q, &st::menuIconDeleteAttention },
		{ u"devices"_q, &st::menuIconDevices },
		{ u"disableattention"_q, &st::menuIconDisableAttention },
		{ u"discussion"_q, &st::menuIconDiscussion },
		{ u"dislike"_q, &st::menuIconDislike },
		{ u"dockbounce"_q, &st::menuIconDockBounce },
		{ u"document"_q, &st::menuIconFile },
		{ u"download"_q, &st::menuIconDownload },
		{ u"downloadoff"_q, &st::menuIconDownloadOff },
		{ u"draw"_q, &st::menuIconDraw },
		{ u"drugs"_q, &st::menuIconDrugs },
		{ u"earn"_q, &st::menuIconEarn },
		{ u"edit"_q, &st::menuIconEdit },
		{ u"emoji"_q, &st::menuIconEmoji },
		{ u"emojiobjects"_q, &st::menuIconEmojiObjects },
		{ u"emojis"_q, &st::menuIconEmoji },
		{ u"enlarge"_q, &st::menuIconEnlarge },
		{ u"exdai"_q, &st::menuIconExperimental },
		{ u"exdcode"_q, &st::menuIconBotCommands },
		{ u"exddisable"_q, &st::menuIconBlock },
		{ u"exdpuzzle"_q, &st::menuIconCustomize },
		{ u"exdshield"_q, &st::menuIconLock },
		{ u"exdtune"_q, &st::menuIconCustomize },
		{ u"exdwarning"_q, &st::menuIconReport },
		{ u"exit"_q, &st::menuIconLeave },
		{ u"expand"_q, &st::menuIconExpand },
		{ u"experimental"_q, &st::menuIconExperimental },
		{ u"export"_q, &st::menuIconExport },
		{ u"exporttheme"_q, &st::menuIconExportTheme },
		{ u"extension"_q, &st::menuIconCustomize },
		{ u"eye"_q, &st::menuIconUserShow },
		{ u"eyecrossed"_q, &st::menuIconUserHide },
		{ u"factcheck"_q, &st::menuIconFactcheck },
		{ u"fake"_q, &st::menuIconFake },
		{ u"faq"_q, &st::menuIconFaq },
		{ u"fave"_q, &st::menuIconFave },
		{ u"favorites"_q, &st::menuIconFave },
		{ u"file"_q, &st::menuIconFile },
		{ u"files"_q, &st::menuIconFile },
		{ u"filter"_q, &st::menuIconAddToFolder },
		{ u"folder"_q, &st::menuIconAddToFolder },
		{ u"font"_q, &st::menuIconFont },
		{ u"forward"_q, &st::menuIconForward },
		{ u"fragment"_q, &st::menuIconFragment },
		{ u"frommainmenu"_q, &st::menuIconFromMainMenu },
		{ u"gallery"_q, &st::menuIconPhoto },
		{ u"ghost"_q, &st::menuIconStealth },
		{ u"gif"_q, &st::menuIconGif },
		{ u"gift"_q, &st::menuIconGiftPremium },
		{ u"giftpremium"_q, &st::menuIconGiftPremium },
		{ u"grams"_q, &st::menuIconGrams },
		{ u"group"_q, &st::menuIconGroups },
		{ u"grouplog"_q, &st::menuIconGroupLog },
		{ u"groupreactions"_q, &st::menuIconGroupReactions },
		{ u"groups"_q, &st::menuIconGroups },
		{ u"groupshide"_q, &st::menuIconGroupsHide },
		{ u"heart"_q, &st::menuIconLike },
		{ u"help"_q, &st::menuIconFaq },
		{ u"hide"_q, &st::menuIconUserHide },
		{ u"hourglass"_q, &st::menuIconHourglass },
		{ u"image"_q, &st::menuIconPhoto },
		{ u"importtheme"_q, &st::menuIconImportTheme },
		{ u"info"_q, &st::menuIconInfo },
		{ u"invite"_q, &st::menuIconInvite },
		{ u"invitesettings"_q, &st::menuIconInviteSettings },
		{ u"ipaddress"_q, &st::menuIconIpAddress },
		{ u"keyslegend"_q, &st::menuIconKeysLegend },
		{ u"language"_q, &st::menuIconTranslate },
		{ u"leave"_q, &st::menuIconLeave },
		{ u"leaveattention"_q, &st::menuIconLeaveAttention },
		{ u"like"_q, &st::menuIconLike },
		{ u"link"_q, &st::menuIconLink },
		{ u"links"_q, &st::menuIconLinks },
		{ u"location"_q, &st::menuIconAddress },
		{ u"lock"_q, &st::menuIconLock },
		{ u"manage"_q, &st::menuIconManage },
		{ u"markread"_q, &st::menuIconMarkRead },
		{ u"markunread"_q, &st::menuIconMarkUnread },
		{ u"media"_q, &st::menuIconPhoto },
		{ u"mention"_q, &st::menuIconUsername },
		{ u"moon"_q, &st::menuIconNightMode },
		{ u"music"_q, &st::menuIconSoundOn },
		{ u"mute"_q, &st::menuIconMute },
		{ u"mutefor"_q, &st::menuIconMuteFor },
		{ u"muteforany"_q, &st::menuIconMuteForAny },
		{ u"network"_q, &st::menuIconNetwork },
		{ u"news"_q, &st::menuIconNews },
		{ u"newsremoveattention"_q, &st::menuIconNewsRemoveAttention },
		{ u"newwindow"_q, &st::menuIconNewWindow },
		{ u"nfttakeoff"_q, &st::menuIconNftTakeOff },
		{ u"nftwear"_q, &st::menuIconNftWear },
		{ u"night"_q, &st::menuIconNightMode },
		{ u"nightmode"_q, &st::menuIconNightMode },
		{ u"notification"_q, &st::menuIconNotifications },
		{ u"notifications"_q, &st::menuIconNotifications },
		{ u"openinnew"_q, &st::menuIconNewWindow },
		{ u"openprofile"_q, &st::menuIconProfile },
		{ u"orderdate"_q, &st::menuIconOrderDate },
		{ u"ordernumber"_q, &st::menuIconOrderNumber },
		{ u"orderprice"_q, &st::menuIconOrderPrice },
		{ u"palette"_q, &st::menuIconPalette },
		{ u"payment"_q, &st::menuIconPayment },
		{ u"pendingrequests"_q, &st::menuIconPendingRequests },
		{ u"permissions"_q, &st::menuIconPermissions },
		{ u"personal"_q, &st::menuIconPersonal },
		{ u"phone"_q, &st::menuIconPhone },
		{ u"photo"_q, &st::menuIconPhoto },
		{ u"photos"_q, &st::menuIconPhoto },
		{ u"photoset"_q, &st::menuIconPhotoSet },
		{ u"photosuggest"_q, &st::menuIconPhotoSuggest },
		{ u"pin"_q, &st::menuIconPin },
		{ u"played"_q, &st::menuIconSoundOn },
		{ u"plugin"_q, &st::menuIconCustomize },
		{ u"plugins"_q, &st::menuIconCustomize },
		{ u"poll"_q, &st::menuIconCreatePoll },
		{ u"porn"_q, &st::menuIconPorn },
		{ u"powerusage"_q, &st::menuIconPowerUsage },
		{ u"premium"_q, &st::menuIconPremium },
		{ u"premiumstar"_q, &st::menuIconPremium },
		{ u"privacy"_q, &st::menuIconLock },
		{ u"profile"_q, &st::menuIconProfile },
		{ u"promote"_q, &st::menuIconPromote },
		{ u"proxy"_q, &st::menuIconNetwork },
		{ u"qr"_q, &st::menuIconQrCode },
		{ u"qrcode"_q, &st::menuIconQrCode },
		{ u"qualityhigh"_q, &st::menuIconQualityHigh },
		{ u"ratinggifts"_q, &st::menuIconRatingGifts },
		{ u"ratingrefund"_q, &st::menuIconRatingRefund },
		{ u"ratingusers"_q, &st::menuIconRatingUsers },
		{ u"reactions"_q, &st::menuIconReactions },
		{ u"read"_q, &st::menuIconMarkRead },
		{ u"recoveryemail"_q, &st::menuIconRecoveryEmail },
		{ u"refresh"_q, &st::menuIconRestore },
		{ u"remove"_q, &st::menuIconRemove },
		{ u"removeattention"_q, &st::menuIconRemoveAttention },
		{ u"removedusers"_q, &st::menuIconRemovedUsers },
		{ u"rename"_q, &st::menuIconEdit },
		{ u"reorder"_q, &st::menuIconReorder },
		{ u"replace"_q, &st::menuIconReplace },
		{ u"reply"_q, &st::menuIconReply },
		{ u"report"_q, &st::menuIconReport },
		{ u"reportantispam"_q, &st::menuIconReportAntiSpam },
		{ u"reportattention"_q, &st::menuIconReportAttention },
		{ u"reschedule"_q, &st::menuIconReschedule },
		{ u"reset"_q, &st::menuIconRestore },
		{ u"restartbot"_q, &st::menuIconRestartBot },
		{ u"restore"_q, &st::menuIconRestore },
		{ u"restoreattention"_q, &st::menuIconRestoreAttention },
		{ u"retractvote"_q, &st::menuIconRetractVote },
		{ u"retry"_q, &st::menuIconRestore },
		{ u"saved"_q, &st::menuIconSavedMessages },
		{ u"savedmessages"_q, &st::menuIconSavedMessages },
		{ u"saveimage"_q, &st::menuIconSaveImage },
		{ u"savetogallery"_q, &st::menuIconSaveImage },
		{ u"schedule"_q, &st::menuIconSchedule },
		{ u"search"_q, &st::menuIconSearch },
		{ u"secret"_q, &st::menuIconLock },
		{ u"security"_q, &st::menuIconLock },
		{ u"select"_q, &st::menuIconSelect },
		{ u"selectall"_q, &st::menuIconSelect },
		{ u"send"_q, &st::menuIconSend },
		{ u"sendmessage"_q, &st::menuIconSend },
		{ u"settings"_q, &st::menuIconSettings },
		{ u"share"_q, &st::menuIconShare },
		{ u"shareoff"_q, &st::menuIconShareOff },
		{ u"shareon"_q, &st::menuIconShareOn },
		{ u"sharing"_q, &st::menuIconSharing },
		{ u"shield"_q, &st::menuIconLock },
		{ u"shop"_q, &st::menuIconShop },
		{ u"shortcut"_q, &st::menuIconShortcut },
		{ u"show"_q, &st::menuIconUserShow },
		{ u"showall"_q, &st::menuIconShowAll },
		{ u"showinchat"_q, &st::menuIconShowInChat },
		{ u"showinfolder"_q, &st::menuIconShowInFolder },
		{ u"shrink"_q, &st::menuIconShrink },
		{ u"signed"_q, &st::menuIconSigned },
		{ u"silent"_q, &st::menuIconSilent },
		{ u"smile"_q, &st::menuIconEmoji },
		{ u"soundadd"_q, &st::menuIconSoundAdd },
		{ u"soundoff"_q, &st::menuIconSoundOff },
		{ u"soundon"_q, &st::menuIconSoundOn },
		{ u"soundselect"_q, &st::menuIconSoundSelect },
		{ u"spoiler"_q, &st::menuIconSpoiler },
		{ u"star"_q, &st::menuIconStar },
		{ u"starreflink"_q, &st::menuIconStarRefLink },
		{ u"starrefshare"_q, &st::menuIconStarRefShare },
		{ u"starscarryover"_q, &st::menuIconStarsCarryover },
		{ u"starsrefund"_q, &st::menuIconStarsRefund },
		{ u"startstream"_q, &st::menuIconStartStream },
		{ u"startstreamwith"_q, &st::menuIconStartStreamWith },
		{ u"statistics"_q, &st::menuIconStats },
		{ u"stats"_q, &st::menuIconStats },
		{ u"stealth"_q, &st::menuIconStealth },
		{ u"stealthlocked"_q, &st::menuIconStealthLocked },
		{ u"sticker"_q, &st::menuIconStickers },
		{ u"stickeradd"_q, &st::menuIconStickerAdd },
		{ u"stickercreate"_q, &st::menuIconStickerCreate },
		{ u"stickers"_q, &st::menuIconStickers },
		{ u"storage"_q, &st::menuIconStorage },
		{ u"storiesarchive"_q, &st::menuIconStoriesArchive },
		{ u"storiesarchived"_q, &st::menuIconStoriesArchived },
		{ u"storiesarchivesection"_q, &st::menuIconStoriesArchiveSection },
		{ u"storiesposted"_q, &st::menuIconStoriesPosted },
		{ u"storiessave"_q, &st::menuIconStoriesSave },
		{ u"storiessavedsection"_q, &st::menuIconStoriesSavedSection },
		{ u"storypost"_q, &st::menuIconStoryPost },
		{ u"tag"_q, &st::menuIconTagAdd },
		{ u"tagadd"_q, &st::menuIconTagAdd },
		{ u"tagedit"_q, &st::menuIconTagEdit },
		{ u"tagfilter"_q, &st::menuIconTagFilter },
		{ u"tagremove"_q, &st::menuIconTagRemove },
		{ u"tagremoveattention"_q, &st::menuIconTagRemoveAttention },
		{ u"tagrename"_q, &st::menuIconTagRename },
		{ u"tagsell"_q, &st::menuIconTagSell },
		{ u"theme"_q, &st::menuIconPalette },
		{ u"timer"_q, &st::menuIconTimer },
		{ u"tomainmenu"_q, &st::menuIconToMainMenu },
		{ u"ton"_q, &st::menuIconTon },
		{ u"topics"_q, &st::menuIconTopics },
		{ u"touchid"_q, &st::menuIconTouchID },
		{ u"tradable"_q, &st::menuIconTradable },
		{ u"translate"_q, &st::menuIconTranslate },
		{ u"transparent"_q, &st::menuIconTransparent },
		{ u"ttl"_q, &st::menuIconTTL },
		{ u"tune"_q, &st::menuIconCustomize },
		{ u"unarchive"_q, &st::menuIconUnarchive },
		{ u"unblock"_q, &st::menuIconUnblock },
		{ u"unfave"_q, &st::menuIconUnfave },
		{ u"unique"_q, &st::menuIconUnique },
		{ u"uniqueprofile"_q, &st::menuIconUniqueProfile },
		{ u"unmute"_q, &st::menuIconUnmute },
		{ u"unpin"_q, &st::menuIconUnpin },
		{ u"user"_q, &st::menuIconProfile },
		{ u"userhide"_q, &st::menuIconUserHide },
		{ u"userhidedisabled"_q, &st::menuIconUserHideDisabled },
		{ u"username"_q, &st::menuIconUsername },
		{ u"usershow"_q, &st::menuIconUserShow },
		{ u"video"_q, &st::menuIconVideoChat },
		{ u"videochat"_q, &st::menuIconVideoChat },
		{ u"viewreplies"_q, &st::menuIconViewReplies },
		{ u"violence"_q, &st::menuIconViolence },
		{ u"voice"_q, &st::menuIconSoundSelect },
		{ u"wallet"_q, &st::menuIconPayment },
		{ u"warning"_q, &st::menuIconReport },
		{ u"welcomemessage"_q, &st::menuIconWelcomeMessage },
		{ u"whenonline"_q, &st::menuIconWhenOnline },
		{ u"winhello"_q, &st::menuIconWinHello },
		{ u"zoomin"_q, &st::menuIconZoomIn },
		{ u"zoomout"_q, &st::menuIconZoomOut },
	};
	auto key = name.toLower();
	for (const auto &prefix : { u"msg_"_q, u"menu_"_q, u"ic_"_q, u"filled_"_q }) {
		if (key.startsWith(prefix)) {
			key = key.mid(prefix.size());
		}
	}
	for (const auto &suffix : { u"_outline"_q, u"_filled"_q, u"_solar"_q, u"_24"_q, u"_28"_q }) {
		if (key.endsWith(suffix)) {
			key.chop(suffix.size());
		}
	}
	key.remove('_');
	while (!key.isEmpty() && key.back().isDigit()) {
		key.chop(1);
	}
	const auto i = map.find(key);
	return (i != map.end()) ? i->second : nullptr;
}

void AddChatSubmenu(
		const Ui::Menu::MenuCallback &add,
		not_null<PeerData*> peer) {
	AddSubmenu(add, peer, u"chat_action_menu"_q);
}

void AddProfileSubmenu(
		const Ui::Menu::MenuCallback &add,
		not_null<PeerData*> peer) {
	AddSubmenu(add, peer, u"profile_action_menu"_q);
}

void AddDrawerMenuItems(const AddMenuItem &add) {
	if (!Started()) {
		return;
	}
	for (const auto &type : { u"drawer_menu"_q, u"main_menu"_q }) {
		for (const auto &item : MenuItems(type)) {
			const auto id = item.id;
			add(item.text, [=] {
				ClickMenuItem(id, QJsonObject());
			}, PluginMenuIcon(item.icon));
		}
	}
}

void AddMessageMenuItems(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryItem*> item) {
	if (!Started()) {
		return;
	}
	const auto dialog = DialogId(item->history()->peer);
	const auto messageId = item->id.bare;
	const auto text = item->originalText().text;
	const auto entries = MenuItems(u"message_context_menu"_q, {
		{ u"dialog_id"_q, double(dialog) },
		{ u"message_id"_q, double(messageId) },
	});
	for (const auto &entry : entries) {
		const auto id = entry.id;
		menu->addAction(entry.text, [=] {
			ClickMenuItem(id, QJsonObject{
				{ u"peer"_q, double(dialog) },
				{ u"message_id"_q, double(messageId) },
				{ u"message_text"_q, text },
			});
		}, PluginMenuIcon(entry.icon));
	}
}

} // namespace Exd::Plugins
