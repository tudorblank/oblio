// SPDX-License-Identifier: GPL-3.0-or-later
#include "NetworkdLinks.h"

#include "NetworkBus.h"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Oblio::Core::Net {

Q_STATIC_LOGGING_CATEGORY(lcLinks, "oblio.core.network", QtWarningMsg)

namespace {

constexpr QLatin1StringView kService = "org.freedesktop.network1"_L1;
constexpr QLatin1StringView kManagerPath = "/org/freedesktop/network1"_L1;
constexpr QLatin1StringView kManager = "org.freedesktop.network1.Manager"_L1;
constexpr QLatin1StringView kLink = "org.freedesktop.network1.Link"_L1;
constexpr QLatin1StringView kProperties = "org.freedesktop.DBus.Properties"_L1;
constexpr QLatin1StringView kEther = "ether"_L1;

} // namespace

NetworkdLinks::NetworkdLinks(const QDBusConnection &bus, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
{
    if (!m_bus.isConnected()) {
        return;
    }
    m_bus.connect(kService, QString(), kProperties, u"PropertiesChanged"_s, this,
                  SLOT(onPropertiesChanged(QDBusMessage)));
    auto *watcher = new QDBusServiceWatcher(kService, m_bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                m_ownerSeen = true;
                setOwner(owner);
            });
    QDBusMessage ask = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s,
                                                      u"org.freedesktop.DBus"_s, u"GetNameOwner"_s);
    ask << kService;
    call(m_bus, ask, this, [this](const QDBusMessage &reply) {
        if (m_ownerSeen) {
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qCWarning(lcLinks) << "systemd-networkd is not running:" << reply.errorMessage();
            return;
        }
        setOwner(reply.arguments().value(0).toString());
    });
}

bool NetworkdLinks::cable() const
{
    return std::any_of(m_links.cbegin(), m_links.cend(), [](const Link &link) {
        return link.type == kEther && (link.carrier == u"carrier"_s || link.operational == u"routable"_s);
    });
}

bool NetworkdLinks::wired() const
{
    return std::any_of(m_links.cbegin(), m_links.cend(),
                       [](const Link &link) { return link.type == kEther && link.operational == u"routable"_s; });
}

bool NetworkdLinks::knows(const QString &ifname) const
{
    return std::any_of(m_links.cbegin(), m_links.cend(),
                       [&ifname](const Link &link) { return link.name == ifname && !link.operational.isEmpty(); });
}

bool NetworkdLinks::routable(const QString &ifname) const
{
    return std::any_of(m_links.cbegin(), m_links.cend(), [&ifname](const Link &link) {
        return link.name == ifname && link.operational == u"routable"_s;
    });
}

void NetworkdLinks::setOwner(const QString &owner)
{
    if (owner == m_owner) {
        return;
    }
    m_owner = owner;
    ++m_generation;
    m_listing = false;
    m_listAgain = false;
    const bool had = !m_links.isEmpty();
    m_links.clear();
    if (had) {
        Q_EMIT changed();
    }
    if (!owner.isEmpty()) {
        list();
    }
}

void NetworkdLinks::list()
{
    if (m_owner.isEmpty()) {
        return;
    }
    if (m_listing) {
        m_listAgain = true;
        return;
    }
    m_listing = true;
    const quint64 generation = m_generation;
    const QDBusMessage ask = QDBusMessage::createMethodCall(m_owner, kManagerPath, kManager, u"ListLinks"_s);
    call(m_bus, ask, this, [this, generation](const QDBusMessage &reply) {
        if (generation != m_generation) {
            return;
        }
        m_listing = false;
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qCWarning(lcLinks) << "can't list networkd's links:" << reply.errorMessage();
        } else {
            QSet<QString> seen;
            const auto arg = reply.arguments().value(0).value<QDBusArgument>();
            arg.beginArray();
            while (!arg.atEnd()) {
                int index = 0;
                QString name;
                QDBusObjectPath path;
                arg.beginStructure();
                arg >> index >> name >> path;
                arg.endStructure();
                seen.insert(path.path());
                if (!m_links.contains(path.path())) {
                    m_links.insert(path.path(), Link{name, {}, {}, {}});
                    describe(path.path());
                    readStates(path.path());
                }
            }
            arg.endArray();
            const auto before = m_links.size();
            m_links.removeIf([&seen](const QHash<QString, Link>::iterator &it) { return !seen.contains(it.key()); });
            if (m_links.size() != before) {
                Q_EMIT changed();
            }
        }
        if (m_listAgain) {
            m_listAgain = false;
            list();
        }
    });
}

void NetworkdLinks::describe(const QString &path)
{
    const quint64 generation = m_generation;
    const QDBusMessage ask = QDBusMessage::createMethodCall(m_owner, path, kLink, u"Describe"_s);
    call(m_bus, ask, this, [this, generation, path](const QDBusMessage &reply) {
        const auto link = m_links.find(path);
        if (generation != m_generation || link == m_links.end()) {
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qCWarning(lcLinks) << "can't describe link" << link->name << reply.errorMessage();
            return;
        }
        const QJsonObject about = QJsonDocument::fromJson(reply.arguments().value(0).toString().toUtf8()).object();
        link->type = about.value(u"Type"_s).toString();
        Q_EMIT changed();
    });
}

void NetworkdLinks::readStates(const QString &path)
{
    const quint64 generation = m_generation;
    QDBusMessage ask = QDBusMessage::createMethodCall(m_owner, path, kProperties, u"GetAll"_s);
    ask << kLink;
    call(m_bus, ask, this, [this, generation, path](const QDBusMessage &reply) {
        const auto link = m_links.find(path);
        if (generation != m_generation || link == m_links.end()) {
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qCWarning(lcLinks) << "can't read link" << link->name << reply.errorMessage();
            return;
        }
        const auto values = qdbus_cast<QVariantMap>(reply.arguments().value(0));
        link->operational = values.value(u"OperationalState"_s).toString();
        link->carrier = values.value(u"CarrierState"_s).toString();
        Q_EMIT changed();
    });
}

void NetworkdLinks::onPropertiesChanged(const QDBusMessage &message)
{
    const QVariantList args = message.arguments();
    if (m_owner.isEmpty() || message.service() != m_owner || args.size() < 2) {
        return;
    }
    const QString iface = args.at(0).toString();
    if (iface == kManager) {
        list();
        return;
    }
    if (iface != kLink) {
        return;
    }
    const auto link = m_links.find(message.path());
    if (link == m_links.end()) {
        list();
        return;
    }
    const auto values = qdbus_cast<QVariantMap>(args.at(1));
    bool any = false;
    if (values.contains(u"OperationalState"_s)) {
        link->operational = values.value(u"OperationalState"_s).toString();
        any = true;
    }
    if (values.contains(u"CarrierState"_s)) {
        link->carrier = values.value(u"CarrierState"_s).toString();
        any = true;
    }
    if (any) {
        Q_EMIT changed();
    }
}

} // namespace Oblio::Core::Net
