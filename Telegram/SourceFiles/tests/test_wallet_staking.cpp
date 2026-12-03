/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "wallet/wallet_staking.h"

#include "tests/test_named_checks.hpp"

namespace {

using namespace Wallet;

[[nodiscard]] QString DepositLimits() {
	const auto position = StakingPosition{ .staked = 5000, .available = 3000 };
	const auto stake = StakingDirection::Deposit;
	const auto max = StakingMaximum(stake, position, 4'060'000'000);
	const auto amount = StakingRequestValue(stake, max, max);
	if (max != 3'000'000'000 || amount != 4'000'000'000
		|| StakingRequestValue(stake, max + 1, max)
		|| StakingRequestValue(stake, 0, max)
		|| StakingRequestValue(stake, INT64_MAX, INT64_MAX)
		|| StakingMaximum(stake, position, INT64_MIN)) {
		return u"Invalid staking limit or reserve"_q;
	}
	return {};
}

[[nodiscard]] QString PoolPolicy() {
	auto position = StakingPosition{ .staked = 5000, .available = 3000 };
	position.depositsClosed = true;
	const auto withdraw = StakingDirection::Withdraw;
	const auto split = StakingPayout(4500, position);
	if (StakingMaximum(StakingDirection::Deposit, position, INT64_MAX)
		|| StakingMaximum(withdraw, position, 10) != 5000
		|| StakingRequestValue(withdraw, 5000, 5000) != 5000
		|| split.immediate != 3000 || split.deferred != 1500) {
		return u"Pool policy or withdrawal split changed"_q;
	}
	position.halted = true;
	return StakingMaximum(withdraw, position, 10)
		? u"Halted pool permitted withdrawal"_q : QString();
}

[[nodiscard]] QString PreparedAmounts() {
	const auto stake = StakingDirection::Deposit;
	const auto withdraw = StakingDirection::Withdraw;
	if (StakingConfirmedAmount(stake, 210, false, 1'000'000'209) != 209
		|| StakingConfirmedAmount(stake, 210, false, 1'000'000'211)
		|| StakingConfirmedAmount(stake, 210, true, 1'000'000'212) != 212
		|| StakingConfirmedAmount(stake, 210, true, 999)
		|| StakingConfirmedAmount(withdraw, 500, true, 60) != 500
		|| StakingConfirmedAmount(withdraw, 500, false, 0)) {
		return u"Unexpected amount in the signing confirmation"_q;
	}
	return {};
}

[[nodiscard]] QString CachedStakingPosition() {
	const auto data = StakingSnapshot{
		.position = { false, true, 0.045, 7'000'000'000, 2, 1, 1500 },
		.updated = 1000,
	};
	const auto address = u"wallet-a"_q;
	const auto key = QByteArray(32, 'k');
	const auto bytes = EncodeStakingSnapshot(address, key, data);
	const auto read = DecodeStakingSnapshot(bytes, address, key, 1020);
	if (!read || *read != data || bytes.isEmpty()
		|| DecodeStakingSnapshot(bytes, u"wallet-b"_q, key, 1020)
		|| DecodeStakingSnapshot(bytes, address, QByteArray(32, 'p'), 1020)
		|| DecodeStakingSnapshot(bytes.chopped(1), address, key, 1020)
		|| DecodeStakingSnapshot(bytes + 'x', address, key, 1020)
		|| DecodeStakingSnapshot(bytes, address, key, 1000 + 2 * 86400)) {
		return u"Cached balance, wallet isolation or expiry failed"_q;
	}
	auto invalid = data;
	invalid.position.apr = std::numeric_limits<double>::quiet_NaN();
	return EncodeStakingSnapshot(address, key, invalid).isEmpty()
		? QString() : u"Invalid staking data was cached"_q;
}

} // namespace

int main() {
	return Test::NamedChecks::Run({
		{ "Deposit maximum, reserve and overflow", DepositLimits },
		{ "Halted pools and split withdrawals", PoolPolicy },
		{ "Server-adjusted amounts and excess debits", PreparedAmounts },
		{ "Wallet-bound position cache and malformed data", CachedStakingPosition },
	});
}
