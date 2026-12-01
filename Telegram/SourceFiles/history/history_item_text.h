/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/flat_map.h"
#include "data/data_msg_id.h"
#include "iv/iv_rich_page.h"

class HistoryItem;

namespace Data {
struct Group;
} // namespace Data

enum class HistorySelectedTextMode {
	Read,
	CopyPreview,
	Copy,
};

using HistoryCopiedVoiceNames = base::flat_map<FullMsgId, QString>;

struct HistorySelectedTextEntry {
	not_null<HistoryItem*> item;
	const Data::Group *group = nullptr;
};

TextForMimeData HistoryItemText(
	not_null<HistoryItem*> item,
	const QString &voiceName = {});
[[nodiscard]] Iv::RichPageBlocksSlice HistoryItemRichBlocks(
	not_null<HistoryItem*> item);
TextForMimeData HistoryGroupText(not_null<const Data::Group*> group);
TextForMimeData HistorySelectedItemsText(
	const std::vector<HistorySelectedTextEntry> &entries,
	bool richContext,
	const HistoryCopiedVoiceNames &voiceNames = {});
