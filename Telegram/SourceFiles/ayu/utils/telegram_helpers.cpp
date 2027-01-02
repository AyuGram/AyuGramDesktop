// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/utils/telegram_helpers.h"

#include "api/api_common.h"
#include "ayu/data/entities.h"
#include "ayu/data/messages_storage.h"
#include "ayu/features/filters/filters_controller.h"
#include "ayu/ui/boxes/donate_info_box.h"
#include "ayu/ui/toasts.h"
#include "ayu/utils/rc_manager.h"
#include "ayu/ayu_settings.h"
#include "ayu/ayu_state.h"
#include "ayu/ayu_worker.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/mime_type.h"
#include "data/components/ephemeral_messages.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/stickers/data_stickers.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_histories.h"
#include "data/data_peer_id.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_poll.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_streaming.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_unread_things.h"
#include "iv/iv_rich_page.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "media/streaming/media_streaming_loader.h"
#include "media/streaming/media_streaming_reader.h"
#include "storage/streamed_file_downloader.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/text/format_values.h"
#include "ui/text/text_entity.h"
#include "ui/toast/toast.h"
#include "ui/emoji_config.h"
#include "ui/rp_widget.h"
#include "window/window_controller.h"
#include "apiwrap.h"
#include "lang_auto.h"

#include "styles/style_ayu_styles.h"
#include "styles/style_info.h"

#include <atomic>
#include <functional>
#include <latch>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace {

constexpr auto kUsernameResolverBotId = 7424190611LL;
const auto kUsernameResolverBotUsername = u"tgdb_search_bot"_q;
const auto kUsernameResolverEmpty
	= u"Error, username or id invalid/not found."_q;

constexpr auto kRegDateBotId = 8083294286LL;
const auto kRegDateBotUsername = u"exteraAuthBot"_q;

constexpr auto kRegDateBotFallbackId = 6247153446LL;
const auto kRegDateBotFallbackUsername = u"ayugrambot"_q;

const auto kZalgoPattern = u"\\p{Mn}{3,}"
	u"|[\\x{202A}-\\x{202E}\\x{2066}-\\x{2069}\\x{200E}\\x{200F}\\x{061C}]"_q;

class BadgeToastIcon final : public Ui::RpWidget {
public:
	BadgeToastIcon(
		QWidget *parent,
		not_null<PeerData*> peer,
		Info::Profile::Badge::Content content);

private:
	void updateInnerGeometry();

	Info::Profile::Badge _badge;

};

BadgeToastIcon::BadgeToastIcon(
	QWidget *parent,
	not_null<PeerData*> peer,
	Info::Profile::Badge::Content content)
: Ui::RpWidget(parent)
, _badge(
	this,
	st::infoPeerBadge,
	&peer->session(),
	rpl::single(content),
	nullptr,
	[] { return false; },
	0,
	Info::Profile::BadgeType::Extera
		| Info::Profile::BadgeType::ExteraSupporter
		| Info::Profile::BadgeType::ExteraCustom) {
	setAttribute(Qt::WA_TransparentForMouseEvents);
	_badge.setOverrideStyle(&st::exteraBadgeToastBadge);
	_badge.updated() | rpl::on_next([=] {
		updateInnerGeometry();
	}, lifetime());
	updateInnerGeometry();
}

void BadgeToastIcon::updateInnerGeometry() {
	const auto widget = _badge.widget();
	const auto size = widget ? widget->size() : QSize();
	resize(size.width(), size.height());
	if (widget) {
		widget->moveToLeft(0, 0);
	}
}

[[nodiscard]] object_ptr<Ui::RpWidget> MakeBadgeToastIcon(
		not_null<PeerData*> peer,
		Info::Profile::Badge::Content content) {
	return (content.badge == Info::Profile::BadgeType::None)
		? object_ptr<Ui::RpWidget>(nullptr)
		: object_ptr<BadgeToastIcon>(nullptr, peer, content);
}

[[nodiscard]] QByteArray StreamedPrefix(const QByteArray &slice, int64 size) {
	if (slice.size() == size
		|| !(slice.size() % Media::Streaming::Loader::kPartSize)) {
		return slice;
	}
	const auto read = [&](qsizetype at) {
		auto result = uint32(0);
		if (at >= 0 && at + 4 <= slice.size()) {
			memcpy(&result, slice.constData() + at, 4);
		}
		return result;
	};
	auto result = QByteArray();
	for (auto at = qsizetype(4), i = qsizetype(0); i != read(0); ++i) {
		const auto offset = read(at);
		const auto length = qsizetype(read(at + 4));
		at += 8;
		if (offset != result.size() || !length || length > slice.size() - at) {
			break;
		}
		result.append(slice.constData() + at, length);
		at += length;
	}
	return result;
}

[[nodiscard]] QString BotResultText(const MTPBotInlineResult &result) {
	const auto message = result.match([](const auto &data) {
		return &data.vsend_message();
	});
	return message->match([](const MTPDbotInlineMessageText &data) {
		return qs(data.vmessage());
	}, [](const auto &) {
		return QString();
	});
}

} // namespace

Main::Session *getSession(ID userId) {
	if (!userId) {
		return nullptr;
	}
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			if (session->userId().bare == userId) {
				return session;
			}
		}
	}

	return nullptr;
}

void dispatchToMainThread(const std::function<void()> &callback, int delay) {
	crl::on_main([=] {
		if (delay > 0) {
			base::call_delayed(crl::time(delay), callback);
		} else {
			callback();
		}
	});
}

ID getDialogIdFromPeer(not_null<PeerData*> peer) {
	const auto peerId = getBareID(peer);
	return (peer->isChannel() || peer->isChat()) ? -peerId : peerId;
}

ID getBareID(not_null<PeerData*> peer) {
	return peer->id.value & PeerId::kChatTypeMask;
}

bool isExteraPeer(ID peerId) {
	const auto &manager = RCManager::getInstance();
	return manager.developers().contains(peerId)
		|| manager.channels().contains(peerId);
}

bool isSupporterPeer(ID peerId) {
	const auto &manager = RCManager::getInstance();
	return manager.supporters().contains(peerId)
		|| manager.supporterChannels().contains(peerId);
}

bool isCustomBadgePeer(ID peerId) {
	return RCManager::getInstance().supporterCustomBadges().contains(peerId);
}

CustomBadge getCustomBadge(ID peerId) {
	const auto &badges = RCManager::getInstance().supporterCustomBadges();
	const auto it = badges.find(peerId);
	return (it != badges.end()) ? it->second : CustomBadge();
}

[[nodiscard]] Info::Profile::Badge::Content ComputeExteraBadgeContent(
		not_null<PeerData*> peer) {
	if (isCustomBadgePeer(getBareID(peer))) {
		return Info::Profile::Badge::Content{
			.badge = Info::Profile::BadgeType::ExteraCustom,
			.emojiStatusId = getCustomBadge(getBareID(peer)).emojiStatusId,
		};
	} else if (isExteraPeer(getBareID(peer))) {
		return Info::Profile::Badge::Content{
			.badge = Info::Profile::BadgeType::Extera,
		};
	} else if (isSupporterPeer(getBareID(peer))) {
		return Info::Profile::Badge::Content{
			.badge = Info::Profile::BadgeType::ExteraSupporter,
		};
	}
	return {};
}

rpl::producer<Info::Profile::Badge::Content> ExteraBadgeTypeFromPeer(
		not_null<PeerData*> peer) {
	return rpl::single(ComputeExteraBadgeContent(peer));
}

Fn<void()> badgeClickHandler(not_null<PeerData*> peer) {
	return [=] {
		const auto badge = ComputeExteraBadgeContent(peer);
		const auto isCustomBadge = isCustomBadgePeer(getBareID(peer));
		const auto isExtera = isExteraPeer(getBareID(peer));
		const auto isSupporter = isSupporterPeer(getBareID(peer));
		const auto name = tr::marked(peer->name());

		auto text = tr::marked();
		if (isCustomBadge) {
			const auto custom = getCustomBadge(getBareID(peer));
			text = !custom.text.isEmpty()
				? tr::rich(custom.text)
				: isExtera
				? tr::ayu_DeveloperPopup(tr::now, lt_item, name, tr::rich)
				: tr::ayu_SupporterPopup(tr::now, lt_item, name, tr::rich);
		} else if (isExtera) {
			text = peer->isUser()
				? tr::ayu_DeveloperPopup(tr::now, lt_item, name, tr::rich)
				: tr::ayu_OfficialResourcePopup(
					tr::now,
					lt_item,
					name,
					tr::rich);
		} else if (isSupporter) {
			text = tr::ayu_SupporterPopup(tr::now, lt_item, name, tr::rich);
		} else {
			return;
		}

		auto config = Ui::Toast::Config{
			.text = text,
			.iconContent = MakeBadgeToastIcon(peer, badge),
			.st = &st::exteraBadgeToast,
			.adaptive = true,
			.duration = 3 * crl::time(1000),
		};
		if (badge.badge == Info::Profile::BadgeType::ExteraSupporter) {
			Ayu::Ui::ShowToastWithAction(
				std::move(config),
				tr::lng_collectible_learn_more(tr::now),
				[=] {
					const auto window = Core::App().activeWindow();
					const auto controller = window
						? window->sessionController()
						: nullptr;
					if (!controller) {
						return;
					}
					controller->show(Box(Ui::FillDonateInfoBox, controller));
					window->activate();
				});
		} else {
			Ui::Toast::Show(std::move(config));
		}
	};
}

bool isMessageHidden(const not_null<HistoryItem*> item) {
	if (AyuState::isHidden(item)) {
		return true;
	}

	return FiltersController::filtered(item);
}

void MarkAsReadChatList(not_null<Dialogs::MainList*> list) {
	auto mark = std::vector<not_null<History*>>();
	for (const auto &row : list->indexed()->all()) {
		if (const auto history = row->history()) {
			mark.push_back(history);
		}
	}
	ranges::for_each(mark, MarkAsReadThread);
}

void readMentions(base::weak_ptr<Data::Thread> weakThread) {
	const auto thread = weakThread.get();
	if (!thread) {
		return;
	}
	const auto peer = thread->peer();
	const auto topic = thread->asTopic();
	const auto rootId = topic ? topic->rootId() : 0;
	using Flag = MTPmessages_ReadMentions::Flag;
	peer->session().api().request(MTPmessages_ReadMentions(
		MTP_flags(rootId ? Flag::f_top_msg_id : Flag()),
		peer->input(),
		MTP_int(rootId)
	)).done([=](const MTPmessages_AffectedHistory &result) {
		const auto offset = peer->session().api().applyAffectedHistory(
			peer,
			result);
		if (offset > 0) {
			readMentions(weakThread);
		} else {
			peer->owner().history(peer)->clearUnreadMentionsFor(rootId);
		}
	}).send();
}

void readReactions(base::weak_ptr<Data::Thread> weakThread) {
	const auto thread = weakThread.get();
	if (!thread) {
		return;
	}
	const auto topic = thread->asTopic();
	const auto sublist = thread->asSublist();
	const auto hadSublist = (sublist != nullptr);
	const auto peer = thread->peer();
	const auto rootId = topic ? topic->rootId() : 0;
	using Flag = MTPmessages_ReadReactions::Flag;
	peer->session().api().request(MTPmessages_ReadReactions(
		MTP_flags((rootId ? Flag::f_top_msg_id : Flag(0))
			| (hadSublist ? Flag::f_saved_peer_id : Flag(0))),
		peer->input(),
		MTP_int(rootId),
		sublist ? sublist->sublistPeer()->input() : MTPInputPeer()
	)).done([=](const MTPmessages_AffectedHistory &result) {
		const auto offset = peer->session().api().applyAffectedHistory(
			peer,
			result);
		if (offset > 0) {
			readReactions(weakThread);
		} else if (!hadSublist || weakThread) {
			peer->owner().history(peer)->clearUnreadReactionsFor(
				rootId,
				weakThread ? weakThread->asSublist() : nullptr);
		}
	}).send();
}

void MarkAsReadThread(not_null<Data::Thread*> thread) {
	const auto readHistoryNative = [&](not_null<History*> history) {
		history->owner().histories().readInbox(history);
	};

	if (thread->chatListBadgesState().unread) {
		if (const auto forum = thread->asForum()) {
			forum->enumerateTopics([](not_null<Data::ForumTopic*> topic) {
				MarkAsReadThread(topic);
			});
		} else if (const auto topic = thread->asTopic()) {
			topic->readTillEnd();
		} else if (const auto history = thread->asHistory()) {
			readHistoryNative(history);
			if (const auto migrated = history->migrateSibling()) {
				readHistoryNative(migrated);
			}
		}
	}

	if (thread->unreadMentions().has()) {
		readMentions(base::make_weak(thread));
	}

	if (thread->unreadReactions().has()) {
		readReactions(base::make_weak(thread));
	}

	AyuWorker::markAsOnline(&thread->session());
}

void readHistory(not_null<HistoryItem*> message) {
	const auto history = message->history();
	const auto tillId = message->id;

	history->session().data().histories().sendRequest(
		history,
		Data::Histories::RequestType::ReadInbox,
		[=](Fn<void()> finish) {
			auto &api = history->session().api();
			if (const auto channel = history->peer->asChannel()) {
				return api.request(MTPchannels_ReadHistory(
					channel->inputChannel(),
					MTP_int(tillId)
				)).done([=] {
					AyuWorker::markAsOnline(&history->session());
					finish();
				}).fail(finish).send();
			}

			return api.request(MTPmessages_ReadHistory(
				history->peer->input(),
				MTP_int(tillId)
			)).done([=](const MTPmessages_AffectedMessages &result) {
				history->session().api().applyAffectedMessages(
					history->peer,
					result);
				AyuWorker::markAsOnline(&history->session());
				finish();
			}).fail(finish).send();
		});

	if (history->unreadMentions().has()) {
		readMentions(history->asThread());
	}

	if (history->unreadReactions().has()) {
		readReactions(history->asThread());
	}
}

void markReadAfterAction(not_null<History*> history) {
	const auto &ghost = AyuSettings::ghost(&history->session());
	if (ghost.sendReadMessages() || !ghost.markReadAfterAction()) {
		return;
	}
	if (const auto last = history->lastServerMessage()) {
		readHistory(last);
	}
}

QString getDCName(int dc) {
	const auto name = [&] {
		switch (dc) {
		case 1:
		case 3: return u"Miami FL, USA"_q;
		case 2:
		case 4: return u"Amsterdam, NL"_q;
		case 5: return u"Singapore, SG"_q;
		}
		return u"UNKNOWN"_q;
	};

	if (dc < 1) {
		return u"DC_UNKNOWN"_q;
	}

	return u"DC%1, %2"_q.arg(dc).arg(name());
}

QString getLocalizedAt() {
	return tr::lng_mediaview_date_time(
		tr::now,
		lt_date,
		QString(),
		lt_time,
		QString());
}

QString formatDateTime(const QDateTime &date) {
	const auto locale = QLocale::system();
	const auto datePart = locale.toString(date.date(), QLocale::ShortFormat);
	const auto timePart = locale.toString(date, u"HH:mm:ss"_q);

	return datePart + getLocalizedAt() + timePart;
}

QString formatMessageTime(const QTime &time) {
	const auto &settings = AyuSettings::getInstance();

	const auto shortFormat = QLocale().timeFormat(QLocale::ShortFormat);
	const auto format = !settings.showMessageSeconds()
		? shortFormat
		: shortFormat.contains(u"AP"_q)
		? u"h:mm:ss AP"_q
		: u"HH:mm:ss"_q;

	return QLocale().toString(time, format);
}

int64 getMediaSizeBytes(not_null<HistoryItem*> message) {
	if (!message->media()) {
		return -1;
	}

	const auto media = message->media();

	const auto document = media->document();
	const auto photo = media->photo();

	auto size = int64(-1);
	if (document) {
		// any file
		size = document->size;
	} else if (photo && photo->hasVideo()) {
		// video
		size = photo->videoByteSize(Data::PhotoSize::Large);
		if (size == 0) {
			size = photo->videoByteSize(Data::PhotoSize::Small);
		}
		if (size == 0) {
			size = photo->videoByteSize(Data::PhotoSize::Thumbnail);
		}
	} else if (photo && !photo->hasVideo()) {
		// photo
		size = photo->imageByteSize(Data::PhotoSize::Large);
		if (size == 0) {
			size = photo->imageByteSize(Data::PhotoSize::Small);
		}
		if (size == 0) {
			size = photo->imageByteSize(Data::PhotoSize::Thumbnail);
		}
	}

	return size;
}

QString getMediaSize(not_null<HistoryItem*> message) {
	const auto size = getMediaSizeBytes(message);

	if (size == -1) {
		return {};
	}

	return Ui::FormatSizeText(size);
}

QString getMediaMime(not_null<HistoryItem*> message) {
	if (!message->media()) {
		return {};
	}

	const auto media = message->media();

	const auto document = media->document();
	const auto photo = media->photo();

	if (document) {
		// any file
		return document->mimeString();
	} else if (photo && photo->hasVideo()) {
		// video
		return u"video/mp4"_q;
	} else if (photo && !photo->hasVideo()) {
		// photo
		return u"image/jpeg"_q;
	}

	return {};
}

QString getMediaName(not_null<HistoryItem*> message) {
	if (!message->media()) {
		return {};
	}

	const auto media = message->media();

	if (const auto document = media->document()) {
		return document->filename();
	}

	return {};
}

QString getMediaResolution(not_null<HistoryItem*> message) {
	if (!message->media()) {
		return {};
	}

	const auto media = message->media();

	const auto document = media->document();
	const auto photo = media->photo();

	const auto formatQSize = [=](QSize size) {
		if (size.isNull() || size.isEmpty() || !size.isValid()) {
			return QString();
		}

		return u"%1x%2"_q.arg(size.width()).arg(size.height());
	};

	if (document) {
		return formatQSize(document->dimensions);
	} else if (photo) {
		auto result = photo->size(Data::PhotoSize::Large);
		if (!result.has_value()) {
			result = photo->size(Data::PhotoSize::Small);
		}
		if (!result.has_value()) {
			result = photo->size(Data::PhotoSize::Thumbnail);
		}
		return result ? formatQSize(*result) : QString();
	}

	return {};
}

QString getMediaDC(not_null<HistoryItem*> message) {
	if (!message->media()) {
		return {};
	}

	const auto media = message->media();

	const auto document = media->document();
	const auto photo = media->photo();

	if (document) {
		return getDCName(document->getDC());
	} else if (photo) {
		return getDCName(photo->getDC());
	}

	return {};
}

QString getMediaBitrate(not_null<HistoryItem*> message) {
	const auto document = message->media()
		? message->media()->document()
		: nullptr;
	const auto duration = document ? document->duration() : crl::time(0);
	if (duration <= 0 || document->size <= 0) {
		return {};
	}
	return u"%1 kbps"_q.arg(document->size * 8 / duration);
}

void requestMediaDetails(
		not_null<HistoryItem*> message,
		not_null<Ui::RpWidget*> owner,
		Fn<void(AyuMetadata::MediaDetails)> done) {
	using Parser = AyuMetadata::MediaDetails(*)(const QByteArray&);
	const auto guard = QPointer<QObject>(owner.get());
	const auto finish = [=](AyuMetadata::MediaDetails details) {
		crl::on_main(guard, [=] { done(details); });
	};
	const auto media = message->media();
	const auto photo = media ? media->photo() : nullptr;
	const auto document = media ? media->document() : nullptr;
	if (photo) {
		const auto view = photo->activeMediaView();
		const auto bytes = view
			? view->imageBytes(Data::PhotoSize::Large)
			: QByteArray();
		if (!bytes.isEmpty()) {
			crl::async([=] {
				finish({ .platform = AyuMetadata::ParsePhoto(bytes).platform });
			});
		}
		return;
	}
	const auto parse = !document
		? Parser(nullptr)
		: document->isVoiceMessage()
		? &AyuMetadata::ParseVoice
		: document->isVideoMessage()
		? &AyuMetadata::ParseRoundVideo
		: document->isImage()
		? &AyuMetadata::ParsePhoto
		: nullptr;
	if (!parse) {
		return;
	}
	const auto view = document->activeMediaView();
	const auto bytes = view ? view->bytes() : QByteArray();
	const auto path = bytes.isEmpty() ? document->filepath(true) : QString();
	if (!bytes.isEmpty()) {
		crl::async([=] { finish(parse(bytes)); });
	} else if (!path.isEmpty()) {
		crl::async([=] {
			auto file = QFile(path);
			const auto size = file.size();
			const auto mapped = file.open(QIODevice::ReadOnly)
				? file.map(0, size)
				: nullptr;
			if (mapped) {
				finish(parse(QByteArray::fromRawData(
					reinterpret_cast<const char*>(mapped),
					size)));
			}
		});
	} else {
		const auto size = document->size;
		const auto found = std::make_shared<std::atomic<bool>>(false);
		const auto first = [=](AyuMetadata::MediaDetails details) {
			if ((!details.platform.isEmpty() || details.location)
				&& !found->exchange(true)) {
				finish(std::move(details));
			}
		};
		document->owner().cache().get(
			document->cacheKey(),
			[=](QByteArray &&data) { first(parse(data)); });
		const auto key = document->bigFileBaseCacheKey();
		if (key.valid()) {
			document->owner().cacheBigFile().get(key, [=](QByteArray &&slice) {
				first(parse(StreamedPrefix(slice, size)));
			});
		}
		auto reader = document->owner().streaming().sharedReader(
			document,
			message->fullId(),
			true);
		if (!reader || !reader->fullInCache()) {
			return;
		}
		const auto loader = owner->lifetime().make_state<
			Storage::StreamedFileDownloader>(
				&document->session(),
				document->id,
				document->getDC(),
				Data::FileOrigin(message->fullId()),
				document->cacheKey(),
				document->mediaKey(),
				std::move(reader),
				QString(),
				size,
				(document->isVoiceMessage()
					? AudioFileLocation
					: VideoFileLocation),
				(document->saveToCache()
					? LoadToCacheAsWell
					: LoadToFileOnly),
				LoadFromCloudOrLocal,
				false,
				document->cacheTag());
		loader->updates(
		) | rpl::on_next_error_done([] {
		}, [](FileLoader::Error) {
		}, [=] {
			const auto data = loader->bytes();
			crl::async([=] { first(parse(data)); });
		}, owner->lifetime());
		loader->start();
	}
}

QString getPeerDC(not_null<PeerData*> peer) {
	if (const auto statsDcId = peer->owner().statsDcId(peer)) {
		return getDCName(statsDcId);
	}

	if (peer->hasUserpic()) {
		const auto dc = v::match(
			peer->userpicLocation().file().data,
			[&](const StorageFileLocation &data) {
				return data.dcId();
			},
			[&](const WebFileLocation &) {
				// should't happen, but still
				// all webpages are on DC4
				return 4;
			},
			[&](const GeoPointLocation &) {
				// shouldn't happen naturally
				return 0;
			},
			[&](const AudioAlbumThumbLocation &) {
				// shouldn't happen naturally
				return 0;
			},
			[&](const PlainUrlLocation &) {
				// should't happen, but still
				// all webpages are on DC4
				return 4;
			},
			[&](const InMemoryLocation &) {
				// shouldn't happen naturally
				return 0;
			});

		if (dc > 0) {
			return getDCName(dc);
		}
	}

	return {};
}

int getScheduleTime(int64 sumSize) {
	const auto megabytes = sumSize / 1024.0 / 1024.0;
	return 12 + int(std::max(6.0, std::ceil(megabytes * 0.7))) + 1;
}

bool isMessageSavable(const not_null<HistoryItem*> item) {
	const auto &settings = AyuSettings::getInstance();

	if (!settings.saveDeletedMessages()) {
		return false;
	}

	if (const auto possiblyBot = item->history()->peer->asUser()) {
		return !possiblyBot->isBot() || settings.saveForBots();
	}
	return true;
}

bool SaveDeletedMessage(not_null<HistoryItem*> item) {
	if (!isMessageSavable(item)) {
		return false;
	}
	if (item->ttlDestroyAt() > 0) {
		item->applyTTL(0);
	}
	item->setDeleted();
	AyuMessages::addDeletedMessage(item);
	return true;
}

void resolvePeer(
	const QString &peerId,
	const QString &username,
	Main::Session *session,
	const UsernameResolverCallback &callback) {
	auto normalized = username.trimmed().toLower();
	if (normalized.isEmpty()) {
		callback(QString(), nullptr);
		return;
	}
	if (normalized.startsWith(u'@')) {
		normalized = normalized.mid(1);
	}

	if (normalized.isEmpty()) {
		callback(QString(), nullptr);
		return;
	}

	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(normalized),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		const auto &data = result.data();
		session->data().processUsers(data.vusers());
		session->data().processChats(data.vchats());
		const auto peer = session->data().peerLoaded(
			peerFromMTP(data.vpeer()));
		if (peer && QString::number(getBareID(peer)) == peerId) {
			callback(normalized, peer);
			return;
		}

		callback(normalized, nullptr);
	}).fail([=] {
		callback(QString(), nullptr);
	}).send();
}

void searchPeerInner(
		const QString &peerId,
		Main::Session *session,
		const UsernameResolverCallback &callback) {
	if (!session) {
		callback(QString(), nullptr);
		return;
	}

	const auto bot = session->data().userLoaded(kUsernameResolverBotId);
	if (!bot) {
		callback(QString(), nullptr);
		return;
	}

	session->api().request(MTPmessages_GetInlineBotResults(
		MTP_flags(0),
		bot->inputUser(),
		MTP_inputPeerEmpty(),
		MTPInputGeoPoint(),
		MTP_string(peerId),
		MTP_string()
	)).done([=](const MTPmessages_BotResults &result) {
		const auto &data = result.data();
		session->data().processUsers(data.vusers());

		for (const auto &item : data.vresults().v) {
			const auto text = BotResultText(item);
			if (text.isEmpty() || text.contains(kUsernameResolverEmpty)) {
				continue;
			}

			auto id = QString(); // 🆔
			auto title = QString(); // 🏷
			auto username = QString(); // 📧

			for (const auto &line : text.split('\n')) {
				const auto value = line.mid(line.indexOf(u": "_q) + 2);
				if (line.startsWith(u"🆔"_q)) {
					id = value.trimmed();
				} else if (line.startsWith(u"🏷"_q)) {
					title = value;
				} else if (line.startsWith(u"📧"_q)) {
					username = value;
				}
			}

			if (id.isEmpty() || id != peerId) {
				continue;
			}

			if (id.startsWith(u"-100"_q)) {
				id = id.mid(4);
			}

			if (!username.isEmpty()) {
				resolvePeer(
					id,
					username,
					session,
					[=](const QString &titleInner, PeerData *peer) {
						if (peer) {
							callback(titleInner, peer);
						} else {
							callback(title, nullptr);
						}
					});
				return;
			}

			if (!title.isEmpty()) {
				callback(title, nullptr);
				return;
			}
		}

		callback(QString(), nullptr);
	}).fail([=] {
		callback(QString(), nullptr);
	}).handleAllErrors().send();
}

void searchPeer(const QString &peerId, Main::Session *session, const UsernameResolverCallback &callback) {
	callback(QString(), nullptr);
	/*if (!session) {
		callback(QString(), nullptr);
		return;
	}

	if (session->data().userLoaded(kUsernameResolverBotId)) {
		searchPeerInner(peerId, session, callback);
	} else {
		resolvePeer(
			QString::number(kUsernameResolverBotId),
			kUsernameResolverBotUsername,
			session,
			[=](const QString &title, PeerData *data)
			{
				searchPeerInner(peerId, session, callback);
			});
	}*/
}

void searchUserById(
		ID userId,
		Main::Session *session,
		const UsernameResolverCallback &callback) {
	if (userId == 0 || !session) {
		callback(QString(), nullptr);
		return;
	}

	if (const auto userLoaded = session->data().userLoaded(userId)) {
		callback(userLoaded->username(), userLoaded);
		return;
	}

	searchPeer(
		QString::number(userId),
		session,
		[=](const QString &title, PeerData *data) {
			if (const auto user = data ? data->asUser() : nullptr) {
				if (user->accessHash()) {
					callback(title, user);
					return;
				}
			}
			callback(QString(), nullptr);
		});
}

void searchChatById(
		ID chatId,
		Main::Session *session,
		const UsernameResolverCallback &callback) {
	if (chatId == 0 || !session) {
		callback(QString(), nullptr);
		return;
	}

	if (const auto channelLoaded = session->data().channelLoaded(chatId)) {
		callback(channelLoaded->username(), channelLoaded);
		return;
	}

	if (const auto chatLoaded = session->data().chatLoaded(chatId)) {
		callback(chatLoaded->username(), chatLoaded);
		return;
	}

	searchPeer(
		u"-100"_q + QString::number(chatId),
		session,
		[=](const QString &title, PeerData *data) {
			if (data && (data->isChat() || data->isChannel())) {
				callback(title, data);
			} else {
				callback(QString(), nullptr);
			}
		});
}

ID getUserIdFromPackId(uint64 id) {
	// https://github.com/TDesktop-x64/tdesktop/pull/218/commits/844e5f0ab116e7639cfc79633a68afe8fdcbc463
	auto ownerId = id >> 32;
	if ((id >> 16 & 0xff) == 0x3f) {
		ownerId |= 0x80000000;
	}
	if (id >> 24 & 0xff) {
		ownerId += 0x100000000;
	}

	return ownerId;
}

TextWithTags extractText(not_null<HistoryItem*> item) {
	auto result = TextWithTags();

	auto text = QString();
	if (const auto media = item->media()) {
		if (const auto poll = media->poll()) {
			text.append("\xF0\x9F\x93\x8A ") // 📊
				.append(poll->question.text).append("\n");
			for (const auto &answer : poll->answers) {
				text.append("• ").append(answer.text.text).append("\n");
			}
		}
	}

	result.tags = TextUtilities::ConvertEntitiesToTextTags(
		item->originalText().entities);
	result.text = text.isEmpty() ? item->originalText().text : text;
	return result;
}

bool mediaDownloadable(const Data::Media *media) {
	return media
		&& !media->webpage()
		&& !media->poll()
		&& !media->game()
		&& !media->invoice()
		&& !media->location()
		&& !media->paper()
		&& !media->giveawayStart()
		&& !media->giveawayResults()
		&& !media->sharedContact()
		&& !media->call();
}

static bool hasPrivateCommand(
		not_null<History*> history,
		const QString &text) {
	auto trimmed = TextWithEntities{ text };
	TextUtilities::Trim(trimmed);
	return history->session().ephemeralMessages().hasEphemeralCommand(
		history->peer,
		trimmed.text);
}

static bool prependPseudoReplyImpl(
		not_null<Main::Session*> session,
		not_null<History*> history,
		TextWithTags &textWithTags,
		FullReplyTo &replyTo) {
	if (!replyTo) {
		return false;
	}
	const auto replyItem = session->data().message(replyTo.messageId);
	if (!replyItem || !replyItem->isDeleted()) {
		return false;
	}
	if (hasPrivateCommand(history, textWithTags.text)) {
		return true; // a quote before the command would make it public
	}
	const auto shortify = [&](const QString &text, int maxLength) {
		if (text.isEmpty() || text.length() < maxLength) {
			return text;
		}
		return text.left(maxLength - 1) + QChar(8230); // …
	};
	const auto shiftEntities = [&](
			QVector<TextWithTags::Tag> &tags,
			int offset) {
		if (tags.isEmpty() || !offset) {
			return;
		}
		for (auto &tag : tags) {
			tag.offset += offset;
		}
	};

	const auto from = replyItem->from();
	auto name = QString();
	if (!history->peer->isUser()
		|| replyItem->history()->peer != history->peer) {
		name = from->name();
	}

	auto msgText = !replyTo.quote.empty()
		? replyTo.quote.text
		: (replyTo.richQuote && !replyTo.richQuote->text.empty())
		? replyTo.richQuote->text.text
		: replyItem->originalText().text;
	if (msgText.isEmpty()) {
		msgText = replyItem->notificationText().text;
	}
	const auto shortifiedText = shortify(msgText, 100);

	const auto prefix = name.isEmpty()
		? shortifiedText
		: (name + u'\n' + shortifiedText);

	if (textWithTags.empty()) {
		textWithTags.text = prefix;
	} else {
		textWithTags.text.prepend(prefix + u'\n');
	}
	const auto prefixLength = prefix.length()
		+ ((textWithTags.text.length() > prefix.length()) ? 1 : 0);

	shiftEntities(textWithTags.tags, prefixLength);

	auto newEntities = EntitiesInText();
	const auto nameLength = int(name.length());

	newEntities.push_back(EntityInText{
		EntityType::Blockquote,
		0,
		int(prefix.length()),
		{}
	});

	if (nameLength > 0) {
		newEntities.push_back(EntityInText{
			EntityType::Bold,
			0,
			nameLength,
			QString()
		});

		if (const auto user = from->asUser()) {
			if (const auto accessHash = user->accessHash()) {
				const auto mentionData = u"%1.%2:%3"_q
					.arg(user->id.value)
					.arg(accessHash)
					.arg(session->userId().bare);

				newEntities.push_back(EntityInText{
					EntityType::MentionName,
					0,
					nameLength,
					mentionData
				});
			}
		}
	}

	const auto newTags = TextUtilities::ConvertEntitiesToTextTags(newEntities);
	textWithTags.tags.append(newTags);

	return true;
}

bool prependPseudoReply(Api::MessageToSend &message) {
	if (!message.action.history) {
		return false;
	}
	return prependPseudoReplyImpl(
		&message.action.history->session(),
		message.action.history,
		message.textWithTags,
		message.action.replyTo);
}

bool prependPseudoReply(
		not_null<Main::Session*> session,
		not_null<History*> history,
		TextWithTags &caption,
		FullReplyTo &replyTo) {
	return prependPseudoReplyImpl(session, history, caption, replyTo);
}

void prependAlbumPseudoReply(
		not_null<History*> history,
		Ui::PreparedList &list,
		FullReplyTo replyTo) {
	if (list.files.empty()) {
		return;
	}
	const auto i = ranges::find_if(list.files, [](const auto &file) {
		return !file.caption.empty();
	});
	auto &carrier = (i != end(list.files)) ? *i : list.files.front();
	prependPseudoReplyImpl(
		&history->session(),
		history,
		carrier.caption,
		replyTo);
}

TextWithEntities reverseLocalPremiumEmoji(
		const TextWithEntities &text,
		not_null<History*> history,
		bool isForQuote) {
	if (text.empty()) {
		return text;
	}

	const auto channel = history->peer->asChannel();
	const auto hasCustomEmoji = channel
		&& channel->mgInfo
		&& channel->mgInfo->emojiSet.id;
	const auto sets = hasCustomEmoji && channel
		? &channel->owner().stickers().sets()
		: nullptr;
	const auto set = sets
		? sets->find(channel->mgInfo->emojiSet.id)
		: decltype(sets->cend()){};
	const auto premium = (history->owner().session().user()->flags()
		& UserDataFlag::Premium);
	const auto emojiAllowed = [=](const EntityInText &entity) {
		if (!sets || set == sets->cend()) {
			return false;
		}
		const auto emojiId = Data::ParseCustomEmojiData(entity.data());
		if (!emojiId) {
			return false;
		}
		const auto &emojiMap = set->second->emoji;
		for (const auto &[emoji, documents] : emojiMap) {
			for (const auto &document : documents) {
				if (document->id == emojiId) {
					return true;
				}
			}
		}
		return false;
	};

	auto result = text;
	for (auto &entity : result.entities) {
		if (entity.type() != EntityType::CustomEmoji) {
			continue;
		}
		const auto shouldConvert = entity.isLocal()
			? (isForQuote
				|| (!history->peer->isSelf()
					&& !premium
					&& !emojiAllowed(entity)))
			: (!isForQuote
				&& !history->peer->isSelf()
				&& !premium
				&& !emojiAllowed(entity));
		if (shouldConvert) {
			entity = EntityInText(
				EntityType::CustomUrl,
				entity.offset(),
				entity.length(),
				u"tg://emoji?id="_q + entity.data());
		}
	}
	return result;
}

void applyLocalPremiumEmoji(TextWithEntities &text) {
	static const auto kLocalPremiumEmojiRegex = QRegularExpression(
		u"^tg://emoji\\?id=(\\d+)$"_q);

	for (auto &entity : text.entities) {
		if (entity.type() == EntityType::CustomUrl) {
			const auto match = kLocalPremiumEmojiRegex.match(entity.data());
			if (match.hasMatch()) {
				const auto entityText = text.text.mid(
					entity.offset(),
					entity.length());
				auto emojiLength = 0;
				const auto emoji = Ui::Emoji::Find(entityText, &emojiLength);
				if (emoji && emojiLength == entityText.size()) {
					const auto emojiId = match.captured(1);
					auto ok = false;
					emojiId.toULongLong(&ok);
					if (ok) {
						entity = EntityInText(
							EntityType::CustomEmoji,
							entity.offset(),
							entity.length(),
							emojiId);
						entity.setLocal();
					}
				}
			}
		}
	}
}

not_null<Main::Session*> currentSession() {
	return &Core::App().domain().active().session();
}

template<typename T>
PeerData *getPeerFromDialogId(T id) {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			const auto &data = session->data();
			if (const auto user = data.userLoaded(id)) {
				return user;
			} else if (const auto channel = data.channelLoaded(id)) {
				return channel;
			} else if (const auto chat = data.chatLoaded(id)) {
				return chat;
			}
		}
	}

	return nullptr;
}

PeerData *getPeerFromDialogId(ID id) {
	return getPeerFromDialogId<ID>(id);
}

PeerData *getPeerFromDialogId(unsigned long long id) {
	return getPeerFromDialogId<unsigned long long>(id);
}

QString filterZalgo(const QString &text) {
	static const auto regex = QRegularExpression(
		kZalgoPattern,
		QRegularExpression::UseUnicodePropertiesOption);

	auto match = regex.match(text);
	if (!match.hasMatch()) {
		return text;
	}

	auto output = QString();
	output.reserve(text.length());
	auto lastEnd = qsizetype(0);

	auto it = regex.globalMatch(text);
	while (it.hasNext()) {
		match = it.next();
		output.append(text.mid(lastEnd, match.capturedStart() - lastEnd));
		output.append(QString(match.capturedLength(), QChar(0x2060)));
		lastEnd = match.capturedEnd();
	}
	output.append(text.mid(lastEnd));

	return output;
}

namespace {

[[nodiscard]] TextWithEntities RegistrationDateText(
		const QString &flag,
		bool isSelf,
		const TextWithEntities &name,
		const TextWithEntities &date) {
	if (flag == u"EXACT"_q || flag == u"INTERPOLATED"_q) {
		return isSelf
			? tr::ayu_CreationDateSelfApproximately(
				tr::now,
				lt_item,
				date,
				tr::rich)
			: tr::ayu_CreationDateUserApproximately(
				tr::now,
				lt_item1,
				name,
				lt_item2,
				date,
				tr::rich);
	} else if (flag == u"LT"_q) {
		return isSelf
			? tr::ayu_CreationDateSelfEarlier(
				tr::now,
				lt_item,
				date,
				tr::rich)
			: tr::ayu_CreationDateUserEarlier(
				tr::now,
				lt_item1,
				name,
				lt_item2,
				date,
				tr::rich);
	} else if (flag == u"ET"_q) {
		return isSelf
			? tr::ayu_CreationDateSelfLater(
				tr::now,
				lt_item,
				date,
				tr::rich)
			: tr::ayu_CreationDateUserLater(
				tr::now,
				lt_item1,
				name,
				lt_item2,
				date,
				tr::rich);
	}
	return tr::marked();
}

void getUserRegistrationDateInner(
		not_null<UserData*> user,
		ID botId,
		Fn<void(TextWithEntities)> callback) {
	const auto session = &user->session();
	const auto userId = getBareID(user);
	const auto userName = tr::marked(user->name());
	const auto isSelf = user->isSelf();

	const auto bot = session->data().userLoaded(botId);
	if (!bot) {
		callback(tr::marked());
		return;
	}

	session->api().request(MTPmessages_GetInlineBotResults(
		MTP_flags(0),
		bot->inputUser(),
		MTP_inputPeerEmpty(),
		MTPInputGeoPoint(),
		MTP_string(u"regdate "_q + QString::number(userId)),
		MTP_string()
	)).done([=](const MTPmessages_BotResults &result) {
		const auto &data = result.data();
		session->data().processUsers(data.vusers());

		for (const auto &item : data.vresults().v) {
			const auto text = BotResultText(item);
			if (text.isEmpty() || text == u"failed"_q) {
				continue;
			}

			const auto json = QJsonDocument::fromJson(text.toUtf8());
			if (!json.isObject()) {
				continue;
			}

			const auto object = json.object();
			const auto flag = object.value(u"flag"_q).toString();
			const auto parsedDate = QDate::fromString(
				object.value(u"date"_q).toString(),
				u"dd.MM.yyyy"_q);
			const auto date = tr::marked(langDayOfMonthFull(parsedDate));
			callback(RegistrationDateText(flag, isSelf, userName, date));
			return;
		}

		callback(tr::marked());
	}).fail([=] {
		callback(tr::marked());
	}).handleAllErrors().send();
}

void getUserRegistrationDate(
		not_null<UserData*> user,
		Fn<void(TextWithEntities)> callback) {
	const auto session = &user->session();
	const auto selfId = getDialogIdFromPeer(session->user());
	const auto isSupporter = isSupporterPeer(selfId) || isExteraPeer(selfId);

	const auto botId = isSupporter ? kRegDateBotId : kRegDateBotFallbackId;
	const auto botUsername = isSupporter
		? kRegDateBotUsername
		: kRegDateBotFallbackUsername;

	if (session->data().userLoaded(botId)) {
		getUserRegistrationDateInner(user, botId, callback);
	} else {
		resolvePeer(
			QString::number(botId),
			botUsername,
			session,
			[=](const QString &, PeerData *) {
				getUserRegistrationDateInner(user, botId, callback);
			});
	}
}

[[nodiscard]] TextWithEntities ChatDateText(
		not_null<PeerData*> peer,
		TimeId date,
		bool joined) {
	if (!date) {
		return tr::marked();
	}
	const auto name = tr::marked(peer->name());
	const auto formatted = tr::marked(
		langDayOfMonthFull(base::unixtime::parse(date).date()));
	return joined
		? tr::ayu_JoinDateChat(
			tr::now,
			lt_item1,
			name,
			lt_item2,
			formatted,
			tr::rich)
		: tr::ayu_CreationDateChat(
			tr::now,
			lt_item1,
			name,
			lt_item2,
			formatted,
			tr::rich);
}

} // namespace

void getRegistrationDate(
		not_null<PeerData*> peer,
		Fn<void(TextWithEntities)> callback) {
	if (!callback) {
		return;
	} else if (const auto user = peer->asUser()) {
		if (AyuSettings::getInstance().reduceNetworkActivity()) {
			callback(tr::marked());
			return;
		}
		getUserRegistrationDate(user, callback);
	} else if (const auto channel = peer->asChannel()) {
		callback(channel->inviteDate
			? ChatDateText(channel, channel->inviteDate, true)
			: ChatDateText(channel, channel->date, false));
	} else if (const auto chat = peer->asChat()) {
		callback(ChatDateText(chat, chat->date, false));
	} else {
		callback(tr::marked());
	}
}

QString getBetterLinkPreview(const QString &url) {
	const auto &settings = AyuSettings::getInstance();
	if (!settings.improveLinkPreviews()) {
		return url;
	}

	auto parsed = QUrl(url);
	if (!parsed.isValid() || parsed.host().isEmpty()) {
		return url;
	}

	auto host = parsed.host().toLower();

	if (host == u"twitter.com"_q || host == u"x.com"_q) {
		parsed.setHost(u"fixupx.com"_q);
	} else if (host == u"tiktok.com"_q || host.endsWith(u".tiktok.com"_q)) {
		host.replace(u"tiktok.com"_q, u"kktiktok.com"_q);
		parsed.setHost(host);
	} else if (host == u"reddit.com"_q || host == u"www.reddit.com"_q) {
		parsed.setHost(u"vxreddit.com"_q);
	} else if (host == u"instagram.com"_q || host == u"www.instagram.com"_q) {
		parsed.setHost(u"kkclip.com"_q);
	} else if (host == u"pixiv.net"_q || host == u"www.pixiv.net"_q) {
		parsed.setHost(u"phixiv.net"_q);
	} else {
		return url;
	}

	return parsed.toString();
}

void applyGhostScheduling(
		not_null<Main::Session*> session,
		Api::SendOptions &options,
		int delaySeconds) {
	if (options.welcomeTemplate) {
		return;
	}
	const auto &ghost = AyuSettings::ghost(session);
	if (ghost.isUseScheduledMessages() && !options.scheduled) {
		const auto delay = Core::App().settings().proxy().isEnabled()
			? (delaySeconds * 6 + 4) / 5 //ceil(delaySeconds * 1.2)
			: delaySeconds;
		options.scheduled = base::unixtime::now() + delay;
	}
}

void applyGhostScheduling(
		Api::SendAction &action,
		const QString &text,
		int delaySeconds) {
	const auto history = action.history;
	const auto session = &history->session();
	const auto replyTo = action.replyTo.messageId
		? session->data().message(action.replyTo.messageId)
		: nullptr;
	if ((replyTo && replyTo->isEphemeral())
		|| hasPrivateCommand(history, text)) {
		return;
	}
	applyGhostScheduling(session, action.options, delaySeconds);
}
