/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/star_gift_stars_lot_flow.h"

#include "wallet/wallet_served_operation.h"

namespace Ui {

bool StarsLotPayloadCompatible(
		bool fixedSale,
		const StarsLotPayloadShape &shape) {
	if (fixedSale) {
		return false;
	}
	return shape.messages == 1
		&& !shape.gaslessMessages
		&& shape.value > 0
		&& !shape.destinationEmpty
		&& !shape.bodyEmpty
		&& shape.saleAddressEmpty;
}

StarsLotPayloadShape StarsLotShapeFromServed(
		const Wallet::ServedOperation &operation) {
	const auto message = operation.messages.empty()
		? nullptr
		: &operation.messages.front();
	return {
		.messages = int(operation.messages.size()),
		.gaslessMessages = int(operation.gaslessMessages.size()),
		.value = message ? message->value : int64(0),
		.destinationEmpty = !message || message->destination.isEmpty(),
		.bodyEmpty = !message || message->body.isEmpty(),
		.saleAddressEmpty = operation.saleAddress.isEmpty(),
	};
}

StarsLotOperationApproval StarsLotApprovalFromServed(
		const Wallet::ServedOperation &operation) {
	if (operation.messages.empty()) {
		return {};
	}
	const auto &message = operation.messages.front();
	const auto bytes = [](const QByteArray &value) {
		return std::string(value.constData(), value.size());
	};
	return {
		.value = message.value,
		.destination = message.destination.toStdString(),
		.body = bytes(message.body),
		.hasMode = message.mode.has_value(),
		.mode = message.mode.value_or(0),
		.hasInitState = message.init.has_value(),
		.initCode = message.init ? bytes(message.init->code) : std::string(),
		.initData = message.init ? bytes(message.init->data) : std::string(),
		.gaslessMessages = int(operation.gaslessMessages.size()),
		.gaslessAvailable = operation.gaslessAvailable,
		.saleAddress = operation.saleAddress.toStdString(),
	};
}

std::string StarsLotPayloadFingerprint(
		const StarsLotOperationApproval &approval) {
	const auto append = [](std::string &result, std::string_view value) {
		result.append(std::to_string(value.size()));
		result.push_back(':');
		result.append(value);
		result.push_back('|');
	};
	auto result = std::string();
	result.append(std::to_string(approval.value));
	result.push_back('|');
	append(result, approval.destination);
	append(result, approval.body);
	result.push_back(approval.hasMode ? '1' : '0');
	result.push_back('|');
	result.append(std::to_string(approval.mode));
	result.push_back('|');
	result.push_back(approval.hasInitState ? '1' : '0');
	result.push_back('|');
	append(result, approval.initCode);
	append(result, approval.initData);
	result.append(std::to_string(approval.gaslessMessages));
	result.push_back('|');
	result.push_back(approval.gaslessAvailable ? '1' : '0');
	result.push_back('|');
	append(result, approval.saleAddress);
	return result;
}

StarsLotQuoteAction StarsLotQuoteFlow::begin() {
	_displayedAmount = 0;
	_displayedPayload.clear();
	_signing = false;
	_activeSerial = 0;
	_waiting = false;
	return requestQuote(0);
}

StarsLotQuoteAction StarsLotQuoteFlow::confirm() {
	return (!_waiting && !_signing && _displayedAmount > 0)
		? requestQuote(_displayedAmount)
		: StarsLotQuoteAction();
}

StarsLotQuoteAction StarsLotQuoteFlow::answered(
		int64 amount,
		int64 expectedAmount,
		uint64 serial,
		std::string_view payloadFingerprint) {
	if (!_waiting || serial != _activeSerial) {
		return {};
	}
	_waiting = false;
	_activeSerial = 0;
	if (amount <= 0) {
		_displayedAmount = 0;
		_displayedPayload.clear();
		return { .type = StarsLotQuoteAction::Type::Error };
	} else if (!expectedAmount) {
		_displayedAmount = amount;
		_displayedPayload = std::string(payloadFingerprint);
		return {
			.type = StarsLotQuoteAction::Type::ShowQuote,
			.amount = amount,
			.serial = serial,
		};
	}
	if (expectedAmount != _displayedAmount) {
		return { .type = StarsLotQuoteAction::Type::Error };
	}
	const auto exact = (amount == expectedAmount)
		&& (payloadFingerprint == _displayedPayload);
	if (!exact) {
		_displayedAmount = amount;
		_displayedPayload = std::string(payloadFingerprint);
	}
	_signing = exact;
	return exact
		? StarsLotQuoteAction{
			.type = StarsLotQuoteAction::Type::Sign,
			.expectedAmount = expectedAmount,
			.amount = amount,
			.serial = serial,
		}
		: StarsLotQuoteAction{
			.type = StarsLotQuoteAction::Type::ShowQuote,
			.expectedAmount = expectedAmount,
			.amount = amount,
			.serial = serial,
		};
}

StarsLotQuoteAction StarsLotQuoteFlow::priceChanged(
		int64 expectedAmount,
		uint64 serial) {
	if (!_waiting || serial != _activeSerial) {
		return {};
	}
	_waiting = false;
	_activeSerial = 0;
	if (!expectedAmount) {
		_displayedAmount = 0;
		return { .type = StarsLotQuoteAction::Type::Error };
	}
	_displayedAmount = 0;
	return requestQuote(0);
}

void StarsLotQuoteFlow::signingDismissed() {
	_signing = false;
}

int64 StarsLotQuoteFlow::displayedAmount() const {
	return _displayedAmount;
}

bool StarsLotQuoteFlow::waiting() const {
	return _waiting;
}

StarsLotQuoteAction StarsLotQuoteFlow::requestQuote(int64 expectedAmount) {
	_waiting = true;
	_activeSerial = ++_nextSerial;
	return {
		.type = StarsLotQuoteAction::Type::RequestQuote,
		.expectedAmount = expectedAmount,
		.serial = _activeSerial,
	};
}

} // namespace Ui
