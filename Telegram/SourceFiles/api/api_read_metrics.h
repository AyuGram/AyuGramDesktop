/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "api/api_read_metric.h"
#include "base/timer.h"
#include "mtproto/sender.h"

class ApiWrap;
class PeerData;

namespace Api {

class ReadMetrics final {
public:
	explicit ReadMetrics(not_null<ApiWrap*> api);

	[[nodiscard]] bool enabled() const { return _enabled.current(); }
	[[nodiscard]] rpl::producer<bool> enabledValue() const { return _enabled.value(); }
	void add(not_null<PeerData*> peer, FinalizedReadMetric metric);

private:
	void send();

	MTP::Sender _api;
	base::flat_map<
		not_null<PeerData*>,
		std::vector<FinalizedReadMetric>> _pending;
	base::flat_map<not_null<PeerData*>, mtpRequestId> _requests;
	base::Timer _timer;
	rpl::variable<bool> _enabled = false;
	rpl::lifetime _lifetime;

};

} // namespace Api
