// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace Ayu::Assistant {

enum class ConnectionState {
	Connected,
	Disconnected,
	LoggedOut,
};

enum class Operation {
	SearchChats,
	SearchMessages,
	ReadMessages,
	DraftMessage,
	SendMessage,
};

enum class ActionState {
	Pending,
	Approved,
	Rejected,
	Cancelled,
	Failed,
	Completed,
};

enum class EntryKind {
	User,
	Assistant,
	Action,
	Error,
};

enum class EntryStatus {
	Complete,
	Pending,
	Failed,
	Cancelled,
};

enum class InputSource {
	Text,
	VoiceTranscription,
};

enum class ProviderKind {
	Local,
	CustomEndpoint,
	Ollama,
	OpenAiCompatible,
};

struct Grants {
	bool searchChats = false;
	bool readMessages = false;
	bool drafts = false;
	bool sendMessages = false;
	quint64 revision = 0;
};

struct DraftOccupancy {
	bool text = false;
	bool richMessage = false;
	bool reply = false;
	bool suggest = false;
	bool webpage = false;
	bool files = false;
	bool edit = false;
};

struct OperationResult {
	bool ok = false;
	QString error;
	bool queued = false;

	[[nodiscard]] explicit operator bool() const {
		return ok;
	}
};

template <typename T>
struct DataResult {
	bool ok = false;
	QString error;
	T values;

	[[nodiscard]] explicit operator bool() const {
		return ok;
	}
};

struct ChatSummary {
	quint64 accountId = 0;
	uint64 peerId = 0;
	QString title;
	QString username;
	int unreadCount = 0;
};

struct MessageSnapshot {
	quint64 accountId = 0;
	uint64 peerId = 0;
	uint64 messageId = 0;
	QString text;
	bool outgoing = false;
	bool service = false;
	bool forwarded = false;
	bool quoted = false;
};

struct ActionProposal {
	quint64 id = 0;
	quint64 accountId = 0;
	uint64 peerId = 0;
	Operation operation = Operation::DraftMessage;
	QString content;
	QString displayText;
	quint64 generation = 0;
	quint64 grantsRevision = 0;
	ActionState state = ActionState::Pending;
};

struct ConversationEntry {
	quint64 id = 0;
	EntryKind kind = EntryKind::Assistant;
	EntryStatus status = EntryStatus::Complete;
	QString text;
	QString source;
	uint64 sourcePeerId = 0;
	uint64 sourceMessageId = 0;
	std::optional<ActionProposal> proposal;
};

class Environment {
public:
	virtual ~Environment() = default;

	[[nodiscard]] virtual quint64 accountId() const = 0;
	[[nodiscard]] virtual quint64 generation() const = 0;
	[[nodiscard]] virtual ConnectionState connectionState() const = 0;

	virtual DataResult<std::vector<ChatSummary>> searchChats(
		const QString &query,
		std::optional<int> limit = std::nullopt) = 0;
	virtual DataResult<std::vector<MessageSnapshot>> searchMessages(
		const QString &query,
		int limit) = 0;
	virtual DataResult<std::vector<MessageSnapshot>> readMessages(
		uint64 peerId,
		int limit) = 0;
	virtual OperationResult validatePeer(
		uint64 peerId,
		Operation operation) = 0;
	virtual OperationResult writeDraft(uint64 peerId, const QString &text) = 0;
	virtual OperationResult sendMessage(uint64 peerId, const QString &text) = 0;
};

struct ModelInput {
	QString prompt;
	QString target;
	std::vector<ChatSummary> chats;
	std::vector<MessageSnapshot> messages;
	bool writing = false;
};

struct ModelOutput {
	QString text;
	QString draft;
	QString error;
	QString source;
};

class Provider {
public:
	virtual ~Provider() = default;

	virtual void complete(
		ModelInput input,
		std::function<void(ModelOutput)> done) = 0;
	virtual void cancel() {
	}
};

} // namespace Ayu::Assistant
