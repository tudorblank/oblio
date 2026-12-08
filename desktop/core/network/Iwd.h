// SPDX-License-Identifier: GPL-3.0-or-later
// Iwd (internal to network/): iwd's objects as iwd reports them, and the calls Connectivity makes.
// Owns: the object store (path -> interface -> properties) kept by ObjectManager InterfacesAdded/Removed and
// PropertiesChanged (any path); iwd's bus name watch (a restart re-reads everything and registers again); the
// station in use (`station()`: the connected or connecting one, else the first powered, else the first); its networks
// in range, strongest first (GetOrderedNetworks on sync, when a scan ends, when the connection or the station
// changes: one call in flight); the two agents (IwdAgents.h), registered with every new iwd; the signal-level agent on
// the station in use (AlreadyExists -> retried after kSignalRetryMs, up to kSignalRetries, else strength comes from
// the scan results alone).
// No timers but that retry; no polling, no processes. Never starts iwd (calls don't auto-start services).
// Read-only (tests against the real bus): only reads; no agents, no calls that change anything.
// Fails: a call's error arrives in its Done; bus errors while reading are warnings in oblio.core.network.
#pragma once

#include "IwdAgents.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

#include <array>
#include <functional>
#include <utility>

namespace Oblio::Core::Net {

class Iwd : public QObject
{
    Q_OBJECT

public:
    enum class Mode { Full, ReadOnly };
    using Interfaces = QHash<QString, QVariantMap>;
    // the error name is empty on success
    using Done = std::function<void(const QString &error)>;
    // a network in range: its object path and its signal in 100ths of a dBm
    using Ranked = std::pair<QString, int>;

    static constexpr int kSignalRetryMs = 500;
    static constexpr int kSignalRetries = 6;
    // the signal steps between 4, 3, 2 and 1 bars, in dBm (what the bar showed before oblio-core)
    static constexpr std::array<int, 3> kThresholdsDbm{-60, -67, -75};
    // Connect waits for the agent, and so for the user: longer than iwd's own agent timeout (120 s)
    static constexpr int kConnectCallMs = 150000;

    Iwd(const QDBusConnection &bus, Mode mode, QObject *parent);

    [[nodiscard]] bool present() const { return m_synced; }
    [[nodiscard]] QVariant property(const QString &path, const QString &iface, const QString &name) const;
    [[nodiscard]] bool has(const QString &path, const QString &iface) const;
    // device object path; empty when there is none
    [[nodiscard]] QString station() const { return m_station; }
    [[nodiscard]] const QList<Ranked> &ranked() const { return m_ranked; }
    // the station's signal-level index while the agent is registered and iwd told it one; -1 otherwise
    [[nodiscard]] int signalLevel() const { return m_level; }
    // the station's networks that iwd has objects for (in range now)
    [[nodiscard]] QStringList networksOf(const QString &device) const;
    [[nodiscard]] PassphraseAgent *agent() const { return m_agent; }
    [[nodiscard]] bool agentRegistered() const { return m_agentRegistered; }

    void connectNetwork(const QString &network, Done done);
    void connectHidden(const QString &ssid, Done done);
    void disconnectStation(Done done);
    void forget(const QString &known, Done done);
    void setPowered(bool on, Done done);
    void scan(Done done);

Q_SIGNALS:
    void presentChanged();
    // anything in the store or the ranking changed
    void changed();

private Q_SLOTS:
    void onInterfacesAdded(const QDBusMessage &message);
    void onInterfacesRemoved(const QDBusMessage &message);
    void onPropertiesChanged(const QDBusMessage &message);

private:
    void setOwner(const QString &owner);
    void sync();
    void clear();
    void pickStation();
    void rank();
    void registerAgent();
    void request(const QString &path, const QString &iface, const QString &method, const QVariantList &args,
                 Done done, int timeoutMs = -1);
    void ensureSignalAgent();
    [[nodiscard]] bool fromIwd(const QDBusMessage &message) const;

    QDBusConnection m_bus;
    Mode m_mode;
    QString m_owner;
    bool m_ownerSeen = false; // the watcher answered before GetNameOwner did
    quint64 m_generation = 0; // one per owner: a reply for an older iwd is dropped
    bool m_synced = false;
    QHash<QString, Interfaces> m_objects;
    QString m_station;
    QList<Ranked> m_ranked;
    bool m_ranking = false;
    bool m_rankAgain = false;
    int m_level = -1;
    PassphraseAgent *m_agent = nullptr;
    SignalLevelAgent *m_signalAgent = nullptr;
    bool m_agentRegistered = false;
    QString m_signalStation; // where the signal agent is registered
    bool m_signalRegistering = false;
    int m_signalTries = 0;
    QTimer m_signalRetry;
};

} // namespace Oblio::Core::Net
