/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/audio/media_audio_transcription.h"

#include <tinyasr.h>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

#include <algorithm>
#include <cmath>

namespace Media::Speech {
namespace {

constexpr auto kMaxOutputChars = 1 << 20;

} // namespace

const Word *WordAt(std::span<const Word> words, int64 position) {
	const auto next = std::upper_bound(words.begin(), words.end(), position,
		[](int64 time, const Word &word) { return time < word.from; });
	if (next == words.begin()) {
		return nullptr;
	}
	const auto last = &*std::prev(next);
	return (position < last->till) ? last : nullptr;
}

bool AppendWords(Transcript &transcript, const QByteArray &json) {
	const auto document = QJsonDocument::fromJson(json);
	if (!document.isArray()) {
		return false;
	}
	auto part = Transcript();
	auto previous = transcript.words.empty() ? 0 : transcript.words.back().from;
	const auto words = document.array();
	for (const auto &entry : words) {
		const auto object = entry.toObject();
		const auto text = object.value(QLatin1String("text")).toString();
		const auto from = object.value(QLatin1String("start")).toDouble(-1.);
		const auto till = object.value(QLatin1String("end")).toDouble(-1.);
		if (text.isEmpty() || !(from >= 0. && till >= from)
			|| till > double(std::numeric_limits<int>::max()) / 1000.
			|| transcript.text.size() + part.text.size() + text.size() + 1 > kMaxOutputChars) {
			return false;
		}
		const auto start = int(std::lround(from * 1000.));
		if (start < previous) {
			return false;
		}
		previous = start;
		if ((!transcript.text.isEmpty() || !part.text.isEmpty())
			&& !object.value(QLatin1String("join")).toBool()) {
			part.text.append(u' ');
		}
		part.words.push_back({ int(transcript.text.size() + part.text.size()),
			int(text.size()), start, int(std::lround(till * 1000.)) });
		part.text += text;
	}
	transcript.text += part.text;
	transcript.words.insert(end(transcript.words), begin(part.words), end(part.words));
	return true;
}


bool LanguageSelectionSupported(
		const QByteArray &selection,
		const std::vector<QByteArray> &supported) {
	if (selection.isEmpty()) {
		return !supported.empty();
	} else if (selection.contains('\0')) {
		return false;
	}
	auto any = false;
	for (const auto &part : selection.split(',')) {
		const auto language = part.trimmed();
		if (language.isEmpty()) {
			return false;
		}
		const auto found = std::ranges::any_of(supported, [&](const QByteArray &value) {
			return !language.compare(value, Qt::CaseInsensitive);
		});
		any = any || found;
	}
	return any;
}

Result Recognize(
		const QByteArray &model,
		const QByteArray &vad,
		std::span<const float> pcm,
		const QByteArray &language,
		const Fn<bool()> &cancelled) {
	if (cancelled()) {
		return Error::Cancelled;
	} else if (language.contains('\0')) {
		return Error::Language;
	} else if (pcm.empty() || pcm.size() > kMaxSamples) {
		return Error::Audio;
	} else if (model.isEmpty() || vad.isEmpty() || model.size() > kModelLimit || vad.size() > kVadLimit) {
		return Error::Model;
	}
	using Models = std::unique_ptr<tinyasr_models, decltype(&tinyasr_free)>;
	using File = std::unique_ptr<tinyasr_file, decltype(&tinyasr_file_free)>;
	const auto bytes = [](const QByteArray &data) {
		return reinterpret_cast<const uint8_t*>(data.constData());
	};
	const auto models = Models(tinyasr_load(bytes(model), model.size(),
		bytes(vad), vad.size(), nullptr, 0), &tinyasr_free);
	if (!models) {
		return Error::Model;
	}
	auto languages = std::vector<QByteArray>();
	for (auto i = uint32_t(0); i < tinyasr_lang_count(models.get()); ++i) {
		languages.push_back(tinyasr_lang(models.get(), i));
	}
	if (!LanguageSelectionSupported(language, languages)) {
		return Error::Language;
	} else if (cancelled()) {
		return Error::Cancelled;
	}
	tinyasr_set_threads(models.get(), 2);
	const auto file = File(tinyasr_file_new(models.get(), pcm.data(), pcm.size(),
		language.constData(), 0), &tinyasr_file_free);
	if (!file) {
		return Error::Audio;
	}
	auto result = Transcript();
	while (!cancelled()) {
		const auto part = tinyasr_file_next(file.get());
		if (!part) {
			return result.words.empty() ? Result(Error::NoSpeech) : Result(std::move(result));
		} else if (!AppendWords(result, part)) {
			return Error::Output;
		}
	}
	return Error::Cancelled;
}

} // namespace Media::Speech
