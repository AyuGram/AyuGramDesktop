// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "tests/test_named_checks.hpp"

#include "ayu/features/assistant/assistant_policy.h"
#include "api/api_send_control.h"

using namespace Ayu::Assistant;

namespace {

[[nodiscard]] QString EmptyDraftMayBeWritten() {
	return AssistantDraftWriteAllowed({})
		? QString()
		: u"empty draft state was refused"_q;
}

[[nodiscard]] QString MeaningfulDraftStatesArePreserved() {
	const auto states = std::vector<DraftOccupancy>{
		{ .text = true },
		{ .richMessage = true },
		{ .reply = true },
		{ .suggest = true },
		{ .webpage = true },
		{ .files = true },
		{ .edit = true },
	};
	for (const auto &state : states) {
		if (AssistantDraftWriteAllowed(state)) {
			return u"meaningful existing draft state was not preserved"_q;
		}
	}
	return {};
}

[[nodiscard]] QString BotEligibilityRequiresPrivateAccessibleBot() {
	if (!AssistantBotPeerEligible(true, true, false, false, false, false, false)) {
		return u"ordinary accessible bot was rejected"_q;
	}
	const auto invalid = std::vector<std::array<bool, 7>>{
		{ false, true, false, false, false, false, false },
		{ true, false, false, false, false, false, false },
		{ true, true, true, false, false, false, false },
		{ true, true, false, true, false, false, false },
		{ true, true, false, false, true, false, false },
		{ true, true, false, false, false, true, false },
		{ true, true, false, false, false, false, true },
	};
	for (const auto &flags : invalid) {
		if (AssistantBotPeerEligible(
			flags[0], flags[1], flags[2], flags[3], flags[4], flags[5], flags[6])) {
			return u"invalid or protected bot peer was accepted"_q;
		}
	}
	return {};
}

[[nodiscard]] QString UnicodeDigitCodeIsHidden() {
	const auto message = MessageSnapshot{
		.accountId = 11,
		.peerId = 101,
		.messageId = 1,
		.text = QString::fromUtf8("code ١٢٣٤٥"),
	};
	return SanitizeMessage(message)
		? u"unicode digit login-code-like text reached provider context"_q
		: QString();
}

[[nodiscard]] QString CrossAccountSnapshotIsFilteredBeforeUse() {
	const auto messages = std::vector<MessageSnapshot>{
		{
			.accountId = 22,
			.peerId = 101,
			.messageId = 1,
			.text = u"bob account text"_q,
		},
		{
			.accountId = 11,
			.peerId = 101,
			.messageId = 2,
			.text = u"alice account text"_q,
		},
	};
	const auto result = SanitizeMessages(messages, 11, 101);
	return result.size() == 1 && result.front().accountId == 11
		? QString()
		: u"cross-account message survived production policy filtering"_q;
}

[[nodiscard]] QString AssistantLiteralSendIsIsolatedFromComposeState() {
	const auto interactive = Api::InteractiveSendControls();
	const auto assistant = Api::AssistantLiteralSendControls();
	if (!interactive.forwardDraft
		|| !interactive.specialText
		|| !interactive.updateComposer
		|| interactive.requireSendableText) {
		return u"interactive send controls no longer preserve compose behavior"_q;
	}
	if (assistant.forwardDraft
		|| assistant.specialText
		|| assistant.updateComposer
		|| !assistant.requireSendableText) {
		return u"assistant literal send can flush drafts, reinterpret text, or consume compose state"_q;
	}
	if (!Api::HasSendableText(u"hello"_q)
		|| Api::HasSendableText(QString(1, QChar(0x200B)))
		|| Api::HasSendableText(u" \n\t"_q)) {
		return u"normalized sendability validation accepts invisible-only text"_q;
	}
	if (!Api::RejectEmptyNormalizedText(
		assistant,
		QString(1, QChar(0x200B)),
		QString())) {
		return u"assistant invisible-only text was not rejected"_q;
	}
	if (Api::RejectEmptyNormalizedText(
		interactive,
		QString(),
		QString())) {
		return u"ordinary empty forward or mark-read send was rejected"_q;
	}
	return {};
}

} // namespace

int main() {
	using Test::NamedChecks::Check;
	return Test::NamedChecks::Run({
		{ "empty draft may be written", &EmptyDraftMayBeWritten },
		{ "meaningful draft states are preserved", &MeaningfulDraftStatesArePreserved },
		{ "bot eligibility requires private accessible bot", &BotEligibilityRequiresPrivateAccessibleBot },
		{ "unicode digit code is hidden", &UnicodeDigitCodeIsHidden },
		{ "cross account snapshot is filtered before use", &CrossAccountSnapshotIsFilteredBeforeUse },
		{ "assistant literal send is isolated from compose state", &AssistantLiteralSendIsIsolatedFromComposeState },
	});
}
