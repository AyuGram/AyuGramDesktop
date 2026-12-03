// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "tests/test_named_checks.hpp"

#include "ayu/features/assistant/assistant_voice.h"
#include "rpl/event_stream.h"
#include "base/basic_types.h"

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <initializer_list>
#include <utility>

using namespace Ayu::Assistant;

namespace {

[[nodiscard]] QByteArray Samples16(std::initializer_list<qint16> values) {
	auto result = QByteArray();
	for (const auto value : values) {
		result.append(reinterpret_cast<const char*>(&value), sizeof(value));
	}
	return result;
}

[[nodiscard]] QString CaptureChunksAreBounded() {
	auto buffer = VoiceCaptureBuffer();
	const auto chunk = Samples16({ 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000, 0, 1000, -1000, 2000 });
	if (AppendVoicePcm16(buffer, chunk, 48000, 2) != VoiceChunkStatus::Accepted) {
		return u"short capture chunk rejected"_q;
	}
	if (AppendVoicePcm16(buffer, chunk, 48000, 1) != VoiceChunkStatus::TooLong) {
		return u"capture duration limit was not enforced"_q;
	}
	return {};
}

[[nodiscard]] QString CaptureFrequencyCannotChange() {
	auto buffer = VoiceCaptureBuffer();
	const auto chunk = Samples16({ 1, 2 });
	if (AppendVoicePcm16(buffer, chunk, 48000) != VoiceChunkStatus::Accepted
		|| AppendVoicePcm16(buffer, chunk, 44100) != VoiceChunkStatus::UnexpectedFrequency) {
		return u"frequency change was accepted"_q;
	}
	return {};
}

[[nodiscard]] QString CaptureResamplesToSpeechRate() {
	const auto bytes = Samples16({ 0, 1000, 2000, 3000, 4000, 5000 });
	const auto result = VoicePcm16ToSpeechSamples(bytes, 48000);
	if (result.size() != 2) {
		return u"48 kHz capture was not resampled to 16 kHz"_q;
	}
	if (result[0] != 0.f || result[1] < 0.09f || result[1] > 0.1f) {
		return u"resampled capture values are wrong"_q;
	}
	return {};
}

[[nodiscard]] QString DoubleFinishIsAcceptedOnlyOnce() {
	auto accumulator = VoicePromptAccumulator();
	accumulator.start();
	if (!accumulator.finish()) {
		return u"first finish was rejected"_q;
	}
	if (accumulator.finish()) {
		return u"second finish started a second drain"_q;
	}
	return {};
}

[[nodiscard]] QString FinalChunkBeforeCompletionIsPreserved() {
	auto accumulator = VoicePromptAccumulator();
	accumulator.start();
	const auto first = Samples16({ 100, 200 });
	const auto final = Samples16({ 300, 400 });
	if (accumulator.append(first, 48000) != VoiceChunkStatus::Accepted
		|| !accumulator.finish()
		|| accumulator.append(final, 48000) != VoiceChunkStatus::Accepted) {
		return u"final queued chunk was dropped while draining"_q;
	}
	if (accumulator.complete() != VoiceCompletion::Transcribe) {
		return u"completion barrier did not reach transcription"_q;
	}
	const auto expected = first + final;
	if (accumulator.buffer().bytes != expected) {
		return u"final chunk bytes were not preserved exactly"_q;
	}
	return {};
}

[[nodiscard]] QString CancelledDrainDoesNotComplete() {
	auto accumulator = VoicePromptAccumulator();
	accumulator.start();
	if (accumulator.append(Samples16({ 1, 2 }), 48000) != VoiceChunkStatus::Accepted) {
		return u"initial chunk was rejected"_q;
	}
	if (!accumulator.finish()) {
		return u"finish was rejected"_q;
	}
	accumulator.cancel();
	if (accumulator.append(Samples16({ 3, 4 }), 48000) != VoiceChunkStatus::Inactive) {
		return u"cancelled capture accepted another chunk"_q;
	}
	if (accumulator.complete() != VoiceCompletion::Cancelled) {
		return u"cancelled drain completed transcription"_q;
	}
	return {};
}

[[nodiscard]] QString FailureWhileDrainingAbortsCompletion() {
	auto accumulator = VoicePromptAccumulator();
	accumulator.start();
	if (accumulator.append(Samples16({ 1, 2 }), 48000) != VoiceChunkStatus::Accepted) {
		return u"initial chunk was rejected"_q;
	}
	if (!accumulator.finish()) {
		return u"finish was rejected"_q;
	}
	if (accumulator.append(Samples16({ 3, 4 }), 44100) != VoiceChunkStatus::UnexpectedFrequency) {
		return u"format failure while draining was accepted"_q;
	}
	if (accumulator.complete() != VoiceCompletion::Failed) {
		return u"failed drain reached transcription"_q;
	}
	return {};
}

[[nodiscard]] QString FailureCleanupReleasesCaptureExactlyOnce() {
	auto failureReported = false;
	auto ownsCapture = true;
	auto stopRequested = false;
	auto transcribing = true;
	auto stops = 0;
	auto errors = 0;
	const auto apply = [&] {
		const auto plan = PrepareVoiceCaptureFailure(
			failureReported,
			ownsCapture,
			stopRequested,
			transcribing);
		stops += plan.stopCapture ? 1 : 0;
		errors += plan.reportError ? 1 : 0;
	};
	apply();
	apply();
	if (stops != 1 || errors != 1) {
		return u"capture failure did not stop and report exactly once"_q;
	}
	if (ownsCapture || transcribing) {
		return u"capture failure left ownership or transcribing state active"_q;
	}
	return {};
}

[[nodiscard]] QString FailureDuringDrainDoesNotStopAgain() {
	auto failureReported = false;
	auto ownsCapture = true;
	auto stopRequested = true;
	auto transcribing = true;
	const auto plan = PrepareVoiceCaptureFailure(
		failureReported,
		ownsCapture,
		stopRequested,
		transcribing);
	if (plan.stopCapture) {
		return u"failure during drain requested a second microphone stop"_q;
	}
	if (!plan.reportError || ownsCapture || transcribing) {
		return u"failure during drain did not report and clear state once"_q;
	}
	return {};
}

[[nodiscard]] Media::Speech::ModelFiles LeaseFixtureFiles(
		const QTemporaryDir &dir,
		const QString &name) {
	return {
		.asr = dir.filePath(name + u"-asr.model"_q),
		.vad = dir.filePath(name + u"-vad.model"_q),
		.language = "en",
	};
}

[[nodiscard]] bool WriteLeaseFixtureFile(const QString &path) {
	auto file = QFile(path);
	return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
}

[[nodiscard]] QString SpeechLeaseSurvivesWorkerHandoffUntilCompletion() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return u"could not create speech lease fixture"_q;
	}
	const auto files = LeaseFixtureFiles(dir, u"worker"_q);
	if (!WriteLeaseFixtureFile(files.asr) || !WriteLeaseFixtureFile(files.vad)) {
		return u"could not write leased speech fixture files"_q;
	}
	auto capture = VoiceSpeechModelLease();
	capture.start(files);
	if (!capture.active()
		|| !Media::Speech::SpeechModelFileInUse(files.asr)
		|| !Media::Speech::SpeechModelFileInUse(files.vad)) {
		return u"recording state did not hold ASR and VAD leases"_q;
	}
	auto worker = capture.handoffToWorker();
	if (capture.active()
		|| !worker
		|| !Media::Speech::SpeechModelFileInUse(files.asr)
		|| !Media::Speech::SpeechModelFileInUse(files.vad)) {
		return u"worker handoff did not keep ASR and VAD leases"_q;
	}
	capture.release();
	if (!Media::Speech::SpeechModelFileInUse(files.asr)
		|| !Media::Speech::SpeechModelFileInUse(files.vad)) {
		return u"cancellation released files still used by the worker"_q;
	}
	const auto models = ReadVoiceSpeechModels(files, std::move(worker));
	if (models.asr.isEmpty() || models.vad.isEmpty()) {
		return u"worker could not load leased ASR and VAD files"_q;
	}
	if (Media::Speech::SpeechModelFileInUse(files.asr)
		|| Media::Speech::SpeechModelFileInUse(files.vad)) {
		return u"completed worker kept ASR or VAD lease"_q;
	}
	return {};
}

[[nodiscard]] QString SpeechLeaseReleasesAfterWorkerModelError() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return u"could not create worker error lease fixture"_q;
	}
	const auto files = LeaseFixtureFiles(dir, u"worker-error"_q);
	auto capture = VoiceSpeechModelLease();
	capture.start(files);
	auto worker = capture.handoffToWorker();
	if (!worker) {
		return u"worker error fixture did not hand off a lease"_q;
	}
	const auto models = ReadVoiceSpeechModels(files, std::move(worker));
	if (!models.asr.isEmpty() || !models.vad.isEmpty()) {
		return u"missing worker fixture models unexpectedly loaded"_q;
	}
	if (Media::Speech::SpeechModelFileInUse(files.asr)
		|| Media::Speech::SpeechModelFileInUse(files.vad)) {
		return u"worker model error kept ASR or VAD lease"_q;
	}
	return {};
}

[[nodiscard]] QString SpeechLeaseReleasesInTerminalStatesWhileStateLives() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return u"could not create idle lease fixture"_q;
	}
	const auto files = LeaseFixtureFiles(dir, u"idle"_q);
	{
		auto capture = VoiceSpeechModelLease();
		capture.start(files);
		if (!Media::Speech::SpeechModelFileInUse(files.asr)
			|| !Media::Speech::SpeechModelFileInUse(files.vad)) {
			return u"idle fixture did not lease ASR and VAD"_q;
		}
		capture.release();
		if (Media::Speech::SpeechModelFileInUse(files.asr)
			|| Media::Speech::SpeechModelFileInUse(files.vad)) {
			return u"an idle capture kept a model lease after cleanup"_q;
		}
		capture.start(files);
	}
	if (Media::Speech::SpeechModelFileInUse(files.asr)
		|| Media::Speech::SpeechModelFileInUse(files.vad)) {
		return u"idle capture destruction kept a speech model lease"_q;
	}
	return {};
}

[[nodiscard]] QString DeviceErrorAfterCaptureStart() {
	struct Capture {
		rpl::event_stream<int, QString> updates;
		void start(Fn<void(int)>) {
			updates.fire_done();
		}
		auto updated() {
			return updates.events();
		}
	};
	auto capture = Capture();
	auto lifetime = rpl::lifetime();
	auto errors = 0;
	StartVoicePromptMicrophone(capture, [](int) {}, [&](const QString &) {
		++errors;
	}, lifetime);
	capture.updates.fire_error(u"Device unavailable"_q);
	return (errors == 1) ? QString() : u"The recording lost its device error subscription"_q;
}

[[nodiscard]] QString EmptyInputCompletesAsEmpty() {
	auto accumulator = VoicePromptAccumulator();
	accumulator.start();
	if (!accumulator.finish()) {
		return u"finish was rejected"_q;
	}
	if (accumulator.complete() != VoiceCompletion::Empty) {
		return u"empty input was transcribed"_q;
	}
	return {};
}

[[nodiscard]] QString LifetimeRevisionDetectsCancellationAndDestruction() {
	auto owner = std::make_shared<bool>(true);
	const auto generationSource = std::make_shared<quint64>(1);
	auto revision = VoiceCaptureRevision{
		.owner = owner,
		.generationSource = generationSource,
		.generation = 1,
	};
	if (!revision.valid()) {
		return u"live revision was invalid"_q;
	}
	++(*generationSource);
	if (revision.valid()) {
		return u"cancelled generation remained valid"_q;
	}
	revision.generation = *generationSource;
	if (!revision.valid()) {
		return u"current generation was invalid"_q;
	}
	owner.reset();
	if (revision.valid()) {
		return u"destroyed owner remained valid"_q;
	}
	return {};
}

[[nodiscard]] QString TranscriptPreservesTextEnteredWhileBusy() {
	const auto merged = MergeVoiceTranscript(
		u"  user typed while transcribing  "_q,
		u"  recognized synthetic words  "_q);
	return merged == u"user typed while transcribing\nrecognized synthetic words"_q
		? QString()
		: u"text entered while transcribing was not preserved"_q;
}

} // namespace

int main() {
	using Test::NamedChecks::Check;
	return Test::NamedChecks::Run({
		{ "capture chunks are bounded", &CaptureChunksAreBounded },
		{ "capture frequency cannot change", &CaptureFrequencyCannotChange },
		{ "capture resamples to speech rate", &CaptureResamplesToSpeechRate },
		{ "double finish is accepted only once", &DoubleFinishIsAcceptedOnlyOnce },
		{ "final chunk before completion is preserved", &FinalChunkBeforeCompletionIsPreserved },
		{ "cancelled drain does not complete", &CancelledDrainDoesNotComplete },
		{ "failure while draining aborts completion", &FailureWhileDrainingAbortsCompletion },
		{ "failure cleanup releases capture exactly once", &FailureCleanupReleasesCaptureExactlyOnce },
		{ "failure during drain does not stop again", &FailureDuringDrainDoesNotStopAgain },
		{ "speech lease survives worker handoff until completion", &SpeechLeaseSurvivesWorkerHandoffUntilCompletion },
		{ "speech lease releases after worker model error", &SpeechLeaseReleasesAfterWorkerModelError },
		{ "speech lease releases in terminal states while state lives", &SpeechLeaseReleasesInTerminalStatesWhileStateLives },
		{ "device errors survive capture startup", &DeviceErrorAfterCaptureStart },
		{ "empty input completes as empty", &EmptyInputCompletesAsEmpty },
		{ "lifetime revision detects cancellation and destruction", &LifetimeRevisionDetectsCancellationAndDestruction },
		{ "transcript preserves text entered while busy", &TranscriptPreservesTextEnteredWhileBusy },
	});
}
