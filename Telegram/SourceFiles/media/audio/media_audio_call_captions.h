/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "media/audio/media_audio_streaming_recognizer.h"

namespace Media::Speech {

inline constexpr auto kMaxCallCaptionSpeakers = 4;
inline constexpr auto kCallCaptionIngressLimit = 2 * 48000 * 2 * int(sizeof(int16));

class CallCaptionIngress final {
public:
	enum class Accept {
		Accepted,
		Disabled,
		Invalid,
		Overflow,
	};
	struct Stats {
		uint64 accepted = 0;
		uint64 disabled = 0;
		uint64 invalid = 0;
		uint64 overflow = 0;
		uint64 stale = 0;
		int queuedBytes = 0;
	};
	class Lease {
	public:
		Lease(std::shared_ptr<CallCaptionIngress> ingress, int bytes);
		~Lease();

		Lease(const Lease &) = delete;
		Lease &operator=(const Lease &) = delete;
		Lease(Lease &&) = delete;
		Lease &operator=(Lease &&) = delete;

	private:
		std::shared_ptr<CallCaptionIngress> _ingress;
		int _bytes = 0;

	};

	void setEnabled(bool enabled);
	void restartGeneration();
	[[nodiscard]] bool enabled() const;
	[[nodiscard]] uint64 generation() const;
	[[nodiscard]] Accept begin(
		int bytes,
		int frameCount,
		int frequency,
		int channels,
		uint64 &generation);
	void finish(int bytes);
	[[nodiscard]] bool complete(uint64 generation);
	[[nodiscard]] Stats stats() const;

private:
	std::atomic<bool> _enabled = false;
	std::atomic<uint64> _generation = 0;
	std::atomic<int> _queuedBytes = 0;
	std::atomic<uint64> _accepted = 0;
	std::atomic<uint64> _disabled = 0;
	std::atomic<uint64> _invalid = 0;
	std::atomic<uint64> _overflow = 0;
	std::atomic<uint64> _stale = 0;

};

struct CallCaption {
	uint32 ssrc = 0;
	QString text;
	QString language;
	QString speaker;
	bool final = false;
};

class CallCaptions final {
public:
	CallCaptions(
		not_null<QObject*> context,
		std::shared_ptr<Models> models,
		const QByteArray &languages,
		Fn<void(CallCaption)> updated,
		Fn<void(Error)> error);
	~CallCaptions();

	void setEnabled(bool enabled);
	void restartGeneration();
	[[nodiscard]] bool enabled() const;
	void pushFrame(
		uint32 ssrc,
		const int16 *samples,
		int frameCount,
		int frequency,
		int channels);
	void finish(uint32 ssrc);
	void remove(uint32 ssrc);
	void clear();

private:
	struct Implementation;
	const std::unique_ptr<Implementation> _implementation;

};

[[nodiscard]] QString LiveTranscriptText(const LiveTranscript &transcript);
[[nodiscard]] std::shared_ptr<Models> LoadModels(const ModelFiles &files);

} // namespace Media::Speech
