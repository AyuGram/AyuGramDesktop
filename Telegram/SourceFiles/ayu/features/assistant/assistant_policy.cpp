// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/assistant/assistant_policy.h"

#include <QtCore/QRegularExpression>

namespace Ayu::Assistant {
namespace {

constexpr auto kMaxContentLength = 4096;

[[nodiscard]] bool ContainsLoginCode(const QString &text) {
	auto digits = 0;
	for (const auto character : text) {
		if (character.isDigit()) {
			++digits;
		} else {
			if (digits >= 5 && digits <= 8) {
				return true;
			}
			digits = 0;
		}
	}
	return digits >= 5 && digits <= 8;
}

[[nodiscard]] bool ContainsUnsafeLink(const QString &text) {
	static const auto expression = QRegularExpression(
		uR"(\b(?:javascript|data|file|vbscript)\s*:)"_q,
		QRegularExpression::CaseInsensitiveOption);
	return expression.match(text).hasMatch();
}

[[nodiscard]] qsizetype DraftDelimiter(const QString &prompt) {
	static const auto delimiter = QRegularExpression(uR"(:(?!//))"_q);
	return prompt.indexOf(delimiter);
}

} // namespace

bool GrantsAllow(const Grants &grants, Operation operation) {
	switch (operation) {
	case Operation::SearchChats:
		return grants.searchChats;
	case Operation::SearchMessages:
	case Operation::ReadMessages:
		return grants.readMessages;
	case Operation::DraftMessage:
		return grants.drafts;
	case Operation::SendMessage:
		return grants.sendMessages;
	}
	return false;
}

QString NormalizeChatTarget(const QString &target) {
	auto result = target.trimmed().toLower();
	static const auto prefix = QRegularExpression(
		uR"(^(?:https?://)?(?:www\.)?(?:t\.me|telegram\.me)/)"_q);
	result.remove(prefix);
	if (result.startsWith(u'@')) {
		result.remove(0, 1);
	}
	return result;
}

QString ExtractChatTarget(const QString &prompt) {
	static const auto expressions = std::array{
		QRegularExpression(
			uR"((?:^|\s)(?:to|with|chat|from)\s+(@?[\w.\-]+|https?://\S+))"_q,
			QRegularExpression::CaseInsensitiveOption),
		QRegularExpression(
			uR"((?:find|search|open)\s+(?:chat\s+)?((?:@)?[\w.\-]+))"_q,
			QRegularExpression::CaseInsensitiveOption),
	};
	for (const auto &expression : expressions) {
		const auto match = expression.match(prompt);
		if (match.hasMatch()) {
			auto result = match.captured(1);
			const auto colon = result.indexOf(u':');
			if (colon >= 0) {
				result = result.left(colon);
			}
			return result.trimmed();
		}
	}
	return {};
}

QString ExtractWriteTarget(const QString &prompt) {
	static const auto recipient = QRegularExpression(
		uR"((?:^|\s)(?:to|with|chat|from)\s+(.+)$)"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto header = prompt.left(DraftDelimiter(prompt)).trimmed();
	const auto match = recipient.match(header);
	return match.hasMatch() ? match.captured(1).trimmed() : QString();
}

QString ExtractExplicitDraftText(const QString &prompt) {
	const auto colon = DraftDelimiter(prompt);
	if (colon < 0) {
		return {};
	}
	return prompt.mid(colon + 1).trimmed();
}

std::optional<MessageSnapshot> SanitizeMessage(
		const MessageSnapshot &message) {
	if (message.service
		|| message.forwarded
		|| message.quoted
		|| message.text.trimmed().isEmpty()
		|| ContainsLoginCode(message.text)) {
		return std::nullopt;
	}
	auto result = message;
	result.text = result.text.trimmed();
	if (result.text.size() > kMaxContentLength) {
		result.text = result.text.left(kMaxContentLength);
	}
	return result;
}

std::vector<MessageSnapshot> SanitizeMessages(
		const std::vector<MessageSnapshot> &messages,
		quint64 accountId,
		qint64 peerId) {
	auto result = std::vector<MessageSnapshot>();
	for (const auto &message : messages) {
		if (message.accountId != accountId || message.peerId != peerId) {
			continue;
		}
		if (const auto sanitized = SanitizeMessage(message)) {
			result.push_back(*sanitized);
		}
	}
	return result;
}

bool ContentAllowed(const QString &content) {
	if (content.trimmed().isEmpty()
		|| content.size() > kMaxContentLength
		|| ContainsUnsafeLink(content)) {
		return false;
	}
	for (const auto character : content) {
		if (character.isNull()
			|| (character.category() == QChar::Other_Control
				&& character != u'\n'
				&& character != u'\t')) {
			return false;
		}
	}
	return true;
}

bool ProposalMatchesEnvironment(
		const ActionProposal &proposal,
		const Environment &environment,
		const Grants &grants) {
	return proposal.accountId == environment.accountId()
		&& proposal.generation == environment.generation()
		&& proposal.grantsRevision == grants.revision
		&& environment.connectionState() == ConnectionState::Connected
		&& GrantsAllow(grants, proposal.operation)
		&& ContentAllowed(proposal.content);
}

bool AssistantDraftWriteAllowed(DraftOccupancy occupancy) {
	return !occupancy.text
		&& !occupancy.richMessage
		&& !occupancy.reply
		&& !occupancy.suggest
		&& !occupancy.webpage
		&& !occupancy.files
		&& !occupancy.edit;
}

bool AssistantBotPeerEligible(
		bool user,
		bool bot,
		bool inaccessible,
		bool notifications,
		bool service,
		bool verifyCodes,
		bool replies) {
	return user
		&& bot
		&& !inaccessible
		&& !notifications
		&& !service
		&& !verifyCodes
		&& !replies;
}

QString DescribeOperation(
		Operation operation,
		const QString &target,
		const QString &content) {
	const auto verb = (operation == Operation::SendMessage)
		? u"Send message"_q
		: u"Place draft"_q;
	return target.isEmpty()
		? verb + u": “"_q + content + u"”"_q
		: verb + u" to "_q + target + u": “"_q + content + u"”"_q;
}

} // namespace Ayu::Assistant
