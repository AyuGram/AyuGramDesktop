/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "data/data_gift_resale_filter.h"

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {

class VerticalLayout;

void AddGiftMarketSearch(
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	not_null<VerticalLayout*> container,
	not_null<rpl::variable<Data::ResaleGiftsFilter>*> filter,
	const QString &initialTitle,
	bool starsShown,
	bool tonShown);

} // namespace Ui
