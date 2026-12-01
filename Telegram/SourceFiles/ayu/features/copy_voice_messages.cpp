/*
This file is part of AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/AyuGram/AyuGramDesktop/blob/dev/LEGAL
*/
#include "ayu/features/copy_voice_messages.h"

#include "ayu/ayu_settings.h"
#include "base/flat_set.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/file_location.h"
#include "core/file_utilities.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "storage/file_download_mtproto.h"
#include "window/window_session_controller.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>

namespace Ayu {
namespace {

constexpr auto kCopyChunkSize = qint64(256 * 1024);

class VoiceSaveJob;

base::flat_set<QString> ReservedNames;
base::flat_map<DocumentData*, VoiceSaveJob*> ActiveExports;

[[nodiscard]] DocumentData *VoiceDocument(not_null<HistoryItem*> item) {
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	return (document
		&& document->isVoiceMessage()
		&& document->size > 0
		&& media->ttlSeconds() == 0
		&& item->allowsMediaDownloadControls()
		&& !item->isAyuNoForwards()
		&& !item->history()->peer->isAyuNoForwards()
		&& !document->forbidsFileSave())
		? document
		: nullptr;
}

[[nodiscard]] QString ReserveName(const QDir &folder, const QString &prefix) {
	auto name = prefix;
	for (auto suffix = 2; ; ++suffix) {
		const auto path = folder.absoluteFilePath(name);
		const auto key = path.toCaseFolded();
		if (!ReservedNames.contains(key)
			&& !QFileInfo::exists(path + u".ogg"_q)
			&& !QFileInfo::exists(path + u".mp3"_q)
			&& !QFileInfo::exists(path + u".m4a"_q)) {
			ReservedNames.emplace(key);
			return path;
		}
		name = prefix + '_' + QString::number(suffix);
	}
}

[[nodiscard]] QString VoiceExtension(not_null<DocumentData*> document) {
	if (document->hasMimeType(u"audio/mp3"_q)
		|| document->hasMimeType(u"audio/mpeg"_q)) {
		return u".mp3"_q;
	} else if (document->hasMimeType(u"audio/mp4"_q)
		|| document->hasMimeType(u"audio/x-m4a"_q)) {
		return u".m4a"_q;
	}
	return u".ogg"_q;
}

[[nodiscard]] QString TemporaryTemplate(const QString &destination) {
	const auto info = QFileInfo(destination);
	return info.absolutePath() + u"/."_q + info.fileName() + u".XXXXXX"_q;
}

[[nodiscard]] bool FinalizeVoiceFile(
		QTemporaryFile &temporary,
		const QString &destination) {
	if (!temporary.rename(destination)) {
		return false;
	}
	temporary.setAutoRemove(false);
	return true;
}

[[nodiscard]] bool SaveLocalVoice(
		const QString &destination,
		const QByteArray &bytes,
		const Core::FileLocation &location,
		qint64 expectedSize) {
	auto temporary = QTemporaryFile(TemporaryTemplate(destination));
	if (!temporary.open()) {
		return false;
	}
	if (bytes.size() == expectedSize) {
		if (temporary.write(bytes) != expectedSize) {
			return false;
		}
	} else {
		if (!location.accessEnable()) {
			return false;
		}
		const auto disableAccess = gsl::finally([&] {
			location.accessDisable();
		});
		auto source = QFile(location.name());
		if (!source.open(QIODevice::ReadOnly)
			|| source.size() != expectedSize) {
			return false;
		}
		while (!source.atEnd()) {
			const auto chunk = source.read(kCopyChunkSize);
			if (chunk.isEmpty() || temporary.write(chunk) != chunk.size()) {
				return false;
			}
		}
	}
	if (temporary.size() != expectedSize || !temporary.flush()) {
		return false;
	}
	temporary.close();
	return FinalizeVoiceFile(temporary, destination);
}

class VoiceSaveJob final : public QObject {
public:
	VoiceSaveJob(
		not_null<Main::Session*> session,
		FullMsgId messageId,
		QString basePath,
		const QString &extension);
	~VoiceSaveJob() override;

	void start();

private:
	void load(not_null<DocumentData*> document);
	void saveLocal(
		const QByteArray &bytes,
		const Core::FileLocation &location,
		qint64 expectedSize);
	void download(not_null<DocumentData*> document);
	void finish(bool saved);
	void stop();

	Main::Session *_session;
	const FullMsgId _messageId;
	const QString _basePath;
	const QString _destination;
	DocumentData *_downloadingDocument = nullptr;
	std::shared_ptr<Data::DocumentMedia> _media;
	std::unique_ptr<QTemporaryFile> _temporary;
	std::unique_ptr<mtpFileLoader> _loader;
	rpl::event_stream<QString> _downloaded;
	rpl::lifetime _existingDownload;
	rpl::lifetime _lifetime;
};

VoiceSaveJob::VoiceSaveJob(
	not_null<Main::Session*> session,
	FullMsgId messageId,
	QString basePath,
	const QString &extension)
: QObject(QCoreApplication::instance())
, _session(session.get())
, _messageId(messageId)
, _basePath(std::move(basePath))
, _destination(_basePath + extension) {
	session->account().sessionChanges(
	) | rpl::on_next([this](Main::Session *current) {
		if (current != _session) {
			stop();
		}
	}, _lifetime);
}

VoiceSaveJob::~VoiceSaveJob() {
	ReservedNames.remove(_basePath.toCaseFolded());
}

void VoiceSaveJob::start() {
	if (!_session) {
		return;
	}
	const auto item = _session->data().message(_messageId);
	const auto document = item ? VoiceDocument(item) : nullptr;
	if (!document || !QDir().mkpath(QFileInfo(_destination).absolutePath())) {
		finish(false);
		return;
	}
	_media = document->createMediaView();
	load(document);
}

void VoiceSaveJob::load(not_null<DocumentData*> document) {
	const auto bytes = _media->bytes();
	const auto location = document->location(true);
	const auto expectedSize = document->size;
	if (bytes.size() == expectedSize || location.check()) {
		saveLocal(bytes, location, expectedSize);
	} else if (document->loading()) {
		_session->data().documentLoadProgress(
		) | rpl::filter([document](not_null<DocumentData*> changed) {
			return (changed == document) && !changed->loading();
		}) | rpl::take(1) | rpl::on_next([this](not_null<DocumentData*>) {
			crl::on_main(this, [this] { start(); });
		}, _existingDownload);
	} else if (const auto active = ActiveExports.find(document.get());
		active != ActiveExports.end()) {
		active->second->_downloaded.events(
		) | rpl::take(1) | rpl::on_next([this, expectedSize](const QString &path) {
			crl::on_main(this, [this, path, expectedSize] {
				if (!_session) {
					return;
				} else if (path.isEmpty()) {
					finish(false);
				} else {
					saveLocal({}, Core::FileLocation(path), expectedSize);
				}
			});
		}, _existingDownload);
	} else {
		download(document);
	}
}

void VoiceSaveJob::saveLocal(
		const QByteArray &bytes,
		const Core::FileLocation &location,
		qint64 expectedSize) {
	auto done = crl::guard(this, [this](bool saved) { finish(saved); });
	crl::async([destination = _destination,
			bytes,
			location,
			expectedSize,
			done = std::move(done)]() mutable {
		const auto saved = SaveLocalVoice(
			destination,
			bytes,
			location,
			expectedSize);
		crl::on_main([done = std::move(done), saved]() mutable {
			done(saved);
		});
	});
}

void VoiceSaveJob::download(not_null<DocumentData*> document) {
	if (!document->hasRemoteLocation()) {
		finish(false);
		return;
	}
	_temporary = std::make_unique<QTemporaryFile>(
		TemporaryTemplate(_destination));
	if (!_temporary->open()) {
		finish(false);
		return;
	}
	const auto path = _temporary->fileName();
	_temporary->close();
	const auto size = document->size;
	// An export path must not replace the document's normal local location.
	_loader = std::make_unique<mtpFileLoader>(
		_session,
		document->videoPreloadLocation(),
		_messageId,
		UnknownFileLocation,
		path,
		size,
		size,
		document->saveToCache() ? LoadToCacheAsWell : LoadToFileOnly,
		LoadFromCloudOrLocal,
		false,
		document->cacheTag());
	_downloadingDocument = document.get();
	ActiveExports.emplace(_downloadingDocument, this);
	_loader->updates(
	) | rpl::on_next_error_done([] {
	}, [this](FileLoader::Error) {
		crl::on_main(this, [this] { finish(false); });
	}, [this, path, size] {
		crl::on_main(this, [this, path, size] {
			if (_session) {
				finish(QFileInfo(path).size() == size
					&& FinalizeVoiceFile(*_temporary, _destination));
			}
		});
	}, _lifetime);
	_loader->start();
}

void VoiceSaveJob::finish(bool saved) {
	if (!_session) {
		return;
	}
	if (const auto document = base::take(_downloadingDocument)) {
		ActiveExports.remove(document);
		_downloaded.fire_copy(saved ? _destination : QString());
	}
	if (!saved) {
		if (const auto controller = _session->tryResolveWindow()) {
			controller->showToast(tr::ayu_SaveCopiedVoiceFailed(
				tr::now,
				lt_filename,
				QFileInfo(_destination).fileName()));
		}
	}
	stop();
}

void VoiceSaveJob::stop() {
	_session = nullptr;
	if (const auto document = base::take(_downloadingDocument)) {
		ActiveExports.remove(document);
	}
	_existingDownload.destroy();
	_lifetime.destroy();
	_loader.reset();
	_temporary.reset();
	_media.reset();
	deleteLater();
}

} // namespace

HistoryCopiedVoiceNames PrepareCopiedVoiceMessages(
	not_null<Main::Session*> session,
	const std::vector<HistorySelectedTextEntry> &entries,
	HistorySelectedTextMode mode) {
	auto result = HistoryCopiedVoiceNames();
	if (mode == HistorySelectedTextMode::Read
		|| !AyuSettings::getInstance().saveCopiedVoiceMessages()) {
		return result;
	}
	if (mode == HistorySelectedTextMode::CopyPreview) {
		if (entries.size() == 1
			&& !entries.front().group
			&& VoiceDocument(entries.front().item)) {
			result.emplace(
				entries.front().item->fullId(),
				tr::lng_in_dlg_audio(tr::now));
		}
		return result;
	}
	const auto configured = Core::App().settings().downloadPath();
	const auto folder = QDir((configured.isEmpty()
		|| configured == FileDialog::Tmp())
		? File::DefaultDownloadPath(session)
		: configured);
	const auto prefix = u"audio_"_q
		+ QDateTime::currentDateTime().toString(u"yyyy-MM-dd_HH-mm-ss"_q);
	for (const auto &entry : entries) {
		const auto id = entry.item->fullId();
		const auto document = entry.group ? nullptr : VoiceDocument(entry.item);
		if (!document || result.contains(id)) {
			continue;
		}
		const auto path = ReserveName(folder, prefix);
		result.emplace(id, QFileInfo(path).fileName());
		const auto job = new VoiceSaveJob(
			session,
			id,
			path,
			VoiceExtension(document));
		crl::on_main(job, [job] { job->start(); });
	}
	return result;
}

} // namespace Ayu
