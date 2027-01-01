// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/utils/birthdays_export.h"

#include "lang/lang_keys.h"
#include "statistics/statistics_xlsx.h"

namespace BirthdaysExport {
namespace {

[[nodiscard]] QString Escaped(QString text) {
	return text
		.replace('\\', u"\\\\"_q)
		.replace(';', u"\\;"_q)
		.replace(',', u"\\,"_q)
		.replace('\n', u"\\n"_q);
}

[[nodiscard]] QDate FirstOccurrence(Data::Birthday date) {
	// A yearly event on February 29 would only repeat in leap years.
	const auto day = (date.month() == 2)
		? std::min(date.day(), 28)
		: date.day();
	return QDate(QDate::currentDate().year(), date.month(), day);
}

} // namespace

QByteArray Calendar(const std::vector<Entry> &entries) {
	const auto stamp = QDateTime::currentDateTimeUtc().toString(
		u"yyyyMMdd'T'HHmmss'Z'"_q);
	auto lines = QStringList{
		u"BEGIN:VCALENDAR"_q,
		u"VERSION:2.0"_q,
		u"PRODID:-//AyuGram//Birthdays//EN"_q,
	};
	for (const auto &entry : entries) {
		const auto first = FirstOccurrence(entry.date);
		const auto title = Data::BirthdayCake() + ' ' + entry.name;
		lines
			<< u"BEGIN:VEVENT"_q
			<< u"UID:birthday-%1@ayugram"_q.arg(entry.userId.bare)
			<< u"DTSTAMP:"_q + stamp
			<< u"DTSTART;VALUE=DATE:"_q + first.toString(u"yyyyMMdd"_q)
			<< u"DTEND;VALUE=DATE:"_q
				+ first.addDays(1).toString(u"yyyyMMdd"_q)
			<< u"RRULE:FREQ=YEARLY"_q
			<< u"SUMMARY:"_q + Escaped(title)
			<< u"DESCRIPTION:"_q
				+ Escaped(Data::BirthdayText(entry.date, true))
			<< u"TRANSP:TRANSPARENT"_q
			<< u"END:VEVENT"_q;
	}
	lines << u"END:VCALENDAR"_q << QString();
	return lines.join(u"\r\n"_q).toUtf8();
}

QByteArray Spreadsheet(const std::vector<Entry> &entries) {
	using namespace Statistic::Xlsx;

	auto sheet = Sheet{ .name = tr::lng_gift_subtitle_birthdays(tr::now) };
	sheet.rows.push_back({
		Header(tr::lng_settings_name_label(tr::now)),
		Header(tr::lng_date_input_day(tr::now)),
		Header(tr::lng_date_input_month(tr::now)),
		Header(tr::lng_date_input_year(tr::now)),
	});
	for (const auto &entry : entries) {
		const auto year = entry.date.year();
		sheet.rows.push_back({
			Text(entry.name),
			Number(entry.date.day()),
			Number(entry.date.month()),
			year ? Number(year) : Cell(),
		});
	}
	return Serialize({ sheet });
}

} // namespace BirthdaysExport
