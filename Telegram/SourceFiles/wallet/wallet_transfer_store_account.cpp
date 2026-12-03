/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "wallet/wallet_transfer_store.h"

#include "storage/storage_account.h"

namespace Wallet {
namespace {

const auto kStorageKey = u"presentation/submitted-transfers"_q;

} // namespace

std::optional<SubmittedTransferStore> ReadSubmittedTransferStore(
		Storage::Account &local) {
	using State = Storage::WalletEngineValue::State;
	const auto value = local.readWalletEngineValue(kStorageKey);
	if (value.state == State::Absent) {
		return SubmittedTransferStore();
	}
	return (value.state == State::Read)
		? DecodeSubmittedTransferStore(value.bytes)
		: std::nullopt;
}

bool WriteSubmittedTransferStore(
		Storage::Account &local,
		const SubmittedTransferStore &store) {
	const auto bytes = EncodeSubmittedTransferStore(store);
	return bytes && local.writeWalletEngineValue(kStorageKey, *bytes);
}

} // namespace Wallet
