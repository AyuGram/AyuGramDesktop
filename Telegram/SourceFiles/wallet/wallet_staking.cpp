/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "wallet/wallet_staking.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDataStream>
#include <QtCore/QIODevice>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Wallet {
namespace {

constexpr auto kDepositReserve = int64(1'000'000'000);
constexpr auto kFeeReserve = int64(60'000'000);

constexpr auto kSnapshotVersion = quint32(1);
constexpr auto kSnapshotLifetime = 24 * 60 * 60;

[[nodiscard]] QByteArray WalletBinding(const QString &address, const QByteArray &key) {
	return QCryptographicHash::hash(address.toUtf8() + '\0' + key, QCryptographicHash::Sha256);
}

} // namespace

bool ValidStakingPosition(const StakingPosition &p) {
	return std::isfinite(p.apr * 100.) && p.apr >= 0. && p.staked >= 0
		&& p.available >= 0 && p.pending >= 0 && p.closesAt >= 0;
}

QByteArray EncodeStakingSnapshot(
		const QString &address,
		const QByteArray &key,
		const StakingSnapshot &snapshot) {
	const auto &p = snapshot.position;
	if (!ValidStakingPosition(p) || snapshot.updated <= 0 || address.isEmpty() || key.size() != 32) {
		return {};
	}
	auto bytes = QByteArray();
	auto stream = QDataStream(&bytes, QIODevice::WriteOnly);
	stream.setVersion(QDataStream::Qt_5_1);
	const auto binding = WalletBinding(address, key);
	stream << kSnapshotVersion;
	stream.writeRawData(binding.constData(), binding.size());
	stream << snapshot.updated << quint8(p.halted | (p.depositsClosed << 1))
		<< p.apr << p.staked << p.available << p.pending << p.closesAt;
	return (stream.status() == QDataStream::Ok) ? bytes : QByteArray();
}

std::optional<StakingSnapshot> DecodeStakingSnapshot(
		const QByteArray &bytes,
		const QString &address,
		const QByteArray &key,
		int32 now) {
	if (address.isEmpty() || key.size() != 32 || bytes.isEmpty()) {
		return std::nullopt;
	}
	auto stream = QDataStream(bytes);
	stream.setVersion(QDataStream::Qt_5_1);
	auto version = quint32();
	auto binding = QByteArray(32, '\0');
	stream >> version;
	if (version != kSnapshotVersion || stream.readRawData(binding.data(), binding.size()) != binding.size()
		|| binding != WalletBinding(address, key)) {
		return std::nullopt;
	}
	auto snapshot = StakingSnapshot();
	auto &p = snapshot.position;
	auto flags = quint8();
	stream >> snapshot.updated >> flags >> p.apr >> p.staked >> p.available >> p.pending >> p.closesAt;
	if (!stream.atEnd() || stream.status() != QDataStream::Ok || flags > 3
		|| !ValidStakingPosition(p) || snapshot.updated <= 0 || snapshot.updated > now
		|| int64(now) - snapshot.updated > kSnapshotLifetime) {
		return std::nullopt;
	}
	p.halted = (flags & 1);
	p.depositsClosed = (flags & 2);
	return snapshot;
}

int64 StakingMaximum(
		StakingDirection direction,
		const StakingPosition &position,
		int64 balance) {
	if (position.halted) {
		return 0;
	} else if (direction == StakingDirection::Withdraw) {
		return std::max(int64(0), position.staked);
	}
	const auto reserves = kDepositReserve + kFeeReserve;
	return (!position.depositsClosed && balance > reserves)
		? balance - reserves
		: 0;
}

std::optional<int64> StakingRequestValue(
		StakingDirection direction,
		int64 amount,
		int64 maximum) {
	if (amount <= 0 || amount > maximum) {
		return std::nullopt;
	} else if (direction == StakingDirection::Withdraw) {
		return amount;
	} else if (amount > std::numeric_limits<int64>::max() - kDepositReserve) {
		return std::nullopt;
	}
	return amount + kDepositReserve;
}

std::optional<int64> StakingConfirmedAmount(
		StakingDirection direction,
		int64 amount,
		bool all,
		int64 attached) {
	if (amount <= 0 || attached <= 0) {
		return std::nullopt;
	} else if (direction == StakingDirection::Withdraw) {
		return amount;
	}
	const auto net = attached - kDepositReserve;
	return (net > 0 && (all || net <= amount))
		? std::make_optional(net)
		: std::nullopt;
}

StakingSplit StakingPayout(int64 amount, const StakingPosition &position) {
	const auto total = std::clamp(amount, int64(0), std::max(int64(0), position.staked));
	const auto immediate = std::clamp(position.available, int64(0), total);
	return { immediate, total - immediate };
}

} // namespace Wallet
