/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "api/api_spam_recovery.h"

namespace Api {

SpamRecoveryStart SpamRecovery::report(
		PeerId peer,
		bool eligible,
		SpamRecoveryHooks hooks,
		Fn<void()> success,
		Fn<void()> failure) {
	if (!eligible) {
		return SpamRecoveryStart::Ineligible;
	} else if (_active.contains(peer)) {
		return SpamRecoveryStart::AlreadyActive;
	}
	auto entry = std::make_shared<Entry>();
	entry->applySuccess = std::move(hooks.applySuccess);
	entry->success = std::move(success);
	entry->failure = std::move(failure);
	_active.emplace(peer, entry);
	hooks.send(
		[=, this](const MTPBool &) { finish(peer, entry, Result::Recovered); },
		[=, this](bool showError) {
			finish(peer, entry, showError ? Result::Failed : Result::SilentFailure);
		});
	return SpamRecoveryStart::Started;
}

bool SpamRecovery::active(PeerId peer) const {
	return _active.contains(peer);
}

uint64 SpamRecovery::generation(PeerId peer) const {
	const auto i = _generations.find(peer);
	return (i == _generations.end()) ? 0 : i->second;
}

SpamRecovery::Generations SpamRecovery::generations() const {
	return _generations;
}

SpamRecovery::Generations SpamRecovery::snapshot() const {
	return generations();
}

bool SpamRecovery::trustSpam(const Generations &snapshot, PeerId peer) const {
	const auto i = snapshot.find(peer);
	const auto captured = (i == snapshot.end()) ? uint64(0) : i->second;
	return generation(peer) == captured;
}

void SpamRecovery::finish(
		PeerId peer,
		const std::shared_ptr<Entry> &entry,
		Result result) {
	const auto i = _active.find(peer);
	if (i == _active.end() || i->second != entry) {
		return;
	}
	_active.erase(i);
	if (result == Result::Recovered) {
		++_generations[peer];
		if (entry->applySuccess) {
			entry->applySuccess();
		}
		if (entry->success) {
			entry->success();
		}
	} else if (result == Result::Failed && entry->failure) {
		entry->failure();
	}
}

} // namespace Api
