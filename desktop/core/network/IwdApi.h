// SPDX-License-Identifier: GPL-3.0-or-later
// iwd's D-Bus names (doc/*-api.txt in iwd's source; checked against iwd 3.12's introspection), in one place.
#pragma once

#include <QLatin1StringView>

namespace Oblio::Core::Net::IwdApi {

using namespace Qt::StringLiterals;

inline constexpr QLatin1StringView Service = "net.connman.iwd"_L1;
inline constexpr QLatin1StringView Root = "/net/connman/iwd"_L1;
inline constexpr QLatin1StringView AgentManager = "net.connman.iwd.AgentManager"_L1;
inline constexpr QLatin1StringView Device = "net.connman.iwd.Device"_L1;
inline constexpr QLatin1StringView Station = "net.connman.iwd.Station"_L1;
inline constexpr QLatin1StringView Network = "net.connman.iwd.Network"_L1;
inline constexpr QLatin1StringView KnownNetwork = "net.connman.iwd.KnownNetwork"_L1;
inline constexpr QLatin1StringView ObjectManager = "org.freedesktop.DBus.ObjectManager"_L1;
inline constexpr QLatin1StringView Properties = "org.freedesktop.DBus.Properties"_L1;
// where Oblio's agents live on its own connection
inline constexpr QLatin1StringView AgentPath = "/oblio/network/agent"_L1;
inline constexpr QLatin1StringView SignalAgentPath = "/oblio/network/signal"_L1;

// errors
inline constexpr QLatin1StringView AlreadyExists = "net.connman.iwd.AlreadyExists"_L1;
inline constexpr QLatin1StringView Busy = "net.connman.iwd.Busy"_L1;
inline constexpr QLatin1StringView NotConnected = "net.connman.iwd.NotConnected"_L1;
inline constexpr QLatin1StringView AgentCanceled = "net.connman.iwd.Agent.Error.Canceled"_L1;
inline constexpr QLatin1StringView NoService = "org.freedesktop.DBus.Error.ServiceUnknown"_L1;
// Oblio's own, for a read-only instance's refused calls
inline constexpr QLatin1StringView ReadOnly = "org.oblio.Error.ReadOnly"_L1;

} // namespace Oblio::Core::Net::IwdApi
