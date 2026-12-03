/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "ui/abstract_button.h"

class HistoryItem;

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {

class ChatStyle;

[[nodiscard]] object_ptr<AbstractButton> NewsFeedArticle(
	not_null<QWidget*> parent,
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item,
	std::shared_ptr<ChatStyle> style,
	Fn<void()> open);

} // namespace Ui
