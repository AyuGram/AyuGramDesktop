/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_star_gift_ribbon.h"

namespace Data {

StarGiftRibbon StarGiftCatalogRibbon(
		const StarGiftRibbonData &gift,
		int now) {
	if (gift.limitedCount && !gift.limitedLeft) {
		return StarGiftRibbon::SoldOut;
	} else if (gift.auction) {
		return (gift.auctionStartDate > now)
			? StarGiftRibbon::AuctionSoon
			: StarGiftRibbon::Auction;
	} else if (gift.isNew) {
		return StarGiftRibbon::New;
	} else if (gift.requirePremium) {
		return StarGiftRibbon::Premium;
	} else if (gift.limitedCount) {
		return StarGiftRibbon::Limited;
	}
	return StarGiftRibbon::None;
}

} // namespace Data
