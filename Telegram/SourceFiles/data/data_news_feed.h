/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <array>
#include <crl/crl_time.h>
#include <QtCore/QStringView>

namespace Data {

[[nodiscard]] bool NewsFeedAllowed(QStringView policy, bool premium);

enum class NewsFeedAccessProof : uchar {
	Unknown,
	Cached,
	Confirmed,
};

struct NewsFeedAccessDecision {
	NewsFeedAccessProof proof = NewsFeedAccessProof::Unknown;
	bool allowed = false;
	bool confirmedDenied = false;

	friend bool operator==(
		const NewsFeedAccessDecision &,
		const NewsFeedAccessDecision &) = default;
};

struct NewsFeedCachedPolicy {
	bool present = false;
	QString policy;
};

[[nodiscard]] QString EncodeNewsFeedCachedPolicy(QStringView policy);
[[nodiscard]] NewsFeedCachedPolicy DecodeNewsFeedCachedPolicy(
	QStringView encoded,
	bool legacyAllowed);
[[nodiscard]] NewsFeedAccessDecision ResolveNewsFeedAccess(
	bool configResolved,
	QStringView policy,
	bool premium,
	bool cachedPolicyPresent,
	QStringView cachedPolicy);

enum class NewsLiveChannelList : uchar {
	Added,
	ForYou,
};

struct NewsLiveChannelState {
	bool canUseNews = false;
	bool amIn = false;
	bool inNews = false;
	bool hasUsername = false;
	bool hasAccess = false;
	bool protectedContent = false;
	bool sensitiveContent = false;
	bool unavailable = false;
};

enum class NewsChannelInvalidation : uchar {
	None,
	CachedOnly,
	All,
};

class NewsChannelRevisions final {
public:
	void recordUpdate(
		NewsLiveChannelList list,
		NewsChannelInvalidation mode,
		uint64 revision);
	[[nodiscard]] bool metadataCurrent(uint64 requestRevision) const;
	[[nodiscard]] bool liveCurrent(
		NewsLiveChannelList list,
		uint64 requestRevision) const;
	[[nodiscard]] bool cacheCurrent(
		NewsLiveChannelList list,
		uint64 requestRevision) const;

private:
	uint64 _metadata = 0;
	std::array<uint64, 2> _cache = {};
	std::array<uint64, 2> _live = {};
};

[[nodiscard]] bool NewsLiveChannelAllowed(
	NewsLiveChannelList list,
	const NewsLiveChannelState &state);
[[nodiscard]] NewsChannelInvalidation NewsChannelInvalidationFor(
	NewsLiveChannelList list,
	const NewsLiveChannelState &state);
[[nodiscard]] bool NewsCachedChannelImportAllowed(
	bool fullyLoaded,
	bool minimalRestricted);

class NewsMembership final {
public:
	[[nodiscard]] bool inNews() const { return _inNews; }
	void applyServer(bool inNews, bool minimal, crl::time now);
	void applyLocal(bool inNews, crl::time now);

private:
	crl::time _localUntil = 0;
	bool _inNews = false;
};

} // namespace Data
