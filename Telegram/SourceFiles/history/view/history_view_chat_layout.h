// This is the source code of AyuGram for Desktop.

#pragma once

#include "ayu/ayu_settings.h"
#include "styles/style_chat_helpers.h"
#include "ui/style/style_core.h"

#include <QtGui/QPainterPath>
#include <QtGui/QRegion>
#include <QtWidgets/QWidget>

#include <algorithm>

namespace HistoryView {

struct ChatContentLayout {
	int left = 0;
	int width = 0;
	int margin = 0;
};

inline ChatContentLayout ComputeChatContentLayout(int width, int tabsSkip) {
	const auto &settings = AyuSettings::getInstance();
	const auto available = std::max(width - tabsSkip, 0);
	const auto margin = settings.centerChat() ? st::chatContentMargin : 0;
	const auto content = margin
		? std::clamp(
			available - 2 * margin,
			0,
			style::ConvertScale(settings.chatContentWidth()))
		: available;
	return { tabsSkip + (available - content) / 2, content, margin };
}

inline void RoundChatControl(QWidget *widget, int radius) {
	if (radius > 0) {
		auto path = QPainterPath();
		path.addRoundedRect(QRectF(widget->rect()), radius, radius);
		const auto mask = QRegion(path.toFillPolygon().toPolygon());
		if (widget->mask() != mask) {
			widget->setMask(mask);
		}
	} else if (!widget->mask().isEmpty()) {
		widget->clearMask();
	}
}

} // namespace HistoryView
