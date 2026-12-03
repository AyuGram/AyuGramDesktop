/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

namespace Api {

struct SendActionControls {
	bool forwardDraft = true;
	bool specialText = true;
	bool updateComposer = true;
	bool requireSendableText = false;

	friend inline bool operator==(
		const SendActionControls &,
		const SendActionControls &) = default;
};

[[nodiscard]] inline bool HasSendableText(const QString &text) {
	for (const auto ch : text) {
		if (!ch.isSpace() && ch.category() != QChar::Other_Format) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] inline bool RejectEmptyNormalizedText(
		const SendActionControls &controls,
		const QString &normalizedText,
		const QString &webPageUrl) {
	return controls.requireSendableText
		&& !HasSendableText(normalizedText)
		&& webPageUrl.isEmpty();
}

[[nodiscard]] constexpr SendActionControls InteractiveSendControls() {
	return {};
}

[[nodiscard]] constexpr SendActionControls AssistantLiteralSendControls() {
	return {
		.forwardDraft = false,
		.specialText = false,
		.updateComposer = false,
		.requireSendableText = true,
	};
}

} // namespace Api
