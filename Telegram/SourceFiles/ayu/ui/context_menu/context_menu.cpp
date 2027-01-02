// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/context_menu/context_menu.h"

#include "api/api_sending.h"
#include "apiwrap.h"
#include "ayu/data/messages_storage.h"
#include "ayu/features/filters/filters_controller.h"
#include "ayu/features/forward/ayu_forward.h"
#include "ayu/features/forward/ayu_forward_rich.h"
#include "ayu/ui/context_menu/menu_item_subtext.h"
#include "ayu/ui/message_history/history_section.h"
#include "ayu/ui/settings/filters/edit_filter.h"
#include "ayu/ui/settings/filters/settings_filters_list.h"
#include "ayu/utils/qt_key_modifiers_extended.h"
#include "ayu/utils/telegram_helpers.h"
#include "ayu/ayu_settings.h"
#include "ayu/ayu_state.h"
#include "base/call_delayed.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "core/file_utilities.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_forum_topic.h"
#include "data/data_search_controller.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_key.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_element.h"
#include "history/history.h"
#include "history/history_item_components.h"
#include "lang_auto.h"
#include "main/session/send_as_peers.h"
#include "main/main_session.h"
#include "mainwidget.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_ayu_icons.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

namespace AyuUi {
namespace {

Fn<void()> ClearDeletedMessagesHandler(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		ID topicId) {
	return [=] {
		controller->show(Ui::MakeConfirmBox({
			.text = tr::ayu_ClearDeletedMessagesText(tr::now),
			.confirmed = [=](Fn<void()> &&close) {
				AyuMessages::clearDeletedMessages(peer, topicId);
				peer->owner().history(peer)->destroyDeletedMessages(
					MsgId(topicId));
				close();
			},
			.confirmText = tr::ayu_ClearDeletedMessagesActionText(tr::now),
			.cancelText = tr::lng_cancel(),
			.confirmStyle = &st::attentionBoxButton,
		}));
	};
}

void DeleteMyMessagesAfterConfirm(not_null<PeerData*> peer) {
	const auto session = &peer->session();

	if (const auto channel = peer->asChannel()) {
		if (channel->isMegagroup() && channel->canDeleteMessages()) {
			session->api().deleteAllFromParticipant(channel, session->user());
			return;
		}
	}

	const auto collected = std::make_shared<std::vector<MsgId>>();

	const auto removeNext = std::make_shared<Fn<void(int)>>();
	const auto requestNext = std::make_shared<Fn<void(MsgId)>>();
	const auto finish = [=] {
		crl::on_main([=] {
			*removeNext = nullptr;
			*requestNext = nullptr;
		});
	};

	*removeNext = [=](int index) {
		if (index >= int(collected->size())) {
			DEBUG_LOG(("Deleted all %1 my messages in this chat"
				).arg(collected->size()));
			finish();
			return;
		}

		const auto count = std::min<int>(100, collected->size() - index);
		auto ids = QVector<MTPint>();
		ids.reserve(count);
		for (auto i = 0; i != count; ++i) {
			ids.push_back(MTP_int((*collected)[index + i].bare));
		}

		const auto batch = index / 100 + 1;
		const auto done = [=](const MTPmessages_AffectedMessages &result) {
			session->api().applyAffectedMessages(peer, result);
			const auto history = session->data().history(peer);
			auto remove = std::vector<not_null<HistoryItem*>>();
			for (const auto &id : ids) {
				history->rememberDeletedMessage(id.v);
				if (const auto item = session->data().message(peer, id.v)) {
					remove.push_back(item);
				}
			}
			if (!remove.empty()) {
				session->data().notifyItemsAboutToBeDestroyed(remove);
				for (const auto &item : remove) {
					item->destroy();
				}
				history->requestChatListMessage();
			}
			const auto deleted = index + ids.size();
			DEBUG_LOG(("Deleted batch %1, total deleted %2/%3"
				).arg(batch
				).arg(deleted
				).arg(collected->size()));
			const auto delay = crl::time(
				500 + base::RandomValue<int>() % 500);
			base::call_delayed(delay, session, [=] {
				(*removeNext)(deleted);
			});
		};
		const auto fail = [=](const MTP::Error &error) {
			const auto type = error.type();
			DEBUG_LOG(("Delete batch %1 failed: %2").arg(batch).arg(type));

			if (type.startsWith(u"FLOOD_WAIT_"_q)
				|| type.startsWith(u"FLOOD_PREMIUM_WAIT_"_q)) {
				const auto underscore = type.lastIndexOf('_');
				const auto seconds = (underscore >= 0)
					? type.mid(underscore + 1).toInt()
					: 0;
				const auto delay = crl::time(std::max(seconds, 1) * 1000);
				base::call_delayed(delay, session, [=] {
					(*removeNext)(index);
				});
				return;
			}

			if (type == u"MESSAGE_DELETE_FORBIDDEN"_q
				|| type == u"MSG_ID_INVALID"_q
				|| type == u"MESSAGE_ID_INVALID"_q) {
				DEBUG_LOG(("Skipping batch %1 (%2 ids)"
					).arg(batch
					).arg(ids.size()));
				const auto delay = crl::time(
					500 + base::RandomValue<int>() % 500);
				base::call_delayed(delay, session, [=] {
					(*removeNext)(index + ids.size());
				});
				return;
			}

			DEBUG_LOG(("Stopping deletion, unrecoverable error: %1"
				).arg(type));
			finish();
		};

		if (const auto channel = peer->asChannel()) {
			session->api().request(MTPchannels_DeleteMessages(
				channel->inputChannel(),
				MTP_vector<MTPint>(ids)
			)).done(done).fail(fail).handleFloodErrors().send();
		} else {
			using Flag = MTPmessages_DeleteMessages::Flag;
			session->api().request(MTPmessages_DeleteMessages(
				MTP_flags(Flag::f_revoke),
				MTP_vector<MTPint>(ids)
			)).done(done).fail(fail).handleFloodErrors().send();
		}
	};

	*requestNext = [=](MsgId from) {
		using Flag = MTPmessages_Search::Flag;
		auto request = MTPmessages_Search(
			MTP_flags(Flag::f_from_id),
			peer->input(),
			MTP_string(),
			MTP_inputPeerSelf(),
			MTPInputPeer(),
			MTPVector<MTPReaction>(),
			MTP_int(0), // top_msg_id
			MTP_inputMessagesFilterEmpty(),
			MTP_int(0), // min_date
			MTP_int(0), // max_date
			MTP_int(from.bare),
			MTP_int(0), // add_offset
			MTP_int(100),
			MTP_int(0), // max_id
			MTP_int(0), // min_id
			MTP_long(0)); // hash

		session->api().request(
			std::move(request)
		).done([=](const Api::HistoryRequestResult &result) {
			auto parsed = Api::ParseHistoryResult(
				peer,
				from,
				Data::LoadDirection::Before,
				result);
			auto minId = MsgId();
			auto batchCount = 0;
			for (const auto &id : parsed.messageIds) {
				if (!minId || id < minId) {
					minId = id;
				}
				collected->push_back(id);
				++batchCount;
			}
			DEBUG_LOG(("Batch found %1 my messages, total %2"
				).arg(batchCount
				).arg(collected->size()));
			if (parsed.messageIds.size() == 100 && minId > MsgId(1)) {
				(*requestNext)(minId);
			} else {
				DEBUG_LOG(("Found %1 my messages in this chat (SEARCH)"
					).arg(collected->size()));
				(*removeNext)(0);
			}
		}).fail([=](const MTP::Error &error) {
			DEBUG_LOG(("History fetch failed: %1").arg(error.type()));
			finish();
		}).send();
	};

	(*requestNext)(MsgId(0));
}

Fn<void()> DeleteMyMessagesHandler(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer) {
	return [=] {
		if (!controller->showFrozenError()) {
			controller->show(Ui::MakeConfirmBox({
				.text = tr::ayu_DeleteOwnMessagesConfirmation(tr::now),
				.confirmed = [=](Fn<void()> &&close) {
					DeleteMyMessagesAfterConfirm(peer);
					close();
				},
				.confirmText = tr::lng_box_delete(),
				.cancelText = tr::lng_cancel(),
				.confirmStyle = &st::attentionBoxButton,
			}));
		}
	};
}

} // namespace

bool needToShowItem(ContextMenuVisibility state) {
	return (state == ContextMenuVisibility::Visible)
		|| (state == ContextMenuVisibility::VisibleWithModifier
			&& base::IsExtendedContextMenuModifierPressed());
}

void AddAyuGramActions(
		PeerData *peerData,
		Data::Thread *thread,
		not_null<Window::SessionController*> sessionController,
		const Window::PeerMenuCallback &addCallback) {
	if (!peerData) {
		return;
	}

	const auto &settings = AyuSettings::getInstance();
	const auto user = peerData->asUser();
	const auto showFilters = settings.filtersEnabled()
		&& (!user || user->isBot());
	const auto saveDeletedMessages = settings.saveDeletedMessages();
	if (!showFilters && !saveDeletedMessages) {
		return;
	}

	const auto topic = (peerData->isForum() && thread)
		? thread->asTopic()
		: nullptr;
	const auto topicId = topic ? topic->rootId().bare : 0;

	addCallback(Window::PeerMenuCallback::Args{
		.text = u"AyuGram"_q,
		.handler = nullptr,
		.icon = &st::menuIconGroupReactions,
		.fillSubmenu = [=](not_null<Ui::PopupMenu*> menu) {
			const auto addAction = Ui::Menu::CreateAddActionCallback(menu);
			if (showFilters) {
				addAction(tr::ayu_ViewFiltersMenuText(tr::now), [=] {
					const auto id = getDialogIdFromPeer(peerData);
					sessionController->dialogId = id;
					sessionController->showExclude = true;
					sessionController->shadowBan = false;
					sessionController->showSettings(
						Settings::AyuFiltersList::Id());
				}, &st::menuIconAddToFolder);
			}
			const auto filteredToggleShown
				= FiltersController::filteredMessagesShown(peerData);
			if (filteredToggleShown) {
				addAction(
					(*filteredToggleShown
						? tr::ayu_HideFilteredMessagesMenuText(tr::now)
						: tr::ayu_ShowFilteredMessagesMenuText(tr::now)),
					[=] {
						FiltersController::toggleFilteredMessagesShown(
							peerData);
					},
					(*filteredToggleShown
						? &st::menuIconCaptionHide
						: &st::menuIconCaptionShow));
			}
			if (saveDeletedMessages) {
				addAction(tr::ayu_ViewDeletedMenuText(tr::now), [=] {
					const auto window
						= sessionController->session().tryResolveWindow();
					if (window) {
						window->showSection(
							std::make_shared<MessageHistory::SectionMemento>(
								peerData,
								FullMsgId(),
								topicId));
					}
				}, &st::menuIconArchive);
				if (showFilters || filteredToggleShown.has_value()) {
					addAction({ .isSeparator = true });
				}
				addAction({
					.text = tr::ayu_ClearDeletedMenuText(tr::now),
					.handler = ClearDeletedMessagesHandler(
						sessionController,
						peerData,
						topicId),
					.icon = &st::menuIconClearAttention,
					.isAttention = true,
				});
			}
		},
	});
}

void AddJumpToBeginningAction(
		PeerData *peerData,
		Data::Thread *thread,
		not_null<Window::SessionController*> sessionController,
		const Window::PeerMenuCallback &addCallback) {
	if (!peerData) {
		return;
	}
	const auto user = peerData->asUser();
	const auto group = peerData->asChat();
	const auto chat = peerData->asChannel();
	const auto topic = (peerData->isForum() && thread)
		? thread->asTopic()
		: nullptr;
	if (!user && !group && !chat && !topic) {
		return;
	}
	if (topic && topic->creating()) {
		return;
	}

	const auto controller = sessionController;
	const auto requestFirstMessage = [=](
			not_null<PeerData*> peer,
			MsgId rootId,
			Fn<void(MsgId)> done) {
		const auto handle = [=](const MTPmessages_Messages &result) {
			auto first = MsgId();
			result.match([](const MTPDmessages_messagesNotModified &) {
			}, [&](const auto &data) {
				for (const auto &message : data.vmessages().v) {
					const auto id = IdFromMessage(message);
					if (message.type() != mtpc_messageEmpty
						&& (!first || id < first)) {
						first = id;
					}
				}
			});
			done(first);
		};
		const auto fail = [=](const MTP::Error &) {
			done(MsgId());
		};
		auto &api = controller->session().api();
		if (rootId) {
			api.request(MTPmessages_GetReplies(
				peer->input(),
				MTP_int(rootId),
				MTP_int(1), // offset_id
				MTP_int(0), // offset_date
				MTP_int(-100), // add_offset
				MTP_int(100),
				MTP_int(0), // max_id
				MTP_int(0), // min_id
				MTP_long(0) // hash
			)).done(crl::guard(controller, handle)
			).fail(crl::guard(controller, fail)).send();
		} else {
			api.request(MTPmessages_GetHistory(
				peer->input(),
				MTP_int(1), // offset_id
				MTP_int(0), // offset_date
				MTP_int(-100), // add_offset
				MTP_int(100),
				MTP_int(0), // max_id
				MTP_int(0), // min_id
				MTP_long(0) // hash
			)).done(crl::guard(controller, handle)
			).fail(crl::guard(controller, fail)).send();
		}
	};

	const auto jumpToDate = [=](Dialogs::Key key, auto callback) {
		const auto rootId = key.topic() ? key.topic()->rootId() : MsgId();
		const auto weak = base::make_weak(controller);
		controller->session().api().resolveJumpToDate(
			key,
			QDate(2013, 8, 1),
			[=](not_null<PeerData*> peer, MsgId id) {
				if (!weak.get()) {
					return;
				} else if (id) {
					callback(peer, id);
					return;
				}
				requestFirstMessage(peer, rootId, [=](MsgId first) {
					callback(peer, first);
				});
			});
	};

	const auto showPeerHistory = [=](auto peer, MsgId id) {
		controller->showPeerHistory(
			peer,
			Window::SectionShow::Way::Forward,
			id);
	};

	const auto showTopic = [=](auto topic, MsgId id) {
		controller->showTopic(
			topic,
			id,
			Window::SectionShow::Way::Forward);
	};

	addCallback(tr::ayu_JumpToBeginning(tr::now), [=] {
		auto &data = controller->session().data();
		if (user) {
			jumpToDate(data.history(user), showPeerHistory);
		} else if (group && !chat) {
			jumpToDate(data.history(group), showPeerHistory);
		} else if (chat && !topic) {
			if (!chat->migrateFrom() && chat->availableMinId() == 1) {
				showPeerHistory(chat, 1);
			} else {
				jumpToDate(data.history(chat), showPeerHistory);
			}
		} else if (topic) {
			if (topic->isGeneral()) {
				showTopic(topic, 1);
			} else {
				jumpToDate(topic, [=](not_null<PeerData*>, MsgId id) {
					showTopic(topic, id);
				});
			}
		}
	}, &st::ayuToBeginningMenuIcon);
}

void AddOpenChannelAction(
		PeerData *peerData,
		not_null<Window::SessionController*> sessionController,
		const Window::PeerMenuCallback &addCallback) {
	const auto megagroup = peerData ? peerData->asMegagroup() : nullptr;
	if (!megagroup) {
		return;
	}

	const auto chat = megagroup->discussionLink();
	if (!chat) {
		return;
	}

	addCallback(tr::lng_context_open_channel(tr::now), [=] {
		sessionController->showPeerHistory(
			chat,
			Window::SectionShow::Way::Forward);
	}, &st::menuIconChannel);
}

void AddShadowBanAction(
		PeerData *peerData,
		const Window::PeerMenuCallback &addCallback) {
	const auto &settings = AyuSettings::getInstance();
	if (!peerData
		|| !(peerData->isUser() || peerData->isBroadcast())
		|| !settings.filtersEnabled()) {
		return;
	}

	if (const auto user = peerData->asUser()) {
		if (user->isSelf()) {
			return;
		}
	}

	const auto realId = getDialogIdFromPeer(peerData);
	const auto shadowBanned = settings.isShadowBanned(realId);
	const auto toggleShadowBan = [=] {
		if (shadowBanned) {
			AyuSettings::getInstance().removeShadowBan(realId);
		} else {
			AyuSettings::getInstance().addShadowBan(realId);
		}
	};

	addCallback({
		.text = (shadowBanned
			? tr::ayu_FiltersQuickUnshadowBan(tr::now)
			: tr::ayu_FiltersQuickShadowBan(tr::now)),
		.handler = toggleShadowBan,
		.icon = shadowBanned ? &st::menuIconShowInChat : &st::menuIconStealth,
	});
}

void AddDeleteOwnMessagesAction(
		PeerData *peerData,
		Data::ForumTopic *topic,
		not_null<Window::SessionController*> sessionController,
		const Window::PeerMenuCallback &addCallback) {
	if (topic) {
		return;
	}
	if (const auto chat = peerData->asChat()) {
		if (!chat->amIn()) {
			return;
		}
	} else if (const auto channel = peerData->asChannel()) {
		if (!channel->isMegagroup() || !channel->amIn()) {
			return;
		}
	} else {
		return;
	}
	addCallback(
		tr::ayu_DeleteOwnMessages(tr::now),
		DeleteMyMessagesHandler(sessionController, peerData),
		&st::menuIconTTL);
}

void AddHistoryAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item) {
	if (item->hideEditedBadge()) {
		return;
	}

	const auto edited = item->Get<HistoryMessageEdited>();
	if (!edited) {
		return;
	}

	const auto has = AyuMessages::hasRevisions(item);
	if (!has) {
		return;
	}

	const auto history = item->history();
	const auto itemId = item->fullId();
	menu->addAction(tr::ayu_EditsHistoryMenuText(tr::now), [=] {
		if (const auto window = history->session().tryResolveWindow()) {
			window->showSection(
				std::make_shared<MessageHistory::SectionMemento>(
					history->peer,
					itemId,
					0));
		}
	}, &st::ayuEditsHistoryIcon);
}

void AddHideMessageAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item) {
	const auto &settings = AyuSettings::getInstance();
	if (!needToShowItem(settings.showHideMessageInContextMenu())) {
		return;
	}

	if (item->history()->peer->isSelf()) {
		return;
	}

	const auto history = item->history();
	const auto owner = &history->owner();
	const auto itemId = item->fullId();
	menu->addAction(tr::ayu_ContextHideMessage(tr::now), [=] {
		const auto item = owner->message(itemId);
		if (!item) {
			return;
		}
		const auto ids = owner->itemOrItsGroup(item);
		for (const auto &fullId : ids) {
			if (const auto current = owner->message(fullId)) {
				AyuState::hide(current);
				current->destroy();
			}
		}
		history->requestChatListMessage();
	}, &st::menuIconClear);
}

void AddUserMessagesAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item) {
	const auto &settings = AyuSettings::getInstance();
	if (!needToShowItem(settings.showUserMessagesInContextMenu())) {
		return;
	}

	if (!item->isHistoryEntry()) {
		return;
	}

	const auto history = item->history();
	const auto peer = history->peer;
	if (!peer->isChat() && !peer->isMegagroup()) {
		return;
	}
	const auto itemId = item->fullId();
	menu->addAction(tr::ayu_UserMessagesMenuText(tr::now), [=] {
		const auto item = history->owner().message(itemId);
		if (!item) {
			return;
		}
		if (const auto controller = history->session().tryResolveWindow()) {
			const auto topic = item->topic();
			const auto key = (topic && !peer->isUser())
				? Dialogs::Key{ topic }
				: Dialogs::Key{ history };
			controller->searchInChat(key, item->from());
		}
	}, &st::menuIconTTL);
}

void AddMessageDetailsAction(
		not_null<Ui::PopupMenu*> menu,
		HistoryItem *item) {
	const auto &settings = AyuSettings::getInstance();
	if (!needToShowItem(settings.showMessageDetailsInContextMenu())) {
		return;
	}

	if (item->isLocal()) {
		return;
	}

	const auto view = item->mainView();
	const auto forwarded = item->Get<HistoryMessageForwarded>();
	const auto views = item->Get<HistoryMessageViews>();
	const auto media = item->media();

	const auto isSticker = media
		&& media->document()
		&& media->document()->sticker();

	const auto emojiPacks = HistoryView::CollectEmojiPacks(
		item,
		HistoryView::EmojiPacksSource::Message);
	auto containsSingleCustomEmojiPack = emojiPacks.size() == 1;
	if (!containsSingleCustomEmojiPack && emojiPacks.size() > 1) {
		const auto author = emojiPacks.front().id >> 32;
		auto sameAuthor = true;
		for (const auto &pack : emojiPacks) {
			if (pack.id >> 32 != author) {
				sameAuthor = false;
				break;
			}
		}

		containsSingleCustomEmojiPack = sameAuthor;
	}

	const auto isForwarded = forwarded
		&& !forwarded->story
		&& forwarded->psaType.isEmpty();

	const auto messageId = QString::number(item->id.bare);
	const auto messageDate = base::unixtime::parse(item->date());
	const auto messageEditDate = base::unixtime::parse(
		view ? view->displayedEditDate() : TimeId(0));

	const auto messageForwardedDate = isForwarded
		? base::unixtime::parse(forwarded->originalDate)
		: QDateTime();

	const auto messageViews = (item->hasViews() && item->viewsCount() > 0)
		? QString::number(item->viewsCount())
		: QString();
	const auto messageForwards = (views && views->forwardsCount > 0)
		? QString::number(views->forwardsCount)
		: QString();

	const auto mediaSize = media ? getMediaSize(item) : QString();
	const auto mediaMime = media ? getMediaMime(item) : QString();
	const auto mediaName = media ? getMediaName(item) : QString();
	const auto mediaResolution = media ? getMediaResolution(item) : QString();
	const auto mediaBitrate = media ? getMediaBitrate(item) : QString();
	const auto mediaDC = media ? getMediaDC(item) : QString();

	const auto hasAnyPostField = !messageViews.isEmpty()
		|| !messageForwards.isEmpty();

	const auto hasAnyMediaField = !mediaSize.isEmpty()
		|| !mediaMime.isEmpty()
		|| !mediaName.isEmpty()
		|| !mediaResolution.isEmpty()
		|| !mediaBitrate.isEmpty()
		|| !mediaDC.isEmpty();

	const auto callback = Ui::Menu::CreateAddActionCallback(menu);

	callback(Window::PeerMenuCallback::Args{
		.text = tr::ayu_MessageDetailsPC(tr::now),
		.handler = nullptr,
		.icon = &st::menuIconInfo,
		.fillSubmenu = [&](not_null<Ui::PopupMenu*> menu2) {
			if (hasAnyPostField) {
				if (!messageViews.isEmpty()) {
					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::menuIconShowInChat,
						tr::ayu_MessageDetailsViewsPC(tr::now),
						messageViews));
				}

				if (!messageForwards.isEmpty()) {
					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::menuIconViewReplies,
						tr::ayu_MessageDetailsSharesPC(tr::now),
						messageForwards));
				}

				menu2->addSeparator();
			}

			menu2->addAction(Ui::ContextActionWithSubText(
				menu2->menu(),
				st::menuIconInfo,
				u"ID"_q,
				messageId));

			menu2->addAction(Ui::ContextActionWithSubText(
				menu2->menu(),
				st::menuIconSchedule,
				tr::ayu_MessageDetailsDatePC(tr::now),
				formatDateTime(messageDate)));

			if (view && view->displayedEditDate()) {
				menu2->addAction(Ui::ContextActionWithSubText(
					menu2->menu(),
					st::menuIconEdit,
					tr::ayu_MessageDetailsEditedDatePC(tr::now),
					formatDateTime(messageEditDate)));
			}

			if (isForwarded) {
				menu2->addAction(Ui::ContextActionWithSubText(
					menu2->menu(),
					st::menuIconTTL,
					tr::ayu_MessageDetailsForwardedDatePC(tr::now),
					formatDateTime(messageForwardedDate)));
			}

			if (media && hasAnyMediaField) {
				menu2->addSeparator();

				if (!mediaSize.isEmpty()) {
					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::menuIconDownload,
						tr::ayu_MessageDetailsFileSizePC(tr::now),
						mediaSize));
				}

				if (!mediaMime.isEmpty()) {
					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::menuIconShowAll,
						tr::ayu_MessageDetailsMimeTypePC(tr::now),
						mediaMime));
				}

				if (!mediaName.isEmpty()) {
					const auto shortified = (mediaName.length() > 20)
						? (u"…"_q + mediaName.right(20))
						: mediaName;

					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::ayuEditsHistoryIcon,
						tr::ayu_MessageDetailsFileNamePC(tr::now),
						shortified,
						[=] {
							QGuiApplication::clipboard()->setText(mediaName);
						}));
				}

				if (!mediaResolution.isEmpty()) {
					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::menuIconStats,
						tr::ayu_MessageDetailsResolutionPC(tr::now),
						mediaResolution));
				}

				if (!mediaBitrate.isEmpty()) {
					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::menuIconSoundOn,
						tr::ayu_MessageDetailsBitratePC(tr::now),
						mediaBitrate));
				}

				const auto detailsIndex = int(menu2->actions().size());
				requestMediaDetails(item, menu2, [=](
						const AyuMetadata::MediaDetails &details) {
					auto index = detailsIndex;
					if (!details.platform.isEmpty()) {
						menu2->insertAction(
							index++,
							Ui::ContextActionWithSubText(
								menu2->menu(),
								st::menuIconDevices,
								tr::ayu_MessageDetailsPlatformPC(tr::now),
								details.platform));
					}
					if (const auto location = details.location) {
						const auto latitude = QString::number(
							location->latitude,
							'f',
							6);
						const auto longitude = QString::number(
							location->longitude,
							'f',
							6);
						menu2->insertAction(
							index,
							Ui::ContextActionWithSubText(
								menu2->menu(),
								st::menuIconAddress,
								tr::ayu_MessageDetailsLocationPC(tr::now),
								latitude + u", "_q + longitude,
								[=] {
									File::OpenUrl(
										u"https://maps.google.com/?q=%1,%2"_q.arg(
											latitude,
											longitude));
								}));
					}
				});

				if (!mediaDC.isEmpty()) {
					menu2->addAction(Ui::ContextActionWithSubText(
						menu2->menu(),
						st::menuIconBoosts,
						tr::ayu_MessageDetailsDatacenterPC(tr::now),
						mediaDC));
				}

				if (isSticker) {
					const auto authorId = getUserIdFromPackId(
						media->document()->sticker()->set.id);

					if (authorId != 0) {
						menu2->addAction(Ui::ContextActionStickerAuthor(
							menu2->menu(),
							&item->history()->session(),
							authorId));
					}
				}
			}

			if (containsSingleCustomEmojiPack) {
				const auto authorId = getUserIdFromPackId(
					emojiPacks.front().id);

				if (authorId != 0) {
					menu2->addAction(Ui::ContextActionStickerAuthor(
						menu2->menu(),
						&item->history()->session(),
						authorId));
				}
			}
		},
	});
}

void AddRepeatMessageAction(
		not_null<Ui::PopupMenu*> menu,
		HistoryItem *item,
		HistoryView::Context context) {
	const auto &settings = AyuSettings::getInstance();
	if (!needToShowItem(settings.showRepeatMessageInContextMenu())) {
		return;
	}

	if (!item
		|| !item->isHistoryEntry()
		|| item->isService()
		|| item->isLocal()
		|| !item->allowsForward()
		|| item->id <= 0) {
		return;
	}

	const auto history = item->history();
	const auto peer = history->peer;
	if (!peer->isUser()
		&& !peer->isChat()
		&& !peer->isMegagroup()
		&& !peer->isGigagroup()) {
		return;
	}

	const auto itemId = item->fullId();
	const auto session = &history->session();

	menu->addAction(tr::ayu_RepeatMessage(tr::now), [=] {
		const auto currentItem = history->owner().message(itemId);
		if (!currentItem) {
			return;
		}

		const auto sendAs = (peer->isUser()
			|| peer->isChat()
			|| history->peer->isMonoforum())
			? nullptr
			: session->sendAsPeers().resolveChosen(peer).get();

		const auto inRepliesView = (context == HistoryView::Context::Replies);
		const auto replyTo = currentItem->replyTo();
		const auto hasReply = replyTo.messageId.msg != 0;
		const auto shiftPressed = base::IsShiftPressed();

		const auto useNoQuote = shiftPressed
			|| (inRepliesView && !history->peer->isForum());
		const auto preserveReply = inRepliesView
			? hasReply
			: (hasReply && shiftPressed);

		auto action = Api::SendAction(
			history,
			Api::SendOptions{ .sendAs = sendAs });
		if (history->peer->amMonoforumAdmin()) {
			action.replyTo.monoforumPeerId = currentItem->sublistPeerId();
		}
		action.clearDraft = false;
		action.fromOutsideChat = true;

		const auto repeatRich = currentItem->richPage() && session->premium();
		if (!useNoQuote || repeatRich) {
			applyGhostScheduling(session, action.options);
		}

		if (currentItem->topic()) {
			action.replyTo.topicRootId = currentItem->topicRootId();
		}

		if (preserveReply) {
			action.replyTo.messageId = replyTo.messageId;
		}

		if (useNoQuote) {
			if (repeatRich) {
				if (preserveReply) {
					crl::async([=] {
						AyuForward::forwardRichMessage(session, itemId, action);
					});
				} else {
					const auto forwardDraft = Data::ForwardDraft{
						.ids = MessageIdsList{ itemId },
						.options = Data::ForwardOptions::NoSenderNames,
					};
					auto resolvedDraft = history->resolveForwardDraft(
						forwardDraft);
					session->api().forwardMessages(
						std::move(resolvedDraft),
						action,
						[] {});
				}
			} else {
				auto message = ApiWrap::MessageToSend(action);
				const auto media = currentItem->media();
				if (!currentItem->originalText().text.isEmpty()) {
					message.textWithTags = {
						currentItem->originalText().text,
						TextUtilities::ConvertEntitiesToTextTags(
							currentItem->originalText().entities),
					};
				}
				if (!media || media->webpage()) {
					session->api().sendMessage(std::move(message));
				} else if (const auto photo = media->photo()) {
					Api::SendExistingPhoto(std::move(message), photo);
				} else if (const auto document = media->document()) {
					Api::SendExistingDocument(
						std::move(message),
						document);
				} else {
					const auto forwardDraft = Data::ForwardDraft{
						.ids = MessageIdsList{ itemId },
						.options = Data::ForwardOptions::NoSenderNames,
					};
					auto resolvedDraft = history->resolveForwardDraft(
						forwardDraft);
					session->api().forwardMessages(
						std::move(resolvedDraft),
						action,
						[] {});
				}
			}
		} else {
			const auto forwardDraft = Data::ForwardDraft{
				.ids = MessageIdsList{ itemId },
				.options = Data::ForwardOptions::PreserveInfo,
			};
			auto resolvedDraft = history->resolveForwardDraft(forwardDraft);

			if (AyuForward::isFullAyuForwardNeeded(currentItem)) {
				AyuForward::forwardMessages(
					session,
					{ action },
					resolvedDraft);
			} else if (AyuForward::isAyuForwardNeeded(currentItem)) {
				AyuForward::intelligentForward(
					session,
					{ action },
					resolvedDraft);
			} else {
				session->api().forwardMessages(
					std::move(resolvedDraft),
					action,
					[] {});
			}
		}
	}, &st::ayuRepeatMenuIcon);
}

void AddReadUntilAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item) {
	const auto group = item->history()->owner().groups().find(item);
	const auto readItem = group ? group->items.back().get() : item;
	if (!readItem->isHistoryEntry()
		|| readItem->isLocal()
		|| readItem->out()
		|| readItem->isDeleted()
		|| readItem->history()->peer->isSelf()) {
		return;
	}

	const auto &ghost = AyuSettings::ghost(&readItem->history()->session());
	if (ghost.sendReadMessages()) {
		return;
	}

	const auto history = readItem->history();
	const auto itemId = readItem->fullId();
	menu->addAction(tr::ayu_ReadUntilMenuText(tr::now), [=] {
		const auto readItem = history->owner().message(itemId);
		if (!readItem) {
			return;
		}
		readHistory(readItem);
		const auto media = readItem->media();
		if (media && media->ttlSeconds() <= 0 && !readItem->out()) {
			const auto ids = MTP_vector<MTPint>(1, MTP_int(readItem->id));
			auto &api = history->session().api();
			if (const auto channel = history->peer->asChannel()) {
				api.request(MTPchannels_ReadMessageContents(
					channel->inputChannel(),
					ids
				)).send();
			} else {
				api.request(MTPmessages_ReadMessageContents(
					ids
				)).done([=](const MTPmessages_AffectedMessages &result) {
					history->session().api().applyAffectedMessages(
						history->peer,
						result);
				}).send();
			}
			readItem->markContentsRead();
		}
	}, &st::menuIconShowInChat);
}

void AddBurnAction(not_null<Ui::PopupMenu*> menu, HistoryItem *item) {
	if (!item->media()
		|| item->media()->ttlSeconds() <= 0
		|| item->out()
		|| !item->hasUnreadMediaFlag()) {
		return;
	}

	const auto history = item->history();
	const auto itemId = item->fullId();
	menu->addAction(tr::ayu_ExpireMediaContextMenuText(tr::now), [=] {
		const auto ids = MTP_vector<MTPint>(1, MTP_int(itemId.msg));
		history->session().api().request(MTPmessages_ReadMessageContents(
			ids
		)).done([=](const MTPmessages_AffectedMessages &result) {
			history->session().api().applyAffectedMessages(
				history->peer,
				result);
			if (const auto item = history->owner().message(itemId)) {
				item->markContentsRead();
			}
		}).send();
	}, &st::ayuMenuIconTTLAny);
}

void AddCreateFilterAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		HistoryItem *item,
		const QString &selectedText) {
	const auto &settings = AyuSettings::getInstance();
	if (!needToShowItem(settings.showAddFilterInContextMenu())
		|| !settings.filtersEnabled()) {
		return;
	}

	if (!item || selectedText.isEmpty()) {
		return;
	}

	const auto dialogId = getDialogIdFromPeer(item->history()->peer);
	menu->addAction(tr::ayu_RegexFilterQuickAdd(tr::now), [=] {
		auto filter = RegexFilter();
		filter.text = selectedText.toStdString();
		filter.enabled = true;
		filter.caseInsensitive = true;
		filter.reversed = false;

		controller->show(Settings::RegexEditBox(
			std::move(filter),
			dialogId,
			true));
	}, &st::menuIconAddToFolder);
}

} // namespace AyuUi
