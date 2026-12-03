/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "data/data_gift_resale_request.h"

namespace Data {
namespace {

constexpr auto kResaleGiftsPerPage = 50;

[[nodiscard]] MTPStarGiftAttributeId AttributeToTL(GiftAttributeId id) {
	switch (id.type) {
	case GiftAttributeIdType::Backdrop:
		return MTP_starGiftAttributeIdBackdrop(
			MTP_int(int32(uint32(id.value))));
	case GiftAttributeIdType::Model:
		return MTP_starGiftAttributeIdModel(MTP_long(id.value));
	case GiftAttributeIdType::Pattern:
		return MTP_starGiftAttributeIdPattern(MTP_long(id.value));
	}
	Unexpected("Invalid attribute id type");
}

template <typename Flag>
[[nodiscard]] base::flags<Flag> FilterFlags(
		const ResaleGiftsFilter &filter,
		bool hasAttributes) {
	return Flag::f_attributes_hash
		| (filter.sort == ResaleGiftsSort::Price ? Flag::f_sort_by_price : Flag())
		| (filter.sort == ResaleGiftsSort::Number ? Flag::f_sort_by_num : Flag())
		| (filter.starsOnly ? Flag::f_stars_only : Flag())
		| (filter.tonOnly ? Flag::f_ton_only : Flag())
		| (hasAttributes ? Flag::f_attributes : Flag());
}

} // namespace

ResaleGiftsRequest MakeResaleGiftsRequest(
		uint64 giftId,
		const ResaleGiftsFilter &filter,
		const QString &offset) {
	const auto query = filter.query.trimmed();
	const auto several = !filter.forCraft && filter.collections.size() > 1;
	auto attributes = QVector<MTPStarGiftAttributeId>();
	for (const auto &id : filter.attributes) {
		if (!several || id.type != GiftAttributeIdType::Model) {
			attributes.push_back(AttributeToTL(id));
		}
	}
	const auto first = (filter.forCraft || filter.collections.empty())
		? giftId
		: filter.collections.front();
	if (!filter.forCraft && (several || !query.isEmpty())) {
		using Flag = MTPpayments_GetResaleStarGiftsMerged::Flag;
		auto ids = QVector<MTPlong>();
		if (filter.collections.empty()) {
			ids.push_back(MTP_long(first));
		} else {
			for (const auto id : filter.collections) {
				ids.push_back(MTP_long(id));
			}
		}
		return MTPpayments_GetResaleStarGiftsMerged(
			MTP_flags(FilterFlags<Flag>(filter, !attributes.isEmpty())
				| (query.isEmpty() ? Flag() : Flag::f_query)),
			MTP_long(filter.attributesHash),
			MTP_vector<MTPlong>(ids),
			MTP_vector<MTPStarGiftAttributeId>(attributes),
			MTP_string(query),
			MTP_string(offset),
			MTP_int(kResaleGiftsPerPage));
	}
	using Flag = MTPpayments_GetResaleStarGifts::Flag;
	return MTPpayments_GetResaleStarGifts(
		MTP_flags(FilterFlags<Flag>(filter, !attributes.isEmpty())
			| (filter.forCraft ? Flag::f_for_craft : Flag())
			| (filter.fragmentOnly && !filter.forCraft
				? Flag::f_fragment_only
				: Flag())),
		MTP_long(filter.attributesHash),
		MTP_long(first),
		MTP_vector<MTPStarGiftAttributeId>(attributes),
		MTP_string(offset),
		MTP_int(kResaleGiftsPerPage));
}

} // namespace Data
