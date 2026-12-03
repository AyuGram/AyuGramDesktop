/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "boxes/news_feed_box.h"

#include "api/api_news_feed.h"
#include "api/api_read_metrics.h"
#include "apiwrap.h"
#include "base/event_filter.h"
#include "base/timer.h"
#include "boxes/news_feed_article.h"
#include "core/click_handler_types.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_item_preview.h"
#include "history/view/history_view_read_metrics_tracker.h"
#include "info/statistics/info_statistics_recent_message.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "menu/menu_sponsored.h"
#include "settings/settings_common.h"
#include "storage/storage_account.h"
#include "ui/chat/chat_style.h"
#include "ui/dynamic_image.h"
#include "ui/dynamic_thumbnails.h"
#include "ui/painter.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"
#include "ui/layers/generic_box.h"
#include "ui/rect.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_layers.h"
#include "styles/style_statistics.h"
#include "styles/style_menu_icons.h"

#include <QtWidgets/QApplication>

// AyuGram includes
#include "ayu/ayu_settings.h"


namespace Ui {
namespace {

using Api::NewsPage;
using Api::NewsTab;
constexpr auto kExpandedNewsPref = "news_expanded_posts"_cs;
constexpr auto kSearchDelay = crl::time(250);
constexpr auto kReadDelay = crl::time(900);

void InterestsBox(
		not_null<GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	box->setTitle(tr::lng_news_interests());
	const auto session = &controller->session();
	const auto sender = box->lifetime().make_state<MTP::Sender>(&session->mtp());
	const auto selected = box->lifetime().make_state<base::flat_set<int>>();
	const auto loading = box->addRow(object_ptr<FlatLabel>(
		box, tr::lng_contacts_loading()));
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	sender->request(MTPfeed_GetInterestCategories(MTP_long(0))
	).done([=](const MTPfeed_InterestCategories &result) {
		if (result.type() != mtpc_feed_interestCategories) {
			loading->setText(tr::lng_news_no_interests(tr::now));
			return;
		}
		const auto &data = result.c_feed_interestCategories();
		if (data.vcategories().v.isEmpty()) {
			loading->setText(tr::lng_news_no_interests(tr::now));
			return;
		}
		delete loading;
		for (const auto &id : data.vselected().v) {
			selected->emplace(id.v);
		}
		for (const auto &entry : data.vcategories().v) {
			const auto &category = entry.data();
			const auto id = category.vid().v;
			const auto emoji = qs(category.vemoji().value_or_empty());
			const auto check = box->addRow(object_ptr<Checkbox>(
				box, (emoji.isEmpty() ? QString() : (emoji + ' '))
					+ qs(category.vtitle()), selected->contains(id)));
			check->checkedChanges() | rpl::on_next([=](bool checked) {
				if (checked) {
					selected->emplace(id);
				} else {
					selected->remove(id);
				}
			}, check->lifetime());
		}
		box->clearButtons();
		const auto saving = box->lifetime().make_state<bool>(false);
		box->addButton(tr::lng_settings_save(), [=] {
			if (std::exchange(*saving, true)) {
				return;
			}
			auto ids = QVector<MTPint>();
			for (const auto id : *selected) {
				ids.push_back(MTP_int(id));
			}
			sender->request(MTPfeed_SetInterestCategories(MTP_vector(ids))
			).done([=](const MTPBool &result) {
				*saving = false;
				if (mtpIsTrue(result)) {
					session->api().newsFeed().load(NewsTab::ForYou, NewsPage::Refresh);
					box->closeBox();
				} else {
					box->showToast(tr::lng_news_save_failed(tr::now));
				}
			}).fail([=](const MTP::Error &error) {
				*saving = false;
				MTP::ShowErrorFallback(box, error);
			}).send();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}).fail([=](const MTP::Error &error) {
		loading->setText(MTP::IgnoreError(error)
			? QString() : tr::lng_news_load_failed(tr::now));
	}).send();
}

class NewsCompactButton final : public SettingsButton {
public:
	using SettingsButton::SettingsButton;

	void setPreview(not_null<Info::Statistics::MessagePreview*> preview) {
		_preview = preview;
	}

protected:
	int resizeGetHeight(int newWidth) override {
		const auto &padding = st::statisticsRecentPostButton.padding;
		const auto innerWidth = newWidth - padding.left() - padding.right();
		const auto innerHeight = _preview
			? _preview->adaptiveHeightForWidth(innerWidth)
			: st().height;
		return padding.top() + innerHeight + padding.bottom();
	}

private:
	Info::Statistics::MessagePreview *_preview = nullptr;
};

[[nodiscard]] RpWidget *AddPost(
		not_null<VerticalLayout*> list,
		not_null<Window::SessionController*> controller,
		const Api::NewsPost &post,
		NewsTab tab,
		std::shared_ptr<ChatStyle> expandedStyle) {
	const auto session = &controller->session();
	const auto item = session->data().message(post.messages.front());
	if (!item) {
		return nullptr;
	}
	const auto id = item->fullId();
	const auto feed = &session->api().newsFeed();
	const auto position = post.position;
	const auto go = [=](bool channel) {
		if (!session->data().message(id)) {
			return;
		}
		if (tab == NewsTab::Added) {
			feed->markRead(position);
		}
		feed->reportOpen(tab, post, channel);
		controller->showPeerHistory(id.peer, Window::SectionShow::Way::Forward,
			channel ? ShowAtUnreadMsgId : id.msg);
	};
	const auto open = [=] { go(false); };
	const auto card = list->add(object_ptr<VerticalLayout>(list));
	const auto channel = card->add(object_ptr<LinkButton>(
		card, item->history()->peer->name()), st::boxRowPadding);
	channel->setClickedCallback([=] { go(true); });
	if (expandedStyle) {
		for (const auto message : post.messages) {
			if (const auto part = session->data().message(message)) {
				card->add(NewsFeedArticle(card, controller, part, expandedStyle, open));
			}
		}
	} else {
		const auto button = card->add(object_ptr<NewsCompactButton>(
			card, rpl::never<QString>(), st::statisticsRecentPostButton));
		const auto preview = CreateChild<Info::Statistics::MessagePreview>(
			button, item, QImage());
		preview->setAttribute(Qt::WA_TransparentForMouseEvents);
		preview->setInfo(item->viewsCount(), 0, 0);
		preview->setAdaptivePreviewLines(3);
		button->setPreview(preview);
		button->setAccessibleName(item->toPreview({ .generateImages = false }).text.text);
		button->sizeValue() | rpl::on_next([=](QSize size) {
			preview->setGeometry(Rect(size) - st::statisticsRecentPostButton.padding);
		}, preview->lifetime());
		preview->show();
		button->setClickedCallback(open);
	}
	const auto menuButton = card->add(object_ptr<LinkButton>(card,
		tr::lng_news_post_options(tr::now)), st::boxRowPadding);
	const auto weakCard = base::make_weak(card);
	const auto previewChat = [=] {
		const auto current = session->data().message(id);
		if (!current) {
			return;
		}
		const auto row = Dialogs::RowDescriptor(current->history(), id);
		controller->showChatPreview(row, [=](bool shown) {
			if (!shown) {
				if (const auto strong = weakCard.get()) {
					strong->update();
				}
			}
		}, card, QCursor::pos());
	};
	const auto vote = [=](bool like) {
		feed->vote(id, like, crl::guard(menuButton, [=](bool ok) {
			controller->showToast(ok
				? tr::lng_news_vote_saved(tr::now)
				: tr::lng_news_save_failed_vote(tr::now));
		}));
	};
	const auto forwardable = [=] {
		const auto owner = &session->data();
		const auto current = owner->message(id);
		auto group = current ? owner->itemOrItsGroup(current) : MessageIdsList();
		if (!std::ranges::all_of(group, [&](FullMsgId part) {
			const auto message = owner->message(part);
			return message && message->allowsForward()
				&& !message->isAyuNoForwards()
				&& !message->history()->peer->isAyuNoForwards();
		})) {
			group.clear();
		}
		return group;
	};
	menuButton->setClickedCallback([=] {
		const auto item = session->data().message(id);
		if (!item) {
			return;
		}
		const auto menu = CreateChild<PopupMenu>(menuButton);
		menu->addAction(tr::lng_shortcuts_show_chat_preview(tr::now), previewChat);
		if (item->hasDirectLink()) {
			menu->addAction(
				item->history()->peer->isMegagroup()
					? tr::lng_context_copy_message_link(tr::now)
					: tr::lng_context_copy_post_link(tr::now),
				[=] {
					HistoryView::CopyPostLink(
						controller,
						id,
						HistoryView::Context::ContactPreview);
				},
				&st::menuIconLink);
		}
		if (!forwardable().empty()) {
			menu->addAction(tr::lng_context_forward_msg(tr::now), [=] {
				if (auto group = forwardable(); !group.empty()) {
					Window::ShowForwardMessagesBox(controller, std::move(group));
				}
			}, &st::menuIconForward);
		}
		if (tab != NewsTab::Added) {
			menu->addAction(tr::lng_news_like(tr::now), [=] { vote(true); });
			menu->addAction(tr::lng_news_dislike(tr::now), [=] { vote(false); });
		}
		menu->popup(menuButton->mapToGlobal(QPoint(0, menuButton->height())));
	});
	return card;
}

[[nodiscard]] not_null<VerticalLayout*> AddSponsor(
		not_null<VerticalLayout*> list,
		not_null<Window::SessionController*> controller,
		const Data::SponsoredMessage &ad,
		NewsTab tab) {
	const auto row = list->add(object_ptr<VerticalLayout>(list), st::boxRowPadding);
	const auto badge = row->add(object_ptr<LinkButton>(
		row, tr::lng_sponsored_message_title(tr::now)));
	badge->setClickedCallback([=] {
		const auto menu = CreateChild<PopupMenu>(badge);
		auto &sponsors = controller->session().sponsoredMessages();
		const auto feed = &controller->session().api().newsFeed();
		menu->addAction(tr::lng_sponsored_menu_revenued_about(tr::now), [=] {
			controller->show(Box([](not_null<GenericBox*> info) {
				info->setTitle(tr::lng_sponsored_menu_revenued_about());
				info->addRow(object_ptr<FlatLabel>(info, tr::lng_news_about_ads()));
				info->addButton(tr::lng_close(), [=] { info->closeBox(); });
			}));
		});
		::Menu::FillSponsored(Menu::CreateAddActionCallback(menu),
			controller->uiShow(), ::Menu::SponsoredPhrases::Channel,
			sponsors.lookupDetails(ad), sponsors.createReportCallback(ad.randomId,
				[=] { feed->removeSponsor(tab, ad.randomId); }), { .skipAbout = true });
		menu->popup(badge->mapToGlobal(QPoint(0, badge->height())));
	});
	row->add(object_ptr<FlatLabel>(row, ad.from.title));
	const auto image = ad.from.mediaPhotoId
		? MakePhotoThumbnail(ad.session->data().photo(ad.from.mediaPhotoId), FullMsgId())
		: ad.from.mediaDocumentId
		? MakeDocumentThumbnail(ad.session->data().document(ad.from.mediaDocumentId), FullMsgId())
		: ad.from.photoId
		? MakePhotoThumbnail(ad.session->data().photo(ad.from.photoId), FullMsgId())
		: nullptr;
	if (image) {
		const auto picture = row->add(object_ptr<RpWidget>(row));
		const auto size = st::statisticsRecentPostButton.height;
		picture->resize(picture->width(), size);
		image->subscribeToUpdates(crl::guard(picture, [=] { picture->update(); }));
		picture->paintRequest() | rpl::on_next([=] {
			Painter painter(picture);
			painter.drawImage(QRect(0, 0, size, size), image->image(size));
		}, picture->lifetime());
	}
	row->add(object_ptr<FlatLabel>(row, ad.textWithEntities.text));
	const auto link = row->add(object_ptr<LinkButton>(row, ad.from.buttonText));
	link->setClickedCallback([=] {
		if (AyuSettings::getInstance().disableAds()) {
			return;
		}
		if (AyuSettings::ghost(&controller->session()).sendReadMessages()) {
			controller->session().sponsoredMessages().clicked(ad.randomId, false, false);
		}
		HiddenUrlClickHandler::Open(ad.link, QVariant::fromValue(ClickHandlerContext{
			.sessionWindow = base::make_weak(controller),
		}));
	});
	return row;
}

struct NewsAdRow {
	not_null<RpWidget*> widget;
	QByteArray id;
	Data::NewsAdAnchor anchor;
};

struct NewsReadRow {
	not_null<RpWidget*> widget;
	FullMsgId id;
	Data::MessagePosition position;
	Api::ReadMetricContext context;
};

struct NewsBoxState {
	NewsTab tab = NewsTab::Added;
	NewsPage lastPage = NewsPage::Initial;
	NewsTab renderedTab = NewsTab::Added;
	std::vector<Api::NewsPost> rendered;
	QMap<int, QByteArray> renderedAds;
	crl::time renderedSponsorsReceived = 0;
	std::array<QMap<QByteArray, Data::NewsAdAnchor>, 2> shown;
	std::array<QMap<QByteArray, Data::SponsoredMessage>, 2> pinned;
	std::vector<NewsAdRow> adRows;
	std::vector<NewsReadRow> readRows;
	std::map<PeerId, std::unique_ptr<HistoryView::ReadMetricsTracker>> trackers;
	bool expanded = false;
	bool renderedExpanded = false;
};

void UpdateNewsReads(
		not_null<NewsBoxState*> state,
		not_null<GenericBox*> box,
		not_null<Main::Session*> session,
		bool activity) {
	if (!box->isVisible() || !box->isBoxShown() || !box->window()->isActiveWindow()
		|| !session->api().readMetrics().enabled()) {
		state->trackers.clear();
		return;
	}
	const auto top = box->scrollTop();
	const auto bottom = top + box->scrollHeight();
	auto visible = base::flat_set<PeerId>();
	for (const auto &row : state->readRows) {
		const auto y = row.widget->mapTo(box->verticalLayout(), QPoint()).y();
		const auto height = row.widget->height();
		if (height <= 0 || y >= bottom || y + height <= top) {
			continue;
		}
		const auto item = session->data().message(row.id);
		if (!item) {
			continue;
		}
		auto &tracker = state->trackers[row.id.peer];
		if (!tracker) {
			tracker = std::make_unique<HistoryView::ReadMetricsTracker>(item->history()->peer);
		}
		if (visible.emplace(row.id.peer).second) {
			tracker->startBatch(top, bottom);
			if (activity) {
				tracker->registerActivity();
			}
		}
		tracker->push(item, y, height, row.context);
	}
	for (auto i = begin(state->trackers); i != end(state->trackers);) {
		if (visible.contains(i->first)) {
			i->second->endBatch();
			++i;
		} else {
			i = state->trackers.erase(i);
		}
	}
}

void FeedBox(
		not_null<GenericBox*> box,
		not_null<Window::SessionController*> controller) {
	box->setWidth(st::boxWideWidth);
	box->setTitle(tr::lng_news_title());
	const auto feed = &controller->session().api().newsFeed();
	const auto state = box->lifetime().make_state<NewsBoxState>();
	const auto header = box->setPinnedToTopContent(object_ptr<VerticalLayout>(box));
	state->expanded = controller->session().local().readPref<bool>(kExpandedNewsPref, false);
	const auto style = std::make_shared<ChatStyle>(controller->session().colorIndicesValue());
	style->apply(controller->defaultChatTheme().get());
	const auto expand = header->add(object_ptr<Checkbox>(header,
		tr::lng_news_expanded(tr::now), state->expanded), st::boxRowPadding);
	const auto tabs = header->add(object_ptr<SettingsSlider>(header));
	tabs->setSections({ tr::lng_news_added_tab(tr::now),
		tr::lng_news_for_you(tr::now), tr::lng_dlg_filter(tr::now) });
	const auto searchWrap = header->add(object_ptr<SlideWrap<InputField>>(
		header, object_ptr<InputField>(
			header, st::defaultInputField, tr::lng_news_search()), st::boxRowPadding));
	const auto search = searchWrap->entity();
	const auto body = box->verticalLayout();
	const auto list = body->add(object_ptr<VerticalLayout>(body));
	const auto footer = body->add(object_ptr<VerticalLayout>(body));
	const auto go = [=](NewsPage page) {
		state->lastPage = page;
		feed->load(state->tab, page);
		feed->loadSponsors(state->tab, page == NewsPage::Refresh);
	};
	const auto readVisible = box->lifetime().make_state<base::Timer>([=] {
		if (state->tab == NewsTab::Search || !box->isBoxShown()
			|| !box->window()->isActiveWindow()) {
			return;
		}
		auto latest = Data::MessagePosition();
		const auto top = box->scrollTop();
		const auto bottom = top + box->scrollHeight();
		for (const auto &row : state->readRows) {
			const auto y = row.widget->mapTo(body, QPoint()).y();
			if (state->tab == NewsTab::Added
				&& Data::NewsPostVisible(y, row.widget->height(), top, bottom)) {
				latest = std::max(latest, row.position);
			}
		}
		if (!AyuSettings::getInstance().disableAds()) {
			auto &shown = state->shown[int(state->tab)];
			const auto &entries = feed->sponsors(state->tab).entries;
			for (const auto &[widget, id, anchor] : state->adRows) {
				const auto y = widget->mapTo(body, QPoint()).y();
				const auto height = widget->height();
				const auto visible = std::min(y + height, bottom) - std::max(y, top);
				const auto found = entries.constFind(id);
				if (height <= 0 || visible * 2 < height || shown.contains(id)
					|| found == entries.cend()) {
					continue;
				}
				shown.insert(id, anchor);
				state->pinned[int(state->tab)].insert(id, *found);
				if (AyuSettings::ghost(&controller->session()).sendReadMessages()) {
					controller->session().sponsoredMessages().view(id);
				}
			}
		}
		feed->markRead(latest);
	});
	const auto geometryChanged = box->lifetime().make_state<base::Timer>([=] {
		UpdateNewsReads(state, box, &controller->session(), false);
	});
	const auto scheduleRead = [=] {
		geometryChanged->callOnce(0);
		readVisible->callOnce(kReadDelay);
	};
	box->scrolls() | rpl::on_next([=] {
		UpdateNewsReads(state, box, &controller->session(), true);
		readVisible->callOnce(kReadDelay);
	}, box->lifetime());
	body->sizeValue() | rpl::on_next(scheduleRead, box->lifetime());
	base::install_event_filter(box, [=](not_null<QEvent*> event) {
		if (event->type() == QEvent::Hide || event->type() == QEvent::Show) {
			scheduleRead();
		}
		return base::EventFilterResult::Continue;
	});
	box->showFinishes() | rpl::on_next(scheduleRead, box->lifetime());
	QObject::connect(qApp, &QGuiApplication::applicationStateChanged,
		box, [=] { scheduleRead(); });
	const auto render = [=] {
		const auto &timeline = feed->timeline(state->tab);
		const auto sponsors = state->tab != NewsTab::Search
			&& !AyuSettings::getInstance().disableAds()
			? &feed->sponsors(state->tab) : nullptr;
		auto placements = QMap<int, QByteArray>();
		if (sponsors) {
			auto &shown = state->shown[int(state->tab)];
			auto &pinned = state->pinned[int(state->tab)];
			for (const auto &id : sponsors->removed) {
				shown.remove(id);
				pinned.remove(id);
			}
			placements = Data::NewsAdPlacements(timeline.posts, sponsors->order,
				sponsors->first, sponsors->between, shown);
		}
		const auto received = sponsors ? sponsors->received : 0;
		if (state->renderedTab != state->tab
			|| (received != state->renderedSponsorsReceived && !placements.empty())
			|| state->expanded != state->renderedExpanded
			|| placements != state->renderedAds
			|| state->rendered.size() > timeline.posts.size()
			|| !std::equal(begin(state->rendered), end(state->rendered),
				begin(timeline.posts))) {
			state->readRows.clear();
			state->adRows.clear();
			state->renderedAds = placements;
			state->renderedSponsorsReceived = received;
			state->renderedExpanded = state->expanded;
			list->clear();
			state->rendered.clear();
			state->renderedTab = state->tab;
		}
		for (auto i = state->rendered.size(); i < timeline.posts.size(); ++i) {
			const auto &post = timeline.posts[i];
			if (post.interests) {
				const auto interests = list->add(object_ptr<LinkButton>(
					list, tr::lng_news_interests(tr::now)), st::boxRowPadding);
				interests->setClickedCallback([=] {
					controller->show(Box(InterestsBox, controller));
				});
			} else if (!post.messages.empty()) {
				const auto button = AddPost(list, controller, post, state->tab,
					state->expanded ? style : nullptr);
				if (button) {
					const auto surface = (state->tab == NewsTab::Added) ? u"added"_q
						: (state->tab == NewsTab::ForYou) ? u"feed"_q : u"search"_q;
					const auto role = (state->tab == NewsTab::Added) ? QString()
						: state->expanded ? u"whole"_q : u"card"_q;
					state->readRows.push_back({ button, post.messages.front(), post.position,
						{ surface, role, post.recommendation, post.rank } });
				}
			}
			if (sponsors && placements.contains(int(i))) {
				const auto id = placements.value(int(i));
				const auto &pinned = state->pinned[int(state->tab)];
				const auto found = sponsors->entries.constFind(id);
				const auto kept = pinned.constFind(id);
				const auto ad = (found != sponsors->entries.cend()) ? &*found
					: (kept != pinned.cend()) ? &*kept : nullptr;
				if (ad) {
					const auto widget = AddSponsor(list, controller, *ad, state->tab);
					auto previous = FullMsgId();
					for (auto j = i; j > 0 && !previous; --j) {
						const auto &ids = timeline.posts[j - 1].messages;
						if (!ids.empty()) {
							previous = ids.front();
						}
					}
					auto anchor = Data::NewsAdAnchor{ post.messages.front(), previous };
					auto &shown = state->shown[int(state->tab)];
					if (shown.contains(id)) {
						shown.insert(id, anchor);
					}
					state->adRows.push_back({ widget, id, anchor });
				}
			}
			state->rendered.push_back(post);
		}
		scheduleRead();
		footer->clear();
		const auto action = [=](QString text, NewsPage page) {
			const auto link = footer->add(object_ptr<LinkButton>(
				footer, text), st::boxRowPadding);
			link->setClickedCallback([=] { go(page); });
		};
		if (timeline.loading) {
			footer->add(object_ptr<FlatLabel>(
				footer, tr::lng_contacts_loading()), st::boxRowPadding);
		} else if (!timeline.error.isEmpty()) {
			footer->add(object_ptr<FlatLabel>(
				footer, tr::lng_news_load_failed()), st::boxRowPadding);
			action(tr::lng_bot_download_retry(tr::now), state->lastPage);
		} else if (timeline.loaded) {
			if (timeline.posts.empty()) {
				footer->add(object_ptr<FlatLabel>(
					footer, (state->tab == NewsTab::Added
						? tr::lng_news_added_empty()
						: tr::lng_news_no_posts())), st::boxRowPadding);
			}
			if (state->tab == NewsTab::Added && !timeline.posts.empty()) {
				action(tr::lng_news_newer(tr::now), NewsPage::Newer);
			}
			if (!timeline.exhausted) {
				action(tr::lng_news_more(tr::now), NewsPage::Older);
			}
		}
	};
	expand->checkedChanges() | rpl::on_next([=](bool checked) {
		state->expanded = checked;
		controller->session().local().writePref<bool>(kExpandedNewsPref, checked);
		render();
	}, expand->lifetime());
	feed->changes() | rpl::on_next([=](NewsTab tab) {
		if (state->tab == tab) {
			crl::on_main(box, render);
		}
	}, box->lifetime());
	AyuSettings::getInstance().disableAdsChanges() | rpl::on_next([=](bool disabled) {
		if (disabled) {
			state->shown = {};
			state->pinned = {};
		} else {
			feed->loadSponsors(state->tab, false);
		}
		crl::on_main(box, render);
	}, box->lifetime());
	const auto activate = [=](int index) {
		state->tab = NewsTab(index);
		searchWrap->toggle(state->tab == NewsTab::Search, anim::type::instant);
		if (state->tab == NewsTab::Search) {
			search->setFocusFast();
			feed->search(search->getLastText());
		}
		render();
		go(NewsPage::Initial);
	};
	tabs->sectionActivated() | rpl::on_next(activate, box->lifetime());
	const auto submit = [=] {
		if (state->tab == NewsTab::Search) {
			state->lastPage = NewsPage::Initial;
			feed->search(search->getLastText());
		}
	};
	const auto timer = search->lifetime().make_state<base::Timer>(submit);
	search->changes() | rpl::on_next([=] { timer->callOnce(kSearchDelay); },
		search->lifetime());
	search->submits() | rpl::on_next([=] {
		timer->cancel();
		submit();
	}, search->lifetime());
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	box->addLeftButton(tr::lng_news_refresh(), [=] { go(NewsPage::Refresh); });
	controller->session().newsFeedAvailableValue() | rpl::on_next([=](bool available) {
		if (!available) {
			box->closeBox();
		}
	}, box->lifetime());
	activate(0);
}

} // namespace

void ShowNewsFeed(not_null<Window::SessionController*> controller) {
	if (controller->session().newsFeedAvailable()) {
		controller->show(Box(FeedBox, controller));
	}
}

} // namespace Ui
