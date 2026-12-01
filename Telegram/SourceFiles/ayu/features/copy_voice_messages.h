/*
This file is part of AyuGram Desktop.

For license and copyright information please follow this link:
https://github.com/AyuGram/AyuGramDesktop/blob/dev/LEGAL
*/
#pragma once

#include "history/history_item_text.h"

namespace Main {
class Session;
} // namespace Main

namespace Ayu {

[[nodiscard]] HistoryCopiedVoiceNames PrepareCopiedVoiceMessages(
	not_null<Main::Session*> session,
	const std::vector<HistorySelectedTextEntry> &entries,
	HistorySelectedTextMode mode);

} // namespace Ayu
