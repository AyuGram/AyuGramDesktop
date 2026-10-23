// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/forward/ayu_forward.h"

#include "apiwrap.h"
#include "lang_auto.h"
#include "ayu/features/forward/ayu_forward_rich.h"
#include "ayu/features/forward/ayu_sync.h"
#include "ayu/utils/telegram_helpers.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_document.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "storage/localimageloader.h"
#include "storage/storage_account.h"
#include "storage/storage_media_prepare.h"
#include "styles/style_boxes.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/text/text_utilities.h"

namespace AyuForward {

std::unordered_map<PeerId, std::shared_ptr<ForwardState>> forwardStates;

bool isForwarding(const PeerId &id) {
	const auto fwState = forwardStates.find(id);
	if (id.value && fwState != forwardStates.end()) {
		const auto &state = *fwState->second;

		return state.state != ForwardState::State::Finished
			&& state.currentChunk < state.totalChunks
			&& !state.stopRequested
			&& ((state.totalChunks && state.totalMessages) || state.state == ForwardState::State::Downloading);
	}
	return false;
}

void cancelForward(const PeerId &id, const Main::Session &session) {
	const auto fwState = forwardStates.find(id);
	if (fwState != forwardStates.end()) {
		fwState->second->stopRequested = true;
		fwState->second->updateBottomBar(session, &id, ForwardState::State::Finished);
	}
}

std::pair<QString, QString> stateName(const PeerId &id) {
	const auto fwState = forwardStates.find(id);


	if (fwState == forwardStates.end()) {
		return std::make_pair(QString(), QString());
	}

	const auto state = fwState->second;

	QString messagesString = tr::ayu_AyuForwardStatusSentCount(tr::now,
															   lt_count1,
															   QString::number(state->sentMessages.load()),
															   lt_count2,
															   QString::number(state->totalMessages.load())

	);

	QString chunkString = tr::ayu_AyuForwardStatusChunkCount(tr::now,
															 lt_count1,
															 QString::number(state->currentChunk.load() + 1),
															 lt_count2,
															 QString::number(state->totalChunks.load())

	);

	const auto partString = state->totalChunks <= 1 ? messagesString : (messagesString + " • " + chunkString);

	QString status;

	if (state->state == ForwardState::State::Preparing) {
		status = tr::ayu_AyuForwardStatusPreparing(tr::now);
	} else if (state->state == ForwardState::State::Downloading) {
		return std::make_pair(tr::ayu_AyuForwardStatusLoadingMedia(tr::now), "");
	} else if (state->state == ForwardState::State::Sending) {
		status = tr::ayu_AyuForwardStatusForwarding(tr::now);
	} else {
		// ForwardState::State::Finished
		status = tr::ayu_AyuForwardStatusFinished(tr::now);
	}


	return std::make_pair(status, partString);
}

void ForwardState::updateBottomBar(const Main::Session &session, const PeerId *peer, const State &st) {
	state = st;
	auto peerCopy = *peer;
	crl::on_main([&, peerCopy]
	{
		session.changes().peerUpdated(session.data().peer(peerCopy), Data::PeerUpdate::Flag::Rights);
	});
}

bool isAyuForwardNeeded(const std::vector<not_null<HistoryItem*>> &items) {
	const auto needAyuForward = [&](const auto &item)
	{
		return isAyuForwardNeeded(item);
	};
	return std::ranges::any_of(items, needAyuForward);
}

bool isAyuForwardNeeded(not_null<HistoryItem*> item) {
	if (item->isDeleted() || item->isAyuNoForwards() || (item->media() && item->media()->ttlSeconds())) {
		return true;
	}
	return false;
}

bool isFullAyuForwardNeeded(not_null<HistoryItem*> item) {
	return item->from()->isAyuNoForwards() || item->history()->peer->isAyuNoForwards();
}

namespace {

struct ForwardItem
{
	FullMsgId id;
	MessageGroupId groupId;
	TextWithTags text;
	DocumentData *document = nullptr;
	PhotoData *photo = nullptr;
	bool ayuForwardNeeded = false;
	bool downloadable = false;
	bool richPage = false;
	bool invertMedia = false;
};

struct ForwardChunk
{
	bool isAyuForwardNeeded;
	std::vector<ForwardItem> items;
};

[[nodiscard]] std::vector<ForwardItem> SnapshotItems(
		const HistoryItemsList &items) {
	auto result = std::vector<ForwardItem>();
	result.reserve(items.size());
	for (const auto &item : items) {
		const auto media = item->media();
		result.push_back({
			.id = item->fullId(),
			.groupId = item->groupId(),
			.text = extractText(item),
			.document = media ? media->document() : nullptr,
			.photo = media ? media->photo() : nullptr,
			.ayuForwardNeeded = isAyuForwardNeeded(item),
			.downloadable = mediaDownloadable(media),
			.richPage = (item->richPage() != nullptr),
			.invertMedia = item->invertMedia(),
		});
	}
	return result;
}

Ui::PreparedList prepareMedia(
		not_null<Main::Session*> session,
		const std::vector<ForwardItem> &items,
		int &i,
		std::vector<const ForwardItem*> &groupMedia,
		const AyuSync::DocumentPaths &documentPaths) {
	auto list = Ui::PreparedList();
	const auto append = [&](const ForwardItem &item)
	{
		auto path = QString();
		const auto document = item.document;
		if (document) {
			const auto j = documentPaths.find(document);
			if (j != documentPaths.end()) {
				path = j->second;
			}
		} else if (const auto photo = item.photo) {
			path = AyuSync::filePath(session, photo);
		}
		auto prepared = Ui::PreparedFile(path);
		if (prepared.path.isEmpty()) {
			return;
		}
		if (document) {
			prepared.displayName = AyuSync::documentFileName(document);
		}
		Storage::PrepareDetails(prepared, st::sendMediaPreviewSize, PhotoSideLimit());
		groupMedia.emplace_back(&item);
		list.files.emplace_back(std::move(prepared));
	};

	const auto &startItem = items[i];
	const auto groupId = startItem.groupId;

	append(startItem);

	if (!groupId.value) {
		return list;
	}

	for (int k = i + 1; k < items.size(); ++k) {
		const auto &nextItem = items[k];
		if (nextItem.groupId != groupId) {
			break;
		}
		if (nextItem.document || nextItem.photo) {
			append(nextItem);
			i = k;
		}
	}
	return list;
}

void sendMedia(
	not_null<Main::Session*> session,
	const std::shared_ptr<Ui::PreparedBundle> &bundle,
	DocumentData *document,
	Api::MessageToSend &&message,
	bool sendImagesAsPhotos) {
	if (document && document->sticker()) {
		AyuSync::sendStickerSync(session, std::move(message), document);
		return;
	}

	auto mediaType = [&]
	{
		if (document) {
			if (document->isVoiceMessage()) {
				return SendMediaType::Audio;
			} else if (document->isVideoMessage()) {
				return SendMediaType::Round;
			} else if (document->isVideoFile() || document->isGifv()) {
				// to send video as video need to pass it as 'photo'
				// ref: `void HistoryWidget::sendingFilesConfirmed`
				return SendMediaType::Photo;
			}
			return SendMediaType::File;
		}
		return SendMediaType::Photo;
	}();

	if (mediaType == SendMediaType::Round || mediaType == SendMediaType::Audio) {
		const auto path = bundle->groups.front().list.files.front().path;

		QFile file(path);
		auto failed = false;
		if (!file.open(QIODevice::ReadOnly)) {
			LOG(("failed to open file for forward with reason: %1").arg(file.errorString()));
			failed = true;
		}
		auto data = file.readAll();

		if (!failed && data.size()) {
			file.close();
			AyuSync::sendVoiceSync(session,
								   data,
								   document->duration(),
								   mediaType == SendMediaType::Round,
								   std::move(message));
			return;
		}
		// at least try to send it as squared-video
	}

	// workaround for media albums consisting of video and photos
	if (sendImagesAsPhotos) {
		mediaType = SendMediaType::Photo;
	}

	for (auto &group : bundle->groups) {
		AyuSync::sendDocumentSync(
			session,
			group,
			mediaType,
			std::move(message.textWithTags),
			message.action);
	}
}

void forwardMessagesInner(
		not_null<Main::Session*> session,
		const Api::SendAction &action,
		bool forwardState,
		const std::vector<ForwardItem> &items,
		Data::ForwardOptions options) {
	const auto history = action.history;
	const auto peer = history->peer;

	auto state = std::shared_ptr<ForwardState>();
	crl::on_main_sync([&] {
		auto &current = forwardStates[peer->id];
		state = (forwardState && current)
			? std::make_shared<ForwardState>(*current)
			: std::make_shared<ForwardState>(1);
		current = state;
	});

	auto toBeDownloaded = std::vector<AyuSync::MediaToLoad>();
	for (const auto &item : items) {
		if (item.downloadable) {
			toBeDownloaded.push_back({
				.origin = item.id,
				.document = item.document,
				.photo = item.photo,
			});
		}
	}
	state->totalMessages = items.size();
	auto documentPaths = AyuSync::DocumentPaths();
	if (!toBeDownloaded.empty()) {
		state->state = ForwardState::State::Downloading;
		state->updateBottomBar(*session, &peer->id, ForwardState::State::Downloading);
		documentPaths = AyuSync::loadDocuments(
			session,
			toBeDownloaded,
			[state] { return state->stopRequested.load(); });
	}
	if (state->stopRequested) {
		state->updateBottomBar(*session, &peer->id, ForwardState::State::Finished);
		return;
	}

	state->sentMessages = 0;
	state->updateBottomBar(*session, &peer->id, ForwardState::State::Sending);

	for (int i = 0; i < items.size(); i++) {
		const auto &item = items[i];

		if (state->stopRequested) {
			state->updateBottomBar(*session, &peer->id, ForwardState::State::Finished);
			return;
		}
		const auto updateProgress = gsl::finally([&] {
			if (state->stopRequested) {
				return;
			}
			state->sentMessages = i + 1;
			state->updateBottomBar(
				*session,
				&peer->id,
				ForwardState::State::Sending);
		});

		if (item.richPage) {
			state->updateBottomBar(*session, &peer->id, ForwardState::State::Downloading);

			const auto sent = forwardRichMessage(session, item.id, action, [state]
			{
				return state->stopRequested.load();
			});

			if (state->stopRequested) {
				state->updateBottomBar(*session, &peer->id, ForwardState::State::Finished);
				return;
			}

			state->updateBottomBar(*session, &peer->id, ForwardState::State::Sending);

			if (sent) {
				continue;
			}
		}

		if (item.text.empty() && !item.downloadable) {
			continue;
		}

		auto message = Api::MessageToSend(action);
		message.action.options.invertCaption = item.invertMedia;
		message.action.options.scheduled = 0;
		message.action.options.suggest = {};
		message.action.options.effectId = 0;
		message.action.replaceMediaOf = 0;

		if (options != Data::ForwardOptions::NoNamesAndCaptions) {
			message.textWithTags = item.text;
		}

		if (!item.downloadable) {
			AyuSync::sendMessageSync(session, std::move(message));
			continue;
		}

		std::vector<const ForwardItem*> groupMedia;
		auto preparedMedia = prepareMedia(
			session,
			items,
			i,
			groupMedia,
			documentPaths);

		// remove not finished files
		for (auto j = int(preparedMedia.files.size()); j != 0;) {
			--j;
			const auto &file = preparedMedia.files[j];

			const auto fileInfo = QFileInfo(file.path);
			const auto photo = groupMedia[j]->photo;
			const auto document = groupMedia[j]->document;
			const auto incompletePhoto = photo
				&& (!fileInfo.isFile()
					|| fileInfo.size()
						< photo->imageByteSize(Data::PhotoSize::Large));
			const auto incompleteDocument = document
				&& (!fileInfo.isFile()
					|| fileInfo.size() != document->size);
			if (incompletePhoto || incompleteDocument) {
				preparedMedia.files.erase(preparedMedia.files.begin() + j);
				groupMedia.erase(groupMedia.begin() + j);
			}
		}

		if (preparedMedia.files.empty()) {
			if (!message.textWithTags.empty()) {
				AyuSync::sendMessageSync(session, std::move(message));
			}
			continue;
		}

		auto way = Ui::SendFilesWay();
		way.setGroupFiles(true);
		way.setSendImagesAsPhotos(false);
		for (const auto &groupItem : groupMedia) {
			if (groupItem->photo) {
				way.setSendImagesAsPhotos(true);
				break;
			}
		}

		auto groups = Ui::DivideByGroups(
			std::move(preparedMedia),
			way,
			peer->slowmodeApplied());

		auto bundle = Ui::PrepareFilesBundle(
			std::move(groups),
			way,
			false);
		sendMedia(
			session,
			bundle,
			groupMedia.front()->document,
			std::move(message),
			way.sendImagesAsPhotos());
		// if there are grouped messages
		// "i" is incremented in prepareMedia
	}
	state->updateBottomBar(*session, &peer->id, ForwardState::State::Finished);
}

void intelligentForwardInner(
		not_null<Main::Session*> session,
		const Api::SendAction &action,
		const std::vector<ForwardItem> &items,
		Data::ForwardOptions options) {
	const auto peer = action.history->peer;

	auto chunks = std::vector<ForwardChunk>();
	for (const auto &item : items) {
		if (chunks.empty()
			|| chunks.back().isAyuForwardNeeded != item.ayuForwardNeeded) {
			chunks.push_back({ .isAyuForwardNeeded = item.ayuForwardNeeded });
		}
		chunks.back().items.push_back(item);
	}

	const auto state = std::make_shared<ForwardState>(chunks.size());
	crl::on_main_sync([&] {
		forwardStates[peer->id] = state;
	});

	for (const auto &chunk : chunks) {
		if (chunk.isAyuForwardNeeded) {
			forwardMessagesInner(
				session,
				action,
				true,
				chunk.items,
				Data::ForwardOptions::PreserveInfo);
		} else {
			state->totalMessages = chunk.items.size();
			state->sentMessages = 0;
			state->updateBottomBar(*session, &peer->id, ForwardState::State::Sending);

			auto ids = std::vector<FullMsgId>();
			ids.reserve(chunk.items.size());
			for (const auto &item : chunk.items) {
				ids.push_back(item.id);
			}
			AyuSync::forwardMessagesSync(session, ids, action, options);

			state->sentMessages = state->totalMessages.load();

			state->updateBottomBar(*session, &peer->id, ForwardState::State::Finished);
		}
		state->currentChunk++;
	}

	state->updateBottomBar(*session, &peer->id, ForwardState::State::Finished);
}

} // namespace

void intelligentForward(
		not_null<Main::Session*> session,
		std::vector<Api::SendAction> actions,
		const Data::ResolvedForwardDraft &draft) {
	auto items = SnapshotItems(draft.items);
	if (items.empty() || actions.empty()) {
		return;
	}
	for (const auto &action : actions) {
		action.history->setForwardDraft(
			action.replyTo.topicRootId,
			action.replyTo.monoforumPeerId,
			{});
	}
	const auto options = draft.options;
	crl::async([=, items = std::move(items), actions = std::move(actions)] {
		for (const auto &action : actions) {
			intelligentForwardInner(session, action, items, options);
		}
	});
}

void forwardMessages(
		not_null<Main::Session*> session,
		std::vector<Api::SendAction> actions,
		const Data::ResolvedForwardDraft &draft) {
	auto items = SnapshotItems(draft.items);
	if (items.empty() || actions.empty()) {
		return;
	}
	for (const auto &action : actions) {
		action.history->setForwardDraft(
			action.replyTo.topicRootId,
			action.replyTo.monoforumPeerId,
			{});
	}
	const auto options = draft.options;
	crl::async([=, items = std::move(items), actions = std::move(actions)] {
		for (const auto &action : actions) {
			forwardMessagesInner(session, action, false, items, options);
		}
	});
}

} // namespace AyuForward
