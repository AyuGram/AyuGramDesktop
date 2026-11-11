// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/data/entities.h"

#include <functional>

class SchemaVersion {
public:
	int id = 0;
	int version = 0;

};

namespace AyuDatabase {

void initialize();

void addEditedMessage(const EditedMessage &message);
[[nodiscard]] std::vector<EditedMessage> getEditedMessages(
	ID userId,
	ID dialogId,
	ID messageId,
	ID minId,
	ID maxId,
	int totalLimit);
[[nodiscard]] bool hasRevisions(ID userId, ID dialogId, ID messageId);
void removeEditedMessage(ID fakeId);

void addDeletedMessage(const DeletedMessage &message);
[[nodiscard]] std::vector<DeletedMessage> getDeletedMessages(
	ID userId,
	ID dialogId,
	ID topicId,
	ID minId,
	ID maxId,
	int totalLimit,
	const std::string &searchQuery = std::string());
[[nodiscard]] bool hasDeletedMessages(ID userId, ID dialogId, ID topicId);
void removeDeletedMessage(ID userId, ID dialogId, ID messageId);
void clearDeletedMessages(ID userId, ID dialogId, ID topicId);

[[nodiscard]] std::vector<RegexFilter> getAllRegexFilters();
[[nodiscard]] RegexFilter getById(std::vector<char> id);
[[nodiscard]] std::vector<RegexFilter> getShared();
[[nodiscard]] std::vector<RegexFilter> getByDialogId(ID dialogId);
[[nodiscard]] std::vector<RegexFilterGlobalExclusion> getAllFiltersExclusions();
[[nodiscard]] std::vector<RegexFilter> getExcludedByDialogId(ID dialogId);

[[nodiscard]] int getCount();

void addRegexFilter(const RegexFilter &filter);
void addRegexExclusion(const RegexFilterGlobalExclusion &exclusion);

void updateRegexFilter(const RegexFilter &filter);

void deleteFilter(const std::vector<char> &id);
void deleteExclusionsByFilterId(const std::vector<char> &id);
void deleteExclusion(ID dialogId, std::vector<char> filterId);

void deleteAllFilters();
void deleteAllExclusions();

[[nodiscard]] bool hasFilters();
[[nodiscard]] bool hasPerDialogFilters();

void moveCurrentDatabase();

} // namespace AyuDatabase
