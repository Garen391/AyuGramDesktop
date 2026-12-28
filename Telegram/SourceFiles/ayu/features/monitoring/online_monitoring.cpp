// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/monitoring/online_monitoring.h"

#include "ayu/data/ayu_database.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_message_reactions.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "rpl/event_stream.h"

#include <QtCore/QDateTime>
#include <QtCore/QLocale>

#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace OnlineMonitoring {
namespace {

constexpr auto kTickInterval = crl::time(5000);

using ReactionPeers = std::set<ID>;

struct Manager {
	static void tick();

	base::Timer timer = base::Timer([] { tick(); });
	std::unordered_set<Main::Session*> attached;
	std::unordered_map<Main::Session*, rpl::lifetime> lifetimes;
	std::unordered_map<ID, std::unordered_set<ID>> tracked;
	std::map<FullMsgId, ReactionPeers> reactionPeers;
	rpl::event_stream<ID> changes;
};

[[nodiscard]] Manager &manager() {
	static auto instance = Manager();
	return instance;
}

[[nodiscard]] ID OwnerId(not_null<Main::Session*> session) {
	return ID(session->userId().bare & PeerId::kChatTypeMask);
}

[[nodiscard]] ID TargetId(not_null<UserData*> user) {
	return ID(user->id.value);
}

[[nodiscard]] bool IsObservableUser(not_null<UserData*> user) {
	return !user->isSelf() && !user->isBot() && !user->isServiceUser();
}

[[nodiscard]] UserData *LoadedUser(
		not_null<Main::Session*> session,
		ID targetId) {
	const auto raw = PeerId(PeerIdHelper(BareId(targetId)));
	if (const auto peer = session->data().peerLoaded(raw)) {
		return peer->asUser();
	}
	return nullptr;
}

[[nodiscard]] TimeId SanitizedTime(TimeId value, TimeId now) {
	if (value <= 0 || value > now + 60) {
		return now;
	}
	return value;
}

[[nodiscard]] QString FormatSeenTime(TimeId when) {
	if (!when) {
		return {};
	}
	const auto value = base::unixtime::parse(when);
	const auto now = QDateTime::currentDateTime();
	const auto time = QLocale().toString(value.time(), u"H:mm"_q);
	if (value.date() == now.date()) {
		return u"сегодня в "_q + time;
	} else if (value.date().addDays(1) == now.date()) {
		return u"вчера в "_q + time;
	}
	return QLocale().toString(value.date(), QLocale::ShortFormat)
		+ u" в "_q
		+ time;
}

[[nodiscard]] QString SourceSuffix(int source) {
	switch (static_cast<OnlineSource>(source)) {
	case OnlineSource::Online:
		return {};
	case OnlineSource::Message:
		return u" (по сообщению)"_q;
	case OnlineSource::Reaction:
		return u" (по реакции)"_q;
	case OnlineSource::Other:
		return u" (по активности)"_q;
	case OnlineSource::Unknown:
		return {};
	}
	return {};
}

void FillIdentity(UserOnlineState &state, not_null<UserData*> user, TimeId now) {
	state.name = user->name().toStdString();
	state.username = user->username().toStdString();
	state.updatedAt = now;
}

void RememberTracked(ID owner, ID target) {
	manager().tracked[owner].insert(target);
}

void SaveState(
		const UserOnlineState &state,
		not_null<UserData*> user,
		TimeId now,
		bool event,
		OnlineSource source,
		const QString &detail) {
	AyuDatabase::saveUserOnlineState(state);
	RememberTracked(state.userId, state.targetUserId);
	if (event) {
		auto entry = UserActivityEvent();
		entry.userId = state.userId;
		entry.targetUserId = state.targetUserId;
		entry.at = state.lastSeenAt;
		entry.source = int(source);
		entry.detail = detail.toStdString();
		AyuDatabase::addUserActivityEvent(entry);
	}
	manager().changes.fire_copy(ID(user->id.value));
}

void RecordActivity(
		not_null<UserData*> user,
		TimeId when,
		OnlineSource source,
		const QString &detail) {
	if (!IsObservableUser(user)) {
		return;
	}
	const auto session = &user->session();
	const auto owner = OwnerId(session);
	const auto target = TargetId(user);
	const auto now = base::unixtime::now();
	const auto at = SanitizedTime(when, now);

	auto existing = AyuDatabase::getUserOnlineState(owner, target);
	if (!existing) {
		auto state = UserOnlineState();
		state.userId = owner;
		state.targetUserId = target;
		state.firstSeenAt = now;
		FillIdentity(state, user, now);
		existing = state;
	}

	auto state = *existing;
	if (!state.firstSeenAt) {
		state.firstSeenAt = now;
	}
	const auto activityChanged = (at > state.lastSeenAt);
	if (at > state.lastActivityAt) {
		state.lastActivityAt = at;
	}
	if (activityChanged) {
		state.lastSeenAt = at;
		state.lastSource = int(source);
	}
	const auto oldName = state.name;
	const auto oldUsername = state.username;
	FillIdentity(state, user, now);
	if (!activityChanged
		&& oldName == state.name
		&& oldUsername == state.username) {
		return;
	}
	SaveState(state, user, now, activityChanged, source, detail);
}

void SeedFromVisibleHistory(
		not_null<UserData*> user,
		UserOnlineState &state,
		TimeId now) {
	const auto last = user->owner().history(user)->lastMessage();
	if (!last) {
		return;
	}
	const auto from = last->from();
	if (!from || from->id != PeerId(user->id)) {
		return;
	}
	const auto at = SanitizedTime(last->date(), now);
	if (at > state.lastSeenAt) {
		state.lastActivityAt = at;
		state.lastSeenAt = at;
		state.lastSource = int(OnlineSource::Message);
	}
}

void OnNewItem(not_null<HistoryItem*> item) {
	if (!item->isRegular() || item->isScheduled()) {
		return;
	}
	const auto from = item->from();
	const auto user = from ? from->asUser() : nullptr;
	if (!user || !IsObservableUser(user)) {
		return;
	}
	const auto now = base::unixtime::now();
	const auto date = item->date();
	if (date <= 0 || date > now + 60) {
		return;
	}
	RecordActivity(user, date, OnlineSource::Message, u"сообщение"_q);
}

void OnItemDataChanged(not_null<HistoryItem*> item) {
	auto seen = ReactionPeers();
	for (const auto &entry : item->recentReactions()) {
		for (const auto &reaction : entry.second) {
			const auto user = reaction.peer->asUser();
			if (user && IsObservableUser(user)) {
				seen.insert(TargetId(user));
			}
		}
	}

	const auto fullId = item->fullId();
	auto &known = manager().reactionPeers;
	const auto i = known.find(fullId);
	if (i == known.end()) {
		// Reactions don't carry a timestamp, so the first snapshot is only a
		// baseline. Newly appeared reactors are recorded from now on.
		known.emplace(fullId, std::move(seen));
		return;
	}
	const auto now = base::unixtime::now();
	for (const auto target : seen) {
		if (i->second.contains(target)) {
			continue;
		}
		if (auto user = LoadedUser(&item->history()->session(), target)) {
			RecordActivity(user, now, OnlineSource::Reaction, u"реакция"_q);
		}
	}
	i->second = std::move(seen);
}

} // namespace

void Manager::tick() {
	if (!Core::IsAppLaunched()
		|| !Core::App().domain().started()
		|| Core::Quitting()) {
		return;
	}
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			if (!session->userId()) {
				continue;
			}
			attach(session);
		}
	}
}

void attach(not_null<Main::Session*> session) {
	if (!manager().attached.insert(session.get()).second) {
		return;
	}
	const auto owner = OwnerId(session);
	auto &lifetime = manager().lifetimes[session.get()];
	session->data().newItemAdded(
	) | rpl::on_next([=](not_null<HistoryItem*> item) {
		OnNewItem(item);
	}, lifetime);

	session->data().itemDataChanges(
	) | rpl::on_next([=](not_null<HistoryItem*> item) {
		OnItemDataChanged(item);
	}, lifetime);

	for (const auto &state : AyuDatabase::getUserOnlineStates(owner)) {
		RememberTracked(owner, state.targetUserId);
	}
}

void initialize() {
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			if (session->userId()) {
				attach(session);
			}
		}
	}
	manager().timer.callEach(kTickInterval);
}

void trackUser(not_null<UserData*> user) {
	if (!IsObservableUser(user)) {
		return;
	}
	const auto session = &user->session();
	const auto owner = OwnerId(session);
	const auto target = TargetId(user);
	const auto now = base::unixtime::now();

	auto existing = AyuDatabase::getUserOnlineState(owner, target);
	if (!existing) {
		const auto hidden = user->lastseen().isRecently()
			|| user->lastseen().isHiddenByMe();
		if (!hidden) {
			return;
		}
		auto state = UserOnlineState();
		state.userId = owner;
		state.targetUserId = target;
		state.firstSeenAt = now;
		FillIdentity(state, user, now);
		SeedFromVisibleHistory(user, state, now);
		SaveState(state, user, now, false, OnlineSource::Unknown, {});
		return;
	}

	RememberTracked(owner, target);
	auto state = *existing;
	const auto oldName = state.name;
	const auto oldUsername = state.username;
	FillIdentity(state, user, now);
	if (state.name != oldName || state.username != oldUsername) {
		SaveState(state, user, now, false, OnlineSource::Unknown, {});
	}
}

bool hasState(not_null<UserData*> user) {
	const auto owner = OwnerId(&user->session());
	const auto i = manager().tracked.find(owner);
	return i != manager().tracked.end()
		&& i->second.contains(TargetId(user));
}

bool shouldShowClock(not_null<UserData*> user) {
	if (!IsObservableUser(user) || !hasState(user)) {
		return false;
	}
	const auto lastseen = user->lastseen();
	return lastseen.isRecently() || lastseen.isHiddenByMe();
}

QString tooltipText(not_null<UserData*> user) {
	const auto owner = OwnerId(&user->session());
	const auto state = AyuDatabase::getUserOnlineState(owner, TargetId(user));
	if (!state || !state->lastSeenAt) {
		return u"Публичная активность пока не зафиксирована"_q;
	}
	return u"Последняя активность: "_q
		+ FormatSeenTime(state->lastSeenAt)
		+ SourceSuffix(state->lastSource);
}

rpl::producer<ID> changes() {
	return manager().changes.events();
}

} // namespace OnlineMonitoring
