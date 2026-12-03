/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <optional>

namespace Wallet {

enum class StakingDirection { Deposit, Withdraw };

struct StakingPosition {
	bool halted = false;
	bool depositsClosed = false;
	double apr = 0.;
	int64 staked = 0;
	int64 available = 0;
	int64 pending = 0;
	int32 closesAt = 0;

	friend bool operator==(const StakingPosition &, const StakingPosition &) = default;
};

struct StakingSnapshot {
	StakingPosition position;
	int32 updated = 0;

	friend bool operator==(const StakingSnapshot &, const StakingSnapshot &) = default;
};

[[nodiscard]] bool ValidStakingPosition(const StakingPosition &position);
[[nodiscard]] QByteArray EncodeStakingSnapshot(
	const QString &address, const QByteArray &key, const StakingSnapshot &snapshot);
[[nodiscard]] std::optional<StakingSnapshot> DecodeStakingSnapshot(
	const QByteArray &bytes, const QString &address, const QByteArray &key, int32 now);

struct StakingSplit {
	int64 immediate = 0;
	int64 deferred = 0;
};

[[nodiscard]] int64 StakingMaximum(
	StakingDirection direction,
	const StakingPosition &position,
	int64 balance);
[[nodiscard]] std::optional<int64> StakingRequestValue(
	StakingDirection direction,
	int64 amount,
	int64 maximum);
[[nodiscard]] std::optional<int64> StakingConfirmedAmount(
	StakingDirection direction,
	int64 amount,
	bool all,
	int64 attached);
[[nodiscard]] StakingSplit StakingPayout(
	int64 amount,
	const StakingPosition &position);

} // namespace Wallet
