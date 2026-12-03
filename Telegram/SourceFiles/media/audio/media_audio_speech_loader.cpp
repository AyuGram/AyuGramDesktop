/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/audio/media_audio_speech_loader.h"

#include "media/audio/media_audio_ffmpeg_loader.h"

#include <cstring>

namespace Media::Speech {

std::variant<std::vector<float>, Error> DecodeAudio(
		const Core::FileLocation &file,
		const QByteArray &data,
		const Fn<bool()> &cancelled) {
	if (cancelled()) {
		return Error::Cancelled;
	}
	auto loader = FFMpegLoader(file, data, {}, AudioDecodeTarget::Speech);
	if (!loader.open(0)) {
		return Error::Audio;
	}
	using ReadError = AudioPlayerLoader::ReadError;
	auto samples = std::vector<float>();
	while (!cancelled()) {
		const auto chunk = loader.readMore();
		if (const auto error = std::get_if<ReadError>(&chunk)) {
			if (*error == ReadError::EndOfFile) {
				break;
			} else if (*error == ReadError::Retry || *error == ReadError::RetryNotQueued) {
				continue;
			}
			return Error::Audio;
		}
		const auto bytes = std::get<bytes::const_span>(chunk);
		const auto count = bytes.size() / sizeof(int16);
		if (bytes.size() % sizeof(int16) || count > kMaxSamples - samples.size()) {
			return Error::Audio;
		}
		const auto start = samples.size();
		samples.resize(start + count);
		for (auto i = size_t(0); i != count; ++i) {
			auto sample = int16();
			std::memcpy(&sample, bytes.data() + i * sizeof(sample), sizeof(sample));
			samples[start + i] = sample / 32768.f;
		}
	}
	if (cancelled() || samples.empty()) {
		return cancelled() ? Error::Cancelled : Error::Audio;
	}
	return samples;
}

} // namespace Media::Speech
