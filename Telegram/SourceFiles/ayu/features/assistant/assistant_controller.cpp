// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/assistant/assistant_controller.h"

#include "ayu/features/assistant/assistant_policy.h"

#include <algorithm>

#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>

namespace Ayu::Assistant {
namespace {

constexpr auto kMessagesLimit = 8;
constexpr auto kChatSearchLimit = 20;

[[nodiscard]] QString CommandVerb(const QString &prompt) {
	static const auto expression = QRegularExpression(
		uR"(^[\s\"'“”‘’]*([\p{L}]+))"_q);
	const auto match = expression.match(prompt);
	return match.hasMatch() ? match.captured(1).toLower() : QString();
}

[[nodiscard]] bool WritePrompt(const QString &prompt) {
	const auto verb = CommandVerb(prompt);
	return verb == u"draft"_q
		|| verb == u"reply"_q
		|| verb == u"send"_q;
}

[[nodiscard]] bool MessageSearchPrompt(const QString &prompt) {
	const auto lowered = prompt.toLower();
	return lowered.contains(u"message"_q)
		&& lowered.contains(u"search"_q);
}

[[nodiscard]] Operation RequestedWriteOperation(const QString &prompt) {
	return CommandVerb(prompt) == u"send"_q
		? Operation::SendMessage
		: Operation::DraftMessage;
}

[[nodiscard]] bool SearchPrompt(const QString &prompt) {
	const auto lowered = prompt.toLower();
	return lowered.contains(u"find"_q)
		|| lowered.contains(u"search"_q)
		|| lowered.contains(u"open chat"_q);
}

[[nodiscard]] QString SearchQuery(const QString &prompt) {
	if (const auto target = ExtractChatTarget(prompt); !target.isEmpty()) {
		return target;
	}
	auto result = prompt.trimmed();
	for (const auto word : { u"find"_q, u"search"_q, u"chat"_q }) {
		if (result.startsWith(word, Qt::CaseInsensitive)) {
			result = result.mid(word.size()).trimmed();
		}
	}
	return result;
}

struct MessageSearchRequest {
	QString scope;
	QString query;
	bool scoped = false;
	bool malformed = false;
};

[[nodiscard]] MessageSearchRequest ParseMessageSearchRequest(
		const QString &prompt) {
	static const auto expression = QRegularExpression(
		uR"(^[\s\"'“”‘’]*(?:please\s+)?(?:search\s+(?:the\s+)?messages|message\s+search)\b\s*(.*)$)"_q,
		QRegularExpression::CaseInsensitiveOption);
	auto result = MessageSearchRequest();
	result.malformed = true;
	const auto match = expression.match(prompt);
	if (!match.hasMatch()) {
		return result;
	}
	const auto rest = match.captured(1).trimmed();
	if (rest.isEmpty()) {
		return result;
	}
	static const auto contentSeparator = QRegularExpression(
		uR"(\s+(?:about|containing|matching)\s+)"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto lowered = rest.toLower();
	for (const auto prefix : { u"from "_q, u"in "_q }) {
		if (!lowered.startsWith(prefix)) {
			continue;
		}
		result.scoped = true;
		auto scoped = rest.mid(prefix.size()).trimmed();
		const auto contentMatch = contentSeparator.match(scoped);
		if (contentMatch.hasMatch()) {
			result.scope = scoped.left(contentMatch.capturedStart()).trimmed();
			result.query = scoped.mid(contentMatch.capturedEnd()).trimmed();
			result.malformed = result.scope.isEmpty() || result.query.isEmpty();
		} else {
			result.scope = scoped;
			result.malformed = result.scope.isEmpty();
		}
		return result;
	}
	if (lowered == u"from"_q || lowered == u"in"_q) {
		return result;
	}
	static const auto leadingContent = QRegularExpression(
		uR"(^(?:about|containing|matching)(?:\s+(.+))?$)"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto leadingMatch = leadingContent.match(rest);
	if (leadingMatch.hasMatch()) {
		result.query = leadingMatch.captured(1).trimmed();
		if (result.query.isEmpty()) {
			return result;
		}
	} else {
		result.query = rest;
	}
	result.malformed = false;
	return result;
}

struct ChatTargetMatch {
	int index = -1;
	bool malformed = false;
	bool ambiguous = false;
};

[[nodiscard]] bool ExplicitUsernameTarget(const QString &target) {
	const auto trimmed = target.trimmed();
	if (trimmed.startsWith(u'@')) {
		return true;
	}
	static const auto link = QRegularExpression(
		uR"(^(?:https?://)?(?:www\.)?(?:t\.me|telegram\.me)/)"_q,
		QRegularExpression::CaseInsensitiveOption);
	return link.match(trimmed).hasMatch();
}

[[nodiscard]] ChatTargetMatch MatchChatTarget(
		const std::vector<ChatSummary> &chats,
		const QString &target,
		quint64 accountId) {
	const auto normalized = NormalizeChatTarget(target);
	if (normalized.isEmpty()) {
		return { .malformed = true };
	}
	const auto usernameTarget = ExplicitUsernameTarget(target);
	auto exact = std::vector<int>();
	auto partial = std::vector<int>();
	for (auto i = 0; i < int(chats.size()); ++i) {
		const auto &chat = chats[i];
		if (chat.accountId != accountId) {
			continue;
		}
		const auto username = NormalizeChatTarget(chat.username);
		const auto title = chat.title.trimmed().toLower();
		if (usernameTarget) {
			if (!username.isEmpty() && username == normalized) {
				exact.push_back(i);
			}
			continue;
		}
		if (username == normalized || title == normalized) {
			exact.push_back(i);
		} else if (username.contains(normalized) || title.contains(normalized)) {
			partial.push_back(i);
		}
	}
	const auto &matches = (!usernameTarget && exact.empty()) ? partial : exact;
	if (matches.size() == 1) {
		return { .index = matches.front() };
	}
	if (matches.size() > 1) {
		return { .ambiguous = true };
	}
	return {};
}

[[nodiscard]] QString ChatReviewIdentity(const ChatSummary &chat) {
	auto result = chat.title.trimmed();
	if (result.isEmpty()) {
		result = chat.username.isEmpty()
			? u"Selected chat"_q
			: u"@"_q + chat.username;
	}
	auto details = QStringList();
	if (!chat.username.isEmpty()) {
		details.push_back(u"@"_q + chat.username);
	}
	details.push_back(u"ID "_q + QString::number(chat.peerId));
	return result + u" ("_q + details.join(u", "_q) + u")"_q;
}

[[nodiscard]] QString InvalidCompletionReason(
		ConnectionState state,
		bool generationChanged,
		bool grantsChanged) {
	if (generationChanged || state == ConnectionState::LoggedOut) {
		return u"The account changed before the assistant finished. The stale result was discarded."_q;
	}
	if (grantsChanged) {
		return u"Assistant permissions changed before the result finished. The stale result was discarded."_q;
	}
	return u"The assistant connection is unavailable. The unfinished result was discarded."_q;
}

} // namespace

Controller::Controller(
	std::shared_ptr<Environment> environment,
	std::shared_ptr<Provider> provider,
	Grants grants)
: _environment(std::move(environment))
, _provider(std::move(provider))
, _grants(grants) {
}

Controller::~Controller() {
	*_active = false;
	if (_provider) {
		_provider->cancel();
	}
}

const std::vector<ConversationEntry> &Controller::entries() const {
	return _entries;
}

std::vector<ActionProposal> Controller::pendingProposals() const {
	auto result = std::vector<ActionProposal>();
	for (const auto &proposal : _proposals) {
		if (proposal.state == ActionState::Pending) {
			result.push_back(proposal);
		}
	}
	return result;
}

const Grants &Controller::grants() const {
	return _grants;
}

void Controller::setGrants(Grants grants) {
	const auto changed = grants.revision != _grants.revision
		|| grants.searchChats != _grants.searchChats
		|| grants.readMessages != _grants.readMessages
		|| grants.drafts != _grants.drafts
		|| grants.sendMessages != _grants.sendMessages;
	_grants = grants;
	if (changed) {
		cancelPending(u"Assistant permissions changed."_q);
	}
	notifyChanged();
}


void Controller::setProvider(std::shared_ptr<Provider> provider) {
	++_providerRevision;
	if (_provider) {
		_provider->cancel();
	}
	_provider = std::move(provider);
	cancelPending(u"Assistant provider changed. Pending work was cancelled."_q);
	notifyChanged();
}

void Controller::restoreEntries(std::vector<ConversationEntry> entries) {
	_entries.clear();
	_proposals.clear();
	for (auto &entry : entries) {
		entry.proposal = std::nullopt;
		entry.id = _nextEntryId++;
		if (entry.status == EntryStatus::Pending) {
			entry.status = EntryStatus::Cancelled;
			entry.text = u"Assistant work was interrupted before completion."_q;
		}
		_entries.push_back(std::move(entry));
	}
	notifyChanged();
}

void Controller::submitPrompt(const QString &prompt, InputSource source) {
	const auto normalized = prompt.trimmed();
	if (normalized.isEmpty()) {
		return;
	}
	append(EntryKind::User, EntryStatus::Complete, normalized);
	auto error = QString();
	if (!connected(&error)) {
		append(EntryKind::Error, EntryStatus::Failed, error);
		notifyChanged();
		return;
	}
	if (WritePrompt(normalized)) {
		write(normalized);
	} else if (MessageSearchPrompt(normalized)) {
		search(normalized, true);
	} else if (SearchPrompt(normalized)) {
		search(normalized, false);
	} else {
		answer(normalized);
	}
	notifyChanged();
}

bool Controller::approve(quint64 proposalId, QString *error) {
	const auto i = std::find_if(
		_proposals.begin(),
		_proposals.end(),
		[=](const ActionProposal &proposal) {
			return proposal.id == proposalId;
		});
	if (i == _proposals.end() || i->state != ActionState::Pending) {
		if (error) {
			*error = u"This action is no longer pending."_q;
		}
		return false;
	}
	if (!ProposalMatchesEnvironment(*i, *_environment, _grants)) {
		i->state = ActionState::Cancelled;
		updateProposal(*i);
		if (error) {
			*error = u"This approval is stale or its permission was revoked."_q;
		}
		notifyChanged();
		return false;
	}
	const auto targetCheck = _environment->validatePeer(
		i->peerId,
		i->operation);
	if (!targetCheck) {
		i->state = ActionState::Cancelled;
		updateProposal(*i);
		if (error) {
			*error = targetCheck.error;
		}
		notifyChanged();
		return false;
	}
	const auto result = (i->operation == Operation::SendMessage)
		? _environment->sendMessage(i->peerId, i->content)
		: _environment->writeDraft(i->peerId, i->content);
	if (!result) {
		i->state = ActionState::Failed;
		updateProposal(*i);
		if (error) {
			*error = result.error;
		}
		notifyChanged();
		return false;
	}
	const auto queued = result.queued && i->operation == Operation::SendMessage;
	i->state = queued ? ActionState::Approved : ActionState::Completed;
	updateProposal(*i);
	append(
		EntryKind::Assistant,
		EntryStatus::Complete,
		queued
			? u"Message queued after your approval. Server acceptance is not confirmed yet."_q
			: (i->operation == Operation::SendMessage)
			? u"Message send completed after your approval."_q
			: u"Draft placed after your approval."_q);
	notifyChanged();
	return true;
}

bool Controller::reject(quint64 proposalId) {
	const auto i = std::find_if(
		_proposals.begin(),
		_proposals.end(),
		[=](const ActionProposal &proposal) {
			return proposal.id == proposalId;
		});
	if (i == _proposals.end() || i->state != ActionState::Pending) {
		return false;
	}
	i->state = ActionState::Rejected;
	updateProposal(*i);
	append(
		EntryKind::Assistant,
		EntryStatus::Complete,
		u"Action rejected. Nothing was sent."_q);
	notifyChanged();
	return true;
}

void Controller::cancelPending(const QString &reason) {
	if (_provider) {
		_provider->cancel();
	}
	for (auto &proposal : _proposals) {
		if (proposal.state == ActionState::Pending) {
			proposal.state = ActionState::Cancelled;
			updateProposal(proposal);
		}
	}
	for (auto &entry : _entries) {
		if (entry.status == EntryStatus::Pending) {
			entry.status = EntryStatus::Cancelled;
			entry.text = reason;
		}
	}
}

std::shared_ptr<bool> Controller::addOnChanged(
		std::function<void()> callback) {
	auto token = std::make_shared<bool>(true);
	_onChanged.push_back({ token, std::move(callback) });
	return token;
}

ConversationEntry &Controller::append(
		EntryKind kind,
		EntryStatus status,
		const QString &text) {
	_entries.push_back({
		.id = _nextEntryId++,
		.kind = kind,
		.status = status,
		.text = text,
	});
	return _entries.back();
}

ConversationEntry *Controller::findEntry(quint64 id) {
	for (auto &entry : _entries) {
		if (entry.id == id) {
			return &entry;
		}
	}
	return nullptr;
}

bool Controller::connected(QString *error) const {
	const auto state = _environment->connectionState();
	if (state == ConnectionState::Connected) {
		return true;
	}
	if (error) {
		*error = state == ConnectionState::LoggedOut
			? u"The account was logged out. Pending assistant work was cancelled."_q
			: u"The assistant connection is unavailable. Try again after reconnecting."_q;
	}
	return false;
}

void Controller::finishTextEntry(
		quint64 entryId,
		const ModelOutput &output) {
	const auto entry = findEntry(entryId);
	if (!entry) {
		return;
	}
	entry->kind = output.error.isEmpty() ? EntryKind::Assistant : EntryKind::Error;
	entry->status = output.error.isEmpty()
		? EntryStatus::Complete
		: EntryStatus::Failed;
	entry->text = output.error.isEmpty() ? output.text : output.error;
	entry->source = output.error.isEmpty() ? output.source : QString();
}

void Controller::finishInvalidEntry(quint64 entryId, const QString &error) {
	const auto entry = findEntry(entryId);
	if (!entry) {
		return;
	}
	entry->status = EntryStatus::Cancelled;
	entry->text = error;
}

void Controller::completeProvider(
		ModelInput input,
		quint64 entryId,
		quint64 generation,
		quint64 grantsRevision,
		std::function<void(const ModelOutput &output)> finish) {
	const auto weakActive = std::weak_ptr<bool>(_active);
	const auto providerRevision = _providerRevision;
	_provider->complete(std::move(input), [=, this](ModelOutput output) mutable {
		const auto active = weakActive.lock();
		if (!active || !*active) {
			return;
		}
		const auto generationChanged = generation != _environment->generation();
		const auto grantsChanged = grantsRevision != _grants.revision;
		const auto providerChanged = providerRevision != _providerRevision;
		auto connectionError = QString();
		const auto usable = !generationChanged
			&& !grantsChanged
			&& !providerChanged
			&& connected(&connectionError);
		if (!usable) {
			finishInvalidEntry(
				entryId,
				connectionError.isEmpty()
					? InvalidCompletionReason(
						_environment->connectionState(),
						generationChanged || providerChanged,
						grantsChanged)
					: connectionError);
		} else {
			finish(output);
		}
		notifyChanged();
	});
}

quint64 Controller::beginPendingEntry() {
	return append(
		EntryKind::Assistant,
		EntryStatus::Pending,
		u"Assistant is working…"_q).id;
}

void Controller::updateProposal(const ActionProposal &proposal) {
	for (auto &entry : _entries) {
		if (entry.proposal && entry.proposal->id == proposal.id) {
			entry.proposal = proposal;
			entry.status = proposal.state == ActionState::Failed
				? EntryStatus::Failed
				: proposal.state == ActionState::Cancelled
				? EntryStatus::Cancelled
				: EntryStatus::Complete;
		}
	}
}

void Controller::search(const QString &prompt, bool messages) {
	const auto operation = messages
		? Operation::SearchMessages
		: Operation::SearchChats;
	if (!GrantsAllow(_grants, operation)) {
		append(
			EntryKind::Error,
			EntryStatus::Failed,
			u"You have not granted permission for this assistant search."_q);
		return;
	}
	const auto messageRequest = messages
		? ParseMessageSearchRequest(prompt)
		: MessageSearchRequest();
	const auto target = messageRequest.scope;
	const auto query = messages
		? messageRequest.query
		: SearchQuery(prompt);
	if (messages) {
		if (messageRequest.malformed) {
			append(
				EntryKind::Error,
				EntryStatus::Failed,
				u"The requested chat scope is empty, so I did not search other chats."_q);
			return;
		}
		auto values = std::vector<MessageSnapshot>();
		auto scopedChat = std::optional<ChatSummary>();
		if (messageRequest.scoped) {
			if (!GrantsAllow(_grants, Operation::SearchChats)) {
				append(
					EntryKind::Error,
					EntryStatus::Failed,
					u"You have not granted permission to resolve the requested chat."_q);
				return;
			}
			auto chatsResult = _environment->searchChats(target);
			if (!chatsResult) {
				append(EntryKind::Error, EntryStatus::Failed, chatsResult.error);
				return;
			}
			const auto match = MatchChatTarget(
				chatsResult.values,
				target,
				_environment->accountId());
			if (match.malformed) {
				append(
					EntryKind::Error,
					EntryStatus::Failed,
					u"The requested chat scope is not a valid nonempty chat or username, so I did not search other chats."_q);
				return;
			}
			if (match.ambiguous) {
				append(
					EntryKind::Error,
					EntryStatus::Failed,
					u"The requested chat is ambiguous, so I did not search other chats."_q);
				return;
			}
			if (match.index < 0) {
				append(
					EntryKind::Error,
					EntryStatus::Failed,
					u"I could not find the requested chat, so I did not search other chats."_q);
				return;
			}
			scopedChat = chatsResult.values[match.index];
			auto messagesResult = _environment->readMessages(
				scopedChat->peerId,
				kMessagesLimit);
			if (!messagesResult) {
				append(EntryKind::Error, EntryStatus::Failed, messagesResult.error);
				return;
			}
			for (const auto &message : messagesResult.values) {
				if (query.isEmpty()
					|| message.text.contains(query, Qt::CaseInsensitive)) {
					values.push_back(message);
				}
			}
		} else {
			auto result = _environment->searchMessages(query, kMessagesLimit);
			if (!result) {
				append(EntryKind::Error, EntryStatus::Failed, result.error);
				return;
			}
			values = std::move(result.values);
		}
		auto sanitized = std::vector<MessageSnapshot>();
		for (const auto &message : values) {
			if (message.accountId != _environment->accountId()) {
				continue;
			}
			if (scopedChat && message.peerId != scopedChat->peerId) {
				continue;
			}
			if (const auto safe = SanitizeMessage(message)) {
				sanitized.push_back(*safe);
			}
		}
		const auto entryId = beginPendingEntry();
		completeProvider({
			.prompt = prompt,
			.target = target.isEmpty() ? query : target,
			.chats = scopedChat ? std::vector{ *scopedChat } : std::vector<ChatSummary>(),
			.messages = sanitized,
		}, entryId, _environment->generation(), _grants.revision,
			[=, this](const ModelOutput &output) {
				finishTextEntry(entryId, output);
				if (!sanitized.empty()) {
					const auto peerId = sanitized.front().peerId;
					const auto samePeer = std::all_of(
						sanitized.begin(),
						sanitized.end(),
						[=](const MessageSnapshot &message) {
							return message.peerId == peerId;
						});
					if (samePeer) {
						if (const auto entry = findEntry(entryId)) {
							entry->sourcePeerId = peerId;
							entry->sourceMessageId = sanitized.front().messageId;
						}
					}
				}
			});
		return;
	}
	auto result = _environment->searchChats(query, kChatSearchLimit);
	if (!result) {
		append(EntryKind::Error, EntryStatus::Failed, result.error);
		return;
	}
	auto chats = std::vector<ChatSummary>();
	for (const auto &chat : result.values) {
		if (chat.accountId == _environment->accountId()) {
			chats.push_back(chat);
		}
	}
	const auto entryId = beginPendingEntry();
	completeProvider({
		.prompt = prompt,
		.target = query,
		.chats = chats,
	}, entryId, _environment->generation(), _grants.revision,
		[=, this](const ModelOutput &output) {
			finishTextEntry(entryId, output);
			if (chats.size() == 1) {
				if (const auto entry = findEntry(entryId)) {
					entry->sourcePeerId = chats.front().peerId;
				}
			}
		});
}

void Controller::write(const QString &prompt) {
	const auto target = ExtractWriteTarget(prompt);
	if (target.isEmpty()) {
		append(
			EntryKind::Error,
			EntryStatus::Failed,
			u"Name the chat or @username for the draft."_q);
		return;
	}
	const auto requestedOperation = RequestedWriteOperation(prompt);
	if (!GrantsAllow(_grants, Operation::SearchChats)
		|| !GrantsAllow(_grants, Operation::ReadMessages)
		|| !GrantsAllow(_grants, requestedOperation)) {
		append(
			EntryKind::Error,
			EntryStatus::Failed,
			u"You have not granted permission for the requested assistant action."_q);
		return;
	}
	auto chatsResult = _environment->searchChats(target);
	if (!chatsResult) {
		append(EntryKind::Error, EntryStatus::Failed, chatsResult.error);
		return;
	}
	const auto match = MatchChatTarget(
		chatsResult.values,
		target,
		_environment->accountId());
	if (match.malformed) {
		append(
			EntryKind::Error,
			EntryStatus::Failed,
			u"Name a nonempty chat or @username for the draft."_q);
		return;
	}
	if (match.ambiguous) {
		append(
			EntryKind::Error,
			EntryStatus::Failed,
			u"The requested chat is ambiguous, so I did not prepare a draft."_q);
		return;
	}
	if (match.index < 0) {
		append(
			EntryKind::Error,
			EntryStatus::Failed,
			u"I could not find a permitted chat named “"_q + target + u"”."_q);
		return;
	}
	const auto chat = chatsResult.values[match.index];
	auto messagesResult = _environment->readMessages(
		chat.peerId,
		kMessagesLimit);
	if (!messagesResult) {
		append(EntryKind::Error, EntryStatus::Failed, messagesResult.error);
		return;
	}
	const auto messages = SanitizeMessages(
		messagesResult.values,
		_environment->accountId(),
		chat.peerId);
	const auto entryId = beginPendingEntry();
	completeProvider({
		.prompt = prompt,
		.target = target,
		.chats = { chat },
		.messages = messages,
		.writing = true,
	}, entryId, _environment->generation(), _grants.revision,
		[=, this](const ModelOutput &output) {
			if (!output.error.isEmpty()) {
				finishTextEntry(entryId, output);
				return;
			}
			if (!ContentAllowed(output.draft)) {
				finishTextEntry(entryId, {
					.error = u"The proposed text is empty or unsafe."_q,
				});
				return;
			}
			finishTextEntry(entryId, output);
			if (const auto entry = findEntry(entryId)) {
				entry->sourcePeerId = chat.peerId;
			}
			const auto proposal = ActionProposal{
				.id = _nextProposalId++,
				.accountId = _environment->accountId(),
				.peerId = chat.peerId,
				.operation = requestedOperation,
				.content = output.draft,
				.displayText = DescribeOperation(
					requestedOperation,
					ChatReviewIdentity(chat),
					output.draft),
				.generation = _environment->generation(),
				.grantsRevision = _grants.revision,
			};
			_proposals.push_back(proposal);
			auto &entry = append(
				EntryKind::Action,
				EntryStatus::Pending,
				proposal.displayText);
			entry.proposal = proposal;
		});
}

void Controller::answer(const QString &prompt) {
	const auto entryId = beginPendingEntry();
	completeProvider({ .prompt = prompt },
		entryId,
		_environment->generation(),
		_grants.revision,
		[=, this](const ModelOutput &output) {
			finishTextEntry(entryId, output);
		});
}

void Controller::notifyChanged() {
	for (auto i = _onChanged.begin(); i != _onChanged.end();) {
		if (i->first.expired()) {
			i = _onChanged.erase(i);
			continue;
		}
		i->second();
		++i;
	}
}

} // namespace Ayu::Assistant
