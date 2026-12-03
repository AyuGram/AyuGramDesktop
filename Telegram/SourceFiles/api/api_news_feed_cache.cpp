/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_news_feed_cache.h"

#include "base/flat_map.h"
#include "base/flat_set.h"
#include "data/data_peer_id.h"

#include <algorithm>

namespace Api {
namespace {

constexpr auto kMagic = quint32(0x4E464331); // 'NFC1'
constexpr auto kKindAdded = quint8(1);
constexpr auto kKindForYou = quint8(2);
constexpr auto kEntrySingle = quint8(0);
constexpr auto kEntryGroup = quint8(1);
constexpr auto kEntryInterests = quint8(2);

struct Writer {
	QByteArray out;
	void u8(quint8 value) {
		out.append(char(value));
	}
	void u32(quint32 value) {
		for (const auto shift : { 24, 16, 8, 0 }) {
			out.append(char((value >> shift) & 0xFF));
		}
	}
	void u64(quint64 value) {
		u32(quint32(value >> 32));
		u32(quint32(value & 0xFFFFFFFF));
	}
	[[nodiscard]] bool bytes(const QByteArray &data) {
		if (data.isEmpty() || out.size() + 4 + data.size() > kNewsFeedCacheMaxBytes) {
			return false;
		}
		u32(quint32(data.size()));
		out.append(data);
		return true;
	}
};

struct Reader {
	const uchar *data = nullptr;
	const uchar *end = nullptr;

	[[nodiscard]] bool valid() const {
		return data != nullptr;
	}
	[[nodiscard]] qint64 remaining() const {
		return valid() ? (end - data) : 0;
	}
	[[nodiscard]] bool u8(quint8 &value) {
		if (remaining() < 1) {
			data = nullptr;
			return false;
		}
		value = quint8(*data++);
		return true;
	}
	[[nodiscard]] bool u32(quint32 &value) {
		if (remaining() < 4) {
			data = nullptr;
			return false;
		}
		value = (quint32(data[0]) << 24) | (quint32(data[1]) << 16)
			| (quint32(data[2]) << 8) | quint32(data[3]);
		data += 4;
		return true;
	}
	[[nodiscard]] bool u64(quint64 &value) {
		auto hi = quint32(), lo = quint32();
		if (!u32(hi) || !u32(lo)) {
			return false;
		}
		value = (quint64(hi) << 32) | quint64(lo);
		return true;
	}
	[[nodiscard]] bool bytes(QByteArray &result, qint64 maxSize) {
		auto size = quint32();
		if (!u32(size) || size > maxSize || size > remaining()) {
			data = nullptr;
			return false;
		}
		result = QByteArray(
			reinterpret_cast<const char*>(data),
			int(size));
		data += size;
		return true;
	}
};

template <typename Boxed>
[[nodiscard]] QByteArray SerializeBoxed(const Boxed &value) {
	if (tl::count_length(value) > kNewsFeedCacheMaxEntryBytes) {
		return {};
	}
	auto buffer = mtpBuffer();
	value.write(buffer);
	return QByteArray(
		reinterpret_cast<const char*>(buffer.constData()),
		int(buffer.size() * sizeof(mtpPrime)));
}

template <typename Boxed>
[[nodiscard]] std::optional<Boxed> ReadBoxed(const QByteArray &bytes) {
	if (bytes.isEmpty()
		|| bytes.size() > int(kNewsFeedCacheMaxEntryBytes)
		|| (bytes.size() % sizeof(mtpPrime))) {
		return std::nullopt;
	}
	auto buffer = mtpBuffer();
	buffer.resize(bytes.size() / sizeof(mtpPrime));
	memcpy(buffer.data(), bytes.constData(), bytes.size());
	auto result = Boxed();
	auto from = buffer.constData();
	const auto end = from + buffer.size();
	if (!result.read(from, end) || from != end) {
		return std::nullopt;
	}
	return result;
}

[[nodiscard]] bool HasSensitiveMedia(const MTPDmessage &data) {
	const auto media = data.vmedia();
	if (!media) {
		return false;
	}
	const auto type = media->type();
	if (type == mtpc_messageMediaInvoice
		|| type == mtpc_messageMediaPaidMedia) {
		return true;
	}
	if (type == mtpc_messageMediaPhoto) {
		const auto &photo = media->c_messageMediaPhoto();
		return photo.is_spoiler() || bool(photo.vttl_seconds());
	}
	if (type == mtpc_messageMediaDocument) {
		const auto &document = media->c_messageMediaDocument();
		return document.is_spoiler() || bool(document.vttl_seconds());
	}
	return false;
}

[[nodiscard]] qint64 MessageChannelId(const MTPMessage &message) {
	if (message.type() != mtpc_message) {
		return 0;
	}
	const auto &data = message.c_message();
	const auto &peer = data.vpeer_id();
	return (peer.type() == mtpc_peerChannel)
		? peer.c_peerChannel().vchannel_id().v
		: 0;
}

[[nodiscard]] qint64 ChatChannelId(const MTPChat &chat) {
	return (chat.type() == mtpc_channel) ? chat.c_channel().vid().v : 0;
}

void CollectUserIds(const MTPMessage &message, base::flat_set<qint64> &ids) {
	if (message.type() != mtpc_message) {
		return;
	}
	const auto &data = message.c_message();
	if (const auto from = data.vfrom_id()) {
		if (from->type() == mtpc_peerUser) {
			ids.emplace(from->c_peerUser().vuser_id().v);
		}
	}
	if (const auto bot = data.vvia_bot_id()) {
		ids.emplace(bot->v);
	}
	if (const auto bot = data.vvia_business_bot_id()) {
		ids.emplace(bot->v);
	}
	if (const auto entities = data.ventities()) {
		for (const auto &entity : entities->v) {
			if (entity.type() == mtpc_messageEntityMentionName) {
				ids.emplace(entity.c_messageEntityMentionName().vuser_id().v);
			}
		}
	}
}

[[nodiscard]] qint64 UserIdOf(const MTPUser &user) {
	if (user.type() == mtpc_user) {
		return user.c_user().vid().v;
	} else if (user.type() == mtpc_userEmpty) {
		return user.c_userEmpty().vid().v;
	}
	return 0;
}

struct CacheData {
	struct Entry {
		bool interests = false;
		std::vector<MTPMessage> messages;
	};
	std::vector<Entry> entries;
	std::vector<MTPChat> chats;
	std::vector<MTPUser> users;
	Data::MessagePosition readMax;
	std::optional<qint64> recommendationId;
};

// Keeps only entries that the privacy contract allows to persist:
// public accessible broadcast channels, plain non-expiring posts, and
// exactly the peer metadata those posts reference.
[[nodiscard]] CacheData FilterCacheData(
		std::vector<CacheData::Entry> entries,
		const MTPVector<MTPChat> &chats,
		const MTPVector<MTPUser> &users) {
	auto result = CacheData();
	auto channels = base::flat_map<qint64, MTPChat>();
	for (const auto &chat : chats.v) {
		if (channels.size() == kNewsFeedCacheMaxPeers) {
			break;
		}
		if (IsCacheableNewsChannel(chat)) {
			channels.emplace(ChatChannelId(chat), chat);
		}
	}
	auto userIds = base::flat_set<qint64>();
	auto neededChannels = base::flat_set<qint64>();
	for (auto &entry : entries) {
		if (result.entries.size() == kNewsFeedCacheMaxEntries) {
			break;
		}
		if (entry.messages.size() > kNewsFeedCacheMaxGroup) {
			continue;
		}
		if (entry.interests) {
			result.entries.push_back(std::move(entry));
			continue;
		}
		const auto eligible = std::ranges::all_of(
			entry.messages,
			[&](const MTPMessage &message) {
				const auto channel = MessageChannelId(message);
				return IsCacheableNewsMessage(message)
					&& channels.contains(channel);
			});
		if (!eligible || entry.messages.empty()) {
			continue;
		}
		for (const auto &message : entry.messages) {
			neededChannels.emplace(MessageChannelId(message));
			CollectUserIds(message, userIds);
		}
		result.entries.push_back(std::move(entry));
	}
	auto hasPosts = false;
	for (const auto &entry : result.entries) {
		hasPosts |= !entry.messages.empty();
	}
	if (!hasPosts) {
		return {};
	}
	for (const auto id : neededChannels) {
		if (result.chats.size() >= kNewsFeedCacheMaxPeers) {
			break;
		}
		result.chats.push_back(channels[id]);
	}
	for (const auto &user : users.v) {
		if (result.users.size() >= kNewsFeedCacheMaxPeers) {
			break;
		}
		if (const auto id = UserIdOf(user); id && userIds.contains(id)) {
			result.users.push_back(user);
		}
	}
	return result;
}

[[nodiscard]] bool WriteEntries(Writer &writer, const CacheData &data) {
	writer.u32(quint32(data.entries.size()));
	for (const auto &entry : data.entries) {
		if (entry.interests) {
			writer.u8(kEntryInterests);
			writer.u32(0);
			continue;
		}
		writer.u8(entry.messages.size() > 1 ? kEntryGroup : kEntrySingle);
		writer.u32(quint32(entry.messages.size()));
		for (const auto &message : entry.messages) {
			const auto bytes = SerializeBoxed(message);
			if (!writer.bytes(bytes)) {
				return false;
			}
		}
	}
	return true;
}

[[nodiscard]] QByteArray SerializeCacheData(
		CacheData data,
		quint8 kind,
		uint64 ownerId) {
	if (data.entries.empty()) {
		return QByteArray();
	}
	auto writer = Writer();
	writer.u32(kMagic);
	writer.u32(kNewsFeedCacheVersion);
	writer.u8(kind);
	writer.u64(ownerId);
	if (!WriteEntries(writer, data)) {
		return QByteArray();
	}
	writer.u32(quint32(data.chats.size()));
	for (const auto &chat : data.chats) {
		const auto bytes = SerializeBoxed(chat);
		if (!writer.bytes(bytes)) {
			return QByteArray();
		}
	}
	writer.u32(quint32(data.users.size()));
	for (const auto &user : data.users) {
		const auto bytes = SerializeBoxed(user);
		if (!writer.bytes(bytes)) {
			return QByteArray();
		}
	}
	if (kind == kKindAdded) {
		const auto valid = bool(data.readMax);
		writer.u8(valid ? 1 : 0);
		if (valid) {
			writer.u64(data.readMax.fullId.peer.value);
			writer.u32(quint32(data.readMax.fullId.msg.bare));
			writer.u32(quint32(data.readMax.date));
		}
	} else {
		writer.u8(data.recommendationId ? 1 : 0);
		if (data.recommendationId) {
			writer.u64(quint64(*data.recommendationId));
		}
	}
	return (writer.out.size() <= int(kNewsFeedCacheMaxBytes))
		? writer.out
		: QByteArray();
}

// Parses the bounded container structurally, then re-checks every entry
// against the same eligibility rules before it may be rendered, so a
// cache written by an unsafe version can never reach the session.
[[nodiscard]] std::optional<CacheData> ReadCacheData(
		const QByteArray &input,
		quint8 kind,
		uint64 ownerId) {
	if (input.isEmpty() || input.size() > int(kNewsFeedCacheMaxBytes)) {
		return std::nullopt;
	}
	auto reader = Reader{
		reinterpret_cast<const uchar*>(input.constData()),
		reinterpret_cast<const uchar*>(input.constData()) + input.size(),
	};
	auto magic = quint32();
	auto version = quint32();
	auto storedKind = quint8();
	auto storedOwner = quint64();
	if (!reader.u32(magic) || !reader.u32(version) || !reader.u8(storedKind)
		|| !reader.u64(storedOwner) || magic != kMagic
		|| version != kNewsFeedCacheVersion || storedKind != kind
		|| storedOwner != ownerId || !ownerId) {
		return std::nullopt;
	}
	auto result = CacheData();
	auto entryCount = quint32();
	if (!reader.u32(entryCount) || entryCount > kNewsFeedCacheMaxEntries) {
		return std::nullopt;
	}
	for (auto i = quint32(); i != entryCount; ++i) {
		auto type = quint8();
		auto count = quint32();
		if (!reader.u8(type) || !reader.u32(count)) {
			return std::nullopt;
		}
		auto entry = CacheData::Entry();
		if (type == kEntryInterests) {
			if (count != 0 || kind != kKindForYou) {
				return std::nullopt;
			}
			entry.interests = true;
			result.entries.push_back(std::move(entry));
			continue;
		}
		const auto limit = (type == kEntrySingle) ? 1u : kNewsFeedCacheMaxGroup;
		if ((type != kEntrySingle && type != kEntryGroup)
			|| !count || count > limit) {
			return std::nullopt;
		}
		for (auto j = quint32(); j != count; ++j) {
			auto bytes = QByteArray();
			if (!reader.bytes(bytes, kNewsFeedCacheMaxEntryBytes)) {
				return std::nullopt;
			}
			const auto message = ReadBoxed<MTPMessage>(bytes);
			if (!message) {
				return std::nullopt;
			}
			entry.messages.push_back(*message);
		}
		result.entries.push_back(std::move(entry));
	}
	auto chatCount = quint32();
	if (!reader.u32(chatCount) || chatCount > kNewsFeedCacheMaxPeers) {
		return std::nullopt;
	}
	for (auto i = quint32(); i != chatCount; ++i) {
		auto bytes = QByteArray();
		if (!reader.bytes(bytes, kNewsFeedCacheMaxEntryBytes)) {
			return std::nullopt;
		}
		const auto chat = ReadBoxed<MTPChat>(bytes);
		if (!chat) {
			return std::nullopt;
		}
		result.chats.push_back(*chat);
	}
	auto userCount = quint32();
	if (!reader.u32(userCount) || userCount > kNewsFeedCacheMaxPeers) {
		return std::nullopt;
	}
	for (auto i = quint32(); i != userCount; ++i) {
		auto bytes = QByteArray();
		if (!reader.bytes(bytes, kNewsFeedCacheMaxEntryBytes)) {
			return std::nullopt;
		}
		const auto user = ReadBoxed<MTPUser>(bytes);
		if (!user) {
			return std::nullopt;
		}
		result.users.push_back(*user);
	}
	if (kind == kKindAdded) {
		auto present = quint8();
		if (!reader.u8(present) || present > 1) {
			return std::nullopt;
		}
		if (present) {
			auto peer = quint64();
			auto msg = quint32();
			auto date = quint32();
			if (!reader.u64(peer) || !reader.u32(msg) || !reader.u32(date)) {
				return std::nullopt;
			}
			result.readMax = Data::MessagePosition{
				{ PeerId(peer), MsgId(msg) },
				int(date),
			};
		}
	} else {
		auto present = quint8();
		if (!reader.u8(present) || present > 1) {
			return std::nullopt;
		}
		if (present) {
			auto id = quint64();
			if (!reader.u64(id)) {
				return std::nullopt;
			}
			result.recommendationId = qint64(id);
		}
	}
	if (reader.remaining() != 0) {
		return std::nullopt;
	}
	if (result.readMax
		&& (!peerIsChannel(result.readMax.fullId.peer)
			|| !IsServerMsgId(result.readMax.fullId.msg)
			|| result.readMax.date <= 0)) {
		result.readMax = {};
	}

	// Re-filter: entries that fail eligibility or reference a missing
	// or ineligible channel never reach rendering.
	auto channels = base::flat_map<qint64, MTPChat>();
	for (const auto &chat : result.chats) {
		if (IsCacheableNewsChannel(chat)) {
			channels.emplace(ChatChannelId(chat), chat);
		}
	}
	auto entries = std::vector<CacheData::Entry>();
	for (auto &entry : result.entries) {
		if (entry.interests) {
			entries.push_back(std::move(entry));
			continue;
		}
		const auto eligible = !entry.messages.empty() && std::ranges::all_of(
			entry.messages,
			[&](const MTPMessage &message) {
				const auto channel = MessageChannelId(message);
				return IsCacheableNewsMessage(message)
					&& channels.contains(channel);
			});
		if (eligible) {
			entries.push_back(std::move(entry));
		}
	}
	result.entries = std::move(entries);
	auto referenced = base::flat_set<qint64>();
	auto authors = base::flat_set<qint64>();
	for (const auto &entry : result.entries) {
		for (const auto &message : entry.messages) {
			referenced.emplace(MessageChannelId(message));
			CollectUserIds(message, authors);
		}
	}
	std::erase_if(result.chats, [&](const MTPChat &chat) {
		return !referenced.contains(ChatChannelId(chat));
	});
	std::erase_if(result.users, [&](const MTPUser &user) {
		return !authors.contains(UserIdOf(user));
	});
	if (result.entries.empty()
		|| std::ranges::none_of(result.entries, [](const CacheData::Entry &entry) {
			return !entry.messages.empty();
		})) {
		return std::nullopt;
	}
	return result;
}

[[nodiscard]] QVector<MTPMessage> FlatMessages(const CacheData &data) {
	auto result = QVector<MTPMessage>();
	for (const auto &entry : data.entries) {
		for (const auto &message : entry.messages) {
			result.push_back(message);
		}
	}
	return result;
}

[[nodiscard]] QVector<MTPChat> ChatsVector(const CacheData &data) {
	auto result = QVector<MTPChat>();
	for (const auto &chat : data.chats) {
		result.push_back(chat);
	}
	return result;
}

[[nodiscard]] QVector<MTPUser> UsersVector(const CacheData &data) {
	auto result = QVector<MTPUser>();
	for (const auto &user : data.users) {
		result.push_back(user);
	}
	return result;
}

} // namespace

bool IsCacheableNewsMessage(const MTPMessage &message) {
	if (message.type() != mtpc_message) {
		return false;
	}
	const auto &data = message.c_message();
	using Flag = MTPDmessage::Flag;
	const auto flags = data.vflags().v;
	if ((flags & Flag::f_ttl_period)
		|| (flags & Flag::f_restriction_reason)
		|| (flags & Flag::f_suggested_post)
		|| (flags & Flag::f_fwd_from)
		|| (flags & Flag::f_reply_to)
		|| data.is_ayuNoforwards()
		|| data.is_from_scheduled()
		|| data.is_offline()
		|| data.is_paid_suggested_post_stars()
		|| data.is_paid_suggested_post_ton()) {
		return false;
	}
	if (!IsServerMsgId(MsgId(data.vid().v)) || data.vdate().v <= 0 || !MessageChannelId(message)) {
		return false;
	}
	return !HasSensitiveMedia(data);
}

bool IsCacheableNewsChannel(const MTPChat &chat) {
	if (chat.type() != mtpc_channel) {
		return false;
	}
	const auto &data = chat.c_channel();
	if (!data.is_broadcast() || data.is_megagroup()
		|| data.is_min() || data.is_left()
		|| data.is_ayuNoforwards() || data.is_ayuRestricted()
		|| !data.vid().v) {
		return false;
	}
	const auto username = data.vusername();
	if (!username || username->v.isEmpty()) {
		return false;
	}
	const auto access = data.vaccess_hash();
	return access && access->v != 0;
}

QByteArray SerializeNewsAddedCache(
		const MTPfeed_FeedMessages &page,
		uint64 ownerId) {
	if (!ownerId || page.type() != mtpc_feed_feedMessages) {
		return QByteArray();
	}
	const auto &data = page.c_feed_feedMessages();
	auto entries = std::vector<CacheData::Entry>();
	for (const auto &message : data.vmessages().v) {
		if (entries.size() == kNewsFeedCacheMaxEntries) {
			break;
		}
		auto entry = CacheData::Entry();
		entry.messages.push_back(message);
		entries.push_back(std::move(entry));
	}
	auto filtered = FilterCacheData(
		std::move(entries),
		data.vchats(),
		data.vusers());
	if (const auto position = data.vread_max_position()) {
		const auto &p = position->data();
		filtered.readMax = Data::MessagePosition{
			{ peerFromMTP(p.vpeer()), MsgId(p.vid().v) },
			p.vdate().v,
		};
	}
	return SerializeCacheData(std::move(filtered), kKindAdded, ownerId);
}

std::optional<MTPfeed_FeedMessages> ReadNewsAddedCache(
		const QByteArray &bytes,
		uint64 ownerId) {
	const auto data = ReadCacheData(bytes, kKindAdded, ownerId);
	if (!data) {
		return std::nullopt;
	}
	using Flag = MTPDfeed_feedMessages::Flag;
	const auto position = data->readMax
		? MTP_feedPosition(
			MTP_int(data->readMax.date),
			peerToMTP(data->readMax.fullId.peer),
			MTP_int(data->readMax.fullId.msg.bare))
		: MTPFeedPosition();
	return MTP_feed_feedMessages(
		MTP_flags(data->readMax ? Flag::f_read_max_position : Flag()),
		MTPFeedPosition(),
		MTPFeedPosition(),
		position,
		MTP_vector<MTPMessage>(FlatMessages(*data)),
		MTP_vector<MTPChat>(ChatsVector(*data)),
		MTP_vector<MTPUser>(UsersVector(*data)));
}

NewsCachePeerRemoval RemoveNewsCachePeerFromAdded(
		const QByteArray &bytes,
		uint64 ownerId,
		PeerId peer) {
	const auto page = ReadNewsAddedCache(bytes, ownerId);
	if (!page || !peerIsChannel(peer)) {
		return {};
	}
	const auto channel = qint64(peerToChannel(peer).bare);
	const auto &data = page->c_feed_feedMessages();
	auto messages = QVector<MTPMessage>();
	auto affected = false;
	for (const auto &message : data.vmessages().v) {
		if (MessageChannelId(message) == channel) {
			affected = true;
		} else {
			messages.push_back(message);
		}
	}
	if (!affected) {
		return {};
	}
	const auto readMax = data.vread_max_position();
	const auto filtered = MTP_feed_feedMessages(
		data.vflags(),
		MTPFeedPosition(),
		MTPFeedPosition(),
		readMax ? *readMax : MTPFeedPosition(),
		MTP_vector<MTPMessage>(messages),
		data.vchats(),
		data.vusers());
	return {
		.affected = true,
		.bytes = SerializeNewsAddedCache(filtered, ownerId),
	};
}

QByteArray SerializeNewsForYouCache(
		const MTPfeed_ForYouFeed &page,
		uint64 ownerId) {
	if (!ownerId) {
		return QByteArray();
	}
	const auto &data = page.data();
	auto entries = std::vector<CacheData::Entry>();
	for (const auto &item : data.vitems().v) {
		if (entries.size() == kNewsFeedCacheMaxEntries) {
			break;
		}
		auto entry = CacheData::Entry();
		if (item.type() == mtpc_feedItemInterestCategories) {
			entry.interests = true;
		} else if (item.type() == mtpc_feedItemMessageGroup) {
			const auto &group = item.c_feedItemMessageGroup().vmessages().v;
			if (group.size() > kNewsFeedCacheMaxGroup) {
				continue;
			}
			for (const auto &message : group) {
				entry.messages.push_back(message);
			}
		} else if (item.type() == mtpc_feedItemMessage) {
			entry.messages.push_back(item.c_feedItemMessage().vmessage());
		} else {
			continue;
		}
		entries.push_back(std::move(entry));
	}
	auto filtered = FilterCacheData(
		std::move(entries),
		data.vchats(),
		data.vusers());
	if (const auto id = data.vrecommendation_id()) {
		filtered.recommendationId = id->v;
	}
	return SerializeCacheData(std::move(filtered), kKindForYou, ownerId);
}

std::optional<MTPfeed_ForYouFeed> ReadNewsForYouCache(
		const QByteArray &bytes,
		uint64 ownerId) {
	const auto data = ReadCacheData(bytes, kKindForYou, ownerId);
	if (!data) {
		return std::nullopt;
	}
	auto items = QVector<MTPFeedItem>();
	for (const auto &entry : data->entries) {
		if (entry.interests) {
			items.push_back(MTP_feedItemInterestCategories());
		} else if (entry.messages.size() == 1) {
			items.push_back(MTP_feedItemMessage(entry.messages.front()));
		} else {
			auto messages = QVector<MTPMessage>();
			for (const auto &message : entry.messages) {
				messages.push_back(message);
			}
			items.push_back(MTP_feedItemMessageGroup(
				MTP_vector<MTPMessage>(messages)));
		}
	}
	using Flag = MTPDfeed_forYouFeed::Flag;
	return MTP_feed_forYouFeed(
		MTP_flags(data->recommendationId ? Flag::f_recommendation_id : Flag()),
		MTP_vector<MTPFeedItem>(items),
		MTP_vector<MTPChat>(ChatsVector(*data)),
		MTP_vector<MTPUser>(UsersVector(*data)),
		MTP_long(data->recommendationId.value_or(0)));
}

NewsCachePeerRemoval RemoveNewsCachePeerFromForYou(
		const QByteArray &bytes,
		uint64 ownerId,
		PeerId peer) {
	const auto page = ReadNewsForYouCache(bytes, ownerId);
	if (!page || !peerIsChannel(peer)) {
		return {};
	}
	const auto channel = qint64(peerToChannel(peer).bare);
	const auto &data = page->c_feed_forYouFeed();
	auto items = QVector<MTPFeedItem>();
	auto affected = false;
	for (const auto &item : data.vitems().v) {
		if (item.type() == mtpc_feedItemInterestCategories) {
			items.push_back(item);
			continue;
		}
		auto messages = QVector<MTPMessage>();
		const auto addRetained = [&](const MTPMessage &message) {
			if (MessageChannelId(message) == channel) {
				affected = true;
			} else {
				messages.push_back(message);
			}
		};
		if (item.type() == mtpc_feedItemMessageGroup) {
			for (const auto &message : item.c_feedItemMessageGroup().vmessages().v) {
				addRetained(message);
			}
		} else if (item.type() == mtpc_feedItemMessage) {
			addRetained(item.c_feedItemMessage().vmessage());
		}
		if (messages.empty()) {
			continue;
		} else if (messages.size() == 1) {
			items.push_back(MTP_feedItemMessage(messages.front()));
		} else {
			items.push_back(MTP_feedItemMessageGroup(
				MTP_vector<MTPMessage>(messages)));
		}
	}
	if (!affected) {
		return {};
	}
	const auto recommendation = data.vrecommendation_id();
	const auto filtered = MTP_feed_forYouFeed(
		data.vflags(),
		MTP_vector<MTPFeedItem>(items),
		data.vchats(),
		data.vusers(),
		MTP_long(recommendation ? recommendation->v : 0));
	return {
		.affected = true,
		.bytes = SerializeNewsForYouCache(filtered, ownerId),
	};
}

QByteArray SerializeNewsReadPosition(Data::MessagePosition position) {
	if (!position) {
		return QByteArray();
	}
	auto writer = Writer();
	writer.u32(kNewsFeedCacheVersion);
	writer.u64(position.fullId.peer.value);
	writer.u32(quint32(position.fullId.msg.bare));
	writer.u32(quint32(position.date));
	return writer.out;
}

std::optional<Data::MessagePosition> ReadNewsReadPosition(
		const QByteArray &bytes) {
	constexpr auto kSize = 4 + 8 + 4 + 4;
	if (bytes.size() != kSize) {
		return std::nullopt;
	}
	auto reader = Reader{
		reinterpret_cast<const uchar*>(bytes.constData()),
		reinterpret_cast<const uchar*>(bytes.constData()) + bytes.size(),
	};
	auto version = quint32();
	auto peer = quint64();
	auto msg = quint32();
	auto date = quint32();
	if (!reader.u32(version) || !reader.u64(peer)
		|| !reader.u32(msg) || !reader.u32(date)
		|| reader.remaining() != 0) {
		return std::nullopt;
	}
	if (version != kNewsFeedCacheVersion || !peer || !peerIsChannel(PeerId(peer))
		|| !IsServerMsgId(MsgId(msg)) || !date) {
		return std::nullopt;
	}
	return Data::MessagePosition{ { PeerId(peer), MsgId(msg) }, int(date) };
}

} // namespace Api
