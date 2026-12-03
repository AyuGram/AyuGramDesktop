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

namespace Media::Speech {

struct Models::Implementation {
	tinyasr_models *models = nullptr;
	std::vector<QByteArray> languages;

	~Implementation() {
		if (models) {
			tinyasr_free(models);
		}
	}

};

Models::Models(const QByteArray &model, const QByteArray &vad) {
	if (model.isEmpty() || vad.isEmpty()
		|| (model.size() > kModelLimit) || (vad.size() > kVadLimit)) {
		return;
	}
	auto implementation = std::make_unique<Implementation>();
	implementation->models = tinyasr_load(
		reinterpret_cast<const uint8_t*>(model.constData()),
		model.size(),
		reinterpret_cast<const uint8_t*>(vad.constData()),
		vad.size(),
		nullptr,
		0);
	if (!implementation->models) {
		return;
	}
	for (auto i = uint32_t(0); i < tinyasr_lang_count(implementation->models); ++i) {
		implementation->languages.push_back(tinyasr_lang(implementation->models, i));
	}
	_implementation = std::move(implementation);
}

Models::~Models() = default;

bool Models::valid() const {
	return (_implementation != nullptr);
}

int Models::languageCount() const {
	return _implementation ? int(_implementation->languages.size()) : 0;
}

QByteArray Models::languageAt(int index) const {
	return (_implementation && (index >= 0)
		&& (index < int(_implementation->languages.size())))
		? _implementation->languages[index]
		: QByteArray();
}

bool Models::supportsLanguage(const QByteArray &language) const {
	if (!_implementation) {
		return false;
	}
	for (const auto &supported : _implementation->languages) {
		if (!supported.compare(language, Qt::CaseInsensitive)) {
			return true;
		}
	}
	return false;
}

struct LiveRecognition::Implementation {
	std::shared_ptr<Models> models;
	tinyasr_session *session = nullptr;
	LiveTranscript state;
	bool finished = false;

	~Implementation() {
		if (session) {
			tinyasr_session_free(session);
		}
	}

};

LiveRecognition::LiveRecognition(
		const std::shared_ptr<Models> &models,
		const QByteArray &languages,
		const QByteArray &startLanguage,
		float64 (*clock)(void)) {
	if (!models || !models->valid()
		|| languages.contains('\0') || startLanguage.contains('\0')) {
		return;
	}
	auto implementation = std::make_unique<Implementation>();
	implementation->models = models;
	implementation->session = tinyasr_session_new(
		models->_implementation->models,
		languages.constData(),
		startLanguage.isEmpty() ? nullptr : startLanguage.constData(),
		clock,
		0);
	if (!implementation->session) {
		return;
	}
	const auto initial = tinyasr_session_lang(implementation->session);
	implementation->state.language = initial
		? QByteArray(initial)
		: startLanguage;
	_implementation = std::move(implementation);
}

LiveRecognition::~LiveRecognition() = default;

bool LiveRecognition::valid() const {
	return (_implementation != nullptr);
}

QByteArray LiveRecognition::language() const {
	if (!_implementation) {
		return {};
	}
	const auto current = tinyasr_session_lang(_implementation->session);
	return current ? QByteArray(current) : QByteArray();
}

std::variant<LiveTranscript, Error> LiveRecognition::push(
		std::span<const float> samples) {
	if (!_implementation) {
		return Error::Model;
	} else if (samples.empty() || (samples.size() > kMaxSamples)) {
		return Error::Audio;
	}
	const auto json = tinyasr_session_push(
		_implementation->session,
		samples.data(),
		samples.size());
	if (!json || !AppendLiveEvents(_implementation->state, json)) {
		return Error::Output;
	}
	_implementation->state.language = language();
	return _implementation->state;
}

std::variant<LiveTranscript, Error> LiveRecognition::finish() {
	if (!_implementation) {
		return Error::Model;
	} else if (_implementation->finished) {
		return _implementation->state;
	}
	const auto json = tinyasr_session_finish(_implementation->session);
	if (!json || !AppendLiveEvents(_implementation->state, json)) {
		return Error::Output;
	}
	_implementation->finished = true;
	_implementation->state.final = true;
	_implementation->state.language = language();
	return _implementation->state;
}

namespace {

[[nodiscard]] QByteArray CompactJson(const QJsonArray &array) {
	return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

[[nodiscard]] bool AppendLiveWords(Transcript &transcript, const QJsonArray &words) {
	return AppendWords(transcript, CompactJson(words));
}

} // namespace

bool AppendLiveEvents(LiveTranscript &transcript, const QByteArray &json) {
	const auto document = QJsonDocument::fromJson(json);
	if (!document.isArray()) {
		return false;
	}
	auto copy = transcript;
	for (const auto &entry : document.array()) {
		const auto object = entry.toObject();
		const auto type = object.value(u"type"_q).toString();
		if (type == u"commit"_q) {
			const auto words = object.value(u"words"_q);
			if (!words.isArray() || !AppendLiveWords(copy.committed, words.toArray())) {
				return false;
			}
		} else if (type == u"partial"_q) {
			const auto open = object.value(u"open"_q);
			const auto tail = object.value(u"tail"_q);
			if (!open.isArray() || !tail.isArray()) {
				return false;
			}
			auto partial = Transcript();
			if (!AppendLiveWords(partial, open.toArray())
				|| !AppendLiveWords(partial, tail.toArray())) {
				return false;
			}
			copy.open = std::move(partial);
		} else if (type == u"language"_q) {
			const auto language = object.value(u"lang"_q).toString().toUtf8();
			if (language.isEmpty() || language.size() > 64 || language.contains('\0')) {
				return false;
			}
			copy.language = language;
		} else if (type == u"eou"_q) {
			const auto at = object.value(u"at"_q).toDouble(-1.);
			const auto probability = object.value(u"p"_q).toDouble(-1.);
			if ((at < 0.) || (probability < 0.) || (probability > 1.)) {
				return false;
			}
			copy.endOfTurn = (probability > .5);
			copy.endOfTurnProbability = probability;
		}
	}
	transcript = std::move(copy);
	return true;
}
} // namespace Media::Speech
