/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "media/media_captions.h"

#include <QtGui/QPainter>
#include <QtGui/QFontMetricsF>

namespace Media::Captions {

void Paint(
		QPainter *p,
		const QRectF &rect,
		const QString &text,
		const PaintStyle &style) {
	if (!p || text.isEmpty() || rect.isEmpty()) {
		return;
	}
	const auto size = std::clamp(
		int(std::lround(rect.width() * style.fontWidthRatio)),
		style.minFontSize,
		style.maxFontSize);
	auto font = p->font();
	font.setPixelSize(size);
	const auto metrics = QFontMetricsF(font);
	const auto flags = int(Qt::AlignCenter | Qt::TextWordWrap);
	const auto width = std::max(rect.width() * style.maxWidthRatio, 1.);
	const auto bounds = metrics.boundingRect(
		QRectF(0., 0., width, rect.height()),
		flags,
		text);
	const auto paddingX = size * .58;
	const auto paddingY = size * .34;
	const auto bubble = QRectF(
		rect.center().x() - bounds.width() / 2. - paddingX,
		rect.bottom() - rect.height() * style.bottomMarginRatio
			- bounds.height() - paddingY * 2.,
		bounds.width() + paddingX * 2.,
		bounds.height() + paddingY * 2.).intersected(rect);
	if (bubble.isEmpty()) {
		return;
	}
	p->save();
	p->setClipRect(rect);
	p->setRenderHint(QPainter::Antialiasing);
	p->setRenderHint(QPainter::TextAntialiasing);
	p->setPen(Qt::NoPen);
	p->setBrush(style.background);
	p->drawRoundedRect(bubble, size * .42, size * .42);
	p->setFont(font);
	p->setPen(style.text);
	p->drawText(
		QRectF(
			bubble.left() + paddingX,
			bubble.top() + paddingY,
			bubble.width() - paddingX * 2.,
			bubble.height() - paddingY * 2.),
		flags,
		text);
	p->restore();
}

} // namespace Media::Captions
