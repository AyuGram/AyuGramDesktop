// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/assistant/assistant_types.h"

namespace Ayu::Assistant {

[[nodiscard]] bool GrantsAllow(
	const Grants &grants,
	Operation operation);
[[nodiscard]] QString NormalizeChatTarget(const QString &target);
[[nodiscard]] QString ExtractChatTarget(const QString &prompt);
[[nodiscard]] QString ExtractWriteTarget(const QString &prompt);
[[nodiscard]] QString ExtractExplicitDraftText(const QString &prompt);
[[nodiscard]] std::optional<MessageSnapshot> SanitizeMessage(
	const MessageSnapshot &message);
[[nodiscard]] std::vector<MessageSnapshot> SanitizeMessages(
	const std::vector<MessageSnapshot> &messages,
	quint64 accountId,
	qint64 peerId);
[[nodiscard]] bool ContentAllowed(const QString &content);
[[nodiscard]] bool AssistantDraftWriteAllowed(DraftOccupancy occupancy);
[[nodiscard]] bool ProposalMatchesEnvironment(
	const ActionProposal &proposal,
	const Environment &environment,
	const Grants &grants);
[[nodiscard]] QString DescribeOperation(
	Operation operation,
	const QString &target,
	const QString &content);
[[nodiscard]] bool AssistantBotPeerEligible(
	bool user,
	bool bot,
	bool inaccessible,
	bool notifications,
	bool service,
	bool verifyCodes,
	bool replies);

} // namespace Ayu::Assistant
