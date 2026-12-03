/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "history/view/controls/history_view_dictation_controller.h"

#include "boxes/local_transcription_box.h"
#include "core/file_location.h"
#include "crl/crl.h"

namespace HistoryView::Controls {

DictationController::DictationController(
	std::shared_ptr<Main::SessionShow> show,
	QWidget *guard,
	Callbacks callbacks)
: _show(std::move(show))
, _guard(guard)
, _callbacks(std::move(callbacks)) {
}

bool DictationController::begin(bool rewrite) {
	if (!_callbacks.targetValid || !_callbacks.targetValid()) {
		return false;
	}
	const auto generation = _generation + 1;
	const auto started = _session.start({
		.text = _callbacks.currentText(),
		.cursor = _callbacks.cursor(),
		.generation = generation,
		.rewrite = rewrite,
	});
	if (started) {
		_generation = generation;
	}
	return started;
}

void DictationController::finish(const QByteArray &bytes) {
	if (!_session.active()) {
		return;
	} else if (bytes.isEmpty() || !_callbacks.targetValid()) {
		cancel();
		return;
	}
	_session.finishCapture();
	const auto generation = _session.generation();
	Ui::TranscribeLocalFile(
		_show,
		{},
		bytes,
		crl::guard(_guard, [=](::Media::Speech::Transcript transcript) {
			if (generation != _generation) {
				return;
			} else if (!_callbacks.targetValid()) {
				cancel();
				return;
			}
			const auto rewrite = _session.rewrite();
			auto insertion = DictationInsertion();
			const auto result = _session.apply(
				_callbacks.currentText(),
				generation,
				transcript.text,
				&insertion);
			if (result == DictationApplyResult::Applied) {
				_callbacks.apply(insertion.text, insertion.cursorPosition);
				if (rewrite) {
					_callbacks.rewrite();
				}
			} else if (result == DictationApplyResult::Changed) {
				_callbacks.changed();
			}
		}),
		crl::guard(_guard, [=] {
			if (generation == _generation) {
				cancel();
			}
		}));
}

void DictationController::cancel() {
	if (_session.active()) {
		++_generation;
		_session.cancel();
	}
}

bool DictationController::active() const {
	return _session.active();
}

} // namespace HistoryView::Controls
