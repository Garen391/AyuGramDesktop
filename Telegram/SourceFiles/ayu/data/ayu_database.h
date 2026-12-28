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

// Channel monitoring.
[[nodiscard]] std::vector<MonitoredChannel> getMonitoredChannels(ID userId);
[[nodiscard]] std::optional<MonitoredChannel> getMonitoredChannel(
	ID userId,
	ID peerId);
void saveMonitoredChannel(const MonitoredChannel &channel);
void removeMonitoredChannel(ID userId, ID peerId);

[[nodiscard]] std::vector<MonitoringMessage> getMonitoringMessages(
	ID userId,
	ID peerId);
[[nodiscard]] std::optional<MonitoringMessage> getMonitoringMessage(
	ID userId,
	ID peerId,
	int messageId);
void saveMonitoringMessage(const MonitoringMessage &message);
void markMonitoringMessageDeleted(ID userId, ID peerId, int messageId, int deletedAt);
void removeMonitoringMessages(ID userId, ID peerId);

// Online monitoring.
[[nodiscard]] std::optional<UserOnlineState> getUserOnlineState(
	ID userId,
	ID targetUserId);
[[nodiscard]] std::vector<UserOnlineState> getUserOnlineStates(ID userId);
void saveUserOnlineState(const UserOnlineState &state);
void removeUserOnlineState(ID userId, ID targetUserId);
void addUserActivityEvent(const UserActivityEvent &event);
[[nodiscard]] std::vector<UserActivityEvent> getUserActivityEvents(
	ID userId,
	ID targetUserId,
	int limit);

} // namespace AyuDatabase
