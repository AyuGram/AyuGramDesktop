/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/audio/media_audio_transcription.h"

#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <QtCore/QFileInfo>
#include <QtCore/QUuid>
#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonArray>
#include <QtCore/QMutex>
#include <zlib.h>

#include <map>

namespace Media::Speech {

namespace {

QMutex LeaseMutex;
std::map<QString, int> LeaseCounts;

void LeaseIncrement(const QString &path) {
	if (!path.isEmpty()) {
		++LeaseCounts[path];
	}
}

void LeaseDecrement(const QString &path) {
	if (path.isEmpty()) {
		return;
	}
	const auto i = LeaseCounts.find(path);
	if (i != LeaseCounts.end() && !--i->second) {
		LeaseCounts.erase(i);
	}
}

} // namespace

SpeechModelLease LeaseSpeechModelFiles(const QString &asr, const QString &vad) {
	{
		const auto lock = QMutexLocker(&LeaseMutex);
		LeaseIncrement(asr);
		LeaseIncrement(vad);
	}
	return SpeechModelLease(new char(), [asr, vad](void *token) {
		delete static_cast<char*>(token);
		const auto lock = QMutexLocker(&LeaseMutex);
		LeaseDecrement(asr);
		LeaseDecrement(vad);
	});
}

bool SpeechModelFileInUse(const QString &path) {
	const auto lock = QMutexLocker(&LeaseMutex);
	return LeaseCounts.contains(path);
}


namespace {

[[nodiscard]] QString UsagePath(const QString &folder) {
	return folder + u"/usage.json"_q;
}


[[nodiscard]] QString ModelPath(const QString &folder, const QString &key) {
	return (key.isEmpty() || key.contains(u'/') || key.contains(u'\\') || key == u".."_q)
		? QString() : folder + u'/' + key;
}

struct UsageData {
	QJsonObject object;
	SpeechModelUsageState state = SpeechModelUsageState::Missing;
};

[[nodiscard]] bool ValidUsageLanguages(QStringView selection) {
	if (selection.isEmpty() || selection.size() > 1024) {
		return false;
	}
	for (const auto part : selection.split(u',')) {
		if (part.isEmpty() || part.size() > 24) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool ValidUsageEntry(const QString &key, const QJsonValue &value) {
	if ((!key.startsWith(u"asr:"_q) && !key.startsWith(u"vad:"_q))
		|| key.size() > 260 || !value.isArray()) {
		return false;
	}
	for (const auto entry : value.toArray()) {
		const auto language = entry.toString();
		if (!ValidUsageLanguages(language)) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] UsageData ReadUsage(const QString &folder) {
	const auto path = UsagePath(folder);
	const auto info = QFileInfo(path);
	if (!info.exists()) {
		return { {}, SpeechModelUsageState::Missing };
	} else if (!info.isFile()) {
		return { {}, SpeechModelUsageState::Unreadable };
	} else if (info.size() > kSpeechModelUsageLimit) {
		return { {}, SpeechModelUsageState::Oversize };
	} else if (!info.size()) {
		return { {}, SpeechModelUsageState::Malformed };
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return { {}, SpeechModelUsageState::Unreadable };
	}
	const auto bytes = file.readAll();
	if (bytes.size() != info.size()) {
		return { {}, SpeechModelUsageState::Unreadable };
	}
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(bytes, &error);
	if (error.error != QJsonParseError::NoError || !document.isObject()) {
		return { {}, SpeechModelUsageState::Malformed };
	}
	const auto object = document.object();
	for (auto i = object.begin(); i != object.end(); ++i) {
		if (!ValidUsageEntry(i.key(), i.value())) {
			return { {}, SpeechModelUsageState::Malformed };
		}
	}
	return { object, SpeechModelUsageState::Valid };
}

[[nodiscard]] bool WriteUsage(const QString &folder, const QJsonObject &object) {
	if (!QDir().mkpath(folder)) {
		return false;
	}
	const auto bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
	if (bytes.isEmpty() || bytes.size() > kSpeechModelUsageLimit) {
		return false;
	}
	auto file = QSaveFile(UsagePath(folder));
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}
	return file.write(bytes) == bytes.size() && file.commit();
}

[[nodiscard]] QStringList Users(const QJsonObject &object, const QString &key) {
	auto result = QStringList();
	for (const auto value : object.value(key).toArray()) {
		for (const auto &language : value.toString().split(u',')) {
			if (!result.contains(language)) {
				result.push_back(language);
			}
		}
	}
	return result;
}

void AddUser(QJsonObject &object, const QString &key, const QString &language) {
	auto users = Users(object, key);
	if (!users.contains(language)) {
		users.push_back(language);
	}
	auto array = QJsonArray();
	for (const auto &user : users) {
		array.push_back(user);
	}
	object.insert(key, array);
}

[[nodiscard]] bool RemoveUser(QJsonObject &object, const QString &key, const QString &language) {
	auto users = Users(object, key);
	const auto had = users.removeAll(language) > 0;
	if (users.isEmpty()) {
		object.remove(key);
	} else if (had) {
		auto array = QJsonArray();
		for (const auto &user : users) {
			array.push_back(user);
		}
		object.insert(key, array);
	}
	return had;
}

} // namespace

bool RegisterSpeechModelUsage(
		const QString &folder,
		const QString &asr,
		const QString &vad,
		const QString &language) {
	if (asr.isEmpty() || vad.isEmpty() || !ValidUsageLanguages(language)) {
		return false;
	}
	auto usage = ReadUsage(folder);
	if (usage.state != SpeechModelUsageState::Missing
		&& usage.state != SpeechModelUsageState::Valid) {
		return false;
	}
	for (const auto &part : language.split(u',')) {
		AddUser(usage.object, u"asr:"_q + asr, part);
		AddUser(usage.object, u"vad:"_q + vad, part);
	}
	return WriteUsage(folder, usage.object);
}

SpeechModelFilesRemoval RemoveSpeechModelFiles(const QStringList &paths) {
	struct Moved {
		QString original;
		QString temporary;
	};
	auto moved = std::vector<Moved>();
	const auto rollback = [&] {
		auto unrecovered = false;
		for (const auto &entry : moved) {
			if (QFileInfo::exists(entry.temporary)
				&& !QFileInfo::exists(entry.original)
				&& !QFile::rename(entry.temporary, entry.original)) {
				unrecovered = true;
			}
		}
		return unrecovered;
	};
	const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces);
	for (const auto &path : paths) {
		if (path.isEmpty() || !QFileInfo::exists(path)) {
			continue;
		}
		const auto temporary = path + u".delete-"_q + token
			+ u"-"_q + QString::number(moved.size());
		if (!QFile::rename(path, temporary)) {
			const auto unrecovered = rollback();
			return { .success = false, .partial = unrecovered, .failedPath = path };
		}
		moved.push_back({ path, temporary });
	}
	auto unlinked = 0;
	auto failed = QString();
	for (const auto &entry : moved) {
		if (!failed.isEmpty()) {
			break;
		} else if (QFile::remove(entry.temporary)) {
			++unlinked;
		} else {
			failed = entry.original;
		}
	}
	const auto unrecovered = rollback();
	return {
		.success = failed.isEmpty(),
		.partial = (!failed.isEmpty() && unlinked > 0) || unrecovered,
		.failedPath = failed,
	};
}

SpeechModelDeletion DeleteSpeechModel(
		const QString &folder,
		const QString &asr,
		const QString &vad,
		const QString &language,
		const SpeechModelDeletionOptions &options) {
	auto result = SpeechModelDeletion();
	auto usage = ReadUsage(folder);
	result.usageState = usage.state;
	result.metadataError = usage.state != SpeechModelUsageState::Missing
		&& usage.state != SpeechModelUsageState::Valid;
	const auto asrKey = u"asr:"_q + asr;
	const auto vadKey = u"vad:"_q + vad;
	auto writeFailed = false;
	if (usage.state == SpeechModelUsageState::Valid) {
		auto changed = false;
		for (const auto &part : language.split(u',')) {
			changed |= RemoveUser(usage.object, asrKey, part);
			changed |= RemoveUser(usage.object, vadKey, part);
		}
		if (changed && !WriteUsage(folder, usage.object)) {
			writeFailed = true;
			result.metadataError = true;
		}
	}
	result.asrUsers = Users(usage.object, asrKey);
	result.vadUsers = Users(usage.object, vadKey);
	const auto asrActive = !options.activeAsr.isEmpty() && options.activeAsr == asr;
	const auto vadActive = !options.activeVad.isEmpty() && options.activeVad == vad;
	const auto canAsr = !asrActive
		&& result.asrUsers.isEmpty()
		&& (usage.state == SpeechModelUsageState::Valid
			|| options.asrConfirmedUnshared);
	const auto vadOrphanedAfterAsr = options.noOtherInstalledAsr
		&& (canAsr || !QFileInfo::exists(ModelPath(folder, asr)));
	const auto canVad = !vadActive
		&& result.vadUsers.isEmpty()
		&& (usage.state == SpeechModelUsageState::Valid
			|| vadOrphanedAfterAsr);
	result.asrRetained = !canAsr;
	result.vadRetained = !canVad;
	if (!writeFailed && (canAsr || canVad)) {
		auto paths = QStringList();
		if (canAsr) {
			paths.push_back(ModelPath(folder, asr));
		}
		if (canVad) {
			paths.push_back(ModelPath(folder, vad));
		}
		const auto removal = RemoveSpeechModelFiles(paths);
		result.partialFiles = removal.partial;
		if (!removal.success) {
			result.status = removal.partial
				? SpeechModelDeleteStatus::PartialFileError
				: SpeechModelDeleteStatus::FileError;
			return result;
		}
		result.asrRemoved = canAsr;
		result.vadRemoved = canVad;
		result.asrRetained = !result.asrRemoved;
		result.vadRetained = !result.vadRemoved;
	}
	if (result.metadataError) {
		result.status = SpeechModelDeleteStatus::MetadataError;
	} else if (result.asrRemoved || result.vadRemoved) {
		result.status = SpeechModelDeleteStatus::Deleted;
	} else if (asrActive || vadActive) {
		result.status = SpeechModelDeleteStatus::Active;
	} else {
		result.status = SpeechModelDeleteStatus::Retained;
	}
	return result;
}

QByteArray ReadModel(const QString &path, qsizetype limit) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > limit) {
		return {};
	}
	const auto data = file.read(limit + 1);
	return (data.size() == file.size() && data.size() <= limit) ? data : QByteArray();
}

bool UnpackModel(
		const QString &source,
		const QString &destination,
		qint64 limit,
		const Fn<bool()> &cancelled) {
	auto file = QFile(source);
	auto output = QSaveFile(destination);
	if (limit <= 0 || !file.open(QIODevice::ReadOnly) || file.size() <= 0
		|| file.size() > limit || !output.open(QIODevice::WriteOnly)) {
		return false;
	}
	auto stream = z_stream();
	if (inflateInit2(&stream, 16 + MAX_WBITS) != Z_OK) {
		return false;
	}
	const auto guard = gsl::finally([&] { inflateEnd(&stream); });
	auto in = std::array<Bytef, 32768>();
	auto out = std::array<Bytef, 32768>();
	while (!cancelled()) {
		if (!stream.avail_in) {
			const auto size = file.read(reinterpret_cast<char*>(in.data()), in.size());
			if (size < 0) {
				return false;
			}
			stream.next_in = in.data();
			stream.avail_in = uInt(size);
		}
		stream.next_out = out.data();
		stream.avail_out = out.size();
		const auto result = inflate(&stream, Z_NO_FLUSH);
		const auto written = qint64(out.size() - stream.avail_out);
		if ((result != Z_OK && result != Z_STREAM_END) || output.pos() > limit - written
			|| output.write(reinterpret_cast<const char*>(out.data()), written) != written) {
			return false;
		} else if (result == Z_STREAM_END) {
			return !cancelled() && output.pos() > 0 && !stream.avail_in && file.atEnd() && output.commit();
		}
	}
	return false;
}

} // namespace Media::Speech
