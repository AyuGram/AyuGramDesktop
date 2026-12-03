/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "wallet/wallet_staking_box.h"

#include "base/unixtime.h"
#include "boxes/star_gift_onchain_signing.h"
#include "data/data_star_gift.h"
#include "lang/lang_keys.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "mtproto/mtproto_response.h"
#include "storage/storage_account.h"
#include "ui/controls/ton_common.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "wallet/wallet_address.h"
#include "wallet/wallet_content.h"
#include "wallet/wallet_staking_request.h"

#include <QtCore/QLocale>

namespace Wallet {
namespace {

using Direction = StakingDirection;
constexpr auto kPositionPref = "wallet_staking_position"_cs;

struct StakingView {
	std::shared_ptr<Main::SessionShow> show;
	TransferWalletIdentity identity;

	[[nodiscard]] bool current() const {
		return show->valid()
			&& StakingEnabled(&show->session())
			&& show->session().wallet().transferWalletIdentityCurrent(identity);
	}
};

[[nodiscard]] tr::phrase<> ActionTitle(Direction direction) {
	return (direction == Direction::Deposit)
		? tr::lng_wallet_staking_stake
		: tr::lng_wallet_staking_unstake;
}

void Label(not_null<Ui::GenericBox*> box, QString text) {
	box->addRow(object_ptr<Ui::FlatLabel>(box, std::move(text)));
}

[[nodiscard]] QString Gram(int64 amount) {
	return Data::FormatGiftGramAmountWithUnit(amount);
}

void BindWallet(not_null<Ui::GenericBox*> box, StakingView view) {
	const auto &session = view.show->session();
	rpl::merge(
		session.wallet().transferWalletIdentityChanges(),
		session.appConfig().refreshed()
	) | rpl::on_next([=] {
		if (!view.current()) {
			box->closeBox();
		}
	}, box->lifetime());
}

void ConfirmStaking(
		not_null<Ui::GenericBox*> box,
		StakingView view,
		Direction direction,
		StakingPosition position,
		int64 amount,
		ServedMessage message,
		Fn<void()> completed) {
	box->setTitle(ActionTitle(direction)());
	BindWallet(box, view);
	Label(box, ActionTitle(direction)(tr::now) + u" · "_q + Gram(amount));
	if (direction == Direction::Deposit) {
		Label(box, tr::lng_wallet_staking_reserve(tr::now));
	} else {
		const auto split = StakingPayout(amount, position);
		Label(box, tr::lng_wallet_staking_split(tr::now,
			lt_amount, Gram(split.immediate), lt_remainder, Gram(split.deferred)));
	}
	Label(box, tr::lng_wallet_staking_attached(tr::now, lt_amount, Gram(message.value)));
	Label(box, tr::lng_wallet_staking_contract(tr::now, lt_address, message.destination));
	const auto fee = box->addRow(object_ptr<Ui::FlatLabel>(
		box, tr::lng_wallet_connect_request_fee_loading()));
	const auto current = [=] { return view.current(); };
	const auto signing = box->lifetime().make_state<Ui::OnchainSigning>(
		Ui::OnchainSigningDescriptor{
			.box = box,
			.show = view.show,
			.order = Ui::OnchainSigningOrder::ConfirmFee,
			.route = Ui::OnchainSigningRoute::InBox,
			.current = current,
			.usable = [=](Ui::OnchainSigningCheck) {
				if (current()
					&& (!position.closesAt || base::unixtime::now() < position.closesAt)) {
					return true;
				}
				box->showToast(tr::lng_wallet_staking_error(tr::now));
				box->closeBox();
				return false;
			},
			.signable = current,
			.error = tr::lng_wallet_staking_error,
			.subject = u"staking transfer"_q,
			.transfer = u"staking transfer"_q,
			.refused = [=](SendError error) {
				fee->setText(SendErrorText(error, 0));
			},
			.duplicate = [=] {
				view.show->showToast(tr::lng_wallet_staking_already_sent(tr::now));
				box->closeBox();
			},
			.completion = [=]() -> Fn<void()> {
				return [=] {
					if (view.current()) {
						view.show->session().wallet().refreshHistory();
						view.show->showToast(tr::lng_wallet_staking_submitted(tr::now));
						completed();
					}
				};
			},
			.closing = [] {},
		});
	signing->start();
	signing->feeValue() | rpl::on_next([=](std::optional<int64> value) {
		if (value) {
			fee->setText(tr::lng_wallet_send_network_fee(
				tr::now, lt_amount, Data::FormatGiftGramAmount(*value)));
		}
	}, fee->lifetime());
	const auto confirm = box->addButton(
		tr::lng_wallet_connect_request_confirm(), [=] { signing->confirm(); });
	signing->busyValue() | rpl::on_next([=](bool busy) {
		confirm->setDisabled(busy);
	}, confirm->lifetime());
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	signing->quote(ServedOperation{ .messages = { std::move(message) } });
}

void StakingAmount(
		not_null<Ui::GenericBox*> box,
		StakingView view,
		Direction direction,
		StakingPosition position,
		Fn<void()> refresh) {
	box->setTitle(ActionTitle(direction)());
	BindWallet(box, view);
	const auto wallet = &view.show->session().wallet();
	const auto sender = box->lifetime().make_state<MTP::Sender>(&view.show->session().mtp());
	const auto maximum = [=] {
		return StakingMaximum(direction, position, wallet->balanceNano());
	};
	const auto field = Ui::CreateTonAmountInput(box, tr::lng_wallet_staking_amount());
	box->addRow(object_ptr<Ui::InputField>::fromRaw(field.get()));
	box->setFocusCallback([=] { field->setFocusFast(); });
	box->addRow(object_ptr<Ui::FlatLabel>(
		box, tr::lng_wallet_staking_limit(lt_amount, wallet->balanceNanoValue()
			| rpl::map([=](int64) { return Gram(maximum()); }))));
	const auto all = box->lifetime().make_state<std::optional<int64>>();
	field->changes() | rpl::on_next([=] { all->reset(); }, field->lifetime());
	const auto maxButton = box->addLeftButton(tr::lng_wallet_staking_max(), [=] {
		const auto value = maximum();
		field->setText(Ui::FormatTonAmount(value, Ui::TonFormatFlag::Simple).full);
		*all = value;
	});
	const auto busy = box->lifetime().make_state<bool>(false);
	box->addButton(tr::lng_continue(), [=] {
		if (*busy || !view.current()) {
			return;
		}
		const auto amount = Ui::ParseTonAmountString(field->getLastText()).value_or(0);
		const auto max = maximum();
		const auto amountAll = *all == amount && amount == max;
		const auto value = StakingRequestValue(direction, amount, max);
		if (!value) {
			field->showError();
			box->showToast(tr::lng_wallet_staking_amount_error(tr::now));
			return;
		}
		*busy = true;
		field->setDisabled(true);
		maxButton->setDisabled(true);
		const auto finish = [=] {
			*busy = false;
			field->setDisabled(false);
			maxButton->setDisabled(false);
		};
		const auto done = [=](const MTPwallet_StakingPrepared &result) {
			finish();
			if (!view.current()) {
				box->closeBox();
				return;
			}
			const auto &data = result.data();
			const auto net = StakingConfirmedAmount(direction, amount, amountAll, data.vvalue().v);
			const auto destination = qs(data.vdestination());
			const auto parsed = ParseAddress(destination);
			if (!net || data.vbody().v.isEmpty() || !parsed || parsed->testnet
				|| parsed->raw == view.identity.address
				|| data.vvalue().v > wallet->balanceNano()) {
				box->showToast(tr::lng_wallet_staking_error(tr::now));
				return;
			}
			view.show->showBox(Box(ConfirmStaking, view, direction, position, *net,
				ServedMessage{
					.destination = destination,
					.value = int64(data.vvalue().v),
					.body = data.vbody().v,
				}, crl::guard(box, [=] {
					refresh();
					box->closeBox();
				})));
		};
		const auto fail = [=](const MTP::Error &error) {
			finish();
			MTP::ShowErrorFallback(box->uiShow(), error);
		};
		std::visit([&](auto &&method) {
			sender->request(std::move(method)).done(done).fail(fail).handleFloodErrors().send();
		}, MakeStakingRequest(direction, *value, amountAll));
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

[[nodiscard]] QString PositionText(const StakingPosition &position) {
	auto lines = QStringList{
		tr::lng_wallet_staking_position(tr::now, lt_amount, Gram(position.staked)),
		tr::lng_wallet_staking_apr(tr::now, lt_percent,
			QLocale().toString(position.apr * 100., 'f', 2)),
		tr::lng_wallet_staking_available(tr::now, lt_amount, Gram(position.available)),
	};
	if (position.pending) {
		lines.push_back(tr::lng_wallet_staking_pending(
			tr::now, lt_amount, Gram(position.pending)));
	}
	if (position.closesAt > 0) {
		lines.push_back(tr::lng_wallet_staking_round(tr::now, lt_date, QLocale().toString(
			QDateTime::fromSecsSinceEpoch(position.closesAt), QLocale::ShortFormat)));
	}
	if (position.halted || position.depositsClosed) {
		lines.push_back(position.halted
			? tr::lng_wallet_staking_halted(tr::now)
			: tr::lng_wallet_staking_closed(tr::now));
	}
	return lines.join(u'\n');
}

void StakingBox(not_null<Ui::GenericBox*> box, StakingView view) {
	box->setTitle(tr::lng_wallet_staking_title());
	BindWallet(box, view);
	const auto wallet = &view.show->session().wallet();
	const auto label = box->addRow(object_ptr<Ui::FlatLabel>(box, tr::lng_contacts_loading()));
	const auto sender = box->lifetime().make_state<MTP::Sender>(&view.show->session().mtp());
	const auto position = box->lifetime().make_state<std::optional<StakingPosition>>();
	const auto local = &view.show->session().local();
	const auto cached = box->lifetime().make_state<std::optional<StakingSnapshot>>(
		DecodeStakingSnapshot(local->readPref<QByteArray>(kPositionPref, {}),
			view.identity.address, view.identity.publicKey, base::unixtime::now()));
	const auto showStatus = [=](QString status) {
		if (*cached) {
			const auto when = QDateTime::fromSecsSinceEpoch((*cached)->updated);
			status = PositionText((*cached)->position) + u'\n'
				+ tr::lng_wallet_staking_updated(tr::now, lt_date, QLocale().toString(when, QLocale::ShortFormat))
				+ (status.isEmpty() ? QString() : (u'\n' + status));
		}
		label->setText(std::move(status));
	};
	const auto changes = box->lifetime().make_state<rpl::event_stream<>>();
	const auto busy = box->lifetime().make_state<bool>(false);
	const auto refresh = [=] {
		if (*busy || !view.current()) {
			return;
		}
		*busy = true;
		position->reset();
		changes->fire({});
		showStatus(tr::lng_contacts_loading(tr::now));
		sender->request(MTPwallet_GetStakingInfo()
		).done([=](const MTPwallet_StakingInfo &result) {
			*busy = false;
			const auto &data = result.data();
			if (!view.current()) {
				return;
			}
			const auto received = StakingPosition{
				.halted = data.is_halted(),
				.depositsClosed = data.is_deposits_closed(),
				.apr = data.vapr().v,
				.staked = int64(data.vstaked().v),
				.available = int64(data.vavailable().v),
				.pending = int64(data.vpending_ton().v),
				.closesAt = data.vround_closes_at().v,
			};
			if (!ValidStakingPosition(received)) {
				showStatus(tr::lng_wallet_staking_error(tr::now));
				return;
			}
			*position = received;
			*cached = StakingSnapshot{ received, base::unixtime::now() };
			local->writePref<QByteArray>(kPositionPref, EncodeStakingSnapshot(
				view.identity.address, view.identity.publicKey, **cached));
			label->setText(PositionText(received));
			changes->fire({});
		}).fail([=](const MTP::Error &error) {
			*busy = false;
			showStatus(MTP::IgnoreError(error)
				? QString()
				: tr::lng_wallet_staking_error(tr::now));
		}).handleFloodErrors().send();
	};
	for (const auto direction : { Direction::Deposit, Direction::Withdraw }) {
		const auto link = box->addRow(object_ptr<Ui::LinkButton>(
			box, ActionTitle(direction)(tr::now)));
		rpl::merge(
			wallet->balanceNanoValue() | rpl::to_empty,
			changes->events()
		) | rpl::on_next([=] {
			link->setDisabled(!*position
				|| StakingMaximum(direction, **position, wallet->balanceNano()) <= 0);
		}, link->lifetime());
		link->setClickedCallback([=] {
			if (*position && view.current()
				&& StakingMaximum(direction, **position, wallet->balanceNano()) > 0) {
				view.show->showBox(Box(StakingAmount, view, direction,
					**position, crl::guard(box, refresh)));
			} else if (!*busy) {
				box->showToast(tr::lng_wallet_staking_amount_error(tr::now));
			}
		});
	}
	box->addLeftButton(tr::lng_wallet_staking_refresh(), refresh);
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	wallet->historyUpdates() | rpl::on_next(refresh, box->lifetime());
	refresh();
}

} // namespace

bool StakingEnabled(not_null<Main::Session*> session) {
	return session->appConfig().get<bool>(u"wallet_staking"_q, false);
}

void ShowStaking(std::shared_ptr<Main::SessionShow> show) {
	const auto identity = show->session().wallet().transferWalletIdentity();
	if (identity && StakingEnabled(&show->session())) {
		show->showBox(Box(StakingBox, StakingView{ show, *identity }));
	}
}

} // namespace Wallet
