// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace AyuFeatures::HistoryExport {

struct ExportMessage {
	int64_t dialogId = 0;
	int64_t fromId = 0;
	int64_t topicId = 0;
	int64_t messageId = 0;
	int date = 0;
	int eventDate = 0;
	std::string text;
	std::string mimeType;
	bool hasMedia = false;
};

struct RevisionDiff {
	std::vector<std::string> removedLines;
	std::vector<std::string> addedLines;
	bool identical = true;
};

struct DeletedStats {
	int totalCount = 0;
	int textCount = 0;
	int mediaCount = 0;
	int earliestDeleteDate = 0;
	int latestDeleteDate = 0;
	std::map<int64_t, int> countBySender;
};

[[nodiscard]] std::string formatUtcTimestamp(int unixTime);

[[nodiscard]] RevisionDiff computeLineDiff(
	const std::string &before,
	const std::string &after);

[[nodiscard]] DeletedStats computeDeletedStats(
	const std::vector<ExportMessage> &messages);

[[nodiscard]] std::string formatEditHistoryText(
	const std::string &chatTitle,
	int64_t messageId,
	const std::vector<ExportMessage> &revisionsOldestFirst,
	const std::string &currentText);

[[nodiscard]] std::string formatDeletedMessagesText(
	const std::string &chatTitle,
	int64_t dialogId,
	const std::vector<ExportMessage> &messages);

[[nodiscard]] std::string formatDeletedMessagesJson(
	const std::string &chatTitle,
	int64_t dialogId,
	const std::vector<ExportMessage> &messages,
	int exportedAtUnixTime = 0);

[[nodiscard]] std::string sanitizeExportFilename(const std::string &rawName);

} // namespace AyuFeatures::HistoryExport
