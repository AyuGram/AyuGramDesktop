// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026

#include "ayu/features/filters/filters_controller.h"

#include "ayu/features/filters/filters_cache_controller.h"
#include "ayu/features/filters/filters_utils.h"
#include "ayu/utils/telegram_helpers.h"
#include "ayu/ayu_settings.h"
#include "data/data_peer.h"
#include "data/data_peer_id.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "unicode/regex.h"

#include <memory>
#include <unordered_set>

namespace FiltersController {

std::unordered_set<long long> showingFilteredMessages;

bool filterBlocked(const not_null<HistoryItem*> item) {
	if (item->from() != item->history()->peer) {
		if (isBlocked(item)) {
			return true;
		}
	}
	if (const auto bot = item->viaBot()) {
		if (isBlocked(bot)) {
			return true;
		}
	}
	return false;
}

std::optional<bool> isFiltered(
		const QString &str,
		long long dialogId,
		const std::shared_ptr<const FiltersCacheController::Cache> &cache) {
	if (str.isEmpty()) {
		return std::nullopt;
	}

	const auto icuStr = icu::UnicodeString(
		reinterpret_cast<const UChar*>(str.constData()),
		str.length());

	const auto matches = [&](const ReversiblePattern &pattern) {
		auto status = U_ZERO_ERROR;
		const auto matcher = std::unique_ptr<icu::RegexMatcher>(
			pattern.pattern->matcher(icuStr, status));
		if (U_FAILURE(status) || !matcher) {
			LOG(("FILTER FAILED: %1").arg(u_errorName(status)));
			return false;
		}
		const auto match = bool(matcher->find());
		return (match != pattern.reversed);
	};

	const auto i = cache->patternsByDialogId.find(dialogId);
	if (i != cache->patternsByDialogId.end()) {
		for (const auto &pattern : i->second) {
			if (matches(pattern)) {
				return true;
			}
		}
	}

	const auto exclusions = cache->exclusionsByDialogId.find(dialogId);
	const auto hasExclusions = (exclusions != cache->exclusionsByDialogId.end());
	for (const auto &pattern : cache->sharedPatterns) {
		if (hasExclusions && exclusions->second.contains(pattern)) {
			continue;
		}
		if (matches(pattern.pattern)) {
			return true;
		}
	}
	return false;
}

bool isEnabled(not_null<PeerData*> peer) {
	const auto &settings = AyuSettings::getInstance();
	return settings.filtersEnabled()
		&& (settings.filtersEnabledInChats() || peer->isBroadcast());
}

static bool isShadowBanned(PeerData *peer) {
	return peer
		&& (peer->isUser() || peer->isBroadcast())
		&& AyuSettings::getInstance().isShadowBanned(getDialogIdFromPeer(peer));
}

bool isShadowBannedSender(not_null<HistoryItem*> item) {
	const auto peer = item->history()->peer;
	const auto &settings = AyuSettings::getInstance();
	return settings.filtersEnabled()
		&& !settings.shadowBanIds().empty()
		&& !showingFilteredMessages.contains(peer->id.value)
		&& item->from() != peer
		&& isShadowBanned(item->from());
}

bool isBlocked(const not_null<HistoryItem*> item) {
	const auto &settings = AyuSettings::getInstance();

	auto shadowBanMatched = false;
	const auto blocked = [&]() -> bool
	{
		if (isShadowBanned(item->from())
			&& item->from()->id != item->history()->peer->id) {
			shadowBanMatched = true;
			return true;
		}

		if (const auto user = item->from()->asUser()) {
			if (user->isBlocked()) {
				// don't hide messages if it's a dialog with blocked user
				return user->id != item->history()->peer->id;
			}
		}

		if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
			if (const auto originalSender = forwarded->originalSender) {
				const auto originalShadowBanned = isShadowBanned(originalSender);
				const auto originalUser = originalSender->asUser();
				if (originalShadowBanned
					|| (originalUser && originalUser->isBlocked())) {
					shadowBanMatched = originalShadowBanned;
					return true;
				}
			}
		}
		return false;
	}();

	return settings.filtersEnabled()
		&& (shadowBanMatched || settings.hideFromBlocked())
		&& blocked;
}

bool isBlocked(const not_null<PeerData*> peer) {
	const auto &settings = AyuSettings::getInstance();
	const auto user = peer->asUser();
	return settings.filtersEnabled()
		&& ((user && user->isBlocked() && settings.hideFromBlocked())
			|| ((user || peer->isBroadcast())
				&& settings.isShadowBanned(getDialogIdFromPeer(peer))));
}

bool filtered(const not_null<HistoryItem*> item) {
	if (showingFilteredMessages.contains(item->history()->peer->id.value)) {
		return false;
	}

	const auto &settings = AyuSettings::getInstance();
	if (!settings.filtersEnabled()) {
		return false;
	}

	if (item->out()) {
		return false;
	}

	if (filterBlocked(item)) {
		FiltersCacheController::putHiddenBlockedMessage(item);
		return true;
	}

	if (!isEnabled(item->history()->peer)) {
		return false;
	}

	const auto cached = FiltersCacheController::isFiltered(item);
	if (cached) {
		return *cached;
	}
	const auto group = item->history()->owner().groups().find(item);
	const auto cache = FiltersCacheController::snapshot();
	const auto res = isFiltered(
		FilterUtils::ExtractAllText(item, group),
		getDialogIdFromPeer(item->history()->peer),
		cache);

	// sometimes item has empty text.
	// so we cache result only if
	// processed item is filterable
	if (res) {
		FiltersCacheController::putFiltered(item, group, *res, cache);
		return *res;
	}
	return false;
}

std::optional<bool> filteredMessagesShown(not_null<PeerData*> peer) {
	if (!showingFilteredMessages.contains(peer->id.value)
		&& !FiltersCacheController::hasFilteredMessages(peer)) {
		return std::nullopt;
	}
	return showingFilteredMessages.contains(peer->id.value);
}

void toggleFilteredMessagesShown(not_null<PeerData*> peer) {
	if (showingFilteredMessages.contains(peer->id.value)) {
		showingFilteredMessages.erase(peer->id.value);
	} else {
		showingFilteredMessages.insert(peer->id.value);
	}
	FiltersCacheController::fireUpdate();
}

void invalidate(not_null<HistoryItem*> item) {
	const auto &settings = AyuSettings::getInstance();
	if (!settings.filtersEnabled()) {
		return;
	}

	FiltersCacheController::invalidate(item);
}

} // namespace FiltersController
