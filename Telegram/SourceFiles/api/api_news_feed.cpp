/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_news_feed.h"

#include "api/api_news_feed_cache.h"

#include "api/api_read_metrics.h"
#include "apiwrap.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "main/main_session.h"
#include "storage/storage_account.h"

// AyuGram includes
#include "ayu/ayu_settings.h"


namespace Api {
namespace {

constexpr auto kAddedPage = 30;
constexpr auto kForYouPage = 20;
constexpr auto kReadDelay = crl::time(1000);
constexpr auto kAddedCachePref = "news_feed_cache_added"_cs;
constexpr auto kForYouCachePref = "news_feed_cache_for_you"_cs;
constexpr auto kReadCachePref = "news_feed_cache_read"_cs;

[[nodiscard]] MTPFeedPosition ToTL(Data::MessagePosition position) {
	return MTP_feedPosition(MTP_int(position.date),
		peerToMTP(position.fullId.peer), MTP_int(position.fullId.msg.bare));
}

[[nodiscard]] Data::MessagePosition FromTL(const MTPFeedPosition &position) {
	const auto &data = position.data();
	return { { peerFromMTP(data.vpeer()), data.vid().v }, data.vdate().v };
}

[[nodiscard]] bool MayRestoreChannel(not_null<ChannelData*> channel) {
	return channel->canUseNews()
		&& channel->amIn()
		&& channel->accessHash()
		&& !channel->username().isEmpty()
		&& channel->allowsForwarding()
		&& !channel->isAyuNoForwards()
		&& !channel->hasSensitiveContent()
		&& channel->computeUnavailableReason().isEmpty();
}

[[nodiscard]] bool ChatHasForwardingRestriction(const MTPChat &chat) {
	return chat.type() == mtpc_channel
		&& (chat.c_channel().is_noforwards()
			|| chat.c_channel().is_ayuNoforwards());
}

[[nodiscard]] Data::NewsLiveChannelState LiveChannelState(
		not_null<ChannelData*> channel) {
	return {
		.canUseNews = channel->canUseNews(),
		.amIn = channel->amIn(),
		.inNews = channel->inNews(),
		.hasUsername = !channel->username().isEmpty(),
		.hasAccess = (channel->accessHash() != 0),
		.protectedContent = !channel->allowsForwarding()
			|| channel->isAyuNoForwards(),
		.sensitiveContent = channel->hasSensitiveContent(),
		.unavailable = !channel->computeUnavailableReason().isEmpty(),
	};
}

void PrepareNewsPeers(
		not_null<Data::Session*> owner,
		const MTPVector<MTPUser> &users,
		const MTPVector<MTPChat> &chats,
		bool cached,
		const base::flat_map<PeerId, Data::NewsChannelRevisions> &revisions,
		uint64 requestRevision) {
	if (!cached) {
		owner->processUsers(users);
	}
	auto liveChats = QVector<MTPChat>();
	for (const auto &chat : chats.v) {
		if (!cached && !Data::NewsPeerMetadataCurrent(chat, revisions, requestRevision)) {
			continue;
		}
		if (chat.type() != mtpc_channel) {
			if (!cached) {
				liveChats.push_back(chat);
			}
			continue;
		}
		const auto id = chat.c_channel().vid().v;
		const auto existing = owner->peerMinimalLoaded(peerFromChannel(id));
		const auto existingChannel = existing ? existing->asChannel() : nullptr;
		const auto restricted = existingChannel
			&& (!existingChannel->allowsForwarding()
				|| existingChannel->isAyuNoForwards());
		if (!cached) {
			if (!restricted || ChatHasForwardingRestriction(chat)) {
				liveChats.push_back(chat);
			}
		} else if (Data::NewsCachedChannelImportAllowed(
			owner->channelLoaded(id) != nullptr,
			restricted)) {
			owner->processChat(chat);
		}
	}
	if (!cached) {
		owner->processChats(MTP_vector<MTPChat>(liveChats));
	}
}

[[nodiscard]] HistoryItem *StorePost(
		not_null<Data::Session*> owner,
		const MTPMessage &message,
		Data::NewsLiveChannelList list,
		bool cached,
		base::flat_set<FullMsgId> &cacheHydrated,
		const base::flat_map<PeerId, Data::NewsChannelRevisions> &revisions,
		uint64 invalidationsSince) {
	const auto peer = owner->peerLoaded(PeerFromMessage(message));
	if (!peer || !peer->isBroadcast() || !DateFromMessage(message)) {
		return nullptr;
	}
	const auto channel = peer->asChannel();
	const auto fullId = FullMsgId(peer->id, IdFromMessage(message));
	if (!cached) {
		const auto i = revisions.find(peer->id);
		if (i != revisions.end() && !i->second.liveCurrent(list, invalidationsSince)) {
			return nullptr;
		}
	}
	const auto existing = owner->message(peer->id, fullId.msg);
	if (!cached && existing && cacheHydrated.contains(fullId)) {
		const auto edited = existing->Get<HistoryMessageEdited>();
		const auto incomingEdit = (message.type() == mtpc_message)
			? message.c_message().vedit_date().value_or_empty()
			: TimeId(0);
		if (Data::NewsCachedMessageRefreshAllowed(
			edited != nullptr,
			edited ? edited->date : 0,
			incomingEdit)) {
			owner->updateEditedMessage(message);
			cacheHydrated.erase(fullId);
		}
	}
	if (cached) {
		if (!MayRestoreChannel(channel)) {
			return nullptr;
		} else if (existing) {
			return (existing->isAyuNoForwards() || existing->ttlDestroyAt())
				? nullptr
				: existing;
		}
	} else if (!Data::NewsLiveChannelAllowed(list, LiveChannelState(channel))) {
		return nullptr;
	}
	const auto result = owner->addNewMessage(
		message,
		MessageFlags(),
		NewMessageType::Existing);
	if (cached && result) {
		cacheHydrated.emplace(fullId);
	}
	return result;
}

[[nodiscard]] bool MayPersistLiveChannel(
		not_null<Data::Session*> owner,
		PeerId peer,
		Data::NewsLiveChannelList list) {
	const auto loaded = owner->peerMinimalLoaded(peer);
	if (!loaded) {
		return true;
	}
	const auto channel = loaded->asChannel();
	return channel
		&& Data::NewsChannelInvalidationFor(list, LiveChannelState(channel))
			== Data::NewsChannelInvalidation::None;
}

void AddMessage(NewsPost &post, not_null<HistoryItem*> item) {
	if (!ranges::contains(post.messages, item->fullId())) {
		post.messages.push_back(item->fullId());
		post.position = std::max(post.position, item->position());
		if (!post.oldest || item->position() < post.oldest) {
			post.oldest = item->position();
		}
		post.group = item->groupId().raw();
	}
}


} // namespace

NewsFeed::NewsFeed(not_null<ApiWrap*> api)
: _owner(api)
, _api(&api->instance())
, _readTimer([=] { sendRead(); }) {
	AyuSettings::getInstance().disableAdsChanges() | rpl::on_next([=](bool disabled) {
		for (const auto tab : { NewsTab::Added, NewsTab::ForYou }) {
			auto &data = _sponsors[int(tab)];
			if (disabled) {
				_api.request(data.request).cancel();
				data = {};
			}
			_changes.fire_copy(tab);
		}
	}, _lifetime);
}

void NewsFeed::ensureCacheRestored() {
	const auto session = &_owner->session();
	if (_cacheRestored || !session->newsFeedAvailable()) {
		return;
	}
	_cacheRestored = true;
	restoreCache();
}

void NewsFeed::prepareChannelDeletions() {
	ensureCacheRestored();
	if (_timelines[int(NewsTab::Added)].loading
		|| _timelines[int(NewsTab::ForYou)].loading) {
		++_cacheEpoch;
	}
}

void NewsFeed::start() {
	watchMessages();
	using Flag = Data::PeerUpdate::Flag;
	_owner->session().changes().peerUpdates(
		Flag::NewsMembership | Flag::ChannelAmIn | Flag::Username
		| Flag::UnavailableReason | Flag::Rights
	) | rpl::on_next([=](const Data::PeerUpdate &update) {
		const auto channel = update.peer->asChannel();
		if (!channel) {
			return;
		}
		const auto live = LiveChannelState(channel);
		using List = Data::NewsLiveChannelList;
		const auto added = Data::NewsChannelInvalidationFor(List::Added, live);
		const auto forYou = Data::NewsChannelInvalidationFor(List::ForYou, live);
		updateChannelAccess(channel->id, added, forYou);
	}, _lifetime);
	_owner->session().newsFeedAccessValue() | rpl::on_next([=](const auto &access) {
		if (access.confirmedDenied) {
			evictCache();
		}
	}, _lifetime);
}

void NewsFeed::updateChannelAccess(
		PeerId peer,
		Data::NewsChannelInvalidation added,
		Data::NewsChannelInvalidation forYou) {
	auto &local = _owner->session().local();
	const auto ownerId = _owner->session().userId().bare;
	const auto revision = ++_cacheRevision;
	auto &stamps = _peerRevisions[peer];
	stamps.recordUpdate(Data::NewsLiveChannelList::Added, added, revision);
	stamps.recordUpdate(Data::NewsLiveChannelList::ForYou, forYou, revision);
	for (const auto tab : { NewsTab::Added, NewsTab::ForYou }) {
		const auto invalidation = (tab == NewsTab::Added) ? added : forYou;
		if (invalidation == Data::NewsChannelInvalidation::None) {
			continue;
		}
		auto &state = _timelines[int(tab)];
		const auto affected = std::erase_if(state.posts, [&](const NewsPost &post) {
			const auto fromPeer = std::ranges::any_of(post.messages, [&](FullMsgId id) {
				return id.peer == peer;
			});
			return fromPeer
				&& (invalidation == Data::NewsChannelInvalidation::All || post.cached);
		});
		const auto pref = (tab == NewsTab::Added)
			? kAddedCachePref
			: kForYouCachePref;
		auto diskAffected = false;
		if (const auto bytes = local.readPref<QByteArray>(pref); !bytes.isEmpty()) {
			const auto removal = (tab == NewsTab::Added)
				? RemoveNewsCachePeerFromAdded(bytes, ownerId, peer)
				: RemoveNewsCachePeerFromForYou(bytes, ownerId, peer);
			if (removal.affected) {
				diskAffected = true;
				if (removal.bytes.isEmpty()) {
					local.clearPref(pref);
				} else {
					local.writePref<QByteArray>(pref, removal.bytes);
				}
			} else {
				const auto valid = (tab == NewsTab::Added)
					? bool(ReadNewsAddedCache(bytes, ownerId))
					: bool(ReadNewsForYouCache(bytes, ownerId));
				if (!valid) {
					local.clearPref(pref);
				}
			}
		}
		if (affected || diskAffected) {
			state.loaded = state.exhausted = false;
			state.olderContinuation = std::nullopt;
			_changes.fire_copy(tab);
		}
	}
}

void NewsFeed::evictCache() {
	++_cacheRevision;
	_api.request(base::take(_readRequest)).cancel();
	_readTimer.cancel();
	_pendingRead = {};
	++_cacheEpoch;
	_peerRevisions.clear();
	_cacheHydrated.clear();
	auto &local = _owner->session().local();
	local.clearPref(kAddedCachePref);
	local.clearPref(kForYouCachePref);
	local.clearPref(kReadCachePref);
	_cacheRestored = false;
	for (const auto tab : { NewsTab::Added, NewsTab::ForYou }) {
		_timelines[int(tab)] = {};
		_changes.fire_copy(tab);
	}
}

void NewsFeed::restoreCache() {
	const auto session = &_owner->session();
	if (!session->newsFeedAvailable()) {
		return;
	}
	if (const auto bytes = session->local().readPref<QByteArray>(kAddedCachePref); !bytes.isEmpty()) {
		if (const auto page = ReadNewsAddedCache(bytes, session->userId().bare)) {
			auto posts = parseAdded(*page, true);
			for (auto &post : posts) {
				post.cached = true;
			}
			Data::MergeNewsPosts(_timelines[int(NewsTab::Added)].posts, std::move(posts));
			ranges::stable_sort(
				_timelines[int(NewsTab::Added)].posts,
				ranges::greater(),
				&NewsPost::position);
		} else {
			session->local().clearPref(kAddedCachePref);
		}
	}
	if (const auto bytes = session->local().readPref<QByteArray>(kForYouCachePref); !bytes.isEmpty()) {
		if (const auto page = ReadNewsForYouCache(bytes, session->userId().bare)) {
			auto posts = parseForYou(NewsTab::ForYou, *page, true);
			for (auto &post : posts) {
				post.cached = true;
			}
			Data::MergeNewsPosts(_timelines[int(NewsTab::ForYou)].posts, std::move(posts));
		} else {
			session->local().clearPref(kForYouCachePref);
		}
	}
	if (const auto bytes = session->local().readPref<QByteArray>(kReadCachePref); !bytes.isEmpty()) {
		if (const auto position = ReadNewsReadPosition(bytes)) {
			auto &read = _timelines[int(NewsTab::Added)].readTill;
			read = std::max(read, *position);
		} else {
			session->local().clearPref(kReadCachePref);
		}
	}
}

void NewsFeed::persistReadPosition() {
	const auto position = timeline(NewsTab::Added).readTill;
	const auto bytes = SerializeNewsReadPosition(position);
	if (bytes.isEmpty()) {
		_owner->session().local().clearPref(kReadCachePref);
	} else {
		_owner->session().local().writePref<QByteArray>(kReadCachePref, bytes);
	}
}

const NewsTimeline &NewsFeed::timeline(NewsTab tab) const {
	return _timelines[int(tab)];
}

rpl::producer<NewsTab> NewsFeed::changes() const {
	return _changes.events();
}

void NewsFeed::watchMessages() {
	if (std::exchange(_watchingMessages, true)) {
		return;
	}
	_owner->readMetrics().enabledValue() | rpl::on_next([=](bool enabled) {
		if (!enabled) {
			_api.request(base::take(_readRequest)).cancel();
			_readTimer.cancel();
			_pendingRead = {};
			for (const auto id : base::take(_events)) {
				_api.request(id).cancel();
			}
		}
	}, _lifetime);
	const auto owner = &_owner->session().data();
	owner->itemRemoved() | rpl::on_next([=](not_null<const HistoryItem*> item) {
		const auto resolve = [=](FullMsgId id) {
			const auto part = owner->message(id);
			return part ? part->position() : Data::MessagePosition();
		};
		for (const auto tab : { NewsTab::Added, NewsTab::ForYou, NewsTab::Search }) {
			auto &posts = _timelines[int(tab)].posts;
			if (Data::RemoveNewsMessage(posts, item->fullId(), resolve)) {
				if (tab == NewsTab::Added) {
					ranges::stable_sort(posts, ranges::greater(), &NewsPost::position);
					_owner->session().local().clearPref(kAddedCachePref);
				} else if (tab == NewsTab::ForYou) {
					_owner->session().local().clearPref(kForYouCachePref);
				}
				_changes.fire_copy(tab);
			}
		}
	}, _lifetime);
}

void NewsFeed::load(NewsTab tab, NewsPage page) {
	ensureCacheRestored();
	_owner->session().changes().sendNotifications();
	auto &state = _timelines[int(tab)];
	if (!_owner->session().newsFeedAvailable() || state.loading
		|| (state.loaded && page == NewsPage::Initial)
		|| (state.exhausted && page == NewsPage::Older)
		|| (tab == NewsTab::Search && _query.isEmpty())) {
		return;
	}
	state.loading = true;
	state.error.clear();
	_changes.fire_copy(tab);
	if (tab == NewsTab::Added) {
		loadAdded(page);
	} else {
		loadForYou(tab, page);
	}
}

const NewsSponsors &NewsFeed::sponsors(NewsTab tab) const {
	Expects(tab != NewsTab::Search);
	return _sponsors[int(tab)];
}

void NewsFeed::removeSponsor(NewsTab tab, const QByteArray &id) {
	auto &state = _sponsors[int(tab)];
	state.removed.emplace(id);
	state.entries.remove(id);
	std::erase(state.order, id);
	_changes.fire_copy(tab);
}

void NewsFeed::loadSponsors(NewsTab tab, bool refresh) {
	if (tab == NewsTab::Search || AyuSettings::getInstance().disableAds()
		|| !_owner->session().newsFeedAvailable()) {
		return;
	}
	auto &state = _sponsors[int(tab)];
	if (state.request || (!refresh && state.received
		&& crl::now() - state.received < 5 * crl::time(60000))) {
		return;
	}
	using Method = MTPfeed_GetSponsoredMessages;
	const auto flags = tab == NewsTab::ForYou
		? Method::Flag::f_for_you
		: Method::Flags();
	state.request = _api.request(Method(MTP_flags(flags))
	).done([=](const MTPmessages_SponsoredMessages &result) {
		auto &state = _sponsors[int(tab)];
		state.request = 0;
		state.received = crl::now();
		state.order.clear();
		state.entries.clear();
		if (AyuSettings::getInstance().disableAds() || !_owner->session().newsFeedAvailable()) {
			return;
		}
		if (result.type() == mtpc_messages_sponsoredMessages) {
			const auto &data = result.c_messages_sponsoredMessages();
			auto &session = _owner->session();
			session.data().processChats(data.vchats());
			session.data().processUsers(data.vusers());
			state.first = data.vfirst_after_posts()
				? std::make_optional(data.vfirst_after_posts()->v) : std::nullopt;
			state.between = data.vposts_between()
				? std::make_optional(data.vposts_between()->v) : std::nullopt;
			for (const auto &message : data.vmessages().v) {
				const auto id = message.data().vrandom_id().v;
				if (!id.isEmpty() && !state.removed.contains(id)) {
					state.order.push_back(id);
					state.entries.insert(id, session.sponsoredMessages().parseMessage(message));
				}
			}
		} else {
			state.first.reset();
			state.between.reset();
		}
		_changes.fire_copy(tab);
	}).fail([=] {
		_sponsors[int(tab)].request = 0;
	}).send();
}

void NewsFeed::search(QString query) {
	query = query.trimmed();
	if (_query == query) {
		return;
	}
	_api.request(base::take(_searchRequest)).cancel();
	_query = std::move(query);
	_timelines[int(NewsTab::Search)] = {};
	_changes.fire(NewsTab::Search);
	load(NewsTab::Search, NewsPage::Initial);
}

void NewsFeed::reportOpen(NewsTab tab, const NewsPost &post, bool channel) {
	if (post.messages.empty() || !_owner->readMetrics().enabled()
		|| !_owner->session().newsFeedAvailable()) {
		return;
	}
	const auto id = post.messages.front();
	const auto peer = _owner->session().data().peerLoaded(id.peer);
	if (!peer || !peer->isBroadcast() || !IsServerMsgId(id.msg)) {
		return;
	}
	auto randomId = uint64();
	do {
		randomId = base::RandomValue<uint64>();
	} while (!randomId);
	using Flag = MTPDinputFeedEvent::Flag;
	const auto flags = Flag::f_random_id | Flag::f_event_time
		| (tab == NewsTab::Added ? Flag() : Flag::f_recommendation_role)
		| (post.recommendation ? Flag::f_recommendation_id | Flag::f_recommendation_rank : Flag());
	const auto surface = (tab == NewsTab::Added) ? u"added"_q
		: (tab == NewsTab::ForYou) ? u"feed"_q : u"search"_q;
	const auto event = MTP_inputFeedEvent(peer->input(), MTP_int(id.msg.bare),
		MTP_string(channel ? u"open_channel"_q : u"open_post"_q), MTP_string(surface),
		MTP_flags(flags), MTP_long(post.recommendation.value_or(0)),
		MTP_int(post.rank), MTP_string(u"preview"_q), MTP_string(), MTP_int(0),
		MTP_int(base::unixtime::now()), MTP_long(randomId));
	_events.emplace(_api.request(MTPmessages_ReportFeedEvents(
		MTP_vector<MTPInputFeedEvent>(1, event))
	).done([=](const MTPBool &, mtpRequestId id) {
		_events.remove(id);
	}).fail([=](const MTP::Error &, mtpRequestId id) {
		_events.remove(id);
	}).send());
}

void NewsFeed::markRead(Data::MessagePosition position) {
	if (!position || position <= timeline(NewsTab::Added).readTill
		|| !_owner->session().newsFeedAvailable()
		|| !AyuSettings::ghost(&_owner->session()).sendReadMessages()) {
		return;
	}
	_pendingRead = std::max(_pendingRead, position);
	if (!_readTimer.isActive() && !_readRequest) {
		_readTimer.callOnce(kReadDelay);
	}
}

void NewsFeed::applyRead(int filter, const MTPFeedPosition &position) {
	if (filter == 0 && !_owner->session().newsFeedAccessDenied()) {
		auto &read = _timelines[int(NewsTab::Added)].readTill;
		const auto was = read;
		read = std::max(read, FromTL(position));
		if (read != was) {
			persistReadPosition();
		}
	}
}

void NewsFeed::sendRead() {
	const auto mark = base::take(_pendingRead);
	if (!mark || mark <= timeline(NewsTab::Added).readTill
		|| !_owner->session().newsFeedAvailable()
		|| !AyuSettings::ghost(&_owner->session()).sendReadMessages()) {
		return;
	}
	_readRequest = _api.request(MTPfeed_ReadFeed(MTP_int(0), ToTL(mark))
	).done([=](const MTPUpdates &updates) {
		_readRequest = 0;
		auto &read = _timelines[int(NewsTab::Added)].readTill;
		const auto was = read;
		read = std::max(read, mark);
		if (read != was) {
			persistReadPosition();
		}
		_owner->applyUpdates(updates);
		if (_pendingRead > read) {
			_readTimer.callOnce(kReadDelay);
		}
	}).fail([=] {
		_readRequest = 0;
		if (_pendingRead > mark) {
			_readTimer.callOnce(kReadDelay);
		}
	}).send();
}

void NewsFeed::vote(FullMsgId id, bool like, Fn<void(bool)> done) {
	const auto peer = _owner->session().data().peerLoaded(id.peer);
	if (!peer || !peer->isBroadcast() || !_owner->session().newsFeedAvailable()
		|| !_votes.emplace(id).second) {
		return;
	}
	const auto sent = [=](const MTPBool &result) {
		_votes.remove(id);
		done(mtpIsTrue(result));
	};
	const auto failed = [=](const MTP::Error &error) {
		_votes.remove(id);
		if (!MTP::IgnoreError(error)) {
			done(false);
		}
	};
	if (like) {
		_api.request(MTPfeed_LikePost(peer->input(), MTP_int(id.msg.bare))
		).done(sent).fail(failed).send();
	} else {
		_api.request(MTPfeed_DislikePost(peer->input(), MTP_int(id.msg.bare))
		).done(sent).fail(failed).send();
	}
}

std::vector<NewsPost> NewsFeed::parseAdded(
		const MTPfeed_FeedMessages &result,
		bool cached,
		uint64 invalidationsSince) {
	auto batch = std::vector<NewsPost>();
	if (result.type() != mtpc_feed_feedMessages) {
		return batch;
	}
	const auto &data = result.c_feed_feedMessages();
	const auto owner = &_owner->session().data();
	PrepareNewsPeers(
		owner,
		data.vusers(),
		data.vchats(),
		cached,
		_peerRevisions,
		invalidationsSince);
	for (const auto &message : data.vmessages().v) {
		if (const auto item = StorePost(
			owner,
			message,
			Data::NewsLiveChannelList::Added,
			cached,
			_cacheHydrated,
			_peerRevisions,
			invalidationsSince)) {
			AddMessage(batch.emplace_back(), item);
		}
	}
	if (const auto position = data.vread_max_position()) {
		auto &read = _timelines[int(NewsTab::Added)].readTill;
		const auto was = read;
		read = std::max(read, FromTL(*position));
		if (read != was) {
			persistReadPosition();
		}
	}
	return batch;
}

std::vector<NewsPost> NewsFeed::parseForYou(
		NewsTab tab,
		const MTPfeed_ForYouFeed &result,
		bool cached,
		uint64 invalidationsSince) {
	const auto owner = &_owner->session().data();
	const auto &data = result.data();
	PrepareNewsPeers(
		owner,
		data.vusers(),
		data.vchats(),
		cached,
		_peerRevisions,
		invalidationsSince);
	auto batch = std::vector<NewsPost>();
	auto rank = 0;
	for (const auto &entry : data.vitems().v) {
		if (entry.type() == mtpc_feedItemInterestCategories) {
			if (tab != NewsTab::Search) {
				batch.push_back({ .interests = true });
			}
			continue;
		}
		auto post = NewsPost{ .rank = ++rank };
		if (const auto id = data.vrecommendation_id()) {
			post.recommendation = id->v;
		}
		const auto add = [&](const MTPMessage &message) {
			if (const auto item = StorePost(
				owner,
				message,
				Data::NewsLiveChannelList::ForYou,
				cached,
				_cacheHydrated,
				_peerRevisions,
				invalidationsSince)) {
				AddMessage(post, item);
			}
		};
		if (entry.type() == mtpc_feedItemMessageGroup) {
			for (const auto &message : entry.c_feedItemMessageGroup().vmessages().v) {
				add(message);
			}
		} else {
			add(entry.c_feedItemMessage().vmessage());
		}
		if (!post.messages.empty()) {
			batch.push_back(std::move(post));
		}
	}
	return batch;
}

void NewsFeed::failed(NewsTab tab, const MTP::Error &error) {
	auto &state = _timelines[int(tab)];
	state.loading = false;
	state.error = MTP::IgnoreError(error) ? QString() : error.type();
	_changes.fire_copy(tab);
}

void NewsFeed::received(
		NewsTab tab,
		NewsPage page,
		std::vector<NewsPost> posts,
		bool progressed) {
	auto &state = _timelines[int(tab)];
	const auto forYouProgressed = (tab == NewsTab::ForYou
		&& page != NewsPage::Refresh)
		? std::make_optional(Data::NewsPostsMergeWouldAdd(state.posts, posts))
		: std::nullopt;
	if ((tab == NewsTab::Added && page == NewsPage::Initial)
		|| (tab == NewsTab::ForYou
			&& (page == NewsPage::Initial || page == NewsPage::Refresh))) {
		Data::RemoveCachedNewsPosts(state.posts);
	}
	if (page == NewsPage::Refresh && tab == NewsTab::ForYou) {
		auto merged = std::vector<NewsPost>();
		Data::MergeNewsPosts(merged, std::move(posts));
		Data::MergeNewsPosts(merged, std::move(state.posts));
		state.posts = std::move(merged);
	} else {
		Data::MergeNewsPosts(state.posts, std::move(posts));
	}
	if (forYouProgressed) {
		progressed = *forYouProgressed;
	}
	if (tab == NewsTab::Added) {
		ranges::stable_sort(state.posts, ranges::greater(), &NewsPost::position);
	}
	if (page == NewsPage::Older || page == NewsPage::Initial) {
		state.exhausted = Data::NewsFeedPageExhausted(
			true,
			tab == NewsTab::Search,
			progressed);
	} else if (page == NewsPage::Refresh) {
		state.exhausted = false;
	}
	state.loading = false;
	state.loaded = true;
	_changes.fire_copy(tab);
}

void NewsFeed::loadAdded(NewsPage page) {
	const auto epoch = _cacheEpoch;
	const auto revision = _cacheRevision;
	const auto &state = timeline(NewsTab::Added);
	const auto &posts = state.posts;
	const auto position = (page == NewsPage::Older)
		? state.olderContinuation.value_or(Data::MessagePosition())
		: (!posts.empty() && page == NewsPage::Newer)
		? posts.front().position
		: Data::MessagePosition();
	using Flag = MTPfeed_GetFeed::Flag;
	const auto flags = (position ? Flag::f_offset_position : Flag())
		| (page == NewsPage::Initial ? Flag::f_offset_to_max_read : Flag());
	const auto delta = (page == NewsPage::Initial) ? -kAddedPage / 2
		: (page == NewsPage::Newer) ? -kAddedPage : 0;
	_api.request(MTPfeed_GetFeed(MTP_flags(flags), MTP_int(0),
		position ? ToTL(position) : MTPFeedPosition(), MTP_int(delta),
		MTP_int(kAddedPage), MTPFeedPosition(), MTPFeedPosition(), MTP_long(0))
	).done([=](const MTPfeed_FeedMessages &result) {
		_owner->session().changes().sendNotifications();
		if (epoch != _cacheEpoch || !_owner->session().newsFeedAvailable()) {
			_timelines[int(NewsTab::Added)].loading = false;
			_changes.fire_copy(NewsTab::Added);
			return;
		}
		auto batch = parseAdded(result, false, revision);
		const auto ownerId = _owner->session().userId().bare;
		if (page == NewsPage::Initial) {
			auto bytes = SerializeNewsAddedCache(result, ownerId);
			const auto owner = &_owner->session().data();
			if (result.type() == mtpc_feed_feedMessages) {
				auto checked = base::flat_set<PeerId>();
				for (const auto &message : result.c_feed_feedMessages().vmessages().v) {
					const auto peer = PeerFromMessage(message);
					if (!checked.emplace(peer).second
						|| MayPersistLiveChannel(
							owner,
							peer,
							Data::NewsLiveChannelList::Added)
						|| bytes.isEmpty()) {
						continue;
					}
					const auto removal = RemoveNewsCachePeerFromAdded(
						bytes,
						ownerId,
						peer);
					if (removal.affected) {
						bytes = removal.bytes;
					}
				}
			}
			for (const auto &[peer, stamps] : _peerRevisions) {
				if (stamps.cacheCurrent(Data::NewsLiveChannelList::Added, revision)
					|| bytes.isEmpty()) {
					continue;
				}
				const auto removal = RemoveNewsCachePeerFromAdded(
					bytes,
					ownerId,
					peer);
				if (removal.affected) {
					bytes = removal.bytes;
				}
			}
			if (bytes.isEmpty()) {
				_owner->session().local().clearPref(kAddedCachePref);
			} else {
				_owner->session().local().writePref<QByteArray>(kAddedCachePref, bytes);
			}
		}
		auto responsePosition = Data::MessagePosition();
		if (result.type() == mtpc_feed_feedMessages) {
			const auto &data = result.c_feed_feedMessages();
			const auto wirePosition = (page == NewsPage::Newer)
				? data.vmax_position()
				: data.vmin_position();
			if (wirePosition) {
				responsePosition = FromTL(*wirePosition);
			}
		}
		if (!responsePosition && page != NewsPage::Newer) {
			if (const auto oldest = Data::NewsFeedOldestPosition(batch)) {
				responsePosition = *oldest;
			}
		}
		const auto queried = (position && page != NewsPage::Initial)
			? std::make_optional(position)
			: std::nullopt;
		const auto progressed = Data::NewsFeedCursorProgressed(
			queried,
			responsePosition,
			page == NewsPage::Newer);
		auto &state = _timelines[int(NewsTab::Added)];
		if (page == NewsPage::Initial) {
			state.olderContinuation = std::nullopt;
		}
		if (progressed && page != NewsPage::Newer && responsePosition) {
			state.olderContinuation = responsePosition;
		}
		received(NewsTab::Added, page, std::move(batch), progressed);
	}).fail([=](const MTP::Error &error) {
		failed(NewsTab::Added, error);
	}).send();
}

void NewsFeed::loadForYou(NewsTab tab, NewsPage page) {
	const auto epoch = _cacheEpoch;
	const auto revision = _cacheRevision;
	using Flag = MTPfeed_GetForYou::Flag;
	const auto flags = (tab == NewsTab::Search ? Flag::f_query : Flag())
		| (page == NewsPage::Refresh ? Flag::f_refresh : Flag());
	const auto id = _api.request(MTPfeed_GetForYou(MTP_flags(flags),
		MTP_string(tab == NewsTab::Search ? _query : QString()), MTP_int(kForYouPage))
	).done([=](const MTPfeed_ForYouFeed &result) {
		_owner->session().changes().sendNotifications();
		if (epoch != _cacheEpoch || !_owner->session().newsFeedAvailable()) {
			_timelines[int(tab)].loading = false;
			_changes.fire_copy(tab);
			return;
		}
		auto batch = parseForYou(tab, result, false, revision);
		if (tab == NewsTab::ForYou
			&& (page == NewsPage::Initial || page == NewsPage::Refresh)) {
			const auto ownerId = _owner->session().userId().bare;
			auto bytes = SerializeNewsForYouCache(result, ownerId);
			const auto owner = &_owner->session().data();
			auto checked = base::flat_set<PeerId>();
			const auto checkMessage = [&](const MTPMessage &message) {
				const auto peer = PeerFromMessage(message);
				if (!checked.emplace(peer).second
					|| MayPersistLiveChannel(
						owner,
						peer,
						Data::NewsLiveChannelList::ForYou)
					|| bytes.isEmpty()) {
					return;
				}
				const auto removal = RemoveNewsCachePeerFromForYou(
					bytes,
					ownerId,
					peer);
				if (removal.affected) {
					bytes = removal.bytes;
				}
			};
			for (const auto &item : result.data().vitems().v) {
				if (item.type() == mtpc_feedItemMessageGroup) {
					for (const auto &message : item.c_feedItemMessageGroup().vmessages().v) {
						checkMessage(message);
					}
				} else if (item.type() == mtpc_feedItemMessage) {
					checkMessage(item.c_feedItemMessage().vmessage());
				}
			}
			for (const auto &[peer, stamps] : _peerRevisions) {
				if (stamps.cacheCurrent(Data::NewsLiveChannelList::ForYou, revision)
					|| bytes.isEmpty()) {
					continue;
				}
				const auto removal = RemoveNewsCachePeerFromForYou(
					bytes,
					ownerId,
					peer);
				if (removal.affected) {
					bytes = removal.bytes;
				}
			}
			if (bytes.isEmpty()) {
				_owner->session().local().clearPref(kForYouCachePref);
			} else {
				_owner->session().local().writePref<QByteArray>(kForYouCachePref, bytes);
			}
		}
		if (tab == NewsTab::Search) {
			_searchRequest = 0;
		}
		const auto progressed = !batch.empty();
		received(tab, page, std::move(batch), progressed);
	}).fail([=](const MTP::Error &error) {
		if (tab == NewsTab::Search) {
			_searchRequest = 0;
		}
		failed(tab, error);
	}).send();
	if (tab == NewsTab::Search) {
		_searchRequest = id;
	}
}

} // namespace Api
