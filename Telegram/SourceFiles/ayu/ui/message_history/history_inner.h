// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/ui/message_history/history_item.h"
#include "ayu/ui/message_history/history_section.h"
#include "base/timer.h"
#include "history/history_message_selection.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_element.h"
#include "menu/menu_antispam_validator.h"
#include "mtproto/sender.h"
#include "ui/effects/animations.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/tooltip.h"
#include "ui/dragging_scroll_manager.h"
#include "ui/rp_widget.h"

struct ChatRestrictionsInfo;

namespace Main {
class Session;
} // namespace Main

namespace HistoryView {
class Element;
struct TextState;
struct StateRequest;
enum class CursorState : char;
enum class PointState : char;
} // namespace HistoryView

namespace Ui {
class PopupMenu;
class ChatStyle;
struct PeerUserpicView;
} // namespace Ui

namespace Window {
class SessionController;
} // namespace Window

namespace Data {
class Thread;
} // namespace Data

namespace Api {
struct SendOptions;
} // namespace Api

namespace MessageHistory {

class SectionMemento;

class InnerWidget final
	: public Ui::RpWidget
	, public Ui::AbstractTooltipShower
	, public HistoryView::ElementDelegate {
public:
	InnerWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		FullMsgId itemId,
		ID topicId);

	[[nodiscard]] Main::Session &session() const;

	[[nodiscard]] not_null<Ui::ChatTheme*> theme() const {
		return _theme.get();
	}

	[[nodiscard]] rpl::producer<int> scrollToSignal() const;

	[[nodiscard]] not_null<PeerData*> peer() const {
		return _peer;
	}

	// Set the correct scroll position after being resized.
	void restoreScrollPosition();

	void resizeToWidth(int newWidth, int minHeight) {
		_minHeight = minHeight;
		return RpWidget::resizeToWidth(newWidth);
	}

	void saveState(not_null<SectionMemento*> memento);
	void restoreState(not_null<SectionMemento*> memento);

	void applySearch(const QString &query);

	[[nodiscard]] rpl::producer<int> selectedCountChanges() const;
	[[nodiscard]] MessageIdsList getSelectedIds() const;
	void forwardSelected();
	void confirmDeleteSelected();
	void clearSelected();

	// Ui::AbstractTooltipShower interface.
	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

	// HistoryView::ElementDelegate interface.
	HistoryView::Context elementContext() override;
	bool elementUnderCursor(
		not_null<const HistoryView::Element*> view) override;
	HistoryView::SelectionModeResult elementInSelectionMode(
		const HistoryView::Element *view) override;
	bool elementIntersectsRange(
		not_null<const HistoryView::Element*> view,
		int from,
		int till) override;
	void elementStartStickerLoop(
		not_null<const HistoryView::Element*> view) override;
	void elementShowPollResults(
		not_null<PollData*> poll,
		FullMsgId context) override;
	void elementShowAddPollOption(
		not_null<HistoryView::Element*> view,
		not_null<PollData*> poll,
		FullMsgId context,
		QRect optionRect) override;
	void elementSubmitAddPollOption(FullMsgId context) override;
	void elementOpenPhoto(
		not_null<PhotoData*> photo,
		FullMsgId context) override;
	void elementOpenDocument(
		not_null<DocumentData*> document,
		FullMsgId context,
		bool showInMediaView = false) override;
	bool elementScrollToLocalY(
		not_null<const HistoryView::Element*> view,
		int localTop) override;
	void elementCancelUpload(const FullMsgId &context) override;
	void elementShowTooltip(
		const TextWithEntities &text,
		Fn<void()> hiddenCallback) override;
	void elementShowHiddenSenderTooltip(
		FullMsgId itemId,
		const TextWithEntities &text) override;
	bool elementAnimationsPaused() override;
	bool elementHideReply(
		not_null<const HistoryView::Element*> view) override;
	bool elementShownUnread(
		not_null<const HistoryView::Element*> view) override;
	void elementSendBotCommand(
		const QString &command,
		const FullMsgId &context) override;
	void elementSearchInList(
		const QString &query,
		const FullMsgId &context) override;
	void elementHandleViaClick(not_null<UserData*> bot) override;
	HistoryView::ElementChatMode elementChatMode() override;
	not_null<Ui::PathShiftGradient*> elementPathShiftGradient() override;
	void elementReplyTo(const FullReplyTo &to) override;
	void elementStartInteraction(
		not_null<const HistoryView::Element*> view) override;
	void elementStartPremium(
		not_null<const HistoryView::Element*> view,
		HistoryView::Element *replacing) override;
	void elementCancelPremium(
		not_null<const HistoryView::Element*> view) override;
	void elementStartEffect(
		not_null<const HistoryView::Element*> view,
		HistoryView::Element *replacing) override;
	QString elementAuthorRank(
		not_null<const HistoryView::Element*> view) override;
	bool elementHideTopicButton(
		not_null<const HistoryView::Element*> view) override;
	HistoryView::GramReadLine *elementGramReadLine() override;

	~InnerWidget();

protected:
	void visibleTopBottomUpdated(
		int visibleTop,
		int visibleBottom) override;

	void paintEvent(QPaintEvent *e) override;
	void keyPressEvent(QKeyEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void mouseDoubleClickEvent(QMouseEvent *e) override;
	void enterEventHook(QEnterEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	bool eventHook(QEvent *e) override;

	// Resizes content and counts natural widget height for the desired width.
	int resizeGetHeight(int newWidth) override;

private:
	using Element = HistoryView::Element;

	enum class Direction {
		Up,
		Down,
	};

	enum class MouseAction {
		None,
		PrepareDrag,
		Dragging,
		PrepareSelect,
		Selecting,
	};

	enum class SelectAction {
		Select,
		Deselect,
		Invert,
	};

	enum class DragSelectAction {
		None,
		Selecting,
		Deselecting,
	};

	enum class EnumItemsDirection {
		TopToBottom,
		BottomToTop,
	};

	using TextState = HistoryView::TextState;
	using CursorState = HistoryView::CursorState;
	using PointState = HistoryView::PointState;
	using StateRequest = HistoryView::StateRequest;

	void mouseActionStart(const QPoint &screenPos, Qt::MouseButton button);
	void mouseActionUpdate(const QPoint &screenPos);
	void mouseActionFinish(const QPoint &screenPos, Qt::MouseButton button);
	void mouseActionCancel();
	void updateSelected();
	void performDrag();
	int itemTop(not_null<const Element*> view) const;
	void repaintItem(const Element *view);
	void refreshItem(not_null<const Element*> view);
	void resizeItem(not_null<Element*> view);
	[[nodiscard]] int selectionViewOffset(
		not_null<const Element*> view) const;
	QPoint mapPointToItem(QPoint point, const Element *view) const;

	void showContextMenu(QContextMenuEvent *e, bool showFromTouch = false);

	void touchEvent(QTouchEvent *e);
	void touchScrollUpdated(const QPoint &screenPos);
	void touchResetSpeed();
	void touchUpdateSpeed();
	void touchDeaccelerate(int32 elapsed);
	void onTouchSelect();
	void onTouchScrollTimer();
	void savePhotoToFile(not_null<PhotoData*> photo);
	void saveDocumentToFile(not_null<DocumentData*> document);
	void copyContextImage(not_null<PhotoData*> photo);
	void showStickerPackInfo(not_null<DocumentData*> document);
	void cancelContextDownload(not_null<DocumentData*> document);
	void showContextInFolder(not_null<DocumentData*> document);
	void openContextGif(FullMsgId itemId);
	void copyContextText(FullMsgId itemId);
	void copySelectedText();
	TextForMimeData getSelectedText() const;

	[[nodiscard]] bool hasSelectedItems() const;
	[[nodiscard]] HistoryView::SelectionModeResult inSelectionMode() const;
	[[nodiscard]] TextSelection itemRenderSelection(
		not_null<const Element*> view) const;
	void selectItem(not_null<HistoryItem*> item);
	void changeSelection(not_null<HistoryItem*> item, SelectAction action);
	void pushSelectedItems();
	void updateDragSelection(not_null<Element*> view, QPoint point);
	void applyDragSelection();
	void clearDragSelection();
	[[nodiscard]] not_null<Data::Thread*> replyThread() const;
	[[nodiscard]] bool canReply() const;
	[[nodiscard]] HistoryItem *editedItem() const;
	[[nodiscard]] HistoryItem *replyTarget(not_null<HistoryItem*> item);
	void replyToMessage(not_null<HistoryItem*> item);
	[[nodiscard]] HistoryView::SelectedQuote selectedQuote(
		not_null<HistoryItem*> item);
	void forwardItems(
		MessageIdsList ids,
		Fn<void()> successCallback = nullptr);
	void forwardItemsTo(
		const MessageIdsList &ids,
		std::vector<not_null<Data::Thread*>> threads,
		Api::SendOptions options);
	void deleteItems(MessageIdsList ids);
	void deleteItemsConfirmed(const MessageIdsList &ids);
	void removeItems(const base::flat_set<not_null<HistoryItem*>> &items);

	void clearViewPointers();
	void updateVisibleTopItem();
	void preloadMore(Direction direction);
	void itemsAdded(Direction direction, int addedCount);
	void updateSize();
	void updateMinMaxIds();
	void updateEmptyText();
	void paintEmpty(QPainter &p, not_null<const Ui::ChatStyle*> st);
	void addMessages(
		Direction direction,
		const std::vector<AyuMessageBase> &messages);
	Element *viewForItem(const HistoryItem *item);
	[[nodiscard]] bool myView(not_null<const Element*> view) const;

	void toggleScrollDateShown();
	void repaintScrollDateCallback();
	void checkPreloadMore();
	bool displayScrollDate() const;
	void scrollDateHide();
	void scrollDateCheck();
	void scrollDateCheckDownward();
	void scrollDateHideByTimer();

	// This function finds all history items that are displayed and calls template method
	// for each found message (in given direction) in the passed history with passed top offset.
	//
	// Method has "bool (*Method)(not_null<Element*> view, int itemtop, int itembottom)" signature
	// if it returns false the enumeration stops immidiately.
	template<EnumItemsDirection direction, typename Method>
	void enumerateItems(Method method);

	// This function finds all userpics on the left that are displayed and calls template method
	// for each found userpic (from the top to the bottom) using enumerateItems() method.
	//
	// Method has "bool (*Method)(not_null<Element*> view, int userpicTop)" signature
	// if it returns false the enumeration stops immediately.
	template<typename Method>
	void enumerateUserpics(Method method);

	// This function finds all date elements that are displayed and calls template method
	// for each found date element (from the bottom to the top) using enumerateItems() method.
	//
	// Method has "bool (*Method)(not_null<HistoryItem*> item, int itemtop, int dateTop)" signature
	// if it returns false the enumeration stops immediately.
	template<typename Method>
	void enumerateDates(Method method);

	const not_null<Window::SessionController*> _controller;
	const not_null<PeerData*> _peer;
	const FullMsgId _itemId;
	const ID _topicId = 0;
	const not_null<History*> _history;
	MTP::Sender _api;

	const std::unique_ptr<Ui::PathShiftGradient> _pathGradient;
	std::shared_ptr<Ui::ChatTheme> _theme;

	std::vector<OwnedItem> _items;
	std::set<uint64> _messageIds;
	base::flat_map<not_null<const HistoryItem*>, ID> _itemIds;
	std::map<not_null<const HistoryItem*>, not_null<Element*>> _itemsByData;
	base::flat_map<not_null<const HistoryItem*>, TimeId> _itemDates;
	base::flat_set<FullMsgId> _animatedStickersPlayed;
	base::flat_map<not_null<PeerData*>, Ui::PeerUserpicView> _userpics;
	base::flat_map<not_null<PeerData*>, Ui::PeerUserpicView> _userpicsCache;
	int _itemsTop = 0;
	int _itemsWidth = 0;
	int _itemsHeight = 0;

	int _minHeight = 0;
	int _visibleTop = 0;
	int _visibleBottom = 0;
	Element *_visibleTopItem = nullptr;
	int _visibleTopFromItem = 0;

	bool _scrollDateShown = false;
	bool _scrollDateAfterDayCrossing = false;
	bool _beingDestroyed = false;

	base::Timer _touchSelectTimer;
	base::Timer _touchScrollTimer;
	bool _touchScroll = false;
	bool _touchSelect = false;
	bool _touchInProgress = false;
	QPoint _touchStart, _touchPrevPos, _touchPos;
	Ui::TouchScrollState _touchScrollState = Ui::TouchScrollState::Manual;
	bool _touchPrevPosValid = false;
	bool _touchWaitingAcceleration = false;
	QPoint _touchSpeed;
	crl::time _touchSpeedTime = 0;
	crl::time _touchAccelerationTime = 0;
	crl::time _touchTime = 0;
	Ui::Animations::Simple _scrollDateOpacity;
	SingleQueuedInvokation _scrollDateCheck;
	base::Timer _scrollDateHideTimer;
	Element *_scrollDateLastItem = nullptr;
	int _scrollDateLastItemTop = 0;

	// Up - max, Down - min.
	ID _maxId = 0;
	ID _minId = 0;

	// Don't load anything until the memento was read.
	bool _upLoaded = true;
	bool _downLoaded = true;
	bool _loadingUp = false;
	bool _loadingDown = false;
	bool _isChatWide = false;
	int _loadRequestNum = 0;
	Ui::Text::String _emptyText;
	QString _searchQuery;

	MouseAction _mouseAction = MouseAction::None;
	TextSelectType _mouseSelectType = TextSelectType::Letters;
	QPoint _dragStartPosition;
	QPoint _mousePosition;
	Element *_mouseActionItem = nullptr;
	CursorState _mouseCursorState = CursorState();
	TextState _mouseTextAnchor;
	bool _pressWasInactive = false;

	Element *_selectedItem = nullptr;
	HistoryView::MessageSelection _selectedTextSelection;
	bool _wasSelectedText = false; // was some text selected in current drag action
	Qt::CursorShape _cursor = style::cur_default;

	base::unique_qptr<Ui::PopupMenu> _menu;

	base::flat_set<FullMsgId> _selected;
	base::flat_set<FullMsgId> _dragSelected;
	DragSelectAction _dragSelectAction = DragSelectAction::None;
	bool _dragSelectDirectionUp = false;
	mutable bool _lastInSelectionMode = false;
	mutable Ui::Animations::Simple _inSelectionModeAnimation;
	Ui::DraggingScrollManager _selectScroll;
	rpl::event_stream<int> _selectedCountChanges;

	QPoint _trippleClickPoint;
	base::Timer _trippleClickTimer;

	rpl::event_stream<int> _scrollToSignal;

};

} // namespace MessageHistory
