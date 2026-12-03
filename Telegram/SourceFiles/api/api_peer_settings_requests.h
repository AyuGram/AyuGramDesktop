/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/flat_map.h"
#include "scheme.h"
#include "data/data_peer_id.h"

namespace Api {

class PeerSettingsRequests final {
public:
	[[nodiscard]] bool start(PeerId peer, mtpRequestId id);
	[[nodiscard]] std::optional<mtpRequestId> supersede(PeerId peer);
	[[nodiscard]] bool finish(PeerId peer, mtpRequestId id);
	[[nodiscard]] bool active(PeerId peer) const;

private:
	base::flat_map<PeerId, mtpRequestId> _active;
};

} // namespace Api
