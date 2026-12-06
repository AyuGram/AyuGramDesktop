// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/deleted_alert/deleted_alert.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace AyuFeatures::DeletedAlert {
namespace {

constexpr auto kMaxPreviewCodePoints = size_t(80);
constexpr auto kMaxNameCodePoints = size_t(40);
constexpr auto kMaxTrackedDialogs = size_t(256);
constexpr auto kUtf8Replacement = "\xEF\xBF\xBD";

[[nodiscard]] std::string CollapseWhitespace(const std::string &text) {
	auto out = std::string();
	out.reserve(text.size());
	auto inSpace = true;
	for (const auto ch : text) {
		const auto uch = static_cast<unsigned char>(ch);
		const auto isWsOrControl = (uch <= 0x20) || (uch == 0x7F);
		if (isWsOrControl) {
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

[[nodiscard]] uint64_t ElapsedSince(int64_t nowMs, int64_t startMs) {
	return static_cast<uint64_t>(nowMs) - static_cast<uint64_t>(startMs);
}

} // namespace

DeletedAlertLimiter::DeletedAlertLimiter(int64_t cooldownMs)
: _cooldownMs(std::max<int64_t>(0, cooldownMs)) {
}

bool DeletedAlertLimiter::isWithinCooldown(
		const Entry &entry,
		int64_t nowMs) const {
	return entry.hasEmitted
		&& (_cooldownMs > 0)
		&& (nowMs >= entry.lastEmitMs)
		&& (ElapsedSince(nowMs, entry.lastEmitMs)
			< static_cast<uint64_t>(_cooldownMs));
}

bool DeletedAlertLimiter::isStaleBurst(
		const Entry &entry,
		int64_t nowMs) const {
	if (!entry.hasEmitted
		|| (nowMs < entry.lastEmitMs)
		|| (_cooldownMs == 0)) {
		return true;
	}
	const auto cooldown = static_cast<uint64_t>(_cooldownMs);
	if (entry.suppressedInWindow > 0) {
		if (nowMs < entry.lastSuppressedMs) {
			return true;
		}
		if (ElapsedSince(nowMs, entry.lastSuppressedMs) < cooldown) {
			return false;
		}
	}
	const auto elapsed = ElapsedSince(nowMs, entry.lastEmitMs);
	return (elapsed >= cooldown) && ((elapsed - cooldown) >= cooldown);
}

void DeletedAlertLimiter::evictIfNeeded(int64_t dialogId, int64_t nowMs) {
	if (_entries.size() < kMaxTrackedDialogs || _entries.contains(dialogId)) {
		return;
	}

	for (auto it = _entries.begin(); it != _entries.end(); ) {
		if (isStaleBurst(it->second, nowMs)) {
			it = _entries.erase(it);
		} else {
			++it;
		}
	}
	if (_entries.size() < kMaxTrackedDialogs) {
		return;
	}

	for (auto it = _entries.begin(); it != _entries.end(); ) {
		if (!isWithinCooldown(it->second, nowMs)
			&& (it->second.suppressedInWindow == 0)
			&& (it->second.pendingReport == 0)) {
			it = _entries.erase(it);
		} else {
			++it;
		}
	}
	if (_entries.size() < kMaxTrackedDialogs) {
		return;
	}

	for (auto it = _entries.begin(); it != _entries.end(); ) {
		if (!isWithinCooldown(it->second, nowMs)) {
			it = _entries.erase(it);
		} else {
			++it;
		}
	}
	if (_entries.size() < kMaxTrackedDialogs) {
		return;
	}

	auto oldest = _entries.begin();
	for (auto it = std::next(oldest); it != _entries.end(); ++it) {
		if (it->second.lastEmitMs < oldest->second.lastEmitMs) {
			oldest = it;
		}
	}
	_entries.erase(oldest);
}

bool DeletedAlertLimiter::shouldEmit(int64_t dialogId, int64_t nowMs) {
	evictIfNeeded(dialogId, nowMs);
	auto &entry = _entries[dialogId];
	if (isWithinCooldown(entry, nowMs)) {
		entry.pendingReport = 0;
		if (entry.suppressedInWindow < std::numeric_limits<int>::max()) {
			++entry.suppressedInWindow;
		}
		entry.lastSuppressedMs = nowMs;
		return false;
	}
	const auto pending = (entry.hasEmitted
		&& (entry.suppressedInWindow > 0)
		&& !isStaleBurst(entry, nowMs))
		? entry.suppressedInWindow
		: 0;
	entry.suppressedInWindow = 0;
	entry.pendingReport = pending;
	entry.lastEmitMs = nowMs;
	entry.hasEmitted = true;
	return true;
}

int DeletedAlertLimiter::takeSuppressedCount(int64_t dialogId) {
	const auto it = _entries.find(dialogId);
	if (it == _entries.end()) {
		return 0;
	}
	return std::exchange(it->second.pendingReport, 0);
}

void DeletedAlertLimiter::reset() {
	_entries.clear();
}

std::string truncateUtf8(const std::string &text, size_t maxCodePoints) {
	const auto normalized = CollapseWhitespace(text);
	if (normalized.empty() || maxCodePoints == 0) {
		return {};
	}

	auto out = std::string();
	out.reserve(normalized.size());
	auto pos = size_t(0);
	auto codePoints = size_t(0);
	while (pos < normalized.size()) {
		if (codePoints == maxCodePoints) {
			out += "...";
			return out;
		}
		const auto validLen = ValidUtf8SeqLen(normalized, pos);
		if (validLen > 0) {
			out.append(normalized, pos, validLen);
			pos += validLen;
		} else {
			out += kUtf8Replacement;
			++pos;
		}
		++codePoints;
	}
	return out;
}

std::optional<std::string> buildDeletedAlertMessage(
		const DeletedAlertInput &input,
		DeletedAlertLimiter &limiter) {
	if (!input.notifyEnabled
		|| !input.saveDeletedEnabled
		|| input.isOutgoing
		|| input.isAlreadyDeleted
		|| input.isService) {
		return std::nullopt;
	}
	if (!limiter.shouldEmit(input.dialogId, input.nowMs)) {
		return std::nullopt;
	}

	const auto suppressed = limiter.takeSuppressedCount(input.dialogId);
	if (input.streamerMode) {
		auto msg = std::string("Deleted message saved");
		if (suppressed > 0) {
			msg += " (+" + std::to_string(suppressed) + " more)";
		}
		return msg;
	}

	const auto chat = truncateUtf8(input.chatTitle, kMaxNameCodePoints);
	const auto sender = truncateUtf8(input.senderName, kMaxNameCodePoints);
	const auto header = (!sender.empty() && !chat.empty() && sender != chat)
		? (sender + " in " + chat)
		: (!sender.empty() ? sender : (!chat.empty() ? chat : std::string("Chat")));

	const auto preview = truncateUtf8(input.messageText, kMaxPreviewCodePoints);
	auto body = std::string();
	if (!preview.empty()) {
		body = preview;
	} else if (input.hasMedia) {
		body = "[Media]";
	}

	auto result = "Deleted (" + header + ")";
	if (!body.empty()) {
		result += ": " + body;
	}
	if (suppressed > 0) {
		result += " (+" + std::to_string(suppressed) + " more)";
	}
	return result;
}

DeletedAlertLimiter &globalLimiter() {
	static auto instance = DeletedAlertLimiter();
	return instance;
}

} // namespace AyuFeatures::DeletedAlert
