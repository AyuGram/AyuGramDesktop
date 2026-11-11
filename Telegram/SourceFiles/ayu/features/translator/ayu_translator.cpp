// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/translator/ayu_translator.h"

#include "api/api_text_entities.h"
#include "ayu/features/translator/implementations/google.h"
#include "ayu/features/translator/implementations/microsoft.h"
#include "ayu/features/translator/implementations/yandex.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "main/main_session.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QString>
#include <QtNetwork/QNetworkReply>

// todo: expose available languages from current translator and use in `ChooseTranslateToBox`

namespace Ayu::Translator {
namespace {

constexpr auto kMaxCacheSize = size_t(500);

TranslateManager *Instance = nullptr;

[[nodiscard]] BaseTranslator *TranslatorForProvider(
		TranslationProvider provider) {
	switch (provider) {
	case TranslationProvider::Yandex:
		return &YandexTranslator::Instance();
	case TranslationProvider::Google:
		return &GoogleTranslator::Instance();
	case TranslationProvider::Microsoft:
		return &MicrosoftTranslator::Instance();
	case TranslationProvider::Telegram:
	case TranslationProvider::Native:
		return nullptr;
	}
	return nullptr;
}

[[nodiscard]] MTPmessages_TranslatedText MakeResult(
		Main::Session *session,
		const std::vector<TextWithEntities> &texts) {
	auto vec = QVector<MTPTextWithEntities>();
	vec.reserve(texts.size());
	for (const auto &text : texts) {
		vec.push_back(MTP_textWithEntities(
			MTP_string(text.text),
			Api::EntitiesToMTP(session, text.entities)));
	}
	return MTP_messages_translateResult(
		MTP_vector<MTPTextWithEntities>(vec));
}

} // namespace

TranslateManager::Builder::Builder(
	TranslateManager &manager,
	Main::Session *session,
	const MTPflags<MTPmessages_translateText::Flags> &flags,
	const MTPInputPeer &peer,
	const MTPVector<MTPint> &id,
	const MTPVector<MTPTextWithEntities> &text,
	const MTPstring &to_lang,
	TranslationProvider provider)
: _manager(&manager)
, _session(session)
, _flags(flags)
, _peer(peer)
, _idList(id)
, _text(text)
, _toLang(to_lang)
, _provider(provider) {
}

TranslateManager::Builder &TranslateManager::Builder::done(
		std::function<void(const Result &)> cb) {
	_done = std::move(cb);
	return *this;
}

TranslateManager::Builder &TranslateManager::Builder::fail(
		std::function<void(const MTP::Error &)> cb) {
	_fail = std::move(cb);
	return *this;
}

TranslateManager::Builder &TranslateManager::Builder::fail(
		std::function<void()> cb) {
	_fail = [cb = std::move(cb)](const MTP::Error &) {
		cb();
	};
	return *this;
}

mtpRequestId TranslateManager::Builder::send() {
	return _manager->performTranslation(*this);
}

TranslateManager::Builder TranslateManager::request(
		Main::Session *session,
		const MTPflags<MTPmessages_translateText::Flags> &flags,
		const MTPInputPeer &peer,
		const MTPVector<MTPint> &id,
		const MTPVector<MTPTextWithEntities> &text,
		const MTPstring &to_lang,
		TranslationProvider provider) {
	return Builder(*this, session, flags, peer, id, text, to_lang, provider);
}

mtpRequestId TranslateManager::performTranslation(Builder &req) {
	const auto id = _nextId++;
	_pending.emplace(
		id,
		Pending{
			.done = std::move(req._done),
			.fail = std::move(req._fail),
		});

	auto texts = std::vector<TextWithEntities>();
	auto cacheKeys = std::vector<QString>();
	auto resultTexts = std::vector<TextWithEntities>();
	auto uncachedIndices = std::vector<int>();
	auto uncachedTexts = std::vector<TextWithEntities>();

	const auto toLang = qs(req._toLang);
	const auto fromLang = u"auto"_q;
	const auto session = req.session();

	if (!req.texts().v.isEmpty()) {
		for (auto i = 0; i < req.texts().v.size(); ++i) {
			const auto &data = req.texts().v[i].data();
			const auto text = qs(data.vtext());
			const auto textWithEntities = TextWithEntities{
				.text = text,
				.entities = Api::EntitiesFromMTP(
					session,
					data.ventities().v),
			};
			texts.push_back(textWithEntities);

			// todo: entities are not considered in cache key
			const auto key = GenerateCacheKey(text, fromLang, toLang);
			cacheKeys.push_back(key);

			if (const auto cached = getFromCache(key)) {
				resultTexts.push_back(cached->translatedText);
			} else {
				resultTexts.push_back({});
				uncachedIndices.push_back(i);
				uncachedTexts.push_back(textWithEntities);
			}
		}
	} else if (!req.ids().v.isEmpty()) {
		const auto peerData = Data::PeerFromInputMTP(
			&session->data(),
			req.peer());
		for (auto i = 0; peerData && i < req.ids().v.size(); ++i) {
			const auto msgId = req.ids().v[i].v;
			const auto message = session->data().message(
				peerData->id,
				msgId);
			if (!message) {
				// todo: ??
				texts.push_back({});
				cacheKeys.push_back(QString());
				resultTexts.push_back({});
				continue;
			}
			const auto textWithEntities = message->originalText();
			texts.push_back(textWithEntities);

			const auto key = GenerateMessageCacheKey(
				peerData->id,
				msgId,
				fromLang,
				toLang);
			cacheKeys.push_back(key);

			if (const auto cached = getFromCache(key)) {
				resultTexts.push_back(cached->translatedText);
			} else {
				resultTexts.push_back({});
				uncachedIndices.push_back(i);
				uncachedTexts.push_back(textWithEntities);
			}
		}
	}

	if (texts.empty() || toLang.isEmpty()) {
		triggerFail(id);
		return id;
	}

	if (uncachedTexts.empty()) {
		triggerDone(id, MakeResult(session, resultTexts));
		return id;
	}

	const auto translator = TranslatorForProvider(req._provider);
	if (!translator) {
		triggerFail(id);
		return id;
	}

	auto onSuccess = [
		this,
		id,
		resultTexts = std::move(resultTexts),
		cacheKeys = std::move(cacheKeys),
		uncachedIndices = std::move(uncachedIndices),
		texts = std::move(texts),
		fromLang,
		toLang,
		weakSession = base::make_weak(session)
	](const std::vector<TextWithEntities> &translated) mutable {
		const auto session = weakSession.get();
		if (!session) {
			triggerFail(id);
			return;
		}
		for (auto i = size_t(0)
			; i < translated.size() && i < uncachedIndices.size()
			; ++i) {
			const auto index = uncachedIndices[i];
			resultTexts[index] = translated[i];

			const auto &key = cacheKeys[index];
			if (!key.isEmpty()) {
				insertToCache(
					key,
					CacheEntry{
						.originalText = texts[index],
						.translatedText = translated[i],
						.fromLang = fromLang,
						.toLang = toLang,
					});
			}
		}
		triggerDone(id, MakeResult(session, resultTexts));
	};

	auto onFail = [this, id] {
		triggerFail(id);
	};

	translator->startTranslation({
		.session = session,
		.requestData = {
			.flags = req.flags(),
			.peer = req.peer(),
			.idList = req.ids(),
			.text = req.texts(),
			.toLang = req.toLang(),
		},
		.parsedData = {
			.texts = uncachedTexts,
			.fromLang = fromLang,
			.toLang = toLang,
		},
		.onSuccess = std::move(onSuccess),
		.onFail = std::move(onFail),
	});

	return id;
}

bool TranslateManager::triggerDone(mtpRequestId id, const Result &result) {
	const auto it = _pending.find(id);
	if (it == _pending.end()) {
		return false;
	}
	const auto callback = std::move(it->second.done);
	_pending.erase(it);
	if (callback) {
		callback(result);
	}
	return true;
}

bool TranslateManager::triggerFail(mtpRequestId id) {
	const auto it = _pending.find(id);
	if (it == _pending.end()) {
		return false;
	}
	const auto callback = std::move(it->second.fail);
	_pending.erase(it);
	if (callback) {
		callback(MTP::Error(MTP::Error::MTPLocal(
			"RESPONSE_PARSE_FAILED",
			"Error parse failed.")));
	}
	return true;
}

void TranslateManager::resetCache() {
	_cacheList.clear();
	_cacheMap.clear();

	// todo: remove all running requests
}

TranslateManager *TranslateManager::currentInstance() {
	return Instance;
}

void TranslateManager::init() {
	if (!Instance) {
		Instance = new TranslateManager;
	}
}

QString TranslateManager::GenerateCacheKey(
		const QString &text,
		const QString &fromLang,
		const QString &toLang) {
	const auto textHash = QCryptographicHash::hash(
		text.toUtf8(),
		QCryptographicHash::Sha1).toHex();
	return u"%1_%2_%3"_q.arg(QString::fromLatin1(textHash), fromLang, toLang);
}

QString TranslateManager::GenerateMessageCacheKey(
		PeerId peerId,
		MsgId msgId,
		const QString &fromLang,
		const QString &toLang) {
	return u"%1_%2_%3_%4"_q
		.arg(peerId.value)
		.arg(msgId.bare)
		.arg(fromLang, toLang);
}

void TranslateManager::insertToCache(
		const QString &key,
		const CacheEntry &entry) {
	const auto it = _cacheMap.find(key);
	if (it != _cacheMap.end()) {
		_cacheList.erase(it->second);
		_cacheMap.erase(it);
	}

	_cacheList.emplace_front(key, entry);
	_cacheMap[key] = _cacheList.begin();

	if (_cacheList.size() > kMaxCacheSize) {
		removeLeastRecentlyUsed();
	}
}

std::optional<TranslateManager::CacheEntry> TranslateManager::getFromCache(
		const QString &key) {
	const auto it = _cacheMap.find(key);
	if (it == _cacheMap.end()) {
		return std::nullopt;
	}

	_cacheList.splice(_cacheList.begin(), _cacheList, it->second);
	return _cacheList.front().second;
}

void TranslateManager::removeLeastRecentlyUsed() {
	if (_cacheList.empty()) {
		return;
	}

	_cacheMap.erase(_cacheList.back().first);
	_cacheList.pop_back();
}

} // namespace Ayu::Translator
