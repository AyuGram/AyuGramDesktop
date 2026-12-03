/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QJsonArray>

#include <memory>
#include <span>
#include <variant>

namespace Media::Speech {

inline constexpr auto kModelLimit = 64 * 1024 * 1024;
inline constexpr auto kVadLimit = 8 * 1024 * 1024;
inline constexpr auto kSampleRate = 16000;
inline constexpr auto kMaxSamples = 300 * 1024 * 1024 / sizeof(float);

struct Word {
	int offset = 0;
	int length = 0;
	int from = 0;
	int till = 0;
	friend bool operator==(const Word &, const Word &) = default;
};

[[nodiscard]] const Word *WordAt(std::span<const Word> words, int64 position);

struct Transcript {
	QString text;
	std::vector<Word> words;
	friend bool operator==(const Transcript &, const Transcript &) = default;
};

enum class Error { Model, Audio, Language, Cancelled, NoSpeech, Output };
using Result = std::variant<Transcript, Error>;

struct LiveTranscript {
	Transcript committed;
	Transcript open;
	QByteArray language;
	float64 endOfTurnProbability = 0.;
	bool endOfTurn = false;
	bool final = false;
	friend bool operator==(const LiveTranscript &, const LiveTranscript &) = default;
};

class Models final {
public:
	Models(const QByteArray &model, const QByteArray &vad);
	~Models();

	Models(const Models &) = delete;
	Models &operator=(const Models &) = delete;

	[[nodiscard]] bool valid() const;
	[[nodiscard]] int languageCount() const;
	[[nodiscard]] QByteArray languageAt(int index) const;
	[[nodiscard]] bool supportsLanguage(const QByteArray &language) const;

private:
	friend class LiveRecognition;

	struct Implementation;
	std::unique_ptr<Implementation> _implementation;

};

class LiveRecognition final {
public:
	LiveRecognition(
		const std::shared_ptr<Models> &models,
		const QByteArray &languages,
		const QByteArray &startLanguage = QByteArray(),
		float64 (*clock)(void) = nullptr);
	~LiveRecognition();

	LiveRecognition(const LiveRecognition &) = delete;
	LiveRecognition &operator=(const LiveRecognition &) = delete;

	[[nodiscard]] bool valid() const;
	[[nodiscard]] QByteArray language() const;
	[[nodiscard]] std::variant<LiveTranscript, Error> push(
		std::span<const float> samples);
	[[nodiscard]] std::variant<LiveTranscript, Error> finish();

private:
	struct Implementation;
	std::unique_ptr<Implementation> _implementation;

};

[[nodiscard]] bool AppendLiveEvents(
	LiveTranscript &transcript,
	const QByteArray &json);

struct ModelFiles {
	QString asr;
	QString vad;
	QByteArray language;
};

struct CaptionLayout {
	float64 maxWidth = 36.;
	int maxWordGap = 700;
	int tail = 300;
	Fn<float64(QStringView)> measure;
};

struct CaptionWord {
	int offset = 0;
	int length = 0;
	int from = 0;
	int till = 0;
	friend bool operator==(const CaptionWord &, const CaptionWord &) = default;
};

struct CaptionSegment {
	int from = 0;
	int till = 0;
	QString text;
	std::vector<CaptionWord> words;
	bool edited = false;
	friend bool operator==(const CaptionSegment &, const CaptionSegment &) = default;
};

struct CaptionTrack {
	std::vector<CaptionSegment> segments;
	friend bool operator==(const CaptionTrack &, const CaptionTrack &) = default;
};

[[nodiscard]] CaptionTrack BuildCaptionTrack(
	const Transcript &transcript,
	CaptionLayout layout = {});
[[nodiscard]] const CaptionSegment *CaptionSegmentAt(
	const CaptionTrack &track,
	int64 position);
[[nodiscard]] QString CaptionTextAt(
	const CaptionTrack &track,
	int64 position);
[[nodiscard]] bool EditCaptionSegment(
	CaptionTrack &track,
	int index,
	const QString &text);
[[nodiscard]] CaptionTrack TrimCaptionTrack(
	const CaptionTrack &track,
	int64 from,
	int64 till);
[[nodiscard]] QJsonArray SerializeCaptionTrack(const CaptionTrack &track);
[[nodiscard]] CaptionTrack ParseCaptionTrack(const QJsonArray &json);

inline constexpr auto kSpeechModelUsageLimit = 64 * 1024;

enum class SpeechModelUsageState {
	Missing,
	Valid,
	Unreadable,
	Malformed,
	Oversize,
};

enum class SpeechModelDeleteStatus {
	Deleted,
	Retained,
	Active,
	MetadataError,
	FileError,
	PartialFileError,
};

struct SpeechModelDeletionOptions {
	QString activeAsr;
	QString activeVad;
	bool asrConfirmedUnshared = false;
	bool noOtherInstalledAsr = false;
};

struct SpeechModelDeletion {
	SpeechModelDeleteStatus status = SpeechModelDeleteStatus::Retained;
	SpeechModelUsageState usageState = SpeechModelUsageState::Missing;
	QStringList asrUsers;
	QStringList vadUsers;
	bool metadataError = false;
	bool asrRemoved = false;
	bool vadRemoved = false;
	bool asrRetained = false;
	bool vadRetained = false;
	bool partialFiles = false;
};

struct SpeechModelFilesRemoval {
	bool success = false;
	bool partial = false;
	QString failedPath;
};

using SpeechModelLease = std::shared_ptr<void>;
[[nodiscard]] SpeechModelLease LeaseSpeechModelFiles(
	const QString &asr,
	const QString &vad);
[[nodiscard]] bool SpeechModelFileInUse(const QString &path);
[[nodiscard]] bool RegisterSpeechModelUsage(
	const QString &folder,
	const QString &asr,
	const QString &vad,
	const QString &language);
[[nodiscard]] SpeechModelDeletion DeleteSpeechModel(
	const QString &folder,
	const QString &asr,
	const QString &vad,
	const QString &language,
	const SpeechModelDeletionOptions &options);
[[nodiscard]] SpeechModelFilesRemoval RemoveSpeechModelFiles(
	const QStringList &paths);
[[nodiscard]] QByteArray ReadModel(const QString &path, qsizetype limit);
[[nodiscard]] bool UnpackModel(
	const QString &source,
	const QString &destination,
	qint64 limit,
	const Fn<bool()> &cancelled);

[[nodiscard]] bool AppendWords(Transcript &transcript, const QByteArray &json);
[[nodiscard]] bool LanguageSelectionSupported(
	const QByteArray &selection,
	const std::vector<QByteArray> &supported);
[[nodiscard]] Result Recognize(
	const QByteArray &model,
	const QByteArray &vad,
	std::span<const float> pcm,
	const QByteArray &language,
	const Fn<bool()> &cancelled);

} // namespace Media::Speech
