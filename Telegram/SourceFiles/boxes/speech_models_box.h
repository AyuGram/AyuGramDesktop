/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "media/audio/media_audio_transcription.h"

namespace Main {
class SessionShow;
} // namespace Main

namespace Ui {

class GenericBox;

void ChooseSpeechModel(
	std::shared_ptr<Main::SessionShow> show,
	Fn<void(Media::Speech::ModelFiles)> ready,
	bool reuseInstalled = false,
	Fn<void()> cancelled = nullptr,
	Fn<void(not_null<GenericBox*>)> opened = nullptr);

} // namespace Ui
