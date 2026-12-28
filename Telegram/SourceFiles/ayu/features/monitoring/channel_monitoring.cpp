// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/monitoring/channel_monitoring.h"

#include "apiwrap.h"
#include "ayu/data/ayu_database.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_search_controller.h"
#include "data/data_session.h"
#include "data/data_types.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "rpl/event_stream.h"
#include "storage/file_download_mtproto.h"
#include "ui/image/image_location.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>

#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace ChannelMonitoring {
namespace {

constexpr auto kTickInterval = crl::time(2000);
constexpr auto kPollInterval = crl::time(12000);
constexpr auto kHistoryLimit = 50;
constexpr auto kMaxMediaAttempts = 3;
constexpr auto kDocumentDownloadTimeout = crl::time(10 * 60 * 1000);

using PeerKey = std::pair<ID, ID>; // owner account, full peer id
using MessageKey = std::tuple<ID, ID, int>; // owner, peer, message id

struct ActiveDownload {
	QString path;
	crl::time startedAt = 0;
	std::unique_ptr<mtpFileLoader> photoLoader;
};

struct Manager {
	static void tick();

	base::Timer timer = base::Timer([] { tick(); });
	std::unordered_map<ID, std::unordered_set<ID>> monitored;
	std::unordered_set<ID> loadedOwners;
	std::unordered_set<std::string> resolvingUsernames;
	std::set<PeerKey> resolvingPeers;
	std::map<PeerKey, crl::time> lastPoll;
	std::set<PeerKey> forcePoll;
	std::map<MessageKey, ActiveDownload> downloads;
	std::map<MessageKey, int> mediaAttempts;
	rpl::event_stream<> changes;
};

[[nodiscard]] Manager &manager() {
	static auto instance = Manager();
	return instance;
}

[[nodiscard]] ID OwnerId(not_null<Main::Session*> session) {
	return ID(session->userId().bare & PeerId::kChatTypeMask);
}

[[nodiscard]] PeerId ToPeerId(ID value) {
	return PeerId(PeerIdHelper(BareId(value)));
}

[[nodiscard]] QString ChannelDir(ID owner, ID peerId) {
	return cWorkingDir()
		+ u"tdata/ayu/monitoring/"_q
		+ QString::number(owner)
		+ u"/"_q
		+ QString::number(peerId)
		+ u"/"_q;
}

[[nodiscard]] QString MimeExtension(const QString &mime) {
	static const auto map = std::map<QString, QString>{
		{ u"image/jpeg"_q, u"jpg"_q },
		{ u"image/png"_q, u"png"_q },
		{ u"image/webp"_q, u"webp"_q },
		{ u"image/gif"_q, u"gif"_q },
		{ u"video/mp4"_q, u"mp4"_q },
		{ u"video/webm"_q, u"webm"_q },
		{ u"video/quicktime"_q, u"mov"_q },
		{ u"audio/mpeg"_q, u"mp3"_q },
		{ u"audio/ogg"_q, u"ogg"_q },
		{ u"audio/mp4"_q, u"m4a"_q },
		{ u"application/pdf"_q, u"pdf"_q },
		{ u"application/zip"_q, u"zip"_q },
	};
	const auto i = map.find(mime.toLower());
	return (i != map.end()) ? i->second : u"bin"_q;
}

[[nodiscard]] QString DocumentExtension(not_null<DocumentData*> document) {
	static const auto valid = QRegularExpression(u"^[a-z0-9]{1,6}$"_q);
	const auto suffix = QFileInfo(document->filename()).suffix().toLower();
	if (!suffix.isEmpty() && valid.match(suffix).hasMatch()) {
		return suffix;
	}
	return MimeExtension(document->mimeString());
}

struct MediaInfo {
	QString type;
	QString path;
};

[[nodiscard]] MediaInfo MediaForItem(
		not_null<Main::Session*> session,
		not_null<HistoryItem*> item,
		ID owner,
		ID peerId) {
	const auto media = item->media();
	if (!media) {
		return {};
	}
	const auto document = media->document();
	const auto photo = media->photo();
	if (!document && !photo) {
		return {};
	}

	auto type = QString();
	auto extension = QString();
	if (document) {
		if (document->isVideoFile()
			|| document->isVideoMessage()
			|| document->isAnimation()
			|| document->isGifv()) {
			type = u"video"_q;
		} else if (document->isVoiceMessage()) {
			type = u"voice"_q;
		} else if (document->isSong() || document->isAudioFile()) {
			type = u"audio"_q;
		} else if (document->isImage()) {
			type = u"photo"_q;
		} else {
			type = u"document"_q;
		}
		extension = DocumentExtension(document);
	} else {
		type = u"photo"_q;
		extension = u"jpg"_q;
	}

	const auto directory = ChannelDir(owner, peerId);
	QDir().mkpath(directory);
	const auto prefix = (document ? u"doc"_q : u"photo"_q);
	const auto filename = QString::number(item->id.bare)
		+ u"_"_q
		+ prefix
		+ u"."
		+ extension;
	return { .type = type, .path = directory + filename };
}

void EnsureMedia(
		not_null<Main::Session*> session,
		not_null<HistoryItem*> item,
		const MonitoringMessage &message) {
	if (message.mediaPath.empty()) {
		return;
	}
	const auto path = QString::fromStdString(message.mediaPath);
	if (QFile::exists(path)) {
		return;
	}
	const auto key = MessageKey{
		message.userId,
		message.peerId,
		message.messageId,
	};
	auto &downloads = manager().downloads;
	if (downloads.contains(key)) {
		return;
	}
	auto &attempts = manager().mediaAttempts[key];
	if (attempts >= kMaxMediaAttempts) {
		return;
	}
	const auto media = item->media();
	if (!media) {
		return;
	}

	if (const auto document = media->document()) {
		++attempts;
		QDir().mkpath(QFileInfo(path).absolutePath());
		// DocumentData::save starts (or resumes) the MTProto download directly
		// into the archive file. It is independent of the UI download list and
		// keeps working after the message is deleted remotely.
		document->save(
			Data::FileOrigin(item->fullId()),
			path,
			LoadFromCloudOrLocal,
			true);
		downloads.emplace(key, ActiveDownload{
			.path = path,
			.startedAt = crl::now(),
		});
		return;
	}

	if (const auto photo = media->photo()) {
		const auto &image = photo->location(Data::PhotoSize::Large);
		const auto storage = std::get_if<StorageFileLocation>(
			&image.file().data);
		const auto bytes = photo->imageByteSize(Data::PhotoSize::Large);
		if (!storage || bytes <= 0) {
			return;
		}
		++attempts;
		QDir().mkpath(QFileInfo(path).absolutePath());
		auto loader = std::make_unique<mtpFileLoader>(
			session,
			*storage,
			Data::FileOrigin(item->fullId()),
			UnknownFileLocation,
			path,
			bytes,
			bytes,
			LoadToFileOnly,
			LoadFromCloudOrLocal,
			true,
			Data::kImageCacheTag);
		auto raw = loader.get();
		downloads.emplace(key, ActiveDownload{
			.path = path,
			.startedAt = crl::now(),
			.photoLoader = std::move(loader),
		});
		raw->start();
	}
}

void CleanupDownloads() {
	auto &downloads = manager().downloads;
	const auto now = crl::now();
	for (auto i = downloads.begin(); i != downloads.end();) {
		auto &download = i->second;
		const auto finishedPhoto = download.photoLoader
			&& download.photoLoader->finished();
		const auto expiredDocument = !download.photoLoader
			&& (now - download.startedAt > kDocumentDownloadTimeout);
		if (QFile::exists(download.path)
			|| finishedPhoto
			|| expiredDocument) {
			if (download.photoLoader && !finishedPhoto) {
				download.photoLoader->cancel();
			}
			i = downloads.erase(i);
		} else {
			++i;
		}
	}
}

void LoadCacheFor(ID owner) {
	if (!manager().loadedOwners.insert(owner).second) {
		return;
	}
	auto &set = manager().monitored[owner];
	for (const auto &record : AyuDatabase::getMonitoredChannels(owner)) {
		set.insert(record.peerId);
	}
}

[[nodiscard]] MonitoringMessage BuildMonitoringMessage(
		not_null<Main::Session*> session,
		not_null<HistoryItem*> item,
		not_null<ChannelData*> channel) {
	auto message = MonitoringMessage();
	const auto owner = OwnerId(session);
	const auto peerId = ID(channel->id.value);
	message.userId = owner;
	message.peerId = peerId;
	message.messageId = item->id.bare;
	message.groupedId = ID(item->groupId().raw());
	const auto from = item->from();
	message.fromId = from ? ID(from->id.value) : 0;
	message.author = from ? from->name().toStdString() : std::string();
	message.date = item->date();
	message.editDate = 0;
	if (const auto edited = item->Get<HistoryMessageEdited>()) {
		message.editDate = edited->date;
	}
	message.views = item->viewsCount();
	message.text = item->originalText().text.toStdString();
	const auto media = MediaForItem(session, item, owner, peerId);
	message.mediaType = media.type.toStdString();
	message.mediaPath = media.path.toStdString();
	message.deleted = false;
	message.deletedAt = 0;
	message.savedAt = base::unixtime::now();
	return message;
}

void SetChannelError(
		ID owner,
		ID peerId,
		const QString &error) {
	const auto record = AyuDatabase::getMonitoredChannel(owner, peerId);
	if (!record) {
		return;
	}
	auto updated = *record;
	updated.lastSyncAt = base::unixtime::now();
	updated.lastError = error.toStdString();
	AyuDatabase::saveMonitoredChannel(updated);
	manager().changes.fire({});
}

void ProcessRemoteMessages(
		not_null<Main::Session*> session,
		MonitoredChannel record,
		const std::vector<MsgId> &ids) {
	const auto owner = record.userId;
	const auto peerValue = record.peerId;
	const auto peerId = ToPeerId(peerValue);
	const auto peer = session->data().peerLoaded(peerId);
	const auto channel = peer ? peer->asChannel() : nullptr;
	if (ids.empty() || !channel) {
		record.lastSyncAt = base::unixtime::now();
		record.lastError.clear();
		AyuDatabase::saveMonitoredChannel(record);
		manager().changes.fire({});
		return;
	}

	auto stored = AyuDatabase::getMonitoringMessages(owner, peerValue);
	auto byId = std::unordered_map<int, MonitoringMessage>();
	byId.reserve(stored.size() + ids.size());
	for (auto &message : stored) {
		byId.emplace(message.messageId, std::move(message));
	}

	auto remoteIds = std::unordered_set<int>();
	auto minId = std::numeric_limits<int>::max();
	auto maxId = 0;
	auto now = base::unixtime::now();
	for (const auto id : ids) {
		if (!id || !IsServerMsgId(id)) {
			continue;
		}
		const auto rawId = int(id.bare);
		remoteIds.insert(rawId);
		minId = std::min(minId, rawId);
		maxId = std::max(maxId, rawId);

		const auto item = session->data().message(peerId, id);
		if (!item) {
			continue;
		}
		auto i = byId.find(rawId);
		if (i == byId.end()) {
			auto message = BuildMonitoringMessage(session, item, channel);
			AyuDatabase::saveMonitoringMessage(message);
			EnsureMedia(session, item, message);
			byId.emplace(rawId, std::move(message));
			continue;
		}

		auto &message = i->second;
		auto changed = false;
		const auto text = item->originalText().text.toStdString();
		if (message.text != text) {
			message.text = text;
			changed = true;
		}
		auto editDate = 0;
		if (const auto edited = item->Get<HistoryMessageEdited>()) {
			editDate = edited->date;
		}
		if (message.editDate != editDate) {
			message.editDate = editDate;
			changed = true;
		}
		const auto views = item->viewsCount();
		if (message.views != views) {
			message.views = views;
			changed = true;
		}
		if (message.mediaPath.empty()) {
			const auto media = MediaForItem(session, item, owner, peerValue);
			if (!media.path.isEmpty()) {
				message.mediaType = media.type.toStdString();
				message.mediaPath = media.path.toStdString();
				changed = true;
			}
		}
		if (changed) {
			AyuDatabase::saveMonitoringMessage(message);
		}
		EnsureMedia(session, item, message);
	}

	if (remoteIds.empty()) {
		record.lastSyncAt = now;
		record.lastError.clear();
		AyuDatabase::saveMonitoredChannel(record);
		manager().changes.fire({});
		return;
	}

	const auto high = std::max<int>(record.lastMessageId, maxId);
	for (const auto &[messageId, message] : byId) {
		if (message.deleted) {
			continue;
		}
		if (messageId >= minId && messageId <= high
			&& !remoteIds.contains(messageId)) {
			AyuDatabase::markMonitoringMessageDeleted(
				owner,
				peerValue,
				messageId,
				now);
		}
	}

	record.lastMessageId = high;
	record.lastSyncAt = now;
	record.lastError.clear();
	AyuDatabase::saveMonitoredChannel(record);
	manager().changes.fire({});
}

void SyncChannel(
		not_null<Main::Session*> session,
		MonitoredChannel record,
		not_null<PeerData*> peer) {
	const auto owner = record.userId;
	const auto peerValue = record.peerId;
	session->api().request(MTPmessages_GetHistory(
		peer->input(),
		MTP_int(0), // offset_id: newest messages
		MTP_int(0), // offset_date
		MTP_int(0), // add_offset
		MTP_int(kHistoryLimit),
		MTP_int(0), // max_id
		MTP_int(0), // min_id
		MTP_long(0) // hash: always fetch fresh slice for deletion detection
	)).done([=](const MTPmessages_Messages &result) {
		if (!AyuDatabase::getMonitoredChannel(owner, peerValue)) {
			return;
		}
		const auto parsed = Api::ParseHistoryResult(
			peer,
			MsgId(0),
			Data::LoadDirection::Before,
			result);
		ProcessRemoteMessages(session, record, parsed.messageIds);
	}).fail([=](const MTP::Error &error) {
		SetChannelError(
			owner,
			peerValue,
			u"Ошибка синхронизации: "_q + error.type());
	}).send();
}

void ResolveStoredChannel(
		not_null<Main::Session*> session,
		const MonitoredChannel &record) {
	resolveUsername(session, QString::fromStdString(record.username),
		[=](ChannelData *channel) {
			const auto key = PeerKey{ record.userId, record.peerId };
			manager().resolvingPeers.erase(key);
			if (!AyuDatabase::getMonitoredChannel(record.userId, record.peerId)) {
				return;
			}
			if (!channel) {
				SetChannelError(
					record.userId,
					record.peerId,
					u"Не удалось найти публичный канал или чат по @username"_q);
				return;
			}
			if (ID(channel->id.value) != record.peerId) {
				SetChannelError(
					record.userId,
					record.peerId,
					u"Канал сменил идентификатор, удалите и добавьте его заново"_q);
				return;
			}
			manager().forcePoll.insert(key);
		});
}

void PollChannel(
		not_null<Main::Session*> session,
		const MonitoredChannel &record) {
	const auto key = PeerKey{ record.userId, record.peerId };
	const auto peerId = ToPeerId(record.peerId);
	auto peer = session->data().peerLoaded(peerId);
	if (!peer || !peer->isChannel()) {
		if (manager().resolvingPeers.insert(key).second) {
			manager().lastPoll[key] = crl::now();
			ResolveStoredChannel(session, record);
		}
		return;
	}
	SyncChannel(session, record, peer);
}

} // namespace

void Manager::tick() {
	if (!Core::IsAppLaunched()
		|| !Core::App().domain().started()
		|| Core::Quitting()) {
		return;
	}
	CleanupDownloads();
	const auto now = crl::now();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		const auto session = account->maybeSession();
		if (!session || !session->userId()) {
			continue;
		}
		const auto owner = OwnerId(session);
		LoadCacheFor(owner);
		const auto records = AyuDatabase::getMonitoredChannels(owner);
		for (const auto &record : records) {
			const auto key = PeerKey{ record.userId, record.peerId };
			const auto forced = manager().forcePoll.contains(key);
			if (!forced) {
				const auto i = manager().lastPoll.find(key);
				if (i != manager().lastPoll.end()
					&& now - i->second < kPollInterval) {
					continue;
				}
			}
			manager().forcePoll.erase(key);
			manager().lastPoll[key] = now;
			PollChannel(session, record);
		}
	}
}

QString normalizeUsername(const QString &input) {
	auto text = input.trimmed();
	if (text.startsWith(u"http://"_q, Qt::CaseInsensitive)
		|| text.startsWith(u"https://"_q, Qt::CaseInsensitive)) {
		text = text.mid(text.indexOf(u"://"_q) + 3);
	}
	if (text.startsWith(u"t.me/"_q, Qt::CaseInsensitive)) {
		text = text.mid(5);
	} else if (text.startsWith(u"telegram.me/"_q, Qt::CaseInsensitive)) {
		text = text.mid(12);
	} else if (text.startsWith(u"telegram.dog/"_q, Qt::CaseInsensitive)) {
		text = text.mid(13);
	}
	const auto query = text.indexOf(QRegularExpression(u"[?#]"_q));
	if (query >= 0) {
		text = text.left(query);
	}
	while (text.endsWith(u'/')) {
		text.chop(1);
	}
	if (text.startsWith(u'@')) {
		text = text.mid(1);
	}
	text = text.toLower();
	static const auto valid = QRegularExpression(u"^[a-z0-9_]{3,32}$"_q);
	if (text == u"joinchat"_q || text == u"c"_q
		|| !valid.match(text).hasMatch()) {
		return {};
	}
	return text;
}

void resolveUsername(
		not_null<Main::Session*> session,
		const QString &input,
		Fn<void(ChannelData*)> done) {
	const auto username = normalizeUsername(input);
	if (username.isEmpty()) {
		done(nullptr);
		return;
	}
	const auto key = std::to_string(OwnerId(session))
		+ ":"
		+ username.toStdString();
	if (!manager().resolvingUsernames.insert(key).second) {
		done(nullptr);
		return;
	}
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(username),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		manager().resolvingUsernames.erase(key);
		const auto &data = result.data();
		session->data().processUsers(data.vusers());
		session->data().processChats(data.vchats());
		const auto peerId = peerFromMTP(data.vpeer());
		const auto peer = session->data().peerLoaded(peerId);
		done(peer ? peer->asChannel() : nullptr);
	}).fail([=](const MTP::Error &) {
		manager().resolvingUsernames.erase(key);
		done(nullptr);
	}).send();
}

void add(not_null<Main::Session*> session, not_null<ChannelData*> channel) {
	const auto owner = OwnerId(session);
	const auto peerValue = ID(channel->id.value);
	auto record = AyuDatabase::getMonitoredChannel(owner, peerValue);
	const auto now = base::unixtime::now();
	const auto fresh = !record.has_value();
	if (!record) {
		record = MonitoredChannel();
		record->userId = owner;
		record->peerId = peerValue;
		record->addedAt = now;
	}
	record->username = channel->username().toLower().toStdString();
	record->title = channel->name().toStdString();
	record->isBroadcast = channel->isBroadcast();
	if (fresh) {
		record->lastSyncAt = 0;
		record->lastMessageId = 0;
	}
	record->lastError.clear();
	AyuDatabase::saveMonitoredChannel(*record);
	manager().monitored[owner].insert(peerValue);
	manager().forcePoll.insert(PeerKey{ owner, peerValue });
	manager().changes.fire({});
}

void remove(not_null<Main::Session*> session, PeerId peerId) {
	const auto owner = OwnerId(session);
	const auto peerValue = ID(peerId.value);
	AyuDatabase::removeMonitoredChannel(owner, peerValue);
	AyuDatabase::removeMonitoringMessages(owner, peerValue);
	manager().monitored[owner].erase(peerValue);
	manager().forcePoll.erase(PeerKey{ owner, peerValue });
	manager().lastPoll.erase(PeerKey{ owner, peerValue });

	manager().resolvingPeers.erase(PeerKey{ owner, peerValue });

	auto &downloads = manager().downloads;
	for (auto i = downloads.begin(); i != downloads.end();) {
		if (std::get<0>(i->first) == owner
			&& std::get<1>(i->first) == peerValue) {
			if (i->second.photoLoader && !i->second.photoLoader->finished()) {
				i->second.photoLoader->cancel();
			}
			i = downloads.erase(i);
		} else {
			++i;
		}
	}
	auto &attempts = manager().mediaAttempts;
	for (auto i = attempts.begin(); i != attempts.end();) {
		if (std::get<0>(i->first) == owner
			&& std::get<1>(i->first) == peerValue) {
			i = attempts.erase(i);
		} else {
			++i;
		}
	}
	QDir(ChannelDir(owner, peerValue)).removeRecursively();
	manager().changes.fire({});
}

bool isMonitored(not_null<Main::Session*> session, PeerId peerId) {
	const auto owner = OwnerId(session);
	LoadCacheFor(owner);
	const auto i = manager().monitored.find(owner);
	return i != manager().monitored.end()
		&& i->second.contains(ID(peerId.value));
}

bool isMonitored(not_null<History*> history) {
	return isMonitored(&history->session(), history->peer->id);
}

std::vector<MonitoredChannel> list(not_null<Main::Session*> session) {
	return AyuDatabase::getMonitoredChannels(OwnerId(session));
}

void pollNow(not_null<Main::Session*> session, PeerId peerId) {
	manager().forcePoll.insert(PeerKey{
		OwnerId(session),
		ID(peerId.value),
	});
}

rpl::producer<> changes() {
	return manager().changes.events();
}

void initialize() {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			if (session->userId()) {
				LoadCacheFor(OwnerId(session));
			}
		}
	}
	manager().timer.callEach(kTickInterval);
}

} // namespace ChannelMonitoring
