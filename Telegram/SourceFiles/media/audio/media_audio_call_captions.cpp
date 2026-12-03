/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/audio/media_audio_call_captions.h"

namespace Media::Speech {

CallCaptionIngress::Lease::Lease(
	std::shared_ptr<CallCaptionIngress> ingress,
	int bytes)
: _ingress(std::move(ingress))
, _bytes(bytes) {
}

CallCaptionIngress::Lease::~Lease() {
	if (_ingress) {
		_ingress->finish(_bytes);
	}
}

int CallCaptionPcmBytes(int frameCount, int frequency, int channels) {
	if (frameCount <= 0
		|| frequency < 8000
		|| frequency > 192000
		|| (channels != 1 && channels != 2)
		|| frameCount > frequency / 4) {
		return 0;
	}
	const auto bytes = size_t(frameCount)
		* size_t(channels)
		* sizeof(int16);
	return (bytes <= size_t(std::numeric_limits<int>::max()))
		? int(bytes)
		: 0;
}

void CallCaptionIngress::setEnabled(bool enabled) {
	const auto was = _enabled.load(std::memory_order_acquire);
	if (was == enabled) {
		return;
	}
	if (enabled) {
		_generation.fetch_add(1, std::memory_order_acq_rel);
		_enabled.store(true, std::memory_order_release);
	} else {
		_enabled.store(false, std::memory_order_release);
		_generation.fetch_add(1, std::memory_order_acq_rel);
	}
}

void CallCaptionIngress::restartGeneration() {
	_generation.fetch_add(1, std::memory_order_acq_rel);
}

bool CallCaptionIngress::enabled() const {
	return _enabled.load(std::memory_order_acquire);
}

uint64 CallCaptionIngress::generation() const {
	return _generation.load(std::memory_order_acquire);
}

CallCaptionIngress::Accept CallCaptionIngress::begin(
		int bytes,
		int frameCount,
		int frequency,
		int channels,
		uint64 &generation) {
	if (!enabled()) {
		_disabled.fetch_add(1, std::memory_order_relaxed);
		return Accept::Disabled;
	}
	const auto expectedBytes = CallCaptionPcmBytes(
		frameCount,
		frequency,
		channels);
	const auto valid = bytes > 0
		&& expectedBytes > 0
		&& bytes == expectedBytes;
	if (!valid) {
		_invalid.fetch_add(1, std::memory_order_relaxed);
		return Accept::Invalid;
	}
	generation = _generation.load(std::memory_order_acquire);
	const auto before = _queuedBytes.fetch_add(bytes, std::memory_order_acq_rel);
	if (before + bytes > kCallCaptionIngressLimit) {
		_queuedBytes.fetch_sub(bytes, std::memory_order_acq_rel);
		_overflow.fetch_add(1, std::memory_order_relaxed);
		return Accept::Overflow;
	}
	_accepted.fetch_add(1, std::memory_order_relaxed);
	return Accept::Accepted;
}

void CallCaptionIngress::finish(int bytes) {
	const auto before = _queuedBytes.fetch_sub(bytes, std::memory_order_acq_rel);
	if (before < bytes) {
		_queuedBytes.store(0, std::memory_order_release);
	}
}

bool CallCaptionIngress::complete(uint64 generation) {
	if (generation == _generation.load(std::memory_order_acquire)) {
		return true;
	}
	_stale.fetch_add(1, std::memory_order_relaxed);
	return false;
}

CallCaptionIngress::Stats CallCaptionIngress::stats() const {
	return {
		.accepted = _accepted.load(std::memory_order_relaxed),
		.disabled = _disabled.load(std::memory_order_relaxed),
		.invalid = _invalid.load(std::memory_order_relaxed),
		.overflow = _overflow.load(std::memory_order_relaxed),
		.stale = _stale.load(std::memory_order_relaxed),
		.queuedBytes = _queuedBytes.load(std::memory_order_acquire),
	};
}

QString LiveTranscriptText(const LiveTranscript &transcript) {
	auto result = transcript.committed.text;
	if (!result.isEmpty() && !transcript.open.text.isEmpty()) {
		result.append(u' ');
	}
	result += transcript.open.text;
	return result;
}

std::shared_ptr<Models> LoadModels(const ModelFiles &files) {
	auto result = std::make_shared<Models>(
		ReadModel(files.asr, kModelLimit),
		ReadModel(files.vad, kVadLimit));
	return result->valid() ? result : nullptr;
}

struct CallCaptions::Implementation {
	struct Source {
		std::unique_ptr<StreamingRecognizer> recognizer;
		std::shared_ptr<std::atomic<uint64>> generation;
		std::chrono::steady_clock::time_point lastActive;
	};

	Implementation(
		not_null<QObject*> context,
		std::shared_ptr<Models> models,
		const QByteArray &languages,
		Fn<void(CallCaption)> updated,
		Fn<void(Error)> error)
	: context(context)
	, models(std::move(models))
	, languages(languages)
	, updated(std::move(updated))
	, error(std::move(error)) {
	}

	not_null<QObject*> context;
	std::shared_ptr<Models> models;
	QByteArray languages;
	Fn<void(CallCaption)> updated;
	Fn<void(Error)> error;
	std::map<uint32, Source> sources;
	bool enabled = false;
};

CallCaptions::CallCaptions(
	not_null<QObject*> context,
	std::shared_ptr<Models> models,
	const QByteArray &languages,
	Fn<void(CallCaption)> updated,
	Fn<void(Error)> error)
: _implementation(std::make_unique<Implementation>(
	context,
	std::move(models),
	languages,
	std::move(updated),
	std::move(error))) {
}

CallCaptions::~CallCaptions() = default;

void CallCaptions::setEnabled(bool enabled) {
	if (_implementation->enabled == enabled) {
		return;
	}
	_implementation->enabled = enabled;
	if (!enabled) {
		clear();
	}
}

bool CallCaptions::enabled() const {
	return _implementation->enabled;
}

void CallCaptions::pushFrame(
		uint32 ssrc,
		const int16 *samples,
		int frameCount,
		int frequency,
		int channels) {
	const auto impl = _implementation.get();
	if (!impl->enabled || !impl->models || !samples || frameCount <= 0
		|| frequency <= 0 || channels <= 0 || channels > 2) {
		return;
	}
	auto source = impl->sources.find(ssrc);
	if (source == impl->sources.end()) {
		if (impl->sources.size() >= kMaxCallCaptionSpeakers) {
			auto oldest = impl->sources.begin();
			for (auto i = impl->sources.begin(); i != impl->sources.end(); ++i) {
				if (i->second.lastActive < oldest->second.lastActive) {
					oldest = i;
				}
			}
			oldest->second.generation->fetch_add(1);
			impl->sources.erase(oldest);
		}
		const auto updated = impl->updated;
		const auto error = impl->error;
		const auto generation = std::make_shared<std::atomic<uint64>>(1);
		const auto current = generation->load();
		auto recognizer = std::make_unique<StreamingRecognizer>(
			impl->context,
			impl->models,
			impl->languages,
			QByteArray(),
			[=](LiveTranscript transcript) {
				const auto text = LiveTranscriptText(transcript);
				if (!text.isEmpty()
					&& generation->load() == current
					&& updated) {
					updated({
						.ssrc = ssrc,
						.text = text,
						.language = QString::fromUtf8(transcript.language),
						.final = transcript.final,
					});
				}
			},
			[=](Error value) {
				if (generation->load() == current && error) {
					error(value);
				}
			});
		if (!recognizer->valid()) {
			if (error) {
				error(Error::Model);
			}
			return;
		}
		source = impl->sources.emplace(ssrc, Implementation::Source{
			.recognizer = std::move(recognizer),
			.generation = generation,
			.lastActive = std::chrono::steady_clock::now(),
		}).first;
	}
	source->second.lastActive = std::chrono::steady_clock::now();
	const auto bytes = CallCaptionPcmBytes(frameCount, frequency, channels);
	if (!bytes) {
		return;
	}
	source->second.recognizer->push16(
		QByteArray(reinterpret_cast<const char*>(samples), bytes),
		frequency,
		channels);
}

void CallCaptions::finish(uint32 ssrc) {
	const auto source = _implementation->sources.find(ssrc);
	if (source != _implementation->sources.end()) {
		source->second.recognizer->finish();
	}
}

void CallCaptions::remove(uint32 ssrc) {
	const auto source = _implementation->sources.find(ssrc);
	if (source != _implementation->sources.end()) {
		source->second.generation->fetch_add(1);
		_implementation->sources.erase(source);
	}
}

void CallCaptions::clear() {
	for (auto &pair : _implementation->sources) {
		pair.second.generation->fetch_add(1);
	}
	_implementation->sources.clear();
}

} // namespace Media::Speech
