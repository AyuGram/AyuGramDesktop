// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/features/assistant/assistant_types.h"

#include <functional>
#include <memory>

namespace Ayu::Assistant {

class Controller final {
public:
	Controller(
		std::shared_ptr<Environment> environment,
		std::shared_ptr<Provider> provider,
		Grants grants);
	~Controller();

	[[nodiscard]] const std::vector<ConversationEntry> &entries() const;
	[[nodiscard]] std::vector<ActionProposal> pendingProposals() const;
	[[nodiscard]] const Grants &grants() const;

	void setGrants(Grants grants);
	void setProvider(std::shared_ptr<Provider> provider);
	void restoreEntries(std::vector<ConversationEntry> entries);
	void submitPrompt(
		const QString &prompt,
		InputSource source = InputSource::Text);
	[[nodiscard]] bool approve(quint64 proposalId, QString *error = nullptr);
	[[nodiscard]] bool reject(quint64 proposalId);
	void cancelPending(const QString &reason);
	[[nodiscard]] std::shared_ptr<bool> addOnChanged(std::function<void()> callback);

private:
	ConversationEntry &append(
		EntryKind kind,
		EntryStatus status,
		const QString &text);
	ConversationEntry *findEntry(quint64 id);
	[[nodiscard]] bool connected(QString *error) const;
	void finishTextEntry(quint64 entryId, const ModelOutput &output);
	void finishInvalidEntry(quint64 entryId, const QString &error);
	void completeProvider(
		ModelInput input,
		quint64 entryId,
		quint64 generation,
		quint64 grantsRevision,
		std::function<void(const ModelOutput &output)> finish);
	quint64 beginPendingEntry();
	void updateProposal(const ActionProposal &proposal);
	void search(const QString &prompt, bool messages);
	void write(const QString &prompt);
	void answer(const QString &prompt);
	void notifyChanged();

	std::shared_ptr<Environment> _environment;
	std::shared_ptr<Provider> _provider;
	Grants _grants;
	std::vector<ConversationEntry> _entries;
	std::vector<ActionProposal> _proposals;
	quint64 _nextEntryId = 1;
	quint64 _nextProposalId = 1;
	std::vector<std::pair<std::weak_ptr<bool>, std::function<void()>>> _onChanged;
	std::shared_ptr<bool> _active = std::make_shared<bool>(true);
	quint64 _providerRevision = 1;
};

} // namespace Ayu::Assistant
