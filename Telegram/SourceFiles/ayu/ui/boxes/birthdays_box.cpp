// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/boxes/birthdays_box.h"

#include "apiwrap.h"
#include "ayu/utils/birthdays_export.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "base/weak_ptr.h"
#include "boxes/peer_list_box.h"
#include "core/file_utilities.h"
#include "data/components/promo_suggestions.h"
#include "data/data_birthday.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_indexed_list.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mtproto/sender.h"
#include "storage/storage_account.h"
#include "ui/layers/show.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"

#include "styles/style_boxes.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

#include <QtCore/QDataStream>

namespace Ui {
namespace {

constexpr auto kCacheKey = std::string_view("ayu-contact-birthdays");
constexpr auto kCacheLifetime = TimeId(30 * 86400);
constexpr auto kRequestDelay = crl::time(100);
constexpr auto kRequestDelayAfterFlood = crl::time(1000);
constexpr auto kMaxRequestsInFlight = 3;

enum class Mode {
	Empty,
	List,
	Export,
	ExportSelected,
};

struct CachedBirthday {
	Data::Birthday date;
	TimeId checked = 0;
};

class Row final : public PeerListRow {
public:
	Row(not_null<UserData*> user, Data::Birthday date);

	void setDate(Data::Birthday date);
	void refreshSection();

	[[nodiscard]] Data::Birthday date() const;
	[[nodiscard]] std::pair<int, int> sortKey() const;

private:
	Data::Birthday _date;

};

class BirthdaysListBox final : public PeerListBox {
public:
	using PeerListBox::PeerListBox;

	void peerListSetShowSectionHeaders(bool shown) override;

};

class Controller final
	: public PeerListController
	, public base::has_weak_ptr {
public:
	explicit Controller(not_null<Window::SessionController*> window);

	Main::Session &session() const override;
	void prepare() override;
	void rowClicked(not_null<PeerListRow*> row) override;
	void itemDeselectedHook(not_null<PeerData*> peer) override;

	[[nodiscard]] rpl::producer<Mode> modeValue() const;
	void setExporting(bool exporting);
	[[nodiscard]] std::vector<BirthdaysExport::Entry> exportEntries() const;

private:
	void readCache();
	void writeCache();
	void processNearby();
	void processContacts();
	void requestNext();
	void requestBirthday(not_null<UserData*> user);
	void requestFinished();
	void refreshLoaded();
	void store(not_null<UserData*> user, Data::Birthday date);
	void showDate(not_null<UserData*> user, Data::Birthday date);
	void refreshRows();
	void refreshTitle();
	void refreshMode();

	const not_null<Window::SessionController*> _window;
	const not_null<Main::Session*> _session;
	MTP::Sender _api;
	base::Timer _requestTimer;

	base::flat_map<UserId, CachedBirthday> _cache;
	std::vector<not_null<UserData*>> _queue;
	crl::time _requestDelay = kRequestDelay;
	int _requestsInFlight = 0;
	int _requestsTotal = 0;
	int _requestsFinished = 0;
	bool _loaded = false;
	bool _exporting = false;
	rpl::variable<Mode> _mode = Mode::Empty;
	rpl::variable<QString> _progress;

};

Row::Row(not_null<UserData*> user, Data::Birthday date)
: PeerListRow(user) {
	setDate(date);
}

void Row::setDate(Data::Birthday date) {
	_date = date;
	setCustomStatus(Data::BirthdayText(date, true));
	refreshSection();
}

void Row::refreshSection() {
	setSection(Data::IsBirthdayToday(_date)
		? tr::lng_info_birthday_today_label(tr::now)
		: Lang::Month(_date.month())(tr::now));
}

Data::Birthday Row::date() const {
	return _date;
}

std::pair<int, int> Row::sortKey() const {
	if (Data::IsBirthdayToday(_date)) {
		return { -1, 0 };
	}
	const auto current = QDate::currentDate().month();
	return { (_date.month() - current + 12) % 12, _date.day() };
}

void BirthdaysListBox::peerListSetShowSectionHeaders(bool shown) {
	// The alphabet index of PeerListBox has no room for month names.
	PeerListContentDelegate::peerListSetShowSectionHeaders(shown);
}

Controller::Controller(not_null<Window::SessionController*> window)
: _window(window)
, _session(&window->session())
, _api(&_session->mtp())
, _requestTimer([=] { requestNext(); }) {
}

Main::Session &Controller::session() const {
	return *_session;
}

void Controller::prepare() {
	setSearchNoResultsText(tr::lng_blocked_list_not_found(tr::now));
	delegate()->peerListSetSearchMode(PeerListSearchMode::Enabled);
	refreshTitle();
	delegate()->peerListSetAdditionalTitle(_progress.value());
	delegate()->peerListSetShowSectionHeaders(true);

	readCache();
	refreshRows();

	_session->promoSuggestions().requestContactBirthdays(
		crl::guard(this, [=] { processNearby(); }));

	_session->data().contactsLoaded().value(
	) | rpl::filter(
		rpl::mappers::_1
	) | rpl::take(1) | rpl::on_next([=] {
		processContacts();
	}, lifetime());
	_session->api().requestContacts();
}

void Controller::rowClicked(not_null<PeerListRow*> row) {
	if (!_exporting) {
		_window->showPeerHistory(row->peer());
		return;
	}
	delegate()->peerListSetRowChecked(row, !row->checked());
	refreshMode();
}

void Controller::itemDeselectedHook(not_null<PeerData*> peer) {
	refreshMode();
}

rpl::producer<Mode> Controller::modeValue() const {
	return _mode.value();
}

void Controller::setExporting(bool exporting) {
	_exporting = exporting;
	if (!exporting) {
		const auto count = delegate()->peerListFullRowsCount();
		for (auto i = 0; i != count; ++i) {
			const auto row = delegate()->peerListRowAt(i);
			if (row->checked()) {
				delegate()->peerListSetRowChecked(row, false);
			}
		}
	}
	refreshTitle();
	refreshMode();
}

std::vector<BirthdaysExport::Entry> Controller::exportEntries() const {
	const auto all = !delegate()->peerListSelectedRowsCount();
	const auto count = delegate()->peerListFullRowsCount();
	auto result = std::vector<BirthdaysExport::Entry>();
	for (auto i = 0; i != count; ++i) {
		const auto row = delegate()->peerListRowAt(i);
		if (all || row->checked()) {
			result.push_back({
				.userId = peerToUser(row->peer()->id),
				.name = row->peer()->name(),
				.date = static_cast<const Row*>(row.get())->date(),
			});
		}
	}
	return result;
}

void Controller::readCache() {
	const auto serialized = _session->local().readPref<QByteArray>(
		kCacheKey);
	auto stream = QDataStream(serialized);
	stream.setVersion(QDataStream::Qt_5_1);
	while (!stream.atEnd()) {
		auto userId = quint64();
		auto date = qint32();
		auto checked = qint32();
		stream >> userId >> date >> checked;
		if (stream.status() != QDataStream::Ok) {
			break;
		}
		_cache.emplace(UserId(userId), CachedBirthday{
			.date = Data::Birthday::FromSerialized(date),
			.checked = checked,
		});
	}
}

void Controller::writeCache() {
	auto serialized = QByteArray();
	{
		auto stream = QDataStream(&serialized, QIODevice::WriteOnly);
		stream.setVersion(QDataStream::Qt_5_1);
		for (const auto &[userId, cached] : _cache) {
			stream
				<< quint64(userId.bare)
				<< qint32(cached.date.serialize())
				<< qint32(cached.checked);
		}
	}
	_session->local().writePref<QByteArray>(kCacheKey, serialized);
}

void Controller::processNearby() {
	const auto known = _session->promoSuggestions().knownContactBirthdays();
	if (!known || known->empty()) {
		return;
	}
	for (const auto &userId : *known) {
		const auto user = _session->data().user(userId);
		store(user, user->birthday());
	}
	writeCache();
	refreshRows();
}

void Controller::processContacts() {
	const auto now = base::unixtime::now();
	for (const auto &row : _session->data().contactsList()->all()) {
		const auto history = row->history();
		const auto user = history ? history->peer->asUser() : nullptr;
		if (!user
			|| user->isSelf()
			|| user->isInaccessible()
			|| user->isBlocked()) {
			continue;
		} else if (user->wasFullUpdated()) {
			store(user, user->birthday());
			continue;
		}
		const auto i = _cache.find(peerToUser(user->id));
		if (i != end(_cache)) {
			showDate(user, i->second.date);
		}
		if (i == end(_cache) || i->second.checked + kCacheLifetime < now) {
			_queue.push_back(user);
		}
	}
	_requestsTotal = int(_queue.size());
	writeCache();
	requestNext();
	refreshLoaded();
	refreshRows();
}

void Controller::requestNext() {
	if (_queue.empty()) {
		return;
	}
	if (_requestsInFlight < kMaxRequestsInFlight) {
		const auto user = _queue.back();
		_queue.pop_back();
		requestBirthday(user);
	}
	_requestTimer.callOnce(_requestDelay);
}

void Controller::requestBirthday(not_null<UserData*> user) {
	++_requestsInFlight;
	_api.request(MTPusers_GetFullUser(
		user->inputUser()
	)).done([=](const MTPusers_UserFull &result) {
		--_requestsInFlight;
		const auto &data = result.data();
		_session->data().processUsers(data.vusers());
		_session->data().processChats(data.vchats());
		user->setBirthday(data.vfull_user().data().vbirthday());
		store(user, user->birthday());
		writeCache();
		requestFinished();
	}).fail([=](const MTP::Error &error) {
		--_requestsInFlight;
		if (!MTP::IsFloodError(error)) {
			requestFinished();
			return;
		}
		const auto seconds = error.type().section('_', -1).toInt();
		_queue.push_back(user);
		_requestDelay = kRequestDelayAfterFlood;
		_requestTimer.callOnce(
			std::max(seconds * crl::time(1000), _requestDelay));
	}).handleFloodErrors().send();
}

void Controller::requestFinished() {
	++_requestsFinished;
	refreshLoaded();
	refreshRows();
}

void Controller::refreshLoaded() {
	_loaded = (_requestsFinished == _requestsTotal);
	_progress = _loaded
		? QString()
		: u"%1 / %2"_q.arg(_requestsFinished).arg(_requestsTotal);
}

void Controller::store(not_null<UserData*> user, Data::Birthday date) {
	_cache[peerToUser(user->id)] = CachedBirthday{
		.date = date,
		.checked = base::unixtime::now(),
	};
	showDate(user, date);
}

void Controller::showDate(not_null<UserData*> user, Data::Birthday date) {
	const auto existing = delegate()->peerListFindRow(user->id.value);
	if (!date) {
		if (existing) {
			if (existing->checked()) {
				delegate()->peerListSetRowChecked(existing, false);
			}
			delegate()->peerListRemoveRow(existing);
		}
	} else if (existing) {
		static_cast<Row*>(existing)->setDate(date);
	} else {
		delegate()->peerListAppendRow(std::make_unique<Row>(user, date));
	}
}

void Controller::refreshRows() {
	const auto count = delegate()->peerListFullRowsCount();
	for (auto i = 0; i != count; ++i) {
		static_cast<Row*>(delegate()->peerListRowAt(i).get())->refreshSection();
	}
	delegate()->peerListSortRows([](
			const PeerListRow &a,
			const PeerListRow &b) {
		return static_cast<const Row&>(a).sortKey()
			< static_cast<const Row&>(b).sortKey();
	});
	setDescriptionText(count
		? QString()
		: _loaded
		? tr::ayu_BirthdaysEmpty(tr::now)
		: tr::lng_contacts_loading(tr::now));
	delegate()->peerListRefreshRows();
	refreshMode();
}

void Controller::refreshTitle() {
	delegate()->peerListSetTitle(_exporting
		? tr::ayu_BirthdaysExportTitle()
		: tr::lng_gift_subtitle_birthdays());
}

void Controller::refreshMode() {
	_mode = !delegate()->peerListFullRowsCount()
		? Mode::Empty
		: !_exporting
		? Mode::List
		: delegate()->peerListSelectedRowsCount()
		? Mode::ExportSelected
		: Mode::Export;
}

void SaveToFile(
		not_null<PeerListBox*> box,
		const QString &filter,
		const QString &extension,
		const QByteArray &content,
		int count) {
	const auto show = box->uiShow();
	const auto name = u"birthdays_"_q
		+ QDate::currentDate().toString(Qt::ISODate)
		+ extension;
	FileDialog::GetWritePath(
		box.get(),
		tr::ayu_BirthdaysExportTitle(tr::now),
		filter,
		name,
		[=](const QString &path) {
			if (path.isEmpty()) {
				return;
			}
			auto file = QFile(path);
			if (content.isEmpty()
				|| !file.open(QIODevice::WriteOnly)
				|| file.write(content) != content.size()
				|| !file.flush()) {
				show->showToast(tr::ayu_BirthdaysExportError(tr::now));
				return;
			}
			show->showToast({
				.text = tr::ayu_BirthdaysExportDone(
					tr::now,
					lt_count,
					count,
					lt_file,
					Text::Link(
						QFileInfo(path).fileName(),
						u"internal:show_saved_file"_q),
					Text::WithEntities),
				.filter = [=](const auto &...) {
					File::ShowInFolder(path);
					return false;
				},
			});
		});
}

void FillExportMenu(
		not_null<PopupMenu*> menu,
		not_null<PeerListBox*> box,
		not_null<Controller*> controller) {
	menu->addAction(tr::ayu_BirthdaysExportCalendar(tr::now), [=] {
		const auto entries = controller->exportEntries();
		SaveToFile(
			box,
			u"iCalendar (*.ics)"_q,
			u".ics"_q,
			BirthdaysExport::Calendar(entries),
			int(entries.size()));
	}, &st::menuIconSchedule);
	menu->addAction(tr::ayu_BirthdaysExportExcel(tr::now), [=] {
		const auto entries = controller->exportEntries();
		SaveToFile(
			box,
			u"Excel (*.xlsx)"_q,
			u".xlsx"_q,
			BirthdaysExport::Spreadsheet(entries),
			int(entries.size()));
	}, &st::menuIconExport);
}

} // namespace

rpl::producer<QString> BirthdaysTodayLabel(
		not_null<Main::Session*> session) {
	return [=](auto consumer) {
		auto lifetime = rpl::lifetime();
		const auto alive = lifetime.make_state<base::has_weak_ptr>();
		consumer.put_next(QString());
		const auto promo = &session->promoSuggestions();
		promo->requestContactBirthdays(crl::guard(alive, [=] {
			const auto today = promo->knownBirthdaysToday();
			if (today && !today->empty()) {
				consumer.put_next(Data::BirthdayCake()
					+ ' '
					+ QString::number(today->size()));
			}
		}));
		return lifetime;
	};
}

object_ptr<BoxContent> PrepareBirthdaysBox(
		not_null<Window::SessionController*> window) {
	auto controller = std::make_unique<Controller>(window);
	const auto raw = controller.get();
	auto init = [=](not_null<PeerListBox*> box) {
		const auto menu = box->lifetime().make_state<
			base::unique_qptr<PopupMenu>>();
		raw->modeValue() | rpl::on_next([=](Mode mode) {
			box->clearButtons();
			if (mode == Mode::Empty || mode == Mode::List) {
				box->addButton(tr::lng_close(), [=] { box->closeBox(); });
				if (mode == Mode::List) {
					box->addLeftButton(tr::lng_export_start(), [=] {
						raw->setExporting(true);
					});
				}
				return;
			}
			auto text = (mode == Mode::ExportSelected)
				? tr::lng_export_start()
				: tr::ayu_BirthdaysExportAll();
			box->addButton(std::move(text), [=] {
				*menu = base::make_unique_q<PopupMenu>(
					box,
					st::popupMenuWithIcons);
				FillExportMenu(menu->get(), box, raw);
				(*menu)->popup(QCursor::pos());
			});
			box->addButton(tr::lng_cancel(), [=] {
				raw->setExporting(false);
			});
		}, box->lifetime());
	};
	return ::Box<BirthdaysListBox>(
		std::move(controller),
		std::move(init));
}

} // namespace Ui
