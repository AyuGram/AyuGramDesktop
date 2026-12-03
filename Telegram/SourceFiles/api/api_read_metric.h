/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "scheme.h"
#include "data/data_msg_id.h"

namespace Api {

struct ReadMetricContext {
	QString surface;
	QString role;
	std::optional<uint64> recommendation;
	int rank = 0;

	friend bool operator==(const ReadMetricContext &, const ReadMetricContext &) = default;
};

struct FinalizedReadMetric {
	MsgId msgId = 0;
	uint64 viewId = 0;
	int timeInViewMs = 0;
	int activeTimeInViewMs = 0;
	int heightToViewportRatioPermille = 0;
	int seenRangeRatioPermille = 0;
	ReadMetricContext context;
	TimeId eventTime = 0;

	[[nodiscard]] MTPInputMessageReadMetric toTL() const;
};

} // namespace Api
