// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

#include "ui/widgets/buttons.h"
#include "ui/painter.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/effects/animation_value.h"
#include "styles/style_basic.h"
#include <QtGui/QPainterPath>

namespace Exd::Md3 {

[[nodiscard]] inline QColor PlaqueBg(QColor base) {
	return anim::color(base, st::windowFg->c, 0.055);
}

inline int RowGap() {
	return std::max(1, style::ConvertScale(1));
}

inline QPainterPath RowShape(QRectF r, bool first, bool last, bool horizontal = false) {
	const auto limit = std::min(r.width(), r.height()) / 2.;
	const auto big = std::min<double>(style::ConvertScale(18), limit);
	const auto small = std::min<double>(style::ConvertScale(4), limit);
	const auto a = first ? big : small;
	const auto b = last ? big : small;
	const auto tr = horizontal ? b : a;
	const auto bl = horizontal ? a : b;
	auto path = QPainterPath();
	path.moveTo(r.left() + a, r.top());
	path.lineTo(r.right() - tr, r.top());
	path.arcTo(r.right() - 2 * tr, r.top(), 2 * tr, 2 * tr, 90, -90);
	path.lineTo(r.right(), r.bottom() - b);
	path.arcTo(r.right() - 2 * b, r.bottom() - 2 * b, 2 * b, 2 * b, 0, -90);
	path.lineTo(r.left() + bl, r.bottom());
	path.arcTo(r.left(), r.bottom() - 2 * bl, 2 * bl, 2 * bl, 270, -90);
	path.lineTo(r.left(), r.top() + a);
	path.arcTo(r.left(), r.top(), 2 * a, 2 * a, 180, -90);
	path.closeSubpath();
	return path;
}

[[nodiscard]] inline bool PaintRow(
		QPainter &p,
		not_null<QWidget*> row,
		bool over,
		Fn<void()> ripple = nullptr) {
	return false;
}

inline void PaintListRow(
		QPainter &p,
		QRect rect,
		bool first,
		bool last,
		bool over,
		QColor base) {
	const auto inset = style::ConvertScale(10);
	const auto area = rect.adjusted(inset, first ? 0 : RowGap(), -inset, 0);
	auto hq = PainterHighQualityEnabler(p);
	p.fillRect(rect, base);
	p.fillPath(
		RowShape(area, first, last),
		anim::color(
			PlaqueBg(base),
			st::windowFg->c,
			over ? 0.035 : 0.));
}

inline void PaintCard(QPainter &p, QRect rect, int divider = 0) {
	const auto color = PlaqueBg(st::windowBg->c);
	const auto lower = divider + RowGap();
	if (divider <= rect.top() || lower >= rect.bottom()) {
		p.fillPath(RowShape(rect, true, true), color);
		return;
	}
	auto upper = rect;
	upper.setBottom(divider - 1);
	rect.setTop(lower);
	p.fillPath(RowShape(upper, true, false), color);
	p.fillPath(RowShape(rect, false, true), color);
}

// Join adjacent cards only within the same vertical layout.
inline not_null<Ui::VerticalLayout*> AddGroupedCard(
		not_null<Ui::VerticalLayout*> layout,
		QMargins margins) {
	const auto previous = layout->count()
		? layout->widgetAt(layout->count() - 1).get()
		: nullptr;
	const auto joined = previous && previous->property("exdInfoRow").toBool();
	if (joined) {
		margins.setTop(RowGap());
		previous->setProperty("exdNextRow", true);
		previous->update();
	}
	margins.setBottom(0);
	const auto card = layout->add(
		object_ptr<Ui::VerticalLayout>(layout), margins, style::al_justify);
	card->setProperty("exdInfoRow", true);
	card->setProperty("exdJoined", joined);
	card->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(card);
		auto hq = PainterHighQualityEnabler(p);
		p.fillPath(RowShape(card->rect(), !joined,
			!card->property("exdNextRow").toBool()), PlaqueBg(st::windowBg->c));
	}, card->lifetime());
	return card;
}

} // namespace Exd::Md3
