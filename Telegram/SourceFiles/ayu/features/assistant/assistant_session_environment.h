// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/assistant/assistant_types.h"

namespace Main {
class Session;
} // namespace Main

class History;

namespace Ayu::Assistant {

class SessionEnvironment final : public Environment {
public:
	explicit SessionEnvironment(not_null<Main::Session*> session);

	[[nodiscard]] quint64 accountId() const override;
	[[nodiscard]] quint64 generation() const override;
	[[nodiscard]] ConnectionState connectionState() const override;

	DataResult<std::vector<ChatSummary>> searchChats(
		const QString &query,
		std::optional<int> limit) override;
	DataResult<std::vector<MessageSnapshot>> searchMessages(
		const QString &query,
		int limit) override;
	DataResult<std::vector<MessageSnapshot>> readMessages(
		uint64 peerId,
		int limit) override;
	OperationResult validatePeer(
		uint64 peerId,
		Operation operation) override;
	OperationResult writeDraft(uint64 peerId, const QString &text) override;
	OperationResult sendMessage(uint64 peerId, const QString &text) override;

private:
	[[nodiscard]] History *historyFor(uint64 peerId) const;

	not_null<Main::Session*> _session;
};

} // namespace Ayu::Assistant
