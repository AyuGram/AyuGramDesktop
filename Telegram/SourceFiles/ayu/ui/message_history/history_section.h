// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "window/section_widget.h"
#include "window/section_memento.h"
#include "ayu/ui/message_history/history_item.h"
#include "mtproto/sender.h"
#include "ui/controls/swipe_handler_data.h"
// don't reformat includes above

namespace Ui {
class ScrollArea;
class PlainShadow;
class FlatButton;
} // namespace Ui

namespace Profile {
class BackButton;
} // namespace Profile

namespace HistoryView {
class TopBarWidget;
} // namespace HistoryView

namespace MessageHistory {

class FixedBar;
class InnerWidget;
class SectionMemento;

class Widget final : public Window::SectionWidget {
public:
	Widget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		FullMsgId itemId,
		ID topicId);

	not_null<PeerData*> channel() const;
	Dialogs::RowDescriptor activeChat() const override;

	bool hasTopBarShadow() const override {
		return true;
	}

	QPixmap grabForShowAnimation(const Window::SectionSlideParams &params) override;

	bool showInternal(
		not_null<Window::SectionMemento*> memento,
		const Window::SectionShow &params) override;
	std::shared_ptr<Window::SectionMemento> createMemento() override;

	void setInternalState(const QRect &geometry, not_null<SectionMemento*> memento);

	// Float player interface.
	bool floatPlayerHandleWheelEvent(QEvent *e) override;
	QRect floatPlayerAvailableRect() override;

protected:
	void resizeEvent(QResizeEvent *e) override;
	void paintEvent(QPaintEvent *e) override;

	void showAnimatedHook(
		const Window::SectionSlideParams &params) override;
	void showFinishedHook() override;
	void doSetInnerFocus() override;

private:
	void onScroll();
	void updateAdaptiveLayout();
	void saveState(not_null<SectionMemento*> memento);
	void restoreState(not_null<SectionMemento*> memento);
	void setupShortcuts();
	void setupSwipeBack();

	object_ptr<Ui::ScrollArea> _scroll;
	QPointer<InnerWidget> _inner;
	object_ptr<FixedBar> _fixedBar;
	object_ptr<Ui::PlainShadow> _fixedBarShadow;
	object_ptr<HistoryView::TopBarWidget> _selectionBar;
	FullMsgId _itemId;
	ID _topicId = 0;
	Ui::Controls::SwipeBackResult _swipeBackData;

};

class SectionMemento : public Window::SectionMemento {
public:
	using Element = HistoryView::Element;

	SectionMemento(not_null<PeerData*> peer, FullMsgId itemId, ID topicId)
	: _peer(peer)
	, _itemId(itemId)
	, _topicId(topicId) {
	}

	object_ptr<Window::SectionWidget> createWidget(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column,
		const QRect &geometry) override;

	not_null<PeerData*> getPeer() const {
		return _peer;
	}

	FullMsgId getItemId() const {
		return _itemId;
	}

	ID getTopicId() const {
		return _topicId;
	}

	void setScrollTop(int scrollTop) {
		_scrollTop = scrollTop;
	}

	int getScrollTop() const {
		return _scrollTop;
	}

	void setItems(
		std::vector<OwnedItem> &&items,
		std::set<uint64> &&eventIds,
		base::flat_map<not_null<const HistoryItem*>, ID> &&itemIds,
		bool upLoaded,
		bool downLoaded) {
		_items = std::move(items);
		_messageIds = std::move(eventIds);
		_itemIds = std::move(itemIds);
		_upLoaded = upLoaded;
		_downLoaded = downLoaded;
	}

	std::vector<OwnedItem> takeItems() {
		return std::move(_items);
	}

	std::set<uint64> takeMessageIds() {
		return std::move(_messageIds);
	}

	base::flat_map<not_null<const HistoryItem*>, ID> takeItemIds() {
		return std::move(_itemIds);
	}

	bool upLoaded() const {
		return _upLoaded;
	}

	bool downLoaded() const {
		return _downLoaded;
	}

	void setSearchQuery(QString &&query) {
		_searchQuery = std::move(query);
	}

	QString takeSearchQuery() {
		return std::move(_searchQuery);
	}

private:
	not_null<PeerData*> _peer;
	FullMsgId _itemId;
	ID _topicId = 0;
	int _scrollTop = 0;
	std::vector<OwnedItem> _items;
	std::set<uint64> _messageIds;
	base::flat_map<not_null<const HistoryItem*>, ID> _itemIds;
	bool _upLoaded = false;
	bool _downLoaded = true;
	QString _searchQuery;

};

} // namespace MessageHistory
