/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "scheme.h"
#include "base/flat_map.h"
#include "data/data_news_feed.h"
#include "data/data_msg_id.h"
#include "data/data_messages.h"

#include <QtCore/QMap>

namespace Data {

[[nodiscard]] bool NewsPeerMetadataCurrent(
	const MTPChat &chat,
	const base::flat_map<PeerId, NewsChannelRevisions> &peers,
	uint64 requestRevision);

struct NewsPost {
	std::vector<FullMsgId> messages;
	Data::MessagePosition position;
	Data::MessagePosition oldest;
	uint64 group = 0;
	std::optional<uint64> recommendation;
	int rank = 0;
	bool interests = false;
	bool cached = false;

	friend bool operator==(const NewsPost &, const NewsPost &) = default;
};

struct NewsAdAnchor {
	FullMsgId post;
	FullMsgId previous;
};

[[nodiscard]] QMap<int, QByteArray> NewsAdPlacements(
	const std::vector<NewsPost> &posts,
	const std::vector<QByteArray> &ads,
	std::optional<int> first,
	std::optional<int> between,
	const QMap<QByteArray, NewsAdAnchor> &shown);

[[nodiscard]] bool NewsPostVisible(int y, int height, int top, int bottom);
[[nodiscard]] bool NewsFeedPageExhausted(
	bool terminalPage,
	bool searchPage,
	bool progressed);

bool RemoveNewsMessage(
	std::vector<NewsPost> &posts,
	FullMsgId id,
	const Fn<MessagePosition(FullMsgId)> &resolve);

bool MergeNewsPosts(std::vector<NewsPost> &posts, std::vector<NewsPost> incoming);
[[nodiscard]] bool NewsPostsMergeWouldAdd(
	std::vector<NewsPost> existing,
	std::vector<NewsPost> incoming);
std::size_t RemoveCachedNewsPosts(std::vector<NewsPost> &posts);
[[nodiscard]] bool NewsFeedCursorProgressed(
	const std::optional<MessagePosition> &queried,
	const MessagePosition &response,
	bool newer);
[[nodiscard]] std::optional<MessagePosition> NewsFeedOldestPosition(
	const std::vector<NewsPost> &posts);
[[nodiscard]] bool NewsCachedMessageRefreshAllowed(
	bool existingEdited,
	TimeId existingEditDate,
	TimeId incomingEditDate);

} // namespace Data
