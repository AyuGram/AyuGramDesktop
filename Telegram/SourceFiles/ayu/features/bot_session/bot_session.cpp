// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/bot_session/bot_session.h"

#include "api/api_updates.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "core/version.h"
#include "data/data_channel.h"
#include "data/data_histories.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "storage/serialize_peer.h"
#include "storage/storage_account.h"

namespace Ayu {
namespace {

constexpr auto kStateKey = std::string_view("ayu_bot_session");
constexpr auto kStateVersion = qint32(1);
constexpr auto kSaveDelay = 5 * crl::time(1000);
constexpr auto kFirstSyncUpdates = 10'000;
constexpr auto kMaxChats = 500;
constexpr auto kMaxIdsPerChat = 200;
constexpr auto kIdsPerRequest = 100;
constexpr auto kChannelDifferenceLimit = 100;
constexpr auto kMaxHistoryAttempts = 10;
constexpr auto kMaxOffsetId = MsgId(0x3FFFFFFF);

[[nodiscard]] bool IsOutgoing(const MTPMessage &message) {
	return message.match([](const MTPDmessageEmpty &) {
		return false;
	}, [](const auto &data) {
		return data.is_out();
	});
}

[[nodiscard]] QVector<MTPInputMessage> InputMessages(
		const std::vector<MsgId> &ids) {
	auto result = QVector<MTPInputMessage>();
	result.reserve(ids.size());
	for (const auto &id : ids) {
		result.push_back(MTP_inputMessageID(MTP_int(id)));
	}
	return result;
}

[[nodiscard]] MTPPeerNotifySettings EmptyNotifySettings() {
	return MTP_peerNotifySettings(
		MTP_flags(0),
		MTPBool(), // show_previews
		MTPBool(), // silent
		MTPint(), // mute_until
		MTPNotificationSound(), // ios_sound
		MTPNotificationSound(), // android_sound
		MTPNotificationSound(), // other_sound
		MTPBool(), // stories_muted
		MTPBool(), // stories_hide_sender
		MTPNotificationSound(), // stories_ios_sound
		MTPNotificationSound(), // stories_android_sound
		MTPNotificationSound()); // stories_other_sound
}

} // namespace

BotSession::BotSession(not_null<Main::Session*> session)
: _session(session)
, _api(&session->mtp())
, _saveTimer([=] { save(); }) {
}

BotSession::~BotSession() = default;

void BotSession::start() {
	if (_started) {
		return;
	}
	_started = true;
	restore();

	auto &owner = _session->data();
	owner.newItemAdded(
	) | rpl::on_next([=](not_null<HistoryItem*> item) {
		if (item->isRegular()) {
			noteMessage(
				item->history()->peer->id,
				item->id,
				item->out(),
				item->date());
		}
	}, _lifetime);

	owner.itemIdChanged(
	) | rpl::on_next([=](const Data::Session::IdChange &change) {
		if (IsServerMsgId(change.newId.msg)) {
			noteMessage(
				change.newId.peer,
				change.newId.msg,
				true,
				base::unixtime::now());
		}
	}, _lifetime);

	owner.itemsAboutToBeDestroyed(
	) | rpl::on_next([=](
			const std::vector<not_null<HistoryItem*>> &items) {
		for (const auto &item : items) {
			const auto i = _chats.find(item->history()->peer->id);
			if (i != end(_chats)) {
				i->second.outgoingById.remove(item->id);
			}
		}
		saveDelayed();
	}, _lifetime);

	owner.histories().shownReads(
	) | rpl::on_next([=] {
		saveDelayed();
	}, _lifetime);

	requestState();
}

void BotSession::finishBeforeDataClear() {
	if (_loaded) {
		save();
	}
	_loaded = false;
	_saveTimer.cancel();
	_lifetime.destroy();
	_historyRequests.clear();
	_waitingLoaded.clear();
}

void BotSession::restore() {
	const auto serialized = _session->local().readPref<QByteArray>(
		kStateKey,
		QByteArray());
	_firstSync = serialized.isEmpty();
	if (_firstSync) {
		return;
	}
	auto stream = QDataStream(serialized);
	stream.setVersion(QDataStream::Qt_5_1);

	auto version = qint32();
	auto appVersion = qint32();
	auto pts = qint32();
	auto count = qint32();
	stream >> version >> appVersion >> pts >> count;
	if (stream.status() != QDataStream::Ok || version != kStateVersion) {
		_firstSync = true;
		return;
	}
	_pts = pts;
	for (auto i = 0; i != count; ++i) {
		const auto peer = Serialize::readPeer(_session, appVersion, stream);
		auto chat = Chat();
		auto channelPts = qint32();
		auto date = qint32();
		auto readTill = qint32();
		auto idsCount = qint32();
		stream >> channelPts >> date >> readTill >> idsCount;
		if (!peer || stream.status() != QDataStream::Ok) {
			LOG(("Bot Session Error: Could not read saved chat %1 of %2."
				).arg(i
				).arg(count));
			break;
		}
		for (auto j = 0; j != idsCount; ++j) {
			auto id = qint32();
			stream >> id;
			if (stream.status() != QDataStream::Ok) {
				break;
			}
			chat.outgoingById.emplace(MsgId(std::abs(id)), id < 0);
		}
		chat.pts = channelPts;
		chat.date = date;
		chat.readTill = readTill;
		if (const auto channel = peer->asChannel()) {
			if (chat.pts && !channel->ptsInited()) {
				channel->ptsInit(chat.pts);
			}
		}
		_chats.emplace(peer->id, std::move(chat));
	}
}

void BotSession::save() {
	_saveTimer.cancel();
	if (const auto pts = _session->updates().pts()) {
		_pts = pts;
	}

	auto &owner = _session->data();
	auto list = std::vector<std::pair<not_null<PeerData*>, Chat*>>();
	list.reserve(_chats.size());
	for (auto &[peerId, chat] : _chats) {
		const auto peer = owner.peerLoaded(peerId);
		const auto channel = peer ? peer->asChannel() : nullptr;
		if (!peer || (channel && !channel->amIn())) {
			continue;
		}
		if (const auto history = owner.historyLoaded(peerId)) {
			accumulate_max(chat.readTill, history->inboxReadTillId());
		}
		if (channel && channel->ptsInited()) {
			chat.pts = channel->pts();
		}
		list.emplace_back(peer, &chat);
	}
	ranges::sort(list, ranges::greater(), [](const auto &pair) {
		return pair.second->date;
	});
	if (list.size() > kMaxChats) {
		list.erase(begin(list) + kMaxChats, end(list));
	}

	auto serialized = QByteArray();
	{
		auto stream = QDataStream(&serialized, QIODevice::WriteOnly);
		stream.setVersion(QDataStream::Qt_5_1);
		stream
			<< kStateVersion
			<< qint32(AppVersion)
			<< qint32(_pts)
			<< qint32(list.size());
		for (const auto &[peer, chat] : list) {
			Serialize::writePeer(stream, peer);
			stream
				<< qint32(chat->pts)
				<< qint32(chat->date)
				<< qint32(chat->readTill.bare)
				<< qint32(chat->outgoingById.size());
			for (const auto &[id, out] : chat->outgoingById) {
				stream << qint32(out ? -id.bare : id.bare);
			}
		}
	}
	_session->local().writePref<QByteArray>(kStateKey, serialized);
}

void BotSession::saveDelayed() {
	// Saving before the replay is done would skip the updates not seen yet.
	if (_loaded && !_saveTimer.isActive()) {
		_saveTimer.callOnce(kSaveDelay);
	}
}

void BotSession::requestState() {
	_api.request(MTPupdates_GetState(
	)).done([=](const MTPupdates_State &result) {
		const auto &data = result.data();
		const auto till = data.vpts().v;
		const auto from = _firstSync
			? std::max(till - kFirstSyncUpdates, 1)
			: _pts;
		if (from > 0 && from < till) {
			requestDifference(from, data.vdate().v, data.vqts().v);
		} else {
			loadTopMessages();
		}
	}).fail([=] {
		loadTopMessages();
	}).send();
}

void BotSession::requestDifference(int32 pts, int32 date, int32 qts) {
	_api.request(MTPupdates_GetDifference(
		MTP_flags(0),
		MTP_int(pts),
		MTPint(), // pts_limit
		MTPint(), // pts_total_limit
		MTP_int(date),
		MTP_int(qts),
		MTPint() // qts_limit
	)).done([=](const MTPupdates_Difference &result) {
		result.match([&](const MTPDupdates_differenceEmpty &) {
			loadTopMessages();
		}, [&](const MTPDupdates_difference &data) {
			applyDifference(data);
			loadTopMessages();
		}, [&](const MTPDupdates_differenceSlice &data) {
			applyDifference(data);
			const auto &state = data.vintermediate_state().data();
			requestDifference(
				state.vpts().v,
				state.vdate().v,
				state.vqts().v);
		}, [&](const MTPDupdates_differenceTooLong &data) {
			if (data.vpts().v > pts) {
				requestDifference(data.vpts().v, date, qts);
			} else {
				loadTopMessages();
			}
		});
	}).fail([=](const MTP::Error &error) {
		LOG(("Bot Session Error: getDifference failed, %1."
			).arg(error.type()));
		loadTopMessages();
	}).send();
}

template <typename Difference>
void BotSession::applyDifference(const Difference &data) {
	_session->data().processUsers(data.vusers());
	_session->data().processChats(data.vchats());
	for (const auto &message : data.vnew_messages().v) {
		applyReplayed(message);
	}
	for (const auto &update : data.vother_updates().v) {
		update.match([&](const MTPDupdateNewChannelMessage &data) {
			applyReplayed(data.vmessage());
			const auto i = _chats.find(PeerFromMessage(data.vmessage()));
			if (i != end(_chats)) {
				accumulate_max(i->second.pts, data.vpts().v);
			}
		}, [&](const MTPDupdateChannelTooLong &data) {
			const auto id = data.vchannel_id();
			if (_session->data().channelLoaded(id)) {
				_chats.try_emplace(peerFromChannel(id));
			}
		}, [&](const MTPDupdateDeleteMessages &data) {
			forgetMessages(PeerId(), data.vmessages().v);
		}, [&](const MTPDupdateDeleteChannelMessages &data) {
			forgetMessages(
				peerFromChannel(data.vchannel_id()),
				data.vmessages().v);
		}, [](const auto &) {
		});
	}
}

void BotSession::applyReplayed(const MTPMessage &message) {
	const auto peerId = PeerFromMessage(message);
	const auto id = IdFromMessage(message);
	if (message.type() == mtpc_messageEmpty
		|| !_session->data().peerLoaded(peerId)) {
		return;
	}
	const auto out = IsOutgoing(message);
	noteMessage(peerId, id, out, DateFromMessage(message));
	if (_firstSync || out) {
		accumulate_max(_chats[peerId].readTill, id);
	}
}

void BotSession::noteMessage(
		PeerId peerId,
		MsgId id,
		bool out,
		TimeId date) {
	auto &chat = _chats[peerId];
	if (!chat.outgoingById.emplace(id, out).second) {
		return;
	}
	if (chat.outgoingById.size() > kMaxIdsPerChat) {
		chat.outgoingById.erase(chat.outgoingById.begin());
	}
	accumulate_max(chat.date, date);
	saveDelayed();
}

void BotSession::forgetMessages(
		PeerId channelId,
		const QVector<MTPint> &ids) {
	for (auto &[peerId, chat] : _chats) {
		if (channelId ? (peerId != channelId) : peerIsChannel(peerId)) {
			continue;
		}
		for (const auto &id : ids) {
			chat.outgoingById.remove(MsgId(id.v));
		}
	}
}

void BotSession::loadTopMessages() {
	auto list = std::vector<std::pair<TimeId, PeerId>>();
	for (const auto &[peerId, chat] : _chats) {
		list.emplace_back(chat.date, peerId);
	}
	ranges::sort(list);
	for (const auto &[date, peerId] : list) {
		auto &queue = peerIsChannel(peerId) ? _channelsQueue : _topsQueue;
		queue.push_back(peerId);
	}
	requestTopMessages();
}

void BotSession::requestTopMessages() {
	auto peers = std::vector<PeerId>();
	auto ids = std::vector<MsgId>();
	while (!_topsQueue.empty() && ids.size() < kIdsPerRequest) {
		const auto peerId = _topsQueue.back();
		_topsQueue.pop_back();
		if (const auto &chat = _chats[peerId]; !chat.outgoingById.empty()) {
			peers.push_back(peerId);
			ids.push_back(chat.outgoingById.back().first);
		}
	}
	if (ids.empty()) {
		finishLoading();
		return;
	}
	_api.request(MTPmessages_GetMessages(
		MTP_vector<MTPInputMessage>(InputMessages(ids))
	)).done([=](const MTPmessages_Messages &result) {
		auto list = QVector<MTPMessage>();
		auto found = std::vector<PeerId>();
		result.match([](const MTPDmessages_messagesNotModified &) {
		}, [&](const auto &data) {
			_session->data().processUsers(data.vusers());
			_session->data().processChats(data.vchats());
			for (const auto &message : data.vmessages().v) {
				const auto peerId = PeerFromMessage(message);
				if (message.type() != mtpc_messageEmpty
					&& ranges::contains(peers, peerId)) {
					list.push_back(message);
					found.push_back(peerId);
				}
			}
		});
		for (auto i = 0; i != int(peers.size()); ++i) {
			if (!ranges::contains(found, peers[i])) {
				_chats[peers[i]].outgoingById.remove(ids[i]);
				_topsQueue.push_back(peers[i]);
			}
		}
		applyTopMessages(list, found);
		requestTopMessages();
	}).fail([=](const MTP::Error &error) {
		LOG(("Bot Session Error: getMessages failed, %1."
			).arg(error.type()));
		finishLoading();
	}).send();
}

void BotSession::finishLoading() {
	_loaded = true;
	saveDelayed();

	_session->data().contactsLoaded() = true;
	_session->data().chatsListChanged(nullptr);
	_session->data().chatsListDone(nullptr);

	for (const auto &callback : base::take(_waitingLoaded)) {
		callback();
	}
	loadNextChannel();
}

void BotSession::loadNextChannel() {
	while (!_channelsQueue.empty()) {
		const auto peerId = _channelsQueue.back();
		_channelsQueue.pop_back();

		const auto channel = _session->data().channelLoaded(
			peerToChannel(peerId));
		if (!channel || !channel->amIn()) {
			continue;
		}
		const auto history = _session->data().history(channel);
		requestDialogEntry(history, [=] {
			const auto pts = _chats[peerId].pts;
			if (pts > channel->pts()) {
				channel->ptsInit(pts);
			}
			if (channel->ptsInited()) {
				channel->ptsSetWaitingForShortPoll(1);
			}
			loadNextChannel();
		});
		return;
	}
}

void BotSession::requestDialogEntry(
		not_null<History*> history,
		Fn<void()> done) {
	if (!_loaded) {
		_waitingLoaded.push_back([=] { requestDialogEntry(history, done); });
		return;
	}
	requestHistory(history, 0, 0, 1, [=](const MTPmessages_Messages &result) {
		const auto &data = result.c_messages_messagesSlice();
		_session->data().processUsers(data.vusers());
		_session->data().processChats(data.vchats());
		applyTopMessages(data.vmessages().v, { history->peer->id });
		done();
	}, [=](const MTP::Error &) {
		done();
	});
}

void BotSession::applyTopMessages(
		const QVector<MTPMessage> &messages,
		const std::vector<PeerId> &peers) {
	auto tops = base::flat_map<PeerId, MsgId>();
	for (const auto &message : messages) {
		accumulate_max(
			tops[PeerFromMessage(message)],
			IdFromMessage(message));
	}
	auto dialogs = QVector<MTPDialog>();
	dialogs.reserve(peers.size());
	for (const auto &peerId : peers) {
		dialogs.push_back(prepareDialog(peerId, tops[peerId]));
	}
	_session->data().applyDialogs(nullptr, messages, dialogs);
	_session->data().sendHistoryChangeNotifications();
}

MTPDialog BotSession::prepareDialog(PeerId peerId, MsgId topId) {
	const auto history = _session->data().history(peerId);
	auto readTill = history->inboxReadTillId();
	auto unread = 0;
	if (const auto i = _chats.find(peerId); i != end(_chats)) {
		accumulate_max(readTill, i->second.readTill);
		for (const auto &[id, out] : i->second.outgoingById) {
			if (id > readTill && !out) {
				++unread;
			}
		}
	} else {
		accumulate_max(readTill, topId);
	}

	using Flag = MTPDdialog::Flag;
	const auto flags = history->peer->isForum()
		? Flag::f_view_forum_as_messages
		: Flag();
	return MTP_dialog(
		MTP_flags(flags),
		peerToMTP(peerId),
		MTP_int(topId),
		MTP_int(readTill),
		MTP_int(history->outboxReadTillId()),
		MTP_int(unread),
		MTP_int(0), // unread_mentions_count
		MTP_int(0), // unread_reactions_count
		MTP_int(0), // unread_poll_votes_count
		EmptyNotifySettings(),
		MTPint(), // pts
		MTPDraftMessage(),
		MTPint(), // folder_id
		MTPint()); // ttl_period
}

mtpRequestId BotSession::requestHistory(
		not_null<History*> history,
		MsgId offsetId,
		int addOffset,
		int limit,
		HistoryDone done,
		HistoryFail fail) {
	Expects(addOffset <= 0);

	const auto offset = (offsetId > 0 && offsetId < kMaxOffsetId)
		? offsetId
		: ServerMaxMsgId;
	const auto id = _api.allocateRequestId();
	_historyRequests.emplace(id, HistoryRequest{
		.history = history,
		.offset = offset,
		.olderTill = offset,
		.newerFrom = offset,
		.olderLeft = std::max(limit + addOffset, 0),
		.newerLeft = std::min(-addOffset, limit),
		.done = std::move(done),
		.fail = std::move(fail),
	});
	crl::on_main(this, [=] {
		continueHistory(id);
	});
	return id;
}

void BotSession::cancelHistory(mtpRequestId id) {
	const auto i = _historyRequests.find(id);
	if (i != end(_historyRequests)) {
		_api.request(i->second.sentId).cancel();
		_historyRequests.erase(i);
	}
}

void BotSession::continueHistory(mtpRequestId id) {
	const auto i = _historyRequests.find(id);
	if (i == end(_historyRequests)) {
		return;
	}
	auto &request = i->second;
	const auto channel = request.history->peer->asChannel();
	if (channel && !request.top) {
		const auto j = _chats.find(channel->id);
		if (j != end(_chats) && !j->second.outgoingById.empty()) {
			request.top = j->second.outgoingById.back().first;
		}
		if (const auto last = request.history->lastServerMessage()) {
			accumulate_max(request.top, last->id);
		}
		if (!request.top) {
			resolveTopMessage(id, 1);
			return;
		}
		if (request.offset != ServerMaxMsgId) {
			accumulate_max(request.top, request.offset);
		}
	}
	const auto ids = (request.attempts < kMaxHistoryAttempts)
		? takeHistoryIds(request)
		: std::vector<MsgId>();
	if (ids.empty()) {
		finishHistory(id);
		return;
	}
	++request.attempts;

	const auto done = [=](const MTPmessages_Messages &result) {
		const auto i = _historyRequests.find(id);
		if (i != end(_historyRequests)) {
			applyHistoryPart(i->second, ids, result);
			continueHistory(id);
		}
	};
	const auto fail = [=](const MTP::Error &error) {
		failHistory(id, error);
	};
	request.sentId = channel
		? _api.request(MTPchannels_GetMessages(
			channel->inputChannel(),
			MTP_vector<MTPInputMessage>(InputMessages(ids))
		)).done(done).fail(fail).send()
		: _api.request(MTPmessages_GetMessages(
			MTP_vector<MTPInputMessage>(InputMessages(ids))
		)).done(done).fail(fail).send();
}

void BotSession::resolveTopMessage(mtpRequestId id, int32 pts) {
	const auto i = _historyRequests.find(id);
	Assert(i != end(_historyRequests));

	auto &request = i->second;
	const auto channel = request.history->peer->asChannel();
	Assert(channel != nullptr);

	++request.attempts;
	request.sentId = _api.request(MTPupdates_GetChannelDifference(
		MTP_flags(0),
		channel->inputChannel(),
		MTP_channelMessagesFilterEmpty(),
		MTP_int(pts),
		MTP_int(kChannelDifferenceLimit)
	)).done([=](const MTPupdates_ChannelDifference &result) {
		const auto i = _historyRequests.find(id);
		if (i == end(_historyRequests)) {
			return;
		}
		auto &request = i->second;
		auto next = int32();
		auto finished = true;
		result.match([&](const MTPDupdates_channelDifferenceEmpty &data) {
			next = data.vpts().v;
		}, [&](const MTPDupdates_channelDifferenceTooLong &data) {
			_session->data().processUsers(data.vusers());
			_session->data().processChats(data.vchats());
			data.vdialog().match([&](const MTPDdialog &data) {
				request.top = data.vtop_message().v;
				next = data.vpts().value_or_empty();
			}, [](const auto &) {
			});
		}, [&](const MTPDupdates_channelDifference &data) {
			_session->data().processUsers(data.vusers());
			_session->data().processChats(data.vchats());
			for (const auto &message : data.vnew_messages().v) {
				accumulate_max(request.top, IdFromMessage(message));
			}
			next = data.vpts().v;
			finished = data.is_final();
		});
		if (!finished && request.attempts < kMaxHistoryAttempts) {
			resolveTopMessage(id, next);
			return;
		}
		if (next && !channel->ptsInited()) {
			channel->ptsInit(next);
		}
		request.attempts = 0;
		if (const auto top = request.top) {
			noteMessage(channel->id, top, false, base::unixtime::now());
			accumulate_max(_chats[channel->id].readTill, top);
			continueHistory(id);
		} else {
			finishHistory(id);
		}
	}).fail([=](const MTP::Error &error) {
		if (error.type().startsWith(u"PERSISTENT_TIMESTAMP"_q)) {
			finishHistory(id);
		} else {
			failHistory(id, error);
		}
	}).send();
}

std::vector<MsgId> BotSession::takeHistoryIds(HistoryRequest &request) {
	const auto partSize = [&](int left, int otherLeft) {
		return (left <= 0)
			? 0
			: !request.attempts
			? left
			: (otherLeft > 0)
			? (kIdsPerRequest / 2)
			: kIdsPerRequest;
	};
	const auto older = partSize(request.olderLeft, request.newerLeft);
	const auto newer = partSize(request.newerLeft, request.olderLeft);

	auto result = std::vector<MsgId>();
	if (request.history->peer->isChannel()) {
		const auto end = request.top + 1;
		if (older > 0) {
			const auto till = std::min(request.olderTill, end);
			const auto from = std::max(till - older, MsgId(1));
			for (auto id = from; id < till; ++id) {
				result.push_back(id);
			}
			request.olderTill = from;
		}
		if (newer > 0) {
			const auto from = request.newerFrom;
			const auto till = std::min(from + newer, end);
			for (auto id = from; id < till; ++id) {
				result.push_back(id);
			}
			request.newerFrom = std::max(from, till);
		}
		return result;
	}
	const auto i = _chats.find(request.history->peer->id);
	if (i == end(_chats)) {
		return result;
	}
	const auto &ids = i->second.outgoingById;
	auto before = ids.lower_bound(request.olderTill);
	for (auto j = 0; j != older && before != ids.begin(); ++j) {
		--before;
		result.push_back(before->first);
		request.olderTill = before->first;
	}
	auto after = ids.lower_bound(request.newerFrom);
	for (auto j = 0; j != newer && after != ids.end(); ++j, ++after) {
		result.push_back(after->first);
		request.newerFrom = after->first + 1;
	}
	return result;
}

void BotSession::applyHistoryPart(
		HistoryRequest &request,
		const std::vector<MsgId> &ids,
		const MTPmessages_Messages &result) {
	const auto peerId = request.history->peer->id;
	auto received = base::flat_map<MsgId, MTPMessage>();
	result.match([](const MTPDmessages_messagesNotModified &) {
	}, [&](const auto &data) {
		request.users.append(data.vusers().v);
		request.chats.append(data.vchats().v);
		for (const auto &message : data.vmessages().v) {
			if (message.type() != mtpc_messageEmpty
				&& PeerFromMessage(message) == peerId) {
				received.emplace(IdFromMessage(message), message);
			}
		}
	});
	const auto middle = received.lower_bound(request.offset);
	for (auto i = middle; i != received.end(); ++i) {
		if (request.newerLeft > 0) {
			--request.newerLeft;
			request.messages.emplace(i->first, i->second);
		}
	}
	for (auto i = middle; i != received.begin();) {
		--i;
		if (request.olderLeft > 0) {
			--request.olderLeft;
			request.messages.emplace(i->first, i->second);
		}
	}
	if (const auto i = _chats.find(peerId); i != end(_chats)) {
		for (const auto &id : ids) {
			if (!received.contains(id)) {
				i->second.outgoingById.remove(id);
			}
		}
	}
}

void BotSession::finishHistory(mtpRequestId id) {
	const auto i = _historyRequests.find(id);
	if (i == end(_historyRequests)) {
		return;
	}
	const auto request = std::move(i->second);
	_historyRequests.erase(i);

	auto list = QVector<MTPMessage>();
	list.reserve(request.messages.size());
	for (const auto &entry : request.messages) {
		list.push_back(entry.second);
	}
	ranges::reverse(list);

	const auto j = _chats.find(request.history->peer->id);
	const auto maxCount = request.history->peer->isChannel()
		? int(request.top.bare)
		: (j != end(_chats))
		? int(j->second.outgoingById.size())
		: 0;
	using Flag = MTPDmessages_messagesSlice::Flag;
	request.done(MTP_messages_messagesSlice(
		MTP_flags(Flag::f_inexact),
		MTP_int(std::max(maxCount, int(list.size()))),
		MTPint(), // next_rate
		MTPint(), // offset_id_offset
		MTPSearchPostsFlood(),
		MTP_vector<MTPMessage>(list),
		MTP_vector<MTPForumTopic>(),
		MTP_vector<MTPChat>(request.chats),
		MTP_vector<MTPUser>(request.users)));
}

void BotSession::failHistory(mtpRequestId id, const MTP::Error &error) {
	const auto i = _historyRequests.find(id);
	if (i != end(_historyRequests)) {
		const auto fail = std::move(i->second.fail);
		_historyRequests.erase(i);
		fail(error);
	}
}

base::flat_set<mtpTypeId> BotRejectedRequests() {
	return {
		mtpTypeId(mtpc_account_getCollectibleEmojiStatuses),
		mtpTypeId(mtpc_account_getContactSignUpNotification),
		mtpTypeId(mtpc_account_getContentSettings),
		mtpTypeId(mtpc_account_getDefaultEmojiStatuses),
		mtpTypeId(mtpc_account_getGlobalPrivacySettings),
		mtpTypeId(mtpc_account_getNotifySettings),
		mtpTypeId(mtpc_account_getPassword),
		mtpTypeId(mtpc_account_getReactionsNotifySettings),
		mtpTypeId(mtpc_account_getSavedMusicIds),
		mtpTypeId(mtpc_account_getThemes),
		mtpTypeId(mtpc_account_updateStatus),
		mtpTypeId(mtpc_aicompose_getTones),
		mtpTypeId(mtpc_channels_getSendAs),
		mtpTypeId(mtpc_channels_readHistory),
		mtpTypeId(mtpc_contacts_getBlocked),
		mtpTypeId(mtpc_contacts_getTopPeers),
		mtpTypeId(mtpc_contacts_search),
		mtpTypeId(mtpc_feed_getForYou),
		mtpTypeId(mtpc_feed_getInterestCategories),
		mtpTypeId(mtpc_help_getAppConfig),
		mtpTypeId(mtpc_help_getCountriesList),
		mtpTypeId(mtpc_help_getPeerColors),
		mtpTypeId(mtpc_help_getPeerProfileColors),
		mtpTypeId(mtpc_help_getPremiumPromo),
		mtpTypeId(mtpc_help_getPromoData),
		mtpTypeId(mtpc_help_getTermsOfServiceUpdate),
		mtpTypeId(mtpc_help_getTimezonesList),
		mtpTypeId(mtpc_messages_getAttachMenuBots),
		mtpTypeId(mtpc_messages_getAvailableReactions),
		mtpTypeId(mtpc_messages_getDialogFilters),
		mtpTypeId(mtpc_messages_getEmojiGroups),
		mtpTypeId(mtpc_messages_getEmojiStickerGroups),
		mtpTypeId(mtpc_messages_getHistory),
		mtpTypeId(mtpc_messages_getMessagesReactions),
		mtpTypeId(mtpc_messages_getPeerSettings),
		mtpTypeId(mtpc_messages_getPinnedSavedDialogs),
		mtpTypeId(mtpc_messages_getSavedHistory),
		mtpTypeId(mtpc_messages_getPollResults),
		mtpTypeId(mtpc_messages_getScheduledHistory),
		mtpTypeId(mtpc_messages_getStickers),
		mtpTypeId(mtpc_messages_getTranscriptionModels),
		mtpTypeId(mtpc_messages_getVoipModels),
		mtpTypeId(mtpc_messages_getWebPage),
		mtpTypeId(mtpc_messages_readHistory),
		mtpTypeId(mtpc_messages_requestMainWebView),
		mtpTypeId(mtpc_messages_search),
		mtpTypeId(mtpc_payments_getCurrencyRates),
		mtpTypeId(mtpc_payments_getStarGiftActiveAuctions),
		mtpTypeId(mtpc_payments_getStarsRevenueStats),
		mtpTypeId(mtpc_payments_getStarsStatus),
		mtpTypeId(mtpc_stories_getAlbums),
		mtpTypeId(mtpc_stories_getAllStories),
		mtpTypeId(mtpc_stories_getAllReadPeerStories),
		mtpTypeId(mtpc_stories_getPinnedStories),
		mtpTypeId(mtpc_stories_getStoriesArchive),
		mtpTypeId(mtpc_upload_getWebFile),
	};
}

mtpRequestId RequestHistory(
		not_null<History*> history,
		MsgId offsetId,
		int addOffset,
		int limit,
		BotSession::HistoryDone done,
		BotSession::HistoryFail fail) {
	auto &session = history->session();
	if (session.isBot()) {
		return session.botSession().requestHistory(
			history,
			offsetId,
			addOffset,
			limit,
			std::move(done),
			std::move(fail));
	}
	return session.api().request(MTPmessages_GetHistory(
		history->peer->input(),
		MTP_int(offsetId),
		MTP_int(0), // offset_date
		MTP_int(addOffset),
		MTP_int(limit),
		MTP_int(0), // max_id
		MTP_int(0), // min_id
		MTP_long(0) // hash
	)).done([=](const MTPmessages_Messages &result) {
		done(result);
	}).fail([=](const MTP::Error &error) {
		fail(error);
	}).send();
}

} // namespace Ayu
