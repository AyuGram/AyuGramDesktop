// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

namespace AyuMapper {

template<typename MTPObject>
[[nodiscard]] MTPObject deserializeObject(std::vector<char> serialized);

template<typename MTPObject>
[[nodiscard]] std::vector<char> serializeObject(MTPObject object);

[[nodiscard]] auto serializeTextWithEntities(not_null<HistoryItem*> item)
-> std::pair<std::string, std::vector<char>>;
[[nodiscard]] MTPVector<MTPMessageEntity> deserializeTextWithEntities(
	std::vector<char> serialized);
[[nodiscard]] int mapItemFlagsToMTPFlags(not_null<HistoryItem*> item);

} // namespace AyuMapper
