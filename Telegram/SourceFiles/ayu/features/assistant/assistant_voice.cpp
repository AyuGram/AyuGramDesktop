// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/assistant/assistant_voice.h"

#include "crl/crl.h"
#include "media/audio/media_audio_capture.h"

#include <atomic>

namespace Ayu::Assistant {

struct VoicePromptState {
	VoiceSpeechModelLease models;
	VoicePromptAccumulator accumulator;
	VoicePromptCapture::StateCallback stateChanged;
	VoicePromptCapture::ErrorCallback error;
	VoicePromptCapture::ResultCallback result;
	VoiceCaptureRevision revision;
	std::atomic<bool> transcriptionCancelled{ false };
	bool transcribing = false;
	bool ownsCapture = false;
	bool stopRequested = false;
	bool failureReported = false;
};

namespace {

[[nodiscard]] bool Current(const std::shared_ptr<VoicePromptState> &state) {
	return state->revision.valid()
		&& !state->transcriptionCancelled.load();
}

void ReportState(
		const std::shared_ptr<VoicePromptState> &state,
		bool recording,
		bool transcribing) {
	if (Current(state)) {
		state->stateChanged(recording, transcribing);
	}
}

void ReportError(
		const std::shared_ptr<VoicePromptState> &state,
		const QString &text) {
	if (Current(state)) {
		state->error(text);
	}
}

void ReportResult(
		const std::shared_ptr<VoicePromptState> &state,
		Media::Speech::Result result) {
	if (Current(state)) {
		state->result(std::move(result));
	}
}

void FailCapture(
		const std::shared_ptr<VoicePromptState> &state,
		const QString &text) {
	if (!Current(state)) {
		return;
	}
	state->accumulator.fail();
	const auto plan = PrepareVoiceCaptureFailure(
		state->failureReported,
		state->ownsCapture,
		state->stopRequested,
		state->transcribing);
	if (plan.stopCapture) {
		if (const auto capture = ::Media::Capture::instance()) {
			capture->stop();
		}
	}
	state->models.release();
	ReportState(state, false, false);
	if (plan.reportError) {
		ReportError(state, text);
	}
}

void Transcribe(const std::shared_ptr<VoicePromptState> &state) {
	const auto bytes = state->accumulator.buffer().bytes;
	const auto frequency = state->accumulator.buffer().frequency;
	const auto files = state->models.files();
	auto lease = state->models.handoffToWorker();
	crl::async([state, bytes, frequency, files, lease = std::move(lease)]() mutable {
		const auto pcm = VoicePcm16ToSpeechSamples(bytes, frequency);
		const auto models = ReadVoiceSpeechModels(files, std::move(lease));
		auto result = Media::Speech::Recognize(
			models.asr,
			models.vad,
			pcm,
			files.language,
			[=] { return state->transcriptionCancelled.load(); });
		crl::on_main([state, result = std::move(result)]() mutable {
			if (!Current(state)) {
				return;
			}
			state->transcribing = false;
			ReportState(state, false, false);
			ReportResult(state, std::move(result));
		});
	});
}

} // namespace

VoicePromptCapture::~VoicePromptCapture() {
	cancel();
	_owner.reset();
}

bool VoicePromptCapture::active() const {
	return _state && _state->accumulator.recording();
}

bool VoicePromptCapture::transcribing() const {
	return _state && _state->transcribing;
}

void VoicePromptCapture::start(
		Media::Speech::ModelFiles files,
		StateCallback stateChanged,
		ErrorCallback error,
		ResultCallback result) {
	if (active() || transcribing()) {
		error(u"Assistant voice input is already busy."_q);
		return;
	}
	const auto capture = ::Media::Capture::instance();
	if (!capture || !capture->available() || capture->started()) {
		error(u"Microphone capture is unavailable or already in use."_q);
		return;
	}
	cancel();
	_state = std::make_shared<VoicePromptState>();
	_state->models.start(std::move(files));
	_state->stateChanged = std::move(stateChanged);
	_state->error = std::move(error);
	_state->result = std::move(result);
	_state->revision.owner = _owner;
	_state->revision.generationSource = _generationSource;
	_state->revision.generation = ++(*_generationSource);
	_state->accumulator.start();
	_state->ownsCapture = true;
	const auto state = _state;
	StartVoicePromptMicrophone(*capture, [state](::Media::Capture::Chunk chunk) {
		crl::on_main([state, chunk = std::move(chunk)]() mutable {
			if (!Current(state)) {
				return;
			}
			const auto status = state->accumulator.append(
				chunk.samples,
				chunk.frequency);
			if (status != VoiceChunkStatus::Accepted) {
				FailCapture(
					state,
					status == VoiceChunkStatus::TooLong
						? u"Assistant voice input reached its one-minute limit."_q
						: u"Microphone capture used an unexpected format."_q);
			}
		});
	}, [state](::Media::Capture::Error) {
		crl::on_main([state] {
			if (state->ownsCapture) {
				FailCapture(state, u"Microphone capture failed."_q);
			}
		});
	}, _lifetime);
	if (Current(state) && state->accumulator.recording()) {
		ReportState(state, true, false);
	}
}

void VoicePromptCapture::finish() {
	if (!_state || !Current(_state) || !_state->accumulator.finish()) {
		return;
	}
	const auto state = _state;
	state->transcribing = true;
	ReportState(state, false, true);
	if (!Current(state)) {
		return;
	}
	if (const auto capture = ::Media::Capture::instance()) {
		state->stopRequested = true;
		capture->stop([state](::Media::Capture::Result&&) {
			if (!Current(state)) {
				return;
			}
			state->ownsCapture = false;
			const auto completion = state->accumulator.complete();
			if (completion == VoiceCompletion::Transcribe) {
				Transcribe(state);
			} else {
				state->models.release();
				state->transcribing = false;
				ReportState(state, false, false);
				if (completion == VoiceCompletion::Empty) {
					ReportResult(state, Media::Speech::Error::Audio);
				}
			}
		});
	} else {
		state->ownsCapture = false;
		state->transcribing = false;
		state->models.release();
		ReportState(state, false, false);
		ReportError(state, u"Microphone capture is unavailable."_q);
	}
}

void VoicePromptCapture::cancel() {
	if (!_state) {
		return;
	}
	++(*_generationSource);
	const auto state = _state;
	state->transcriptionCancelled.store(true);
	state->accumulator.cancel();
	state->transcribing = false;
	state->models.release();
	if (state->ownsCapture) {
		state->ownsCapture = false;
		if (!state->stopRequested) {
			state->stopRequested = true;
			if (const auto capture = ::Media::Capture::instance()) {
				capture->stop();
			}
		}
	}
	_lifetime.destroy();
	_state.reset();
}

} // namespace Ayu::Assistant
