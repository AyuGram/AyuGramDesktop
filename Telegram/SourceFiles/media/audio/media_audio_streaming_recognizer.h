/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "media/audio/media_audio_transcription.h"

#include <QtCore/QObject>

namespace Media::Speech {

inline constexpr auto kStreamingInputLimit = 2 * 48000 * int(sizeof(int16));

[[nodiscard]] std::vector<float> ResampleMono16(
	const QByteArray &samples,
	int frequency);
[[nodiscard]] std::vector<float> ResamplePcm16(
	const QByteArray &samples,
	int frequency,
	int channels);

class StreamingRecognizer final {
public:
	StreamingRecognizer(
		not_null<QObject*> context,
		std::shared_ptr<Models> models,
		const QByteArray &languages,
		const QByteArray &startLanguage,
		Fn<void(LiveTranscript)> updated,
		Fn<void(Error)> error);
	~StreamingRecognizer();

	StreamingRecognizer(const StreamingRecognizer &) = delete;
	StreamingRecognizer &operator=(const StreamingRecognizer &) = delete;

	[[nodiscard]] bool valid() const;
	void push16(const QByteArray &samples, int frequency, int channels = 1);
	void finish();
	void cancel();

private:
	struct Implementation;
	const std::unique_ptr<Implementation> _implementation;

};

} // namespace Media::Speech
