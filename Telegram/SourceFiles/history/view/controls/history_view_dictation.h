/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/assertion.h"
#include "ui/text/text_entity.h"

namespace HistoryView::Controls {

struct DictationCursor {
	int position = 0;
	int selectionFrom = -1;
	int selectionTill = -1;
};

struct DictationDraftSnapshot {
	TextWithTags text;
	DictationCursor cursor;
	uint64 generation = 0;
	bool rewrite = false;
};

struct DictationInsertion {
	TextWithTags text;
	int cursorPosition = 0;
};

enum class DictationApplyResult {
	Applied,
	Changed,
	Stale,
	Empty,
	NotReady,
	AlreadyApplied,
};

[[nodiscard]] DictationInsertion InsertDictationText(
	const DictationDraftSnapshot &snapshot,
	const QString &transcript);

class DictationDraftSession {
public:
	[[nodiscard]] bool start(DictationDraftSnapshot snapshot);
	void finishCapture();
	void cancel();
	[[nodiscard]] DictationApplyResult apply(
		const TextWithTags &current,
		uint64 generation,
		const QString &transcript,
		DictationInsertion *insertion);
	[[nodiscard]] bool active() const;
	[[nodiscard]] bool rewrite() const;
	[[nodiscard]] uint64 generation() const;

private:
	DictationDraftSnapshot _snapshot;
	enum class Phase {
		Inactive,
		Recording,
		Recognizing,
	};
	Phase _phase = Phase::Inactive;
	bool _settled = false;
};

struct DictationCaptureFinish {
	uint64 generation = 0;
	bool dictation = false;
	bool send = false;
};

class DictationCaptureMode {
public:
	void start(bool dictation);
	void reject();
	void finish();
	[[nodiscard]] DictationCaptureFinish prepareFinish(bool send);
	void cancelFinish();
	[[nodiscard]] bool accepts(const DictationCaptureFinish &finish) const;
	bool settle(const DictationCaptureFinish &finish);
	[[nodiscard]] bool sendImmediately(bool pauseInsteadSend) const;
	[[nodiscard]] bool blocksOrdinaryListenSend() const;
	[[nodiscard]] bool active() const;

private:
	bool _dictation = false;
	uint64 _generation = 0;
	uint64 _pendingGeneration = 0;
	bool _pending = false;
};

} // namespace HistoryView::Controls
