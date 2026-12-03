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

enum class SpamRecoveryStart {
	Started,
	AlreadyActive,
	Ineligible,
};

struct SpamRecoveryHooks {
	Fn<void(
		Fn<void(const MTPBool&)> done,
		Fn<void(bool showError)> fail)> send;
	Fn<void()> applySuccess;
};

class SpamRecovery final {
public:
	using Generations = base::flat_map<PeerId, uint64>;

	SpamRecoveryStart report(
		PeerId peer,
		bool eligible,
		SpamRecoveryHooks hooks,
		Fn<void()> success,
		Fn<void()> failure);
	[[nodiscard]] bool active(PeerId peer) const;
	[[nodiscard]] uint64 generation(PeerId peer) const;
	[[nodiscard]] Generations generations() const;
	[[nodiscard]] Generations snapshot() const;
	[[nodiscard]] bool trustSpam(const Generations &snapshot, PeerId peer) const;

private:
	struct Entry {
		Fn<void()> applySuccess;
		Fn<void()> success;
		Fn<void()> failure;
	};

	enum class Result { Recovered, Failed, SilentFailure };

	void finish(PeerId peer, const std::shared_ptr<Entry> &entry, Result result);

	base::flat_map<PeerId, std::shared_ptr<Entry>> _active;
	Generations _generations;
};

} // namespace Api
