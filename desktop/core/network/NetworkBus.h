// SPDX-License-Identifier: GPL-3.0-or-later
// NetworkBus (internal to network/): the one D-Bus connection of a Connectivity, and the async call helper.
// Owns: its own connection to the system bus (not the process-wide one), so iwd ties the agents registered through it
// to it and drops them when it closes: a reload's old instance takes its agents with it, nothing is shared between
// engines. Closed in the destructor, which must run after everything that used the connection is gone.
// Test only: OBLIO_NETWORK_BUS=<address> puts it on that bus instead (read once per instance, logged as a warning);
// never set in a session.
// Fails: no bus -> connected() false, a warning in oblio.core.network; every call then answers with an error.
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QString>

#include <functional>

namespace Oblio::Core::Net {

class NetworkBus
{
public:
    NetworkBus();
    ~NetworkBus();
    NetworkBus(const NetworkBus &) = delete;
    NetworkBus &operator=(const NetworkBus &) = delete;
    NetworkBus(NetworkBus &&) = delete;
    NetworkBus &operator=(NetworkBus &&) = delete;

    [[nodiscard]] QDBusConnection connection() const { return m_connection; }
    [[nodiscard]] bool connected() const { return m_connection.isConnected(); }
    // the test bus's address; empty on the system bus
    [[nodiscard]] QString testAddress() const { return m_testAddress; }

private:
    QString m_name;
    QString m_testAddress;
    QDBusConnection m_connection;
};

// the reply (an ErrorMessage on failure); runs on the GUI thread, never after context is destroyed
using Reply = std::function<void(const QDBusMessage &reply)>;

// sends call without waiting and without starting the service if it isn't running (D-Bus activation would start iwd
// or networkd from the shell); timeoutMs -1 = QtDBus's default (25 s)
void call(const QDBusConnection &bus, QDBusMessage call, QObject *context, Reply done, int timeoutMs = -1);

} // namespace Oblio::Core::Net
