// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/history_export/history_export.h"

#include "ayu/libs/json.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <sstream>

namespace AyuFeatures::HistoryExport {
namespace {

constexpr auto kMaxLcsLines = size_t(512);
constexpr auto kMaxFilenameBytes = size_t(80);

[[nodiscard]] std::vector<std::string> SplitLines(const std::string &input) {
	auto lines = std::vector<std::string>();
	if (input.empty()) {
		return lines;
	}
	auto start = size_t(0);
	while (start <= input.size()) {
		auto end = input.find('\n', start);
		if (end == std::string::npos) {
			end = input.size();
		}
		auto line = input.substr(start, end - start);
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		lines.push_back(std::move(line));
		if (end == input.size()) {
			break;
		}
		start = end + 1;
	}
	return lines;
}

[[nodiscard]] bool IsWindowsReservedName(const std::string &upper) {
	if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL") {
		return true;
	}
	const auto isComOrLpt = (upper.rfind("COM", 0) == 0)
		|| (upper.rfind("LPT", 0) == 0);
	if (isComOrLpt
		&& upper.size() == 4
		&& upper[3] >= '1'
		&& upper[3] <= '9') {
		return true;
	}
	if (isComOrLpt
		&& upper.size() == 5
		&& static_cast<unsigned char>(upper[3]) == 0xC2) {
		const auto b4 = static_cast<unsigned char>(upper[4]);
		if (b4 == 0xB9 || b4 == 0xB2 || b4 == 0xB3) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] bool IsBidiControlUtf8(
		const std::string &s,
		size_t pos,
		size_t len) {
	if (len != 3) {
		return false;
	}
	const auto b0 = static_cast<unsigned char>(s[pos]);
	const auto b1 = static_cast<unsigned char>(s[pos + 1]);
	const auto b2 = static_cast<unsigned char>(s[pos + 2]);
	return (b0 == 0xE2)
		&& (((b1 == 0x80) && (b2 >= 0xAA && b2 <= 0xAE))
			|| ((b1 == 0x81) && (b2 >= 0xA6 && b2 <= 0xA9)));
}

[[nodiscard]] size_t ValidUtf8SeqLen(const std::string &s, size_t pos) {
	if (pos >= s.size()) {
		return 0;
	}
	const auto b0 = static_cast<unsigned char>(s[pos]);
	if (b0 < 0x80) {
		return 1;
	}
	const auto isCont = [](unsigned char b) {
		return (b & 0xC0) == 0x80;
	};
	if (b0 >= 0xC2 && b0 <= 0xDF && pos + 1 < s.size()) {
		const auto b1 = static_cast<unsigned char>(s[pos + 1]);
		if (isCont(b1)) {
			return 2;
		}
	} else if (b0 >= 0xE0 && b0 <= 0xEF && pos + 2 < s.size()) {
		const auto b1 = static_cast<unsigned char>(s[pos + 1]);
		const auto b2 = static_cast<unsigned char>(s[pos + 2]);
		if (isCont(b1)
			&& isCont(b2)
			&& !(b0 == 0xE0 && b1 < 0xA0)
			&& !(b0 == 0xED && b1 >= 0xA0)) {
			return 3;
		}
	} else if (b0 >= 0xF0 && b0 <= 0xF4 && pos + 3 < s.size()) {
		const auto b1 = static_cast<unsigned char>(s[pos + 1]);
		const auto b2 = static_cast<unsigned char>(s[pos + 2]);
		const auto b3 = static_cast<unsigned char>(s[pos + 3]);
		if (isCont(b1)
			&& isCont(b2)
			&& isCont(b3)
			&& !(b0 == 0xF0 && b1 < 0x90)
			&& !(b0 == 0xF4 && b1 >= 0x90)) {
			return 4;
		}
	}
	return 0;
}

[[nodiscard]] size_t Utf8PrefixByteCount(const std::string &s, size_t maxBytes) {
	if (s.size() <= maxBytes) {
		return s.size();
	}
	auto pos = size_t(0);
	while (pos < s.size()) {
		const auto validLen = ValidUtf8SeqLen(s, pos);
		const auto step = (validLen > 0) ? validLen : size_t(1);
		if (pos + step > maxBytes) {
			break;
		}
		pos += step;
	}
	return pos;
}

void TrimFilenameEdges(std::string &out) {
	while (!out.empty()
		&& (out.front() == ' ' || out.front() == '.' || out.front() == '_')) {
		out.erase(out.begin());
	}
	while (!out.empty()
		&& (out.back() == ' ' || out.back() == '.' || out.back() == '_')) {
		out.pop_back();
	}
}

[[nodiscard]] std::string SanitizeSingleLineHeader(const std::string &input) {
	auto out = std::string();
	out.reserve(input.size());
	auto inSpace = true;
	for (const auto ch : input) {
		const auto uch = static_cast<unsigned char>(ch);
		if (uch <= 0x20 || uch == 0x7F) {
			if (!inSpace) {
				out.push_back(' ');
				inSpace = true;
			}
		} else {
			out.push_back(ch);
			inSpace = false;
		}
	}
	if (!out.empty() && out.back() == ' ') {
		out.pop_back();
	}
	return out;
}

[[nodiscard]] std::string StripNullBytes(const std::string &input) {
	if (input.find('\0') == std::string::npos) {
		return input;
	}
	auto out = std::string();
	out.reserve(input.size());
	for (const auto ch : input) {
		if (ch != '\0') {
			out.push_back(ch);
		}
	}
	return out;
}

} // namespace

std::string formatUtcTimestamp(int unixTime) {
	if (unixTime <= 0) {
		return "unknown";
	}
	const auto raw = static_cast<std::time_t>(unixTime);
	auto tmVal = std::tm{};
#ifdef _WIN32
	if (gmtime_s(&tmVal, &raw) != 0) {
		return "unknown";
	}
#else
	if (!gmtime_r(&raw, &tmVal)) {
		return "unknown";
	}
#endif
	char buf[32] = {};
	std::snprintf(
		buf,
		sizeof(buf),
		"%04d-%02d-%02d %02d:%02d:%02d UTC",
		tmVal.tm_year + 1900,
		tmVal.tm_mon + 1,
		tmVal.tm_mday,
		tmVal.tm_hour,
		tmVal.tm_min,
		tmVal.tm_sec);
	return std::string(buf);
}

RevisionDiff computeLineDiff(
		const std::string &before,
		const std::string &after) {
	const auto oldLines = SplitLines(before);
	const auto newLines = SplitLines(after);

	auto result = RevisionDiff();
	if (oldLines == newLines) {
		result.identical = true;
		return result;
	}
	result.identical = false;

	auto prefix = size_t(0);
	const auto minSize = std::min(oldLines.size(), newLines.size());
	while (prefix < minSize && oldLines[prefix] == newLines[prefix]) {
		++prefix;
	}

	auto suffix = size_t(0);
	while (suffix < (minSize - prefix)
		&& oldLines[oldLines.size() - 1 - suffix]
			== newLines[newLines.size() - 1 - suffix]) {
		++suffix;
	}

	const auto oldMidLen = oldLines.size() - prefix - suffix;
	const auto newMidLen = newLines.size() - prefix - suffix;

	if (oldMidLen == 0) {
		for (auto j = size_t(0); j < newMidLen; ++j) {
			result.addedLines.push_back(newLines[prefix + j]);
		}
		return result;
	}
	if (newMidLen == 0) {
		for (auto i = size_t(0); i < oldMidLen; ++i) {
			result.removedLines.push_back(oldLines[prefix + i]);
		}
		return result;
	}

	if (oldMidLen > kMaxLcsLines || newMidLen > kMaxLcsLines) {
		for (auto i = size_t(0); i < oldMidLen; ++i) {
			result.removedLines.push_back(oldLines[prefix + i]);
		}
		for (auto j = size_t(0); j < newMidLen; ++j) {
			result.addedLines.push_back(newLines[prefix + j]);
		}
		return result;
	}

	const auto cols = newMidLen + 1;
	auto dp = std::vector<int>((oldMidLen + 1) * cols, 0);
	for (auto i = oldMidLen; i > 0; --i) {
		for (auto j = newMidLen; j > 0; --j) {
			const auto idx = (i - 1) * cols + (j - 1);
			if (oldLines[prefix + i - 1] == newLines[prefix + j - 1]) {
				dp[idx] = dp[i * cols + j] + 1;
			} else {
				dp[idx] = std::max(dp[i * cols + (j - 1)], dp[(i - 1) * cols + j]);
			}
		}
	}

	auto i = size_t(0);
	auto j = size_t(0);
	while (i < oldMidLen && j < newMidLen) {
		if (oldLines[prefix + i] == newLines[prefix + j]) {
			++i;
			++j;
		} else if (dp[(i + 1) * cols + j] >= dp[i * cols + (j + 1)]) {
			result.removedLines.push_back(oldLines[prefix + i]);
			++i;
		} else {
			result.addedLines.push_back(newLines[prefix + j]);
			++j;
		}
	}
	while (i < oldMidLen) {
		result.removedLines.push_back(oldLines[prefix + i]);
		++i;
	}
	while (j < newMidLen) {
		result.addedLines.push_back(newLines[prefix + j]);
		++j;
	}
	return result;
}

DeletedStats computeDeletedStats(const std::vector<ExportMessage> &messages) {
	auto stats = DeletedStats();
	stats.totalCount = static_cast<int>(messages.size());
	for (const auto &msg : messages) {
		if (!StripNullBytes(msg.text).empty()) {
			++stats.textCount;
		}
		if (msg.hasMedia) {
			++stats.mediaCount;
		}
		if (msg.eventDate > 0) {
			if (stats.earliestDeleteDate == 0
				|| msg.eventDate < stats.earliestDeleteDate) {
				stats.earliestDeleteDate = msg.eventDate;
			}
			if (msg.eventDate > stats.latestDeleteDate) {
				stats.latestDeleteDate = msg.eventDate;
			}
		}
		if (msg.fromId != 0) {
			++stats.countBySender[msg.fromId];
		}
	}
	return stats;
}

std::string formatEditHistoryText(
		const std::string &chatTitle,
		int64_t messageId,
		const std::vector<ExportMessage> &revisionsOldestFirst,
		const std::string &currentText) {
	const auto safeTitle = SanitizeSingleLineHeader(chatTitle);
	const auto cleanCurrent = StripNullBytes(currentText);
	auto out = std::ostringstream();
	out << "Edit History - "
		<< (safeTitle.empty() ? "Unknown Chat" : safeTitle)
		<< " (Message #" << messageId << ")\n";
	out << "Revisions saved: " << revisionsOldestFirst.size() << "\n";

	if (revisionsOldestFirst.empty()) {
		out << "\n[Current]\n" << cleanCurrent << "\n";
		return out.str();
	}

	for (auto i = size_t(0); i < revisionsOldestFirst.size(); ++i) {
		const auto &rev = revisionsOldestFirst[i];
		const auto cleanRev = StripNullBytes(rev.text);
		out << "\n--- Revision #" << (i + 1)
			<< " (" << formatUtcTimestamp(rev.eventDate > 0 ? rev.eventDate : rev.date)
			<< ") ---\n";
		out << cleanRev << "\n";

		const auto nextText = (i + 1 < revisionsOldestFirst.size())
			? StripNullBytes(revisionsOldestFirst[i + 1].text)
			: cleanCurrent;
		const auto diff = computeLineDiff(cleanRev, nextText);
		if (!diff.identical) {
			out << "Changes -> "
				<< (i + 1 < revisionsOldestFirst.size()
					? ("Revision #" + std::to_string(i + 2))
					: std::string("Current"))
				<< ":\n";
			for (const auto &line : diff.removedLines) {
				out << "  - " << line << "\n";
			}
			for (const auto &line : diff.addedLines) {
				out << "  + " << line << "\n";
			}
		}
	}

	out << "\n--- Current ---\n" << cleanCurrent << "\n";
	return out.str();
}

std::string formatDeletedMessagesText(
		const std::string &chatTitle,
		int64_t dialogId,
		const std::vector<ExportMessage> &messages) {
	const auto stats = computeDeletedStats(messages);
	const auto safeTitle = SanitizeSingleLineHeader(chatTitle);
	auto out = std::ostringstream();
	out << "AyuGram Deleted Messages Export\n";
	out << "Chat: " << (safeTitle.empty() ? "Unknown Chat" : safeTitle)
		<< " (Dialog ID: " << dialogId << ")\n";
	out << "Total: " << stats.totalCount
		<< " | With text: " << stats.textCount
		<< " | With media: " << stats.mediaCount << "\n";
	if (stats.earliestDeleteDate > 0) {
		out << "Range: " << formatUtcTimestamp(stats.earliestDeleteDate)
			<< " -> " << formatUtcTimestamp(stats.latestDeleteDate) << "\n";
	}
	out << "============================================================\n";

	if (messages.empty()) {
		out << "(No deleted messages)\n";
		return out.str();
	}

	for (const auto &msg : messages) {
		out << "\n[#" << msg.messageId
			<< "] Sent: " << formatUtcTimestamp(msg.date)
			<< " | Deleted: " << formatUtcTimestamp(msg.eventDate)
			<< " | From ID: " << msg.fromId;
		if (msg.topicId != 0) {
			out << " | Topic ID: " << msg.topicId;
		}
		out << "\n";
		if (msg.hasMedia) {
			const auto cleanMime = SanitizeSingleLineHeader(msg.mimeType);
			out << "[Media"
				<< (cleanMime.empty() ? "" : (": " + cleanMime))
				<< "]\n";
		}
		const auto cleanText = StripNullBytes(msg.text);
		if (!cleanText.empty()) {
			out << cleanText << "\n";
		}
	}
	return out.str();
}

std::string formatDeletedMessagesJson(
		const std::string &chatTitle,
		int64_t dialogId,
		const std::vector<ExportMessage> &messages,
		int exportedAtUnixTime) {
	const auto stats = computeDeletedStats(messages);
	auto bySender = nlohmann::json::object();
	for (const auto &[senderId, count] : stats.countBySender) {
		bySender[std::to_string(senderId)] = count;
	}

	auto items = nlohmann::json::array();
	for (const auto &msg : messages) {
		items.push_back({
			{"messageId", msg.messageId},
			{"dialogId", msg.dialogId},
			{"fromId", msg.fromId},
			{"topicId", msg.topicId},
			{"date", msg.date},
			{"dateUtc", formatUtcTimestamp(msg.date)},
			{"deletedAt", msg.eventDate},
			{"deletedAtUtc", formatUtcTimestamp(msg.eventDate)},
			{"text", msg.text},
			{"hasMedia", msg.hasMedia},
			{"mimeType", msg.mimeType},
		});
	}

	const auto safeTitle = SanitizeSingleLineHeader(chatTitle);
	auto root = nlohmann::json{
		{"schemaVersion", 1},
		{"chatTitle", safeTitle.empty() ? "Unknown Chat" : chatTitle},
		{"dialogId", dialogId},
		{"exportedAt", exportedAtUnixTime},
		{"exportedAtUtc", formatUtcTimestamp(exportedAtUnixTime)},
		{"stats", {
			{"totalCount", stats.totalCount},
			{"textCount", stats.textCount},
			{"mediaCount", stats.mediaCount},
			{"earliestDeleteDate", stats.earliestDeleteDate},
			{"latestDeleteDate", stats.latestDeleteDate},
			{"countBySender", std::move(bySender)},
		}},
		{"messages", std::move(items)},
	};
	return root.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::string sanitizeExportFilename(const std::string &rawName) {
	auto out = std::string();
	out.reserve(std::min(rawName.size(), kMaxFilenameBytes));
	auto prevUnderscore = false;
	auto pos = size_t(0);
	while (pos < rawName.size()) {
		const auto validLen = ValidUtf8SeqLen(rawName, pos);
		if (validLen == 1) {
			const auto ch = rawName[pos];
			const auto uch = static_cast<unsigned char>(ch);
			const auto forbidden = (uch < 0x20)
				|| (uch == 0x7F)
				|| (ch == '<') || (ch == '>') || (ch == ':') || (ch == '"')
				|| (ch == '/') || (ch == '\\') || (ch == '|')
				|| (ch == '?') || (ch == '*');
			if (forbidden) {
				if (!out.empty() && !prevUnderscore) {
					out.push_back('_');
					prevUnderscore = true;
				}
			} else {
				out.push_back(ch);
				prevUnderscore = (ch == '_');
			}
			++pos;
		} else if (validLen > 1) {
			if (!IsBidiControlUtf8(rawName, pos, validLen)) {
				out.append(rawName, pos, validLen);
				prevUnderscore = false;
			}
			pos += validLen;
		} else {
			if (!out.empty() && !prevUnderscore) {
				out.push_back('_');
				prevUnderscore = true;
			}
			++pos;
		}
	}

	TrimFilenameEdges(out);

	if (out.size() > kMaxFilenameBytes) {
		out.resize(Utf8PrefixByteCount(out, kMaxFilenameBytes));
		TrimFilenameEdges(out);
	}

	if (out.empty()) {
		return "chat";
	}

	auto upper = std::string();
	upper.reserve(out.size());
	for (const auto ch : out) {
		upper.push_back((ch >= 'a' && ch <= 'z')
			? static_cast<char>(ch - 'a' + 'A')
			: ch);
	}
	const auto dotPos = upper.find('.');
	auto stem = (dotPos == std::string::npos) ? upper : upper.substr(0, dotPos);
	while (!stem.empty() && stem.back() == ' ') {
		stem.pop_back();
	}
	if (IsWindowsReservedName(stem)) {
		if (out.size() >= kMaxFilenameBytes) {
			out.resize(Utf8PrefixByteCount(out, kMaxFilenameBytes - 1));
			TrimFilenameEdges(out);
		}
		out = "_" + out;
	}
	return out;
}

} // namespace AyuFeatures::HistoryExport
