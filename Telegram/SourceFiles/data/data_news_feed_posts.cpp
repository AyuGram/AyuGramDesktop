/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_news_feed_posts.h"

#include "base/flat_map.h"
#include "base/flat_set.h"

namespace Data {

bool NewsPeerMetadataCurrent(
		const MTPChat &chat,
		const base::flat_map<PeerId, NewsChannelRevisions> &peers,
		uint64 requestRevision) {
	if (chat.type() != mtpc_channel
		&& chat.type() != mtpc_channelForbidden
		&& chat.type() != mtpc_community
		&& chat.type() != mtpc_communityForbidden) {
		return true;
	}
	const auto peer = chat.match([](const auto &data) {
		return peerFromChannel(data.vid().v);
	});
	const auto i = peers.find(peer);
	return i == peers.end() || i->second.metadataCurrent(requestRevision);
}

QMap<int, QByteArray> NewsAdPlacements(
		const std::vector<NewsPost> &posts,
		const std::vector<QByteArray> &ads,
		std::optional<int> first,
		std::optional<int> between,
		const QMap<QByteArray, NewsAdAnchor> &shown) {
	auto rows = std::vector<int>();
	auto indices = base::flat_map<FullMsgId, int>();
	for (auto i = 0; i != int(posts.size()); ++i) {
		if (posts[i].messages.empty()) {
			continue;
		}
		for (const auto id : posts[i].messages) {
			indices.emplace(id, int(rows.size()));
		}
		rows.push_back(i);
	}
	auto placed = QMap<int, QByteArray>();
	auto pinned = base::flat_set<int>();
	auto used = base::flat_set<QByteArray>();
	for (const auto fallback : { false, true }) {
		for (auto i = shown.begin(); i != shown.end(); ++i) {
			used.emplace(i.key());
			if (fallback && indices.contains(i->post)) {
				continue;
			}
			const auto found = indices.find(fallback ? i->previous : i->post);
			if (found != indices.end() && pinned.emplace(found->second).second) {
				placed.insert(rows[found->second], i.key());
			}
		}
	}
	const auto step = std::max(1, between.value_or(1));
	auto slot = int64(std::max(1, first.value_or(step))) - 1;
	auto next = ads.begin();
	while ((first || between) && slot < int64(rows.size())) {
		const auto clear = between
			? std::ranges::none_of(pinned, [&](int n) { return std::abs(n - slot) < step; })
			: pinned.empty();
		if (clear) {
			while (next != ads.end() && (next->isEmpty() || used.contains(*next))) {
				++next;
			}
			if (next == ads.end()) {
				break;
			}
			placed.insert(rows[slot], *next);
			used.emplace(*next++);
		}
		if (!between) {
			break;
		}
		slot += step;
	}
	return placed;
}

bool NewsPostVisible(int y, int height, int top, int bottom) {
	if (height <= 0 || bottom <= top) {
		return false;
	}
	const auto visible = std::min(int64(y) + height, int64(bottom)) - std::max(y, top);
	return visible * 2 >= std::min(int64(height), int64(bottom) - top);
}

bool NewsFeedPageExhausted(
		bool terminalPage,
		bool searchPage,
		bool progressed) {
	return terminalPage && (searchPage || !progressed);
}

bool RemoveNewsMessage(
		std::vector<NewsPost> &posts,
		FullMsgId id,
		const Fn<MessagePosition(FullMsgId)> &resolve) {
	const auto found = std::ranges::find_if(posts, [&](const NewsPost &post) {
		return std::ranges::find(post.messages, id) != end(post.messages);
	});
	if (found == end(posts)) {
		return false;
	}
	std::erase(found->messages, id);
	found->position = found->oldest = {};
	std::erase_if(found->messages, [&](FullMsgId part) {
		const auto position = resolve(part);
		if (!position) {
			return true;
		}
		found->position = std::max(found->position, position);
		if (!found->oldest || position < found->oldest) {
			found->oldest = position;
		}
		return false;
	});
	if (found->messages.empty()) {
		posts.erase(found);
	}
	return true;
}

bool MergeNewsPosts(
		std::vector<NewsPost> &posts,
		std::vector<NewsPost> incoming) {
	auto added = false;
	auto seen = base::flat_set<FullMsgId>();
	auto albums = base::flat_map<std::pair<PeerId, uint64>, size_t>();
	auto hasInterests = false;
	for (auto i = size_t(0); i != posts.size(); ++i) {
		const auto &post = posts[i];
		for (const auto id : post.messages) {
			seen.emplace(id);
		}
		if (post.group) {
			albums.emplace(std::pair(post.position.fullId.peer, post.group), i);
		}
		hasInterests |= post.interests;
	}
	for (auto &post : incoming) {
		if (post.interests) {
			if (!std::exchange(hasInterests, true)) {
				posts.push_back(std::move(post));
			}
			continue;
		}
		std::erase_if(post.messages, [&](FullMsgId id) {
			return !seen.emplace(id).second;
		});
		if (post.messages.empty()) {
			continue;
		}
		added = true;
		if (post.group) {
			const auto [i, inserted] = albums.emplace(
				std::pair(post.position.fullId.peer, post.group), posts.size());
			if (!inserted) {
				auto &album = posts[i->second];
				album.messages.insert(end(album.messages),
					begin(post.messages), end(post.messages));
				std::sort(begin(album.messages), end(album.messages));
				album.position = std::max(album.position, post.position);
				album.oldest = std::min(album.oldest, post.oldest);
				continue;
			}
		}
		std::sort(begin(post.messages), end(post.messages));
		posts.push_back(std::move(post));
	}
	return added;
}

bool NewsPostsMergeWouldAdd(
		std::vector<NewsPost> existing,
		std::vector<NewsPost> incoming) {
	return MergeNewsPosts(existing, std::move(incoming));
}

std::size_t RemoveCachedNewsPosts(std::vector<NewsPost> &posts) {
	return std::erase_if(posts, [](const NewsPost &post) {
		return post.cached;
	});
}

bool NewsFeedCursorProgressed(
		const std::optional<MessagePosition> &queried,
		const MessagePosition &response,
		bool newer) {
	if (!response) {
		return false;
	} else if (!queried) {
		return true;
	}
	return newer ? response > *queried : response < *queried;
}

std::optional<MessagePosition> NewsFeedOldestPosition(
		const std::vector<NewsPost> &posts) {
	auto result = std::optional<MessagePosition>();
	for (const auto &post : posts) {
		if (post.oldest && (!result || post.oldest < *result)) {
			result = post.oldest;
		}
	}
	return result;
}

bool NewsCachedMessageRefreshAllowed(
		bool existingEdited,
		TimeId existingEditDate,
		TimeId incomingEditDate) {
	return !existingEdited
		|| (incomingEditDate && incomingEditDate >= existingEditDate);
}

} // namespace Data
