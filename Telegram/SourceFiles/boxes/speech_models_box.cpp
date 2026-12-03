/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/speech_models_box.h"

#include "data/data_file_origin.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "mtproto/sender.h"
#include "storage/file_download_mtproto.h"
#include "storage/storage_account.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"

#include <tinyasr.h>
#include <QtCore/QDir>
#include <QtCore/QLocale>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>

namespace Ui {
namespace {

namespace Speech = Media::Speech;
constexpr auto kInstalledPref = "speech_last_model"_cs;

struct Model {
	QString key;
	StorageFileLocation location;
	int64 size = 0;
};

struct Catalog {
	std::optional<Model> vad;
	QMap<QString, Model> languages;
	QMap<QString, Model> models;
	QMap<QString, QStringList> modelLanguages;
};

[[nodiscard]] QString LanguageName(const QString &code) {
	const auto locale = QLocale(code);
	const auto name = locale.nativeLanguageName();
	return name.isEmpty() || locale.language() == QLocale::C ? code : name;
}

[[nodiscard]] bool ValidLanguage(const QString &code) {
	static const auto pattern = QRegularExpression(
		u"\\A[A-Za-z][A-Za-z0-9_-]{0,23}\\z"_q);
	return pattern.match(code).hasMatch();
}

[[nodiscard]] bool ValidLanguageSelection(const QString &selection) {
	const auto languages = selection.split(u',');
	for (const auto &language : languages) {
		if (!ValidLanguage(language)) {
			return false;
		}
	}
	return !languages.isEmpty();
}

[[nodiscard]] Catalog ParseCatalog(
		const MTPVector<MTPTranscriptionModel> &result,
		UserId self) {
	auto catalog = Catalog();
	for (const auto &entry : result.v) {
		const auto &data = entry.data();
		if (data.vdocument().type() != mtpc_document || data.vversion().v < 0) {
			continue;
		}
		const auto &doc = data.vdocument().c_document();
		const auto size = doc.vsize().v;
		if (!doc.vid().v || !doc.vdc_id().v || size <= 0 || size > Speech::kModelLimit) {
			continue;
		}
		const auto model = Model{
			QString::number(uint64(doc.vid().v)) + '-' + QString::number(data.vversion().v),
			StorageFileLocation(doc.vdc_id().v, self, MTP_inputDocumentFileLocation(
				doc.vid(), doc.vaccess_hash(), doc.vfile_reference(), MTP_string())),
			int64(size),
		};
		auto languages = QStringList();
		for (const auto &lang : data.vlanguages().v) {
			const auto code = qs(lang);
			if (code == u"silero-vad") {
				if (size <= Speech::kVadLimit) {
					catalog.vad = model;
				}
			} else if (ValidLanguage(code) && code != u"tinylid") {
				if (!catalog.languages.contains(code)) {
					catalog.languages.insert(code, model);
				}
				if (!languages.contains(code)) {
					languages.push_back(code);
				}
			}
		}
		if (!languages.isEmpty()) {
			catalog.models.insert(model.key, model);
			if (languages.size() > 1) {
				catalog.modelLanguages.insert(model.key, languages);
			}
		}
	}
	return catalog;
}

[[nodiscard]] QString InstalledPath(const QString &folder, const QString &key) {
	static const auto pattern = QRegularExpression(u"\\A[0-9]{1,20}-[0-9]{1,10}\\z"_q);
	return pattern.match(key).hasMatch() ? folder + '/' + key : QString();
}

[[nodiscard]] bool IsInstalled(const QString &path, int limit) {
	const auto info = QFileInfo(path);
	return info.isFile() && info.size() > 0 && info.size() <= limit;
}

[[nodiscard]] QString ModelFolder(not_null<Main::Session*> session) {
	return session->local().basePath() + u"/speech-models"_q;
}


[[nodiscard]] bool HasOtherInstalledAsr(
		const QString &folder,
		const QString &asr,
		const QString &vad) {
	for (const auto &file : QDir(folder).entryList(QDir::Files)) {
		if (file == asr || file == vad) {
			continue;
		}
		const auto path = InstalledPath(folder, file);
		if (!path.isEmpty() && IsInstalled(path, Speech::kModelLimit)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] std::optional<Speech::ModelFiles> LastModel(not_null<Main::Session*> session) {
	const auto keys = session->local().readPref<QString>(kInstalledPref, {}).split('/');
	if (keys.size() != 3 || !ValidLanguageSelection(keys[2])) {
		return std::nullopt;
	}
	const auto folder = ModelFolder(session);
	const auto files = Speech::ModelFiles{
		InstalledPath(folder, keys[0]), InstalledPath(folder, keys[1]), keys[2].toUtf8() };
	return IsInstalled(files.asr, Speech::kModelLimit) && IsInstalled(files.vad, Speech::kVadLimit)
		? std::make_optional(files) : std::nullopt;
}

class ModelPicker final {
public:
	ModelPicker(
		not_null<GenericBox*> box,
		not_null<Main::Session*> session,
		Fn<void(Speech::ModelFiles)> ready,
		Fn<void()> cancelled);
	~ModelPicker();

private:
	[[nodiscard]] QString path(const QString &key) const;
	[[nodiscard]] bool installed(const QString &key, int limit) const;
	void choose(const QString &asr, const QString &vad, const QString &code);
	void request();
	void addRows(const Catalog &catalog);
	void download(Model model, Model vad, QString code, bool replace);
	void remove(Model model, Model vad, QString code, bool asrConfirmedUnshared);
	void install(Model model, int limit, bool replace, Fn<void(bool)> done);
	void fail();
	void stop();

	const not_null<GenericBox*> _box;
	const not_null<Main::Session*> _session;
	const QString _folder;
	const Fn<void(Speech::ModelFiles)> _ready;
	Fn<void()> _cancelled;
	const std::shared_ptr<std::atomic<bool>> _stopped = std::make_shared<std::atomic<bool>>(false);
	MTP::Sender _api;
	mtpRequestId _apiRequestId = 0;
	FlatLabel *_status = nullptr;
	VerticalLayout *_rows = nullptr;
	std::shared_ptr<QTemporaryDir> _temp;
	std::unique_ptr<mtpFileLoader> _loader;
	bool _busy = false;
};

ModelPicker::ModelPicker(
	not_null<GenericBox*> box,
	not_null<Main::Session*> session,
	Fn<void(Speech::ModelFiles)> ready,
	Fn<void()> cancelled)
: _box(box)
, _session(session)
, _folder(ModelFolder(session))
, _ready(std::move(ready))
, _cancelled(std::move(cancelled))
, _api(&session->mtp()) {
	box->setTitle(tr::lng_local_speech_title());
	box->addRow(object_ptr<FlatLabel>(box, tr::lng_local_speech_pick()));
	_status = box->addRow(object_ptr<FlatLabel>(box, tr::lng_contacts_loading()));
	const auto keys = session->local().readPref<QString>(kInstalledPref, {}).split('/');
	if (keys.size() == 3 && ValidLanguageSelection(keys[2])
		&& installed(keys[0], Speech::kModelLimit) && installed(keys[1], Speech::kVadLimit)) {
		const auto row = box->addRow(object_ptr<LinkButton>(box, tr::lng_local_speech_installed(
			tr::now,
			lt_language,
			keys[2].contains(u',')
				? tr::lng_settings_angle_backend_auto(tr::now)
				: LanguageName(keys[2]))));
		row->setClickedCallback([=] { choose(keys[0], keys[1], keys[2]); });
	}
	_rows = box->addRow(object_ptr<VerticalLayout>(box));
	box->boxClosing() | rpl::on_next([=] {
		stop();
		if (const auto cancelled = base::take(_cancelled)) {
			cancelled();
		}
	}, box->lifetime());
	box->lifetime().add([stopped = _stopped] { stopped->store(true); });
	session->account().sessionChanges() | rpl::on_next([=] {
		stop();
		box->closeBox();
	}, box->lifetime());
	box->addLeftButton(tr::lng_bot_download_retry(), [=] { request(); });
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	request();
}

ModelPicker::~ModelPicker() {
	stop();
}

void ModelPicker::stop() {
	if (_stopped->exchange(true)) {
		return;
	}
	_api.request(_apiRequestId).cancel();
	if (_loader) {
		_loader->lifetime().destroy();
		_loader = nullptr;
	}
}

QString ModelPicker::path(const QString &key) const {
	return InstalledPath(_folder, key);
}

bool ModelPicker::installed(const QString &key, int limit) const {
	return IsInstalled(path(key), limit);
}

void ModelPicker::choose(const QString &asr, const QString &vad, const QString &code) {
	if (_stopped->load() || !_session->localSpeechAvailable() || !ValidLanguageSelection(code)) {
		return;
	} else if (!installed(asr, Speech::kModelLimit) || !installed(vad, Speech::kVadLimit)) {
		fail();
		return;
	}
	const auto files = Speech::ModelFiles{ path(asr), path(vad), code.toUtf8() };
	if (!Speech::RegisterSpeechModelUsage(_folder, asr, vad, code)) {
		_status->setText(tr::lng_local_speech_metadata_error(tr::now));
		return;
	}
	_session->local().writePref<QString>(kInstalledPref, asr + '/' + vad + '/' + code);
	const auto deliver = _ready;
	_cancelled = nullptr;
	_box->closeBox();
	deliver(files);
}

void ModelPicker::request() {
	if (_busy || _stopped->load() || !_session->localSpeechAvailable()) {
		return;
	}
	_busy = true;
	_status->setText(tr::lng_contacts_loading(tr::now));
	_rows->clear();
	_apiRequestId = _api.request(MTPmessages_GetTranscriptionModels(MTP_int(tinyasr_version()))
	).done([=](const MTPVector<MTPTranscriptionModel> &result) {
		_apiRequestId = 0;
		_busy = false;
		if (!_stopped->load()) {
			addRows(ParseCatalog(result, _session->userId()));
		}
	}).fail([=](const MTP::Error &error) {
		_apiRequestId = 0;
		_busy = false;
		_status->setText(MTP::IgnoreError(error) ? QString() : tr::lng_local_speech_model_error(tr::now));
	}).send();
}

void ModelPicker::addRows(const Catalog &catalog) {
	if (!catalog.vad || catalog.languages.isEmpty() || !_session->localSpeechAvailable()) {
		_status->setText(tr::lng_local_speech_unavailable(tr::now));
		return;
	}
	_status->setText({});
	const auto vad = *catalog.vad;
	for (auto i = catalog.modelLanguages.cbegin(); i != catalog.modelLanguages.cend(); ++i) {
		const auto model = catalog.models.value(i.key());
		const auto code = i.value().join(u',');
		const auto cached = installed(model.key, Speech::kModelLimit) && installed(vad.key, Speech::kVadLimit);
		const auto name = tr::lng_settings_angle_backend_auto(tr::now);
		const auto size = QLocale().formattedDataSize(model.size + vad.size);
		if (cached) {
			const auto use = _rows->add(object_ptr<LinkButton>(_rows, tr::lng_local_speech_installed(
				tr::now, lt_language, name)));
			use->setClickedCallback([=] { choose(model.key, vad.key, code); });
			const auto removeRow = _rows->add(object_ptr<LinkButton>(
				_rows,
				tr::lng_local_speech_delete(tr::now)));
			removeRow->setClickedCallback([=] {
				const auto confirmedUnshared = ranges::count_if(
					catalog.languages,
					[&](const Model &candidate) { return candidate.key == model.key; }) == 1;
				remove(model, vad, code, confirmedUnshared);
			});
		}
		const auto text = cached
			? tr::lng_local_speech_redownload(tr::now, lt_language, name, lt_size, size)
			: tr::lng_local_speech_choose(tr::now, lt_language, name, lt_size, size);
		const auto row = _rows->add(object_ptr<LinkButton>(_rows, text));
		row->setClickedCallback([=] { download(model, vad, code, cached); });
	}
	for (auto i = catalog.languages.cbegin(); i != catalog.languages.cend(); ++i) {
		const auto model = i.value();
		const auto code = i.key();
		const auto cached = installed(model.key, Speech::kModelLimit) && installed(vad.key, Speech::kVadLimit);
		const auto name = LanguageName(code);
		const auto size = QLocale().formattedDataSize(model.size + vad.size);
		if (cached) {
			const auto use = _rows->add(object_ptr<LinkButton>(_rows, tr::lng_local_speech_installed(
				tr::now, lt_language, name)));
			use->setClickedCallback([=] { choose(model.key, vad.key, code); });
			const auto removeRow = _rows->add(object_ptr<LinkButton>(
				_rows,
				tr::lng_local_speech_delete(tr::now)));
			removeRow->setClickedCallback([=] {
				const auto confirmedUnshared = ranges::count_if(
					catalog.languages,
					[&](const Model &candidate) { return candidate.key == model.key; }) == 1;
				remove(model, vad, code, confirmedUnshared);
			});
		}
		const auto text = cached
			? tr::lng_local_speech_redownload(tr::now, lt_language, name, lt_size, size)
			: tr::lng_local_speech_choose(tr::now, lt_language, name, lt_size, size);
		const auto row = _rows->add(object_ptr<LinkButton>(_rows, text));
		row->setClickedCallback([=] { download(model, vad, code, cached); });
	}
}


void ModelPicker::remove(
		Model model,
		Model vad,
		QString code,
		bool asrConfirmedUnshared) {
	if (_busy || _stopped->load()) {
		return;
	}
	const auto current = _session->local().readPref<QString>(kInstalledPref, {}).split('/');
	const auto asrPath = path(model.key);
	const auto vadPath = path(vad.key);
	auto options = Speech::SpeechModelDeletionOptions{
		.activeAsr = Speech::SpeechModelFileInUse(asrPath) ? model.key : QString(),
		.activeVad = Speech::SpeechModelFileInUse(vadPath) ? vad.key : QString(),
		.asrConfirmedUnshared = asrConfirmedUnshared,
		.noOtherInstalledAsr = !HasOtherInstalledAsr(_folder, model.key, vad.key),
	};
	const auto deletion = Speech::DeleteSpeechModel(
		_folder,
		model.key,
		vad.key,
		code,
		options);
	if (deletion.status == Speech::SpeechModelDeleteStatus::Active) {
		_status->setText(tr::lng_local_speech_model_in_use(tr::now));
		return;
	} else if (deletion.status == Speech::SpeechModelDeleteStatus::MetadataError) {
		_status->setText(tr::lng_local_speech_metadata_error(tr::now));
		return;
	} else if (deletion.status == Speech::SpeechModelDeleteStatus::FileError
		|| deletion.status == Speech::SpeechModelDeleteStatus::PartialFileError) {
		if (!deletion.partialFiles
			&& !Speech::RegisterSpeechModelUsage(_folder, model.key, vad.key, code)) {
			_status->setText(tr::lng_local_speech_metadata_error(tr::now));
		} else {
			_status->setText(tr::lng_local_speech_model_error(tr::now));
		}
		return;
	} else if (deletion.status == Speech::SpeechModelDeleteStatus::Retained) {
		_status->setText(tr::lng_local_speech_model_shared(tr::now));
		return;
	}
	if (current.size() == 3 && current[0] == model.key) {
		_session->local().clearPref(kInstalledPref);
	}
	_status->setText(tr::lng_local_speech_deleted(tr::now));
	request();
}

void ModelPicker::fail() {
	_busy = false;
	if (!_stopped->load()) {
		_status->setText(tr::lng_local_speech_model_error(tr::now));
	}
}

void ModelPicker::download(Model model, Model vad, QString code, bool replace) {
	if (_busy || _stopped->load() || !_session->localSpeechAvailable()) {
		return;
	}
	_busy = true;
	if (!QDir().mkpath(_folder)) {
		fail();
		return;
	}
	_temp = std::make_shared<QTemporaryDir>(_folder + u"/download-XXXXXX"_q);
	if (!_temp->isValid()) {
		fail();
		return;
	}
	install(vad, Speech::kVadLimit, replace, [=](bool ok) {
		if (!ok) {
			fail();
			return;
		}
		install(model, Speech::kModelLimit, replace, [=](bool ok) {
			if (ok) {
				choose(model.key, vad.key, code);
			} else {
				fail();
			}
		});
	});
}

void ModelPicker::install(Model model, int limit, bool replace, Fn<void(bool)> done) {
	if (_stopped->load() || !_session->localSpeechAvailable()) {
		return;
	} else if (!replace && installed(model.key, limit)) {
		done(true);
		return;
	}
	const auto target = path(model.key);
	const auto source = _temp->filePath(model.key + u".gz"_q);
	_loader = std::make_unique<mtpFileLoader>(_session, model.location, Data::FileOrigin(),
		UnknownFileLocation, source, model.size, model.size, LoadToFileOnly, LoadFromCloudOrLocal, false, 0);
	const auto stopped = _stopped;
	const auto temp = _temp;
	const auto finish = crl::guard(_box, [=](bool ok) {
		if (!stopped->load()) {
			done(ok);
		}
	});
	_loader->updates() | rpl::on_next_error_done([=] {
		_status->setText(tr::lng_local_speech_downloading(tr::now, lt_percent,
			QString::number(int(100 * _loader->currentProgress()))));
	}, [=](FileLoader::Error) {
		crl::on_main([=] { finish(false); });
	}, [=] {
		if (!stopped->load() && !_loader->cancelled()) {
			crl::async([=] {
				const auto ok = temp->isValid() && QFileInfo(source).size() == model.size
					&& Speech::UnpackModel(source, target, limit, [=] { return stopped->load(); });
				crl::on_main([=] { finish(ok); });
			});
		}
	}, _loader->lifetime());
	_loader->start();
}

} // namespace

void ChooseSpeechModel(
		std::shared_ptr<Main::SessionShow> show,
		Fn<void(Media::Speech::ModelFiles)> ready,
		bool reuseInstalled,
		Fn<void()> cancelled,
		Fn<void(not_null<GenericBox*>)> opened) {
	if (show && show->valid() && show->session().localSpeechAvailable()) {
		if (reuseInstalled) {
			if (auto files = LastModel(&show->session())) {
				ready(std::move(*files));
				return;
			}
		}
		show->showBox(Box([=](not_null<GenericBox*> box) {
			if (opened) {
				opened(box);
			}
			box->lifetime().make_state<ModelPicker>(box, &show->session(), ready, cancelled);
		}), LayerOption::KeepOther);
	} else if (cancelled) {
		cancelled();
	}
}

} // namespace Ui
