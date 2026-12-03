/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/flat_map.h"
#include "base/timer.h"
#include "data/data_news_feed.h"
#include "data/data_news_feed_posts.h"
#include "data/components/sponsored_messages.h"
#include "mtproto/sender.h"

class ApiWrap;

namespace Api {

enum class NewsTab { Added, ForYou, Search };
enum class NewsPage { Initial, Older, Newer, Refresh };

using Data::NewsPost;

struct NewsTimeline {
	std::vector<NewsPost> posts;
	Data::MessagePosition readTill;
	std::optional<Data::MessagePosition> olderContinuation;
	bool loaded = false;
	bool exhausted = false;
	bool loading = false;
	QString error;
};

struct NewsSponsors {
	QMap<QByteArray, Data::SponsoredMessage> entries;
	std::vector<QByteArray> order;
	std::optional<int> first;
	std::optional<int> between;
	base::flat_set<QByteArray> removed;
	crl::time received = 0;
	mtpRequestId request = 0;
};

class NewsFeed final {
public:
	explicit NewsFeed(not_null<ApiWrap*> api);

	void start();
	void prepareChannelDeletions();

	[[nodiscard]] const NewsTimeline &timeline(NewsTab tab) const;
	[[nodiscard]] rpl::producer<NewsTab> changes() const;
	void load(NewsTab tab, NewsPage page);
	void search(QString query);
	[[nodiscard]] const NewsSponsors &sponsors(NewsTab tab) const;
	void loadSponsors(NewsTab tab, bool refresh);
	void removeSponsor(NewsTab tab, const QByteArray &id);
	void reportOpen(NewsTab tab, const NewsPost &post, bool channel);
	void markRead(Data::MessagePosition position);
	void applyRead(int filter, const MTPFeedPosition &position);
	void vote(FullMsgId id, bool like, Fn<void(bool)> done);
	[[nodiscard]] const QString &query() const { return _query; }

private:
	void ensureCacheRestored();
	void restoreCache();
	void evictCache();
	void updateChannelAccess(
		PeerId peer,
		Data::NewsChannelInvalidation added,
		Data::NewsChannelInvalidation forYou);
	void persistReadPosition();
	void watchMessages();
	void sendRead();
	void loadAdded(NewsPage page);
	void loadForYou(NewsTab tab, NewsPage page);
	void failed(NewsTab tab, const MTP::Error &error);
	void received(
		NewsTab tab,
		NewsPage page,
		std::vector<NewsPost> posts,
		bool progressed);
	std::vector<NewsPost> parseAdded(
		const MTPfeed_FeedMessages &result,
		bool cached = false,
		uint64 invalidationsSince = 0);
	std::vector<NewsPost> parseForYou(
		NewsTab tab,
		const MTPfeed_ForYouFeed &result,
		bool cached = false,
		uint64 invalidationsSince = 0);

	const not_null<ApiWrap*> _owner;
	MTP::Sender _api;
	std::array<NewsTimeline, 3> _timelines;
	std::array<NewsSponsors, 2> _sponsors;
	QString _query;
	bool _watchingMessages = false;
	uint64 _cacheRevision = 0;
	uint64 _cacheEpoch = 0;
	base::flat_map<PeerId, Data::NewsChannelRevisions> _peerRevisions;
	base::flat_set<FullMsgId> _cacheHydrated;
	bool _cacheRestored = false;
	mtpRequestId _searchRequest = 0;
	mtpRequestId _readRequest = 0;
	Data::MessagePosition _pendingRead;
	base::Timer _readTimer;
	base::flat_set<FullMsgId> _votes;
	base::flat_set<mtpRequestId> _events;
	rpl::event_stream<NewsTab> _changes;
	rpl::lifetime _lifetime;
};

} // namespace Api
