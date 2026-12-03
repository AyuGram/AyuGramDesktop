/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "data/data_gift_resale_filter.h"
#include "scheme.h"

#include <variant>

namespace Data {

using ResaleGiftsRequest = std::variant<
	MTPpayments_GetResaleStarGifts,
	MTPpayments_GetResaleStarGiftsMerged>;

[[nodiscard]] ResaleGiftsRequest MakeResaleGiftsRequest(
	uint64 giftId,
	const ResaleGiftsFilter &filter,
	const QString &offset);

} // namespace Data
