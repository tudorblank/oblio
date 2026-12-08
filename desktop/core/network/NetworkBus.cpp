// SPDX-License-Identifier: GPL-3.0-or-later
#include "NetworkBus.h"

#include <QDBusPendingCallWatcher>
#include <QLoggingCategory>

using namespace Qt::StringLiterals;

namespace Oblio::Core::Net {

Q_STATIC_LOGGING_CATEGORY(lcBus, "oblio.core.network", QtWarningMsg)

namespace {

QString uniqueName(quintptr self)
{
    return u"oblio-network-%1"_s.arg(self, 0, 16);
}

QDBusConnection open(const QString &name, const QString &testAddress)
{
    if (!testAddress.isEmpty()) {
        qCWarning(lcBus) << "on the test bus" << testAddress << "(OBLIO_NETWORK_BUS), not the system bus";
        return QDBusConnection::connectToBus(testAddress, name);
    }
    return QDBusConnection::connectToBus(QDBusConnection::SystemBus, name);
}

} // namespace

NetworkBus::NetworkBus()
    : m_name(uniqueName(reinterpret_cast<quintptr>(this)))
    , m_testAddress(qEnvironmentVariable("OBLIO_NETWORK_BUS"))
    , m_connection(m_name)
{
    m_connection = open(m_name, m_testAddress);
    if (!m_connection.isConnected()) {
        qCWarning(lcBus) << "no D-Bus connection:" << m_connection.lastError().message();
    }
}

NetworkBus::~NetworkBus()
{
    QDBusConnection::disconnectFromBus(m_name);
}

void call(const QDBusConnection &bus, QDBusMessage call, QObject *context, Reply done, int timeoutMs)
{
    call.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, timeoutMs), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context,
                     [done = std::move(done)](QDBusPendingCallWatcher *self) {
                         self->deleteLater();
                         done(self->reply());
                     });
}

} // namespace Oblio::Core::Net
