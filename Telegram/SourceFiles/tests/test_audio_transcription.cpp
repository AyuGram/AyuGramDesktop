/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "ffmpeg/ffmpeg_frame_generator.h"
#include "media/media_video_encode.h"
#include "media/audio/media_audio_transcription.h"
#include "media/audio/media_audio_streaming_recognizer.h"
#include "media/audio/media_audio_call_captions.h"
#include "media/media_captions.h"
#include "history/view/controls/history_view_dictation.h"
#include "tests/test_named_checks.hpp"

#include <QtCore/QFile>
#include <QtCore/QEventLoop>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <cstring>

namespace {

using namespace Media::Speech;

QString TimedWords() {
	auto transcript = Transcript();
	if (!AppendWords(transcript, R"([{"text":"好","start":0.2,"end":0.4},{"text":"。","join":true,"start":0.4,"end":0.5}])")
		|| !AppendWords(transcript, R"([{"text":"hi","start":0.6,"end":1}])")
		|| transcript.text != QString::fromUtf8("好。 hi") || transcript.words.size() != 3
		|| transcript.words.back() != Word{ 3, 2, 600, 1000 }) {
		return QString::fromLatin1("Incorrect text, word positions or timestamps");
	}
	const auto before = transcript;
	return (!AppendWords(transcript, R"([{"text":"ok","start":1,"end":2},{"text":"bad","start":3,"end":1}])")
		&& !AppendWords(transcript, "{}") && transcript == before)
		? QString() : QString::fromLatin1("Invalid output partially replaced the transcript");
}

QString PlaybackWord() {
	const auto words = std::vector<Word>{
		{ 0, 3, 100, 400 }, { 4, 3, 450, 600 }, { 7, 1, 600, 650 } };
	return (!WordAt(words, 99) && WordAt(words, 100) == &words.front()
		&& !WordAt(words, 400) && WordAt(words, 599) == &words[1]
		&& WordAt(words, 600) == &words.back() && !WordAt(words, 650)
		&& !WordAt({}, 123))
		? QString() : QString::fromLatin1("Incorrect word after a seek or during a pause");
}

QString StreamingResampling() {
	auto stereo = QByteArray();
	const auto append = [&](int16 left, int16 right) {
		stereo.append(reinterpret_cast<const char*>(&left), sizeof(left));
		stereo.append(reinterpret_cast<const char*>(&right), sizeof(right));
	};
	for (auto i = 0; i < 480; ++i) {
		append(int16(i * 10), int16(i * 10));
	}
	const auto mono48 = ResamplePcm16(stereo, 48000, 2);
	auto mono16samples = QByteArray();
	for (auto i = 0; i < 160; ++i) {
		const auto value = int16(i * 100);
		mono16samples.append(reinterpret_cast<const char*>(&value), sizeof(value));
	}
	const auto mono16 = ResampleMono16(mono16samples, 16000);
	return (mono48.size() == 160
		&& std::abs(mono48[0]) < 0.0001
		&& mono48[1] > mono48[0]
		&& mono16.size() == 160
		&& std::abs(mono16[10] - 1000 / 32768.f) < 0.0001
		&& ResamplePcm16(stereo.left(2), 48000, 2).empty())
		? QString() : QString::fromLatin1("PCM channel or rate conversion incorrect");
}

QString CallIngressControl() {
	auto ingress = CallCaptionIngress();
	auto generation = uint64();
	const auto bytes = 4800 * int(sizeof(int16));
	if (ingress.begin(bytes, 4800, 48000, 1, generation)
		!= CallCaptionIngress::Accept::Disabled) {
		return QString::fromLatin1("Disabled ingress accepted audio");
	}
	ingress.setEnabled(true);
	if (ingress.begin(bytes, 4800, 48000, 1, generation)
		!= CallCaptionIngress::Accept::Accepted) {
		return QString::fromLatin1("Enabled ingress rejected valid audio");
	}
	const auto firstGeneration = generation;
	ingress.setEnabled(false);
	ingress.finish(bytes);
	if (ingress.complete(firstGeneration)) {
		return QString::fromLatin1("Pre-disable audio survived a generation change");
	}
	if (ingress.begin(bytes, 4800, 48000, 1, generation)
		!= CallCaptionIngress::Accept::Disabled) {
		return QString::fromLatin1("Audio received while disabled was accepted");
	}
	ingress.setEnabled(true);
	auto ignored = uint64();
	if (ingress.begin(bytes, 4800, 1000, 1, ignored)
		!= CallCaptionIngress::Accept::Invalid) {
		return QString::fromLatin1("Out-of-range audio was accepted");
	}
	auto accepted = 0;
	while (ingress.begin(bytes, 4800, 48000, 1, generation)
		== CallCaptionIngress::Accept::Accepted) {
		++accepted;
	}
	const auto overflowed = accepted > 0;
	for (auto i = 0; i < accepted; ++i) {
		ingress.finish(bytes);
	}
	const auto stats = ingress.stats();
	return (overflowed
		&& stats.accepted == uint64(1 + accepted)
		&& stats.disabled == 2
		&& stats.invalid == 1
		&& stats.overflow == 1
		&& stats.stale == 1
		&& stats.queuedBytes == 0
		&& accepted == kCallCaptionIngressLimit / bytes)
		? QString() : QString::fromLatin1("Ingress counters or bounded queue incorrect");
}


QString DictationCompareAndApply() {
	using namespace HistoryView::Controls;
	auto session = DictationDraftSession();
	auto snapshot = DictationDraftSnapshot{
		.text = { u"hello"_q, {} },
		.cursor = { 5, -1, -1 },
		.generation = 7,
	};
	if (!session.start(snapshot) || !session.active()) {
		return QString::fromLatin1("Dictation capture did not start");
	}
	session.finishCapture();
	auto insertion = DictationInsertion();
	const auto applied = session.apply(snapshot.text, 7, u"dictated"_q, &insertion);
	const auto repeated = session.apply(snapshot.text, 7, u"dictated"_q, nullptr);
	return (applied == DictationApplyResult::Applied
		&& repeated == DictationApplyResult::AlreadyApplied
		&& insertion.text.text == u"hello dictated "_q
		&& insertion.cursorPosition == insertion.text.text.size())
		? QString() : QString::fromLatin1("Dictation compare-and-apply was not exactly-once");
}

QString DictationStaleAndEditedDraft() {
	using namespace HistoryView::Controls;
	const auto snapshotText = TextWithTags{ u"before"_q, {} };
	auto stale = DictationDraftSession();
	if (!stale.start({ snapshotText, { 6, -1, -1 }, 4, false })) {
		return QString::fromLatin1("Stale dictation capture did not start");
	}
	stale.finishCapture();
	if (stale.apply(snapshotText, 5, u"text"_q, nullptr) != DictationApplyResult::Stale) {
		return QString::fromLatin1("Stale dictation generation was accepted");
	}
	if (stale.apply(snapshotText, 4, u"text"_q, nullptr) != DictationApplyResult::Applied) {
		return QString::fromLatin1("A stale probe consumed the current generation");
	}
	auto edited = DictationDraftSession();
	if (!edited.start({ snapshotText, { 6, -1, -1 }, 9, false })) {
		return QString::fromLatin1("Edited dictation capture did not start");
	}
	const auto changedDraft = TextWithTags{ u"before typed"_q, {} };
	edited.finishCapture();
	return (edited.apply(changedDraft, 9, u"text"_q, nullptr)
		== DictationApplyResult::Changed)
		? QString() : QString::fromLatin1("Typing during capture did not block insertion");
}

QString DictationFormattingAndCaptureRestore() {
	using namespace HistoryView::Controls;
	auto snapshot = DictationDraftSnapshot{
		.text = {
			u"xybold"_q,
			{ { 2, 4, u"**"_q } },
		},
		.cursor = { 4, -1, -1 },
		.generation = 1,
	};
	const auto inserted = InsertDictationText(snapshot, u"in"_q);
	const auto tag = inserted.text.tags.isEmpty()
		? TextWithTags::Tag()
		: inserted.text.tags.front();
	auto mode = DictationCaptureMode();
	mode.start(true);
	const auto dictating = mode.active();
	mode.finish();
	const auto restoredAfterFinish = !mode.active();
	mode.start(true);
	mode.reject();
	const auto restoredAfterReject = !mode.active();
	mode.start(false);
	const auto normalUnchanged = !mode.active();
	return (inserted.text.text == u"xybo in ld"_q
		&& tag.offset == 2
		&& tag.length == 8
		&& dictating
		&& restoredAfterFinish
		&& restoredAfterReject
		&& normalUnchanged)
		? QString() : QString::fromLatin1("Insertion formatting or voice-mode restoration incorrect");
}


bool WriteFixtureFile(const QString &path, const QByteArray &bytes = "x") {
	auto file = QFile(path);
	return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QString SpeechModelMissingAndCorruptManifest() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return QString::fromLatin1("Could not create model deletion fixture");
	}
	const auto asr = u"100-1"_q;
	const auto vad = u"200-1"_q;
	const auto asrPath = dir.filePath(asr);
	const auto vadPath = dir.filePath(vad);
	if (!WriteFixtureFile(asrPath) || !WriteFixtureFile(vadPath)) {
		return QString::fromLatin1("Could not write model deletion fixture");
	}
	const auto unshared = DeleteSpeechModel(dir.path(), asr, vad, u"en"_q, {
		.asrConfirmedUnshared = true,
		.noOtherInstalledAsr = true,
	});
	if (unshared.status != SpeechModelDeleteStatus::Deleted
		|| !unshared.asrRemoved || !unshared.vadRemoved
		|| QFileInfo::exists(asrPath) || QFileInfo::exists(vadPath)) {
		return QString::fromLatin1("Missing manifest blocked confirmed unshared deletion");
	}
	const auto compressed = QByteArray::fromHex("1f8b0800000000000203cb48cdc9c9070086a6103605000000");
	const auto archive = dir.filePath(u"redownload.gz"_q);
	if (!WriteFixtureFile(archive, compressed)
		|| !UnpackModel(archive, asrPath, 128, [] { return false; })
		|| ReadModel(asrPath, 5) != "hello") {
		return QString::fromLatin1("Model could not be redownloaded after deletion");
	}
	if (!WriteFixtureFile(vadPath)
		|| !WriteFixtureFile(dir.filePath(u"usage.json"_q), "{")) {
		return QString::fromLatin1("Could not corrupt usage metadata");
	}
	const auto corrupted = DeleteSpeechModel(dir.path(), asr, vad, u"en"_q, {
		.noOtherInstalledAsr = true,
	});
	const auto corruptKept = corrupted.status == SpeechModelDeleteStatus::MetadataError
		&& corrupted.usageState == SpeechModelUsageState::Malformed
		&& QFileInfo::exists(asrPath) && QFileInfo::exists(vadPath);
	if (!corruptKept) {
		return QString::fromLatin1("Corrupt manifest authorized potentially shared deletion");
	}
	auto oversize = QByteArray(kSpeechModelUsageLimit + 1, 'x');
	oversize[0] = '{';
	oversize[oversize.size() - 1] = '}';
	if (!WriteFixtureFile(dir.filePath(u"usage.json"_q), oversize)) {
		return QString::fromLatin1("Could not write oversize metadata");
	}
	const auto large = DeleteSpeechModel(dir.path(), asr, vad, u"en"_q, {
		.noOtherInstalledAsr = true,
	});
	return (large.status == SpeechModelDeleteStatus::MetadataError
		&& large.usageState == SpeechModelUsageState::Oversize
		&& QFileInfo::exists(asrPath) && QFileInfo::exists(vadPath))
		? QString() : QString::fromLatin1("Oversize manifest authorized potentially shared deletion");
}

QString SpeechModelSharedActiveVad() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return QString::fromLatin1("Could not create shared model fixture");
	}
	const auto asrA = u"100-1"_q;
	const auto asrB = u"101-1"_q;
	const auto vad = u"200-1"_q;
	for (const auto &key : { asrA, asrB, vad }) {
		if (!WriteFixtureFile(dir.filePath(key))) {
			return QString::fromLatin1("Could not write shared model fixture");
		}
	}
	if (!RegisterSpeechModelUsage(dir.path(), asrA, vad, u"en"_q)
		|| !RegisterSpeechModelUsage(dir.path(), asrB, vad, u"hi"_q)) {
		return QString::fromLatin1("Could not register shared model usage");
	}
	const auto deletion = DeleteSpeechModel(dir.path(), asrA, vad, u"en"_q, {
		.activeAsr = asrB,
		.activeVad = vad,
		.asrConfirmedUnshared = true,
		.noOtherInstalledAsr = false,
	});
	return (deletion.asrRemoved
		&& !deletion.vadRemoved
		&& deletion.vadUsers == QStringList{ u"hi"_q }
		&& !QFileInfo::exists(dir.filePath(asrA))
		&& QFileInfo::exists(dir.filePath(asrB))
		&& QFileInfo::exists(dir.filePath(vad)))
		? QString() : QString::fromLatin1("Shared active VAD was removed or ASR retained");
}

QString SpeechModelActiveKeysIndependent() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return QString::fromLatin1("Could not create active-key fixture");
	}
	const auto asr = u"100-1"_q;
	const auto vad = u"200-1"_q;
	if (!WriteFixtureFile(dir.filePath(asr)) || !WriteFixtureFile(dir.filePath(vad))
		|| !RegisterSpeechModelUsage(dir.path(), asr, vad, u"en"_q)) {
		return QString::fromLatin1("Could not initialize active-key fixture");
	}
	const auto deletion = DeleteSpeechModel(dir.path(), asr, vad, u"en"_q, {
		.activeAsr = asr,
		.asrConfirmedUnshared = true,
		.noOtherInstalledAsr = true,
	});
	return (!deletion.asrRemoved
		&& deletion.vadRemoved
		&& QFileInfo::exists(dir.filePath(asr))
		&& !QFileInfo::exists(dir.filePath(vad)))
		? QString() : QString::fromLatin1("Active ASR key was removed or independent VAD retained");
}

QString SpeechModelMetadataWriteFailure() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return QString::fromLatin1("Could not create metadata failure fixture");
	}
	const auto asr = u"100-1"_q;
	const auto vad = u"200-1"_q;
	if (!WriteFixtureFile(dir.filePath(asr)) || !WriteFixtureFile(dir.filePath(vad))
		|| !RegisterSpeechModelUsage(dir.path(), asr, vad, u"en"_q)) {
		return QString::fromLatin1("Could not initialize metadata failure fixture");
	}
	const auto writable = QFile::permissions(dir.path());
	if (!QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::ExeOwner)) {
		return QString::fromLatin1("Could not restrict metadata fixture");
	}
	const auto deletion = DeleteSpeechModel(dir.path(), asr, vad, u"en"_q, {
		.asrConfirmedUnshared = true,
		.noOtherInstalledAsr = true,
	});
	QFile::setPermissions(dir.path(), writable);
	return (deletion.status == SpeechModelDeleteStatus::MetadataError
		&& deletion.metadataError
		&& !deletion.asrRemoved && !deletion.vadRemoved
		&& QFileInfo::exists(dir.filePath(asr))
		&& QFileInfo::exists(dir.filePath(vad)))
		? QString() : QString::fromLatin1("Metadata write failure authorized deletion");
}

QString SpeechModelPartialUnlinkFailure() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return QString::fromLatin1("Could not create unlink failure fixture");
	}
	const auto file = dir.filePath(u"100-1"_q);
	const auto directory = dir.filePath(u"101-1"_q);
	if (!WriteFixtureFile(file) || !QDir().mkpath(directory)) {
		return QString::fromLatin1("Could not initialize unlink failure fixture");
	}
	const auto removal = RemoveSpeechModelFiles({ file, directory });
	return (!removal.success
		&& removal.partial
		&& !QFileInfo::exists(file)
		&& QFileInfo::exists(directory))
		? QString() : QString::fromLatin1("Partial unlink failure was not distinguished");
}

QString DictationReplacementAndFinishRouting() {
	using namespace HistoryView::Controls;
	const auto bold = u"**"_q;
	const auto replace = [&](int from, int till, const QString &transcript) {
		return InsertDictationText({
			.text = { u"hello"_q, { { 0, 5, bold } } },
			.cursor = { till, from, till },
		}, transcript).text;
	};
	const auto replaced = replace(0, 2, u"next"_q);
	const auto prefixTag = replaced.tags.isEmpty()
		? TextWithTags::Tag()
		: replaced.tags.front();
	const auto suffixReplaced = replace(3, 5, u"end"_q);
	const auto middleReplaced = replace(1, 4, u"X"_q);
	const auto replaceTagged = [&](const QString &id) {
		return InsertDictationText({
			.text = { u"hello"_q, { { 0, 5, id } } },
			.cursor = { 2, 0, 2 },
		}, u"next"_q).text;
	};
	auto semanticPreserved = true;
	for (const auto &id : {
			u"https://example.com"_q,
			u"mention://1.2:3"_q,
			u"custom-emoji://123"_q }) {
		const auto result = replaceTagged(id);
		semanticPreserved = semanticPreserved
			&& result.text == u"next llo"_q
			&& result.tags.size() == 1
			&& result.tags.front().offset == 5
			&& result.tags.front().length == 3;
	}
	auto mode = DictationCaptureMode();
	mode.start(true);
	const auto dictationImmediate = mode.sendImmediately(true);
	const auto dictationBlocksListen = mode.blocksOrdinaryListenSend();
	const auto finish = mode.prepareFinish(true);
	mode.finish();
	const auto lateAccepted = mode.settle(finish);
	const auto duplicateRejected = !mode.settle(finish);
	mode.start(false);
	const auto staleRejected = !mode.settle(finish);
	const auto voice = mode.prepareFinish(true);
	const auto voiceAccepted = !voice.dictation && mode.settle(voice);
	const auto voiceUsesPaidListen = !mode.sendImmediately(true);
	const auto voiceSendsDirectlyWithoutPaid = mode.sendImmediately(false);
	const auto voiceAllowsListen = !mode.blocksOrdinaryListenSend();
	return (replaced.text == u"next llo"_q
		&& prefixTag.offset == 0
		&& prefixTag.length == 8
		&& suffixReplaced.text == u"hel end "_q
		&& suffixReplaced.tags.size() == 1
		&& suffixReplaced.tags.front().offset == 0
		&& suffixReplaced.tags.front().length == 8
		&& middleReplaced.text == u"h X o"_q
		&& middleReplaced.tags.size() == 1
		&& middleReplaced.tags.front().offset == 0
		&& middleReplaced.tags.front().length == 5
		&& semanticPreserved
		&& finish.dictation
		&& lateAccepted
		&& duplicateRejected
		&& staleRejected
		&& voiceAccepted
		&& dictationImmediate
		&& dictationBlocksListen
		&& voiceUsesPaidListen
		&& voiceSendsDirectlyWithoutPaid
		&& voiceAllowsListen)
		? QString() : QString::fromLatin1("Replacement offsets or finish routing incorrect");
}

QString CallIngressLeaseExactlyOnce() {
	auto ingress = std::make_shared<CallCaptionIngress>();
	ingress->setEnabled(true);
	auto generation = uint64();
	const auto bytes = 4800 * int(sizeof(int16));
	if (ingress->begin(bytes, 4800, 48000, 1, generation)
		!= CallCaptionIngress::Accept::Accepted) {
		return QString::fromLatin1("Lease fixture audio was not accepted");
	}
	ingress->finish(bytes);
	auto owners = std::vector<std::shared_ptr<CallCaptionIngress::Lease>>();
	auto accepted = 0;
	while (ingress->begin(bytes, 4800, 48000, 1, generation)
		== CallCaptionIngress::Accept::Accepted) {
		owners.push_back(std::make_shared<CallCaptionIngress::Lease>(ingress, bytes));
		++accepted;
	}
	const auto boundedWhileOwnersLive = accepted == kCallCaptionIngressLimit / bytes
		&& ingress->stats().overflow == 1
		&& ingress->stats().queuedBytes == kCallCaptionIngressLimit;
	owners.clear();
	return (boundedWhileOwnersLive
		&& ingress->stats().queuedBytes == 0)
		? QString() : QString::fromLatin1("Ingress lease backpressure or exactly-once completion incorrect");
}

QString MultilingualModelUsage() {
	auto dir = QTemporaryDir();
	const auto asr = u"100-1"_q;
	const auto vad = u"200-1"_q;
	const auto languages = u"uz-Latn,uz-Latin-Russian,uz-Cyrl"_q;
	if (!dir.isValid() || !WriteFixtureFile(dir.filePath(asr))
		|| !WriteFixtureFile(dir.filePath(vad))
		|| !RegisterSpeechModelUsage(dir.path(), asr, vad, languages)) {
		return u"Could not register multilingual model"_q;
	}
	for (const auto &language : languages.split(u',')) {
		const auto removed = DeleteSpeechModel(dir.path(), asr, vad, language, {});
		if (removed.metadataError
			|| QFileInfo::exists(dir.filePath(asr)) != (language != u"uz-Cyrl")) {
			return u"Shared language pack usage was not preserved"_q;
		}
	}
	if (!WriteFixtureFile(dir.filePath(asr)) || !WriteFixtureFile(dir.filePath(vad))
		|| !RegisterSpeechModelUsage(dir.path(), asr, vad, languages)) {
		return u"Could not reselect multilingual model"_q;
	}
	const auto removed = DeleteSpeechModel(dir.path(), asr, vad, languages, {});
	if (removed.metadataError || QFileInfo::exists(dir.filePath(asr))
		|| QFileInfo::exists(dir.filePath(vad))) {
		return u"Removing the Auto row did not remove the idle pack"_q;
	}
	return {};
}

QString SpeechModelLeaseProtectsDeletion() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return QString::fromLatin1("Could not create lease fixture");
	}
	const auto asr = u"100-1"_q;
	const auto vad = u"200-1"_q;
	const auto asrPath = dir.filePath(asr);
	const auto vadPath = dir.filePath(vad);
	if (!WriteFixtureFile(asrPath) || !WriteFixtureFile(vadPath)
		|| !RegisterSpeechModelUsage(dir.path(), asr, vad, u"en"_q)) {
		return QString::fromLatin1("Could not initialize lease fixture");
	}
	{
		const auto lease = LeaseSpeechModelFiles(asrPath, vadPath);
		if (!SpeechModelFileInUse(asrPath) || !SpeechModelFileInUse(vadPath)) {
			return QString::fromLatin1("Model lease was not visible to deletion");
		}
		const auto active = DeleteSpeechModel(dir.path(), asr, vad, u"en"_q, {
			.activeAsr = asr,
			.activeVad = vad,
			.asrConfirmedUnshared = true,
			.noOtherInstalledAsr = true,
		});
		if (active.status != SpeechModelDeleteStatus::Active
			|| !QFileInfo::exists(asrPath) || !QFileInfo::exists(vadPath)) {
			return QString::fromLatin1("Active leased model files were not protected");
		}
	}
	const auto idle = DeleteSpeechModel(dir.path(), asr, vad, u"en"_q, {
		.asrConfirmedUnshared = true,
		.noOtherInstalledAsr = true,
	});
	return (idle.status == SpeechModelDeleteStatus::Deleted
		&& !SpeechModelFileInUse(asrPath)
		&& !QFileInfo::exists(asrPath)
		&& !QFileInfo::exists(vadPath))
		? QString() : QString::fromLatin1("Idle final selected model could not be deleted");
}

QString LanguageSelectionValidation() {
	const auto supported = std::vector<QByteArray>{ "en", "ru", "uk" };
	return (LanguageSelectionSupported({}, supported)
		&& LanguageSelectionSupported("en", supported)
		&& LanguageSelectionSupported("en,ru", supported)
		&& LanguageSelectionSupported("en,zz", supported)
		&& !LanguageSelectionSupported("zz", supported)
		&& !LanguageSelectionSupported("en,,ru", supported)
		&& !LanguageSelectionSupported({}, {}))
		? QString() : QString::fromLatin1("Language autodetection selection validation incorrect");
}

QString EncodedCaptionPixels() {
	auto dir = QTemporaryDir();
	if (!dir.isValid()) {
		return QString::fromLatin1("Could not create encoded caption fixture");
	}
	auto transcript = Transcript{
		.text = u"before inside after"_q,
		.words = {
			{ 0, 6, 100, 400 },
			{ 7, 6, 1200, 1500 },
			{ 14, 5, 2600, 2900 },
		},
	};
	const auto track = TrimCaptionTrack(BuildCaptionTrack(transcript), 1000, 2100);
	const auto ffmpeg = QStandardPaths::findExecutable(u"ffmpeg"_q);
	const auto source = dir.filePath(u"source.mp4"_q);
	if (ffmpeg.isEmpty() || QProcess::execute(ffmpeg, {
		u"-v"_q, u"error"_q, u"-y"_q,
		u"-f"_q, u"lavfi"_q, u"-i"_q, u"color=c=navy:s=320x180:r=10:d=2"_q,
		u"-c:v"_q, u"libx264"_q, u"-pix_fmt"_q, u"yuv420p"_q, source,
	}) != 0) {
		return u"Could not generate the story source video"_q;
	}
	auto composer = Media::Encode::StillComposer({
		Media::Encode::AnimatedEntity{
			.kind = Media::Encode::AnimatedEntity::Kind::Webm,
			.path = source,
			.geometry = QRectF(0, 0, 320, 180),
			.captions = track,
			.from = 1000,
			.till = 2000,
		},
	}, [](const Media::Encode::AnimatedEntity &entity) {
		return std::make_unique<FFmpeg::FrameGenerator>(entity.path);
	});
	const auto brightPixels = [](const QImage &image) {
		auto result = 0;
		for (auto y = image.height() * 3 / 4; y < image.height(); ++y) {
			for (auto x = 0; x < image.width(); ++x) {
				const auto color = QColor::fromRgba(image.pixel(x, y));
				result += (color.red() > 120 && color.green() > 120 && color.blue() > 120) ? 1 : 0;
			}
		}
		return result;
	};
	for (auto frame = 0; frame < 50; ++frame) {
		auto image = QImage(320, 180, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::black);
		auto painter = QPainter(&image);
		composer.paint(&painter, frame * 100);
		painter.end();
		if (!image.save(dir.filePath(QString::fromLatin1("frame%1.png").arg(frame, 2, 10, QLatin1Char('0'))))) {
			return QString::fromLatin1("Could not write caption frames");
		}
	}
	const auto video = dir.filePath(u"captioned.mp4"_q);
	if (ffmpeg.isEmpty()
		|| QProcess::execute(ffmpeg, {
			u"-v"_q, u"error"_q, u"-y"_q,
			u"-framerate"_q, u"10"_q,
			u"-i"_q, dir.filePath(u"frame%02d.png"_q),
			u"-c:v"_q, u"libx264"_q,
			u"-pix_fmt"_q, u"yuv420p"_q,
			video,
		}) != 0
		|| !QFileInfo::exists(video)) {
		return QString::fromLatin1("ffmpeg did not encode the caption fixture");
	}
	if (QProcess::execute(ffmpeg, {
		u"-v"_q, u"error"_q, u"-y"_q,
		u"-i"_q, video,
		dir.filePath(u"decoded%02d.png"_q),
	}) != 0) {
		return QString::fromLatin1("ffmpeg did not decode the caption fixture");
	}
	const auto before = QImage(dir.filePath(u"decoded02.png"_q));
	const auto inside = QImage(dir.filePath(u"decoded04.png"_q));
	const auto gap = QImage(dir.filePath(u"decoded10.png"_q));
	const auto looped = QImage(dir.filePath(u"decoded14.png"_q));
	const auto partial = QImage(dir.filePath(u"decoded44.png"_q));
	if (inside.isNull() || inside.pixelColor(10, 10).blue() < 80) {
		return u"The export compositor did not draw the source video"_q;
	}
	const auto beforePixels = before.isNull() ? -1 : brightPixels(before);
	const auto insidePixels = inside.isNull() ? -1 : brightPixels(inside);
	const auto gapPixels = gap.isNull() ? -1 : brightPixels(gap);
	const auto loopedPixels = looped.isNull() ? -1 : brightPixels(looped);
	const auto partialPixels = partial.isNull() ? -1 : brightPixels(partial);
	return (!before.isNull()
		&& !inside.isNull()
		&& !gap.isNull()
		&& !looped.isNull()
		&& !partial.isNull()
		&& insidePixels > 30
		&& insidePixels > beforePixels * 4 + 20
		&& insidePixels > gapPixels * 4 + 20
		&& loopedPixels > beforePixels * 4 + 20
		&& loopedPixels > gapPixels * 4 + 20
		&& partialPixels > beforePixels * 4 + 20
		&& partialPixels > gapPixels * 4 + 20)
		? QString() : u"Encoded MP4 pixels do not repeat trim captions: %1/%2/%3/%4/%5"_q
			.arg(beforePixels).arg(insidePixels).arg(gapPixels)
			.arg(loopedPixels).arg(partialPixels);
}

QString InvalidOrCancelled() {
	const auto pcm = std::array<float, 1600>{};
	const auto cancelled = Recognize({}, {}, pcm, "en", [] { return true; });
	const auto invalid = Recognize("corrupt", "corrupt", pcm, "en", [] { return false; });
	return (cancelled == Result(Error::Cancelled) && invalid == Result(Error::Model))
		? QString() : QString::fromLatin1("Unexpected recognition result");
}

QString HelloCaptionTrack() {
	auto transcript = Transcript{
		.text = u"Hello world."_q,
		.words = {
			{ 0, 5, 200, 500 },
			{ 6, 6, 560, 900 },
		},
	};
	const auto track = BuildCaptionTrack(transcript);
	return (track.segments.size() == 1
		&& CaptionTextAt(track, 199).isEmpty()
		&& CaptionTextAt(track, 200) == u"Hello world."_q
		&& CaptionTextAt(track, 300) == u"Hello world."_q
		&& CaptionTextAt(track, 899) == u"Hello world."_q
		&& CaptionTextAt(track, 1199) == u"Hello world."_q
		&& CaptionTextAt(track, 1200).isEmpty()
		&& CaptionTextAt(track, 250) == CaptionTextAt(track, 200))
		? QString() : QString::fromLatin1("Hello world seek timing or text mismatch");
}

QString CaptionGapsAndOverlap() {
	auto transcript = Transcript{
		.text = u"one two three"_q,
		.words = {
			{ 0, 3, 100, 200 },
			{ 4, 3, 180, 300 },
			{ 8, 5, 2000, 2400 },
		},
	};
	const auto track = BuildCaptionTrack(transcript);
	if (track.segments.size() != 2) {
		return QString::fromLatin1("Overlapping opening words or the pause split incorrectly");
	}
	const auto &first = track.segments.front();
	const auto &second = track.segments.back();
	return (first.from == 100
		&& first.till <= second.from
		&& first.text == u"one two"_q
		&& second.text == u"three"_q
		&& CaptionTextAt(track, 600).isEmpty()
		&& CaptionTextAt(track, 2100) == u"three"_q)
		? QString() : QString::fromLatin1("Pause does not clear captions or overlap is unstable");
}

QString Utf16CaptionWords() {
	auto transcript = Transcript{
		.text = QString::fromUtf8("好。 hi"),
		.words = {
			{ 0, 1, 200, 400 },
			{ 1, 1, 400, 500 },
			{ 3, 2, 600, 1000 },
		},
	};
	const auto track = BuildCaptionTrack(transcript);
	return (track.segments.size() == 1
		&& track.segments.front().text == QString::fromUtf8("好。 hi")
		&& track.segments.front().words.size() == 3
		&& track.segments.front().words[2].offset == 3)
		? QString() : QString::fromLatin1("Caption UTF-16 offsets mismatch");
}

QString EditedCaptionRetime() {
	auto transcript = Transcript{
		.text = u"short caption"_q,
		.words = {
			{ 0, 5, 1000, 1200 },
			{ 6, 7, 1250, 1600 },
		},
	};
	auto track = BuildCaptionTrack(transcript);
	if (track.segments.size() != 1 || !EditCaptionSegment(track, 0, u"a much longer caption"_q)) {
		return QString::fromLatin1("Caption edit rejected");
	}
	const auto &segment = track.segments.front();
	return (segment.edited
		&& segment.text == u"a much longer caption"_q
		&& segment.from == 1000
		&& segment.till == 1900
		&& segment.words.size() == 4
		&& segment.words.front().from == 1000
		&& segment.words.back().till == 1900
		&& CaptionTextAt(track, 1500) == u"a much longer caption"_q)
		? QString() : QString::fromLatin1("Edited caption timing was not preserved");
}

QString TrimmedCaptionTrack() {
	auto transcript = Transcript{
		.text = u"before inside after"_q,
		.words = {
			{ 0, 6, 100, 400 },
			{ 7, 6, 1200, 1500 },
			{ 14, 5, 2600, 2900 },
		},
	};
	const auto trimmed = TrimCaptionTrack(BuildCaptionTrack(transcript), 1000, 2100);
	return (trimmed.segments.size() == 1
		&& trimmed.segments.front().from == 200
		&& trimmed.segments.front().text == u"inside"_q
		&& CaptionTextAt(trimmed, 200) == u"inside"_q
		&& CaptionTextAt(trimmed, 1000).isEmpty())
		? QString() : QString::fromLatin1("Trim offsets or bounds mismatch");
}

QString CaptionSerializationRoundTrip() {
	auto transcript = Transcript{
		.text = u"serialize me"_q,
		.words = {
			{ 0, 9, 100, 500 },
			{ 10, 2, 600, 800 },
		},
	};
	auto track = BuildCaptionTrack(transcript);
	const auto edited = EditCaptionSegment(track, 0, u"edited caption"_q);
	const auto parsed = ParseCaptionTrack(SerializeCaptionTrack(track));
	return (edited && (parsed == track))
		? QString() : QString::fromLatin1("Caption serialization round trip mismatch");
}


QString LiveEventParsing() {
	auto live = LiveTranscript();
	const auto first = R"([{"type":"commit","words":[{"text":"Hello,","start":0.1,"end":0.4}]},{"type":"partial","open":[{"text":"wor","start":0.5,"end":0.7}],"tail":[]},{"type":"language","lang":"en"}])";
	const auto second = R"([{"type":"partial","open":[{"text":"world","start":0.5,"end":0.9}],"tail":[]},{"type":"eou","at":1.2,"p":0.87}])";
	const auto before = live;
	if (!AppendLiveEvents(live, first) || !AppendLiveEvents(live, second)) {
		return QString::fromLatin1("Valid live events rejected");
	}
	const auto unchanged = (live == before);
	return (!unchanged
		&& live.committed.text == u"Hello,"_q
		&& live.open.text == u"world"_q
		&& live.open.words.size() == 1
		&& live.open.words.front().from == 500
		&& live.language == "en"
		&& live.endOfTurn
		&& (live.endOfTurnProbability > .86)
		&& !AppendLiveEvents(live, "{}")
		&& live.open.text == u"world"_q)
		? QString() : QString::fromLatin1("Live events were not appended or replaced correctly");
}

QString InvalidLiveSession() {
	auto models = std::make_shared<Models>("corrupt", "corrupt");
	const auto session = LiveRecognition(models, "en", "en");
	return (!models->valid() && !session.valid())
		? QString() : QString::fromLatin1("Invalid live model accepted");
}

QString CaptionPaintingPixels() {
	auto transcript = Transcript{
		.text = u"Hello world."_q,
		.words = {
			{ 0, 5, 200, 500 },
			{ 6, 6, 560, 900 },
		},
	};
	const auto track = BuildCaptionTrack(transcript);
	const auto render = [&](int64 position) {
		auto image = QImage(320, 180, QImage::Format_ARGB32_Premultiplied);
		image.fill(Qt::black);
		auto painter = QPainter(&image);
		Media::Captions::Paint(
			&painter,
			QRectF(image.rect()),
			CaptionTextAt(track, position));
		return image;
	};
	const auto inside = render(300);
	const auto gap = render(100);
	const auto backward = render(250);
	const auto countDifferent = [&](const QImage &a, const QImage &b) {
		auto result = 0;
		for (auto y = 0; y < a.height(); ++y) {
			for (auto x = 0; x < a.width(); ++x) {
				result += (a.pixel(x, y) != b.pixel(x, y)) ? 1 : 0;
			}
		}
		return result;
	};
	return (countDifferent(inside, gap) > 100
		&& countDifferent(inside, backward) == 0
		&& render(1200) == gap)
		? QString() : QString::fromLatin1("Caption pixels did not follow the timed track");
}

QByteArray ReadFile(const char *path) {
	auto file = QFile(QString::fromLocal8Bit(path));
	return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QString ModelDownloadIntegrity() {
	auto dir = QTemporaryDir();
	const auto gz = dir.filePath(QString::fromLatin1("weights.gz"));
	const auto installed = dir.filePath(QString::fromLatin1("weights"));
	auto input = QFile(gz);
	const auto compressed = QByteArray::fromHex("1f8b0800000000000203cb48cdc9c9070086a6103605000000");
	if (!input.open(QIODevice::WriteOnly) || input.write(compressed) != compressed.size()) {
		return QString::fromLatin1("Could not create fixture");
	}
	input.close();
	const auto run = [&](int limit, bool stopped = false) {
		return UnpackModel(gz, installed, limit, [=] { return stopped; });
	};
	if (!run(128) || ReadModel(installed, 5) != "hello"
		|| !ReadModel(installed, 4).isEmpty() || run(4) || run(128, true)) {
		return QString::fromLatin1("Size limits or cancellation failed");
	}
	const auto rejected = [&](const QByteArray &bytes, int limit) {
		if (!input.open(QIODevice::WriteOnly | QIODevice::Truncate)
			|| input.write(bytes) != bytes.size()) {
			return false;
		}
		input.close();
		return !run(limit) && ReadModel(installed, 5) == "hello";
	};
	const auto expansion = QByteArray::fromHex("1f8b08000000000002ff4b4c1c05a360148c540000b997557c00040000");
	const auto corrupt = compressed.left(compressed.size() - 3);
	return (rejected(compressed + "x", 128) && rejected(corrupt, 128)
		&& rejected(expansion, 64))
		? QString() : QString::fromLatin1("Invalid gzip replaced a valid installed model");
}

} // namespace

int main(int argc, char **argv) {
	auto app = QGuiApplication(argc, argv);
	const auto failed = Test::NamedChecks::Run({
		{ "Timed UTF-16 word offsets, punctuation and malformed output", TimedWords },
		{ "Words under the playback cursor", PlaybackWord },
		{ "Hello world caption seek timing", HelloCaptionTrack },
		{ "Caption gaps and overlapping words", CaptionGapsAndOverlap },
		{ "Caption UTF-16 offsets", Utf16CaptionWords },
		{ "Edited caption retiming", EditedCaptionRetime },
		{ "Trimmed caption offsets", TrimmedCaptionTrack },
		{ "Caption serialization round trip", CaptionSerializationRoundTrip },
		{ "Streaming recognition event parsing", LiveEventParsing },
		{ "Invalid streaming recognition session", InvalidLiveSession },
		{ "Caption painting pixels inside and outside intervals", CaptionPaintingPixels },
		{ "PCM channel and rate conversion", StreamingResampling },
		{ "Group caption ingress disable overflow and generation", CallIngressControl },
		{ "Dictation compare-and-apply exactly once", DictationCompareAndApply },
		{ "Dictation stale generation and edited draft", DictationStaleAndEditedDraft },
		{ "Dictation formatting and voice mode restore", DictationFormattingAndCaptureRestore },
		{ "Dictation replacement offsets and finish routing", DictationReplacementAndFinishRouting },
		{ "Caption ingress lease exactly once", CallIngressLeaseExactlyOnce },
		{ "Language autodetection selection validation", LanguageSelectionValidation },
		{ "Speech model missing and corrupt manifests", SpeechModelMissingAndCorruptManifest },
		{ "Multilingual model usage round trip", MultilingualModelUsage },
		{ "Speech model lease protects deletion", SpeechModelLeaseProtectsDeletion },
		{ "Speech model shared active VAD", SpeechModelSharedActiveVad },
		{ "Speech model active keys independently protected", SpeechModelActiveKeysIndependent },
		{ "Speech model metadata write failure", SpeechModelMetadataWriteFailure },
		{ "Speech model partial unlink failure", SpeechModelPartialUnlinkFailure },
		{ "Encoded MP4 caption pixels gaps and trim", EncodedCaptionPixels },
		{ "Cancellation and rejected model files", InvalidOrCancelled },
		{ "Atomic bounded model decompression", ModelDownloadIntegrity },
	});
	if (failed || argc == 1) {
		return failed;
	} else if (argc != 5 && argc != 6) {
		return 1;
	}
	const auto samples = ReadFile(argv[3]);
	if (samples.isEmpty() || samples.size() % sizeof(float)) {
		return 1;
	}
	auto pcm = std::vector<float>(samples.size() / sizeof(float));
	std::memcpy(pcm.data(), samples.constData(), samples.size());
	const auto asr = ReadFile(argv[1]);
	const auto vad = ReadFile(argv[2]);
	const auto result = Recognize(asr, vad, pcm, argc == 6 ? argv[5] : "en", [] { return false; });
	const auto transcript = std::get_if<Transcript>(&result);
	if (!transcript || transcript->words.empty()) {
		return 1;
	}
	auto models = std::make_shared<Models>(asr, vad);
	const auto language = QByteArray(argc == 6 ? argv[5] : "en");
	auto live = LiveRecognition(models, language, language);
	if (!live.valid()) {
		return 1;
	}
	auto streamed = LiveTranscript();
	const auto chunk = kSampleRate / 10;
	for (auto offset = size_t(0); offset < pcm.size(); offset += chunk) {
		const auto amount = std::min<size_t>(chunk, pcm.size() - offset);
		const auto pushed = live.push(std::span(pcm.data() + offset, amount));
		const auto update = std::get_if<LiveTranscript>(&pushed);
		if (!update) {
			return 1;
		}
		streamed = *update;
	}
	const auto finished = live.finish();
	const auto update = std::get_if<LiveTranscript>(&finished);
	if (!update) {
		return 1;
	}
	streamed = *update;
	auto liveText = streamed.committed.text;
	if (!liveText.isEmpty() && !streamed.open.text.isEmpty()) {
		liveText.append(u' ');
	}
	liveText += streamed.open.text;
	std::printf("file: %s\nlive: %s\n",
		transcript->text.toUtf8().constData(),
		liveText.toUtf8().constData());
	const auto expected = QString::fromLocal8Bit(argv[4]);
	auto pcm16 = QByteArray();
	for (const auto sample : pcm) {
		const auto value = int16(std::clamp(sample, -1.f, 1.f) * 32767.f);
		pcm16.append(reinterpret_cast<const char*>(&value), sizeof(value));
	}
	auto context = QObject();
	auto captions = std::map<uint32, QString>();
	auto captionWait = QEventLoop();
	auto captionError = false;
	auto controller = CallCaptions(
		&context,
		models,
		language,
		[&](CallCaption caption) {
			if (caption.final) {
				captions[caption.ssrc] = caption.text;
				if (captions.count(11) && captions.count(22)) {
					captionWait.quit();
				}
			}
		},
		[&](Error) {
			captionError = true;
			captionWait.quit();
		});
	controller.setEnabled(true);
	const auto frameSize = kSampleRate / 10;
	const auto frameBytes = frameSize * int(sizeof(int16));
	auto offset = qsizetype(0);
	auto frames = QTimer();
	frames.setTimerType(Qt::PreciseTimer);
	QObject::connect(&frames, &QTimer::timeout, &captionWait, [&] {
		const auto frame = pcm16.mid(offset, frameBytes);
		for (const auto ssrc : { 11u, 22u }) {
			controller.pushFrame(
				ssrc,
				reinterpret_cast<const int16*>(frame.constData()),
				frame.size() / sizeof(int16),
				kSampleRate,
				1);
		}
		offset += frame.size();
		if (offset == pcm16.size()) {
			frames.stop();
			controller.finish(11);
			controller.finish(22);
		}
	});
	frames.start(1000 * frameSize / kSampleRate);
	QTimer::singleShot(
		int(pcm.size() * 1000 / kSampleRate) + 15000,
		&captionWait,
		&QEventLoop::quit);
	captionWait.exec();
	if (captionError
		|| captions.count(11) == 0
		|| captions[11] != captions[22]
		|| !captions[11].contains(expected, Qt::CaseInsensitive)) {
		return 1;
	}

	return transcript->text.contains(expected, Qt::CaseInsensitive)
		&& liveText.contains(expected, Qt::CaseInsensitive) ? 0 : 1;
}
