// SPDX-License-Identifier: GPL-3.0-or-later
#include "Connectivity.h"

#include "Iwd.h"
#include "IwdApi.h"
#include "NetworkBus.h"
#include "NetworkdLinks.h"

#include <QDBusObjectPath>
#include <QLoggingCategory>
#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcNetwork, "oblio.core.network", QtWarningMsg)

namespace {

namespace Api = Net::IwdApi;
constexpr int kMaxBars = 4;
constexpr int kCentiDbm = 100; // iwd's signals are in 100ths of a dBm

QString pathOf(const QVariant &value)
{
    return value.value<QDBusObjectPath>().path();
}

template<typename T>
bool assign(T &field, const T &value)
{
    if (field == value) {
        return false;
    }
    field = value;
    return true;
}

} // namespace

Connectivity::Connectivity(QObject *parent)
    : QObject(parent)
    , m_bus(std::make_unique<Net::NetworkBus>())
    , m_model(new NetworkModel(this))
    , m_readOnly(qEnvironmentVariable("OBLIO_NETWORK_READONLY") == u"1"_s)
{
    if (m_readOnly) {
        qCWarning(lcNetwork) << "read-only (OBLIO_NETWORK_READONLY): every network action is refused";
    }
    m_iwd = std::make_unique<Net::Iwd>(m_bus->connection(),
                                       m_readOnly ? Net::Iwd::Mode::ReadOnly : Net::Iwd::Mode::Full, nullptr);
    m_links = std::make_unique<Net::NetworkdLinks>(m_bus->connection(), nullptr);
    m_deadline.setSingleShot(true);
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        if (m_attempt.phase == Phase::NeedsPassword && m_iwd->agent() != nullptr) {
            m_iwd->agent()->refuse();
        }
        qCWarning(lcNetwork) << "no answer from iwd in time:" << m_attempt.phase;
        finish(m_attempt.id, Error::Timeout);
    });
    connect(m_iwd.get(), &Net::Iwd::changed, this, &Connectivity::refresh);
    connect(m_iwd.get(), &Net::Iwd::presentChanged, this, [this] {
        if (!m_iwd->present()) {
            finish(m_attempt.id, Error::Unavailable);
        }
    });
    connect(m_links.get(), &Net::NetworkdLinks::changed, this, &Connectivity::refresh);
    if (Net::PassphraseAgent *agent = m_iwd->agent()) {
        connect(agent, &Net::PassphraseAgent::requested, this, &Connectivity::onPassphraseRequested);
        connect(agent, &Net::PassphraseAgent::canceled, this, [this](const QString &reason) {
            // iwd stopped waiting; its answer to Connect follows and ends the attempt
            if (m_attempt.phase == Phase::NeedsPassword) {
                Q_UNUSED(reason)
                setPhase(Phase::Connecting, m_deadlines.connectMs);
            }
        });
    }
    refresh();
}

Connectivity::~Connectivity()
{
    wipePassword();
}

QString Connectivity::testBus() const
{
    return m_bus->testAddress();
}

bool Connectivity::agentRegistered() const
{
    return m_iwd->agentRegistered();
}

int Connectivity::bars(int signal)
{
    int bars = kMaxBars;
    for (const int dbm : Net::Iwd::kThresholdsDbm) {
        if (signal >= dbm * kCentiDbm) {
            return bars;
        }
        --bars;
    }
    return bars;
}

int Connectivity::barsForLevel(int level)
{
    return std::clamp(kMaxBars - level, 1, kMaxBars);
}

Connectivity::Error Connectivity::errorFor(const QString &dbusError, bool passwordGiven)
{
    if (dbusError.isEmpty()) {
        return Error::None;
    }
    const QString name = dbusError.section(u'.', -1);
    if (dbusError.startsWith(u"net.connman.iwd."_s)) {
        if (name == u"Failed"_s) {
            // iwd answers a failed handshake with Failed: after our password, that's a wrong password
            return passwordGiven ? Error::WrongPassword : Error::Failed;
        }
        if (name == u"InvalidFormat"_s) {
            return Error::InvalidPassword;
        }
        if (name == u"Aborted"_s || name == u"Canceled"_s) {
            return Error::Canceled;
        }
        if (name == u"Timeout"_s) {
            return Error::Timeout;
        }
        if (name == u"NotFound"_s || name == u"NotHidden"_s) {
            return Error::NotFound;
        }
        if (name == u"NotConfigured"_s || name == u"NotSupported"_s || name == u"NotImplemented"_s) {
            return Error::NotSupported;
        }
        if (name == u"Busy"_s || name == u"InProgress"_s) {
            return Error::Busy;
        }
        if (name == u"PermissionDenied"_s) {
            return Error::PermissionDenied;
        }
        if (name == u"NotConnected"_s) {
            return Error::None;
        }
        return Error::Failed;
    }
    if (name == u"AccessDenied"_s) {
        return Error::PermissionDenied;
    }
    if (name == u"NoReply"_s || name == u"Timeout"_s) {
        return Error::Timeout;
    }
    if (name == u"ServiceUnknown"_s || name == u"NameHasNoOwner"_s || name == u"Disconnected"_s
        || name == u"UnknownObject"_s) {
        return Error::Unavailable;
    }
    if (dbusError == Api::ReadOnly) {
        return Error::ReadOnly;
    }
    return Error::Failed;
}

QString Connectivity::nameOf(const QString &path) const
{
    return m_iwd->property(path, Api::Network, u"Name"_s).toString();
}

void Connectivity::refresh()
{
    const QString station = m_iwd->present() ? m_iwd->station() : QString();
    auto prop = [this](const QString &path, QLatin1StringView iface, const QString &name) {
        return m_iwd->property(path, iface, name);
    };
    QString device;
    bool powered = false;
    WifiState state = WifiState::NoDevice;
    bool scanning = false;
    QString connectedPath;
    if (!station.isEmpty()) {
        device = prop(station, Api::Device, u"Name"_s).toString();
        powered = prop(station, Api::Device, u"Powered"_s).toBool();
        const QString iwdState = prop(station, Api::Station, u"State"_s).toString();
        state = !powered                                                       ? WifiState::Off
            : (iwdState == u"connected"_s || iwdState == u"roaming"_s)       ? WifiState::Connected
            : iwdState == u"connecting"_s                                    ? WifiState::Connecting
                                                                             : WifiState::Disconnected;
        scanning = prop(station, Api::Station, u"Scanning"_s).toBool();
        connectedPath = pathOf(prop(station, Api::Station, u"ConnectedNetwork"_s));
    }
    const bool connected = state == WifiState::Connected;

    QList<NetworkModel::Row> rows;
    QSet<QString> seen;
    int rankedStrength = 0;
    if (m_iwd->has(station, Api::Station)) {
        for (const auto &[path, signal] : m_iwd->ranked()) {
            if (seen.contains(path) || pathOf(prop(path, Api::Network, u"Device"_s)) != station) {
                continue;
            }
            seen.insert(path);
            rows.append({path, nameOf(path), NetworkModel::securityOf(prop(path, Api::Network, u"Type"_s).toString()),
                         bars(signal), !pathOf(prop(path, Api::Network, u"KnownNetwork"_s)).isEmpty(),
                         prop(path, Api::Network, u"Connected"_s).toBool()});
            if (path == connectedPath) {
                rankedStrength = rows.constLast().strength;
            }
        }
        // connected before any scan ranked it: shown first
        if (connected && !seen.contains(connectedPath) && m_iwd->has(connectedPath, Api::Network)) {
            rows.prepend({connectedPath, nameOf(connectedPath),
                          NetworkModel::securityOf(prop(connectedPath, Api::Network, u"Type"_s).toString()), 0,
                          !pathOf(prop(connectedPath, Api::Network, u"KnownNetwork"_s)).isEmpty(), true});
        }
    }
    const int level = m_iwd->signalLevel();
    const int strength = !connected ? 0 : level >= 0 ? barsForLevel(level) : std::max(rankedStrength, 1);
    for (NetworkModel::Row &row : rows) {
        if (row.path == connectedPath && connected) {
            row.strength = strength;
        }
    }
    m_model->apply(rows);

    const bool wired = m_links->wired();
    const bool online = wired || (connected && (!m_links->knows(device) || m_links->routable(device)));
    if (assign(m_available, m_iwd->present())) {
        Q_EMIT availableChanged();
    }
    if (assign(m_device, device)) {
        Q_EMIT deviceChanged();
    }
    if (assign(m_powered, powered)) {
        Q_EMIT poweredChanged();
    }
    if (assign(m_wifiState, state)) {
        Q_EMIT wifiStateChanged();
    }
    if (assign(m_scanning, scanning)) {
        Q_EMIT scanningChanged();
    }
    if (assign(m_connectedPath, connected ? connectedPath : QString())) {
        Q_EMIT connectedPathChanged();
    }
    if (assign(m_ssid, connected ? nameOf(connectedPath) : QString())) {
        Q_EMIT ssidChanged();
    }
    if (assign(m_strength, strength)) {
        Q_EMIT strengthChanged();
    }
    if (assign(m_cable, m_links->cable())) {
        Q_EMIT cableChanged();
    }
    if (assign(m_wired, wired)) {
        Q_EMIT wiredChanged();
    }
    if (assign(m_online, online)) {
        Q_EMIT onlineChanged();
    }
}

bool Connectivity::refuse(const QString &path, const QString &name)
{
    Error error = Error::None;
    if (m_readOnly) {
        qCWarning(lcNetwork) << "read-only: a network action was refused";
        error = Error::ReadOnly;
    } else if (!m_available) {
        error = Error::Unavailable;
    } else if (m_attempt.phase != Phase::Idle) {
        error = Error::Busy;
    } else if (m_iwd->station().isEmpty()) {
        error = Error::NoDevice;
    }
    if (error == Error::None) {
        return false;
    }
    Q_EMIT actionFailed(error, path, name);
    return true;
}

void Connectivity::begin(Phase phase, const QString &path, const QString &name, int deadlineMs)
{
    m_attempt = Attempt{++m_attempts, phase, path, name, {}, false, false};
    m_deadline.start(deadlineMs);
    Q_EMIT phaseChanged();
}

void Connectivity::setPhase(Phase phase, int deadlineMs)
{
    m_attempt.phase = phase;
    m_deadline.start(deadlineMs);
    Q_EMIT phaseChanged();
}

void Connectivity::finish(quint64 id, Error error)
{
    if (id != m_attempt.id || m_attempt.phase == Phase::Idle) {
        return;
    }
    const QString path = m_attempt.path;
    const QString name = m_attempt.name;
    wipePassword();
    m_deadline.stop();
    m_attempt = Attempt{m_attempt.id, Phase::Idle, {}, {}, {}, false, false};
    Q_EMIT phaseChanged();
    if (error != Error::None) {
        Q_EMIT actionFailed(error, path, name);
    }
}

void Connectivity::wipePassword()
{
    m_attempt.password.fill(QChar(u'\0'));
    m_attempt.password.clear();
}

void Connectivity::onPassphraseRequested(const QString &network)
{
    Net::PassphraseAgent *agent = m_iwd->agent();
    const bool ours = m_attempt.phase == Phase::Connecting
        && (network == m_attempt.path || (m_attempt.hidden && !m_attempt.answered));
    if (!ours) {
        qCWarning(lcNetwork) << "refused a password request Oblio didn't start";
        agent->refuse();
        return;
    }
    if (m_attempt.hidden && m_attempt.path != network) {
        m_attempt.path = network;
        Q_EMIT phaseChanged();
    }
    if (!m_attempt.password.isEmpty()) {
        m_attempt.answered = true;
        agent->answer(m_attempt.password);
        wipePassword();
        return;
    }
    setPhase(Phase::NeedsPassword, m_deadlines.passwordMs);
}

void Connectivity::scan()
{
    if (m_readOnly) {
        qCWarning(lcNetwork) << "read-only: a scan was refused";
        return;
    }
    if (!m_available || !m_powered || m_scanning) {
        return;
    }
    m_iwd->scan([](const QString &error) {
        if (!error.isEmpty() && error != Api::Busy) {
            qCWarning(lcNetwork) << "iwd refused a scan:" << error;
        }
    });
}

void Connectivity::connectNetwork(const QString &path, const QString &password)
{
    if (m_attempt.phase == Phase::NeedsPassword && path == m_attempt.path && m_iwd->agent() != nullptr) {
        if (password.isEmpty()) {
            return;
        }
        m_attempt.answered = true;
        m_iwd->agent()->answer(password);
        setPhase(Phase::Connecting, m_deadlines.connectMs);
        return;
    }
    const QString name = nameOf(path);
    if (refuse(path, name)) {
        return;
    }
    if (!m_iwd->has(path, Api::Network)) {
        Q_EMIT actionFailed(Error::NotFound, path, name);
        return;
    }
    begin(Phase::Connecting, path, name, m_deadlines.connectMs);
    m_attempt.password = password;
    const quint64 id = m_attempt.id;
    m_iwd->connectNetwork(path, [this, id](const QString &error) {
        if (id != m_attempt.id) {
            return;
        }
        const Error result = errorFor(error, m_attempt.answered);
        if (result == Error::Failed) {
            qCWarning(lcNetwork) << "connecting failed:" << error;
        }
        finish(id, result);
    });
}

void Connectivity::connectHidden(const QString &ssid, const QString &password)
{
    if (refuse(QString(), ssid)) {
        return;
    }
    if (ssid.isEmpty()) {
        Q_EMIT actionFailed(Error::NotFound, QString(), ssid);
        return;
    }
    begin(Phase::Connecting, QString(), ssid, m_deadlines.connectMs);
    m_attempt.hidden = true;
    m_attempt.password = password;
    const quint64 id = m_attempt.id;
    m_iwd->connectHidden(ssid, [this, id](const QString &error) {
        if (id != m_attempt.id) {
            return;
        }
        const Error result = errorFor(error, m_attempt.answered);
        if (result == Error::Failed) {
            qCWarning(lcNetwork) << "connecting to a hidden network failed:" << error;
        }
        finish(id, result);
    });
}

void Connectivity::cancelPassword()
{
    if (m_attempt.phase != Phase::NeedsPassword) {
        return;
    }
    m_iwd->agent()->refuse();
    finish(m_attempt.id, Error::Canceled);
}

void Connectivity::disconnectWifi()
{
    if (refuse(m_connectedPath, m_ssid)) {
        return;
    }
    begin(Phase::Disconnecting, m_connectedPath, m_ssid, m_deadlines.actionMs);
    const quint64 id = m_attempt.id;
    m_iwd->disconnectStation([this, id](const QString &error) {
        const Error result = errorFor(error, false);
        if (result == Error::Failed) {
            qCWarning(lcNetwork) << "disconnecting failed:" << error;
        }
        finish(id, result);
    });
}

void Connectivity::forget(const QString &path)
{
    const QString name = nameOf(path);
    if (refuse(path, name)) {
        return;
    }
    const QString known = pathOf(m_iwd->property(path, Api::Network, u"KnownNetwork"_s));
    if (known.isEmpty()) {
        Q_EMIT actionFailed(Error::NotFound, path, name);
        return;
    }
    begin(Phase::Forgetting, path, name, m_deadlines.actionMs);
    const quint64 id = m_attempt.id;
    m_iwd->forget(known, [this, id](const QString &error) {
        const Error result = errorFor(error, false);
        if (result == Error::Failed) {
            qCWarning(lcNetwork) << "forgetting failed:" << error;
        }
        finish(id, result);
    });
}

void Connectivity::setPowered(bool on)
{
    if (on == m_powered && m_wifiState != WifiState::NoDevice) {
        return;
    }
    if (refuse(QString(), m_device)) {
        return;
    }
    begin(Phase::Powering, QString(), m_device, m_deadlines.actionMs);
    const quint64 id = m_attempt.id;
    m_iwd->setPowered(on, [this, id](const QString &error) {
        const Error result = errorFor(error, false);
        if (result == Error::Failed) {
            qCWarning(lcNetwork) << "switching Wi-Fi failed:" << error;
        }
        finish(id, result);
    });
}

} // namespace Oblio::Core
