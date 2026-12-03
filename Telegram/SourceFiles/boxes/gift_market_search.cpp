/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/gift_market_search.h"

#include "api/api_premium.h"
#include "base/timer.h"
#include "data/data_peer.h"
#include "data/data_star_gift.h"
#include "lang/lang_keys.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "window/window_session_controller.h"

#include "styles/style_layers.h"

namespace Ui {
namespace {

constexpr auto kSearchDelay = crl::time(250);

struct Collection {
	uint64 id = 0;
	QString name;
};

void ChooseCollections(
		not_null<GenericBox*> box,
		std::vector<Collection> choices,
		std::vector<uint64> initial,
		int limit,
		Fn<void(std::vector<uint64>)> save) {
	box->setTitle(tr::lng_gift_resale_collections());
	const auto selected = box->lifetime().make_state<std::vector<uint64>>(
		std::move(initial));
	const auto search = box->addRow(object_ptr<InputField>(
		box, st::defaultInputField, tr::lng_dlg_filter()));
	box->setFocusCallback([=] { search->setFocusFast(); });
	ranges::stable_partition(choices, [&](const Collection &entry) {
		return ranges::contains(*selected, entry.id);
	});
	using Rows = std::vector<std::pair<QString, SlideWrap<Checkbox>*>>;
	const auto rows = box->lifetime().make_state<Rows>();
	for (const auto &[id, name] : choices) {
		const auto row = box->addRow(object_ptr<SlideWrap<Checkbox>>(
			box,
			object_ptr<Checkbox>(box, name, ranges::contains(*selected, id)),
			st::boxRowPadding), QMargins());
		rows->emplace_back(name, row);
		const auto check = row->entity();
		check->checkedChanges() | rpl::on_next([=, id = id](bool checked) {
			if (auto next = Data::ToggleResaleCollection(*selected, id, limit)) {
				*selected = std::move(*next);
				if (limit == 1) {
					save(*selected);
					box->closeBox();
				}
			} else {
				check->setChecked(!checked, Checkbox::NotifyAboutChange::DontNotify);
				if (checked) {
					box->showToast(tr::lng_gift_resale_collections_limit(
						tr::now, lt_count, limit));
				}
			}
		}, check->lifetime());
	}
	const auto empty = box->addRow(object_ptr<SlideWrap<FlatLabel>>(
		box, object_ptr<FlatLabel>(box, tr::lng_gift_resale_collections_empty())));
	empty->hide(anim::type::instant);
	search->changes() | rpl::on_next([=] {
		const auto text = search->getLastText().trimmed();
		auto any = false;
		for (const auto &[name, row] : *rows) {
			const auto show = name.contains(text, Qt::CaseInsensitive);
			row->toggle(show, anim::type::instant);
			any |= show;
		}
		empty->toggle(!any, anim::type::instant);
	}, search->lifetime());
	box->addButton(tr::lng_settings_save(), [=] {
		save(*selected);
		box->closeBox();
	});
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

} // namespace

void AddGiftMarketSearch(
		not_null<Window::SessionController*> window,
		not_null<PeerData*> peer,
		not_null<VerticalLayout*> container,
		not_null<rpl::variable<Data::ResaleGiftsFilter>*> filter,
		const QString &initialTitle,
		bool starsShown,
		bool tonShown) {
	const auto search = container->add(object_ptr<InputField>(
		container, st::defaultInputField, tr::lng_gift_resale_search()),
		st::boxRowPadding);
	const auto link = container->add(object_ptr<LinkButton>(
		container, initialTitle), st::boxRowPadding, style::al_left);
	const auto apply = [=](Data::ResaleGiftsFilter value) {
		if ((value.collections.size() > 1 || !value.query.isEmpty())
			&& !value.starsOnly && !value.tonOnly) {
			value.starsOnly = starsShown;
			value.tonOnly = tonShown;
		}
		*filter = std::move(value);
	};
	const auto submit = [=] {
		auto value = filter->current();
		value.query = search->getLastText().trimmed();
		apply(std::move(value));
	};
	const auto timer = search->lifetime().make_state<base::Timer>(submit);
	search->changes() | rpl::on_next([=] {
		timer->callOnce(kSearchDelay);
	}, search->lifetime());
	search->submits() | rpl::on_next([=] {
		timer->cancel();
		submit();
	}, search->lifetime());

	const auto choices = link->lifetime().make_state<std::vector<Collection>>();
	const auto original = filter->current().collections.front();
	choices->push_back({ original, initialTitle });
	const auto updateLabel = [=] {
		const auto &ids = filter->current().collections;
		const auto entry = ranges::find(*choices, ids.front(), &Collection::id);
		link->setText((ids.size() == 1 && entry != choices->end())
			? tr::lng_gift_resale_collection_name(tr::now, lt_name, entry->name)
			: tr::lng_gift_resale_collections_count(tr::now, lt_count, ids.size()));
	};
	filter->value() | rpl::on_next(updateLabel, link->lifetime());
	const auto choose = [=] {
		const auto limit = std::max(1, peer->session().appConfig().get<int>(
			u"stargifts_merged_resale_collections_limit"_q, 5));
		window->show(Box(ChooseCollections, *choices,
			filter->current().collections, limit,
			crl::guard(link, [=](std::vector<uint64> ids) {
				auto value = filter->current();
				if (value.collections != ids) {
					value.collections = std::move(ids);
					value.attributes.clear();
					value.attributesHash = 0;
					apply(std::move(value));
				}
			})));
	};
	const auto catalog = link->lifetime().make_state<Api::PremiumGiftCodeOptions>(
		peer);
	const auto loading = link->lifetime().make_state<rpl::lifetime>();
	const auto loaded = link->lifetime().make_state<bool>(false);
	link->setClickedCallback([=] {
		if (*loaded) {
			choose();
		} else if (!*loading) {
			link->setText(tr::lng_contacts_loading(tr::now));
			*loading = catalog->requestStarGifts() | rpl::on_error_done([=](QString error) {
				loading->destroy();
				updateLabel();
				if (!error.isEmpty()) {
					window->showToast(tr::lng_gift_resale_collections_failed(tr::now));
				}
			}, [=] {
				loading->destroy();
				updateLabel();
				for (const auto &gift : catalog->starGifts()) {
					if (gift.id != original && gift.resellCount > 0
						&& !gift.resellTitle.isEmpty()) {
						choices->push_back({ gift.id, gift.resellTitle });
					}
				}
				*loaded = true;
				choose();
			});
		}
	});
}

} // namespace Ui
