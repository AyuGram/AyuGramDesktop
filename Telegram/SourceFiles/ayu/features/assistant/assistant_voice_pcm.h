// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "base/basic_types.h"
#include "media/audio/media_audio_transcription.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <memory>
#include <vector>

namespace Ayu::Assistant {

inline constexpr auto kVoicePromptMaxMilliseconds = 60 * 1000;

struct VoiceCaptureBuffer {
	QByteArray bytes;
	int frequency = 0;
};

enum class VoiceChunkStatus {
	Accepted,
	UnexpectedFrequency,
	TooLong,
	Inactive,
};

enum class VoiceCompletion {
	None,
	Transcribe,
	Empty,
	Failed,
	Cancelled,
};

[[nodiscard]] VoiceChunkStatus AppendVoicePcm16(
	VoiceCaptureBuffer &buffer,
	const QByteArray &samples,
	int frequency,
	int maxMilliseconds = kVoicePromptMaxMilliseconds);
[[nodiscard]] std::vector<float> VoicePcm16ToSpeechSamples(
	const QByteArray &bytes,
	int frequency);

struct VoiceCaptureFailurePlan {
	bool reportError = false;
	bool stopCapture = false;
};

[[nodiscard]] VoiceCaptureFailurePlan PrepareVoiceCaptureFailure(
	bool &failureReported,
	bool &ownsCapture,
	bool &stopRequested,
	bool &transcribing);

struct VoiceCaptureRevision {
	std::weak_ptr<bool> owner;
	std::shared_ptr<quint64> generationSource;
	quint64 generation = 0;

	[[nodiscard]] bool valid() const {
		return !owner.expired()
			&& generationSource
			&& *generationSource == generation;
	}
};

[[nodiscard]] inline QString MergeVoiceTranscript(
		QString existing,
		QString transcript) {
	existing = existing.trimmed();
	transcript = transcript.trimmed();
	return existing.isEmpty()
		? transcript
		: transcript.isEmpty()
		? existing
		: existing + u"\n"_q + transcript;
}

struct VoiceSpeechModelData {
	QByteArray asr;
	QByteArray vad;
};

[[nodiscard]] VoiceSpeechModelData ReadVoiceSpeechModels(
	const Media::Speech::ModelFiles &files,
	Media::Speech::SpeechModelLease lease);

class VoiceSpeechModelLease final {
public:
	void start(Media::Speech::ModelFiles files);
	[[nodiscard]] const Media::Speech::ModelFiles &files() const;
	[[nodiscard]] bool active() const;
	[[nodiscard]] Media::Speech::SpeechModelLease handoffToWorker();
	void release();

private:

	Media::Speech::ModelFiles _files;
	Media::Speech::SpeechModelLease _lease;
};

class VoicePromptAccumulator final {
public:
	void start();
	[[nodiscard]] bool recording() const;
	[[nodiscard]] bool draining() const;
	[[nodiscard]] bool failed() const;
	[[nodiscard]] bool finish();
	[[nodiscard]] VoiceChunkStatus append(
		const QByteArray &samples,
		int frequency);
	void fail();
	void cancel();
	[[nodiscard]] VoiceCompletion complete();
	[[nodiscard]] const VoiceCaptureBuffer &buffer() const;

private:
	enum class Phase {
		Idle,
		Recording,
		Draining,
		Failed,
		Cancelled,
		Complete,
	};

	VoiceCaptureBuffer _buffer;
	Phase _phase = Phase::Idle;
};

} // namespace Ayu::Assistant
