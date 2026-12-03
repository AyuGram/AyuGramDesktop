/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "history/view/controls/history_view_dictation.h"

class QWidget;

namespace Main {
class SessionShow;
} // namespace Main

namespace HistoryView::Controls {

class DictationController final {
public:
	struct Callbacks {
		Fn<TextWithTags()> currentText;
		Fn<DictationCursor()> cursor;
		Fn<void(TextWithTags, int)> apply;
		Fn<void()> changed;
		Fn<void()> rewrite;
		Fn<bool()> targetValid;
	};

	DictationController(
		std::shared_ptr<Main::SessionShow> show,
		QWidget *guard,
		Callbacks callbacks);

	[[nodiscard]] bool begin(bool rewrite);
	void finish(const QByteArray &bytes);
	void cancel();
	[[nodiscard]] bool active() const;

private:
	std::shared_ptr<Main::SessionShow> _show;
	QWidget *_guard = nullptr;
	Callbacks _callbacks;
	DictationDraftSession _session;
	uint64 _generation = 0;
};

} // namespace HistoryView::Controls
