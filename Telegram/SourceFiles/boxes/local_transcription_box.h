/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "media/audio/media_audio_transcription.h"

#include <memory>

namespace Core {
class FileLocation;
} // namespace Core

namespace Main {
class SessionShow;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

class HistoryItem;
class DocumentData;

namespace Data {
struct FileOrigin;
} // namespace Data

namespace Ui {

class PopupMenu;

[[nodiscard]] bool CanTranscribeOnDevice(HistoryItem *item);
void TranscribeVoiceOnDevice(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);
void AddLocalTranscriptionAction(
	not_null<PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	HistoryItem *item);
void TranscribeLocalFile(
	std::shared_ptr<Main::SessionShow> show,
	Core::FileLocation location,
	QByteArray data,
	Fn<void(Media::Speech::Transcript)> ready,
	Fn<void()> cancelled = nullptr);
[[nodiscard]] Fn<void()> TranscribeDocumentOnDevice(
	std::shared_ptr<Main::SessionShow> show,
	not_null<DocumentData*> document,
	Data::FileOrigin origin,
	Fn<void(Media::Speech::Transcript)> ready,
	Fn<void()> cancelled = nullptr);

} // namespace Ui
