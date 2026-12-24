// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "base/flat_map.h"
#include "base/flat_set.h"
#include "base/timer.h"
#include "base/weak_ptr.h"
#include "mtproto/sender.h"

class History;

namespace Main {
class Session;
} // namespace Main

namespace Ayu {

// WHY: the server refuses getDialogs, getPeerDialogs and getHistory for
// bots, so the chat list and history are rebuilt from the updates and
// from messages requested by their ids.
class BotSession final : public base::has_weak_ptr {
public:
	using HistoryDone = Fn<void(const MTPmessages_Messages &result)>;
	using HistoryFail = Fn<void(const MTP::Error &error)>;

	explicit BotSession(not_null<Main::Session*> session);
	~BotSession();

	void start();
	void finishBeforeDataClear();

	void requestDialogEntry(not_null<History*> history, Fn<void()> done);

	mtpRequestId requestHistory(
		not_null<History*> history,
		MsgId offsetId,
		int addOffset,
		int limit,
		HistoryDone done,
		HistoryFail fail);
	void cancelHistory(mtpRequestId id);

private:
	struct Chat {
		base::flat_map<MsgId, bool> outgoingById;
		MsgId readTill = 0;
		TimeId date = 0;
		int32 pts = 0;
	};
	struct HistoryRequest {
		not_null<History*> history;
		MsgId offset = 0;
		MsgId olderTill = 0;
		MsgId newerFrom = 0;
		int olderLeft = 0;
		int newerLeft = 0;
		MsgId top = 0;
		int attempts = 0;
		base::flat_map<MsgId, MTPMessage> messages;
		QVector<MTPUser> users;
		QVector<MTPChat> chats;
		HistoryDone done;
		HistoryFail fail;
		mtpRequestId sentId = 0;
	};

	void restore();
	void save();
	void saveDelayed();

	void requestState();
	void requestDifference(int32 pts, int32 date, int32 qts);
	template <typename Difference>
	void applyDifference(const Difference &data);
	void applyReplayed(const MTPMessage &message);
	void noteMessage(PeerId peerId, MsgId id, bool out, TimeId date);
	void forgetMessages(PeerId channelId, const QVector<MTPint> &ids);

	void loadTopMessages();
	void requestTopMessages();
	void finishLoading();
	void loadNextChannel();
	void applyTopMessages(
		const QVector<MTPMessage> &messages,
		const std::vector<PeerId> &peers);
	[[nodiscard]] MTPDialog prepareDialog(PeerId peerId, MsgId topId);

	void continueHistory(mtpRequestId id);
	void resolveTopMessage(mtpRequestId id, int32 pts);
	[[nodiscard]] std::vector<MsgId> takeHistoryIds(HistoryRequest &request);
	void applyHistoryPart(
		HistoryRequest &request,
		const std::vector<MsgId> &ids,
		const MTPmessages_Messages &result);
	void finishHistory(mtpRequestId id);
	void failHistory(mtpRequestId id, const MTP::Error &error);

	const not_null<Main::Session*> _session;
	MTP::Sender _api;

	std::unordered_map<PeerId, Chat> _chats;
	int32 _pts = 0;
	bool _firstSync = false;
	bool _started = false;
	bool _loaded = false;

	std::vector<PeerId> _topsQueue;
	std::vector<PeerId> _channelsQueue;
	std::vector<Fn<void()>> _waitingLoaded;
	std::unordered_map<mtpRequestId, HistoryRequest> _historyRequests;

	base::Timer _saveTimer;
	rpl::lifetime _lifetime;

};

// Methods the server answers with BOT_METHOD_INVALID.
[[nodiscard]] base::flat_set<mtpTypeId> BotRejectedRequests();

mtpRequestId RequestHistory(
	not_null<History*> history,
	MsgId offsetId,
	int addOffset,
	int limit,
	BotSession::HistoryDone done,
	BotSession::HistoryFail fail);

} // namespace Ayu
