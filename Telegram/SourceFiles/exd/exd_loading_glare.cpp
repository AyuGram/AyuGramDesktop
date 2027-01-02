// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#include "exd/exd_loading_glare.h"

#include "ui/chat/chat_style_radius.h"
#include "ui/effects/skeleton_glare.h"
#include "ui/painter.h"
#include "ui/round_rect.h"
#include "styles/style_window.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

namespace Exd {
namespace {

// Only objects painted again can request another frame. Batch by widget
// so a grid of thumbnails does not create a timer for each file.
bool RequestFrame(QPainter &p, QRect rect) {
	const auto device = p.device();
	if (!device || device->devType() != QInternal::Widget) {
		return false;
	}
	const auto widget = static_cast<QWidget*>(device);
	// combinedTransform includes the device scale. QWidget::update takes
	// logical coordinates, including for a translated painter in a list.
	const auto inverse = 1. / widget->devicePixelRatioF();
	const auto logical = p.combinedTransform()
		* QTransform::fromScale(inverse, inverse);
	const auto area = logical.mapRect(QRectF(rect))
		.toAlignedRect()
		.intersected(widget->rect());
	if (area.isEmpty() || !widget->isVisible()) {
		return false;
	}
	struct Frame {
		QPointer<QWidget> widget;
		QRegion dirty;
	};
	static auto frames = std::vector<Frame>();
	for (auto &frame : frames) {
		if (frame.widget == widget) {
			frame.dirty += area;
			return true;
		}
	}
	if (frames.empty()) {
		QTimer::singleShot(33, qApp, [] {
			for (const auto &frame : base::take(frames)) {
				if (frame.widget && frame.widget->isVisible()) {
					frame.widget->update(frame.dirty);
				}
			}
		});
	}
	frames.push_back({ widget, QRegion(area) });
	return true;
}

} // namespace

QBrush LoadingBrush(QRect rect, bool animated) {
	auto color = st::windowSubTextFg->c;
	color.setAlphaF(.19);
	if (!animated) {
		return QBrush(color);
	}
	auto light = color;
	light.setAlphaF(.09);
	const auto phase = (crl::now() % 1400) / 1400.;
	const auto start = rect.x() + rect.width() * (2 * phase - 1);
	return QBrush(Ui::Skeleton::Gradient(start, rect.width(), color, light));
}

QBrush LoadingBrush(QPainter &p, QRect rect, bool paused) {
	const auto animate = !paused && !anim::Disabled() && RequestFrame(p, rect);
	return LoadingBrush(rect, animate);
}

void PaintLoading(QPainter &p, QRect rect, int radius, bool paused) {
	if (rect.isEmpty()) {
		return;
	}
	const auto brush = LoadingBrush(p, rect, paused);
	if (radius <= 0) {
		p.fillRect(rect, brush);
	} else {
		p.save();
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(brush);
		p.drawRoundedRect(rect, radius, radius);
		p.restore();
	}
}

void PaintLoadingRows(QPainter &p, QRect area, bool paused) {
	if (area.isEmpty()) {
		return;
	}
	p.save();
	p.translate(area.topLeft());
	if (style::RightToLeft()) {
		p.translate(area.width(), 0);
		p.scale(-1., 1.);
	}
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	p.setBrush(LoadingBrush(p, QRect(QPoint(), area.size()), paused));
	const auto step = std::min(area.height(), style::ConvertScale(62));
	const auto gap = style::ConvertScale(12);
	const auto size = step - gap;
	const auto line = style::ConvertScale(9);
	const auto left = size + 2 * gap;
	const auto space = area.width() - left - gap;
	for (auto y = 0; size > 0 && space > 0 && y + step <= area.height(); y += step) {
		const auto center = y + step / 2;
		const auto fraction = 48 + (y / step * 17 + 23) % 45;
		p.drawEllipse(gap, center - size / 2, size, size);
		p.drawRoundedRect(left, center - line * 3 / 2, space * fraction / 170, line, line / 2., line / 2.);
		p.drawRoundedRect(left, center + line / 2, space * fraction / 100, line, line / 2., line / 2.);
	}
	p.restore();
}

void PaintLoadingReply(QPainter &p, QRect area, bool paused) {
	const auto line = area.height() / 2;
	for (auto i = 0; i != 2; ++i) {
		const auto width = i ? area.width() : area.width() * 2 / 3;
		const auto x = area.x() + (style::RightToLeft() ? area.width() - width : 0);
		const auto y = area.y() + line / 4 + i * line;
		PaintLoading(p, QRect(x, y, width, line / 2), line / 4, paused);
	}
}

void PaintLoadingMessages(QPainter &p, QRect area, bool broadcast) {
	const auto gap = style::ConvertScale(12);
	const auto step = style::ConvertScale(72);
	const auto side = std::max(gap, (area.width() - style::ConvertScale(760)) / 2);
	const auto available = area.width() - 2 * side;
	if (available < step) {
		return;
	}
	p.save();
	p.setClipRect(area, Qt::IntersectClip);
	p.translate(area.topLeft());
	if (style::RightToLeft()) {
		p.translate(area.width(), 0);
		p.scale(-1., 1.);
	}
	for (auto i = 0; i < area.height() / step; ++i) {
		const auto top = area.height() - (i + 1) * step;
		const auto width = available * (broadcast ? 82 : 35 + (17 * i + 29) % 42) / 100;
		const auto left = side + ((!broadcast && i % 3 == 1) ? available - width : 0);
		PaintLoading(p, QRect(left, top, width, step - gap), gap);
	}
	p.restore();
}

void PaintLoadingMedia(
		QPainter &p,
		QRect rect,
		std::optional<Ui::BubbleRounding> rounding,
		bool paused) {
	if (!rounding) {
		PaintLoading(p, rect, Ui::BubbleRadiusSmall(), paused);
		return;
	}
	p.save();
	p.setClipPath(Ui::ComplexRoundedRectPath(
		rect,
		Ui::BubbleCornerRadius(rounding->topLeft),
		Ui::BubbleCornerRadius(rounding->topRight),
		Ui::BubbleCornerRadius(rounding->bottomLeft),
		Ui::BubbleCornerRadius(rounding->bottomRight)), Qt::IntersectClip);
	PaintLoading(p, rect, 0, paused);
	p.restore();
}

} // namespace Exd
