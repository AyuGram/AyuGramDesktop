// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/assistant/assistant_session_environment.h"

#include "apiwrap.h"
#include "ayu/features/assistant/assistant_policy.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_chat_participant_status.h"
#include "data/data_compose_stash.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "data/data_session.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_row.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_element.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "storage/storage_account.h"

namespace Ayu::Assistant {
namespace {


[[nodiscard]] bool Matches(const PeerData *peer, const QString &query) {
	const auto normalized = NormalizeChatTarget(query);
	if (normalized.isEmpty()) {
		return true;
	}
	return NormalizeChatTarget(peer->username()).contains(normalized)
		|| peer->name().trimmed().toLower().contains(normalized);
}

[[nodiscard]] bool ProtectedPeer(not_null<const PeerData*> peer) {
	if (peer->isNotificationsUser()
		|| peer->isServiceUser()
		|| peer->isVerifyCodes()
		|| peer->isRepliesChat()
		|| peer->isSavedHiddenAuthor()
		|| peer->isAyuNoForwards()
		|| !peer->allowsForwarding()) {
		return true;
	}
	if (const auto user = peer->asUser()) {
		return user->isInaccessible() || user->isBlocked();
	}
	return false;
}

void MergeMessageDraftOccupancy(
		DraftOccupancy &occupancy,
		const Storage::MessageDraft &draft,
		bool edit) {
	const auto text = !Data::DraftStringIsEmpty(draft.textWithTags.text);
	const auto reply = bool(draft.reply.messageId);
	const auto suggest = draft.suggest.exists;
	const auto webpage = !(draft.webpage == Data::WebPageDraft());
	occupancy.text = occupancy.text || text;
	occupancy.reply = occupancy.reply || reply;
	occupancy.suggest = occupancy.suggest || suggest;
	occupancy.webpage = occupancy.webpage || webpage;
	occupancy.edit = occupancy.edit
		|| (edit && (text || reply || suggest || webpage));
}

void MergeDraftOccupancy(
		DraftOccupancy &occupancy,
		const Data::Draft *draft,
		bool edit) {
	if (!draft) {
		return;
	}
	const auto text = !Data::DraftStringIsEmpty(draft->textWithTags.text);
	const auto rich = draft->hasRichMessage();
	const auto reply = bool(draft->reply.messageId);
	const auto suggest = draft->suggest.exists;
	const auto webpage = !(draft->webpage == Data::WebPageDraft());
	occupancy.text = occupancy.text || text;
	occupancy.richMessage = occupancy.richMessage || rich;
	occupancy.reply = occupancy.reply || reply;
	occupancy.suggest = occupancy.suggest || suggest;
	occupancy.webpage = occupancy.webpage || webpage;
	occupancy.edit = occupancy.edit
		|| (edit && (text || rich || reply || suggest || webpage));
}

[[nodiscard]] DraftOccupancy HistoryDraftOccupancy(
		not_null<const History*> history) {
	auto result = DraftOccupancy();
	const auto noTopic = MsgId();
	const auto noMonoforum = PeerId();
	MergeDraftOccupancy(
		result,
		history->localDraft(noTopic, noMonoforum),
		false);
	MergeDraftOccupancy(
		result,
		history->localEditDraft(noTopic, noMonoforum),
		true);
	MergeDraftOccupancy(
		result,
		history->cloudDraft(noTopic, noMonoforum),
		false);
	const auto key = Data::DraftKey::Local(noTopic, noMonoforum);
	if (const auto stash = history->composeStash(key)) {
		result.files = stash->hasFiles();
		if (!result.text) {
			MergeDraftOccupancy(result, &stash->draft, false);
		}
	}
	return result;
}

void MergeActiveDraftSources(
		DraftOccupancy &occupancy,
		not_null<History*> history) {
	const auto noTopic = MsgId();
	const auto noMonoforum = PeerId();
	const auto &local = history->session().local();
	if (const auto source = local.draftSource(
		history,
		Data::DraftKey::Local(noTopic, noMonoforum))) {
		MergeMessageDraftOccupancy(occupancy, *source, false);
	}
	if (const auto source = local.draftSource(
		history,
		Data::DraftKey::LocalEdit(noTopic, noMonoforum))) {
		MergeMessageDraftOccupancy(occupancy, *source, true);
	}
}

[[nodiscard]] bool UsableMessage(not_null<const HistoryItem*> item) {
	if (item->isService()
		|| item->Has<HistoryMessageForwarded>()
		|| item->replyTo()
		|| item->media()
		|| item->ttlDestroyAt()
		|| item->mediaDestroyAt()
		|| item->isAyuNoForwards()
		|| !item->allowsForward()) {
		return false;
	}
	return true;
}

} // namespace

SessionEnvironment::SessionEnvironment(not_null<Main::Session*> session)
: _session(session) {
}

quint64 SessionEnvironment::accountId() const {
	return _session->uniqueId();
}

quint64 SessionEnvironment::generation() const {
	return 1;
}

ConnectionState SessionEnvironment::connectionState() const {
	return _session->account().mtp().dcstate() == MTP::ConnectedState
		? ConnectionState::Connected
		: ConnectionState::Disconnected;
}

DataResult<std::vector<ChatSummary>> SessionEnvironment::searchChats(
		const QString &query,
		std::optional<int> limit) {
	auto result = std::vector<ChatSummary>();
	const auto list = _session->data().chatsList()->indexed();
	for (const auto row : list->all()) {
		const auto history = row->history();
		if (!history) {
			continue;
		}
		const auto peer = history->peer;
		if (ProtectedPeer(peer) || !Matches(peer, query)) {
			continue;
		}
		result.push_back({
			.accountId = accountId(),
			.peerId = peer->id.value,
			.title = peer->name(),
			.username = peer->username(),
			.unreadCount = history->unreadCount(),
		});
		if (limit && int(result.size()) >= *limit) {
			break;
		}
	}
	return { true, {}, std::move(result) };
}

DataResult<std::vector<MessageSnapshot>> SessionEnvironment::searchMessages(
		const QString &query,
		int limit) {
	auto result = std::vector<MessageSnapshot>();
	const auto list = _session->data().chatsList()->indexed();
	for (const auto row : list->all()) {
		const auto history = row->history();
		if (!history) {
			continue;
		}
		auto messages = readMessages(history->peer->id.value, limit);
		for (const auto &message : messages.values) {
			if (message.text.contains(query, Qt::CaseInsensitive)) {
				result.push_back(message);
				if (int(result.size()) >= limit) {
					return { true, {}, std::move(result) };
				}
			}
		}
	}
	return { true, {}, std::move(result) };
}

DataResult<std::vector<MessageSnapshot>> SessionEnvironment::readMessages(
		uint64 peerId,
		int limit) {
	const auto history = historyFor(peerId);
	if (!history) {
		return { false, u"The chat history is not available locally."_q, {} };
	}
	if (ProtectedPeer(history->peer)) {
		return { false, u"This chat is protected from assistant context."_q, {} };
	}
	auto result = std::vector<MessageSnapshot>();
	for (auto block = history->blocks.rbegin()
		; block != history->blocks.rend() && int(result.size()) < limit
		; ++block) {
		for (auto view = (*block)->messages.rbegin()
			; view != (*block)->messages.rend() && int(result.size()) < limit
			; ++view) {
			const auto item = (*view)->data().get();
			if (!UsableMessage(item)) {
				continue;
			}
			result.push_back({
				.accountId = accountId(),
				.peerId = peerId,
				.messageId = uint64(item->id.bare),
				.text = item->originalText().text,
				.outgoing = item->out(),
			});
		}
	}
	return { true, {}, std::move(result) };
}

OperationResult SessionEnvironment::validatePeer(
		uint64 peerId,
		Operation operation) {
	const auto history = historyFor(peerId);
	if (!history) {
		return { false, u"The selected chat is no longer available."_q };
	}
	if (ProtectedPeer(history->peer)) {
		return { false, u"This chat is protected from assistant actions."_q };
	}
	if ((operation == Operation::DraftMessage
			|| operation == Operation::SendMessage)
		&& !Data::CanSendTexts(history->peer)) {
		return { false, u"You cannot write to the selected chat now."_q };
	}
	return { true, {} };
}

OperationResult SessionEnvironment::writeDraft(
		uint64 peerId,
		const QString &text) {
	const auto valid = validatePeer(peerId, Operation::DraftMessage);
	if (!valid) {
		return valid;
	}
	const auto history = historyFor(peerId);
	Core::App().materializeLocalDrafts();
	if (!_session->local().readDraftsWithCursorsNoMigration(history)) {
		return { false, u"The saved drafts could not be read safely, so nothing was overwritten."_q };
	}
	const auto migrated = history->migrateFrom();
	auto occupancy = HistoryDraftOccupancy(history);
	MergeActiveDraftSources(occupancy, history);
	if (migrated) {
		auto inherited = HistoryDraftOccupancy(migrated);
		MergeActiveDraftSources(inherited, migrated);
		occupancy.text = occupancy.text || inherited.text;
		occupancy.richMessage = occupancy.richMessage || inherited.richMessage;
		occupancy.reply = occupancy.reply || inherited.reply;
		occupancy.suggest = occupancy.suggest || inherited.suggest;
		occupancy.webpage = occupancy.webpage || inherited.webpage;
		occupancy.files = occupancy.files || inherited.files;
		occupancy.edit = occupancy.edit || inherited.edit;
	}
	if (!AssistantDraftWriteAllowed(occupancy)) {
		return { false, u"The existing draft in the selected chat was preserved."_q };
	}
	const auto key = Data::DraftKey::Local(MsgId(), PeerId());
	Data::SetChatLinkDraft(history->peer, { text });
	_session->local().writeDrafts(history, key);
	return { true, {} };
}

OperationResult SessionEnvironment::sendMessage(
		uint64 peerId,
		const QString &text) {
	const auto valid = validatePeer(peerId, Operation::SendMessage);
	if (!valid) {
		return valid;
	}
	const auto history = historyFor(peerId);
	auto message = Api::MessageToSend(Api::SendAction(history));
	message.textWithTags.text = text;
	message.action.clearDraft = false;
	message.action.controls = Api::AssistantLiteralSendControls();
	if (!_session->api().sendMessage(std::move(message))) {
		return { false, u"The approved text is empty after Telegram formatting normalization, so nothing was queued."_q };
	}
	return { true, {}, true };
}

History *SessionEnvironment::historyFor(uint64 peerId) const {
	return _session->data().historyLoaded(PeerId(PeerIdHelper(peerId)));
}

} // namespace Ayu::Assistant
