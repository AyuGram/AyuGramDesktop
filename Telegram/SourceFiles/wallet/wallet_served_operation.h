/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "scheme.h"

namespace Wallet {

struct ServedInitState {
	QByteArray code;
	QByteArray data;
};

struct ServedMessage {
	QString destination;
	int64 value = 0;
	std::optional<int32> mode;
	QByteArray body;
	std::optional<ServedInitState> init;
};

struct ServedOperation {
	std::vector<ServedMessage> messages;
	std::vector<ServedMessage> gaslessMessages;
	QString saleAddress;
	QString giftSlug;
	bool gaslessAvailable = false;
};

[[nodiscard]] ServedOperation ServedOperationFromSale(
	const MTPpayments_StarGiftOnchainSalePayload &answer);
[[nodiscard]] ServedOperation ServedOperationFromOffer(
	const MTPpayments_StarGiftOnchainOfferTx &answer);

} // namespace Wallet
