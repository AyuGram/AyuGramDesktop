// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/message_history/history_inner.h"

#include "api/api_attached_stickers.h"
#include "apiwrap.h"
#include "ayu/data/ayu_database.h"
#include "ayu/data/messages_storage.h"
#include "ayu/features/forward/ayu_forward.h"
#include "ayu/ui/message_history/history_section.h"
#include "ayu/utils/telegram_helpers.h"
#include "base/platform/base_platform_info.h"
#include "base/qt/qt_common_adapters.h"
#include "base/qt/qt_key_modifiers.h"
#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "boxes/peers/edit_participant_box.h"
#include "boxes/sticker_set_box.h"
#include "boxes/translate_box.h"
#include "chat_helpers/message_field.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/file_utilities.h"
#include "crl/crl_async.h"
#include "data/data_changes.h"
#include "data/data_chat_participant_status.h"
#include "data/data_cloud_file.h"
#include "data/data_document.h"
#include "data/data_drafts.h"
#include "data/data_file_click_handler.h"
#include "data/data_file_origin.h"
#include "data/data_forum_topic.h"
#include "data/data_media_types.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/view/media/history_view_media.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_selection_modifier.h"
#include "history/view/history_view_touch_speed.h"
#include "history/view/history_view_service_message.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/history_item_text.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwidget.h"
#include "mainwindow.h"
#include "ui/boxes/confirm_box.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/effects/path_shift_gradient.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/popup_menu.h"
#include "ui/inactive_press.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "window/window_adaptive.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

#include <QtGui/QClipboard>
#include <QtWidgets/QApplication>

namespace MessageHistory {
namespace {

constexpr auto kScrollDateHideTimeout = crl::time(1000);
constexpr auto kScrollDateHideOnDayCrossingTimeout = crl::time(3000);
constexpr auto kMessagesFirstPage = 20;
constexpr auto kMessagesPerPage = 30;
constexpr auto kClearUserpicsAfter = 50;

} // namespace

template<InnerWidget::EnumItemsDirection direction, typename Method>
void InnerWidget::enumerateItems(Method method) {
	constexpr auto TopToBottom = (direction == EnumItemsDirection::TopToBottom);

	// No displayed messages in this history.
	if (_items.empty()) {
		return;
	}
	if (_visibleBottom <= _itemsTop || _itemsTop + _itemsHeight <= _visibleTop) {
		return;
	}

	auto begin = std::rbegin(_items), end = std::rend(_items);
	auto from = TopToBottom
		? std::lower_bound(begin, end, _visibleTop, [this](
				auto &elem,
				int top) {
			return this->itemTop(elem) + elem->height() <= top;
		})
		: std::upper_bound(begin, end, _visibleBottom, [this](
				int bottom,
				auto &elem) {
			return this->itemTop(elem) + elem->height() >= bottom;
		});
	auto wasEnd = (from == end);
	if (wasEnd) {
		--from;
	}
	if (TopToBottom) {
		Assert(itemTop(from->get()) + from->get()->height() > _visibleTop);
	} else {
		Assert(itemTop(from->get()) < _visibleBottom);
	}

	while (true) {
		auto item = from->get();
		auto itemtop = itemTop(item);
		auto itembottom = itemtop + item->height();

		// Binary search should've skipped all the items that are above / below the visible area.
		if (TopToBottom) {
			Assert(itembottom > _visibleTop);
		} else {
			Assert(itemtop < _visibleBottom);
		}

		if (!method(item, itemtop, itembottom)) {
			return;
		}

		// Skip all the items that are below / above the visible area.
		if (TopToBottom) {
			if (itembottom >= _visibleBottom) {
				return;
			}
		} else {
			if (itemtop <= _visibleTop) {
				return;
			}
		}

		if (TopToBottom) {
			if (++from == end) {
				break;
			}
		} else {
			if (from == begin) {
				break;
			}
			--from;
		}
	}
}

template<typename Method>
void InnerWidget::enumerateUserpics(Method method) {
	// Find and remember the top of an attached messages pack
	// -1 means we didn't find an attached to next message yet.
	auto lowestAttachedItemTop = -1;

	auto userpicCallback = [&](
			not_null<Element*> view,
			int itemtop,
			int itembottom) {
		// Skip all service messages.
		if (view->data()->isService()) {
			return true;
		}

		if (lowestAttachedItemTop < 0 && view->isAttachedToNext()) {
			lowestAttachedItemTop = itemtop + view->marginTop();
		}

		// Call method on a userpic for all messages that have it and for those who are not showing it
		// because of their attachment to the next message if they are bottom-most visible.
		if (view->displayFromPhoto() || (view->hasFromPhoto() && itembottom >= _visibleBottom)) {
			if (lowestAttachedItemTop < 0) {
				lowestAttachedItemTop = itemtop + view->marginTop();
			}
			// Attach userpic to the bottom of the visible area with the same margin as the last message.
			const auto userpicMinBottomSkip = st::historyPaddingBottom
				+ st::msgMargin.bottom();
			auto userpicBottom = std::min(
				itembottom - view->marginBottom(),
				_visibleBottom - userpicMinBottomSkip);

			// Do not let the userpic go above the attached messages pack top line.
			userpicBottom = std::max(
				userpicBottom,
				lowestAttachedItemTop + st::msgPhotoSize);

			// Call the template callback function that was passed
			// and return if it finished everything it needed.
			if (!method(view, userpicBottom - st::msgPhotoSize)) {
				return false;
			}
		}

		// Forget the found top of the pack, search for the next one from scratch.
		if (!view->isAttachedToNext()) {
			lowestAttachedItemTop = -1;
		}

		return true;
	};

	enumerateItems<EnumItemsDirection::TopToBottom>(userpicCallback);
}

template<typename Method>
void InnerWidget::enumerateDates(Method method) {
	// Find and remember the bottom of an single-day messages pack
	// -1 means we didn't find a same-day with previous message yet.
	auto lowestInOneDayItemBottom = -1;

	auto dateCallback = [&](
			not_null<Element*> view,
			int itemtop,
			int itembottom) {
		const auto item = view->data();
		if (lowestInOneDayItemBottom < 0 && view->isInOneDayWithPrevious()) {
			lowestInOneDayItemBottom = itembottom - view->marginBottom();
		}

		// Call method on a date for all messages that have it and for those who are not showing it
		// because they are in a one day together with the previous message if they are top-most visible.
		if (view->displayDate() || (!item->isEmpty() && itemtop <= _visibleTop)) {
			if (lowestInOneDayItemBottom < 0) {
				lowestInOneDayItemBottom = itembottom - view->marginBottom();
			}
			// Attach date to the top of the visible area with the same margin as it has in service message.
			auto dateTop = std::max(itemtop, _visibleTop)
				+ st::msgServiceMargin.top();

			// Do not let the date go below the single-day messages pack bottom line.
			const auto dateHeight = st::msgServicePadding.bottom()
				+ st::msgServiceFont->height
				+ st::msgServicePadding.top();
			dateTop = std::min(dateTop, lowestInOneDayItemBottom - dateHeight);

			// Call the template callback function that was passed
			// and return if it finished everything it needed.
			if (!method(view, itemtop, dateTop)) {
				return false;
			}
		}

		// Forget the found bottom of the pack, search for the next one from scratch.
		if (!view->isInOneDayWithPrevious()) {
			lowestInOneDayItemBottom = -1;
		}

		return true;
	};

	enumerateItems<EnumItemsDirection::BottomToTop>(dateCallback);
}

InnerWidget::InnerWidget(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	FullMsgId itemId,
	ID topicId)
: RpWidget(parent)
, _controller(controller)
, _peer(peer)
, _itemId(itemId)
, _topicId(topicId)
, _history(peer->owner().history(peer))
, _api(&_peer->session().mtp())
, _pathGradient(HistoryView::MakePathShiftGradient(
	controller->chatStyle(),
	[=] { update(); }))
, _scrollDateCheck([=] { scrollDateCheck(); })
, _emptyText(
	st::historyAdminLogEmptyWidth
	- st::historyAdminLogEmptyPadding.left()
	- st::historyAdminLogEmptyPadding.left()) {
	Window::ChatThemeValueFromPeer(
		controller,
		peer
	) | rpl::on_next([=](std::shared_ptr<Ui::ChatTheme> &&theme) {
		_theme = std::move(theme);
		controller->setChatStyleTheme(_theme);
	}, lifetime());

	setAttribute(Qt::WA_AcceptTouchEvents);
	setMouseTracking(true);
	_touchSelectTimer.setCallback([=] { onTouchSelect(); });
	_touchScrollTimer.setCallback([=] { onTouchScrollTimer(); });
	_scrollDateHideTimer.setCallback([=] { scrollDateHideByTimer(); });
	session().downloaderTaskFinished(
	) | rpl::on_next([=] { update(); }, lifetime());
	session().data().viewRepaintRequest(
	) | rpl::on_next([=](Data::RequestViewRepaint data) {
		if (myView(data.view)) {
			repaintItem(data.view);
		}
	}, lifetime());
	session().data().viewResizeRequest(
	) | rpl::on_next([=](auto view) {
		if (myView(view)) {
			resizeItem(view);
		}
	}, lifetime());
	session().data().itemViewRefreshRequest(
	) | rpl::on_next([=](auto item) {
		if (const auto view = viewForItem(item)) {
			refreshItem(view);
		}
	}, lifetime());
	session().data().viewLayoutChanged(
	) | rpl::on_next([=](auto view) {
		if (myView(view) && view->isUnderCursor()) {
			updateSelected();
		}
	}, lifetime());
	session().data().itemDataChanges(
	) | rpl::on_next([=](not_null<HistoryItem*> item) {
		if (const auto view = viewForItem(item)) {
			view->itemDataChanged();
		}
	}, lifetime());
	session().data().itemVisibilityQueries(
	) | rpl::filter([=](
			const Data::Session::ItemVisibilityQuery &query) {
		return (_history == query.item->history()) && isVisible();
	}) | rpl::on_next([=](
			const Data::Session::ItemVisibilityQuery &query) {
		if (const auto view = viewForItem(query.item)) {
			auto top = itemTop(view);
			if ((!query.view || (query.view == view))
				&& top >= 0
				&& top + view->height() > _visibleTop
				&& top < _visibleBottom) {
				*query.isVisible = true;
			}
		}
	}, lifetime());

	_selectScroll.scrolls(
	) | rpl::on_next([=](int d) {
		_scrollToSignal.fire_copy(_visibleTop + d);
		mouseActionUpdate(_mousePosition);
	}, lifetime());

	controller->adaptive().chatWideValue(
	) | rpl::on_next([=](bool wide) {
		if (_isChatWide != wide) {
			_isChatWide = wide;
			_itemsWidth = 0;
			if (!_items.empty()) {
				updateSize();
			}
		}
	}, lifetime());

	updateEmptyText();
}

Main::Session &InnerWidget::session() const {
	return _controller->session();
}

rpl::producer<int> InnerWidget::scrollToSignal() const {
	return _scrollToSignal.events();
}

void InnerWidget::visibleTopBottomUpdated(
	int visibleTop,
	int visibleBottom) {
	auto scrolledUp = (visibleTop < _visibleTop);
	_visibleTop = visibleTop;
	_visibleBottom = visibleBottom;

	// Unload userpics.
	if (_userpics.size() > kClearUserpicsAfter) {
		_userpicsCache = std::move(_userpics);
	}

	updateVisibleTopItem();
	checkPreloadMore();
	if (scrolledUp) {
		_scrollDateAfterDayCrossing = false;
		_scrollDateCheck.call();
	} else {
		scrollDateCheckDownward();
	}
	_controller->floatPlayerAreaUpdated();
	session().data().itemVisibilitiesUpdated();
}

void InnerWidget::updateVisibleTopItem() {
	if (_visibleBottom == height()) {
		_visibleTopItem = nullptr;
	} else {
		auto begin = std::rbegin(_items), end = std::rend(_items);
		auto from = std::lower_bound(begin, end, _visibleTop, [this](
				auto &&elem,
				int top) {
			return this->itemTop(elem) + elem->height() <= top;
		});
		if (from != end) {
			_visibleTopItem = *from;
			_visibleTopFromItem = _visibleTop - _visibleTopItem->y();
		} else {
			_visibleTopItem = nullptr;
			_visibleTopFromItem = _visibleTop;
		}
	}
}

bool InnerWidget::displayScrollDate() const {
	return (_visibleTop <= height() - 2 * (_visibleBottom - _visibleTop));
}

void InnerWidget::scrollDateCheck() {
	if (!_visibleTopItem) {
		_scrollDateLastItem = nullptr;
		_scrollDateLastItemTop = 0;
		scrollDateHide();
	} else if (_visibleTopItem != _scrollDateLastItem
		|| _visibleTopFromItem != _scrollDateLastItemTop) {
		// Show scroll date only if it is not the initial onScroll() event (with empty _scrollDateLastItem).
		if (_scrollDateLastItem && !_scrollDateShown) {
			toggleScrollDateShown();
		}
		_scrollDateLastItem = _visibleTopItem;
		_scrollDateLastItemTop = _visibleTopFromItem;
		_scrollDateHideTimer.callOnce(kScrollDateHideTimeout);
	}
}

void InnerWidget::scrollDateCheckDownward() {
	const auto previousDay = _scrollDateLastItem
		? _scrollDateLastItem->dateTime().date()
		: QDate();
	const auto currentDay = _visibleTopItem
		? _visibleTopItem->dateTime().date()
		: QDate();
	const auto crossedDay = previousDay.isValid()
		&& currentDay.isValid()
		&& (previousDay != currentDay);
	_scrollDateLastItem = _visibleTopItem;
	_scrollDateLastItemTop = _visibleTopFromItem;
	if (crossedDay) {
		if (!_scrollDateShown) {
			toggleScrollDateShown();
		}
		_scrollDateAfterDayCrossing = true;
		_scrollDateHideTimer.callOnce(kScrollDateHideOnDayCrossingTimeout);
	} else if (!_scrollDateAfterDayCrossing) {
		scrollDateHideByTimer();
	}
}

void InnerWidget::scrollDateHideByTimer() {
	_scrollDateHideTimer.cancel();
	_scrollDateAfterDayCrossing = false;
	scrollDateHide();
}

void InnerWidget::scrollDateHide() {
	if (_scrollDateShown) {
		toggleScrollDateShown();
	}
}

void InnerWidget::toggleScrollDateShown() {
	_scrollDateShown = !_scrollDateShown;
	const auto from = _scrollDateShown ? 0. : 1.;
	const auto to = _scrollDateShown ? 1. : 0.;
	_scrollDateOpacity.start(
		[=] { repaintScrollDateCallback(); },
		from,
		to,
		st::historyDateFadeDuration);
}

void InnerWidget::repaintScrollDateCallback() {
	const auto updateTop = _visibleTop;
	const auto updateHeight = st::msgServiceMargin.top()
		+ st::msgServicePadding.top()
		+ st::msgServiceFont->height
		+ st::msgServicePadding.bottom();
	update(0, updateTop, width(), updateHeight);
}

void InnerWidget::checkPreloadMore() {
	const auto visibleHeight = _visibleBottom - _visibleTop;
	if (_visibleTop + PreloadHeightsCount * visibleHeight > height()) {
		preloadMore(Direction::Down);
	}
	if (_visibleTop < PreloadHeightsCount * visibleHeight) {
		preloadMore(Direction::Up);
	}
}

void InnerWidget::updateEmptyText() {
	// auto text = !_searchQuery.isEmpty()
	// 	? tr::lng_admin_log_no_results_title(tr::now)
	// 	: tr::lng_search_messages_none(tr::now);
	_emptyText.setMarkedText(
		st::defaultTextStyle,
		tr::lng_search_messages_none(tr::now, tr::semibold));
}

QString InnerWidget::tooltipText() const {
	if (_mouseCursorState == CursorState::Date
		&& _mouseAction == MouseAction::None) {
		if (const auto view = Element::Hovered()) {
			auto dateText = HistoryView::DateTooltipText(view);

			const auto sentIt = _itemDates.find(view->data());
			if (sentIt != end(_itemDates)) {
				dateText += '\n' + tr::lng_sent_date(
					tr::now,
					lt_date,
					QLocale().toString(
						base::unixtime::parse(sentIt->second),
						QLocale::LongFormat));
			}
			return dateText;
		}
	} else if (_mouseCursorState == CursorState::Forwarded
		&& _mouseAction == MouseAction::None) {
		if (const auto view = Element::Hovered()) {
			const auto item = view->data();
			if (const auto forwarded = item->Get<HistoryMessageForwarded>()) {
				return forwarded->text.toString();
			}
		}
	} else if (const auto lnk = ClickHandler::getActive()) {
		return lnk->tooltip();
	}
	return QString();
}

QPoint InnerWidget::tooltipPos() const {
	return _mousePosition;
}

bool InnerWidget::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

HistoryView::Context InnerWidget::elementContext() {
	return HistoryView::Context::AdminLog;
}

bool InnerWidget::elementUnderCursor(
	not_null<const HistoryView::Element*> view) {
	return (Element::Hovered() == view);
}

HistoryView::SelectionModeResult InnerWidget::elementInSelectionMode(
		const HistoryView::Element *view) {
	return inSelectionMode();
}

bool InnerWidget::elementIntersectsRange(
	not_null<const Element*> view,
	int from,
	int till) {
	Expects(view->delegate() == this);

	const auto top = itemTop(view);
	const auto bottom = top + view->height();
	return (top < till && bottom > from);
}

void InnerWidget::elementStartStickerLoop(not_null<const Element*> view) {
}

void InnerWidget::elementShowPollResults(
	not_null<PollData*> poll,
	FullMsgId context) {
}

void InnerWidget::elementShowAddPollOption(
	not_null<Element*> view,
	not_null<PollData*> poll,
	FullMsgId context,
	QRect optionRect) {
}

void InnerWidget::elementSubmitAddPollOption(FullMsgId context) {
}

void InnerWidget::elementOpenPhoto(
	not_null<PhotoData*> photo,
	FullMsgId context) {
	_controller->openPhoto(photo, {context});
}

void InnerWidget::elementOpenDocument(
	not_null<DocumentData*> document,
	FullMsgId context,
	bool showInMediaView) {
	_controller->openDocument(document, showInMediaView, {context});
}

bool InnerWidget::elementScrollToLocalY(
		not_null<const Element*> view,
		int localTop) {
	const auto currentScrollHeight = _visibleBottom - _visibleTop;
	const auto wanted = std::max(
		std::min(itemTop(view) + localTop, height() - currentScrollHeight),
		0);
	if (wanted != _visibleTop) {
		_scrollToSignal.fire_copy(wanted);
	}
	return true;
}

void InnerWidget::elementCancelUpload(const FullMsgId &context) {
	if (const auto item = session().data().message(context)) {
		_controller->cancelUploadLayer(item);
	}
}

void InnerWidget::elementShowTooltip(
	const TextWithEntities &text,
	Fn<void()> hiddenCallback) {
}

void InnerWidget::elementShowHiddenSenderTooltip(
		FullMsgId itemId,
		const TextWithEntities &text) {
	_controller->showToast(TextWithEntities(text));
}

bool InnerWidget::elementAnimationsPaused() {
	return _controller->isGifPausedAtLeastFor(Window::GifPauseReason::Any);
}

bool InnerWidget::elementHideReply(not_null<const Element*> view) {
	return true;
}

bool InnerWidget::elementShownUnread(not_null<const Element*> view) {
	return false;
}

void InnerWidget::elementSendBotCommand(
	const QString &command,
	const FullMsgId &context) {
}

void InnerWidget::elementSearchInList(
	const QString &query,
	const FullMsgId &context) {
}

void InnerWidget::elementHandleViaClick(not_null<UserData*> bot) {
}

HistoryView::ElementChatMode InnerWidget::elementChatMode() {
	using Mode = HistoryView::ElementChatMode;
	return _isChatWide ? Mode::Wide : Mode::Default;
}

not_null<Ui::PathShiftGradient*> InnerWidget::elementPathShiftGradient() {
	return _pathGradient.get();
}

void InnerWidget::elementReplyTo(const FullReplyTo &to) {
}

void InnerWidget::elementStartInteraction(not_null<const Element*> view) {
}

void InnerWidget::elementStartPremium(
	not_null<const HistoryView::Element*> view,
	HistoryView::Element *replacing) {
}

void InnerWidget::elementCancelPremium(not_null<const Element*> view) {
}

void InnerWidget::elementStartEffect(
	not_null<const Element*> view,
	Element *replacing) {
}

QString InnerWidget::elementAuthorRank(not_null<const Element*> view) {
	return {};
}

bool InnerWidget::elementHideTopicButton(not_null<const Element*> view) {
	return false;
}

HistoryView::GramReadLine *InnerWidget::elementGramReadLine() {
	return nullptr;
}

void InnerWidget::saveState(not_null<SectionMemento*> memento) {
	++_loadRequestNum;
	_loadingUp = _loadingDown = false;
	clearSelected();
	clearViewPointers();
	if (!_itemId) {
		memento->setItems({}, {}, {}, false, true);
		memento->setSearchQuery(base::take(_searchQuery));
		_items.clear();
		_messageIds.clear();
		_itemIds.clear();
		_itemsByData.clear();
		_upLoaded = false;
		_downLoaded = true;
		return;
	}

	for (auto &item : _items) {
		item.clearView();
	}
	memento->setItems(
		base::take(_items),
		base::take(_messageIds),
		base::take(_itemIds),
		_upLoaded,
		_downLoaded);
	memento->setSearchQuery(base::take(_searchQuery));
	_itemsByData.clear();
	_upLoaded = _downLoaded = true; // Don't load or handle anything anymore.
}

void InnerWidget::restoreState(not_null<SectionMemento*> memento) {
	clearSelected();
	clearViewPointers();
	if (!_itemId) {
		++_loadRequestNum;
		_loadingUp = _loadingDown = false;
		_items.clear();
		_messageIds.clear();
		_itemIds.clear();
		_itemsByData.clear();
		_itemDates.clear();
		_upLoaded = false;
		_downLoaded = true;
		_searchQuery = memento->takeSearchQuery();
		updateMinMaxIds();
		updateEmptyText();
		updateSize();
		preloadMore(Direction::Up);
		return;
	}

	_items.clear();
	auto items = memento->takeItems();
	for (auto &item : items) {
		item.refreshView(this);
		_itemsByData.emplace(item->data(), item.get());
	}
	_items = std::move(items);
	_messageIds = memento->takeMessageIds();
	_itemIds = memento->takeItemIds();
	_upLoaded = memento->upLoaded();
	_downLoaded = memento->downLoaded();
	_searchQuery = memento->takeSearchQuery();
	updateMinMaxIds();
	updateSize();
}

void InnerWidget::clearViewPointers() {
	mouseActionCancel();
	_selectedItem = nullptr;
	_visibleTopItem = nullptr;
	_scrollDateLastItem = nullptr;
	Element::ClearGlobal();
}

void InnerWidget::applySearch(const QString &query) {
	if (_itemId) {
		return;
	}
	if (_searchQuery != query) {
		++_loadRequestNum;
		_loadingUp = false;
		_loadingDown = false;

		_searchQuery = query;
		_upLoaded = false;
		_downLoaded = true;
		clearSelected();
		clearViewPointers();
		_items.clear();
		_messageIds.clear();
		_itemIds.clear();
		_itemsByData.clear();
		_itemDates.clear();
		updateMinMaxIds();
		updateEmptyText();
		updateSize();
		preloadMore(Direction::Up);
	}
}

void InnerWidget::preloadMore(Direction direction) {
	auto &loadedFlag = (direction == Direction::Up) ? _upLoaded : _downLoaded;
	auto &loadingFlag = (direction == Direction::Up) ? _loadingUp : _loadingDown;

	if (loadedFlag || loadingFlag) {
		return;
	}
	const auto item = editedItem();
	if (_itemId && !item) {
		loadedFlag = true;
		return;
	}

	loadingFlag = true;

	const auto maxId = (direction == Direction::Up) ? _minId : 0;
	const auto minId = (direction == Direction::Up) ? 0 : _maxId;
	const auto perPage = _items.empty() ? kMessagesFirstPage : kMessagesPerPage;

	const auto reqNum = ++_loadRequestNum;

	const auto userId = ID(session().userId().bare & PeerId::kChatTypeMask);
	const auto dialogId = getDialogIdFromPeer(
		item ? item->history()->peer : _peer);
	const auto edited = (item != nullptr);
	const auto editedId = item ? ID(item->id.bare) : ID();
	const auto topicId = _topicId;
	const auto searchQuery = _searchQuery.toStdString();

	const auto weak = base::make_weak(this);

	crl::async([=] {
		auto messages = std::vector<AyuMessageBase>();
		if (edited) {
			const auto list = AyuDatabase::getEditedMessages(
				userId,
				dialogId,
				editedId,
				minId,
				maxId,
				perPage);
			messages.assign(list.begin(), list.end());
		} else {
			const auto list = AyuDatabase::getDeletedMessages(
				userId,
				dialogId,
				topicId,
				minId,
				maxId,
				perPage,
				searchQuery);
			messages.assign(list.begin(), list.end());
		}

		crl::on_main([=, messages = std::move(messages)] {
			if (!weak || reqNum != _loadRequestNum) {
				return;
			}
			auto &loadingFlagRef = (direction == Direction::Up)
				? _loadingUp
				: _loadingDown;
			loadingFlagRef = false;

			addMessages(direction, messages);
		});
	});
}

void InnerWidget::addMessages(
		Direction direction,
		const std::vector<AyuMessageBase> &messages) {
	const auto up = (direction == Direction::Up);
	if (messages.empty()) {
		(up ? _upLoaded : _downLoaded) = true;
		update();
		return;
	}

	// When loading items up we just add them to the back of the _items vector.
	// When loading items down we add them to a new vector and copy _items after them.
	auto newItemsForDownDirection = std::vector<OwnedItem>();
	const auto oldItemsCount = _items.size();
	auto &addToItems = up ? _items : newItemsForDownDirection;
	addToItems.reserve(oldItemsCount + messages.size() * 2);

	for (const auto &message : messages) {
		const auto id = _itemId
			? message.fakeId // viewing edited history
			: ID(message.messageId); // viewing deleted messages
		if (_messageIds.find(id) != _messageIds.end()) {
			continue;
		}
		auto count = 0;
		const auto addOne = [&](
				OwnedItem item,
				TimeId sentDate,
				MsgId realId) {
			if (sentDate) {
				_itemDates.emplace(item->data(), sentDate);
			}
			_messageIds.emplace(id);
			_itemIds.emplace(item->data(), id);
			_itemsByData.emplace(item->data(), item.get());
			addToItems.push_back(std::move(item));
			++count;
		};
		GenerateItems(
			this,
			_history,
			message,
			addOne);
		if (count > 1) {
			// Reverse the inner order of the added messages, because we load messages
			// from bottom to top but inside one message they go from top to bottom.
			const auto full = addToItems.size();
			const auto from = full - count;
			for (auto i = 0, toReverse = count / 2; i != toReverse; ++i) {
				std::swap(addToItems[from + i], addToItems[full - i - 1]);
			}
		}
	}
	const auto newItemsCount = _items.size()
		+ (up ? 0 : newItemsForDownDirection.size());
	if (newItemsCount != oldItemsCount) {
		if (!up) {
			for (auto &item : _items) {
				newItemsForDownDirection.push_back(std::move(item));
			}
			_items = std::move(newItemsForDownDirection);
		}
		updateMinMaxIds();
		itemsAdded(direction, newItemsCount - oldItemsCount);
	}
	update();
}

void InnerWidget::updateMinMaxIds() {
	if (_messageIds.empty()) {
		_maxId = _minId = 0;
	} else {
		_maxId = *_messageIds.rbegin();
		_minId = *_messageIds.begin();
		if (_minId == 1) {
			_upLoaded = true;
		}
	}
}

void InnerWidget::itemsAdded(Direction direction, int addedCount) {
	Expects(addedCount >= 0);
	const auto up = (direction == Direction::Up);
	const auto checkFrom = up
		? (_items.size() - addedCount)
		: 1; // Should be ": 0", but zero is skipped anyway.
	const auto checkTo = up ? (_items.size() + 1) : (addedCount + 1);
	for (auto i = checkFrom; i != checkTo; ++i) {
		if (i > 0) {
			const auto view = _items[i - 1].get();
			if (i < _items.size()) {
				const auto previous = _items[i].get();
				view->setDisplayDate(
					view->dateTime().date() != previous->dateTime().date());
				const auto attach = view->computeIsAttachToPrevious(previous);
				view->setAttachToPrevious(attach, previous);
				previous->setAttachToNext(attach, view);
			} else {
				view->setDisplayDate(true);
			}
		}
	}
	updateSize();
}

void InnerWidget::updateSize() {
	RpWidget::resizeToWidth(width());
	restoreScrollPosition();
	updateVisibleTopItem();
	checkPreloadMore();
}

int InnerWidget::resizeGetHeight(int newWidth) {
	update();

	const auto resizeAllItems = (_itemsWidth != newWidth);
	auto newHeight = 0;
	for (const auto &item : ranges::views::reverse(_items)) {
		item->setY(newHeight);
		if (item->pendingResize() || resizeAllItems) {
			newHeight += item->resizeGetHeight(newWidth);
		} else {
			newHeight += item->height();
		}
	}
	_itemsWidth = newWidth;
	_itemsHeight = newHeight;
	_itemsTop = (_minHeight > _itemsHeight + st::historyPaddingBottom)
		? (_minHeight - _itemsHeight - st::historyPaddingBottom)
		: 0;
	return _itemsTop + _itemsHeight + st::historyPaddingBottom;
}

void InnerWidget::restoreScrollPosition() {
	const auto newVisibleTop = _visibleTopItem
		? (itemTop(_visibleTopItem) + _visibleTopFromItem)
		: ScrollMax;
	_scrollToSignal.fire_copy(newVisibleTop);
}

void InnerWidget::paintEvent(QPaintEvent *e) {
	if (_controller->contentOverlapped(this, e)) {
		return;
	}

	const auto guard = gsl::finally([&] { _userpicsCache.clear(); });

	QPainter p(this);

	const auto clip = e->rect();
	auto context = _controller->preparePaintContext({
		.theme = _theme.get(),
		.clip = clip,
		.visibleAreaPositionGlobal = mapToGlobal(QPoint(0, _visibleTop)),
		.visibleAreaTop = _visibleTop,
		.visibleAreaWidth = width(),
	});
	if (_items.empty() && _upLoaded && _downLoaded) {
		paintEmpty(p, context.st);
	} else {
		_pathGradient->startFrame(
			0,
			width(),
			std::min(st::msgMaxWidth / 2, width() / 2));

		auto begin = std::rbegin(_items), end = std::rend(_items);
		auto from = std::lower_bound(begin, end, clip.top(), [this](
				auto &elem,
				int top) {
			return this->itemTop(elem) + elem->height() <= top;
		});
		auto to = std::lower_bound(begin, end, clip.top() + clip.height(), [this](
				auto &elem,
				int bottom) {
			return this->itemTop(elem) < bottom;
		});
		if (from != end) {
			auto top = itemTop(from->get());
			context.translate(0, -top);
			p.translate(0, top);
			for (auto i = from; i != to; ++i) {
				const auto view = i->get();
				context.outbg = view->hasOutLayout();
				context.selection = itemRenderSelection(view);
				context.fullMessageSelected = (context.selection == FullSelection);
				context.messageSelection = (!context.fullMessageSelected
					&& (view == _selectedItem)
					&& !_selectedTextSelection.empty())
					? &_selectedTextSelection
					: nullptr;
				view->draw(p, context);

				const auto height = view->height();
				top += height;
				context.translate(0, -height);
				p.translate(0, height);
			}
			context.translate(0, top);
			p.translate(0, -top);

			enumerateUserpics([&](not_null<Element*> view, int userpicTop) {
				// stop the enumeration if the userpic is below the painted rect
				if (userpicTop >= clip.top() + clip.height()) {
					return false;
				}

				// paint the userpic if it intersects the painted rect
				if (userpicTop + st::msgPhotoSize > clip.top()) {
					const auto from = view->data()->from();
					from->paintUserpicLeft(
						p,
						_userpics[from],
						st::historyPhotoLeft,
						userpicTop,
						view->width(),
						st::msgPhotoSize);
				}
				return true;
			});

			const auto dateHeight = st::msgServicePadding.bottom()
				+ st::msgServiceFont->height
				+ st::msgServicePadding.top();
			const auto scrollDateOpacity = _scrollDateOpacity.value(
				_scrollDateShown ? 1. : 0.);
			enumerateDates([&](
					not_null<Element*> view,
					int itemtop,
					int dateTop) {
				// stop the enumeration if the date is above the painted rect
				if (dateTop + dateHeight <= clip.top()) {
					return false;
				}

				const auto displayDate = view->displayDate();
				auto dateInPlace = displayDate;
				if (dateInPlace) {
					const auto correctDateTop = itemtop + st::msgServiceMargin.top();
					dateInPlace = (dateTop < correctDateTop + dateHeight);
				}
				//bool noFloatingDate = (item->date.date() == lastDate && displayDate);
				//if (noFloatingDate) {
				//	if (itemtop < showFloatingBefore) {
				//		noFloatingDate = false;
				//	}
				//}

				// paint the date if it intersects the painted rect
				if (dateTop < clip.top() + clip.height()) {
					auto opacity = (dateInPlace/* || noFloatingDate*/) ? 1. : scrollDateOpacity;
					if (opacity > 0.) {
						p.setOpacity(opacity);
						const auto dateY = /*noFloatingDate ? itemtop :*/
							(dateTop - st::msgServiceMargin.top());
						const auto width = view->width();
						if (const auto date = view->Get<HistoryView::DateBadge>()) {
							date->paint(p, context.st, dateY, width, _isChatWide);
						} else {
							HistoryView::ServiceMessagePainter::PaintDate(
								p,
								context.st,
								view->dateTime(),
								dateY,
								width,
								_isChatWide);
						}
					}
				}
				return true;
			});
		}
	}
}

HistoryView::Element *InnerWidget::viewForItem(const HistoryItem *item) {
	if (item && !_beingDestroyed) {
		const auto i = _itemsByData.find(item);
		if (i != _itemsByData.end()) {
			return i->second;
		}
	}
	return nullptr;
}

bool InnerWidget::myView(not_null<const Element*> view) const {
	return !_beingDestroyed
		&& !_items.empty()
		&& (view->delegate().get() == this);
}

void InnerWidget::paintEmpty(QPainter &p, not_null<const Ui::ChatStyle*> st) {
	const auto &padding = st::historyAdminLogEmptyPadding;
	const auto rectWidth = st::historyAdminLogEmptyWidth;
	const auto innerWidth = rectWidth - padding.left() - padding.right();
	const auto rectHeight = padding.top()
		+ _emptyText.countHeight(innerWidth)
		+ padding.bottom();
	const auto rect = QRect(
		(width() - rectWidth) / 2,
		(height() - rectHeight) / 3,
		rectWidth,
		rectHeight);
	HistoryView::ServiceMessagePainter::PaintBubble(p, st, rect);

	p.setPen(st->msgServiceFg());
	_emptyText.draw(
		p,
		rect.x() + padding.left(),
		rect.y() + padding.top(),
		innerWidth,
		style::al_top);
}

TextForMimeData InnerWidget::getSelectedText() const {
	if (!hasSelectedItems()) {
		return _selectedItem
			? _selectedItem->selectedText(_selectedTextSelection)
			: TextForMimeData();
	}
	auto entries = std::vector<HistorySelectedTextEntry>();
	for (const auto &itemId : getSelectedIds()) {
		if (const auto item = session().data().message(itemId)) {
			entries.push_back({ item });
		}
	}
	return HistorySelectedItemsTextParts(
		entries,
		entries.size() > 1).composed();
}

void InnerWidget::keyPressEvent(QKeyEvent *e) {
	if (e->key() == Qt::Key_Escape) {
		if (hasSelectedItems()) {
			clearSelected();
		} else {
			_controller->showBackFromStack();
		}
	} else if ((e == QKeySequence::Delete || e->key() == Qt::Key_Backspace)
		&& hasSelectedItems()) {
		confirmDeleteSelected();
	} else if (e == QKeySequence::Copy
		&& (_selectedItem != nullptr || hasSelectedItems())) {
		copySelectedText();
#ifdef Q_OS_MAC
	} else if (e->key() == Qt::Key_E
		&& e->modifiers().testFlag(Qt::ControlModifier)) {
		TextUtilities::SetClipboardText(
			getSelectedText(),
			QClipboard::FindBuffer);
#endif // Q_OS_MAC
	} else {
		e->ignore();
	}
}

void InnerWidget::mouseDoubleClickEvent(QMouseEvent *e) {
	mouseActionStart(e->globalPos(), e->button());
	if (((_mouseAction == MouseAction::Selecting && _selectedItem != nullptr)
			|| (_mouseAction == MouseAction::None))
		&& _mouseSelectType == TextSelectType::Letters
		&& _mouseActionItem) {
		StateRequest request;
		request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
		auto dragState = _mouseActionItem->textState(_dragStartPosition, request);
		if (dragState.cursor == CursorState::Text) {
			_mouseTextAnchor = dragState;
			_mouseSelectType = TextSelectType::Words;
			if (_mouseAction == MouseAction::None) {
				_mouseAction = MouseAction::Selecting;
				repaintItem(std::exchange(_selectedItem, _mouseActionItem));
				_selectedTextSelection = _mouseActionItem->selectionFromStates(
					_mouseTextAnchor,
					dragState,
					_mouseSelectType);
			}
			mouseMoveEvent(e);

			_trippleClickPoint = e->globalPos();
			_trippleClickTimer.callOnce(QApplication::doubleClickInterval());
		}
	}
}

void InnerWidget::contextMenuEvent(QContextMenuEvent *e) {
	showContextMenu(e);
}

void InnerWidget::showContextMenu(QContextMenuEvent *e, bool showFromTouch) {
	if (e->reason() == QContextMenuEvent::Mouse) {
		mouseActionUpdate(e->globalPos());
	}

	// -1 - has selection, but no over, 0 - no selection, 1 - over text
	auto isUponSelected = 0;
	auto hasSelected = 0;
	if (_selectedItem) {
		isUponSelected = -1;

		hasSelected = _selectedTextSelection.empty() ? 0 : 1;
		if (Element::Moused() && Element::Moused() == Element::Hovered()) {
			auto mousePos = mapPointToItem(
				mapFromGlobal(_mousePosition),
				Element::Moused());
			StateRequest request;
			request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
			auto dragState = Element::Moused()->textState(mousePos, request);
			if (Element::Moused()->selectionContains(
					_selectedTextSelection,
					dragState)) {
				isUponSelected = 1;
			}
		}
	}
	if (showFromTouch && hasSelected && isUponSelected < hasSelected) {
		isUponSelected = hasSelected;
	}

	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuExpandedSeparator);

	const auto link = ClickHandler::getActive();
	const auto view = Element::Hovered()
		? Element::Hovered()
		: Element::HoveredLink();
	const auto lnkPhoto = link
		? reinterpret_cast<PhotoData*>(
			link->property(kPhotoLinkMediaProperty).toULongLong())
		: nullptr;
	const auto lnkDocument = link
		? reinterpret_cast<DocumentData*>(
			link->property(kDocumentLinkMediaProperty).toULongLong())
		: nullptr;
	const auto lnkIsVideo = lnkDocument && lnkDocument->isVideoFile();
	const auto lnkIsVoice = lnkDocument && lnkDocument->isVoiceMessage();
	const auto lnkIsAudio = lnkDocument && lnkDocument->isAudioFile();
	const auto fromId = PeerId(link
		? link->property(kPeerLinkPeerIdProperty).toULongLong()
		: 0);
	const auto actionView = [&]() -> Element* {
		const auto result = view
			? view
			: (e->reason() == QContextMenuEvent::Mouse)
			? Element::Moused()
			: nullptr;
		return (result && result->delegate() == this) ? result : nullptr;
	}();
	const auto actionItem = actionView ? actionView->data().get() : nullptr;
	const auto actionItemId = actionItem ? actionItem->fullId() : FullMsgId();
	if (actionItem && canReply()) {
		const auto phrase = selectedQuote(actionItem)
			? tr::lng_context_quote_and_reply
			: tr::lng_context_reply_msg;
		_menu->addAction(phrase(tr::now, Ui::Text::FixAmpersandInAction), [=] {
			if (const auto found = session().data().message(actionItemId)) {
				replyToMessage(found);
			}
		}, &st::menuIconReply);
	}
	if (lnkPhoto || lnkDocument) {
		if (isUponSelected > 0) {
			_menu->addAction(tr::lng_context_copy_selected(tr::now), [=] {
				copySelectedText();
			}, &st::menuIconCopy);
		}
		if (lnkPhoto) {
			const auto media = lnkPhoto->activeMediaView();
			if (!lnkPhoto->isNull() && media && media->loaded()) {
				_menu->addAction(
					tr::lng_context_save_image(tr::now),
					base::fn_delayed(
						st::defaultDropdownMenu.menu.ripple.hideDuration,
						this,
						[=] { savePhotoToFile(lnkPhoto); }),
					&st::menuIconSaveImage);
				_menu->addAction(tr::lng_context_copy_image(tr::now), [=] {
					copyContextImage(lnkPhoto);
				}, &st::menuIconCopy);
			}
			if (lnkPhoto->hasAttachedStickers()) {
				const auto controller = _controller;
				auto callback = [=] {
					auto &attached = session().api().attachedStickers();
					attached.requestAttachedStickerSets(controller, lnkPhoto);
				};
				_menu->addAction(
					tr::lng_context_attached_stickers(tr::now),
					std::move(callback),
					&st::menuIconStickers);
			}
		} else {
			if (lnkDocument->loading()) {
				_menu->addAction(tr::lng_context_cancel_download(tr::now), [=] {
					cancelContextDownload(lnkDocument);
				}, &st::menuIconCancel);
			} else {
				const auto itemId = view
					? view->data()->fullId()
					: FullMsgId();
				if (const auto item = session().data().message(itemId)) {
					const auto notAutoplayedGif = lnkDocument->isGifv()
						&& !Data::AutoDownload::ShouldAutoPlay(
							session().settings().autoDownload(),
							item->history()->peer,
							lnkDocument);
					if (notAutoplayedGif) {
						_menu->addAction(tr::lng_context_open_gif(tr::now), [=] {
							openContextGif(itemId);
						}, &st::menuIconShowInChat);
					}
				}
				if (!lnkDocument->filepath(true).isEmpty()) {
					const auto showText = Platform::IsMac()
						? tr::lng_context_show_in_finder(tr::now)
						: tr::lng_context_show_in_folder(tr::now);
					_menu->addAction(showText, [=] {
						showContextInFolder(lnkDocument);
					}, &st::menuIconShowInFolder);
				}
				const auto saveText = lnkIsVideo
					? tr::lng_context_save_video(tr::now)
					: lnkIsVoice
					? tr::lng_context_save_audio(tr::now)
					: lnkIsAudio
					? tr::lng_context_save_audio_file(tr::now)
					: tr::lng_context_save_file(tr::now);
				_menu->addAction(
					saveText,
					base::fn_delayed(
						st::defaultDropdownMenu.menu.ripple.hideDuration,
						this,
						[=] { saveDocumentToFile(lnkDocument); }),
					&st::menuIconDownload);

				HistoryView::AddCopyFilename(
					_menu,
					lnkDocument,
					[] { return false; });

				if (lnkDocument->hasAttachedStickers()) {
					const auto controller = _controller;
					auto callback = [=] {
						auto &attached = session().api().attachedStickers();
						attached.requestAttachedStickerSets(controller, lnkDocument);
					};
					_menu->addAction(
						tr::lng_context_attached_stickers(tr::now),
						std::move(callback),
						&st::menuIconStickers);
				}
			}
		}
	} else if (fromId) {
		// suggest to block
		//		if (const auto participant = session().data().peer(fromId)) {
		//			suggestRestrictParticipant(participant);
		//		}
	} else {
		// maybe cursor on some text history item?
		const auto item = view ? view->data().get() : nullptr;
		const auto itemId = item ? item->fullId() : FullMsgId();

		if (isUponSelected > 0) {
			_menu->addAction(tr::lng_context_copy_selected(tr::now), [=] {
				copySelectedText();
			}, &st::menuIconCopy);
			const auto selected = getSelectedText().rich;
			if (!Ui::SkipTranslate(&session(), selected)) {
				_menu->addAction(tr::lng_context_translate_selected(tr::now), [=] {
					_controller->show(Box(
						Ui::TranslateBox,
						_peer,
						MsgId(),
						selected,
						false));
				}, &st::menuIconTranslate);
			}
		} else {
			if (item && !isUponSelected) {
				const auto media = view->media();
				const auto mediaHasTextForCopy = media && media->hasTextForCopy();
				if (const auto document = media ? media->getDocument() : nullptr) {
					if (document->sticker()) {
						_menu->addAction(
							tr::lng_context_save_image(tr::now),
							base::fn_delayed(
								st::defaultDropdownMenu.menu.ripple.hideDuration,
								this,
								[=] { saveDocumentToFile(document); }),
							&st::menuIconDownload);
					}
				}
				if (!item->isService()
					&& !link
					&& (view->hasVisibleText()
						|| mediaHasTextForCopy
						|| item->Has<HistoryMessageLogEntryOriginal>())) {
					_menu->addAction(tr::lng_context_copy_text(tr::now), [=] {
						copyContextText(itemId);
					}, &st::menuIconCopy);
					const auto text = item->originalText();
					if (!text.empty() && !Ui::SkipTranslate(&session(), text)) {
						_menu->addAction(tr::lng_context_translate(tr::now), [=] {
							_controller->show(Box(
								Ui::TranslateBox,
								_peer,
								MsgId(),
								text,
								false));
						}, &st::menuIconTranslate);
					}
				}
			}
		}

		const auto actionText = link
			? link->copyToClipboardContextItemText()
			: QString();
		if (!actionText.isEmpty()) {
			_menu->addAction(actionText, [text = link->copyToClipboardText()] {
				QGuiApplication::clipboard()->setText(text);
			}, &st::menuIconCopy);
		}
	}

	if (actionItem) {
		if (_selected.contains(actionItemId)) {
			_menu->addAction(tr::lng_context_forward_selected(tr::now), [=] {
				forwardSelected();
			}, &st::menuIconForward);
			_menu->addAction(tr::lng_context_delete_selected(tr::now), [=] {
				confirmDeleteSelected();
			}, &st::menuIconDelete);
			_menu->addAction(tr::lng_context_clear_selection(tr::now), [=] {
				clearSelected();
			}, &st::menuIconSelect);
		} else {
			_menu->addAction(tr::lng_context_forward_msg(tr::now), [=] {
				forwardItems({ 1, actionItemId });
			}, &st::menuIconForward);
			_menu->addAction(tr::lng_context_delete_msg(tr::now), [=] {
				deleteItems({ 1, actionItemId });
			}, &st::menuIconDelete);
			_menu->addAction(tr::lng_context_select_msg(tr::now), [=] {
				if (const auto found = session().data().message(actionItemId)) {
					selectItem(found);
				}
			}, &st::menuIconSelect);
		}
		HistoryView::AddEmojiPacksAction(
			_menu,
			actionItem,
			HistoryView::EmojiPacksSource::Message,
			_controller);
	}

	if (_menu->empty()) {
		_menu = nullptr;
	} else {
		_menu->popup(e->globalPos());
		e->accept();
	}
}

void InnerWidget::savePhotoToFile(not_null<PhotoData*> photo) {
	const auto media = photo->activeMediaView();
	if (photo->isNull() || !media || !media->loaded()) {
		return;
	}

	const auto filter = u"JPEG Image (*.jpg);;"_q
		+ FileDialog::AllFilesFilter();
	FileDialog::GetWritePath(
		this,
		tr::lng_save_photo(tr::now),
		filter,
		filedialogDefaultName(u"photo"_q, u".jpg"_q),
		crl::guard(this, [=](const QString &result) {
			if (!result.isEmpty()) {
				media->saveToFile(result);
			}
		}));
}

void InnerWidget::saveDocumentToFile(not_null<DocumentData*> document) {
	DocumentSaveClickHandler::Save(
		Data::FileOrigin(),
		document,
		DocumentSaveClickHandler::Mode::ToNewFile);
}

void InnerWidget::copyContextImage(not_null<PhotoData*> photo) {
	const auto media = photo->activeMediaView();
	if (photo->isNull() || !media || !media->loaded()) {
		return;
	}
	media->setToClipboard();
}

void InnerWidget::copySelectedText() {
	TextUtilities::SetClipboardText(getSelectedText());
}

void InnerWidget::showStickerPackInfo(not_null<DocumentData*> document) {
	StickerSetBox::Show(_controller->uiShow(), document);
}

void InnerWidget::cancelContextDownload(not_null<DocumentData*> document) {
	document->cancel();
}

void InnerWidget::showContextInFolder(not_null<DocumentData*> document) {
	const auto filepath = document->filepath(true);
	if (!filepath.isEmpty()) {
		File::ShowInFolder(filepath);
	}
}

void InnerWidget::openContextGif(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		if (const auto media = item->media()) {
			if (const auto document = media->document()) {
				_controller->openDocument(document, true, {itemId});
			}
		}
	}
}

void InnerWidget::copyContextText(FullMsgId itemId) {
	if (const auto item = session().data().message(itemId)) {
		TextUtilities::SetClipboardText(HistoryItemText(item));
	}
}

rpl::producer<int> InnerWidget::selectedCountChanges() const {
	return _selectedCountChanges.events();
}

MessageIdsList InnerWidget::getSelectedIds() const {
	auto result = MessageIdsList();
	for (const auto &item : ranges::views::reverse(_items)) {
		const auto itemId = item->data()->fullId();
		if (_selected.contains(itemId)) {
			result.push_back(itemId);
		}
	}
	return result;
}

void InnerWidget::forwardSelected() {
	forwardItems(getSelectedIds(), [=] { clearSelected(); });
}

void InnerWidget::confirmDeleteSelected() {
	deleteItems(getSelectedIds());
}

void InnerWidget::clearSelected() {
	if (_selected.empty()) {
		return;
	}
	_selected.clear();
	pushSelectedItems();
}

bool InnerWidget::hasSelectedItems() const {
	return !_selected.empty();
}

HistoryView::SelectionModeResult InnerWidget::inSelectionMode() const {
	const auto now = hasSelectedItems()
		|| !_dragSelected.empty()
		|| (_mouseAction == MouseAction::Selecting && _lastInSelectionMode);
	if (_lastInSelectionMode != now) {
		_lastInSelectionMode = now;
		if (_inSelectionModeAnimation.animating()) {
			const auto progress = !now
				? _inSelectionModeAnimation.value(0.)
				: 1. - _inSelectionModeAnimation.value(0.);
			_inSelectionModeAnimation.change(
				now ? 1. : 0.,
				st::universalDuration * (1. - progress));
		} else {
			_inSelectionModeAnimation.stop();
			_inSelectionModeAnimation.start(
				[this] {
					const_cast<InnerWidget*>(this)->update(
						QRect(
							0,
							_visibleTop,
							width(),
							_visibleBottom - _visibleTop));
				},
				now ? 0. : 1.,
				now ? 1. : 0.,
				st::universalDuration);
		}
	}
	return { now, _inSelectionModeAnimation.value(now ? 1. : 0.) };
}

TextSelection InnerWidget::itemRenderSelection(
		not_null<const Element*> view) const {
	const auto itemId = view->data()->fullId();
	if (_dragSelected.contains(itemId)) {
		return (_dragSelectAction == DragSelectAction::Selecting)
			? FullSelection
			: TextSelection();
	} else if (inSelectionMode().inSelectionMode) {
		return _selected.contains(itemId) ? FullSelection : TextSelection();
	}
	return (view == _selectedItem)
		? _selectedTextSelection.flatSelection()
		: TextSelection();
}

void InnerWidget::selectItem(not_null<HistoryItem*> item) {
	if (!viewForItem(item)) {
		return;
	}
	repaintItem(base::take(_selectedItem));
	changeSelection(item, SelectAction::Select);
	pushSelectedItems();
}

void InnerWidget::changeSelection(
		not_null<HistoryItem*> item,
		SelectAction action) {
	const auto itemId = item->fullId();
	if (action == SelectAction::Invert) {
		action = _selected.contains(itemId)
			? SelectAction::Deselect
			: SelectAction::Select;
	}
	if (action == SelectAction::Select) {
		if (int(_selected.size()) < MaxSelectedItems) {
			_selected.emplace(itemId);
		}
	} else {
		_selected.remove(itemId);
	}
}

void InnerWidget::pushSelectedItems() {
	if (hasSelectedItems()) {
		setFocus();
	}
	update();
	_selectedCountChanges.fire(int(_selected.size()));
}

void InnerWidget::updateDragSelection(
		not_null<Element*> view,
		QPoint point) {
	const auto projection = &OwnedItem::get;
	const auto pressIt = ranges::find(_items, _mouseActionItem, projection);
	const auto overIt = ranges::find(_items, view.get(), projection);
	if (pressIt == end(_items) || overIt == end(_items)) {
		clearDragSelection();
		return;
	}
	const auto delta = QApplication::startDragDistance();
	const auto pressIndex = int(pressIt - begin(_items));
	const auto overIndex = int(overIt - begin(_items));
	const auto includeFrom = [&](not_null<const Element*> element, int y) {
		return (y < element->height() - element->marginBottom() - delta);
	};
	const auto includeTill = [&](not_null<const Element*> element, int y) {
		return (y >= element->marginTop() + delta);
	};
	auto lowest = pressIndex;
	auto highest = pressIndex;
	if (pressIndex == overIndex) {
		const auto top = view->marginTop();
		const auto bottom = view->height() - view->marginBottom();
		const auto y1 = std::min(_dragStartPosition.y(), point.y());
		const auto y2 = std::max(_dragStartPosition.y(), point.y());
		if (y1 >= bottom - delta || y2 < top + delta || y2 - y1 < delta) {
			clearDragSelection();
			return;
		}
	} else {
		// _items go from the bottom of the list to the top.
		const auto selectingUp = (overIndex > pressIndex);
		if (selectingUp != _dragSelectDirectionUp) {
			_dragSelectDirectionUp = selectingUp;
			_dragSelectAction = DragSelectAction::None;
		}
		const auto upperIndex = std::max(pressIndex, overIndex);
		const auto lowerIndex = std::min(pressIndex, overIndex);
		const auto upperY = selectingUp ? point.y() : _dragStartPosition.y();
		const auto lowerY = selectingUp ? _dragStartPosition.y() : point.y();
		highest = includeFrom(_items[upperIndex].get(), upperY)
			? upperIndex
			: (upperIndex - 1);
		lowest = includeTill(_items[lowerIndex].get(), lowerY)
			? lowerIndex
			: (lowerIndex + 1);
		if (lowest > highest) {
			clearDragSelection();
			return;
		}
	}
	_dragSelected.clear();
	for (auto i = lowest; i <= highest; ++i) {
		_dragSelected.emplace(_items[i]->data()->fullId());
	}
	if (_dragSelectAction == DragSelectAction::None) {
		const auto start = _dragSelectDirectionUp ? lowest : highest;
		_dragSelectAction = _selected.contains(
			_items[start]->data()->fullId())
			? DragSelectAction::Deselecting
			: DragSelectAction::Selecting;
	}
	update();
}

void InnerWidget::applyDragSelection() {
	for (const auto &itemId : _dragSelected) {
		if (_dragSelectAction == DragSelectAction::Selecting) {
			if (int(_selected.size()) >= MaxSelectedItems) {
				break;
			}
			_selected.emplace(itemId);
		} else {
			_selected.remove(itemId);
		}
	}
	repaintItem(base::take(_selectedItem));
	clearDragSelection();
	pushSelectedItems();
}

void InnerWidget::clearDragSelection() {
	_dragSelectAction = DragSelectAction::None;
	if (!_dragSelected.empty()) {
		_dragSelected.clear();
		update();
	}
}

not_null<Data::Thread*> InnerWidget::replyThread() const {
	if (const auto item = editedItem()) {
		if (const auto topic = item->topic()) {
			return topic;
		}
	} else if (_topicId) {
		if (const auto topic = _peer->forumTopicFor(MsgId(_topicId))) {
			return topic;
		}
	}
	return _history;
}

bool InnerWidget::canReply() const {
	return (!_itemId || editedItem()) && Data::CanSendTexts(replyThread());
}

HistoryItem *InnerWidget::editedItem() const {
	return _itemId ? session().data().message(_itemId) : nullptr;
}

HistoryItem *InnerWidget::replyTarget(not_null<HistoryItem*> item) {
	if (_itemId) {
		return editedItem();
	}
	const auto i = _itemIds.find(item);
	if (i == end(_itemIds)) {
		return nullptr;
	}
	const auto id = MsgId(i->second);
	if (const auto existing = session().data().message(_peer->id, id)) {
		return existing;
	}
	const auto signature = item->Get<HistoryMessageSigned>();
	auto flags = MessageFlags();
	if (item->from() != _peer) {
		flags |= MessageFlag::HasFromId;
	}
	if (signature) {
		flags |= MessageFlag::HasPostAuthor;
	}
	const auto copy = _history->makeMessage({
		.id = id,
		.flags = flags,
		.from = item->from()->id,
		.date = item->date(),
		.postAuthor = signature ? signature->author : QString(),
	}, item->originalText(), MTP_messageMediaEmpty());
	copy->setDeleted();
	return copy;
}

HistoryView::SelectedQuote InnerWidget::selectedQuote(
		not_null<HistoryItem*> item) {
	const auto view = viewForItem(item);
	if (!view || view != _selectedItem || hasSelectedItems()) {
		return {};
	}
	auto result = view->selectedQuote(_selectedTextSelection);
	if (!result || !_itemId) {
		return result;
	}
	const auto edited = editedItem();
	if (!edited) {
		return {};
	}
	const auto &quote = result.highlight.quote.text;
	const auto &text = edited->originalText().text;
	const auto wanted = result.highlight.quoteOffset;
	auto best = -1;
	for (auto i = text.indexOf(quote); i >= 0; i = text.indexOf(quote, i + 1)) {
		if (best < 0 || std::abs(i - wanted) < std::abs(best - wanted)) {
			best = i;
		}
	}
	if (best < 0) {
		return {};
	}
	result.highlight.quoteOffset = best;
	return result;
}

void InnerWidget::replyToMessage(not_null<HistoryItem*> item) {
	const auto target = replyTarget(item);
	if (!target) {
		return;
	}
	const auto thread = replyThread();
	const auto topicRootId = thread->topicRootId();
	const auto monoforumPeerId = thread->monoforumPeerId();
	auto reply = FullReplyTo{
		.messageId = target->fullId(),
		.topicRootId = topicRootId,
		.monoforumPeerId = monoforumPeerId,
	};
	if (const auto selected = selectedQuote(item)) {
		reply.quote = selected.highlight.quote;
		reply.quoteOffset = selected.highlight.quoteOffset;
		reply.richQuote = selected.highlight.richQuote;
	}
	const auto draft = _history->localDraft(topicRootId, monoforumPeerId);
	_history->setLocalDraft(std::make_unique<Data::Draft>(
		draft ? draft->textWithTags : TextWithTags(),
		reply,
		SuggestOptions(),
		draft ? draft->cursor : MessageCursor(),
		Data::WebPageDraft()));
	_history->clearLocalEditDraft(topicRootId, monoforumPeerId);
	session().changes().entryUpdated(
		thread,
		Data::EntryUpdate::Flag::LocalDraftSet);
}

void InnerWidget::forwardItems(
		MessageIdsList ids,
		Fn<void()> successCallback) {
	if (ids.empty()) {
		return;
	}
	const auto weak = base::make_weak(this);
	const auto forward = [=](
			std::vector<not_null<Data::Thread*>> threads,
			Api::SendOptions options) {
		if (const auto strong = weak.get()) {
			strong->forwardItemsTo(ids, std::move(threads), options);
			if (successCallback) {
				successCallback();
			}
		}
	};
	const auto box = std::make_shared<base::weak_qptr<Ui::BoxContent>>();
	*box = _controller->show(Window::PrepareChooseRecipientBox(
		&session(),
		[=](not_null<Data::Thread*> thread) {
			forward({ thread }, {});
			return true;
		},
		tr::lng_forward_choose(),
		nullptr,
		0,
		[=](
				std::vector<not_null<Data::Thread*>> threads,
				Api::SendOptions options) {
			forward(std::move(threads), options);
			if (const auto strong = box->get()) {
				strong->closeBox();
			}
		}));
}

void InnerWidget::forwardItemsTo(
		const MessageIdsList &ids,
		std::vector<not_null<Data::Thread*>> threads,
		Api::SendOptions options) {
	auto items = session().data().idsToItems(ids);
	if (items.empty()) {
		return;
	}
	auto actions = std::vector<Api::SendAction>();
	for (const auto &thread : threads) {
		actions.push_back(
			Api::SendAction::FromOutsideChat(thread, options));
	}
	AyuForward::forwardMessages(
		&session(),
		std::move(actions),
		{ .items = std::move(items) });
	_controller->showToast(tr::lng_share_done(tr::now));
}

void InnerWidget::deleteItems(MessageIdsList ids) {
	if (ids.empty()) {
		return;
	}
	const auto count = int(ids.size());
	const auto weak = base::make_weak(this);
	_controller->show(Ui::MakeConfirmBox({
		.text = (count == 1)
			? tr::lng_selected_delete_sure_this(tr::now)
			: tr::lng_selected_delete_sure(tr::now, lt_count, count),
		.confirmed = [=](Fn<void()> &&close) {
			if (const auto strong = weak.get()) {
				strong->deleteItemsConfirmed(ids);
			}
			close();
		},
		.confirmText = tr::lng_box_delete(),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

void InnerWidget::deleteItemsConfirmed(const MessageIdsList &ids) {
	auto removed = base::flat_set<not_null<HistoryItem*>>();
	for (const auto &id : ids) {
		const auto item = session().data().message(id);
		const auto i = item ? _itemIds.find(item) : end(_itemIds);
		if (i == end(_itemIds)) {
			continue;
		}
		if (_itemId) {
			AyuMessages::removeEditedMessage(i->second);
		} else {
			AyuMessages::removeDeletedMessage(_peer, i->second);
			const auto shown = session().data().message(
				_peer->id,
				MsgId(i->second));
			if (shown && shown->isDeleted()) {
				shown->destroy();
			}
		}
		removed.emplace(item);
	}
	removeItems(removed);
}

void InnerWidget::removeItems(
		const base::flat_set<not_null<HistoryItem*>> &items) {
	if (items.empty()) {
		return;
	}
	const auto wasSelected = _selected.size();
	++_loadRequestNum;
	_loadingUp = _loadingDown = false;
	for (const auto &item : items) {
		const auto i = _itemIds.find(item);
		if (i != end(_itemIds)) {
			_messageIds.erase(i->second);
			_itemIds.erase(i);
		}
		_itemsByData.erase(item);
		_itemDates.erase(item);
		_selected.remove(item->fullId());
		_dragSelected.remove(item->fullId());
	}
	const auto removed = [&](const Element *view) {
		return view && items.contains(view->data());
	};
	if (removed(_selectedItem)) {
		_selectedItem = nullptr;
	}
	if (removed(_mouseActionItem)) {
		mouseActionCancel();
	}
	if (removed(_scrollDateLastItem)) {
		_scrollDateLastItem = nullptr;
	}
	Element::ClearGlobal();
	auto kept = std::vector<OwnedItem>();
	kept.reserve(_items.size());
	for (auto &item : _items) {
		if (!items.contains(item->data())) {
			kept.push_back(std::move(item));
		}
	}
	_items = std::move(kept);
	if (!_items.empty()) {
		_items.front()->setAttachToNext(false);
		_items.back()->setAttachToPrevious(false);
	}
	updateVisibleTopItem();
	updateMinMaxIds();
	itemsAdded(Direction::Up, int(_items.size()));
	if (_selected.size() != wasSelected) {
		pushSelectedItems();
	}
	update();
}

void InnerWidget::mousePressEvent(QMouseEvent *e) {
	if (_menu) {
		e->accept();
		return; // ignore mouse press, that was hiding context menu
	}
	mouseActionStart(e->globalPos(), e->button());
}

void InnerWidget::mouseMoveEvent(QMouseEvent *e) {
	auto buttonsPressed = (e->buttons() & (Qt::LeftButton | Qt::MiddleButton));
	if (!buttonsPressed && _mouseAction != MouseAction::None) {
		mouseReleaseEvent(e);
	}
	mouseActionUpdate(e->globalPos());
}

void InnerWidget::mouseReleaseEvent(QMouseEvent *e) {
	mouseActionFinish(e->globalPos(), e->button());
	if (!rect().contains(e->pos())) {
		leaveEvent(e);
	}
}

void InnerWidget::enterEventHook(QEnterEvent *e) {
	mouseActionUpdate(QCursor::pos());
	return RpWidget::enterEventHook(e);
}

void InnerWidget::leaveEventHook(QEvent *e) {
	if (const auto view = Element::Hovered()) {
		repaintItem(view);
		Element::Hovered(nullptr);
	}
	ClickHandler::clearActive();
	Ui::Tooltip::Hide();
	if (!ClickHandler::getPressed() && _cursor != style::cur_default) {
		_cursor = style::cur_default;
		setCursor(_cursor);
	}
	return RpWidget::leaveEventHook(e);
}

void InnerWidget::mouseActionStart(
		const QPoint &screenPos,
		Qt::MouseButton button) {
	mouseActionUpdate(screenPos);
	if (button != Qt::LeftButton) return;

	ClickHandler::pressed();
	if (Element::Pressed() != Element::Hovered()) {
		repaintItem(Element::Pressed());
		Element::Pressed(Element::Hovered());
		repaintItem(Element::Pressed());
	}

	_mouseAction = MouseAction::None;
	_mouseActionItem = Element::Moused();
	_dragStartPosition = mapPointToItem(
		mapFromGlobal(screenPos),
		_mouseActionItem);
	_pressWasInactive = Ui::WasInactivePress(_controller->widget());
	if (_pressWasInactive) {
		Ui::MarkInactivePress(_controller->widget(), false);
	}

	const auto pressed = ClickHandler::getPressed();
	if (pressed
		&& (!_mouseActionItem
			|| !Element::Pressed()
			|| !_mouseActionItem->allowTextSelectionByHandler(
				pressed,
				false))) {
		_mouseAction = MouseAction::PrepareDrag;
	} else if (inSelectionMode().inSelectionMode && !_pressWasInactive) {
		repaintItem(base::take(_selectedItem));
		_mouseAction = MouseAction::PrepareSelect;
	}
	if (_mouseAction == MouseAction::None && _mouseActionItem) {
		TextState dragState;
		if (_trippleClickTimer.isActive()
			&& ((screenPos - _trippleClickPoint).manhattanLength()
				< QApplication::startDragDistance())) {
			StateRequest request;
			request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
			dragState = _mouseActionItem->textState(_dragStartPosition, request);
			if (dragState.cursor == CursorState::Text) {
				repaintItem(std::exchange(_selectedItem, _mouseActionItem));
				_selectedTextSelection = _mouseActionItem->selectionFromStates(
					dragState,
					dragState,
					TextSelectType::Paragraphs);
				_mouseTextAnchor = dragState;
				_mouseAction = MouseAction::Selecting;
				_mouseSelectType = TextSelectType::Paragraphs;
				mouseActionUpdate(_mousePosition);
				_trippleClickTimer.callOnce(QApplication::doubleClickInterval());
			}
		} else if (Element::Pressed()) {
			StateRequest request;
			request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
			dragState = _mouseActionItem->textState(_dragStartPosition, request);
		}
		if (_mouseSelectType != TextSelectType::Paragraphs) {
			if (Element::Pressed()) {
				const auto uponSelected = (_selectedItem == _mouseActionItem)
					&& _mouseActionItem->selectionContains(
						_selectedTextSelection,
						dragState);
				if (uponSelected) {
					_mouseAction = MouseAction::PrepareDrag; // start text drag
				} else if (!_pressWasInactive) {
					repaintItem(std::exchange(_selectedItem, _mouseActionItem));
					_mouseTextAnchor = dragState;
					_selectedTextSelection = _mouseActionItem->selectionFromStates(
						_mouseTextAnchor,
						dragState,
						HistoryView::MouseTextSelectType(
							_mouseSelectType,
							_mouseTextAnchor));
					_mouseAction = MouseAction::Selecting;
					repaintItem(_mouseActionItem);
				}
			} else if (!_pressWasInactive) {
				repaintItem(base::take(_selectedItem));
				_mouseAction = MouseAction::PrepareSelect;
			}
		}
	}

	if (!_mouseActionItem) {
		_mouseAction = MouseAction::None;
	} else if (_mouseAction == MouseAction::None) {
		_mouseActionItem = nullptr;
	}
}

void InnerWidget::mouseActionUpdate(const QPoint &screenPos) {
	_mousePosition = screenPos;
	updateSelected();
}

void InnerWidget::mouseActionCancel() {
	_mouseActionItem = nullptr;
	_mouseAction = MouseAction::None;
	_mouseTextAnchor = TextState();
	_dragStartPosition = QPoint(0, 0);
	_wasSelectedText = false;
	clearDragSelection();
	_selectScroll.cancel();
}

void InnerWidget::mouseActionFinish(
		const QPoint &screenPos,
		Qt::MouseButton button) {
	mouseActionUpdate(screenPos);

	auto activated = ClickHandler::unpressed();
	const auto pressView = _mouseActionItem;
	const auto simpleSelectionChange = pressView
		&& !_pressWasInactive
		&& (button != Qt::RightButton)
		&& (_mouseAction == MouseAction::PrepareSelect
			|| _mouseAction == MouseAction::PrepareDrag);
	const auto needItemSelectionToggle = simpleSelectionChange
		&& (!activated || pressView->toggleSelectionByHandlerClick(activated))
		&& inSelectionMode().inSelectionMode;
	if (_mouseAction == MouseAction::Dragging || needItemSelectionToggle) {
		activated = nullptr;
	}
	if (const auto view = Element::Pressed()) {
		repaintItem(view);
		Element::Pressed(nullptr);
	}

	_wasSelectedText = false;

	if (activated) {
		mouseActionCancel();
		ActivateClickHandler(window(), activated, {
			button,
			QVariant::fromValue(ClickHandlerContext{
				.elementDelegate = [weak = base::make_weak(this)] {
					return weak.get();
				},
				.sessionWindow = base::make_weak(_controller),
			})
		});
		return;
	}
	if (needItemSelectionToggle) {
		repaintItem(base::take(_selectedItem));
		changeSelection(pressView->data(), SelectAction::Invert);
		pushSelectedItems();
	} else if (_mouseAction == MouseAction::PrepareDrag
		&& !_pressWasInactive
		&& button != Qt::RightButton) {
		repaintItem(base::take(_selectedItem));
	} else if (_mouseAction == MouseAction::Selecting) {
		if (!_dragSelected.empty()) {
			applyDragSelection();
		} else if (_selectedItem && !_pressWasInactive) {
			if (_selectedTextSelection.empty()) {
				_selectedItem = nullptr;
				_controller->widget()->setInnerFocus();
			}
		}
	}
	_mouseAction = MouseAction::None;
	_mouseActionItem = nullptr;
	_mouseSelectType = TextSelectType::Letters;
	_mouseTextAnchor = TextState();
	_selectScroll.cancel();

	if (QGuiApplication::clipboard()->supportsSelection()
		&& _selectedItem
		&& !_selectedTextSelection.empty()) {
		TextUtilities::SetClipboardText(
			_selectedItem->selectedText(_selectedTextSelection),
			QClipboard::Selection);
	}
}

void InnerWidget::updateSelected() {
	const auto mousePosition = mapFromGlobal(_mousePosition);
	const auto point = QPoint(
		std::clamp(mousePosition.x(), 0, width()),
		std::clamp(mousePosition.y(), _visibleTop, _visibleBottom));

	auto itemPoint = QPoint();
	auto begin = std::rbegin(_items), end = std::rend(_items);
	auto from = (point.y() >= _itemsTop && point.y() < _itemsTop + _itemsHeight)
		? std::lower_bound(begin, end, point.y(), [this](
				auto &elem,
				int top) {
			return this->itemTop(elem) + elem->height() <= top;
		})
		: end;
	const auto view = (from != end) ? from->get() : nullptr;
	const auto item = view ? view->data().get() : nullptr;
	Element::Moused(view);
	if (item) {
		itemPoint = mapPointToItem(point, view);
		if (view->pointState(itemPoint) != PointState::Outside) {
			if (Element::Hovered() != view) {
				repaintItem(Element::Hovered());
				Element::Hovered(view);
				repaintItem(view);
			}
		} else if (const auto view = Element::Hovered()) {
			repaintItem(view);
			Element::Hovered(nullptr);
		}
	}

	TextState dragState;
	ClickHandlerHost *lnkhost = nullptr;
	auto selectingText = _selectedItem
		&& (view == _mouseActionItem)
		&& (view == Element::Hovered());
	if (view) {
		if (view != _mouseActionItem
			|| ((itemPoint - _dragStartPosition).manhattanLength()
				>= QApplication::startDragDistance())) {
			if (_mouseAction == MouseAction::PrepareDrag) {
				_mouseAction = MouseAction::Dragging;
				InvokeQueued(this, [=] { performDrag(); });
			} else if (_mouseAction == MouseAction::PrepareSelect) {
				_mouseAction = MouseAction::Selecting;
			}
		}
		StateRequest request;
		if (_mouseAction == MouseAction::Selecting) {
			request.flags |= Ui::Text::StateRequest::Flag::LookupSymbol;
		} else {
			selectingText = false;
		}
		if (base::IsAltPressed()) {
			request.flags &= ~Ui::Text::StateRequest::Flag::LookupLink;
		}
		dragState = view->textState(itemPoint, request);
		lnkhost = view;
		if (!dragState.link
			&& itemPoint.x() >= st::historyPhotoLeft
			&& itemPoint.x() < st::historyPhotoLeft + st::msgPhotoSize) {
			if (!item->isService() && view->hasFromPhoto()) {
				enumerateUserpics([&](
						not_null<Element*> view,
						int userpicTop) {
					// stop enumeration if the userpic is below our point
					if (userpicTop > point.y()) {
						return false;
					}

					// stop enumeration if we've found a userpic under the cursor
					if (point.y() >= userpicTop
						&& point.y() < userpicTop + st::msgPhotoSize) {
						dragState.link = view->data()->from()->openLink();
						lnkhost = view;
						return false;
					}
					return true;
				});
			}
		}
	}
	auto lnkChanged = ClickHandler::setActive(dragState.link, lnkhost);
	if (lnkChanged || dragState.cursor != _mouseCursorState) {
		Ui::Tooltip::Hide();
	}
	if (dragState.link
		|| dragState.cursor == CursorState::Date
		|| dragState.cursor == CursorState::Forwarded) {
		Ui::Tooltip::Show(350, this);
	}

	auto cursor = style::cur_default;
	if (_mouseAction == MouseAction::None) {
		_mouseCursorState = dragState.cursor;
		if (dragState.link) {
			cursor = style::cur_pointer;
		} else if (!hasSelectedItems()
			&& _mouseCursorState == CursorState::Text) {
			cursor = style::cur_text;
		} else if (_mouseCursorState == CursorState::Date) {
			//			cursor = style::cur_cross;
		}
	} else if (item) {
		if (_mouseAction == MouseAction::Selecting) {
			if (selectingText) {
				_selectedTextSelection = _mouseActionItem->selectionFromStates(
					_mouseTextAnchor,
					dragState,
					HistoryView::MouseTextSelectType(
						_mouseSelectType,
						_mouseTextAnchor));
				repaintItem(_mouseActionItem);
				if (!_wasSelectedText && !_selectedTextSelection.empty()) {
					_wasSelectedText = true;
					setFocus();
				}
				clearDragSelection();
			} else if (_mouseActionItem) {
				updateDragSelection(view, itemPoint);
			}
		} else if (_mouseAction == MouseAction::Dragging) {
		}

		if (ClickHandler::getPressed()) {
			cursor = style::cur_pointer;
		} else if (_mouseAction == MouseAction::Selecting && _selectedItem) {
			cursor = style::cur_text;
		}
	}

	// Voice message seek support.
	if (const auto pressedView = Element::PressedLink()) {
		const auto adjustedPoint = mapPointToItem(point, pressedView);
		pressedView->updatePressed(adjustedPoint);
	}

	if (_mouseAction == MouseAction::Selecting) {
		_selectScroll.checkDeltaScroll(
			mousePosition,
			_visibleTop,
			_visibleBottom);
	} else {
		_selectScroll.cancel();
	}

	if (_mouseAction == MouseAction::None
		&& (lnkChanged || cursor != _cursor)) {
		setCursor(_cursor = cursor);
	}
}

void InnerWidget::performDrag() {
	if (_mouseAction != MouseAction::Dragging) return;
}

int InnerWidget::itemTop(not_null<const Element*> view) const {
	return _itemsTop + view->y();
}

void InnerWidget::repaintItem(const Element *view) {
	if (!view) {
		return;
	}
	const auto top = itemTop(view);
	const auto range = view->verticalRepaintRange();
	update(0, top + range.top, width(), range.height);
}

void InnerWidget::resizeItem(not_null<Element*> view) {
	updateSize();
}

void InnerWidget::refreshItem(not_null<const Element*> view) {
	// No need to refresh views in admin log.
}

int InnerWidget::selectionViewOffset(not_null<const Element*> view) const {
	if (_lastInSelectionMode) {
		const auto translation
			= Element::AdditionalSpaceForSelectionCheckbox(view);
		const auto progress = _inSelectionModeAnimation.value(1.);
		return translation * progress;
	}
	return 0;
}

QPoint InnerWidget::mapPointToItem(
		QPoint point,
		const Element *view) const {
	if (!view) {
		return QPoint();
	}
	return point - QPoint(selectionViewOffset(view), itemTop(view));
}

bool InnerWidget::eventHook(QEvent *e) {
	if (e->type() == QEvent::TouchBegin
		|| e->type() == QEvent::TouchUpdate
		|| e->type() == QEvent::TouchEnd
		|| e->type() == QEvent::TouchCancel) {
		const auto ev = static_cast<QTouchEvent*>(e);
		if (ev->device()->type() == base::TouchDevice::TouchScreen) {
			touchEvent(ev);
			return true;
		}
	}
	return RpWidget::eventHook(e);
}

void InnerWidget::onTouchSelect() {
	_touchSelect = true;
	mouseActionStart(_touchPos, Qt::LeftButton);
}

void InnerWidget::onTouchScrollTimer() {
	const auto nowTime = crl::now();
	if (_touchScrollState == Ui::TouchScrollState::Acceleration
		&& _touchWaitingAcceleration
		&& (nowTime - _touchAccelerationTime) > 40) {
		_touchScrollState = Ui::TouchScrollState::Manual;
		touchResetSpeed();
	} else if (_touchScrollState == Ui::TouchScrollState::Auto
		|| _touchScrollState == Ui::TouchScrollState::Acceleration) {
		const auto elapsed = int32(nowTime - _touchTime);
		const auto delta = _touchSpeed * elapsed / 1000;
		const auto hasScrolled = !delta.isNull();
		if (hasScrolled) {
			_scrollToSignal.fire_copy(_visibleTop - delta.y());
		}
		if (_touchSpeed.isNull() || !hasScrolled) {
			_touchScrollState = Ui::TouchScrollState::Manual;
			_touchScroll = false;
			_touchScrollTimer.cancel();
		} else {
			_touchTime = nowTime;
		}
		touchDeaccelerate(elapsed);
	}
}

void InnerWidget::touchUpdateSpeed() {
	HistoryView::UpdateTouchSpeed(
		_touchSpeed,
		_touchSpeedTime,
		_touchPrevPos,
		_touchPrevPosValid,
		_touchPos,
		_touchScrollState);
}

void InnerWidget::touchResetSpeed() {
	_touchSpeed = QPoint();
	_touchPrevPosValid = false;
}

void InnerWidget::touchDeaccelerate(int32 elapsed) {
	const auto x = _touchSpeed.x();
	const auto y = _touchSpeed.y();
	_touchSpeed.setX((x == 0)
		? x
		: (x > 0)
		? std::max(0, x - elapsed)
		: std::min(0, x + elapsed));
	_touchSpeed.setY((y == 0)
		? y
		: (y > 0)
		? std::max(0, y - elapsed)
		: std::min(0, y + elapsed));
}

void InnerWidget::touchEvent(QTouchEvent *e) {
	if (e->type() == QEvent::TouchCancel) {
		if (!_touchInProgress) {
			return;
		}
		_touchInProgress = false;
		_touchSelectTimer.cancel();
		_touchScroll = _touchSelect = false;
		_touchScrollState = Ui::TouchScrollState::Manual;
		mouseActionCancel();
		return;
	}

	if (!e->touchPoints().isEmpty()) {
		_touchPrevPos = _touchPos;
		_touchPos = e->touchPoints().cbegin()->screenPos().toPoint();
	}

	switch (e->type()) {
	case QEvent::TouchBegin: {
		if (_menu) {
			e->accept();
			return;
		}
		if (_touchInProgress || e->touchPoints().isEmpty()) {
			return;
		}
		_touchInProgress = true;
		if (_touchScrollState == Ui::TouchScrollState::Auto) {
			_touchScrollState = Ui::TouchScrollState::Acceleration;
			_touchWaitingAcceleration = true;
			_touchAccelerationTime = crl::now();
			touchUpdateSpeed();
			_touchStart = _touchPos;
		} else {
			_touchScroll = false;
			_touchSelectTimer.callOnce(QApplication::startDragTime());
		}
		_touchSelect = false;
		_touchStart = _touchPrevPos = _touchPos;
	} break;

	case QEvent::TouchUpdate: {
		if (!_touchInProgress) {
			return;
		}
		if (_touchSelect) {
			mouseActionUpdate(_touchPos);
		} else if (!_touchScroll
			&& ((_touchPos - _touchStart).manhattanLength()
				>= QApplication::startDragDistance())) {
			_touchSelectTimer.cancel();
			_touchScroll = true;
			touchUpdateSpeed();
		}
		if (_touchScroll) {
			if (_touchScrollState == Ui::TouchScrollState::Manual) {
				touchScrollUpdated(_touchPos);
			} else if (_touchScrollState
					== Ui::TouchScrollState::Acceleration) {
				touchUpdateSpeed();
				_touchAccelerationTime = crl::now();
				if (_touchSpeed.isNull()) {
					_touchScrollState = Ui::TouchScrollState::Manual;
				}
			}
		}
	} break;

	case QEvent::TouchEnd: {
		if (!_touchInProgress) {
			return;
		}
		_touchInProgress = false;
		const auto notMoved = (_touchPos - _touchStart).manhattanLength()
			< QApplication::startDragDistance();
		auto weak = base::make_weak(this);
		if (_touchSelect) {
			if (notMoved) {
				mouseActionFinish(_touchPos, Qt::RightButton);
				auto contextMenu = QContextMenuEvent(
					QContextMenuEvent::Mouse,
					mapFromGlobal(_touchPos),
					_touchPos);
				showContextMenu(&contextMenu, true);
			}
			_touchScroll = false;
		} else if (_touchScroll) {
			if (_touchScrollState == Ui::TouchScrollState::Manual) {
				_touchScrollState = Ui::TouchScrollState::Auto;
				_touchPrevPosValid = false;
				_touchScrollTimer.callEach(15);
				_touchTime = crl::now();
			} else if (_touchScrollState == Ui::TouchScrollState::Auto) {
				_touchScrollState = Ui::TouchScrollState::Manual;
				_touchScroll = false;
				touchResetSpeed();
			} else if (_touchScrollState
					== Ui::TouchScrollState::Acceleration) {
				_touchScrollState = Ui::TouchScrollState::Auto;
				_touchWaitingAcceleration = false;
				_touchPrevPosValid = false;
			}
		} else if (notMoved) {
			mouseActionStart(_touchPos, Qt::LeftButton);
			mouseActionFinish(_touchPos, Qt::LeftButton);
		}
		if (weak) {
			_touchSelectTimer.cancel();
			_touchSelect = false;
		}
	} break;
	}
}

void InnerWidget::touchScrollUpdated(const QPoint &screenPos) {
	_touchPos = screenPos;
	_scrollToSignal.fire_copy(_visibleTop - (_touchPos - _touchPrevPos).y());
	touchUpdateSpeed();
}

InnerWidget::~InnerWidget() {
	_beingDestroyed = true;
	clearViewPointers();
	base::take(_items);
}

} // namespace MessageHistory
