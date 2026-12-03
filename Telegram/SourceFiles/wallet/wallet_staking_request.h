/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "scheme.h"
#include "wallet/wallet_staking.h"

#include <variant>

namespace Wallet {

using StakingRequest = std::variant<MTPwallet_Stake, MTPwallet_Unstake>;

[[nodiscard]] inline StakingRequest MakeStakingRequest(
		StakingDirection direction,
		int64 value,
		bool all) {
	if (direction == StakingDirection::Deposit) {
		using Method = MTPwallet_Stake;
		const auto flags = all ? Method::Flag::f_stake_all : Method::Flags();
		return Method(MTP_flags(flags), MTP_long(value));
	}
	using Method = MTPwallet_Unstake;
	const auto flags = all ? Method::Flag::f_withdraw_all : Method::Flags();
	return Method(MTP_flags(flags), MTP_long(value));
}

} // namespace Wallet
