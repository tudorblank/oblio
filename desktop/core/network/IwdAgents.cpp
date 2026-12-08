// SPDX-License-Identifier: GPL-3.0-or-later
#include "IwdAgents.h"

#include "IwdApi.h"

#include <QLoggingCategory>

using namespace Qt::StringLiterals;

namespace Oblio::Core::Net {

Q_STATIC_LOGGING_CATEGORY(lcAgent, "oblio.core.network", QtWarningMsg)

namespace {
const QLatin1StringView kCanceled = IwdApi::AgentCanceled;
} // namespace

PassphraseAgent::PassphraseAgent(QDBusConnection bus, QObject *parent)
    : QObject(parent)
    , m_bus(std::move(bus))
{
}

bool PassphraseAgent::fromIwd()
{
    if (!m_iwd.isEmpty() && message().service() == m_iwd) {
        return true;
    }
    qCWarning(lcAgent) << "refused an agent call from" << message().service() << "(not iwd)";
    sendErrorReply(QDBusError::AccessDenied, u"only iwd may ask"_s);
    return false;
}

QString PassphraseAgent::RequestPassphrase(const QDBusObjectPath &network)
{
    if (!fromIwd()) {
        return {};
    }
    setDelayedReply(true);
    if (m_holding) {
        // iwd asks one at a time; a second one while one waits is refused, the first keeps its place
        m_bus.send(message().createErrorReply(kCanceled, u"another request is waiting"_s));
        return {};
    }
    m_held = message();
    m_holding = true;
    Q_EMIT requested(network.path());
    return {};
}

void PassphraseAgent::refuseEnterprise(const QDBusObjectPath &network)
{
    if (!fromIwd()) {
        return;
    }
    sendErrorReply(kCanceled, u"enterprise networks are set up outside Oblio"_s);
    Q_EMIT enterpriseRequested(network.path());
}

QString PassphraseAgent::RequestPrivateKeyPassphrase(const QDBusObjectPath &network)
{
    refuseEnterprise(network);
    return {};
}

QString PassphraseAgent::RequestUserNameAndPassword(const QDBusObjectPath &network, QString &password)
{
    password.clear();
    refuseEnterprise(network);
    return {};
}

QString PassphraseAgent::RequestUserPassword(const QDBusObjectPath &network, const QString &user)
{
    Q_UNUSED(user)
    refuseEnterprise(network);
    return {};
}

void PassphraseAgent::answer(const QString &passphrase)
{
    if (!m_holding) {
        return;
    }
    m_holding = false;
    m_bus.send(m_held.createReply(passphrase));
    m_held = QDBusMessage();
}

void PassphraseAgent::refuse()
{
    if (!m_holding) {
        return;
    }
    m_holding = false;
    m_bus.send(m_held.createErrorReply(kCanceled, u"canceled"_s));
    m_held = QDBusMessage();
}

void PassphraseAgent::Cancel(const QString &reason)
{
    if (!fromIwd()) {
        return;
    }
    // iwd no longer waits: the held message is dropped unanswered
    const bool held = m_holding;
    m_holding = false;
    m_held = QDBusMessage();
    if (held) {
        Q_EMIT canceled(reason);
    }
}

void PassphraseAgent::Release()
{
    if (!fromIwd()) {
        return;
    }
    m_holding = false;
    m_held = QDBusMessage();
    Q_EMIT released();
}

void SignalLevelAgent::Changed(const QDBusObjectPath &device, uchar level)
{
    if (m_iwd.isEmpty() || message().service() != m_iwd) {
        sendErrorReply(QDBusError::AccessDenied, u"only iwd may tell"_s);
        return;
    }
    Q_EMIT levelChanged(device.path(), level);
}

void SignalLevelAgent::Release(const QDBusObjectPath &device)
{
    if (m_iwd.isEmpty() || message().service() != m_iwd) {
        sendErrorReply(QDBusError::AccessDenied, u"only iwd may tell"_s);
        return;
    }
    Q_EMIT released(device.path());
}

} // namespace Oblio::Core::Net
