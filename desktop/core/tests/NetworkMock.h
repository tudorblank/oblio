// SPDX-License-Identifier: GPL-3.0-or-later
// A private D-Bus daemon with mock_iwd.py on it, for the network tests: never the system bus. The daemon listens on a
// socket inside a temporary folder; tests point oblio-core at it with OBLIO_NETWORK_BUS and check that it went there
// (onMock) before any action. Needs dbus-daemon and python3 with GObject introspection (Gio); available() says why not.
#pragma once

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVariantList>

#include <memory>

class NetworkMock
{
public:
    static constexpr int kStartMs = 10000;

    NetworkMock() = default;
    NetworkMock(const NetworkMock &) = delete;
    NetworkMock &operator=(const NetworkMock &) = delete;
    NetworkMock(NetworkMock &&) = delete;
    NetworkMock &operator=(NetworkMock &&) = delete;

    ~NetworkMock() { stop(); }

    // empty when the mock can run here, else why not
    static QString missing()
    {
        if (QStandardPaths::findExecutable(QStringLiteral("dbus-daemon")).isEmpty()) {
            return QStringLiteral("dbus-daemon is not installed");
        }
        QProcess probe;
        probe.start(QStringLiteral("python3"), {QStringLiteral("-c"), QStringLiteral("from gi.repository import Gio")});
        if (!probe.waitForFinished(kStartMs) || probe.exitStatus() != QProcess::NormalExit || probe.exitCode() != 0) {
            return QStringLiteral("python3 with GObject introspection (python-gobject) is not installed");
        }
        return {};
    }

    bool start(bool withIwd = true)
    {
        if (!m_dir.isValid()) {
            return false;
        }
        m_address = QStringLiteral("unix:path=") + m_dir.filePath(QStringLiteral("bus"));
        QFile config(m_dir.filePath(QStringLiteral("bus.conf")));
        if (!config.open(QIODevice::WriteOnly)) {
            return false;
        }
        config.write(QByteArrayLiteral(
            "<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
            " \"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
            "<busconfig><type>session</type><listen>")
                     + m_address.toUtf8()
                     + QByteArrayLiteral("</listen><auth>EXTERNAL</auth><policy context=\"default\">"
                                         "<allow send_destination=\"*\"/><allow own=\"*\"/>"
                                         "<allow receive_sender=\"*\"/><allow user=\"*\"/></policy></busconfig>\n"));
        config.close();
        m_daemon.start(QStringLiteral("dbus-daemon"),
                       {QStringLiteral("--nofork"), QStringLiteral("--print-address"),
                        QStringLiteral("--config-file=") + config.fileName()});
        if (!m_daemon.waitForReadyRead(kStartMs)) {
            return false;
        }
        QStringList args{QStringLiteral(OBLIO_MOCK_IWD), m_address};
        if (!withIwd) {
            args << QStringLiteral("--no-iwd");
        }
        m_mock.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_mock.start(QStringLiteral("python3"), args);
        if (!m_mock.waitForReadyRead(kStartMs) || !m_mock.readLine().startsWith("mock ready")) {
            return false;
        }
        m_control = std::make_unique<QDBusConnection>(QDBusConnection::connectToBus(m_address, controlName()));
        return m_control->isConnected();
    }

    void stop()
    {
        if (m_control) {
            m_control.reset();
            QDBusConnection::disconnectFromBus(controlName());
        }
        for (QProcess *process : {&m_mock, &m_daemon}) {
            if (process->state() != QProcess::NotRunning) {
                process->terminate();
                if (!process->waitForFinished(kStartMs)) {
                    process->kill();
                    process->waitForFinished(kStartMs);
                }
            }
        }
    }

    [[nodiscard]] QString address() const { return m_address; }
    [[nodiscard]] QDBusConnection &bus() const { return *m_control; }

    // a control call on the mock (org.oblio.MockNetwork), waited for
    [[nodiscard]] QDBusMessage control(const QString &method, const QVariantList &args = {}) const
    {
        QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.oblio.MockNetwork"),
                                                           QStringLiteral("/mock"),
                                                           QStringLiteral("org.oblio.MockNetwork"), method);
        call.setArguments(args);
        return m_control->call(call);
    }
    [[nodiscard]] QStringList list(const QString &method) const { return control(method).arguments().value(0).toStringList(); }

private:
    [[nodiscard]] QString controlName() const { return QStringLiteral("mock-control-") + m_dir.path(); }

    QTemporaryDir m_dir;
    QString m_address;
    QProcess m_daemon;
    QProcess m_mock;
    std::unique_ptr<QDBusConnection> m_control;
};
