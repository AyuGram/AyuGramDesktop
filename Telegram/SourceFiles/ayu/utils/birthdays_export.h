// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "data/data_birthday.h"

namespace BirthdaysExport {

struct Entry {
	UserId userId = 0;
	QString name;
	Data::Birthday date;
};

[[nodiscard]] QByteArray Calendar(const std::vector<Entry> &entries);
[[nodiscard]] QByteArray Spreadsheet(const std::vector<Entry> &entries);

} // namespace BirthdaysExport
