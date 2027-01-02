// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

namespace Exd::MediaFiles {

[[nodiscard]] QByteArray ReadPackets(const QString &path);
[[nodiscard]] QString WritePackets(
	const QString &path,
	const QByteArray &description,
	const QByteArray &data);

} // namespace Exd::MediaFiles
