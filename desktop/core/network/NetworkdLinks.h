// SPDX-License-Identifier: GPL-3.0-or-later
// NetworkdLinks (internal to network/): systemd-networkd's links, for the cable and for "online".
// Owns: the link list (Manager.ListLinks), each link's type (Link.Describe, once) and states (GetAll, then
// PropertiesChanged on any link path); networkd's bus name watch. networkd has no signal for a link that comes or goes,
// but its Manager's aggregate state changes with them: a Manager PropertiesChanged (or a change from a link not yet
// known) lists the links again. No timers, no processes; never starts networkd.
// Exposes: cable (an ethernet link with a carrier or routable), wired (an ethernet link routable), routable(ifname),
// knows(ifname).
// Fails: networkd absent or a call failing -> no links (cable and wired false), a warning in oblio.core.network.
#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QString>

namespace Oblio::Core::Net {

class NetworkdLinks : public QObject
{
    Q_OBJECT

public:
    NetworkdLinks(const QDBusConnection &bus, QObject *parent);

    [[nodiscard]] bool cable() const;
    [[nodiscard]] bool wired() const;
    [[nodiscard]] bool knows(const QString &ifname) const;
    [[nodiscard]] bool routable(const QString &ifname) const;

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void onPropertiesChanged(const QDBusMessage &message);

private:
    struct Link {
        QString name;
        QString type; // networkd's: ether, wlan, loopback, bridge... empty until Describe answered
        QString operational;
        QString carrier;
    };

    void setOwner(const QString &owner);
    void list();
    void describe(const QString &path);
    void readStates(const QString &path);

    QDBusConnection m_bus;
    QString m_owner;
    bool m_ownerSeen = false;
    quint64 m_generation = 0;
    bool m_listing = false;
    bool m_listAgain = false;
    QHash<QString, Link> m_links; // by object path
};

} // namespace Oblio::Core::Net
