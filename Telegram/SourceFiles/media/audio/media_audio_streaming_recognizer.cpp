/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/audio/media_audio_streaming_recognizer.h"

#include <QMetaObject>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace Media::Speech {
namespace {

struct Task {
	QByteArray samples;
	int frequency = 0;
	int channels = 1;
	bool finish = false;
};

[[nodiscard]] int16 SampleAt(const QByteArray &samples, int index) {
	auto result = int16();
	std::memcpy(&result, samples.constData() + index * sizeof(result), sizeof(result));
	return result;
}

} // namespace

std::vector<float> ResampleMono16(
		const QByteArray &samples,
		int frequency) {
	return ResamplePcm16(samples, frequency, 1);
}

std::vector<float> ResamplePcm16(
		const QByteArray &samples,
		int frequency,
		int channels) {
	const auto frameCount = (channels > 0)
		? samples.size() / int(sizeof(int16) * channels)
		: 0;
	if ((frequency <= 0) || !frameCount
		|| (samples.size() % (sizeof(int16) * channels))) {
		return {};
	}
	const auto mono = [&](int frame) {
		auto sum = 0;
		for (auto channel = 0; channel < channels; ++channel) {
			sum += SampleAt(samples, frame * channels + channel);
		}
		return sum / float(channels * 32768.);
	};
	auto result = std::vector<float>();
	if (frequency == kSampleRate) {
		result.reserve(frameCount);
		for (auto i = 0; i < frameCount; ++i) {
			result.push_back(mono(i));
		}
		return result;
	}
	const auto outputCount = int((int64(frameCount) * kSampleRate) / frequency);
	result.reserve(outputCount);
	for (auto i = 0; i < outputCount; ++i) {
		const auto position = i * float64(frequency) / kSampleRate;
		const auto left = std::max(0, std::min(int(position), int(frameCount) - 1));
		const auto right = std::min(left + 1, int(frameCount) - 1);
		const auto part = position - left;
		result.push_back(mono(left) + (mono(right) - mono(left)) * part);
	}
	return result;
}

struct StreamingRecognizer::Implementation {
	Implementation(
		not_null<QObject*> context,
		std::shared_ptr<Models> models,
		const QByteArray &languages,
		const QByteArray &startLanguage,
		Fn<void(LiveTranscript)> updated,
		Fn<void(Error)> error)
	: context(context)
	, recognition(std::move(models), languages, startLanguage)
	, updated(std::move(updated))
	, error(std::move(error)) {
		if (recognition.valid()) {
			thread = std::thread([this] { process(); });
		}
	}

	~Implementation() {
		cancel();
		if (thread.joinable()) {
			thread.join();
		}
	}

	void post(Fn<void()> callback) {
		QMetaObject::invokeMethod(
			context,
			[callback = std::move(callback)]() mutable { callback(); },
			Qt::QueuedConnection);
	}

	void postUpdate(const LiveTranscript &transcript) {
		if (const auto callback = updated) {
			post([callback, transcript] { callback(transcript); });
		}
	}

	void postError(Error value) {
		if (!terminal.exchange(true)) {
			if (const auto callback = error) {
				post([callback, value] { callback(value); });
			}
		}
	}

	void push(Task task) {
		if (terminal.load()) {
			return;
		}
		{
			auto lock = std::unique_lock(mutex);
			queuedBytes += task.samples.size();
			queue.push_back(std::move(task));
			auto overflow = false;
			while (queuedBytes > kStreamingInputLimit && !queue.empty()) {
				queuedBytes -= queue.front().samples.size();
				queue.pop_front();
				overflow = true;
			}
			if (overflow) {
				terminal = true;
				queue.clear();
				queuedBytes = 0;
			}
		}
		condition.notify_one();
		if (terminal.load()) {
			postError(Error::Audio);
		}
	}

	void finish() {
		push({ .finish = true });
	}

	void cancel() {
		{
			auto lock = std::unique_lock(mutex);
			cancelled = true;
			queue.clear();
			queuedBytes = 0;
		}
		condition.notify_one();
	}

	void process() {
		auto finishing = false;
		while (true) {
			auto task = Task();
			{
				auto lock = std::unique_lock(mutex);
				condition.wait(lock, [&] {
					return cancelled || !queue.empty();
				});
				if (cancelled) {
					return;
				}
				task = std::move(queue.front());
				queuedBytes -= task.samples.size();
				queue.pop_front();
				finishing = task.finish;
			}
			if (!task.finish) {
				const auto samples = ResamplePcm16(task.samples, task.frequency, task.channels);
				const auto result = recognition.push(samples);
				if (const auto update = std::get_if<LiveTranscript>(&result)) {
					postUpdate(*update);
				} else {
					postError(std::get<Error>(result));
					return;
				}
			}
			if (finishing) {
				auto lock = std::unique_lock(mutex);
				const auto empty = queue.empty();
				lock.unlock();
				if (empty) {
					const auto result = recognition.finish();
					if (const auto update = std::get_if<LiveTranscript>(&result)) {
						postUpdate(*update);
					} else {
						postError(std::get<Error>(result));
					}
					return;
				}
			}
		}
	}

	QObject *context;
	LiveRecognition recognition;
	Fn<void(LiveTranscript)> updated;
	Fn<void(Error)> error;
	std::thread thread;
	std::mutex mutex;
	std::condition_variable condition;
	std::deque<Task> queue;
	int queuedBytes = 0;
	std::atomic<bool> terminal = false;
	bool cancelled = false;

};

StreamingRecognizer::StreamingRecognizer(
	not_null<QObject*> context,
	std::shared_ptr<Models> models,
	const QByteArray &languages,
	const QByteArray &startLanguage,
	Fn<void(LiveTranscript)> updated,
	Fn<void(Error)> error)
: _implementation(std::make_unique<Implementation>(
	context,
	std::move(models),
	languages,
	startLanguage,
	std::move(updated),
	std::move(error))) {
}

StreamingRecognizer::~StreamingRecognizer() = default;

bool StreamingRecognizer::valid() const {
	return _implementation->recognition.valid();
}

void StreamingRecognizer::push16(const QByteArray &samples, int frequency, int channels) {
	if ((frequency <= 0) || (channels <= 0) || samples.isEmpty()
		|| (samples.size() % (sizeof(int16) * channels))) {
		_implementation->postError(Error::Audio);
		return;
	}
	_implementation->push({ .samples = samples, .frequency = frequency, .channels = channels });
}

void StreamingRecognizer::finish() {
	_implementation->finish();
}

void StreamingRecognizer::cancel() {
	_implementation->cancel();
}

} // namespace Media::Speech
