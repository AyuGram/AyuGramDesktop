/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QByteArray>

namespace Core::Updates {

// The pinned root Ed25519 public key and the built-in key manifest with
// its detached root signature, loaded from AYUGRAM_UPDATE_KEYS_DIR
// at build time. An unconfigured build has no v2 publisher.

[[nodiscard]] QByteArray RootPublicKeyPem();
[[nodiscard]] QByteArray EmbeddedManifest();
[[nodiscard]] QByteArray EmbeddedManifestSignature();

} // namespace Core::Updates
