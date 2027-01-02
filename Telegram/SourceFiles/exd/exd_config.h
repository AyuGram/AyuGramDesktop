// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

#include <QtCore/QJsonObject>

namespace Exd {

// Plugin engine options, stored in tdata/plugins/engine.json.
class Config final {
public:
	[[nodiscard]] static Config &Instance();

	[[nodiscard]] bool boolValue(const QString &key);
	[[nodiscard]] int intValue(const QString &key);

	void setBool(const QString &key, bool value);
	void setInt(const QString &key, int value);
	void saveNow();

	[[nodiscard]] rpl::producer<bool> boolChanges(const QString &key);
	[[nodiscard]] rpl::producer<int> intChanges(const QString &key);

private:
	Config() = default;

	[[nodiscard]] QJsonValue value(const QString &key);
	void set(const QString &key, QJsonValue value);
	void load();

	QJsonObject _values;
	rpl::event_stream<QString> _changes;
	bool _loaded = false;

};

[[nodiscard]] bool Bool(const QString &key);
[[nodiscard]] int Int(const QString &key);

// The engine has only two sets of phrases for now.
[[nodiscard]] QString Text(const char *russian, const char *english);

} // namespace Exd
