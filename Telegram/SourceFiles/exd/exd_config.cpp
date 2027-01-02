// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#include "exd/exd_config.h"

#include "lang/lang_keys.h"
#include "settings.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QSaveFile>

namespace Exd {
namespace {

[[nodiscard]] QString Folder() {
	return cWorkingDir() + u"tdata/plugins/"_q;
}

[[nodiscard]] const QJsonObject &Defaults() {
	static const auto result = QJsonObject{
		{ u"plugins_enabled"_q, true },
		{ u"plugins_safe_mode"_q, false },
		{ u"plugins_no_auto_safe"_q, false },
		{ u"plugins_unknown_sources"_q, false },
		{ u"plugins_guard_level"_q, 0 },
		{ u"sbx_leak_tokens"_q, true },
	};
	return result;
}

} // namespace

Config &Config::Instance() {
	static auto result = Config();
	return result;
}

void Config::load() {
	if (_loaded) {
		return;
	}
	_loaded = true;
	auto file = QFile(Folder() + u"engine.json"_q);
	if (file.open(QIODevice::ReadOnly)) {
		_values = QJsonDocument::fromJson(file.readAll()).object();
	}
}

QJsonValue Config::value(const QString &key) {
	load();
	const auto i = _values.constFind(key);
	return (i != _values.constEnd()) ? i.value() : Defaults().value(key);
}

void Config::set(const QString &key, QJsonValue value) {
	if (this->value(key) == value) {
		return;
	}
	_values.insert(key, value);
	saveNow();
	_changes.fire_copy(key);
}

void Config::saveNow() {
	load();
	QDir().mkpath(Folder());
	auto file = QSaveFile(Folder() + u"engine.json"_q);
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(_values).toJson(QJsonDocument::Indented));
		file.commit();
	}
}

bool Config::boolValue(const QString &key) {
	return value(key).toBool();
}

int Config::intValue(const QString &key) {
	return value(key).toInt();
}

void Config::setBool(const QString &key, bool value) {
	set(key, value);
}

void Config::setInt(const QString &key, int value) {
	set(key, value);
}

rpl::producer<bool> Config::boolChanges(const QString &key) {
	return _changes.events() | rpl::filter([=](const QString &changed) {
		return (changed == key);
	}) | rpl::map([=] {
		return boolValue(key);
	});
}

rpl::producer<int> Config::intChanges(const QString &key) {
	return _changes.events() | rpl::filter([=](const QString &changed) {
		return (changed == key);
	}) | rpl::map([=] {
		return intValue(key);
	});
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
