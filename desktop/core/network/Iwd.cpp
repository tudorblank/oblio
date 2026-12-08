// SPDX-License-Identifier: GPL-3.0-or-later
#include "Iwd.h"

#include "IwdApi.h"
#include "NetworkBus.h"

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QLoggingCategory>
#include <QMap>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Oblio::Core::Net {

Q_STATIC_LOGGING_CATEGORY(lcIwd, "oblio.core.network", QtWarningMsg)

namespace {

namespace Api = IwdApi;
using Api::AgentManager, Api::Device, Api::Station, Api::Network, Api::KnownNetwork, Api::ObjectManager;
using Api::Properties;

using RawInterfaces = QMap<QString, QVariantMap>;
using RawObjects = QMap<QDBusObjectPath, RawInterfaces>;

// values Oblio never reads that come as nested D-Bus data (arrays of paths...) are left out: they would keep the
// whole message alive
QVariantMap plain(const QVariantMap &values)
{
    QVariantMap out;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (it.value().metaType() != QMetaType::fromType<QDBusArgument>()) {
            out.insert(it.key(), it.value());
        }
    }
    return out;
}

Iwd::Interfaces interfacesFrom(const RawInterfaces &raw)
{
    Iwd::Interfaces out;
    for (auto it = raw.cbegin(); it != raw.cend(); ++it) {
        out.insert(it.key(), plain(it.value()));
    }
    return out;
}

QString pathOf(const QVariant &value)
{
    return value.value<QDBusObjectPath>().path();
}

bool active(const QString &state)
{
    return state == u"connected"_s || state == u"connecting"_s || state == u"roaming"_s;
}

QList<Iwd::Ranked> rankedFrom(const QVariant &value)
{
    QList<Iwd::Ranked> out;
    const auto arg = value.value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        QDBusObjectPath path;
        qint16 signal = 0;
        arg.beginStructure();
        arg >> path >> signal;
        arg.endStructure();
        out.append({path.path(), signal});
    }
    arg.endArray();
    return out;
}

} // namespace

Iwd::Iwd(QDBusConnection bus, Mode mode, QObject *parent)
    : QObject(parent)
    , m_bus(std::move(bus))
    , m_mode(mode)
{
    m_signalRetry.setSingleShot(true);
    m_signalRetry.setInterval(kSignalRetryMs);
    connect(&m_signalRetry, &QTimer::timeout, this, &Iwd::ensureSignalAgent);
    if (!m_bus.isConnected()) {
        return;
    }
    if (m_mode == Mode::Full) {
        m_agent = new PassphraseAgent(m_bus, this);
        m_signalAgent = new SignalLevelAgent(this);
        if (!m_bus.registerObject(Api::AgentPath, m_agent, QDBusConnection::ExportScriptableSlots)
            || !m_bus.registerObject(Api::SignalAgentPath, m_signalAgent, QDBusConnection::ExportScriptableSlots)) {
            qCWarning(lcIwd) << "can't export the iwd agents:" << m_bus.lastError().message();
        }
        connect(m_agent, &PassphraseAgent::released, this, [this] {
            m_agentRegistered = false;
            qCWarning(lcIwd) << "iwd released the agent";
        });
        connect(m_signalAgent, &SignalLevelAgent::levelChanged, this, [this](const QString &device, int level) {
            if (device == m_station && level != m_level) {
                m_level = level;
                Q_EMIT changed();
            }
        });
        connect(m_signalAgent, &SignalLevelAgent::released, this, [this](const QString &device) {
            if (device == m_signalStation) {
                m_signalStation.clear();
                m_level = -1;
                Q_EMIT changed();
            }
        });
    }
    // signals first, then the snapshot: nothing between the two is missed
    m_bus.connect(Api::Service, u"/"_s, ObjectManager, u"InterfacesAdded"_s, this,
                  SLOT(onInterfacesAdded(QDBusMessage)));
    m_bus.connect(Api::Service, u"/"_s, ObjectManager, u"InterfacesRemoved"_s, this,
                  SLOT(onInterfacesRemoved(QDBusMessage)));
    m_bus.connect(Api::Service, QString(), Properties, u"PropertiesChanged"_s, this,
                  SLOT(onPropertiesChanged(QDBusMessage)));
    auto *watcher = new QDBusServiceWatcher(Api::Service, m_bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
                m_ownerSeen = true;
                setOwner(owner);
            });
    QDBusMessage ask = QDBusMessage::createMethodCall(u"org.freedesktop.DBus"_s, u"/org/freedesktop/DBus"_s,
                                                      u"org.freedesktop.DBus"_s, u"GetNameOwner"_s);
    ask << Api::Service;
    call(m_bus, ask, this, [this](const QDBusMessage &reply) {
        if (m_ownerSeen) {
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qCWarning(lcIwd) << "iwd is not running:" << reply.errorMessage();
            return;
        }
        setOwner(reply.arguments().value(0).toString());
    });
}

QVariant Iwd::property(const QString &path, const QString &iface, const QString &name) const
{
    const auto object = m_objects.constFind(path);
    if (object == m_objects.cend()) {
        return {};
    }
    const auto values = object->constFind(iface);
    return values == object->cend() ? QVariant() : values->value(name);
}

bool Iwd::has(const QString &path, const QString &iface) const
{
    const auto object = m_objects.constFind(path);
    return object != m_objects.cend() && object->contains(iface);
}

QStringList Iwd::networksOf(const QString &device) const
{
    QStringList out;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        const auto network = it->constFind(Network);
        if (network != it->cend() && pathOf(network->value(u"Device"_s)) == device) {
            out.append(it.key());
        }
    }
    return out;
}

void Iwd::setOwner(const QString &owner)
{
    if (owner == m_owner) {
        return;
    }
    m_owner = owner;
    ++m_generation;
    clear();
    if (m_agent != nullptr) {
        m_agent->setIwd(owner);
        m_signalAgent->setIwd(owner);
    }
    if (!owner.isEmpty()) {
        sync();
    } else {
        qCWarning(lcIwd) << "iwd went away";
    }
}

void Iwd::clear()
{
    const bool was = m_synced;
    m_synced = false;
    m_objects.clear();
    m_station.clear();
    m_ranked.clear();
    m_ranking = false;
    m_rankAgain = false;
    m_level = -1;
    m_agentRegistered = false;
    m_signalStation.clear();
    m_signalRegistering = false;
    m_signalRetry.stop();
    m_signalTries = 0;
    if (m_agent != nullptr) {
        m_agent->refuse();
    }
    if (was) {
        Q_EMIT presentChanged();
        Q_EMIT changed();
    }
}

void Iwd::sync()
{
    const quint64 generation = m_generation;
    const QDBusMessage ask = QDBusMessage::createMethodCall(m_owner, u"/"_s, ObjectManager, u"GetManagedObjects"_s);
    call(m_bus, ask, this, [this, generation](const QDBusMessage &reply) {
        if (generation != m_generation) {
            return;
        }
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qCWarning(lcIwd) << "can't read iwd's objects:" << reply.errorMessage();
            return;
        }
        const auto raw = qdbus_cast<RawObjects>(reply.arguments().value(0));
        m_objects.clear();
        for (auto it = raw.cbegin(); it != raw.cend(); ++it) {
            m_objects.insert(it.key().path(), interfacesFrom(it.value()));
        }
        m_synced = true;
        registerAgent();
        pickStation();
        Q_EMIT presentChanged();
        Q_EMIT changed();
        rank();
    });
}

bool Iwd::fromIwd(const QDBusMessage &message) const
{
    return m_synced && message.service() == m_owner;
}

void Iwd::onInterfacesAdded(const QDBusMessage &message)
{
    const QVariantList args = message.arguments();
    if (!fromIwd(message) || args.size() < 2) {
        return;
    }
    const QString path = qdbus_cast<QDBusObjectPath>(args.at(0)).path();
    const Interfaces added = interfacesFrom(qdbus_cast<RawInterfaces>(args.at(1)));
    auto object = m_objects.find(path);
    if (object == m_objects.end()) {
        object = m_objects.insert(path, {});
    }
    for (auto it = added.cbegin(); it != added.cend(); ++it) {
        object->insert(it.key(), it.value());
    }
    const QString before = m_station;
    pickStation();
    if (added.contains(Station) && path == m_station && before == m_station) {
        ensureSignalAgent();
        rank();
    }
    Q_EMIT changed();
}

void Iwd::onInterfacesRemoved(const QDBusMessage &message)
{
    const QVariantList args = message.arguments();
    if (!fromIwd(message) || args.size() < 2) {
        return;
    }
    const QString path = qdbus_cast<QDBusObjectPath>(args.at(0)).path();
    const auto gone = qdbus_cast<QStringList>(args.at(1));
    const auto object = m_objects.find(path);
    if (object == m_objects.end()) {
        return;
    }
    for (const QString &iface : gone) {
        object->remove(iface);
    }
    if (object->isEmpty()) {
        m_objects.erase(object);
    }
    if (gone.contains(Network)) {
        m_ranked.removeIf([&path](const Ranked &ranked) { return ranked.first == path; });
    }
    if (gone.contains(Station) && path == m_signalStation) {
        // iwd dropped the signal agent with the station
        m_signalStation.clear();
        m_level = -1;
    }
    const QString before = m_station;
    pickStation();
    if (gone.contains(Station) && path == m_station && before == m_station) {
        m_ranked.clear();
    }
    Q_EMIT changed();
}

void Iwd::onPropertiesChanged(const QDBusMessage &message)
{
    const QVariantList args = message.arguments();
    if (!fromIwd(message) || args.size() < 3) {
        return;
    }
    const QString path = message.path();
    const QString iface = args.at(0).toString();
    const auto object = m_objects.find(path);
    if (object == m_objects.end() || !object->contains(iface)) {
        return;
    }
    QVariantMap &values = object->find(iface).value();
    const bool wasScanning = values.value(u"Scanning"_s).toBool();
    const QString wasConnected = pathOf(values.value(u"ConnectedNetwork"_s));
    const QVariantMap changes = plain(qdbus_cast<QVariantMap>(args.at(1)));
    for (auto it = changes.cbegin(); it != changes.cend(); ++it) {
        values.insert(it.key(), it.value());
    }
    const auto invalidated = qdbus_cast<QStringList>(args.at(2));
    for (const QString &name : invalidated) {
        values.remove(name);
    }
    if (iface == Station || iface == Device) {
        const QString before = m_station;
        pickStation();
        if (iface == Station && path == m_station && before == m_station) {
            if (pathOf(values.value(u"ConnectedNetwork"_s)) != wasConnected) {
                m_level = -1;
                rank();
            } else if (wasScanning && !values.value(u"Scanning"_s).toBool()) {
                rank();
            }
        }
    }
    Q_EMIT changed();
}

void Iwd::pickStation()
{
    QStringList devices;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        if (it->contains(Device)) {
            devices.append(it.key());
        }
    }
    std::ranges::sort(devices);
    QString pick;
    for (const QString &device : std::as_const(devices)) {
        if (active(property(device, Station, u"State"_s).toString())) {
            pick = device;
            break;
        }
    }
    if (pick.isEmpty()) {
        const auto powered = std::ranges::find_if(devices, [this](const QString &device) { return has(device, Station); });
        pick = powered != devices.cend() ? *powered : devices.value(0);
    }
    if (pick == m_station) {
        return;
    }
    m_station = std::move(pick);
    m_ranked.clear();
    m_level = -1;
    ensureSignalAgent();
    rank();
}

void Iwd::rank()
{
    if (!m_synced || !has(m_station, Station)) {
        m_ranked.clear();
        return;
    }
    if (m_ranking) {
        m_rankAgain = true;
        return;
    }
    m_ranking = true;
    const quint64 generation = m_generation;
    const QString station = m_station;
    const QDBusMessage ask = QDBusMessage::createMethodCall(m_owner, station, Station, u"GetOrderedNetworks"_s);
    call(m_bus, ask, this, [this, generation, station](const QDBusMessage &reply) {
        if (generation != m_generation) {
            return;
        }
        m_ranking = false;
        if (reply.type() != QDBusMessage::ReplyMessage) {
            qCWarning(lcIwd) << "can't list the networks in range:" << reply.errorMessage();
        } else if (station == m_station) {
            m_ranked = rankedFrom(reply.arguments().value(0));
            Q_EMIT changed();
        }
        if (m_rankAgain) {
            m_rankAgain = false;
            rank();
        }
    });
}

void Iwd::registerAgent()
{
    if (m_mode != Mode::Full || m_agentRegistered) {
        return;
    }
    const quint64 generation = m_generation;
    request(Api::Root, AgentManager, u"RegisterAgent"_s, {QVariant::fromValue(QDBusObjectPath(Api::AgentPath))},
            [this, generation](const QString &error) {
                if (generation != m_generation) {
                    return;
                }
                if (error.isEmpty() || error == Api::AlreadyExists) {
                    m_agentRegistered = true;
                } else {
                    qCWarning(lcIwd) << "iwd refused the agent:" << error;
                }
            });
}

void Iwd::ensureSignalAgent()
{
    if (m_mode != Mode::Full || !m_synced || m_signalRegistering) {
        return;
    }
    const QString want = has(m_station, Station) ? m_station : QString();
    if (m_signalStation == want) {
        return;
    }
    if (!m_signalStation.isEmpty()) {
        request(m_signalStation, Station, u"UnregisterSignalLevelAgent"_s,
                {QVariant::fromValue(QDBusObjectPath(Api::SignalAgentPath))}, [](const QString &error) {
                    if (!error.isEmpty()) {
                        qCWarning(lcIwd) << "can't unregister the signal agent:" << error;
                    }
                });
        m_signalStation.clear();
    }
    if (want.isEmpty()) {
        return;
    }
    QDBusArgument levels;
    levels.beginArray(QMetaType::fromType<qint16>());
    for (const int dbm : kThresholdsDbm) {
        levels << static_cast<qint16>(dbm);
    }
    levels.endArray();
    m_signalRegistering = true;
    const quint64 generation = m_generation;
    request(want, Station, u"RegisterSignalLevelAgent"_s,
            {QVariant::fromValue(QDBusObjectPath(Api::SignalAgentPath)), QVariant::fromValue(levels)},
            [this, generation, want](const QString &error) {
                if (generation != m_generation) {
                    return;
                }
                m_signalRegistering = false;
                if (error.isEmpty()) {
                    m_signalStation = want;
                    m_signalTries = 0;
                } else if (error == Api::AlreadyExists && m_signalTries < kSignalRetries) {
                    // another client holds it (or our previous engine, not yet seen gone by iwd)
                    ++m_signalTries;
                    m_signalRetry.start();
                    return;
                } else {
                    qCWarning(lcIwd) << "no signal-level agent (strength from scans only):" << error;
                    return;
                }
                ensureSignalAgent();
            });
}

void Iwd::request(const QString &path, const QString &iface, const QString &method, const QVariantList &args,
                  Done done, int timeoutMs)
{
    if (m_owner.isEmpty() || !m_bus.isConnected()) {
        done(Api::NoService);
        return;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(m_owner, path, iface, method);
    message.setArguments(args);
    call(
        m_bus, message, this,
        [done = std::move(done)](const QDBusMessage &reply) {
            done(reply.type() == QDBusMessage::ErrorMessage ? reply.errorName() : QString());
        },
        timeoutMs);
}

void Iwd::connectNetwork(const QString &network, Done done)
{
    if (m_mode == Mode::ReadOnly) {
        done(Api::ReadOnly);
        return;
    }
    request(network, Network, u"Connect"_s, {}, std::move(done), kConnectCallMs);
}

void Iwd::connectHidden(const QString &ssid, Done done)
{
    if (m_mode == Mode::ReadOnly) {
        done(Api::ReadOnly);
        return;
    }
    request(m_station, Station, u"ConnectHiddenNetwork"_s, {ssid}, std::move(done), kConnectCallMs);
}

void Iwd::disconnectStation(Done done)
{
    if (m_mode == Mode::ReadOnly) {
        done(Api::ReadOnly);
        return;
    }
    request(m_station, Station, u"Disconnect"_s, {}, std::move(done));
}

void Iwd::forget(const QString &known, Done done)
{
    if (m_mode == Mode::ReadOnly) {
        done(Api::ReadOnly);
        return;
    }
    request(known, KnownNetwork, u"Forget"_s, {}, std::move(done));
}

void Iwd::setPowered(bool on, Done done)
{
    if (m_mode == Mode::ReadOnly) {
        done(Api::ReadOnly);
        return;
    }
    request(m_station, Properties, u"Set"_s, {Device, u"Powered"_s, QVariant::fromValue(QDBusVariant(on))},
            std::move(done));
}

void Iwd::scan(Done done)
{
    if (m_mode == Mode::ReadOnly) {
        done(Api::ReadOnly);
        return;
    }
    request(m_station, Station, u"Scan"_s, {}, std::move(done));
}

} // namespace Oblio::Core::Net
