// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/data/entities.h"
#include "data/data_peer_id.h"

#include "rpl/producer.h"

#include <vector>

class ChannelData;
class History;

namespace Main {
class Session;
} // namespace Main

namespace ChannelMonitoring {

// Starts the background polling loop. Must be called once after
// AyuDatabase::initialize().
void initialize();

// Normalizes an @username or a t.me link to a bare public username.
// Returns an empty string for non-public / invalid links.
[[nodiscard]] QString normalizeUsername(const QString &input);

// Resolves a public @username or t.me link. The result is nullptr if the
// username doesn't exist, belongs to a user/bot, or isn't public.
void resolveUsername(
	not_null<Main::Session*> session,
	const QString &input,
	Fn<void(ChannelData*)> done);

// Starts monitoring a public channel/supergroup. No join request is ever
// sent. Metadata and archive are stored per account.
void add(not_null<Main::Session*> session, not_null<ChannelData*> channel);

void remove(not_null<Main::Session*> session, PeerId peerId);

// Whether the peer is monitored by this account. Used to suppress read
// receipts and view counters so observation stays invisible.
[[nodiscard]] bool isMonitored(
	not_null<Main::Session*> session,
	PeerId peerId);
[[nodiscard]] bool isMonitored(not_null<History*> history);

[[nodiscard]] std::vector<MonitoredChannel> list(
	not_null<Main::Session*> session);

// Schedules an immediate poll for one channel.
void pollNow(not_null<Main::Session*> session, PeerId peerId);

// Fires whenever the monitored channel list, sync state or archive changes.
[[nodiscard]] rpl::producer<> changes();

} // namespace ChannelMonitoring
