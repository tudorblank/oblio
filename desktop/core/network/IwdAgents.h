// SPDX-License-Identifier: GPL-3.0-or-later
// The two objects iwd calls back (internal to network/), exported on the NetworkBus connection.
// PassphraseAgent (net.connman.iwd.Agent): iwd asks it for a network's passphrase while a Connect runs. The request is
// held (a delayed D-Bus reply) until answer() or refuse(); one at a time. Enterprise requests (private key, user name
// and password) are refused at once: Oblio has no UI for them. Only iwd's current bus name may ask; anyone else gets
// AccessDenied. The passphrase goes into the reply and nowhere else (no property, no log).
// SignalLevelAgent (net.connman.iwd.SignalLevelAgent): the connected network's signal, as an index into the thresholds
// it was registered with.
// Reload/teardown: unexported when destroyed (QtDBus follows the object); iwd drops them when the connection closes.
#pragma once

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>
#include <QString>

namespace Oblio::Core::Net {

class PassphraseAgent : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "net.connman.iwd.Agent")

public:
    PassphraseAgent(const QDBusConnection &bus, QObject *parent);

    // iwd's unique bus name; requests from anything else are refused
    void setIwd(const QString &uniqueName) { m_iwd = uniqueName; }
    [[nodiscard]] bool holding() const { return m_holding; }
    // answers the held request (nothing held: nothing happens)
    void answer(const QString &passphrase);
    // the held request fails with Agent.Error.Canceled
    void refuse();

Q_SIGNALS:
    // iwd waits for this network's passphrase: answer() or refuse()
    void requested(const QString &network);
    // iwd wanted enterprise credentials for this network; refused already
    void enterpriseRequested(const QString &network);
    // iwd gave up on the held request ("out-of-range", "user-canceled", "timed-out", "shutdown")
    void canceled(const QString &reason);
    // iwd dropped the agent (it is shutting down)
    void released();

public Q_SLOTS:
    Q_SCRIPTABLE QString RequestPassphrase(const QDBusObjectPath &network);
    Q_SCRIPTABLE QString RequestPrivateKeyPassphrase(const QDBusObjectPath &network);
    Q_SCRIPTABLE QString RequestUserNameAndPassword(const QDBusObjectPath &network, QString &password);
    Q_SCRIPTABLE QString RequestUserPassword(const QDBusObjectPath &network, const QString &user);
    Q_SCRIPTABLE void Cancel(const QString &reason);
    Q_SCRIPTABLE void Release();

private:
    [[nodiscard]] bool fromIwd();
    void refuseEnterprise(const QDBusObjectPath &network);

    QDBusConnection m_bus;
    QString m_iwd;
    QDBusMessage m_held;
    bool m_holding = false;
};

class SignalLevelAgent : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "net.connman.iwd.SignalLevelAgent")

public:
    using QObject::QObject;

    void setIwd(const QString &uniqueName) { m_iwd = uniqueName; }

Q_SIGNALS:
    // 0 = above the first threshold, n = below the last
    void levelChanged(const QString &device, int level);
    void released(const QString &device);

public Q_SLOTS:
    Q_SCRIPTABLE void Changed(const QDBusObjectPath &device, uchar level);
    Q_SCRIPTABLE void Release(const QDBusObjectPath &device);

private:
    QString m_iwd;
};

} // namespace Oblio::Core::Net
