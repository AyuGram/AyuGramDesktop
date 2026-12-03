/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_dictation.h"

#include <algorithm>
#include <array>

namespace HistoryView::Controls {
namespace {

[[nodiscard]] bool SafeDictationInheritanceTag(QStringView id) {
	static const auto safe = std::array{
		u"**"_q,
		u"__"_q,
		u"^^"_q,
		u"~~"_q,
		u"`"_q,
		u"```"_q,
		u"||"_q,
		u">"_q,
		u">^"_q,
		u"iv-marked"_q,
		u"iv-subscript"_q,
		u"iv-superscript"_q,
		u"iv-math"_q,
	};
	for (const auto part : id.split(u'\\')) {
		if (std::ranges::find(safe, part) == safe.end()) {
			return false;
		}
	}
	return !id.isEmpty();
}

void AdjustTagsForReplacement(
		TextWithTags &text,
		int from,
		int till,
		int added) {
	const auto removed = till - from;
	auto adjusted = TextWithTags::Tags();
	adjusted.reserve(text.tags.size() * 2);
	for (auto tag : text.tags) {
		const auto start = tag.offset;
		const auto end = tag.offset + tag.length;
		if (end < from || (end == from && removed > 0)) {
			adjusted.push_back(tag);
			continue;
		}
		if (start >= till) {
			tag.offset += added - removed;
			adjusted.push_back(tag);
			continue;
		}
		const auto before = std::max(0, std::min(end, from) - start);
		const auto after = std::max(0, end - std::max(start, till));
		const auto inherits = SafeDictationInheritanceTag(tag.id)
			&& ((removed > 0)
				? (start <= from && end > from)
				: (start < from && end >= from));
		if (inherits) {
			tag.offset = (before > 0) ? start : from;
			tag.length = before + added + after;
			adjusted.push_back(tag);
			continue;
		}
		if (before > 0) {
			tag.offset = start;
			tag.length = before;
			adjusted.push_back(tag);
		}
		if (after > 0) {
			tag.offset = from + added;
			tag.length = after;
			adjusted.push_back(tag);
		}
	}
	text.tags = adjusted;
	std::sort(text.tags.begin(), text.tags.end(), [](const auto &a, const auto &b) {
		return (a.offset < b.offset)
			|| ((a.offset == b.offset) && (a.id < b.id));
	});
}

} // namespace

DictationInsertion InsertDictationText(
		const DictationDraftSnapshot &snapshot,
		const QString &transcript) {
	auto result = snapshot.text;
	const auto text = transcript.trimmed();
	if (text.isEmpty()) {
		return { result, snapshot.cursor.position };
	}
	const auto length = int(result.text.size());
	const auto position = std::clamp(snapshot.cursor.position, 0, length);
	auto from = position;
	auto till = position;
	if (snapshot.cursor.selectionFrom >= 0
		&& snapshot.cursor.selectionTill > snapshot.cursor.selectionFrom) {
		from = std::clamp(snapshot.cursor.selectionFrom, 0, length);
		till = std::clamp(snapshot.cursor.selectionTill, from, length);
	}
	auto insertion = QString();
	if (from > 0 && !result.text[from - 1].isSpace()) {
		insertion += u' ';
	}
	insertion += text + u' ';
	AdjustTagsForReplacement(result, from, till, int(insertion.size()));
	result.text.replace(from, till - from, insertion);
	return { result, from + int(insertion.size()) };
}

bool DictationDraftSession::start(DictationDraftSnapshot snapshot) {
	if (active()) {
		return false;
	}
	_snapshot = std::move(snapshot);
	_phase = Phase::Recording;
	_settled = false;
	return true;
}

void DictationDraftSession::finishCapture() {
	if (_phase == Phase::Recording) {
		_phase = Phase::Recognizing;
	}
}

void DictationDraftSession::cancel() {
	_snapshot = {};
	_phase = Phase::Inactive;
	_settled = false;
}

DictationApplyResult DictationDraftSession::apply(
		const TextWithTags &current,
		uint64 generation,
		const QString &transcript,
		DictationInsertion *insertion) {
	if (generation != _snapshot.generation) {
		return DictationApplyResult::Stale;
	}
	if (_settled) {
		return DictationApplyResult::AlreadyApplied;
	}
	if (_phase != Phase::Recognizing) {
		return DictationApplyResult::NotReady;
	}
	_settled = true;
	_phase = Phase::Inactive;
	if (transcript.trimmed().isEmpty()) {
		return DictationApplyResult::Empty;
	}
	if (current != _snapshot.text) {
		return DictationApplyResult::Changed;
	}
	if (insertion) {
		*insertion = InsertDictationText(_snapshot, transcript);
	}
	return DictationApplyResult::Applied;
}

bool DictationDraftSession::active() const {
	return _phase != Phase::Inactive;
}

bool DictationDraftSession::rewrite() const {
	return _snapshot.rewrite;
}

uint64 DictationDraftSession::generation() const {
	return _snapshot.generation;
}

void DictationCaptureMode::start(bool dictation) {
	++_generation;
	_pending = false;
	_dictation = dictation;
}

void DictationCaptureMode::reject() {
	cancelFinish();
	_dictation = false;
}

void DictationCaptureMode::finish() {
	_dictation = false;
}

DictationCaptureFinish DictationCaptureMode::prepareFinish(bool send) {
	if (!send) {
		cancelFinish();
		return {};
	}
	_pendingGeneration = _generation;
	_pending = true;
	return {
		.generation = _generation,
		.dictation = _dictation,
		.send = true,
	};
}

void DictationCaptureMode::cancelFinish() {
	_pending = false;
	++_generation;
}

bool DictationCaptureMode::accepts(const DictationCaptureFinish &finish) const {
	return finish.send
		&& _pending
		&& finish.generation == _pendingGeneration;
}

bool DictationCaptureMode::settle(const DictationCaptureFinish &finish) {
	if (!accepts(finish)) {
		return false;
	}
	_pending = false;
	return true;
}

bool DictationCaptureMode::sendImmediately(bool pauseInsteadSend) const {
	return active() || !pauseInsteadSend;
}

bool DictationCaptureMode::blocksOrdinaryListenSend() const {
	return active();
}

bool DictationCaptureMode::active() const {
	return _dictation;
}

} // namespace HistoryView::Controls
