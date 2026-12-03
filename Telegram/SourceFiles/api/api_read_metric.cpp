/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_read_metric.h"

namespace Api {

MTPInputMessageReadMetric FinalizedReadMetric::toTL() const {
	using Flag = MTPDinputMessageReadMetric::Flag;
	const auto flags = (context.recommendation ? Flag::f_recommendation_id | Flag::f_recommendation_rank : Flag())
		| (context.role.isEmpty() ? Flag() : Flag::f_recommendation_role)
		| (context.surface.isEmpty() ? Flag() : Flag::f_surface)
		| (eventTime ? Flag::f_event_time : Flag());
	return MTP_inputMessageReadMetric(
		MTP_int(msgId.bare), MTP_long(viewId),
		MTP_int(timeInViewMs), MTP_int(activeTimeInViewMs),
		MTP_int(heightToViewportRatioPermille), MTP_int(seenRangeRatioPermille),
		MTP_flags(flags), MTP_long(context.recommendation.value_or(0)),
		MTP_int(context.rank), MTP_string(context.role),
		MTP_string(context.surface), MTP_int(eventTime));
}

} // namespace Api
