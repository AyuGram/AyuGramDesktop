/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "scheme.h"
#include "boxes/star_gift_stars_lot_flow.h"
#include "tests/test_named_checks.hpp"
#include "wallet/wallet_served_operation.h"
#include "wallet/wallet_transfer_store.h"

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

namespace {

[[nodiscard]] QString ReviewedQuote() {
	using Type = Ui::StarsLotQuoteAction::Type;
	auto flow = Ui::StarsLotQuoteFlow();
	const auto first = flow.begin();
	if (flow.answered(100, 0, first.serial).type != Type::ShowQuote) {
		return u"Missing initial quote"_q;
	}
	const auto confirm = flow.confirm();
	if (flow.confirm().type != Type::None) {
		return u"Duplicate quote request"_q;
	}
	const auto retry = flow.priceChanged(100, confirm.serial);
	if (retry.type != Type::RequestQuote || retry.expectedAmount != 0
		|| flow.answered(100, 100, confirm.serial).type != Type::None
		|| flow.answered(105, 0, retry.serial).type != Type::ShowQuote) {
		return u"Changed or delayed quote crossed approval"_q;
	}
	const auto reviewed = flow.confirm();
	if (reviewed.expectedAmount != 105
		|| flow.answered(105, 105, reviewed.serial).type != Type::Sign
		|| flow.answered(105, 105, reviewed.serial).type != Type::None
		|| flow.confirm().type != Type::None) {
		return u"A reviewed quote signed twice"_q;
	}
	flow.signingDismissed();
	if (flow.confirm().type != Type::RequestQuote) {
		return u"A cancelled signature could not request a fresh quote"_q;
	}
	const auto invalid = flow.begin();
	if (flow.answered(0, 0, invalid.serial).type != Type::Error || flow.waiting()) {
		return u"Invalid amount left the sheet busy"_q;
	}
	const auto changed = flow.begin();
	return flow.priceChanged(0, changed.serial).type == Type::Error
		? QString() : u"Initial failure retried without a new price"_q;
}

[[nodiscard]] MTPpayments_StarGiftOnchainOfferTxMessage LotTransactionMessage(
		const QString &destination,
		int64 value,
		int32 mode,
		const QByteArray &body,
		bool initState) {
	if (initState) {
		using Flag = MTPDpayments_starGiftOnchainOfferTxMessage::Flag;
		return MTP_payments_starGiftOnchainOfferTxMessage(
			MTP_flags(Flag::f_init_state),
			MTP_string(destination),
			MTP_long(value),
			MTP_int(mode),
			MTP_bytes(body),
			MTP_payments_starGiftOnchainOfferTxInitState(
				MTP_bytes(QByteArray("code")),
				MTP_bytes(QByteArray("data"))));
	}
	return MTP_payments_starGiftOnchainOfferTxMessage(
		MTP_flags(0),
		MTP_string(destination),
		MTP_long(value),
		MTP_int(mode),
		MTP_bytes(body),
		MTPpayments_StarGiftOnchainOfferTxInitState());
}

[[nodiscard]] QString ExactPayloadAndSaleShape() {
	using Type = Ui::StarsLotQuoteAction::Type;
	const auto canonical = MTP_payments_starGiftOnchainSalePayload(
		MTP_flags(0),
		MTP_string(u"nft"_q),
		MTP_long(100),
		MTP_bytes(QByteArray("body")));
	const auto fixedMessage = LotTransactionMessage(
		u"destination"_q,
		100,
		3,
		QByteArray("body"),
		true);
	const auto gaslessMessage = LotTransactionMessage(
		u"destination"_q,
		100,
		3,
		QByteArray("gasless"),
		false);
	using FixedFlag = MTPDpayments_starGiftOnchainFixedSalePayload::Flag;
	const auto fixed = MTP_payments_starGiftOnchainFixedSalePayload(
		MTP_flags(FixedFlag::f_gasless_messages),
		MTP_string(u"sale"_q),
		MTP_vector<MTPpayments_StarGiftOnchainOfferTxMessage>(1, fixedMessage),
		MTP_vector<MTPpayments_StarGiftOnchainOfferTxMessage>(1, gaslessMessage));
	if (canonical.type() != mtpc_payments_starGiftOnchainSalePayload
		|| fixed.type() != mtpc_payments_starGiftOnchainFixedSalePayload) {
		return u"Sale payload constructor coverage is incomplete"_q;
	}
	const auto canonicalOperation = Wallet::ServedOperationFromSale(canonical);
	const auto fixedOperation = Wallet::ServedOperationFromSale(fixed);
	if (canonicalOperation.messages.size() != 1
		|| canonicalOperation.messages.front().destination != u"nft"_q
		|| canonicalOperation.messages.front().value != 100
		|| canonicalOperation.messages.front().body != QByteArray("body")
		|| fixedOperation.messages.size() != 1
		|| fixedOperation.messages.front().mode != 3
		|| !fixedOperation.messages.front().init
		|| fixedOperation.messages.front().init->code != QByteArray("code")
		|| fixedOperation.gaslessMessages.size() != 1
		|| fixedOperation.saleAddress != u"sale"_q) {
		return u"Synthetic sale constructors did not convert exactly"_q;
	}
	if (Ui::StarsLotPayloadCompatible(
		true,
		Ui::StarsLotShapeFromServed(fixedOperation))) {
		return u"A fixed-sale constructor remained legal for a Stars lot"_q;
	}
	const auto shape = Ui::StarsLotShapeFromServed(canonicalOperation);
	if (!Ui::StarsLotPayloadCompatible(false, shape)
		|| Ui::StarsLotPayloadCompatible(true, shape)
		|| Ui::StarsLotPayloadCompatible(false, { .messages = 1, .value = 100 })
		|| Ui::StarsLotPayloadCompatible(false, { .messages = 1, .value = 100, .destinationEmpty = false })
		|| Ui::StarsLotPayloadCompatible(false, { .messages = 2, .value = 100, .destinationEmpty = false, .bodyEmpty = false, .saleAddressEmpty = true })
		|| Ui::StarsLotPayloadCompatible(false, { .messages = 1, .gaslessMessages = 1, .value = 100, .destinationEmpty = false, .bodyEmpty = false, .saleAddressEmpty = true })
		|| Ui::StarsLotPayloadCompatible(false, { .messages = 1, .value = 100, .destinationEmpty = false, .bodyEmpty = false, .saleAddressEmpty = false })) {
		return u"An incompatible or fixed-sale payload shape was accepted"_q;
	}
	auto approval = Ui::StarsLotApprovalFromServed(canonicalOperation);
	if (approval.value != 100 || approval.destination != "nft"
		|| approval.body != "body" || approval.hasMode
		|| approval.hasInitState || approval.gaslessMessages
		|| !approval.saleAddress.empty()) {
		return u"Canonical operation approval did not preserve the transaction"_q;
	}
	const auto fingerprint = [&](const Ui::StarsLotOperationApproval &value) {
		return Ui::StarsLotPayloadFingerprint(value);
	};
	const auto base = fingerprint(approval);
	const auto mutations = std::vector<Fn<void(Ui::StarsLotOperationApproval&)>>{
		[](Ui::StarsLotOperationApproval &v) { v.value = 101; },
		[](Ui::StarsLotOperationApproval &v) { v.body = "changed"; },
		[](Ui::StarsLotOperationApproval &v) { v.hasMode = true; v.mode = 3; },
		[](Ui::StarsLotOperationApproval &v) { v.hasInitState = true; v.initCode = "code"; },
		[](Ui::StarsLotOperationApproval &v) { v.initData = "data"; },
		[](Ui::StarsLotOperationApproval &v) { v.gaslessMessages = 1; },
		[](Ui::StarsLotOperationApproval &v) { v.gaslessAvailable = true; },
		[](Ui::StarsLotOperationApproval &v) { v.saleAddress = "sale"; },
	};
	for (const auto &mutate : mutations) {
		auto changed = approval;
		mutate(changed);
		if (fingerprint(changed) == base) {
			return u"A transaction-affecting payload mutation kept approval"_q;
		}
	}
	auto flow = Ui::StarsLotQuoteFlow();
	const auto first = flow.begin();
	const auto payload = base;
	auto replacedApproval = approval;
	replacedApproval.body = "changed";
	const auto replaced = fingerprint(replacedApproval);
	if (flow.answered(100, 0, first.serial, payload).type != Type::ShowQuote) {
		return u"Missing initial payload quote"_q;
	}
	const auto confirm = flow.confirm();
	if (flow.answered(100, 100, confirm.serial, replaced).type != Type::ShowQuote
		|| flow.answered(100, 100, confirm.serial, replaced).type != Type::None) {
		return u"A replaced payload signed without fresh confirmation"_q;
	}
	const auto reviewed = flow.confirm();
	return flow.answered(100, 100, reviewed.serial, replaced).type == Type::Sign
		? QString() : u"The exactly reviewed payload did not sign"_q;
}

[[nodiscard]] QString JournalRestart() {
	const auto address = u"0:"_q + QString(64, u'a');
	const auto key = QByteArray(32, 'b');
	const auto slug = u"Sample-42"_q;
	const auto record = Wallet::SubmittedTransferRecord{
		.recordId = u"sample-record"_q,
		.address = address,
		.publicKey = key,
		.operationId = "sample-operation",
		.destination = address,
		.giftSlug = slug,
		.amountNano = 105,
		.posted = 1000,
		.handoff = Wallet::TransferHandoff::Possible,
	};
	const auto encoded = Wallet::EncodeSubmittedTransferStore({ { record } });
	if (!encoded) {
		return u"Valid wallet journal could not be encoded"_q;
	}
	auto dir = QTemporaryDir();
	auto file = QFile(dir.filePath(u"journal"_q));
	if (!file.open(QIODevice::WriteOnly) || file.write(*encoded) != encoded->size()) {
		return u"Test journal could not be written"_q;
	}
	file.close();
	if (!file.open(QIODevice::ReadOnly)) {
		return u"Test journal could not be reopened"_q;
	}
	const auto restored = Wallet::DecodeSubmittedTransferStore(file.readAll());
	if (!restored || restored->records.size() != 1
		|| restored->records.front() != record
		|| !Wallet::HasPendingGiftPurchase(*restored, 1, address, key, slug)
		|| Wallet::HasPendingGiftPurchase(*restored, 2, address, key, slug)
		|| Wallet::HasPendingGiftPurchase(*restored, 1, address, QByteArray(32, 'c'), slug)
		|| Wallet::HasPendingGiftPurchase(*restored, 1, address, key, u"Other-2"_q)) {
		return u"Reopened pending purchase was lost or matched the wrong wallet"_q;
	}
	auto legacy = encoded->chopped(4 + slug.toUtf8().size());
	legacy[3] = 4;
	const auto old = Wallet::DecodeSubmittedTransferStore(legacy);
	if (!old || old->records.size() != 1 || !old->records.front().giftSlug.isEmpty()
		|| Wallet::DecodeSubmittedTransferStore(encoded->chopped(1))) {
		return u"Version 4 compatibility or truncation handling failed"_q;
	}
	auto settled = record;
	settled.terminal = Wallet::TransferTerminal::Confirmed;
	return Wallet::HasPendingGiftPurchase({ { settled } }, 1, address, key, slug)
		? u"A settled payment still held the gift"_q : QString();
}

} // namespace

int main() {
	return Test::NamedChecks::Run({
		{ "Confirm the current quote exactly once", ReviewedQuote },
		{ "Validate sale shape and exact approved payload", ExactPayloadAndSaleShape },
		{ "Restore pending gifts by wallet identity", JournalRestart },
	});
}
