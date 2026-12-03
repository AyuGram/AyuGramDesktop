/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/audio/media_audio_transcription.h"

#include <QtCore/QJsonObject>

#include <algorithm>
#include <cmath>

namespace Media::Speech {
namespace {

constexpr auto kMaxOutputChars = 1 << 20;

using CaptionRange = std::pair<int, int>;

[[nodiscard]] float64 MeasureCaptionText(
		const CaptionLayout &layout,
		QStringView text) {
	return layout.measure ? layout.measure(text) : float64(text.size());
}

[[nodiscard]] bool EndsCaptionSentence(QStringView word) {
	if (word.isEmpty()) {
		return false;
	}
	const auto c = word.back();
	return (c == u'.') || (c == u'!') || (c == u'?') || (c == u'…')
		|| (c == u'。') || (c == u'！') || (c == u'？') || (c == u'۔');
}

[[nodiscard]] bool EndsCaptionClause(QStringView word) {
	if (word.isEmpty()) {
		return false;
	}
	const auto c = word.back();
	return (c == u',') || (c == u';') || (c == u':') || (c == u'—')
		|| (c == u'–') || (c == u'،') || (c == u'、') || (c == u'，');
}

[[nodiscard]] int64 CaptionWordGap(const std::vector<Word> &words, int index) {
	return int64(words[index + 1].from) - words[index].till;
}

[[nodiscard]] float64 CaptionRangeWidth(
		const std::vector<float64> &prefix,
		const std::vector<float64> &separators,
		int from,
		int to) {
	return prefix[to + 1] - prefix[from] - separators[from];
}

void SplitCaptionLine(
		std::vector<CaptionRange> &lines,
		const Transcript &transcript,
		const std::vector<Word> &words,
		const std::vector<float64> &prefix,
		const std::vector<float64> &separators,
		int from,
		int to,
		float64 maxWidth) {
	const auto count = to - from + 1;
	const auto total = CaptionRangeWidth(prefix, separators, from, to);
	auto cut = std::vector<float64>(count + 1);
	for (auto j = 1; j < count; ++j) {
		const auto word = from + j - 1;
		const auto text = QStringView(transcript.text).mid(
			words[word].offset,
			words[word].length);
		if (EndsCaptionClause(text)) {
			cut[j] -= .3;
		}
		cut[j] -= .3 * std::min<int64>(500, std::max<int64>(0,
			CaptionWordGap(words, word))) / 500.;
	}
	for (auto parts = std::max(2, int(std::ceil(total / maxWidth)));
			parts <= count; ++parts) {
		const auto target = total / parts;
		auto cost = std::vector(parts + 1, std::vector(count + 1,
			std::numeric_limits<float64>::max()));
		auto back = std::vector(parts + 1, std::vector(count + 1, 0));
		cost[0][0] = 0.;
		for (auto part = 1; part <= parts; ++part) {
			for (auto j = part; j <= count - (parts - part); ++j) {
				for (auto i = part - 1; i < j; ++i) {
					if (cost[part - 1][i] == std::numeric_limits<float64>::max()) {
						continue;
					}
					const auto width = CaptionRangeWidth(
						prefix,
						separators,
						from + i,
						from + j - 1);
					if ((width > maxWidth) && (j - i > 1)) {
						continue;
					}
					const auto difference = (width - target) / maxWidth;
					auto next = cost[part - 1][i]
						+ difference * difference
						+ cut[j];
					if ((j - i == 1) && (count > parts)) {
						next += 1.;
					}
					if (next < cost[part][j]) {
						cost[part][j] = next;
						back[part][j] = i;
					}
				}
			}
		}
		if (cost[parts][count] == std::numeric_limits<float64>::max()) {
			continue;
		}
		const auto at = int(lines.size());
		for (auto part = parts, j = count; part >= 1; --part) {
			const auto i = back[part][j];
			lines.insert(lines.begin() + at, { from + i, from + j - 1 });
			j = i;
		}
		return;
	}
	for (auto i = from; i <= to; ++i) {
		lines.push_back({ i, i });
	}
}

} // namespace

CaptionTrack BuildCaptionTrack(
		const Transcript &transcript,
		CaptionLayout layout) {
	auto result = CaptionTrack();
	const auto count = int(transcript.words.size());
	if (!count || transcript.text.isEmpty()) {
		return result;
	}
	auto prefix = std::vector<float64>(count + 1);
	auto separators = std::vector<float64>(count);
	auto previousStart = -1;
	for (auto i = 0; i < count; ++i) {
		const auto &word = transcript.words[i];
		if ((word.offset < 0) || (word.length <= 0)
			|| (word.offset + word.length > transcript.text.size())
			|| (word.from < 0) || (word.till < word.from)
			|| (word.from < previousStart)) {
			return {};
		}
		previousStart = word.from;
		if (i > 0) {
			const auto &previous = transcript.words[i - 1];
			const auto end = previous.offset + previous.length;
			separators[i] = (end >= word.offset)
				? 0.
				: MeasureCaptionText(layout, QStringView(transcript.text).mid(
					end,
					word.offset - end));
		}
		prefix[i + 1] = prefix[i]
			+ separators[i]
			+ MeasureCaptionText(layout, QStringView(transcript.text).mid(
				word.offset,
				word.length));
	}

	auto phrases = std::vector<CaptionRange>();
	for (auto i = 0, from = 0; i < count; ++i) {
		const auto &word = transcript.words[i];
		const auto text = QStringView(transcript.text).mid(
			word.offset,
			word.length);
		if ((i == count - 1)
			|| (CaptionWordGap(transcript.words, i) > layout.maxWordGap)
			|| EndsCaptionSentence(text)) {
			phrases.push_back({ from, i });
			from = i + 1;
		}
	}
	for (auto k = 0; k < int(phrases.size()); ++k) {
		const auto phrase = phrases[k];
		if (phrase.second - phrase.first > 1) {
			continue;
		}
		const auto hasPrevious = (k > 0);
		const auto hasNext = (k + 1 < int(phrases.size()));
		const auto previous = hasPrevious ? phrases[k - 1] : CaptionRange();
		const auto next = hasNext ? phrases[k + 1] : CaptionRange();
		const auto toPrevious = hasPrevious
			&& (CaptionWordGap(transcript.words, previous.second)
				<= layout.maxWordGap)
			&& (CaptionRangeWidth(prefix, separators, previous.first, phrase.second)
				<= layout.maxWidth);
		const auto toNext = hasNext
			&& (CaptionWordGap(transcript.words, phrase.second)
				<= layout.maxWordGap)
			&& (CaptionRangeWidth(prefix, separators, phrase.first, next.second)
				<= layout.maxWidth);
		if (toPrevious
			&& (!toNext
				|| (CaptionWordGap(transcript.words, previous.second)
					<= CaptionWordGap(transcript.words, phrase.second)))) {
			phrases[k - 1].second = phrase.second;
			phrases.erase(phrases.begin() + k);
			k = std::max(-1, k - 2);
		} else if (toNext) {
			phrases[k + 1].first = phrase.first;
			phrases.erase(phrases.begin() + k);
			k = std::max(-1, k - 1);
		}
	}

	auto lines = std::vector<CaptionRange>();
	for (const auto phrase : phrases) {
		if ((phrase.first == phrase.second)
			|| (CaptionRangeWidth(prefix, separators, phrase.first, phrase.second)
				<= layout.maxWidth)) {
			lines.push_back(phrase);
		} else {
			SplitCaptionLine(
				lines,
				transcript,
				transcript.words,
				prefix,
				separators,
				phrase.first,
				phrase.second,
				layout.maxWidth);
		}
	}
	for (auto k = 0; k < int(lines.size()); ++k) {
		const auto line = lines[k];
		if (line.first != line.second) {
			continue;
		}
		const auto hasPrevious = (k > 0);
		const auto hasNext = (k + 1 < int(lines.size()));
		const auto previous = hasPrevious ? lines[k - 1] : CaptionRange();
		const auto next = hasNext ? lines[k + 1] : CaptionRange();
		const auto toPrevious = hasPrevious
			&& (CaptionWordGap(transcript.words, previous.second)
				<= layout.maxWordGap)
			&& (CaptionRangeWidth(prefix, separators, previous.first, line.second)
				<= layout.maxWidth);
		const auto toNext = hasNext
			&& (CaptionWordGap(transcript.words, line.second)
				<= layout.maxWordGap)
			&& (CaptionRangeWidth(prefix, separators, line.first, next.second)
				<= layout.maxWidth);
		if (toPrevious
			&& (!toNext
				|| (CaptionWordGap(transcript.words, previous.second)
					<= CaptionWordGap(transcript.words, line.second)))) {
			lines[k - 1].second = line.second;
			lines.erase(lines.begin() + k--);
		} else if (toNext) {
			lines[k + 1].first = line.first;
			lines.erase(lines.begin() + k--);
		}
	}

	for (const auto line : lines) {
		const auto &first = transcript.words[line.first];
		const auto &last = transcript.words[line.second];
		const auto textOffset = first.offset;
		const auto textEnd = last.offset + last.length;
		auto segment = CaptionSegment{
			.from = first.from,
			.till = last.till + layout.tail,
			.text = transcript.text.mid(textOffset, textEnd - textOffset),
		};
		for (auto i = line.first; i <= line.second; ++i) {
			const auto &word = transcript.words[i];
			segment.words.push_back({
				.offset = word.offset - textOffset,
				.length = word.length,
				.from = word.from,
				.till = word.till,
			});
		}
		result.segments.push_back(std::move(segment));
	}
	for (auto i = 0; i + 1 < int(result.segments.size()); ++i) {
		result.segments[i].till = std::max(
			result.segments[i].from,
			std::min(result.segments[i].till, result.segments[i + 1].from));
	}
	return result;
}

const CaptionSegment *CaptionSegmentAt(
		const CaptionTrack &track,
		int64 position) {
	const auto next = std::upper_bound(
		track.segments.begin(),
		track.segments.end(),
		position,
		[](int64 time, const CaptionSegment &segment) {
			return time < segment.from;
		});
	if (next == track.segments.begin()) {
		return nullptr;
	}
	const auto last = &*std::prev(next);
	return (position < last->till) ? last : nullptr;
}

QString CaptionTextAt(const CaptionTrack &track, int64 position) {
	const auto segment = CaptionSegmentAt(track, position);
	return segment ? segment->text : QString();
}

bool EditCaptionSegment(
		CaptionTrack &track,
		int index,
		const QString &text) {
	if ((index < 0) || (index >= int(track.segments.size()))
		|| text.isEmpty() || (text.size() > kMaxOutputChars)) {
		return false;
	}
	auto ranges = std::vector<CaptionRange>();
	auto start = -1;
	for (auto i = 0; i <= text.size(); ++i) {
		const auto space = (i == text.size()) || text[i].isSpace();
		if (!space && (start < 0)) {
			start = i;
		} else if (space && (start >= 0)) {
			ranges.push_back({ start, i });
			start = -1;
		}
	}
	if (ranges.empty()) {
		return false;
	}
	auto &segment = track.segments[index];
	const auto same = (segment.words.size() == ranges.size());
	const auto from = segment.from;
	const auto till = std::max(segment.till, from + 1);
	const auto span = till - from;
	auto words = std::vector<CaptionWord>();
	words.reserve(ranges.size());
	for (auto i = 0; i < int(ranges.size()); ++i) {
		const auto [wordFrom, wordTill] = ranges[i];
		words.push_back({
			.offset = wordFrom,
			.length = wordTill - wordFrom,
			.from = same
				? segment.words[i].from
				: int(from + span * i / int(ranges.size())),
			.till = same
				? segment.words[i].till
				: int(from + span * (i + 1) / int(ranges.size())),
		});
	}
	segment.text = text;
	segment.words = std::move(words);
	segment.edited = true;
	return true;
}

CaptionTrack TrimCaptionTrack(
		const CaptionTrack &track,
		int64 from,
		int64 till) {
	auto result = CaptionTrack();
	if ((from < 0) || (till <= from)
		|| (from > std::numeric_limits<int>::max())
		|| (till > std::numeric_limits<int>::max())) {
		return result;
	}
	const auto duration = int(till - from);
	for (const auto &segment : track.segments) {
		if ((segment.till <= from) || (segment.from >= till)) {
			continue;
		}
		auto copy = segment;
		copy.from = std::clamp(int(segment.from - from), 0, duration);
		copy.till = std::clamp(int(segment.till - from), 0, duration);
		if (copy.till <= copy.from) {
			continue;
		}
		for (auto &word : copy.words) {
			word.from = std::clamp(int(word.from - from), 0, duration);
			word.till = std::clamp(int(word.till - from), 0, duration);
		}
		result.segments.push_back(std::move(copy));
	}
	return result;
}

QJsonArray SerializeCaptionTrack(const CaptionTrack &track) {
	auto result = QJsonArray();
	for (const auto &segment : track.segments) {
		auto words = QJsonArray();
		for (const auto &word : segment.words) {
			words.push_back(QJsonObject{
				{ u"offset"_q, word.offset },
				{ u"length"_q, word.length },
				{ u"from"_q, word.from },
				{ u"till"_q, word.till },
			});
		}
		result.push_back(QJsonObject{
			{ u"from"_q, segment.from },
			{ u"till"_q, segment.till },
			{ u"text"_q, segment.text },
			{ u"edited"_q, segment.edited },
			{ u"words"_q, words },
		});
	}
	return result;
}

CaptionTrack ParseCaptionTrack(const QJsonArray &json) {
	auto result = CaptionTrack();
	if (json.size() > 10000) {
		return {};
	}
	for (const auto &entry : json) {
		const auto object = entry.toObject();
		const auto wordsArray = object.value(u"words"_q).toArray();
		if (wordsArray.size() > 1000) {
			return {};
		}
		auto segment = CaptionSegment{
			.from = object.value(u"from"_q).toInt(-1),
			.till = object.value(u"till"_q).toInt(-1),
			.text = object.value(u"text"_q).toString(),
			.edited = object.value(u"edited"_q).toBool(),
		};
		if ((segment.from < 0) || (segment.till < segment.from)
			|| segment.text.isEmpty() || (segment.text.size() > kMaxOutputChars)) {
			return {};
		}
		for (const auto &wordEntry : wordsArray) {
			const auto wordObject = wordEntry.toObject();
			const auto word = CaptionWord{
				.offset = wordObject.value(u"offset"_q).toInt(-1),
				.length = wordObject.value(u"length"_q).toInt(-1),
				.from = wordObject.value(u"from"_q).toInt(-1),
				.till = wordObject.value(u"till"_q).toInt(-1),
			};
			if ((word.offset < 0) || (word.length <= 0)
				|| (word.offset + word.length > segment.text.size())
				|| (word.from < 0) || (word.till < word.from)) {
				return {};
			}
			segment.words.push_back(word);
		}
		if (!result.segments.empty()
			&& (segment.from < result.segments.back().from)) {
			return {};
		}
		result.segments.push_back(std::move(segment));
	}
	return result;
}
} // namespace Media::Speech
