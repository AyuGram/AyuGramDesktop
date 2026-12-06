// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/history_export/history_export.h"

#include "ayu/libs/json.hpp"

#include <algorithm>
#include <cctype>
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
	if (upper.size() == 4
		&& ((upper.rfind("COM", 0) == 0) || (upper.rfind("LPT", 0) == 0))
		&& upper[3] >= '1'
		&& upper[3] <= '9') {
		return true;
	}
	return false;
}

[[nodiscard]] size_t Utf8PrefixByteCount(const std::string &s, size_t maxBytes) {
	if (s.size() <= maxBytes) {
		return s.size();
	}
	auto pos = maxBytes;
	while (pos > 0 && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80) {
		--pos;
	}
	return pos;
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
		if (!msg.text.empty()) {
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
		int messageId,
		const std::vector<ExportMessage> &revisionsOldestFirst,
		const std::string &currentText) {
	auto out = std::ostringstream();
	out << "Edit History - "
		<< (chatTitle.empty() ? "Unknown Chat" : chatTitle)
		<< " (Message #" << messageId << ")\n";
	out << "Revisions saved: " << revisionsOldestFirst.size() << "\n";

	if (revisionsOldestFirst.empty()) {
		out << "\n[Current]\n" << currentText << "\n";
		return out.str();
	}

	for (auto i = size_t(0); i < revisionsOldestFirst.size(); ++i) {
		const auto &rev = revisionsOldestFirst[i];
		out << "\n--- Revision #" << (i + 1)
			<< " (" << formatUtcTimestamp(rev.eventDate > 0 ? rev.eventDate : rev.date)
			<< ") ---\n";
		out << rev.text << "\n";

		const auto &nextText = (i + 1 < revisionsOldestFirst.size())
			? revisionsOldestFirst[i + 1].text
			: currentText;
		const auto diff = computeLineDiff(rev.text, nextText);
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

	out << "\n--- Current ---\n" << currentText << "\n";
	return out.str();
}

std::string formatDeletedMessagesText(
		const std::string &chatTitle,
		int64_t dialogId,
		const std::vector<ExportMessage> &messages) {
	const auto stats = computeDeletedStats(messages);
	auto out = std::ostringstream();
	out << "AyuGram Deleted Messages Export\n";
	out << "Chat: " << (chatTitle.empty() ? "Unknown Chat" : chatTitle)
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
			out << "[Media"
				<< (msg.mimeType.empty() ? "" : (": " + msg.mimeType))
				<< "]\n";
		}
		if (!msg.text.empty()) {
			out << msg.text << "\n";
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

	auto root = nlohmann::json{
		{"schemaVersion", 1},
		{"chatTitle", chatTitle.empty() ? "Unknown Chat" : chatTitle},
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
	for (const auto ch : rawName) {
		const auto uch = static_cast<unsigned char>(ch);
		const auto forbidden = (uch < 0x20)
			|| (ch == '<') || (ch == '>') || (ch == ':') || (ch == '"')
			|| (ch == '/') || (ch == '\\') || (ch == '|')
			|| (ch == '?') || (ch == '*');
		if (forbidden) {
			if (!out.empty() && !prevUnderscore) {
				out.push_back('_');
				prevUnderscore = true;
			}
			continue;
		}
		out.push_back(ch);
		prevUnderscore = (ch == '_');
	}

	while (!out.empty() && (out.front() == ' ' || out.front() == '.' || out.front() == '_')) {
		out.erase(out.begin());
	}
	while (!out.empty() && (out.back() == ' ' || out.back() == '.' || out.back() == '_')) {
		out.pop_back();
	}

	if (out.size() > kMaxFilenameBytes) {
		out.resize(Utf8PrefixByteCount(out, kMaxFilenameBytes));
		while (!out.empty() && (out.back() == ' ' || out.back() == '.' || out.back() == '_')) {
			out.pop_back();
		}
	}

	if (out.empty()) {
		return "chat";
	}

	auto upper = std::string();
	upper.reserve(out.size());
	for (const auto ch : out) {
		upper.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
	}
	const auto dotPos = upper.find('.');
	const auto stem = (dotPos == std::string::npos) ? upper : upper.substr(0, dotPos);
	if (IsWindowsReservedName(stem)) {
		out = "_" + out;
	}
	return out;
}

} // namespace AyuFeatures::HistoryExport
