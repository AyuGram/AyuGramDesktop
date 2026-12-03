/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/local_transcription_box.h"

#include "api/api_transcribes.h"
#include "apiwrap.h"
#include "boxes/speech_models_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/file_location.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "media/audio/media_audio_speech_loader.h"
#include "storage/file_download_mtproto.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>
#include <QtCore/QTemporaryDir>

#include <atomic>

namespace Ui {
namespace {

namespace Speech = Media::Speech;

[[nodiscard]] DocumentData *Voice(HistoryItem *item) {
	if (!item || item->isAdminLogEntry() || item->isScheduled() || !item->media()
		|| item->media()->ttlSeconds() || item->isAyuNoForwards()
		|| item->history()->peer->isAyuNoForwards()) {
		return nullptr;
	}
	const auto doc = item->media()->document();
	return (doc && (doc->isVoiceMessage() || doc->isVideoMessage())) ? doc : nullptr;
}

struct AudioInput {
	Core::FileLocation location;
	QByteArray bytes;
	std::shared_ptr<QTemporaryDir> temporary;
};

using Stopped = std::shared_ptr<std::atomic<bool>>;

[[nodiscard]] Stopped SetupBox(
		not_null<GenericBox*> box,
		not_null<Main::Session*> session,
		Stopped stopped = std::make_shared<std::atomic<bool>>(false)) {
	box->setTitle(tr::lng_local_speech_title());
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	box->boxClosing() | rpl::on_next([=] { stopped->store(true); }, box->lifetime());
	box->lifetime().add([=] { stopped->store(true); });
	session->account().sessionChanges() | rpl::on_next([=] {
		stopped->store(true);
		box->closeBox();
	}, box->lifetime());
	return stopped;
}

void Run(
		not_null<GenericBox*> box,
		not_null<FlatLabel*> status,
		not_null<Main::Session*> session,
		Stopped stopped,
		Speech::ModelFiles files,
		AudioInput input,
		Fn<void(Speech::Transcript)> ready,
		std::shared_ptr<bool> delivered = nullptr) {
	status->setText(tr::lng_local_speech_working(tr::now));
	const auto finish = crl::guard(box, [=](Speech::Result result) {
		if (stopped->load()) {
			return;
		} else if (!session->localSpeechAvailable()) {
			box->closeBox();
		} else if (const auto error = std::get_if<Speech::Error>(&result)) {
			status->setText((*error == Speech::Error::NoSpeech)
				? tr::lng_local_speech_empty(tr::now)
				: (*error == Speech::Error::Model || *error == Speech::Error::Language)
				? tr::lng_local_speech_model_error(tr::now)
				: tr::lng_local_speech_audio_error(tr::now));
		} else {
			const auto deliver = ready;
			if (delivered) {
				*delivered = true;
			}
			box->closeBox();
			deliver(std::get<Speech::Transcript>(std::move(result)));
		}
	});
	crl::async([=, lease = Speech::LeaseSpeechModelFiles(files.asr, files.vad)] {
		const auto cancelled = [=] { return stopped->load(); };
		auto decoded = Speech::DecodeAudio(input.location, input.bytes, cancelled);
		auto result = [&]() -> Speech::Result {
			if (const auto error = std::get_if<Speech::Error>(&decoded)) {
				return *error;
			}
			const auto model = Speech::ReadModel(files.asr, Speech::kModelLimit);
			const auto vad = Speech::ReadModel(files.vad, Speech::kVadLimit);
			return Speech::Recognize(model, vad, std::get<std::vector<float>>(decoded), files.language, cancelled);
		}();
		crl::on_main([finish, result = std::move(result)]() mutable { finish(std::move(result)); });
	});
}

void LoadDocument(
		not_null<GenericBox*> box,
		not_null<DocumentData*> doc,
		Data::FileOrigin origin,
		Stopped stopped,
		Fn<void(std::optional<AudioInput>)> ready) {
	const auto media = doc->createMediaView();
	if (media->loaded(true)) {
		ready(AudioInput{ doc->location(true), media->bytes() });
		return;
	}
	const auto temp = std::make_shared<QTemporaryDir>();
	const auto location = doc->videoPreloadLocation();
	if (!temp->isValid() || !location.valid() || doc->size <= 0) {
		ready(std::nullopt);
		return;
	}
	const auto file = temp->filePath(u"audio"_q);
	const auto loader = box->lifetime().make_state<std::unique_ptr<mtpFileLoader>>(
		std::make_unique<mtpFileLoader>(&doc->session(), location, origin, UnknownFileLocation,
			file, doc->size, doc->size, LoadToFileOnly, LoadFromCloudOrLocal, false, 0));
	const auto stop = [=] {
		if (*loader) {
			(*loader)->lifetime().destroy();
			loader->reset();
		}
	};
	box->boxClosing() | rpl::on_next(stop, box->lifetime());
	(*loader)->updates() | rpl::on_next_error_done([] {}, [=](FileLoader::Error) {
		if (!stopped->load()) {
			ready(std::nullopt);
		}
	}, [=] {
		if (!stopped->load() && *loader && !(*loader)->cancelled()) {
			ready(AudioInput{ Core::FileLocation(file), {}, temp });
		}
	}, (*loader)->lifetime());
	(*loader)->start();
}

void LoadVoice(
		not_null<GenericBox*> box,
		not_null<DocumentData*> doc,
		FullMsgId id,
		Stopped stopped,
		Fn<void(std::optional<AudioInput>)> ready) {
	LoadDocument(box, doc, Data::FileOriginMessage(id), stopped, std::move(ready));
}

void VoiceBox(
		not_null<GenericBox*> box,
		not_null<Main::Session*> session,
		FullMsgId id,
		Speech::ModelFiles files) {
	const auto stopped = SetupBox(box, session);
	const auto doc = Voice(session->data().message(id));
	const auto status = box->addRow(object_ptr<FlatLabel>(box, tr::lng_local_speech_audio_loading()));
	if (!doc) {
		status->setText(tr::lng_local_speech_audio_error(tr::now));
		return;
	} else if (doc->duration() > (crl::time(Speech::kMaxSamples) * 1000 / Speech::kSampleRate)) {
		status->setText(tr::lng_audio_transcribe_long(tr::now));
		return;
	}
	session->data().itemRemoved() | rpl::on_next([=](not_null<const HistoryItem*> item) {
		if (item->fullId() == id) {
			stopped->store(true);
			box->closeBox();
		}
	}, box->lifetime());
	LoadVoice(box, doc, id, stopped, [=,
		lease = Speech::LeaseSpeechModelFiles(files.asr, files.vad)
	](std::optional<AudioInput> input) {
		if (!input || !session->localSpeechAvailable() || Voice(session->data().message(id)) != doc) {
			status->setText(tr::lng_local_speech_audio_error(tr::now));
			return;
		}
		Run(box, status, session, stopped, files, std::move(*input), [=](Speech::Transcript result) {
			const auto item = session->data().message(id);
			if (Voice(item) == doc) {
				session->api().transcribes().applyLocal(item, std::move(result));
			}
		});
	});
}

} // namespace

bool CanTranscribeOnDevice(HistoryItem *item) {
	return Voice(item) && item->history()->session().localSpeechAvailable();
}

void TranscribeVoiceOnDevice(
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item) {
	if (&item->history()->session() != &controller->session() || !CanTranscribeOnDevice(item)) {
		return;
	}
	const auto show = controller->uiShow();
	const auto id = item->fullId();
	ChooseSpeechModel(show, [=](Speech::ModelFiles files) {
		if (show->valid()) {
			show->showBox(Box(VoiceBox, &show->session(), id, std::move(files)), LayerOption::KeepOther);
		}
	}, true);
}

void AddLocalTranscriptionAction(
		not_null<PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		HistoryItem *item) {
	if (!CanTranscribeOnDevice(item) || &item->history()->session() != &controller->session()) {
		return;
	}
	const auto id = item->fullId();
	menu->addAction(tr::lng_local_speech_action(tr::now), crl::guard(controller, [=] {
		if (const auto current = controller->session().data().message(id)) {
			TranscribeVoiceOnDevice(controller, current);
		}
	}));
}

void TranscribeLocalFile(
		std::shared_ptr<Main::SessionShow> show,
		Core::FileLocation location,
		QByteArray data,
		Fn<void(Speech::Transcript)> ready,
		Fn<void()> cancelled) {
	ChooseSpeechModel(show, [=](Speech::ModelFiles files) {
		if (!show->valid()) {
			return;
		}
		show->showBox(Box([=](not_null<GenericBox*> box) {
			const auto session = &show->session();
			const auto stopped = SetupBox(box, session);
			const auto delivered = std::make_shared<bool>(false);
			if (cancelled) {
				box->boxClosing() | rpl::on_next([=] {
					if (!*delivered) {
						cancelled();
					}
				}, box->lifetime());
			}
			const auto status = box->addRow(object_ptr<FlatLabel>(box, tr::lng_local_speech_working()));
			Run(box, status, session, stopped, files, AudioInput{ location, data }, ready, delivered);
		}), LayerOption::KeepOther);
	}, true, cancelled);
}

Fn<void()> TranscribeDocumentOnDevice(
		std::shared_ptr<Main::SessionShow> show,
		not_null<DocumentData*> document,
		Data::FileOrigin origin,
		Fn<void(Speech::Transcript)> ready,
		Fn<void()> cancelled) {
	const auto request = std::make_shared<std::atomic<bool>>(false);
	const auto dialog = std::make_shared<QPointer<GenericBox>>();
	const auto cancel = [=] {
		request->store(true);
		if (cancelled) {
			cancelled();
		}
	};
	ChooseSpeechModel(show, [=](Speech::ModelFiles files) {
		if (!show->valid() || request->load()) {
			return;
		}
		show->showBox(Box([=](not_null<GenericBox*> box) {
			const auto session = &show->session();
			*dialog = box.get();
			const auto stopped = SetupBox(box, session, request);
			const auto delivered = std::make_shared<bool>(false);
			if (cancelled) {
				box->boxClosing() | rpl::on_next([=] {
					if (!*delivered) {
						cancelled();
					}
				}, box->lifetime());
			}
			const auto status = box->addRow(object_ptr<FlatLabel>(box, tr::lng_local_speech_audio_loading()));
			LoadDocument(box, document, origin, stopped, [=,
				lease = Speech::LeaseSpeechModelFiles(files.asr, files.vad)
			](std::optional<AudioInput> input) {
				if (!input) {
					if (!stopped->load()) {
						status->setText(tr::lng_local_speech_audio_error(tr::now));
					}
					return;
				}
				Run(box, status, session, stopped, files, std::move(*input), ready, delivered);
			});
		}), LayerOption::KeepOther);
	}, true, cancel, [=](not_null<GenericBox*> box) {
		*dialog = box.get();
	});
	return [=] {
		request->store(true);
		if (const auto box = std::exchange(*dialog, nullptr)) {
			box->closeBox();
		}
	};
}

} // namespace Ui
