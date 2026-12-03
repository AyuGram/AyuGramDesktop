/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_peer_settings_requests.h"

namespace Api {

bool PeerSettingsRequests::start(PeerId peer, mtpRequestId id) {
	return _active.emplace(peer, id).second;
}

std::optional<mtpRequestId> PeerSettingsRequests::supersede(PeerId peer) {
	const auto i = _active.find(peer);
	if (i == _active.end()) {
		return std::nullopt;
	}
	const auto result = i->second;
	_active.erase(i);
	return result;
}

bool PeerSettingsRequests::finish(PeerId peer, mtpRequestId id) {
	const auto i = _active.find(peer);
	if (i == _active.end() || i->second != id) {
		return false;
	}
	_active.erase(i);
	return true;
}

bool PeerSettingsRequests::active(PeerId peer) const {
	return _active.contains(peer);
}

} // namespace Api
