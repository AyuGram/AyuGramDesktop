// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/deleted_alert/deleted_alert.h"
#include "ayu/features/history_export/history_export.h"
#include "ayu/libs/json.hpp"

#include <climits>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool condition, const char *expr, int line) {
	if (!condition) {
		std::cerr << "FAIL [line " << line << "]: " << expr << "\n";
		++gFailures;
	}
}

#define EXPECT(expr) Check(static_cast<bool>(expr), #expr, __LINE__)

[[nodiscard]] bool IsValidUtf8(const std::string &s) {
	auto pos = size_t(0);
	while (pos < s.size()) {
		const auto b0 = static_cast<unsigned char>(s[pos]);
		if (b0 < 0x80) {
			++pos;
			continue;
		}
		const auto isCont = [](unsigned char b) {
			return (b & 0xC0) == 0x80;
		};
		if (b0 >= 0xC2 && b0 <= 0xDF && pos + 1 < s.size()) {
			const auto b1 = static_cast<unsigned char>(s[pos + 1]);
			if (!isCont(b1)) {
				return false;
			}
			pos += 2;
		} else if (b0 >= 0xE0 && b0 <= 0xEF && pos + 2 < s.size()) {
			const auto b1 = static_cast<unsigned char>(s[pos + 1]);
			const auto b2 = static_cast<unsigned char>(s[pos + 2]);
			if (!isCont(b1)
				|| !isCont(b2)
				|| (b0 == 0xE0 && b1 < 0xA0)
				|| (b0 == 0xED && b1 >= 0xA0)) {
				return false;
			}
			pos += 3;
		} else if (b0 >= 0xF0 && b0 <= 0xF4 && pos + 3 < s.size()) {
			const auto b1 = static_cast<unsigned char>(s[pos + 1]);
			const auto b2 = static_cast<unsigned char>(s[pos + 2]);
			const auto b3 = static_cast<unsigned char>(s[pos + 3]);
			if (!isCont(b1)
				|| !isCont(b2)
				|| !isCont(b3)
				|| (b0 == 0xF0 && b1 < 0x90)
				|| (b0 == 0xF4 && b1 >= 0x90)) {
				return false;
			}
			pos += 4;
		} else {
			return false;
		}
	}
	return true;
}

[[nodiscard]] bool ContainsControlByte(const std::string &s) {
	for (const auto ch : s) {
		const auto uch = static_cast<unsigned char>(ch);
		if (uch < 0x20 || uch == 0x7F) {
			return true;
		}
	}
	return false;
}

void TestUtcTimestamps() {
	using namespace AyuFeatures::HistoryExport;
	EXPECT(formatUtcTimestamp(0) == "unknown");
	EXPECT(formatUtcTimestamp(-42) == "unknown");
	EXPECT(formatUtcTimestamp(1) == "1970-01-01 00:00:01 UTC");
	EXPECT(formatUtcTimestamp(1700000000) == "2023-11-14 22:13:20 UTC");
	EXPECT(formatUtcTimestamp(INT_MAX) == "2038-01-19 03:14:07 UTC");
}

void TestLineDiff() {
	using namespace AyuFeatures::HistoryExport;

	const auto sameEmpty = computeLineDiff("", "");
	EXPECT(sameEmpty.identical);
	EXPECT(sameEmpty.removedLines.empty());
	EXPECT(sameEmpty.addedLines.empty());

	const auto sameCrlf = computeLineDiff("a\r\nb\r\nc", "a\nb\nc");
	EXPECT(sameCrlf.identical);

	const auto pureAdd = computeLineDiff("a\nc", "a\nb\nc");
	EXPECT(!pureAdd.identical);
	EXPECT(pureAdd.removedLines.empty());
	EXPECT(pureAdd.addedLines == std::vector<std::string>{"b"});

	const auto pureDel = computeLineDiff("a\nb\nc", "a\nc");
	EXPECT(!pureDel.identical);
	EXPECT(pureDel.removedLines == std::vector<std::string>{"b"});
	EXPECT(pureDel.addedLines.empty());

	const auto mixed = computeLineDiff("h\nold1\nkeep\nold2\nt", "h\nnew1\nkeep\nnew2\nt");
	EXPECT(!mixed.identical);
	EXPECT((mixed.removedLines == std::vector<std::string>{"old1", "old2"}));
	EXPECT((mixed.addedLines == std::vector<std::string>{"new1", "new2"}));

	auto bigBefore = std::string();
	auto bigAfter = std::string();
	for (auto i = 0; i < 600; ++i) {
		bigBefore += "old_" + std::to_string(i) + "\n";
		bigAfter += "new_" + std::to_string(i) + "\n";
	}
	const auto bigDiff = computeLineDiff(bigBefore, bigAfter);
	EXPECT(!bigDiff.identical);
	EXPECT(bigDiff.removedLines.size() == 600);
	EXPECT(bigDiff.addedLines.size() == 600);
}

void TestFilenameSanitization() {
	using namespace AyuFeatures::HistoryExport;

	EXPECT(sanitizeExportFilename("") == "chat");
	EXPECT(sanitizeExportFilename("   ...___   ") == "chat");
	EXPECT(sanitizeExportFilename("<>:\"/\\|?*") == "chat");
	EXPECT(sanitizeExportFilename("My: Chat/Name?") == "My_ Chat_Name");

	const auto withDel = sanitizeExportFilename(std::string("chat\x7Fname\x01\x1F") + "end");
	EXPECT(!ContainsControlByte(withDel));
	EXPECT(withDel == "chat_name_end");

	const auto withNul = sanitizeExportFilename(std::string("foo\0bar", 7));
	EXPECT(!ContainsControlByte(withNul));
	EXPECT(withNul == "foo_bar");

	EXPECT(sanitizeExportFilename("CON") == "_CON");
	EXPECT(sanitizeExportFilename("con.txt") == "_con.txt");
	EXPECT(sanitizeExportFilename("CON .txt") == "_CON .txt");
	EXPECT(sanitizeExportFilename("NUL   .json") == "_NUL   .json");
	EXPECT(sanitizeExportFilename("com1 .log") == "_com1 .log");
	EXPECT(sanitizeExportFilename("LPT9   .dat") == "_LPT9   .dat");
	EXPECT(sanitizeExportFilename("PRN   ") == "_PRN");
	EXPECT(sanitizeExportFilename("AUX") == "_AUX");
	EXPECT(sanitizeExportFilename("COM\xC2\xB9") == "_COM\xC2\xB9");
	EXPECT(sanitizeExportFilename("lpt\xC2\xB2 .txt") == "_lpt\xC2\xB2 .txt");
	EXPECT(sanitizeExportFilename("COM\xC2\xB3.json") == "_COM\xC2\xB3.json");

	EXPECT(sanitizeExportFilename("CONSOLE") == "CONSOLE");
	EXPECT(sanitizeExportFilename("COM0") == "COM0");
	EXPECT(sanitizeExportFilename("LPT0") == "LPT0");
	EXPECT(sanitizeExportFilename("CON_chat") == "CON_chat");

	const auto bidiSpoof = sanitizeExportFilename("report\xE2\x80\xAE""txt.exe");
	EXPECT(bidiSpoof == "reporttxt.exe");
	EXPECT(IsValidUtf8(bidiSpoof));

	const auto longReserved = sanitizeExportFilename("CON." + std::string(100, 'a'));
	EXPECT(longReserved.size() <= 80);
	EXPECT(longReserved.rfind("_CON.", 0) == 0);
	EXPECT(IsValidUtf8(longReserved));

	auto manyEmojis = std::string();
	for (auto i = 0; i < 30; ++i) {
		manyEmojis += "\xF0\x9F\x98\x80";
	}
	const auto cutEmoji = sanitizeExportFilename("a" + manyEmojis);
	EXPECT(cutEmoji.size() <= 80);
	EXPECT(IsValidUtf8(cutEmoji));

	const auto malformedName = sanitizeExportFilename("\xF0\xF0\x9F\x98\x80");
	EXPECT(IsValidUtf8(malformedName));
	EXPECT(malformedName == "\xF0\x9F\x98\x80");

	const auto truncTail = sanitizeExportFilename("abc\xF0\x9F\x98");
	EXPECT(IsValidUtf8(truncTail));
	EXPECT(truncTail == "abc");

	EXPECT(sanitizeExportFilename("CON\x7F.txt") == "CON_.txt");
}

void TestExportFormatting() {
	using namespace AyuFeatures::HistoryExport;

	const auto emptyText = formatDeletedMessagesText("", 123, {});
	EXPECT(emptyText.find("Unknown Chat") != std::string::npos);
	EXPECT(emptyText.find("(No deleted messages)") != std::string::npos);

	const auto msgs = std::vector<ExportMessage>{
		{
			.dialogId = -100123456,
			.fromId = 42,
			.topicId = 7,
			.messageId = 10,
			.date = 1700000000,
			.eventDate = 1700000100,
			.text = std::string("hello\0world", 11),
			.mimeType = "image/png\nfake",
			.hasMedia = true,
		},
		{
			.dialogId = -100123456,
			.fromId = 42,
			.topicId = 0,
			.messageId = 11,
			.date = 1700000200,
			.eventDate = 1700000300,
			.text = "bad utf8 \xF0\x28\x8C\x28 ok",
			.hasMedia = false,
		},
	};

	const auto stats = computeDeletedStats(msgs);
	EXPECT(stats.totalCount == 2);
	EXPECT(stats.textCount == 2);
	EXPECT(stats.mediaCount == 1);
	EXPECT(stats.earliestDeleteDate == 1700000100);
	EXPECT(stats.latestDeleteDate == 1700000300);
	EXPECT(stats.countBySender.at(42) == 2);

	const auto txt = formatDeletedMessagesText(
		std::string("Evil\nTitle\0Here", 15),
		-100123456,
		msgs);
	EXPECT(txt.find('\0') == std::string::npos);
	EXPECT(txt.find("Chat: Evil Title Here (Dialog ID: -100123456)") != std::string::npos);
	EXPECT(txt.find("[Media: image/png fake]") != std::string::npos);
	EXPECT(txt.find("helloworld") != std::string::npos);

	const auto jsonStr = formatDeletedMessagesJson(
		std::string("Chat\0Name", 9),
		-100123456,
		msgs,
		1700000500);
	const auto parsed = nlohmann::json::parse(jsonStr);
	EXPECT(parsed.at("schemaVersion") == 1);
	EXPECT(parsed.at("stats").at("totalCount") == 2);
	EXPECT(parsed.at("messages").size() == 2);
	EXPECT(parsed.at("messages")[0].at("messageId") == 10);

	const auto emptyEditTxt = formatEditHistoryText("", 5, {}, "only current");
	EXPECT(emptyEditTxt.find("Unknown Chat") != std::string::npos);
	EXPECT(emptyEditTxt.find("[Current]\nonly current\n") != std::string::npos);

	const auto nulOnlyMsgs = std::vector<ExportMessage>{
		{
			.messageId = int64_t(1) << 40,
			.text = std::string("\0\0", 2),
		},
	};
	const auto nulStats = computeDeletedStats(nulOnlyMsgs);
	EXPECT(nulStats.totalCount == 1);
	EXPECT(nulStats.textCount == 0);
	const auto wsTitleJson = nlohmann::json::parse(
		formatDeletedMessagesJson("  \n\t ", 1, nulOnlyMsgs, 1700000000));
	EXPECT(wsTitleJson.at("chatTitle") == "Unknown Chat");
	EXPECT(wsTitleJson.at("messages")[0].at("messageId") == (int64_t(1) << 40));

	const auto revs = std::vector<ExportMessage>{
		{ .date = 1700000000, .eventDate = 0, .text = "line1\nold" },
		{ .date = 1700000000, .eventDate = 1700000010, .text = "line1\nold" },
	};
	const auto bigMsgId = int64_t(5000000000LL);
	const auto editTxt = formatEditHistoryText("Chat\nBreak", bigMsgId, revs, "line1\nnew");
	EXPECT(editTxt.find("Edit History - Chat Break (Message #5000000000)") != std::string::npos);
	EXPECT(editTxt.find("2023-11-14 22:13:20 UTC") != std::string::npos);
	EXPECT(editTxt.find("  - old\n") != std::string::npos);
	EXPECT(editTxt.find("  + new\n") != std::string::npos);
}

void TestTruncateUtf8() {
	using namespace AyuFeatures::DeletedAlert;

	EXPECT(truncateUtf8("", 10).empty());
	EXPECT(truncateUtf8("   \t\n\r  ", 10).empty());
	EXPECT(truncateUtf8("hello", 0).empty());
	EXPECT(truncateUtf8("hello", 5) == "hello");
	EXPECT(truncateUtf8("hello!", 5) == "hello...");

	const auto nulPreview = truncateUtf8(std::string("hi\0secret\x7F\x07!", 12), 50);
	EXPECT(nulPreview.find('\0') == std::string::npos);
	EXPECT(!ContainsControlByte(nulPreview));
	EXPECT(nulPreview == "hi secret !");
	EXPECT(truncateUtf8(std::string("\0\0\0", 3), 10).empty());

	const auto emojis = std::string("\xF0\x9F\x98\x80\xF0\x9F\x98\x81\xF0\x9F\x98\x82");
	EXPECT(truncateUtf8(emojis, 2) == "\xF0\x9F\x98\x80\xF0\x9F\x98\x81...");
	EXPECT(truncateUtf8(emojis, 3) == emojis);

	const auto badLeadEmoji = std::string("\xF0") + "\xF0\x9F\x98\x80";
	const auto t1 = truncateUtf8(badLeadEmoji, 1);
	EXPECT(IsValidUtf8(t1));
	EXPECT(t1 == "\xEF\xBF\xBD...");

	const auto t2 = truncateUtf8(badLeadEmoji, 2);
	EXPECT(IsValidUtf8(t2));
	EXPECT(t2 == "\xEF\xBF\xBD\xF0\x9F\x98\x80");

	const auto badTwoByteLead = std::string("\xC2") + "\xF0\x9F\x98\x80";
	const auto t3 = truncateUtf8(badTwoByteLead, 2);
	EXPECT(IsValidUtf8(t3));
	EXPECT(t3 == "\xEF\xBF\xBD\xF0\x9F\x98\x80");

	const auto truncSeq = std::string("a\xF0\x9F") + "b";
	const auto t4 = truncateUtf8(truncSeq, 10);
	EXPECT(IsValidUtf8(t4));
	EXPECT(t4 == "a\xEF\xBF\xBD\xEF\xBF\xBD""b");

	const auto badOverlongAndSurrogate = std::string("\xC0\xAF\xED\xA0\x80\xF4\x90\x80\x80Z");
	const auto t5 = truncateUtf8(badOverlongAndSurrogate, 20);
	EXPECT(IsValidUtf8(t5));
	EXPECT(t5.back() == 'Z');
}

void TestDeletedAlertLimiter() {
	using namespace AyuFeatures::DeletedAlert;

	auto limiter = DeletedAlertLimiter(3000);
	EXPECT(limiter.shouldEmit(1, 1000));
	EXPECT(limiter.takeSuppressedCount(1) == 0);
	EXPECT(!limiter.shouldEmit(1, 1500));
	EXPECT(!limiter.shouldEmit(1, 2500));
	EXPECT(limiter.shouldEmit(1, 4100));
	EXPECT(limiter.takeSuppressedCount(1) == 2);
	EXPECT(limiter.takeSuppressedCount(1) == 0);

	limiter.reset();
	EXPECT(limiter.shouldEmit(1, 1000));
	EXPECT(!limiter.shouldEmit(1, 1200));
	EXPECT(!limiter.shouldEmit(1, 1400));
	EXPECT(limiter.shouldEmit(1, 10000));
	EXPECT(limiter.takeSuppressedCount(1) == 0);

	limiter.reset();
	EXPECT(limiter.shouldEmit(1, 5000));
	EXPECT(!limiter.shouldEmit(1, 5200));
	EXPECT(limiter.shouldEmit(1, 1000));
	EXPECT(limiter.takeSuppressedCount(1) == 0);

	limiter.reset();
	EXPECT(limiter.shouldEmit(1, 1000));
	EXPECT(!limiter.shouldEmit(1, 1500));
	EXPECT(limiter.shouldEmit(1, 4100));
	EXPECT(limiter.shouldEmit(1, 7200));
	EXPECT(limiter.takeSuppressedCount(1) == 0);

	limiter.reset();
	EXPECT(limiter.shouldEmit(1, 1000));
	EXPECT(!limiter.shouldEmit(1, 1000));
	EXPECT(limiter.shouldEmit(1, 4000));
	EXPECT(!limiter.shouldEmit(1, 4000));
	EXPECT(limiter.shouldEmit(1, 7000));
	EXPECT(limiter.takeSuppressedCount(1) == 1);

	limiter.reset();
	EXPECT(limiter.shouldEmit(1, 1000));
	EXPECT(!limiter.shouldEmit(1, 3999));
	EXPECT(limiter.shouldEmit(1, 6500));
	EXPECT(limiter.takeSuppressedCount(1) == 1);

	limiter.reset();
	EXPECT(limiter.shouldEmit(1, 1000));
	EXPECT(!limiter.shouldEmit(1, 3999));
	EXPECT(limiter.shouldEmit(1, 7000));
	EXPECT(limiter.takeSuppressedCount(1) == 0);

	limiter.reset();
	for (int64_t id = 1; id <= 255; ++id) {
		EXPECT(limiter.shouldEmit(id, 1000));
	}
	EXPECT(limiter.shouldEmit(999, 19500));
	EXPECT(limiter.shouldEmit(1000, 20000));
	EXPECT(!limiter.shouldEmit(999, 20100));

	limiter.reset();
	for (int64_t id = 1; id <= 255; ++id) {
		EXPECT(limiter.shouldEmit(id, 10000));
	}
	EXPECT(limiter.shouldEmit(888, 10000));
	EXPECT(!limiter.shouldEmit(888, 12900));
	EXPECT(limiter.shouldEmit(1000, 14000));
	EXPECT(limiter.shouldEmit(888, 14100));
	EXPECT(limiter.takeSuppressedCount(888) == 1);

	limiter.reset();
	for (int64_t id = 1; id <= 256; ++id) {
		EXPECT(limiter.shouldEmit(id, 10000 + id));
	}
	EXPECT(limiter.shouldEmit(9999, 10300));
	EXPECT(!limiter.shouldEmit(256, 10350));
	EXPECT(!limiter.shouldEmit(2, 10350));

	limiter.reset();
	EXPECT(limiter.shouldEmit(7, std::numeric_limits<int64_t>::min() + 10));
	EXPECT(limiter.shouldEmit(7, std::numeric_limits<int64_t>::max() - 10));

	auto zeroLimiter = DeletedAlertLimiter(-500);
	EXPECT(zeroLimiter.shouldEmit(1, 1000));
	EXPECT(zeroLimiter.shouldEmit(1, 1000));
}

void TestBuildDeletedAlertMessage() {
	using namespace AyuFeatures::DeletedAlert;

	auto limiter = DeletedAlertLimiter(3000);

	auto svcInput = DeletedAlertInput{
		.notifyEnabled = true,
		.saveDeletedEnabled = true,
		.isService = true,
		.dialogId = 55,
		.chatTitle = "Group",
		.senderName = "Alice",
		.messageText = "joined",
		.nowMs = 1000,
	};
	EXPECT(!buildDeletedAlertMessage(svcInput, limiter).has_value());

	auto normalInput = DeletedAlertInput{
		.notifyEnabled = true,
		.saveDeletedEnabled = true,
		.dialogId = 55,
		.chatTitle = "Group",
		.senderName = "Alice",
		.messageText = std::string("hello\0world", 11),
		.nowMs = 1100,
	};
	const auto msg1 = buildDeletedAlertMessage(normalInput, limiter);
	EXPECT(msg1.has_value());
	EXPECT(*msg1 == "Deleted (Alice in Group): hello world");

	normalInput.nowMs = 1200;
	EXPECT(!buildDeletedAlertMessage(normalInput, limiter).has_value());

	normalInput.streamerMode = true;
	normalInput.nowMs = 4200;
	const auto msg2 = buildDeletedAlertMessage(normalInput, limiter);
	EXPECT(msg2.has_value());
	EXPECT(*msg2 == "Deleted message saved (+1 more)");

	auto mediaInput = DeletedAlertInput{
		.notifyEnabled = true,
		.saveDeletedEnabled = true,
		.dialogId = 77,
		.chatTitle = "Bob",
		.senderName = "Bob",
		.messageText = std::string("\0 \n", 3),
		.hasMedia = true,
		.nowMs = 1000,
	};
	const auto mediaMsg = buildDeletedAlertMessage(mediaInput, limiter);
	EXPECT(mediaMsg.has_value());
	EXPECT(*mediaMsg == "Deleted (Bob): [Media]");
}

} // namespace

int main() {
	TestUtcTimestamps();
	TestLineDiff();
	TestFilenameSanitization();
	TestExportFormatting();
	TestTruncateUtf8();
	TestDeletedAlertLimiter();
	TestBuildDeletedAlertMessage();

	if (gFailures > 0) {
		std::cerr << gFailures << " check(s) failed.\n";
		return 1;
	}
	std::cout << "All AyuGram feature unit tests passed.\n";
	return 0;
}
