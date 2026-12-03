/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "media/audio/media_audio_transcription.h"

namespace Core {
class FileLocation;
} // namespace Core

namespace Media::Speech {

[[nodiscard]] std::variant<std::vector<float>, Error> DecodeAudio(
	const Core::FileLocation &file,
	const QByteArray &data,
	const Fn<bool()> &cancelled);

} // namespace Media::Speech
