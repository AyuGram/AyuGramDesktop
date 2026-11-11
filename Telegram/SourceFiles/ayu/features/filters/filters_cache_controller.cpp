// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/filters/filters_cache_controller.h"

#include "ayu/data/ayu_database.h"
#include "ayu/features/filters/filters_controller.h"
#include "data/data_groups.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "rpl/event_stream.h"

#include <memory>
#include <mutex>
#include <unordered_set>

namespace FiltersCacheController {

std::mutex rebuildMutex;
std::mutex cacheMutex;
std::mutex filteredMessagesMutex;

rpl::event_stream<> filtersUpdateStream;

void fireUpdate() {
	filtersUpdateStream.fire({});
}

rpl::producer<> updates() {
	return filtersUpdateStream.events();
}

std::shared_ptr<const Cache> cache;

std::unordered_map<long long, std::unordered_map<int64, bool>> filteredMessages;
std::unordered_set<BareId> dialogsWithHiddenBlockedMessages; // purely for show / hide filtered messages

std::shared_ptr<const Cache> buildCache() {
	const auto filters = AyuDatabase::getAllRegexFilters();
	const auto exclusions = AyuDatabase::getAllFiltersExclusions();

	auto shared = std::vector<HashablePattern>();
	auto byDialogId = std::unordered_map<ID, std::vector<ReversiblePattern>>();

	for (const auto &filter : filters) {
		if (!filter.enabled || filter.text.empty()) {
			continue;
		}

		auto flags = int(UREGEX_MULTILINE);
		if (filter.caseInsensitive) {
			flags |= UREGEX_CASE_INSENSITIVE;
		}

		auto status = U_ZERO_ERROR;
		const auto pattern = icu::RegexPattern::compile(
			icu::UnicodeString::fromUTF8(filter.text),
			flags,
			status);
		if (!pattern) {
			continue;
		}

		if (filter.dialogId) {
			byDialogId[*filter.dialogId].push_back({
				std::shared_ptr<icu::RegexPattern>(pattern),
				filter.reversed,
			});
		} else {
			shared.push_back({
				filter.id,
				{
					std::shared_ptr<icu::RegexPattern>(pattern),
					filter.reversed,
				},
			});
		}
	}

	auto exclByDialogId = buildExclusions(exclusions, shared);
	auto result = std::make_shared<Cache>();
	result->sharedPatterns = std::move(shared);
	result->patternsByDialogId = std::move(byDialogId);
	result->exclusionsByDialogId = std::move(exclByDialogId);

	return result;
}

void rebuildCache() {
	const auto rebuildLock = std::lock_guard(rebuildMutex);
	auto next = buildCache();
	{
		const auto cacheLock = std::lock_guard(cacheMutex);
		const auto filteredLock = std::lock_guard(filteredMessagesMutex);
		cache = std::move(next);
		filteredMessages.clear();
		dialogsWithHiddenBlockedMessages.clear();
	}
}

ExclusionsByDialogId buildExclusions(
		const std::vector<RegexFilterGlobalExclusion> &exclusions,
		const std::vector<HashablePattern> &shared) {
	auto exclusionsByDialogId = ExclusionsByDialogId();

	for (const auto &exclusion : exclusions) {
		auto &exclusionSet = exclusionsByDialogId[exclusion.dialogId];

		for (const auto &filter : shared) {
			if (filter.id == exclusion.filterId) {
				exclusionSet.insert(filter);
				break;
			}
		}
	}
	return exclusionsByDialogId;
}

std::shared_ptr<const Cache> snapshot() {
	{
		const auto lock = std::lock_guard(cacheMutex);
		if (cache) {
			return cache;
		}
	}

	const auto rebuildLock = std::lock_guard(rebuildMutex);
	{
		const auto lock = std::lock_guard(cacheMutex);
		if (cache) {
			return cache;
		}
	}

	auto next = buildCache();
	const auto lock = std::lock_guard(cacheMutex);
	if (!cache) {
		cache = std::move(next);
	}
	return cache;
}

std::optional<bool> isFiltered(not_null<HistoryItem*> item) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	const auto dialogIt = filteredMessages.find(item->history()->peer->id.value);

	if (dialogIt == filteredMessages.end()) {
		return std::nullopt;
	}

	const auto it = dialogIt->second.find(item->id.bare);
	if (it == dialogIt->second.end()) {
		return std::nullopt;
	}

	return it->second;
}

bool hasFilteredMessages(not_null<PeerData*> peer) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	if (dialogsWithHiddenBlockedMessages.contains(peer->id.value)) {
		return true;
	}
	const auto dialogIt = filteredMessages.find(peer->id.value);
	if (dialogIt == filteredMessages.end()) {
		return false;
	}
	for (const auto &entry : dialogIt->second) {
		if (entry.second) {
			return true;
		}
	}
	return false;
}

void putHiddenBlockedMessage(not_null<HistoryItem*> item) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	dialogsWithHiddenBlockedMessages.insert(item->history()->peer->id.value);
}

void putFiltered(
		not_null<HistoryItem*> item,
		const Data::Group *group,
		bool res,
		const std::shared_ptr<const Cache> &matchedCache) {
	const auto cacheLock = std::lock_guard(cacheMutex);
	if (cache != matchedCache) {
		return;
	}

	const auto filteredLock = std::lock_guard(filteredMessagesMutex);
	auto &dialog = filteredMessages[item->history()->peer->id.value];
	dialog[item->id.bare] = res;
	if (group && res) {
		for (const auto &groupItem : group->items) {
			dialog[groupItem->id.bare] = true;
		}
	}
}

void invalidateSingle(not_null<HistoryItem*> item) {
	const auto dialogIt = filteredMessages.find(item->history()->peer->id.value);

	if (dialogIt == filteredMessages.end()) {
		return;
	}

	const auto it = dialogIt->second.find(item->id.bare);
	if (it == dialogIt->second.end()) {
		return;
	}

	dialogIt->second.erase(it);
}

void invalidate(not_null<HistoryItem*> item) {
	const auto lock = std::lock_guard(filteredMessagesMutex);
	if (const auto group = item->history()->owner().groups().find(item)) {
		for (const auto &groupItem : group->items) {
			invalidateSingle(groupItem);
		}
	} else {
		invalidateSingle(item);
	}
}

} // namespace FiltersCacheController
