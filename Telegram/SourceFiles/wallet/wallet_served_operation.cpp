/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "wallet/wallet_served_operation.h"

namespace Wallet {
namespace {

[[nodiscard]] ServedMessage ServedMessageFromServer(
		const MTPpayments_StarGiftOnchainOfferTxMessage &message) {
	const auto &data = message.data();
	auto result = ServedMessage{
		.destination = qs(data.vdestination()),
		.value = int64(data.vvalue().v),
		.mode = data.vmode().v,
		.body = data.vbody().v,
	};
	if (const auto init = data.vinit_state()) {
		const auto &fields = init->data();
		result.init = ServedInitState{
			.code = fields.vcode().v,
			.data = fields.vdata().v,
		};
	}
	return result;
}

[[nodiscard]] std::vector<ServedMessage> ServedMessagesFromServer(
		const MTPVector<MTPpayments_StarGiftOnchainOfferTxMessage> &list) {
	auto result = std::vector<ServedMessage>();
	result.reserve(list.v.size());
	for (const auto &message : list.v) {
		result.push_back(ServedMessageFromServer(message));
	}
	return result;
}

} // namespace

ServedOperation ServedOperationFromSale(
		const MTPpayments_StarGiftOnchainSalePayload &answer) {
	return answer.match([](
			const MTPDpayments_starGiftOnchainSalePayload &data) {
		return ServedOperation{
			.messages = { ServedMessage{
				.destination = qs(data.vnft_address()),
				.value = int64(data.vamount().v),
				.body = data.vpayload().v,
			} },
			.gaslessAvailable = data.is_gasless_available(),
		};
	}, [](const MTPDpayments_starGiftOnchainFixedSalePayload &data) {
		auto result = ServedOperation{
			.messages = ServedMessagesFromServer(data.vmessages()),
			.saleAddress = qs(data.vsale_address()),
		};
		if (const auto gasless = data.vgasless_messages()) {
			result.gaslessMessages = ServedMessagesFromServer(*gasless);
		}
		return result;
	});
}

ServedOperation ServedOperationFromOffer(
		const MTPpayments_StarGiftOnchainOfferTx &answer) {
	const auto &data = answer.data();
	auto result = ServedOperation{
		.messages = { ServedMessageFromServer(data.vmessage()) },
	};
	if (const auto gasless = data.vgasless_message()) {
		result.gaslessMessages.push_back(ServedMessageFromServer(*gasless));
	}
	return result;
}

} // namespace Wallet
