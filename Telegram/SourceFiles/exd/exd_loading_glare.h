// Part of the plugin engine ported from exDesktop (GPL-3.0),
// https://github.com/metawka/exDesktop
#pragma once

#include "ui/chat/message_bubble.h"

namespace Exd {

[[nodiscard]] QBrush LoadingBrush(QRect rect, bool animated);

void PaintLoading(
	QPainter &p,
	QRect rect,
	int radius = 0,
	bool paused = false);

[[nodiscard]] QBrush LoadingBrush(QPainter &p, QRect rect, bool paused = false);
void PaintLoadingRows(QPainter &p, QRect area, bool paused = false);
void PaintLoadingReply(QPainter &p, QRect area, bool paused = false);

void PaintLoadingMessages(QPainter &p, QRect area, bool broadcast);

void PaintLoadingMedia(
	QPainter &p,
	QRect rect,
	std::optional<Ui::BubbleRounding> rounding,
	bool paused);

} // namespace Exd
