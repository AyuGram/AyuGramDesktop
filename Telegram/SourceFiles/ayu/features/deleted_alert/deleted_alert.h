// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

namespace AyuFeatures::DeletedAlert {

struct DeletedAlertInput {
	bool notifyEnabled = false;
	bool saveDeletedEnabled = true;
	bool isOutgoing = false;
	bool streamerMode = false;
	bool isAlreadyDeleted = false;
	bool isService = false;
	int64_t dialogId = 0;
	std::string chatTitle;
	std::string senderName;
	std::string messageText;
	bool hasMedia = false;
	int64_t nowMs = 0;
};

class DeletedAlertLimiter {
public:
	explicit DeletedAlertLimiter(int64_t cooldownMs = 3000);

	[[nodiscard]] bool shouldEmit(int64_t dialogId, int64_t nowMs);
	[[nodiscard]] int takeSuppressedCount(int64_t dialogId);
	void reset();

private:
	struct Entry {
		int64_t lastEmitMs = 0;
		int64_t lastSuppressedMs = 0;
		int suppressedInWindow = 0;
		int pendingReport = 0;
		bool hasEmitted = false;
	};

	[[nodiscard]] bool isWithinCooldown(
		const Entry &entry,
		int64_t nowMs) const;
	[[nodiscard]] bool isStaleBurst(
		const Entry &entry,
		int64_t nowMs) const;
	void evictIfNeeded(int64_t dialogId, int64_t nowMs);

	int64_t _cooldownMs = 3000;
	std::unordered_map<int64_t, Entry> _entries;

};

[[nodiscard]] std::string truncateUtf8(
	const std::string &text,
	size_t maxCodePoints);

[[nodiscard]] std::optional<std::string> buildDeletedAlertMessage(
	const DeletedAlertInput &input,
	DeletedAlertLimiter &limiter);

[[nodiscard]] DeletedAlertLimiter &globalLimiter();

} // namespace AyuFeatures::DeletedAlert
