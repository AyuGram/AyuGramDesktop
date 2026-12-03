// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/assistant/assistant_voice_pcm.h"

#include "media/audio/media_audio_transcription.h"

#include <cstring>
#include <utility>

namespace Ayu::Assistant {

VoiceChunkStatus AppendVoicePcm16(
		VoiceCaptureBuffer &buffer,
		const QByteArray &samples,
		int frequency,
		int maxMilliseconds) {
	if (frequency <= 0 || samples.isEmpty() || (samples.size() % 2)) {
		return VoiceChunkStatus::UnexpectedFrequency;
	}
	if (buffer.frequency && buffer.frequency != frequency) {
		return VoiceChunkStatus::UnexpectedFrequency;
	}
	if (!buffer.frequency) {
		buffer.frequency = frequency;
	}
	const auto maxBytes = qint64(frequency) * maxMilliseconds / 1000 * 2;
	if (qint64(buffer.bytes.size()) + samples.size() > maxBytes) {
		return VoiceChunkStatus::TooLong;
	}
	buffer.bytes += samples;
	return VoiceChunkStatus::Accepted;
}

std::vector<float> VoicePcm16ToSpeechSamples(
		const QByteArray &bytes,
		int frequency) {
	if (frequency <= 0 || bytes.size() < 2) {
		return {};
	}
	const auto inputCount = bytes.size() / 2;
	const auto outputCount = frequency == Media::Speech::kSampleRate
		? int(inputCount)
		: int((int64(inputCount) * Media::Speech::kSampleRate) / frequency);
	auto result = std::vector<float>();
	result.reserve(outputCount);
	const auto ratio = double(frequency) / Media::Speech::kSampleRate;
	for (auto i = 0; i < outputCount; ++i) {
		const auto source = std::min(
			int(inputCount) - 1,
			int(i * ratio));
		auto value = int16();
		std::memcpy(&value, bytes.constData() + source * 2, sizeof(value));
		result.push_back(value / 32768.f);
	}
	return result;
}

VoiceCaptureFailurePlan PrepareVoiceCaptureFailure(
		bool &failureReported,
		bool &ownsCapture,
		bool &stopRequested,
		bool &transcribing) {
	auto result = VoiceCaptureFailurePlan{
		.reportError = !failureReported,
	};
	failureReported = true;
	transcribing = false;
	if (ownsCapture) {
		ownsCapture = false;
		if (!stopRequested) {
			stopRequested = true;
			result.stopCapture = true;
		}
	}
	return result;
}

VoiceSpeechModelData ReadVoiceSpeechModels(
		const Media::Speech::ModelFiles &files,
		Media::Speech::SpeechModelLease lease) {
	auto result = VoiceSpeechModelData{
		.asr = Media::Speech::ReadModel(
			files.asr,
			Media::Speech::kModelLimit),
		.vad = Media::Speech::ReadModel(
			files.vad,
			Media::Speech::kVadLimit),
	};
	lease.reset();
	return result;
}

void VoiceSpeechModelLease::start(Media::Speech::ModelFiles files) {
	_files = std::move(files);
	_lease = Media::Speech::LeaseSpeechModelFiles(_files.asr, _files.vad);
}

const Media::Speech::ModelFiles &VoiceSpeechModelLease::files() const {
	return _files;
}

bool VoiceSpeechModelLease::active() const {
	return _lease != nullptr;
}

Media::Speech::SpeechModelLease VoiceSpeechModelLease::handoffToWorker() {
	return std::move(_lease);
}

void VoiceSpeechModelLease::release() {
	_lease.reset();
}

void VoicePromptAccumulator::start() {
	_buffer = {};
	_phase = Phase::Recording;
}

bool VoicePromptAccumulator::recording() const {
	return _phase == Phase::Recording;
}

bool VoicePromptAccumulator::draining() const {
	return _phase == Phase::Draining;
}

bool VoicePromptAccumulator::failed() const {
	return _phase == Phase::Failed;
}

bool VoicePromptAccumulator::finish() {
	if (!recording()) {
		return false;
	}
	_phase = Phase::Draining;
	return true;
}

VoiceChunkStatus VoicePromptAccumulator::append(
		const QByteArray &samples,
		int frequency) {
	if (!recording() && !draining()) {
		return VoiceChunkStatus::Inactive;
	}
	const auto result = AppendVoicePcm16(_buffer, samples, frequency);
	if (result != VoiceChunkStatus::Accepted) {
		_phase = Phase::Failed;
	}
	return result;
}

void VoicePromptAccumulator::fail() {
	if (_phase != Phase::Cancelled) {
		_phase = Phase::Failed;
	}
}

void VoicePromptAccumulator::cancel() {
	_phase = Phase::Cancelled;
}

VoiceCompletion VoicePromptAccumulator::complete() {
	switch (_phase) {
	case Phase::Draining:
		_phase = Phase::Complete;
		return _buffer.bytes.isEmpty()
			? VoiceCompletion::Empty
			: VoiceCompletion::Transcribe;
	case Phase::Failed:
		return VoiceCompletion::Failed;
	case Phase::Cancelled:
		return VoiceCompletion::Cancelled;
	case Phase::Idle:
	case Phase::Recording:
	case Phase::Complete:
		break;
	}
	return VoiceCompletion::None;
}

const VoiceCaptureBuffer &VoicePromptAccumulator::buffer() const {
	return _buffer;
}

} // namespace Ayu::Assistant
