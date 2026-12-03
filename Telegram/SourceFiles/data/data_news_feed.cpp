/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_news_feed.h"

namespace Data {
namespace {

constexpr auto kMembershipSettleTime = crl::time(10000);

} // namespace

bool NewsFeedAllowed(QStringView policy, bool premium) {
	return policy == u"enabled" || (premium && policy == u"premium");
}

QString EncodeNewsFeedCachedPolicy(QStringView policy) {
	return QString(u"1:") + policy.toString();
}

NewsFeedCachedPolicy DecodeNewsFeedCachedPolicy(
		QStringView encoded,
		bool legacyAllowed) {
	if (encoded.startsWith(u"1:")) {
		return { .present = true, .policy = encoded.mid(2).toString() };
	} else if (legacyAllowed) {
		return { .present = true, .policy = QString(u"premium") };
	}
	return {};
}

NewsFeedAccessDecision ResolveNewsFeedAccess(
		bool configResolved,
		QStringView policy,
		bool premium,
		bool cachedPolicyPresent,
		QStringView cachedPolicy) {
	if (!configResolved) {
		if (!cachedPolicyPresent) {
			return {};
		}
		return {
			.proof = NewsFeedAccessProof::Cached,
			.allowed = NewsFeedAllowed(cachedPolicy, premium),
		};
	}
	const auto allowed = NewsFeedAllowed(policy, premium);
	return {
		.proof = NewsFeedAccessProof::Confirmed,
		.allowed = allowed,
		.confirmedDenied = !allowed,
	};
}

void NewsChannelRevisions::recordUpdate(
		NewsLiveChannelList list,
		NewsChannelInvalidation mode,
		uint64 revision) {
	_metadata = revision;
	if (mode != NewsChannelInvalidation::None) {
		_cache[int(list)] = revision;
		if (mode == NewsChannelInvalidation::All) {
			_live[int(list)] = revision;
		}
	}
}

bool NewsChannelRevisions::metadataCurrent(uint64 requestRevision) const {
	return _metadata <= requestRevision;
}

bool NewsChannelRevisions::liveCurrent(
		NewsLiveChannelList list,
		uint64 requestRevision) const {
	return _live[int(list)] <= requestRevision;
}

bool NewsChannelRevisions::cacheCurrent(
		NewsLiveChannelList list,
		uint64 requestRevision) const {
	return _cache[int(list)] <= requestRevision;
}

bool NewsLiveChannelAllowed(
		NewsLiveChannelList list,
		const NewsLiveChannelState &state) {
	if (!state.canUseNews
		|| !state.hasUsername
		|| state.unavailable) {
		return false;
	}
	return (list == NewsLiveChannelList::ForYou)
		|| (state.amIn && state.inNews);
}

NewsChannelInvalidation NewsChannelInvalidationFor(
		NewsLiveChannelList list,
		const NewsLiveChannelState &state) {
	if (!NewsLiveChannelAllowed(list, state)) {
		return NewsChannelInvalidation::All;
	}
	const auto cacheable = state.amIn
		&& state.hasAccess
		&& !state.protectedContent
		&& !state.sensitiveContent
		&& (list != NewsLiveChannelList::Added || state.inNews);
	return cacheable
		? NewsChannelInvalidation::None
		: NewsChannelInvalidation::CachedOnly;
}

bool NewsCachedChannelImportAllowed(bool fullyLoaded, bool minimalRestricted) {
	return !fullyLoaded && !minimalRestricted;
}

void NewsMembership::applyServer(bool inNews, bool minimal, crl::time now) {
	if (!minimal && now >= _localUntil) {
		_inNews = inNews;
	}
}

void NewsMembership::applyLocal(bool inNews, crl::time now) {
	_inNews = inNews;
	_localUntil = now + kMembershipSettleTime;
}

} // namespace Data
