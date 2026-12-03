/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Data {

// Plain catalog tile inputs, mirroring the Android GiftSheet ribbon
// priority for a star gift that is not a resale, minted or profile entry.
struct StarGiftRibbonData {
	int limitedCount = 0;
	int limitedLeft = 0;
	int auctionStartDate = 0;
	bool auction = false;
	bool isNew = false;
	bool requirePremium = false;
};

enum class StarGiftRibbon {
	None,
	SoldOut,
	Auction,
	AuctionSoon,
	New,
	Premium,
	Limited,
};

[[nodiscard]] StarGiftRibbon StarGiftCatalogRibbon(
	const StarGiftRibbonData &gift,
	int now);

} // namespace Data
