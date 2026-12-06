// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/deleted_alert/deleted_alert.h"

#include <algorithm>

namespace AyuFeatures::DeletedAlert {
namespace {

constexpr auto kMaxPreviewCodePoints = size_t(80);
constexpr auto kMaxNameCodePoints = size_t(40);
constexpr auto kMaxTrackedDialogs = size_t(256);

[[nodiscard]] std::string CollapseWhitespace(const std::string &text) {
	auto out = std::string();
	out.reserve(text.size());
	auto inSpace = true;
	for (const auto ch : text) {
		const auto isWs = (ch == ' ') || (ch == '\t')
			|| (ch == '\n') || (ch == '\r') || (ch == '\v') || (ch == '\f');
		if (isWs) {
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

[[nodiscard]] size_t Utf8SeqLen(unsigned char lead) {
	if ((lead & 0x80) == 0x00) return 1;
	if ((lead & 0xE0) == 0xC0) return 2;
	if ((lead & 0xF0) == 0xE0) return 3;
	if ((lead & 0xF8) == 0xF0) return 4;
	return 1;
}

} // namespace

DeletedAlertLimiter::DeletedAlertLimiter(int64_t cooldownMs)
: _cooldownMs(std::max<int64_t>(0, cooldownMs)) {
}

bool DeletedAlertLimiter::shouldEmit(int64_t dialogId, int64_t nowMs) {
	if (_entries.size() >= kMaxTrackedDialogs && !_entries.contains(dialogId)) {
		_entries.clear();
	}
	auto &entry = _entries[dialogId];
	if (entry.hasEmitted
		&& _cooldownMs > 0
		&& nowMs >= entry.lastEmitMs
		&& (nowMs - entry.lastEmitMs) < _cooldownMs) {
		++entry.suppressed;
		return false;
	}
	entry.lastEmitMs = nowMs;
	entry.hasEmitted = true;
	return true;
}

int DeletedAlertLimiter::takeSuppressedCount(int64_t dialogId) {
	const auto it = _entries.find(dialogId);
	if (it == _entries.end()) {
		return 0;
	}
	const auto count = it->second.suppressed;
	it->second.suppressed = 0;
	return count;
}

void DeletedAlertLimiter::reset() {
	_entries.clear();
}

std::string truncateUtf8(const std::string &text, size_t maxCodePoints) {
	const auto normalized = CollapseWhitespace(text);
	if (normalized.empty() || maxCodePoints == 0) {
		return {};
	}

	auto pos = size_t(0);
	auto codePoints = size_t(0);
	auto cutPos = size_t(0);
	while (pos < normalized.size()) {
		const auto step = std::min(
			Utf8SeqLen(static_cast<unsigned char>(normalized[pos])),
			normalized.size() - pos);
		if (codePoints == maxCodePoints) {
			return normalized.substr(0, cutPos) + "...";
		}
		pos += step;
		++codePoints;
		cutPos = pos;
	}
	return normalized;
}

std::optional<std::string> buildDeletedAlertMessage(
		const DeletedAlertInput &input,
		DeletedAlertLimiter &limiter) {
	if (!input.notifyEnabled
		|| !input.saveDeletedEnabled
		|| input.isOutgoing
		|| input.isAlreadyDeleted) {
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
