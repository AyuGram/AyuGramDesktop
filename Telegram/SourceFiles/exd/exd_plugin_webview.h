// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

namespace Exd::PluginWeb {

void Open(const QString &payload);
[[nodiscard]] bool Owns(int64 id, const QString &owner);
void Eval(int64 id, const QString &script);
void Close(int64 id);
void CloseAll();

} // namespace Exd::PluginWeb
