// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/data/entities.h"

#include "rpl/producer.h"

namespace Main {
class Session;
} // namespace Main

class UserData;

namespace OnlineMonitoring {

// Starts the periodic observer. Must be called once after the database
// and the application domain are initialized.
void initialize();

// Subscribes to a session's data changes. Safe to call multiple times.
void attach(not_null<Main::Session*> session);

// Starts keeping a local record for a user who hides the exact last seen.
// Only activity that is already visible to this account is recorded:
// authored messages and reactions, never the private online status.
void trackUser(not_null<UserData*> user);

// Whether we already have an observation record for this user.
[[nodiscard]] bool hasState(not_null<UserData*> user);

// Whether the public-activity clock should be shown for this user.
[[nodiscard]] bool shouldShowClock(not_null<UserData*> user);

// Text for the clock tooltip, e.g. "Последняя активность: сегодня в 4:00
// (по сообщению)".
[[nodiscard]] QString tooltipText(not_null<UserData*> user);

// Fires the target user's full PeerId value whenever a record changes.
[[nodiscard]] rpl::producer<ID> changes();

} // namespace OnlineMonitoring
