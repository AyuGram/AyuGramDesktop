/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_gift_resale_filter.h"

#include <algorithm>

namespace Data {

std::optional<std::vector<uint64>> ToggleResaleCollection(
		std::vector<uint64> selected,
		uint64 id,
		int limit) {
	const auto i = std::find(begin(selected), end(selected), id);
	if (i != end(selected)) {
		if (selected.size() == 1) {
			return std::nullopt;
		}
		selected.erase(i);
	} else if (limit == 1) {
		selected = { id };
	} else if (int(selected.size()) >= limit) {
		return std::nullopt;
	} else {
		selected.push_back(id);
	}
	return selected;
}

} // namespace Data
