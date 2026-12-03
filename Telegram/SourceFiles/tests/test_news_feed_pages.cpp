/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_news_feed_posts.h"
#include "api/api_news_feed_cache.h"
#include "boxes/news_feed_layout.h"
#include "tests/test_named_checks.hpp"

namespace {

[[nodiscard]] Data::NewsPost Post(int peer, int id, int date, uint64 album = 0) {
	const auto message = FullMsgId(PeerId(peer), id);
	const auto position = Data::MessagePosition{ message, date };
	return {
		.messages = { message },
		.position = position,
		.oldest = position,
		.group = album,
	};
}

[[nodiscard]] QString AlbumPagination() {
	auto posts = std::vector<Data::NewsPost>{ Post(10, 5, 200, 1) };
	const auto older = Post(10, 4, 198, 1);
	const auto other = Post(20, 1, 200, 1);
	if (!Data::MergeNewsPosts(posts, { posts.front(), older, other })) {
		return u"Overlapping page discarded new album items"_q;
	}
	if (posts.size() != 2 || posts.front().messages.size() != 2
		|| posts.front().position.fullId.msg != MsgId(5)
		|| posts.front().oldest != older.position
		|| posts.front().messages.front() != older.messages.front()) {
		return u"Page split an album or joined different channels"_q;
	}
	return Data::MergeNewsPosts(posts, { older, other })
		? u"Repeated page counted as progress"_q : QString();
}

[[nodiscard]] QString RemovedPosts() {
	const auto a = Post(1, 3, 10, 7);
	const auto b = Post(1, 4, 20, 7);
	const auto c = Post(2, 4, 20);
	auto posts = std::vector<Data::NewsPost>();
	Data::MergeNewsPosts(posts, { a, b, c, { .interests = true } });
	const auto resolve = [&](FullMsgId id) {
		return (id == a.position.fullId) ? a.position : c.position;
	};
	if (!Data::RemoveNewsMessage(posts, b.position.fullId, resolve)
		|| posts.size() != 3 || posts.front() != a
		|| Data::RemoveNewsMessage(posts, b.position.fullId, resolve)) {
		return u"Deleting an album member left an invalid cursor"_q;
	}
	if (!Data::RemoveNewsMessage(posts, a.position.fullId, resolve)
		|| posts.size() != 2 || posts.front() != c || !posts.back().interests) {
		return u"Deleting the last member changed an unrelated feed row"_q;
	}
	return {};
}

[[nodiscard]] QString RecommendationOrder() {
	auto posts = std::vector<Data::NewsPost>();
	auto a = Post(1, 6, 100);
	auto b = Post(2, 1, 200);
	a.rank = 1;
	b.rank = 2;
	Data::MergeNewsPosts(posts, { a, { .interests = true }, b });
	Data::MergeNewsPosts(posts, { { .interests = true }, b, a });
	if (posts.size() != 3 || !posts[1].interests
		|| posts[0].rank != 1 || posts[2].rank != 2) {
		return u"Recommendation order, rank or interest block changed"_q;
	}
	return {};
}

[[nodiscard]] QString SponsoredSlots() {
	const auto a = Post(1, 1, 10), b = Post(1, 2, 20), c = Post(1, 3, 30);
	const auto posts = std::vector<Data::NewsPost>{ a, { .interests = true }, b, c };
	const auto ids = std::vector<QByteArray>{ "x", "x", "y" };
	using Slots = QMap<int, QByteArray>;
	if (Data::NewsAdPlacements(posts, ids, {}, {}, {}) != Slots()
		|| Data::NewsAdPlacements(posts, ids, 0, {}, {}) != Slots{ { 0, "x" } }
		|| Data::NewsAdPlacements(posts, ids, {}, 2, {}) != Slots{ { 2, "x" } }
		|| Data::NewsAdPlacements(posts, ids, 1, 2, {})
			!= Slots{ { 0, "x" }, { 3, "y" } }) {
		return u"Sponsored slots counted interests, repeated ads or ignored spacing"_q;
	}
	const auto anchors = QMap<QByteArray, Data::NewsAdAnchor>{
		{ "seen", { b.position.fullId, a.position.fullId } },
	};
	if (Data::NewsAdPlacements(posts, ids, 1, 2, anchors) != Slots{ { 2, "seen" } }
		|| Data::NewsAdPlacements({ a, c }, ids, 1, {}, anchors) != Slots{ { 0, "seen" } }) {
		return u"A visible advertisement moved to an unrelated post"_q;
	}
	return {};
}

[[nodiscard]] QString CompactAdaptiveLayout() {
	const auto request = [&](int fullHeight, int lineHeight = 18) {
		return Ui::NewsCompactLayoutRequest{
			.fullTextHeight = fullHeight,
			.lineHeight = lineHeight,
			.maxLines = 3,
			.minimumHeight = 56 * lineHeight / 18,
			.textTop = 9 * lineHeight / 18,
			.collapsedDateTop = 30 * lineHeight / 18,
			.dateHeight = lineHeight,
		};
	};
	const auto wideShort = Ui::ComputeNewsCompactLayout(request(18));
	const auto narrowLong = Ui::ComputeNewsCompactLayout(request(90));
	const auto narrowMedium = Ui::ComputeNewsCompactLayout(request(36));
	if (wideShort.lines != 1 || wideShort.height != 56
		|| narrowMedium.lines != 2 || narrowMedium.height <= wideShort.height
		|| narrowLong.lines != 3 || narrowLong.height <= narrowMedium.height
		|| narrowLong.dateTop <= narrowMedium.dateTop) {
		return u"Compact News rows did not adapt height to wrapped text"_q;
	}
	const auto scaled = Ui::ComputeNewsCompactLayout(request(135, 27));
	return (scaled.lines == 3 && scaled.height > narrowLong.height)
		? QString()
		: u"Compact News layout ignored the interface font scale"_q;
}

[[nodiscard]] QString NewsTypographyScalesWithChatText() {
	const auto small = Ui::ComputeNewsTypography(13);
	const auto large = Ui::ComputeNewsTypography(18);
	if (small.body != 13 || small.preview != 12 || small.meta != 11) {
		return u"Compact News typography is not derived from the chat text size"_q;
	}
	if (large.body != 18 || large.preview <= small.preview || large.meta <= small.meta) {
		return u"Changing the chat text size did not change News glyph metrics"_q;
	}
	return {};
}


[[nodiscard]] int64 ChatChannelIdProbe(const MTPChat &chat) {
	return (chat.type() == mtpc_channel) ? chat.c_channel().vid().v : 0;
}

[[nodiscard]] MTPChat CacheChannel(
		int64 id,
		const QString &username,
		int64 accessHash,
		MTPDchannel::Flags extraFlags = MTPDchannel::Flags()) {
	using Flag = MTPDchannel::Flag;
	auto flags = Flag::f_broadcast | extraFlags;
	if (!username.isEmpty()) {
		flags |= Flag::f_username;
	}
	if (accessHash) {
		flags |= Flag::f_access_hash;
	}
	return MTP_channel(
		MTP_flags(flags),
		MTP_long(id),
		accessHash ? MTP_long(accessHash) : MTPlong(),
		MTP_string("Channel " + QString::number(id)),
		username.isEmpty() ? MTPstring() : MTP_string(username),
		MTP_chatPhotoEmpty(),
		MTP_int(1703980800),
		MTPVector<MTPRestrictionReason>(),
		MTPChatAdminRights(),
		MTPChatBannedRights(),
		MTPChatBannedRights(),
		MTPint(),
		MTPVector<MTPUsername>(),
		MTPRecentStory(),
		MTPPeerColor(),
		MTPPeerColor(),
		MTPEmojiStatus(),
		MTPint(),
		MTPint(),
		MTPlong(),
		MTPlong(),
		MTPlong(),
		MTPlong(),
		MTPint());
}

[[nodiscard]] MTPMessage CacheMessage(
		int64 channelId,
		int32 id,
		const QString &text,
		MTPDmessage::Flags extraFlags = MTPDmessage::Flags(),
		MTPMessageMedia media = MTP_messageMediaEmpty()) {
	using Flag = MTPDmessage::Flag;
	auto flags = Flag::f_post | extraFlags;
	if (media.type() != mtpc_messageMediaEmpty) {
		flags |= Flag::f_media;
	}
	return MTP_message(
		MTP_flags(flags),
		MTP_int(id),
		MTPPeer(),
		MTPint(),
		MTPstring(),
		MTP_peerChannel(MTP_long(channelId)),
		MTPPeer(),
		MTPMessageFwdHeader(),
		MTPlong(),
		MTPlong(),
		MTPPeer(),
		MTPMessageReplyHeader(),
		MTP_int(1703980800 + id),
		MTP_string(text),
		media,
		MTPReplyMarkup(),
		MTPVector<MTPMessageEntity>(),
		MTPint(),
		MTPint(),
		MTPMessageReplies(),
		MTPint(),
		MTPstring(),
		MTPlong(),
		MTPMessageReactions(),
		MTPVector<MTPRestrictionReason>(),
		MTPint(),
		MTPint(),
		MTPlong(),
		MTPFactCheck(),
		MTPint(),
		MTPlong(),
		MTPSuggestedPost(),
		MTPint(),
		MTPstring(),
		MTPRichMessage());
}

[[nodiscard]] QByteArray MakeAddedCache(
		const QVector<MTPMessage> &messages,
		const QVector<MTPChat> &chats,
		const QVector<MTPUser> &users = {},
		uint64 owner = 1001) {
	const auto page = MTP_feed_feedMessages(
		MTP_flags(MTPDfeed_feedMessages::Flags()),
		MTPFeedPosition(),
		MTPFeedPosition(),
		MTPFeedPosition(),
		MTP_vector<MTPMessage>(messages),
		MTP_vector<MTPChat>(chats),
		MTP_vector<MTPUser>(users));
	return Api::SerializeNewsAddedCache(page, owner);
}

[[nodiscard]] std::vector<MTPMessage> CachedMessages(
		const QByteArray &bytes,
		uint64 owner = 1001) {
	const auto page = Api::ReadNewsAddedCache(bytes, owner);
	if (!page) {
		return {};
	}
	auto result = std::vector<MTPMessage>();
	for (const auto &message : page->c_feed_feedMessages().vmessages().v) {
		result.push_back(message);
	}
	return result;
}

[[nodiscard]] QString CachePrivacyFiltering() {
	const auto channel = CacheChannel(42, u"publicchannel"_q, 777);
	if (!Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"public post"_q))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 0, u"no id"_q))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"protected"_q,
			MTPDmessage::Flag::f_noforwards))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"timed"_q,
			MTPDmessage::Flag::f_ttl_period))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"scheduled"_q,
			MTPDmessage::Flag::f_from_scheduled))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"restricted"_q,
			MTPDmessage::Flag::f_restriction_reason))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"paid"_q,
			MTPDmessage::Flag::f_paid_suggested_post_stars))) {
		return u"Protected, timed or restricted posts passed eligibility"_q;
	}
	const auto invoice = MTP_messageMediaInvoice(
		MTP_flags(MTPDmessageMediaInvoice::Flags()),
		MTPstring(), MTPstring(), MTPWebDocument(), MTPint(),
		MTPstring(), MTPlong(), MTPstring(), MTPMessageExtendedMedia());
	const auto photo = MTP_messageMediaPhoto(
		MTP_flags(MTPDmessageMediaPhoto::Flag::f_ttl_seconds),
		MTPPhoto(), MTP_int(60), MTPDocument());
	const auto spoiler = MTP_messageMediaPhoto(
		MTP_flags(MTPDmessageMediaPhoto::Flag::f_spoiler),
		MTPPhoto(), MTPint(), MTPDocument());
	if (Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"spoiler"_q,
			MTPDmessage::Flags(), spoiler))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"invoice"_q,
			MTPDmessage::Flags(), invoice))
		|| Api::IsCacheableNewsMessage(CacheMessage(42, 5, u"expiring"_q,
			MTPDmessage::Flags(), photo))) {
		return u"Payment or expiring media passed eligibility"_q;
	}
	const auto service = MTP_messageService(
		MTP_flags(MTPDmessageService::Flags()),
		MTP_int(9),
		MTPPeer(),
		MTP_peerChannel(MTP_long(42)),
		MTPPeer(),
		MTPMessageReplyHeader(),
		MTP_int(1703980800),
		MTP_messageActionEmpty(),
		MTPMessageReactions(),
		MTPint());
	if (Api::IsCacheableNewsMessage(service)) {
		return u"Service messages passed eligibility"_q;
	}
	if (!Api::IsCacheableNewsChannel(channel)
		|| Api::IsCacheableNewsChannel(CacheChannel(42, QString(), 777))
		|| Api::IsCacheableNewsChannel(CacheChannel(42, u"public"_q, 0))
		|| Api::IsCacheableNewsChannel(CacheChannel(42, u"public"_q, 777,
			MTPDchannel::Flag::f_left))
		|| Api::IsCacheableNewsChannel(CacheChannel(42, u"public"_q, 777,
			MTPDchannel::Flag::f_min))
		|| Api::IsCacheableNewsChannel(CacheChannel(42, u"public"_q, 777,
			MTPDchannel::Flag::f_noforwards))
		|| Api::IsCacheableNewsChannel(CacheChannel(42, u"public"_q, 777,
			MTPDchannel::Flag::f_restricted))
		|| Api::IsCacheableNewsChannel(CacheChannel(42, u"public"_q, 777,
			MTPDchannel::Flag::f_megagroup))) {
		return u"Private, inaccessible or protected channels passed eligibility"_q;
	}
	return {};
}

[[nodiscard]] QString CacheRoundTripContent() {
	const auto channel = CacheChannel(42, u"publicchannel"_q, 777);
	const auto text = u"Breaking headline with real text"_q;
	const auto bytes = MakeAddedCache(
		{ CacheMessage(42, 5, text) },
		{ channel });
	if (bytes.isEmpty()) {
		return u"Eligible first page serialized to nothing"_q;
	}
	const auto messages = CachedMessages(bytes);
	if (messages.size() != 1 || messages.front().type() != mtpc_message
		|| messages.front().c_message().vmessage().v != text
		|| messages.front().c_message().vid().v != 5) {
		return u"Reopened cache lost the post text or id"_q;
	}
	const auto page = Api::ReadNewsAddedCache(bytes, 1001);
	const auto chats = page->c_feed_feedMessages().vchats().v;
	if (chats.size() != 1 || ChatChannelIdProbe(chats.front()) != 42) {
		return u"Reopened cache lost the source channel"_q;
	}
	return {};
}

[[nodiscard]] QString CacheEvictionsAndDeletions() {
	const auto channel = CacheChannel(42, u"publicchannel"_q, 777);
	const auto kept = CacheMessage(42, 5, u"surviving post"_q);
	const auto deleted = CacheMessage(42, 6, u"deleted post"_q);
	const auto before = CachedMessages(MakeAddedCache({ kept, deleted }, { channel }));
	if (before.size() != 2) {
		return u"Initial cache did not store both posts"_q;
	}
	// Simulate reopening after the deletion was evicted: the rewritten
	// page no longer references the removed message.
	const auto after = CachedMessages(MakeAddedCache({ kept }, { channel }));
	if (after.size() != 1 || after.front().c_message().vid().v != 5) {
		return u"Deleted post revived after the evicted page was rewritten"_q;
	}
	// A page whose channel became private or protected caches nothing.
	const auto privatized = CacheChannel(42, QString(), 777);
	const auto protectedChannel = CacheChannel(42, u"publicchannel"_q, 777,
		MTPDchannel::Flag::f_noforwards);
	if (!MakeAddedCache({ kept }, { privatized }).isEmpty()
		|| !MakeAddedCache({ kept }, { protectedChannel }).isEmpty()) {
		return u"Posts of a private or protected channel were persisted"_q;
	}
	// Losing every eligible entry must serialize to nothing, which the
	// caller treats as eviction rather than an empty page.
	const auto unsafe = CacheMessage(42, 7, u"protected post"_q,
		MTPDmessage::Flag::f_noforwards);
	if (!MakeAddedCache({ unsafe }, { channel }).isEmpty()) {
		return u"A page with only ineligible posts was persisted"_q;
	}
	return {};
}

[[nodiscard]] QString CacheAccountAndCorruption() {
	const auto channel = CacheChannel(42, u"publicchannel"_q, 777);
	const auto bytes = MakeAddedCache(
		{ CacheMessage(42, 5, u"account bound"_q) },
		{ channel });
	if (bytes.isEmpty()) {
		return u"Fixture cache was not written"_q;
	}
	// Same bytes, wrong account: the blob must never cross accounts.
	if (Api::ReadNewsAddedCache(bytes, 2002)
		|| Api::ReadNewsAddedCache(bytes, 0)) {
		return u"Cache written by account A validated for account B"_q;
	}
	// The other account writes its own independent blob.
	const auto other = MakeAddedCache(
		{ CacheMessage(42, 5, u"account bound"_q) },
		{ channel },
		{},
		2002);
	if (other.isEmpty() || other == bytes
		|| !Api::ReadNewsAddedCache(other, 2002)
		|| Api::ReadNewsAddedCache(other, 1001)) {
		return u"Accounts A and B do not have isolated cache storage"_q;
	}
	// Corruption is invalid, never an empty page.
	if (Api::ReadNewsAddedCache(bytes.mid(1), 1001)
		|| Api::ReadNewsAddedCache(bytes + 'x', 1001)
		|| Api::ReadNewsAddedCache(bytes.left(bytes.size() - 1), 1001)
		|| Api::ReadNewsAddedCache(QByteArray(), 1001)
		|| Api::ReadNewsForYouCache(bytes, 1001)) {
		return u"Corrupt, trailing, foreign or empty cache bytes validated"_q;
	}
	return {};
}

[[nodiscard]] QString CacheForYouGroups() {
	const auto channel = CacheChannel(42, u"publicchannel"_q, 777);
	const auto good = CacheMessage(42, 5, u"album good"_q);
	const auto bad = CacheMessage(42, 6, u"album protected"_q,
		MTPDmessage::Flag::f_noforwards);
	const auto items = QVector<MTPFeedItem>{
		MTP_feedItemInterestCategories(),
		MTP_feedItemMessageGroup(MTP_vector<MTPMessage>({ good, good })),
		MTP_feedItemMessageGroup(MTP_vector<MTPMessage>({ good, bad })),
		MTP_feedItemMessage(CacheMessage(42, 9, u"single post"_q)),
	};
	const auto feed = MTP_feed_forYouFeed(
		MTP_flags(MTPDfeed_forYouFeed::Flag::f_recommendation_id),
		MTP_vector<MTPFeedItem>(items),
		MTP_vector<MTPChat>({ channel }),
		MTP_vector<MTPUser>({}),
		MTP_long(424242));
	const auto bytes = Api::SerializeNewsForYouCache(feed, 1001);
	const auto back = Api::ReadNewsForYouCache(bytes, 1001);
	if (!back) {
		return u"For You cache did not reopen"_q;
	}
	const auto &read = back->data().vitems().v;
	auto groups = 0;
	auto singles = 0;
	auto interests = 0;
	for (const auto &item : read) {
		groups += (item.type() == mtpc_feedItemMessageGroup);
		singles += (item.type() == mtpc_feedItemMessage);
		interests += (item.type() == mtpc_feedItemInterestCategories);
	}
	if (interests != 1 || groups != 1 || singles != 1 || read.size() != 3) {
		return u"A group with a protected member was not dropped whole"_q;
	}
	const auto id = back->data().vrecommendation_id();
	if (!id || id->v != 424242) {
		return u"Recommendation id did not round trip"_q;
	}
	return {};
}

[[nodiscard]] QString NewsMembershipReplyAfterAccessChange() {
	using List = Data::NewsLiveChannelList;
	using Mode = Data::NewsChannelInvalidation;
	const auto id = peerFromChannel(ChannelId(42));
	const auto member = CacheChannel(42, u"channel"_q, 123, MTPDchannel::Flag::f_in_news);
	const auto forbidden = MTPChat(MTP_channelForbidden(
		MTP_flags(MTPDchannelForbidden::Flag::f_broadcast),
		MTP_long(42), MTP_long(123), MTP_string("Channel"), MTPint()));
	auto peers = base::flat_map<PeerId, Data::NewsChannelRevisions>();
	auto current = member;
	const auto accept = [&](const MTPChat &incoming, uint64 request) {
		if (Data::NewsPeerMetadataCurrent(incoming, peers, request)) {
			current = incoming;
		}
	};
	current = forbidden;
	peers[id].recordUpdate(List::Added, Mode::All, 2);
	peers[id].recordUpdate(List::ForYou, Mode::All, 2);
	accept(member, 1);
	if (current.type() != mtpc_channelForbidden) {
		return u"An earlier joined snapshot undid loss of channel access"_q;
	}
	accept(member, 2);
	const auto post = CacheMessage(42, 5, u"Joined channel"_q);
	if (CachedMessages(MakeAddedCache({ post }, { current })).size() != 1) {
		return u"A fresh joined channel did not survive an offline reopen"_q;
	}
	peers[id].recordUpdate(List::Added, Mode::None, 3);
	peers[id].recordUpdate(List::ForYou, Mode::None, 3);
	accept(forbidden, 2);
	if (current.type() != mtpc_channel || !current.c_channel().is_in_news()) {
		return u"A delayed forbidden channel undid restored membership"_q;
	}
	const auto other = CacheChannel(43, u"other"_q, 321);
	if (!Data::NewsPeerMetadataCurrent(other, peers, 1)) {
		return u"One channel's change blocked unrelated peer metadata"_q;
	}
	return {};
}

[[nodiscard]] QString CachePeerScopedRemoval() {
	const auto first = CacheChannel(42, u"joined"_q, 777);
	const auto second = CacheChannel(43, u"other"_q, 888);
	const auto firstPost = CacheMessage(42, 5, u"joined post"_q);
	const auto secondPost = CacheMessage(43, 6, u"other post"_q);
	const auto secondAlbumPost = CacheMessage(43, 7, u"other album post"_q);
	const auto bytes = MakeAddedCache(
		{ firstPost, secondPost },
		{ first, second });
	if (bytes.isEmpty()) {
		return u"Two-peer cache fixture was not written"_q;
	}
	const auto absent = Api::RemoveNewsCachePeerFromAdded(
		bytes,
		1001,
		peerFromChannel(ChannelId(44)));
	if (absent.affected || !absent.bytes.isEmpty()) {
		return u"An unrelated recommendation rewrote the stored page"_q;
	}
	const auto removed = Api::RemoveNewsCachePeerFromAdded(
		bytes,
		1001,
		peerFromChannel(ChannelId(42)));
	if (!removed.affected || removed.bytes.isEmpty()) {
		return u"Membership loss did not filter the affected cached peer"_q;
	}
	const auto messages = CachedMessages(removed.bytes);
	if (messages.size() != 1
		|| messages.front().c_message().vid().v != 6
		|| messages.front().c_message().vpeer_id().c_peerChannel().vchannel_id().v != 43) {
		return u"Peer filtering failed to preserve the other eligible channel"_q;
	}
	const auto onlyFirst = MakeAddedCache({ firstPost }, { first });
	const auto emptied = Api::RemoveNewsCachePeerFromAdded(
		onlyFirst,
		1001,
		peerFromChannel(ChannelId(42)));
	if (!emptied.affected || !emptied.bytes.isEmpty()) {
		return u"Removing the last cached peer did not clear the page"_q;
	}
	if (!Api::ReadNewsAddedCache(bytes, 1001)) {
		return u"Filtering mutated the original cache bytes"_q;
	}
	const auto feedItems = QVector<MTPFeedItem>{
		MTP_feedItemInterestCategories(),
		MTP_feedItemMessage(firstPost),
		MTP_feedItemMessageGroup(MTP_vector<MTPMessage>({ secondPost, secondAlbumPost })),
	};
	const auto feed = MTP_feed_forYouFeed(
		MTP_flags(MTPDfeed_forYouFeed::Flags()),
		MTP_vector<MTPFeedItem>(feedItems),
		MTP_vector<MTPChat>({ first, second }),
		MTP_vector<MTPUser>({}),
		MTP_long(0));
	const auto feedBytes = Api::SerializeNewsForYouCache(feed, 1001);
	const auto feedRemoved = Api::RemoveNewsCachePeerFromForYou(
		feedBytes,
		1001,
		peerFromChannel(ChannelId(42)));
	const auto feedBack = feedRemoved.affected
		? Api::ReadNewsForYouCache(feedRemoved.bytes, 1001)
		: std::nullopt;
	if (!feedBack) {
		return u"For You peer filtering discarded unrelated eligible rows"_q;
	}
	const auto &items = feedBack->data().vitems().v;
	if (items.size() != 2
		|| items.front().type() != mtpc_feedItemInterestCategories
		|| items.back().type() != mtpc_feedItemMessageGroup) {
		return u"For You peer filtering did not preserve unrelated items"_q;
	}
	for (const auto &message : items.back().c_feedItemMessageGroup().vmessages().v) {
		if (message.c_message().vpeer_id().c_peerChannel().vchannel_id().v != 43) {
			return u"For You filtering left a row from the invalidated peer"_q;
		}
	}
	return {};
}

[[nodiscard]] QString CacheUnrelatedMetadata() {
	const auto channel = CacheChannel(42, u"publicchannel"_q, 777);
	const auto unrelated = CacheChannel(77, u"unrelated"_q, 888);
	const auto author = MTP_userEmpty(MTP_long(555));
	const auto stranger = MTP_userEmpty(MTP_long(556));
	const auto bytes = MakeAddedCache(
		{ CacheMessage(42, 5, u"text"_q) },
		{ channel, unrelated },
		{ author, stranger });
	const auto page = Api::ReadNewsAddedCache(bytes, 1001);
	if (!page) {
		return u"Cache with extra metadata did not reopen"_q;
	}
	const auto &data = page->c_feed_feedMessages();
	if (data.vchats().v.size() != 1
		|| ChatChannelIdProbe(data.vchats().v.front()) != 42) {
		return u"Unrelated channels were persisted in the cache"_q;
	}
	// Neither user is referenced by the post, so none may be cached.
	if (!data.vusers().v.isEmpty()) {
		return u"Unrelated users were persisted in the cache"_q;
	}
	return {};
}

[[nodiscard]] QString CacheReadPositionValidation() {
	const auto peer = peerFromChannel(ChannelId(42));
	const auto position = Data::MessagePosition{
		{ peer, MsgId(123) },
		1700000000,
	};
	const auto bytes = Api::SerializeNewsReadPosition(position);
	const auto back = Api::ReadNewsReadPosition(bytes);
	if (!back || *back != position) {
		return u"Valid read position did not round trip"_q;
	}
	if (Api::ReadNewsReadPosition(bytes + 'x')
		|| Api::ReadNewsReadPosition(bytes.left(bytes.size() - 1))
		|| Api::ReadNewsReadPosition(QByteArray())) {
		return u"Trailing junk or truncated read position was accepted"_q;
	}
	const auto zeroPeer = Api::SerializeNewsReadPosition({
		{ PeerId(0), MsgId(123) },
		1700000000,
	});
	const auto userPeer = Api::SerializeNewsReadPosition({
		{ peerFromUser(UserId(77)), MsgId(123) },
		1700000000,
	});
	const auto zeroMsg = Api::SerializeNewsReadPosition({
		{ peer, MsgId(0) },
		1700000000,
	});
	const auto zeroDate = Api::SerializeNewsReadPosition({
		{ peer, MsgId(123) },
		0,
	});
	// Write-side validation is best-effort; the strict contract is that
	// no invalid payload ever validates on read.
	for (const auto &invalid : { zeroPeer, userPeer, zeroMsg, zeroDate }) {
		if (Api::ReadNewsReadPosition(invalid)) {
			return u"An invalid read position validated"_q;
		}
	}
	auto corrupted = bytes;
	corrupted[4] = 0;
	corrupted[5] = 0;
	corrupted[6] = 0;
	corrupted[7] = 0;
	if (Api::ReadNewsReadPosition(corrupted)) {
		return u"A zero-peer read position validated"_q;
	}
	const auto older = Api::ReadNewsReadPosition(Api::SerializeNewsReadPosition({
		{ peer, MsgId(100) },
		1699999999,
	}));
	if (!older || !(*older < position)) {
		return u"Read positions are not monotonically comparable"_q;
	}
	return {};
}

[[nodiscard]] QString InitialOverlapKeepsOlderProgression() {
	auto cachedAlbum = Post(10, 5, 200, 1);
	cachedAlbum.cached = true;
	cachedAlbum.messages.push_back(Post(10, 4, 190, 1).position.fullId);
	auto liveAuthoritative = Post(10, 5, 200, 2);
	liveAuthoritative.rank = 9;
	liveAuthoritative.recommendation = 7;
	auto olderCached = Post(10, 3, 180);
	olderCached.cached = true;
	auto liveUnrelated = Post(11, 3, 180);
	auto posts = std::vector<Data::NewsPost>{
		cachedAlbum,
		olderCached,
		liveUnrelated,
	};
	if (Data::RemoveCachedNewsPosts(posts) != 2
		|| posts.size() != 1 || posts.front() != liveUnrelated) {
		return u"Initial replacement did not clear the cached first page"_q;
	}
	Data::MergeNewsPosts(posts, { liveAuthoritative });
	if (posts.size() != 2 || posts.back().group != 2
		|| posts.back().rank != 9 || !posts.back().recommendation
		|| posts.back().messages.size() != 1) {
		return u"Live album grouping and recommendation metadata were not authoritative"_q;
	}
	const auto boundary = Data::MessagePosition{
		{ PeerId(10), MsgId(4) },
		190,
	};
	const auto older = Data::MessagePosition{
		{ PeerId(10), MsgId(3) },
		180,
	};
	if (!Data::NewsFeedCursorProgressed(std::nullopt, boundary, false)
		|| Data::NewsFeedCursorProgressed(boundary, boundary, false)
		|| !Data::NewsFeedCursorProgressed(boundary, older, false)
		|| Data::NewsFeedCursorProgressed(boundary, boundary, true)
		|| !Data::NewsFeedCursorProgressed(boundary, cachedAlbum.position, true)
		|| Data::NewsFeedCursorProgressed(boundary, {}, false)) {
		return u"Added pagination did not compare the server cursor"_q;
	}
	auto repeatedCached = Post(10, 5, 200);
	repeatedCached.cached = true;
	auto repeated = std::vector<Data::NewsPost>{ repeatedCached };
	const auto same = std::vector<Data::NewsPost>{ Post(10, 5, 200) };
	const auto progressed = Data::NewsPostsMergeWouldAdd(repeated, same);
	Data::RemoveCachedNewsPosts(repeated);
	Data::MergeNewsPosts(repeated, std::vector<Data::NewsPost>(same));
	if (progressed || repeated.size() != 1 || repeated.front().cached
		|| !Data::NewsPostsMergeWouldAdd(repeated, { Post(10, 4, 190) })
		|| !Data::NewsFeedPageExhausted(true, false, false)
		|| Data::NewsFeedPageExhausted(true, false, true)
		|| Data::NewsFeedPageExhausted(false, false, false)
		|| !Data::NewsFeedPageExhausted(true, true, true)) {
		return u"Repeated For You pages or empty pages produced the wrong cursor state"_q;
	}
	return {};
}

[[nodiscard]] QString ContinuationFallbackAndCachedRefresh() {
	const auto newest = Post(10, 8, 300);
	const auto oldest = Post(10, 3, 100);
	const auto middle = Post(10, 5, 200);
	const auto batch = std::vector<Data::NewsPost>{ newest, oldest, middle };
	const auto fallback = Data::NewsFeedOldestPosition(batch);
	if (!fallback || *fallback != oldest.position) {
		return u"Missing min_position did not fall back to the oldest valid batch item"_q;
	}
	if (Data::NewsFeedOldestPosition({ { .interests = true } })) {
		return u"An all-filtered batch invented a continuation cursor"_q;
	}
	if (!Data::NewsFeedCursorProgressed(middle.position, oldest.position, false)
		|| !Data::NewsFeedCursorProgressed(oldest.position, middle.position, true)
		|| Data::NewsFeedCursorProgressed(oldest.position, middle.position, false)
		|| Data::NewsFeedCursorProgressed(middle.position, oldest.position, true)
		|| Data::NewsFeedCursorProgressed(oldest.position, oldest.position, false)) {
		return u"Server cursors did not distinguish progress from a repeated boundary"_q;
	}
	if (!Data::NewsCachedMessageRefreshAllowed(false, 0, 0)
		|| !Data::NewsCachedMessageRefreshAllowed(true, 200, 200)
		|| !Data::NewsCachedMessageRefreshAllowed(true, 200, 300)
		|| Data::NewsCachedMessageRefreshAllowed(true, 200, 100)
		|| Data::NewsCachedMessageRefreshAllowed(true, 200, 0)) {
		return u"An older or unedited cache snapshot could replace a newer live edit"_q;
	}
	return {};
}

[[nodiscard]] QString VisibleNewsRows() {
	using Data::NewsPostVisible;
	if (!NewsPostVisible(0, 1000, 100, 300)
		|| !NewsPostVisible(200, 80, 100, 240)
		|| NewsPostVisible(200, 80, 100, 239)
		|| NewsPostVisible(0, 0, 10, 30)
		|| NewsPostVisible(0, 200, 10, 10)) {
		return u"Reading a tall post or a half-visible card was misclassified"_q;
	}
	return {};
}

} // namespace

int main() {
	return Test::NamedChecks::Run({
		{ "Albums across pages and channels", AlbumPagination },
		{ "Initial cache overlap still allows older pages", InitialOverlapKeepsOlderProgression },
		{ "Cursor fallback and cached content refresh decisions", ContinuationFallbackAndCachedRefresh },
		{ "Compact and expanded post visibility", VisibleNewsRows },
		{ "Adaptive compact text layout", CompactAdaptiveLayout },
		{ "Chat text scale drives News glyph metrics", NewsTypographyScalesWithChatText },
		{ "Cache eligibility excludes protected and private content", CachePrivacyFiltering },
		{ "Peer invalidation filters only matching cache rows", CachePeerScopedRemoval },
		{ "News peer metadata after access loss and regain", NewsMembershipReplyAfterAccessChange },
		{ "Cached posts preserve text through reopening", CacheRoundTripContent },
		{ "Deletions and eligibility loss evict persisted pages", CacheEvictionsAndDeletions },
		{ "Cache is account-bound and rejects corruption", CacheAccountAndCorruption },
		{ "For You groups drop ineligible members whole", CacheForYouGroups },
		{ "Cache excludes unrelated users and channels", CacheUnrelatedMetadata },
		{ "Read position validation is strict and monotone", CacheReadPositionValidation },
		{ "Deleted feed messages and album cursors", RemovedPosts },
		{ "Recommendations preserve server order", RecommendationOrder },
		{ "Sponsored slots, deduplication and visible anchors", SponsoredSlots },
	});
}
