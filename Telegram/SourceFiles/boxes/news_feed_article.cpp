/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/news_feed_article.h"

#include "core/click_handler_types.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_item_preview.h"
#include "main/main_session.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/painter.h"
#include "window/window_session_controller.h"

#include "styles/style_chat.h"

namespace Ui {
namespace {

[[nodiscard]] style::TextStyle NewsExpandedTextStyle() {
	auto result = st::messageTextStyle;
	result.font = style::font(
		st::messageTextStyle.font->size(),
		result.font->flags(),
		result.font->family());
	return result;
}

class Article final
	: public AbstractButton
	, private HistoryView::SimpleElementDelegate {
public:
	Article(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item,
		std::shared_ptr<ChatStyle> style,
		Fn<void()> open);
	~Article();

private:
	HistoryView::Context elementContext() override {
		return HistoryView::Context::ContactPreview;
	}
	const style::TextStyle *elementCustomTextStyle() override {
		return &_textStyle;
	}
	int resizeGetHeight(int width) override;
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	[[nodiscard]] ClickHandlerPtr linkAt(QPoint point) const;
	void relayout();

	const FullMsgId _id;
	const std::shared_ptr<ChatStyle> _style;
	const style::TextStyle _textStyle;
	std::unique_ptr<HistoryView::Element> _view;
	ClickHandlerPtr _pressedLink;
};

Article::Article(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item,
	std::shared_ptr<ChatStyle> style,
	Fn<void()> open)
: AbstractButton(parent)
, SimpleElementDelegate(controller, crl::guard(this, [=] { update(); }))
, _id(item->fullId())
, _style(std::move(style))
, _textStyle(NewsExpandedTextStyle())
, _view(item->createView(this)) {
	auto &data = controller->session().data();
	setAccessibleName(item->toPreview({ .generateImages = false }).text.text);
	setClickedCallback(std::move(open));
	data.viewRepaintRequest() | rpl::on_next([=, this](Data::RequestViewRepaint event) {
		if (event.view.get() == _view.get()) {
			update();
		}
	}, lifetime());
	data.viewResizeRequest() | rpl::on_next([=, this](not_null<HistoryView::Element*> view) {
		if (view.get() == _view.get()) {
			crl::on_main(this, [=] { relayout(); });
		}
	}, lifetime());
	data.itemViewRefreshRequest() | rpl::on_next([=, this](not_null<const HistoryItem*> changed) {
		if (_view && changed == _view->data()) {
			_view = _view->data()->createView(this);
			relayout();
		}
	}, lifetime());
	data.itemRemoved() | rpl::on_next([=, this](not_null<const HistoryItem*> removed) {
		if (_view && removed == _view->data()) {
			_pressedLink.reset();
			_view.reset();
			relayout();
		}
	}, lifetime());
}

Article::~Article() {
	lifetime().destroy();
}

ClickHandlerPtr Article::linkAt(QPoint point) const {
	return (_view && rect().contains(point)) ? _view->textState(point, {}).link : nullptr;
}

void Article::mousePressEvent(QMouseEvent *event) {
	if (event->button() == Qt::LeftButton) {
		_pressedLink = linkAt(event->pos());
		if (_pressedLink) {
			event->accept();
			return;
		}
	}
	AbstractButton::mousePressEvent(event);
}

void Article::mouseReleaseEvent(QMouseEvent *event) {
	if (event->button() == Qt::LeftButton) {
		const auto link = base::take(_pressedLink);
		const auto released = linkAt(event->pos());
		if (link) {
			event->accept();
			if (released == link) {
				ActivateClickHandler(this, link, ClickContext{
					.button = Qt::LeftButton,
					.other = QVariant::fromValue(ClickHandlerContext{
						.itemId = _id,
						.sessionWindow = base::make_weak(controller()),
						.show = controller()->uiShow(),
					}),
				});
			}
			return;
		} else if (released || !_view) {
			setOver(false);
		}
	}
	AbstractButton::mouseReleaseEvent(event);
}

void Article::relayout() {
	resizeToWidth(width());
	update();
}

int Article::resizeGetHeight(int width) {
	return (_view && width > 0) ? _view->resizeGetHeight(width) : 0;
}

void Article::paintEvent(QPaintEvent *event) {
	if (!_view) {
		return;
	}
	auto painter = Painter(this);
	painter.setClipRect(event->rect());
	const auto owner = controller();
	auto context = owner->defaultChatTheme()->preparePaintContext(
		_style.get(), rect(), rect(), event->rect(),
		owner->isGifPausedAtLeastFor(Window::GifPauseReason::Layer));
	context.outbg = _view->hasOutLayout();
	_view->draw(painter, context);
}

} // namespace

object_ptr<AbstractButton> NewsFeedArticle(
		not_null<QWidget*> parent,
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item,
		std::shared_ptr<ChatStyle> style,
		Fn<void()> open) {
	return object_ptr<Article>(parent, controller, item, std::move(style), std::move(open));
}

} // namespace Ui
