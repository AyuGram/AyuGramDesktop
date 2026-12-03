/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "scheme.h"

#include "base/basic_types.h"
#include "data/data_msg_id.h"
#include "data/data_messages.h"

namespace Api {

inline constexpr auto kNewsFeedCacheVersion = quint32(2);
inline constexpr auto kNewsFeedCacheMaxBytes = 384 * 1024;
inline constexpr auto kNewsFeedCacheMaxEntries = 40;
inline constexpr auto kNewsFeedCacheMaxGroup = 16;
inline constexpr auto kNewsFeedCacheMaxPeers = 64;
inline constexpr auto kNewsFeedCacheMaxEntryBytes = 128 * 1024;

[[nodiscard]] bool IsCacheableNewsMessage(const MTPMessage &message);
[[nodiscard]] bool IsCacheableNewsChannel(const MTPChat &chat);

struct NewsCachePeerRemoval {
	bool affected = false;
	QByteArray bytes;
};

[[nodiscard]] QByteArray SerializeNewsAddedCache(
	const MTPfeed_FeedMessages &page,
	uint64 ownerId);
[[nodiscard]] std::optional<MTPfeed_FeedMessages> ReadNewsAddedCache(
	const QByteArray &bytes,
	uint64 ownerId);
[[nodiscard]] NewsCachePeerRemoval RemoveNewsCachePeerFromAdded(
	const QByteArray &bytes,
	uint64 ownerId,
	PeerId peer);
[[nodiscard]] QByteArray SerializeNewsForYouCache(
	const MTPfeed_ForYouFeed &page,
	uint64 ownerId);
[[nodiscard]] std::optional<MTPfeed_ForYouFeed> ReadNewsForYouCache(
	const QByteArray &bytes,
	uint64 ownerId);
[[nodiscard]] NewsCachePeerRemoval RemoveNewsCachePeerFromForYou(
	const QByteArray &bytes,
	uint64 ownerId,
	PeerId peer);
[[nodiscard]] QByteArray SerializeNewsReadPosition(
	Data::MessagePosition position);
[[nodiscard]] std::optional<Data::MessagePosition> ReadNewsReadPosition(
	const QByteArray &bytes);

} // namespace Api
