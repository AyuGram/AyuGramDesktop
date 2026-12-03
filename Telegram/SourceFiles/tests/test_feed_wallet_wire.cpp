/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "logs.h"
#include "scheme.h"

#include "api/api_read_metric.h"
#include "api/api_spam_recovery.h"
#include "api/api_peer_settings_requests.h"

#include "data/data_gift_resale_request.h"
#include "data/data_news_feed.h"
#include "data/data_star_gift_ribbon.h"
#include "main/main_app_config_resolution.h"
#include "tests/test_named_checks.hpp"
#include "wallet/wallet_staking_request.h"

namespace {

[[nodiscard]] QString FeedPageRequest() {
	const auto position = MTP_feedPosition(
		MTP_int(1700000000),
		MTP_peerChannel(MTP_long(51)),
		MTP_int(34));
	const auto request = MTPfeed_GetFeed(
		MTP_flags(MTPfeed_GetFeed::Flag::f_offset_position),
		MTP_int(0),
		position,
		MTP_int(0),
		MTP_int(30),
		MTPFeedPosition(),
		MTPFeedPosition(),
		MTP_long(0));
	const auto expected = mtpBuffer{
		0x7e76d7d3, 1, 0,
		0x5059dc73, 1700000000, mtpPrime(0xa2a5371e), 51, 0, 34,
		0, 30, 0, 0,
	};
	auto actual = mtpBuffer();
	request.write(actual);
	return (actual == expected) ? QString() : u"Incorrect feed cursor"_q;
}

[[nodiscard]] QString ReadMetricWithoutRecommendation() {
	const auto metric = Api::FinalizedReadMetric{ 23, 7, 1000, 500, 200, 1000 }.toTL();
	const auto expected = mtpBuffer{
		mtpPrime(0xea8fc40d), 23, 7, 0, 1000, 500, 200, 1000, 0,
	};
	auto actual = mtpBuffer();
	metric.write(actual);
	return (actual == expected) ? QString() : u"Incorrect chat read metric"_q;
}

[[nodiscard]] QString ReadMetricOnFeed() {
	auto metric = Api::FinalizedReadMetric{ 23, 7, 1000, 500, 200, 1000 };
	metric.context = { u"feed"_q, u"card"_q, 518, 2 };
	metric.eventTime = 1700000000;
	const auto recommended = metric.toTL();
	const auto &data = recommended.data();
	if (data.vflags().v != 31 || data.vrecommendation_id()->v != 518
		|| data.vrecommendation_rank()->v != 2 || data.vsurface()->v != "feed"
		|| data.vrecommendation_role()->v != "card" || data.vevent_time()->v != 1700000000) {
		return u"Recommendation context was lost"_q;
	}
	metric.context = { u"added"_q, {}, {}, 9 };
	const auto added = metric.toTL();
	return (added.data().vflags().v == 24 && added.data().vsurface()->v == "added")
		? QString() : u"Added post claimed recommendation metadata"_q;
}

[[nodiscard]] QString PoolContractRequests() {
	using Wallet::StakingDirection;
	const auto wire = [](StakingDirection direction, bool all) {
		auto bytes = mtpBuffer();
		std::visit([&](const auto &method) {
			method.write(bytes);
		}, Wallet::MakeStakingRequest(direction, 321, all));
		return bytes;
	};
	for (const auto all : { false, true }) {
		if (wire(StakingDirection::Deposit, all)
			!= mtpBuffer{ 0x321d6b4f, all ? 1 : 0, 321, 0 }
			|| wire(StakingDirection::Withdraw, all)
			!= mtpBuffer{ mtpPrime(0xf46f432c), all ? 1 : 0, 321, 0 }) {
			return u"Incorrect pool contract request"_q;
		}
	}
	return {};
}

[[nodiscard]] QString PendingWithdrawal() {
	const auto input = mtpBuffer{
		mtpPrime(0x9f7783f7), 0x34e46ca8,
	};
	const auto end = input.constData() + input.size();
	auto cursor = input.constData();
	auto peer = MTPWalletTransactionPeer();
	if (!peer.read(cursor, end) || cursor != end) {
		return u"Staking peer rejected"_q;
	}
	if (peer.c_walletTransactionPeerStaking().vaction().type()
		!= mtpc_walletStakingActionWithdrawPending) {
		return u"Incorrect staking action"_q;
	}
	cursor = input.constData();
	return peer.read(cursor, end - 1)
		? u"Truncated staking action accepted"_q
		: QString();
}

[[nodiscard]] QString ResaleSearchRouting() {
	auto filter = Data::ResaleGiftsFilter();
	filter.collections = { 11, 12 };
	filter.query = u"  Rose  "_q;
	filter.fragmentOnly = true;
	filter.attributes = {
		{ 1, Data::GiftAttributeIdType::Model },
		{ 2, Data::GiftAttributeIdType::Backdrop },
	};
	const auto request = Data::MakeResaleGiftsRequest(10, filter, u"next"_q);
	const auto merged = std::get_if<MTPpayments_GetResaleStarGiftsMerged>(
		&request);
	if (!merged) {
		return u"Expected a multi-collection request"_q;
	}
	auto actual = mtpBuffer();
	merged->write(actual);
	const auto expected = mtpBuffer{
		0x6d2df2ad, 139, 0, 0, mtpc_vector, 2, 11, 0, 12, 0,
		mtpc_vector, 1, mtpPrime(mtpc_starGiftAttributeIdBackdrop), 2,
		0x736f5204, 0x65, 0x78656e04, 0x74, 50,
	};
	return (actual == expected) ? QString() : u"Incorrect merged search"_q;
}

[[nodiscard]] QString SingleCollectionAndCraftRouting() {
	auto filter = Data::ResaleGiftsFilter();
	filter.collections = { 12 };
	filter.fragmentOnly = true;
	auto request = Data::MakeResaleGiftsRequest(10, filter, {});
	const auto single = std::get_if<MTPpayments_GetResaleStarGifts>(&request);
	auto actual = mtpBuffer();
	if (single) {
		single->write(actual);
	}
	if (actual != mtpBuffer{ 0x7a5fa236, 131, 0, 0, 12, 0, 0, 50 }) {
		return u"Single collection lost its Fragment filter"_q;
	}
	filter.query = u"Rose"_q;
	request = Data::MakeResaleGiftsRequest(10, filter, {});
	if (!std::holds_alternative<MTPpayments_GetResaleStarGiftsMerged>(request)) {
		return u"A text query must use the search method"_q;
	}
	filter.forCraft = true;
	request = Data::MakeResaleGiftsRequest(10, filter, {});
	const auto craft = std::get_if<MTPpayments_GetResaleStarGifts>(&request);
	actual.clear();
	if (craft) {
		craft->write(actual);
	}
	return (actual == mtpBuffer{ 0x7a5fa236, 19, 0, 0, 10, 0, 0, 50 })
		? QString()
		: u"Craft must use its original collection"_q;
}

[[nodiscard]] QString CollectionSelection() {
	const auto selected = std::vector<uint64>{ 10, 11 };
	if (Data::ToggleResaleCollection(selected, 12, 2)
		|| Data::ToggleResaleCollection({ 10 }, 10, 5)) {
		return u"Collection selection exceeded its bounds"_q;
	}
	if (Data::ToggleResaleCollection(selected, 10, 2) != std::vector<uint64>{ 11 }
		|| Data::ToggleResaleCollection({ 10 }, 12, 1) != std::vector<uint64>{ 12 }
		|| Data::ToggleResaleCollection({ 10 }, 12, 2) != std::vector<uint64>{ 10, 12 }) {
		return u"Collection selection changed the wrong listings"_q;
	}
	return {};
}


[[nodiscard]] QString SpamRecoveryContract() {
	const auto request = MTPmessages_ReportNotSpam(MTP_inputPeerUser(
		MTP_long(321),
		MTP_long(999)));
	auto actual = mtpBuffer();
	request.write(actual);
	const auto expected = mtpBuffer{
		mtpPrime(0xcbc097bb), mtpPrime(0xdde8a54c), 321, 0, 999, 0,
	};
	if (actual != expected) {
		return u"Incorrect not-spam recovery request"_q;
	}
	using Flag = MTPDpeerSettings::Flag;
	const auto settings = MTP_peerSettings(
		MTP_flags(Flag::f_spam | Flag::f_report_spam | Flag::f_add_contact),
		MTP_int(0),
		MTP_string(QString()),
		MTP_int(0),
		MTP_long(0),
		MTP_string(QString()),
		MTP_long(0),
		MTP_string(QString()),
		MTP_string(QString()),
		MTP_int(0),
		MTP_int(0),
		MTP_long(0),
		MTP_long(0));
	const auto &data = settings.c_peerSettings();
	return (data.is_spam() && data.is_report_spam() && data.is_add_contact())
		? QString()
		: u"Spam flag did not survive unrelated peer settings"_q;
}


[[nodiscard]] QString SpamRecoveryDecisionState() {
	auto recovery = Api::SpamRecovery();
	const auto peer = PeerId(12345);
	auto sends = 0;
	auto applied = 0;
	auto succeeded = 0;
	auto failed = 0;
	Fn<void(const MTPBool&)> boolDone;
	Fn<void(bool)> boolFail;
	const auto hooks = [&] {
		return Api::SpamRecoveryHooks{
			.send = [&](
					Fn<void(const MTPBool&)> done,
					Fn<void(bool)> fail) {
				++sends;
				boolDone = std::move(done);
				boolFail = std::move(fail);
			},
			.applySuccess = [&] { ++applied; },
		};
	};
	const auto report = [&] {
		return recovery.report(
			peer,
			true,
			hooks(),
			[&] { ++succeeded; },
			[&] { ++failed; });
	};
	using Start = Api::SpamRecoveryStart;
	if (report() != Start::Started || sends != 1
		|| report() != Start::AlreadyActive || sends != 1) {
		return u"Not-spam clicks were not deduplicated"_q;
	}
	const auto initialGeneration = recovery.generation(peer);
	boolDone(MTPBool(MTP_boolFalse()));
	if (applied != 1 || succeeded != 1 || failed || recovery.active(peer)
		|| recovery.generation(peer) != initialGeneration + 1) {
		return u"boolFalse did not complete idempotent spam recovery"_q;
	}
	if (report() != Start::Started || sends != 2) {
		return u"A completed recovery blocked a later report"_q;
	}
	boolFail(true);
	if (applied != 1 || succeeded != 1 || failed != 1 || recovery.active(peer)
		|| recovery.generation(peer) != initialGeneration + 1) {
		return u"Network failure incorrectly cleared the spam mark"_q;
	}
	if (report() != Start::Started) {
		return u"A failed report could not be retried"_q;
	}
	boolFail(false);
	if (failed != 1 || recovery.active(peer)) {
		return u"A silent server failure showed a notice or blocked retry"_q;
	}
	if (recovery.report(peer, false, hooks(), {}, {}) != Start::Ineligible
		|| sends != 3) {
		return u"An ineligible peer sent a recovery request"_q;
	}
	return {};
}

[[nodiscard]] QString DialogSpamSnapshotGenerations() {
	auto recovery = Api::SpamRecovery();
	const auto peer = PeerId(12345);
	Fn<void(const MTPBool&)> boolDone;
	const auto send = [&](Fn<void(const MTPBool&)> done, Fn<void(bool)>) {
		boolDone = std::move(done);
	};
	const auto issueSnapshots = [&] {
		return std::vector<Api::SpamRecovery::Generations>{
			recovery.snapshot(),
			recovery.snapshot(),
			recovery.snapshot(),
			recovery.snapshot(),
		};
	};
	const auto stale = issueSnapshots();
	if (recovery.report(
			peer,
			true,
			{ .send = send },
			{},
			{}) != Api::SpamRecoveryStart::Started) {
		return u"Spam recovery did not start for snapshot regression"_q;
	}
	boolDone(MTPBool(MTP_boolFalse()));
	for (const auto &snapshot : stale) {
		if (recovery.trustSpam(snapshot, peer)
			|| !recovery.trustSpam(snapshot, PeerId(54321))) {
			return u"A stale pinned, direct, queued or filter dialog snapshot was trusted"_q;
		}
	}
	const auto fresh = recovery.snapshot();
	return (!recovery.trustSpam(fresh, peer))
		? u"A fresh genuine post-recovery spam mark was suppressed"_q
		: QString();
}

[[nodiscard]] QString DelayedDifferenceSpamSnapshot() {
	auto recovery = Api::SpamRecovery();
	const auto peer = PeerId(12345);
	const auto unrelated = PeerId(54321);
	Fn<void(const MTPBool&)> boolDone;
	const auto send = [&](Fn<void(const MTPBool&)> done, Fn<void(bool)>) {
		boolDone = std::move(done);
	};
	const auto delayedDifference = recovery.snapshot();
	if (recovery.report(
			peer,
			true,
			{ .send = send },
			{},
			{}) != Api::SpamRecoveryStart::Started) {
		return u"Difference regression could not start recovery"_q;
	}
	boolDone(MTPBool(MTP_boolFalse()));
	if (recovery.trustSpam(delayedDifference, peer)
		|| !recovery.trustSpam(delayedDifference, unrelated)) {
		return u"A delayed pre-recovery difference restored or overmasked spam"_q;
	}
	const auto followupSlice = recovery.snapshot();
	if (!recovery.trustSpam(followupSlice, peer)) {
		return u"A post-recovery difference slice suppressed a genuine fresh mark"_q;
	}
	const auto unrelatedSettingsOnly = MTP_peerSettings(
		MTP_flags(MTPDpeerSettings::Flag::f_add_contact),
		MTP_int(0),
		MTP_string(QString()),
		MTP_int(0),
		MTP_long(0),
		MTP_string(QString()),
		MTP_long(0),
		MTP_string(QString()),
		MTP_string(QString()),
		MTP_int(0),
		MTP_int(0),
		MTP_long(0),
		MTP_long(0));
	return unrelatedSettingsOnly.c_peerSettings().is_add_contact()
		? QString()
		: u"Unrelated peer settings were not independent of the spam bit"_q;
}

[[nodiscard]] QString PeerSettingsSupersessionState() {
	auto requests = Api::PeerSettingsRequests();
	const auto peer = PeerId(12345);
	if (!requests.start(peer, 11) || requests.start(peer, 12)
		|| !requests.active(peer)) {
		return u"Peer settings requests were not deduplicated"_q;
	}
	if (requests.supersede(peer) != std::optional<mtpRequestId>(11)
		|| requests.active(peer)
		|| requests.supersede(peer)) {
		return u"A superseded peer settings request was not cancelled"_q;
	}
	if (!requests.start(peer, 13)) {
		return u"A replacement peer settings request was rejected"_q;
	}
	if (requests.finish(peer, 11) || !requests.active(peer)) {
		return u"A late result replaced the current peer settings"_q;
	}
	return (!requests.finish(peer, 13) || requests.active(peer))
		? u"A finished peer settings request stayed active"_q
		: QString();
}

[[nodiscard]] QString FeedAccessAndMembership() {
	if (!Data::NewsFeedAllowed(u"enabled", false)
		|| !Data::NewsFeedAllowed(u"premium", true)
		|| Data::NewsFeedAllowed(u"premium", false)
		|| Data::NewsFeedAllowed(u"disabled", true)
		|| Data::NewsFeedAllowed({}, true)
		|| Data::NewsFeedAllowed(u"unknown", true)) {
		return u"Incorrect News access"_q;
	}
	auto membership = Data::NewsMembership();
	membership.applyServer(true, false, 1);
	membership.applyServer(false, true, 2);
	if (!membership.inNews()) {
		return u"A minimal channel cleared the News membership"_q;
	}
	membership.applyLocal(false, 1000);
	membership.applyServer(true, false, 10999);
	if (membership.inNews()) {
		return u"A stale channel restored an unfollowed subscription"_q;
	}
	membership.applyServer(true, false, 11000);
	return membership.inNews() ? QString() : u"Server changes never resumed"_q;
}

[[nodiscard]] QString FeedAccessFallbackAndLiveChannel() {
	using Proof = Data::NewsFeedAccessProof;
	const auto encoded = Data::EncodeNewsFeedCachedPolicy(u"premium");
	const auto cached = Data::DecodeNewsFeedCachedPolicy(encoded, false);
	const auto migrated = Data::DecodeNewsFeedCachedPolicy({}, true);
	if (!cached.present || cached.policy != u"premium"
		|| !migrated.present || migrated.policy != u"premium"
		|| Data::DecodeNewsFeedCachedPolicy({}, false).present) {
		return u"Cached raw News policy was not preserved and migrated"_q;
	}
	if (Data::ResolveNewsFeedAccess(false, {}, false, migrated.present, migrated.policy).allowed
		|| !Data::ResolveNewsFeedAccess(false, {}, true, migrated.present, migrated.policy).allowed) {
		return u"Legacy migration did not follow the official Premium bit"_q;
	}
	const auto unresolved = Data::ResolveNewsFeedAccess(false, {}, false, true, u"enabled");
	const auto unknown = Data::ResolveNewsFeedAccess(false, {}, false, false, {});
	const auto offlineDenied = Data::ResolveNewsFeedAccess(false, {}, false, true, u"disabled");
	const auto denied = Data::ResolveNewsFeedAccess(true, u"disabled", true, true, u"premium");
	const auto confirmed = Data::ResolveNewsFeedAccess(true, u"premium", true, true, u"premium");
	const auto withoutOfficialPremium = Data::ResolveNewsFeedAccess(false, {}, false, true, u"premium");
	const auto withOfficialPremium = Data::ResolveNewsFeedAccess(false, {}, true, true, u"premium");
	if (!unresolved.allowed || unresolved.proof != Proof::Cached
		|| unresolved.confirmedDenied
		|| unknown.allowed || unknown.proof != Proof::Unknown
		|| offlineDenied.allowed || offlineDenied.confirmedDenied
		|| denied.allowed || !denied.confirmedDenied
		|| denied.proof != Proof::Confirmed
		|| !confirmed.allowed || confirmed.confirmedDenied
		|| withoutOfficialPremium.allowed || !withOfficialPremium.allowed) {
		return u"Offline News access did not use the raw verified policy"_q;
	}
	if ((unknown.allowed == denied.allowed)
		&& (unknown.proof == denied.proof)) {
		return u"Unknown and confirmed denial collapsed into one state"_q;
	}
	using Response = Main::AppConfigResponse;
	if (!Main::AppConfigResponseResolves(false, Response::Valid)
		|| Main::AppConfigResponseResolves(false, Response::Malformed)
		|| Main::AppConfigResponseResolves(false, Response::NotModified)
		|| !Main::AppConfigResponseResolves(true, Response::NotModified)) {
		return u"Malformed or first NotModified response resolved AppConfig"_q;
	}
	const auto live = Data::NewsLiveChannelState{
		.canUseNews = true,
		.hasUsername = true,
		.hasAccess = true,
	};
	const auto member = Data::NewsLiveChannelState{
		.canUseNews = true,
		.amIn = true,
		.inNews = true,
		.hasUsername = true,
		.hasAccess = true,
	};
	using List = Data::NewsLiveChannelList;
	if (!Data::NewsLiveChannelAllowed(List::ForYou, live)
		|| Data::NewsLiveChannelAllowed(List::Added, live)
		|| !Data::NewsLiveChannelAllowed(List::Added, member)) {
		return u"An unjoined public recommendation was treated as inaccessible"_q;
	}
	for (auto state : {
			Data::NewsLiveChannelState{ .amIn = true, .inNews = true, .hasUsername = true, .hasAccess = true },
			Data::NewsLiveChannelState{ .canUseNews = true, .amIn = true, .inNews = true, .hasUsername = true, .hasAccess = true, .unavailable = true },
		}) {
		if (Data::NewsLiveChannelAllowed(List::ForYou, state)
			|| Data::NewsLiveChannelAllowed(List::Added, state)) {
			return u"A real access loss kept live News rows"_q;
		}
	}
	auto cacheProtected = member;
	cacheProtected.protectedContent = true;
	auto cacheSensitive = member;
	cacheSensitive.sensitiveContent = true;
	using Invalidation = Data::NewsChannelInvalidation;
	if (!Data::NewsLiveChannelAllowed(List::ForYou, cacheProtected)
		|| Data::NewsChannelInvalidationFor(List::ForYou, cacheProtected)
			!= Invalidation::CachedOnly
		|| !Data::NewsLiveChannelAllowed(List::ForYou, cacheSensitive)
		|| Data::NewsChannelInvalidationFor(List::ForYou, cacheSensitive)
			!= Invalidation::CachedOnly) {
		return u"Content protection invalidated live rows instead of only cache"_q;
	}
	auto unjoined = live;
	if (Data::NewsChannelInvalidationFor(List::ForYou, unjoined)
		!= Invalidation::CachedOnly) {
		return u"A live unjoined public recommendation did not survive"_q;
	}
	unjoined.hasAccess = false;
	if (!Data::NewsLiveChannelAllowed(List::ForYou, unjoined)
		|| Data::NewsChannelInvalidationFor(List::ForYou, unjoined)
			!= Invalidation::CachedOnly) {
		return u"An access-hash-less live recommendation was not cache-filtered"_q;
	}
	unjoined.hasAccess = true;
	unjoined.hasUsername = false;
	if (Data::NewsChannelInvalidationFor(List::ForYou, unjoined)
		!= Invalidation::All) {
		return u"A public channel becoming private kept live rows"_q;
	}
	auto left = member;
	left.amIn = false;
	if (Data::NewsChannelInvalidationFor(List::ForYou, left)
		== Invalidation::All) {
		return u"Membership loss removed a still-valid live public row"_q;
	}
	if (Data::NewsChannelInvalidationFor(List::Added, left)
		!= Invalidation::All) {
		return u"Membership loss kept Added rows"_q;
	}
	if (!Data::NewsCachedChannelImportAllowed(false, false)
		|| Data::NewsCachedChannelImportAllowed(false, true)
		|| Data::NewsCachedChannelImportAllowed(true, false)) {
		return u"A stale cache snapshot overwrote a restricted minimal peer"_q;
	}
	return {};
}

[[nodiscard]] QString NewsChannelRevisionOrderings() {
	using List = Data::NewsLiveChannelList;
	using Invalidation = Data::NewsChannelInvalidation;
	const auto forbidBoth = [](Data::NewsChannelRevisions &revisions, uint64 revision) {
		revisions.recordUpdate(List::Added, Invalidation::All, revision);
		revisions.recordUpdate(List::ForYou, Invalidation::All, revision);
	};
	{
		auto revisions = Data::NewsChannelRevisions();
		constexpr auto oldRequest = uint64(10);
		forbidBoth(revisions, 11);
		if (revisions.metadataCurrent(oldRequest)
			|| revisions.liveCurrent(List::Added, oldRequest)
			|| revisions.liveCurrent(List::ForYou, oldRequest)
			|| revisions.cacheCurrent(List::Added, oldRequest)
			|| revisions.cacheCurrent(List::ForYou, oldRequest)) {
			return u"A pre-forbidden response imported or rendered old channel data"_q;
		}
	}
	{
		auto revisions = Data::NewsChannelRevisions();
		forbidBoth(revisions, 11);
		constexpr auto freshRequest = uint64(11);
		if (!revisions.metadataCurrent(freshRequest)
			|| !revisions.liveCurrent(List::Added, freshRequest)
			|| !revisions.liveCurrent(List::ForYou, freshRequest)
			|| !revisions.cacheCurrent(List::Added, freshRequest)
			|| !revisions.cacheCurrent(List::ForYou, freshRequest)) {
			return u"A post-forbidden request rejected fresh member metadata or cache"_q;
		}
	}
	auto revisions = Data::NewsChannelRevisions();
	constexpr auto request = uint64(20);
	revisions.recordUpdate(List::Added, Invalidation::All, 21);
	revisions.recordUpdate(List::ForYou, Invalidation::CachedOnly, 21);
	if (revisions.liveCurrent(List::Added, request)
		|| revisions.cacheCurrent(List::Added, request)
		|| !revisions.liveCurrent(List::ForYou, request)
		|| revisions.cacheCurrent(List::ForYou, request)) {
		return u"Added loss did not preserve exactly the valid For You live row"_q;
	}
	auto reverseOrder = Data::NewsChannelRevisions();
	reverseOrder.recordUpdate(List::ForYou, Invalidation::CachedOnly, 21);
	reverseOrder.recordUpdate(List::Added, Invalidation::All, 21);
	if (reverseOrder.liveCurrent(List::Added, request)
		|| reverseOrder.cacheCurrent(List::Added, request)
		|| !reverseOrder.liveCurrent(List::ForYou, request)
		|| reverseOrder.cacheCurrent(List::ForYou, request)) {
		return u"Invalidation order changed Added and For You isolation"_q;
	}
	return {};
}

[[nodiscard]] QString GiftCatalogRibbonPriority() {
	using Ribbon = Data::StarGiftRibbon;
	const auto ribbon = [](Data::StarGiftRibbonData data, int now = 1000) {
		return Data::StarGiftCatalogRibbon(data, now);
	};
	const auto fresh = Data::StarGiftRibbonData{ .isNew = true };
	if (ribbon(fresh) != Ribbon::New) {
		return u"A fresh catalog gift did not get the new ribbon"_q;
	}
	if (ribbon({}) != Ribbon::None) {
		return u"An ordinary old gift got a ribbon"_q;
	}
	// Sold out beats every other state, including new and auction.
	if (ribbon({ .limitedCount = 100, .limitedLeft = 0, .auction = true, .isNew = true })
		!= Ribbon::SoldOut) {
		return u"A sold out gift did not take ribbon priority"_q;
	}
	// Auction beats new, premium and limited while stock remains.
	const auto auction = Data::StarGiftRibbonData{
		.limitedCount = 100,
		.limitedLeft = 5,
		.auction = true,
		.isNew = true,
		.requirePremium = true,
	};
	if (ribbon(auction) != Ribbon::Auction) {
		return u"A live auction did not beat new, premium and limited"_q;
	}
	auto upcoming = auction;
	upcoming.auctionStartDate = 2000;
	if (ribbon(upcoming) != Ribbon::AuctionSoon) {
		return u"An upcoming auction was not distinguished"_q;
	}
	// New beats premium and limited, fresh unlimited gifts included.
	if (ribbon({ .limitedCount = 100, .limitedLeft = 5, .isNew = true })
		!= Ribbon::New) {
		return u"A new limited gift did not show new instead of limited"_q;
	}
	if (ribbon({ .isNew = true, .requirePremium = true }) != Ribbon::New) {
		return u"A new premium gift did not show new instead of premium"_q;
	}
	// Premium beats limited, limited is the fallback label.
	if (ribbon({ .limitedCount = 100, .limitedLeft = 5, .requirePremium = true })
		!= Ribbon::Premium) {
		return u"A premium limited gift did not show premium"_q;
	}
	if (ribbon({ .limitedCount = 100, .limitedLeft = 5 }) != Ribbon::Limited) {
		return u"A limited gift did not show limited"_q;
	}
	return {};
}

} // namespace

int main() {
	return Test::NamedChecks::Run({
		{ "Multi-collection gift search", ResaleSearchRouting },
		{ "Single collection and craft", SingleCollectionAndCraftRouting },
		{ "Collection picker bounds", CollectionSelection },
		{ "Not Spam request and peer settings", SpamRecoveryContract },
		{ "Not Spam Bool and failure decisions", SpamRecoveryDecisionState },
		{ "Dialog snapshots across spam recovery", DialogSpamSnapshotGenerations },
		{ "Delayed difference snapshots across spam recovery", DelayedDifferenceSpamSnapshot },
		{ "Peer settings supersession", PeerSettingsSupersessionState },
		{ "Feed entitlement and channel membership", FeedAccessAndMembership },
		{ "Offline entitlement and live channel access", FeedAccessFallbackAndLiveChannel },
		{ "News channel revisions orderings and list isolation", NewsChannelRevisionOrderings },
		{ "Feed page cursor", FeedPageRequest },
		{ "Read metric outside the feed", ReadMetricWithoutRecommendation },
		{ "Read metrics from Added and For You", ReadMetricOnFeed },
		{ "Staking and unstaking, exact amount and all", PoolContractRequests },
		{ "Pending withdrawal in transaction history", PendingWithdrawal },
		{ "Gift catalog ribbon priority", GiftCatalogRibbonPriority },
	});
}
