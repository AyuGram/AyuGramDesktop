/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtGui/QColor>

class QPainter;
class QRectF;
class QString;

namespace Media::Captions {

struct PaintStyle {
	QColor text = QColor(Qt::white);
	QColor background = QColor(0, 0, 0, 170);
	double maxWidthRatio = .86;
	double bottomMarginRatio = .06;
	double fontWidthRatio = .045;
	int minFontSize = 12;
	int maxFontSize = 42;
};

void Paint(
	QPainter *p,
	const QRectF &rect,
	const QString &text,
	const PaintStyle &style = {});

} // namespace Media::Captions
