// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

using ID = long long;

class AyuMessageBase {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID dialogId = 0;
	ID groupedId = 0;
	ID peerId = 0;
	ID fromId = 0;
	ID topicId = 0;
	int messageId = 0;
	int date = 0;
	int flags = 0;
	int editDate = 0;
	int views = 0;
	int fwdFlags = 0;
	ID fwdFromId = 0;
	std::string fwdName;
	int fwdDate = 0;
	std::string fwdPostAuthor;
	std::string postAuthor;
	int replyFlags = 0;
	int replyMessageId = 0;
	ID replyPeerId = 0;
	int replyTopId = 0;
	bool replyForumTopic = false;
	std::vector<char> replySerialized;
	std::vector<char> replyMarkupSerialized;
	int entityCreateDate = 0;
	std::string text;
	std::vector<char> textEntities;
	std::string mediaPath;
	std::string hqThumbPath;
	int documentType = 0;
	std::vector<char> documentSerialized;
	std::vector<char> thumbsSerialized;
	std::vector<char> documentAttributesSerialized;
	std::string mimeType;

};

class DeletedMessage : public AyuMessageBase {
};

class EditedMessage : public AyuMessageBase {
};

class DeletedDialog {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID dialogId = 0;
	ID peerId = 0;
	std::unique_ptr<int> folderId; // nullable
	int topMessage = 0;
	int lastMessageDate = 0;
	int flags = 0;
	int entityCreateDate = 0;

};

class RegexFilter {
public:
	std::vector<char> id;
	std::string text;
	bool enabled = false;
	bool reversed = false;
	bool caseInsensitive = false;
	std::optional<ID> dialogId; // nullable

	bool operator==(const RegexFilter &other) const {
		return id == other.id
			&& text == other.text
			&& caseInsensitive == other.caseInsensitive
			&& reversed == other.reversed
			&& dialogId == other.dialogId
			&& enabled == other.enabled;
	}

};

class RegexFilterGlobalExclusion {
public:
	ID fakeId = 0;
	ID dialogId = 0;
	std::vector<char> filterId;

	bool operator==(const RegexFilterGlobalExclusion &other) const {
		return dialogId == other.dialogId && filterId == other.filterId;
	}

};

class SpyMessageRead {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID dialogId = 0;
	int messageId = 0;
	int entityCreateDate = 0;

};

class SpyMessageContentsRead {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID dialogId = 0;
	int messageId = 0;
	int entityCreateDate = 0;

};

// Channel monitoring: a public channel or supergroup that is observed
// without joining it. The peer is stored by its full PeerId value.
class MonitoredChannel {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID peerId = 0;
	std::string username;
	std::string title;
	bool isBroadcast = false;
	int addedAt = 0;
	int lastSyncAt = 0;
	int lastMessageId = 0;
	std::string lastError;

};

// A locally saved copy of a message from a monitored channel. Records are
// append-only: when a message disappears from the remote history only the
// `deleted` flag is set, so the text and downloaded media remain available.
class MonitoringMessage {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID peerId = 0;
	int messageId = 0;
	ID groupedId = 0;
	ID fromId = 0;
	std::string author;
	int date = 0;
	int editDate = 0;
	int views = 0;
	std::string text;
	std::string mediaType;
	std::string mediaPath;
	bool deleted = false;
	int deletedAt = 0;
	int savedAt = 0;

};

enum class OnlineSource : int {
	Unknown = 0,
	Online = 1,
	Message = 2,
	Reaction = 3,
	Other = 4,
};

// Best-effort reconstruction of the last online time for users whose
// exact last seen is hidden ("last seen recently").
class UserOnlineState {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID targetUserId = 0;
	std::string name;
	std::string username;
	int lastSeenAt = 0;
	int lastSource = 0;
	int lastObservedOnlineAt = 0;
	int lastActivityAt = 0;
	int firstSeenAt = 0;
	int updatedAt = 0;
	bool isOnline = false;

};

class UserActivityEvent {
public:
	ID fakeId = 0;
	ID userId = 0;
	ID targetUserId = 0;
	int at = 0;
	int source = 0;
	std::string detail;

};
