// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "api/api_common.h"
#include "ayu/data/entities.h"
#include "ayu/utils/metadata_parsers.h"
#include "ayu/utils/rc_manager.h"
#include "core/application.h"
#include "data/data_media_types.h"
#include "dialogs/dialogs_main_list.h"
#include "info/profile/info_profile_badge.h"

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace Api {
struct SendOptions;
} // namespace Api

namespace Ui {
class RpWidget;
struct PreparedList;
} // namespace Ui

using UsernameResolverCallback = Fn<void(const QString &, PeerData *)>;

class TimedCountDownLatch {
public:
	explicit TimedCountDownLatch(int count)
	: _count(count) {
	}

	TimedCountDownLatch(const TimedCountDownLatch &) = delete;
	TimedCountDownLatch &operator=(const TimedCountDownLatch &) = delete;

	void countDown() {
		std::unique_lock lock(_mutex);
		if (_count > 0) {
			_count--;
		}
		if (_count == 0) {
			_cv.notify_all();
		}
	}

	bool await(std::chrono::milliseconds timeout) {
		std::unique_lock lock(_mutex);
		if (_count == 0) {
			return true;
		}
		return _cv.wait_for(lock, timeout, [this] { return _count == 0; });
	}

private:
	std::mutex _mutex;
	std::condition_variable _cv;
	int _count = 0;

};

Main::Session *getSession(ID userId);
void dispatchToMainThread(const std::function<void()> &callback, int delay = 0);
ID getDialogIdFromPeer(not_null<PeerData*> peer);

ID getBareID(not_null<PeerData*> peer);

bool isExteraPeer(ID peerId);
bool isSupporterPeer(ID peerId);
bool isCustomBadgePeer(ID peerId);
CustomBadge getCustomBadge(ID peerId);

rpl::producer<Info::Profile::Badge::Content> ExteraBadgeTypeFromPeer(
	not_null<PeerData*> peer);
Fn<void()> badgeClickHandler(not_null<PeerData*> peer);

bool isMessageHidden(not_null<HistoryItem*> item);

void MarkAsReadChatList(not_null<Dialogs::MainList*> list);
void MarkAsReadThread(not_null<Data::Thread*> thread);

void markReadAfterAction(not_null<History*> history);
void readHistory(not_null<HistoryItem*> message);

QString formatDateTime(const QDateTime &date);
QString formatMessageTime(const QTime &time);

QString getDCName(int dc);

QString getMediaSize(not_null<HistoryItem*> message);
QString getMediaMime(not_null<HistoryItem*> message);
QString getMediaName(not_null<HistoryItem*> message);
QString getMediaResolution(not_null<HistoryItem*> message);
QString getMediaDC(not_null<HistoryItem*> message);
QString getMediaBitrate(not_null<HistoryItem*> message);
void requestMediaDetails(
	not_null<HistoryItem*> message,
	not_null<Ui::RpWidget*> owner,
	Fn<void(AyuMetadata::MediaDetails)> done);

QString getPeerDC(not_null<PeerData*> peer);

int getScheduleTime(int64 sumSize);

bool isMessageSavable(not_null<HistoryItem*> item);
[[nodiscard]] bool SaveDeletedMessage(not_null<HistoryItem*> item);

void searchUserById(
	ID userId,
	Main::Session *session,
	const UsernameResolverCallback &callback);
void searchChatById(
	ID chatId,
	Main::Session *session,
	const UsernameResolverCallback &callback);

ID getUserIdFromPackId(uint64 id);

TextWithTags extractText(not_null<HistoryItem*> item);
bool mediaDownloadable(const Data::Media *media);

TextWithEntities reverseLocalPremiumEmoji(
	const TextWithEntities &text,
	not_null<History*> history,
	bool isForQuote = false);
void applyLocalPremiumEmoji(TextWithEntities &text);

not_null<Main::Session*> currentSession();

PeerData *getPeerFromDialogId(ID id);
PeerData *getPeerFromDialogId(unsigned long long id);

QString filterZalgo(const QString &text);

bool prependPseudoReply(Api::MessageToSend &message);
bool prependPseudoReply(
	not_null<Main::Session*> session,
	not_null<History*> history,
	TextWithTags &caption,
	FullReplyTo &replyTo);
void prependAlbumPseudoReply(
	not_null<History*> history,
	Ui::PreparedList &list,
	FullReplyTo replyTo);

void getRegistrationDate(
	not_null<PeerData*> peer,
	Fn<void(TextWithEntities)> callback);

QString getBetterLinkPreview(const QString &url);

void applyGhostScheduling(
	not_null<Main::Session*> session,
	Api::SendOptions &options,
	int delaySeconds = 12);

void applyGhostScheduling(
	Api::SendAction &action,
	const QString &text = QString(),
	int delaySeconds = 12);
