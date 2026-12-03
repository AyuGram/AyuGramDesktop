/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <string>
#include <string_view>
#include <optional>

namespace Wallet {
struct ServedOperation;
} // namespace Wallet

namespace Ui {

struct StarsLotPayloadShape {
	int messages = 0;
	int gaslessMessages = 0;
	int64 value = 0;
	bool destinationEmpty = true;
	bool bodyEmpty = true;
	bool saleAddressEmpty = true;
};

[[nodiscard]] bool StarsLotPayloadCompatible(
	bool fixedSale,
	const StarsLotPayloadShape &shape);
struct StarsLotOperationApproval {
	int64 value = 0;
	std::string destination;
	std::string body;
	bool hasMode = false;
	int32 mode = 0;
	bool hasInitState = false;
	std::string initCode;
	std::string initData;
	int gaslessMessages = 0;
	bool gaslessAvailable = false;
	std::string saleAddress;
};

[[nodiscard]] StarsLotPayloadShape StarsLotShapeFromServed(
	const Wallet::ServedOperation &operation);
[[nodiscard]] StarsLotOperationApproval StarsLotApprovalFromServed(
	const Wallet::ServedOperation &operation);
[[nodiscard]] std::string StarsLotPayloadFingerprint(
	const StarsLotOperationApproval &approval);

struct StarsLotQuoteAction {
	enum class Type : uchar {
		None,
		RequestQuote,
		ShowQuote,
		Sign,
		Error,
	};

	Type type = Type::None;
	int64 expectedAmount = 0;
	int64 amount = 0;
	uint64 serial = 0;
};

class StarsLotQuoteFlow final {
public:
	[[nodiscard]] StarsLotQuoteAction begin();
	[[nodiscard]] StarsLotQuoteAction confirm();
	[[nodiscard]] StarsLotQuoteAction answered(
		int64 amount,
		int64 expectedAmount,
		uint64 serial,
		std::string_view payloadFingerprint = {});
	[[nodiscard]] StarsLotQuoteAction priceChanged(
		int64 expectedAmount,
		uint64 serial);

	void signingDismissed();

	[[nodiscard]] int64 displayedAmount() const;
	[[nodiscard]] bool waiting() const;

private:
	[[nodiscard]] StarsLotQuoteAction requestQuote(int64 expectedAmount);

	int64 _displayedAmount = 0;
	std::string _displayedPayload;
	uint64 _nextSerial = 0;
	uint64 _activeSerial = 0;
	bool _waiting = false;
	bool _signing = false;
};

} // namespace Ui
