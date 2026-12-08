// SPDX-License-Identifier: GPL-3.0-or-later
// Connectivity (QML singleton): the network as Oblio's base sets it up, iwd for Wi-Fi and systemd-networkd for
// cables, over D-Bus (QtDBus): events only, no polling, no processes.
// Owns: its own system-bus connection (NetworkBus), iwd's mirror and agents (Iwd), networkd's links (NetworkdLinks),
// the networks model, and the one running action (scan aside): its phase, its deadline, and the password the user gave
// for it (memory only, handed to iwd's agent request once, then overwritten; never logged, never a property).
// Exposes: available (iwd running and read), device (the Wi-Fi interface in use), powered, wifiState, scanning, ssid,
// strength (0..4: the signal-level agent, else the last scan), cable, wired, online (a routable cable, or Wi-Fi
// connected AND routable when networkd knows the link), networks (NetworkModel), phase/busyPath/busyName; actions
// scan, connectNetwork (with or without a password; iwd asking for one we don't have -> phase NeedsPassword, answered by
// connectNetwork again or cancelPassword), connectHidden, disconnectWifi, forget, setPowered.
// Fails: actionFailed(error, path, name); an action while another runs fails with Busy; the phase ends with iwd's answer
// or a named deadline (Deadlines); warnings in oblio.core.network. No iwd: available false, actions fail Unavailable.
// Reload: a new engine makes a new one with its own connection; the old one's connection closes and iwd drops its
// agents (one agent per engine, never two).
// Test only: OBLIO_NETWORK_BUS (NetworkBus.h) and OBLIO_NETWORK_READONLY=1 (every action refused with ReadOnly, no
// agents, no scans: for checking against the real iwd without touching it).
#pragma once

#include "NetworkModel.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace Oblio::Core {

namespace Net {
class NetworkBus;
class Iwd;
class NetworkdLinks;
} // namespace Net

class Connectivity : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // enum values only as Connectivity.Phase.Idle: WifiState, Phase and Error share names
    Q_CLASSINFO("RegisterEnumClassesUnscoped", "false")
    Q_PROPERTY(bool available READ available NOTIFY availableChanged FINAL)
    Q_PROPERTY(QString device READ device NOTIFY deviceChanged FINAL)
    Q_PROPERTY(bool powered READ powered NOTIFY poweredChanged FINAL)
    Q_PROPERTY(WifiState wifiState READ wifiState NOTIFY wifiStateChanged FINAL)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged FINAL)
    Q_PROPERTY(QString ssid READ ssid NOTIFY ssidChanged FINAL)
    Q_PROPERTY(QString connectedPath READ connectedPath NOTIFY connectedPathChanged FINAL)
    Q_PROPERTY(int strength READ strength NOTIFY strengthChanged FINAL)
    Q_PROPERTY(bool cable READ cable NOTIFY cableChanged FINAL)
    Q_PROPERTY(bool wired READ wired NOTIFY wiredChanged FINAL)
    Q_PROPERTY(bool online READ online NOTIFY onlineChanged FINAL)
    Q_PROPERTY(Phase phase READ phase NOTIFY phaseChanged FINAL)
    Q_PROPERTY(QString busyPath READ busyPath NOTIFY phaseChanged FINAL)
    Q_PROPERTY(QString busyName READ busyName NOTIFY phaseChanged FINAL)
    Q_PROPERTY(Oblio::Core::NetworkModel *networks READ networks CONSTANT FINAL)

public:
    enum class WifiState { NoDevice, Off, Disconnected, Connecting, Connected };
    Q_ENUM(WifiState)
    enum class Phase { Idle, Connecting, NeedsPassword, Disconnecting, Forgetting, Powering };
    Q_ENUM(Phase)
    enum class Error {
        None,
        Busy,            // another action is still running
        WrongPassword,   // iwd failed after our agent gave it the password
        InvalidPassword, // not a valid WPA passphrase (8 to 63 characters)
        Timeout,         // the deadline passed, or iwd timed out
        NotFound,        // no such network (in range / hidden)
        Canceled,        // the password request was canceled
        NotSupported,    // enterprise network without a setup, or iwd can't
        NoDevice,        // no Wi-Fi device
        Unavailable,     // iwd isn't running, or went away
        PermissionDenied,
        ReadOnly,        // test switch
        Failed,          // anything else (logged with iwd's error name)
    };
    Q_ENUM(Error)

    // how long a phase may last without iwd's answer
    static constexpr int kConnectMs = 40000;  // association + handshake; iwd's own failures come well before
    static constexpr int kPasswordMs = 90000; // the user typing a password iwd asked for
    static constexpr int kActionMs = 10000;   // disconnect, forget, power
    struct Deadlines {
        int connectMs = kConnectMs;
        int passwordMs = kPasswordMs;
        int actionMs = kActionMs;
    };

    explicit Connectivity(QObject *parent = nullptr);
    ~Connectivity() override;
    Connectivity(const Connectivity &) = delete;
    Connectivity &operator=(const Connectivity &) = delete;
    Connectivity(Connectivity &&) = delete;
    Connectivity &operator=(Connectivity &&) = delete;

    [[nodiscard]] bool available() const { return m_available; }
    [[nodiscard]] QString device() const { return m_device; }
    [[nodiscard]] bool powered() const { return m_powered; }
    [[nodiscard]] WifiState wifiState() const { return m_wifiState; }
    [[nodiscard]] bool scanning() const { return m_scanning; }
    [[nodiscard]] QString ssid() const { return m_ssid; }
    [[nodiscard]] QString connectedPath() const { return m_connectedPath; }
    [[nodiscard]] int strength() const { return m_strength; }
    [[nodiscard]] bool cable() const { return m_cable; }
    [[nodiscard]] bool wired() const { return m_wired; }
    [[nodiscard]] bool online() const { return m_online; }
    [[nodiscard]] Phase phase() const { return m_attempt.phase; }
    [[nodiscard]] QString busyPath() const { return m_attempt.path; }
    [[nodiscard]] QString busyName() const { return m_attempt.name; }
    [[nodiscard]] NetworkModel *networks() const { return m_model; }

    // asks iwd for a scan (the list follows when it ends); never fails visibly: a refusal is logged
    Q_INVOKABLE void scan();
    // joins a network of the list; password: for a new secured network ("" = none), or the answer while iwd waits for
    // this network's password (phase NeedsPassword)
    Q_INVOKABLE void connectNetwork(const QString &path, const QString &password);
    // a hidden network by its name
    Q_INVOKABLE void connectHidden(const QString &ssid, const QString &password);
    // stops waiting for a password iwd asked for
    Q_INVOKABLE void cancelPassword();
    Q_INVOKABLE void disconnectWifi();
    // forgets the saved network behind a network of the list
    Q_INVOKABLE void forget(const QString &path);
    Q_INVOKABLE void setPowered(bool on);

    // tests
    void setDeadlines(const Deadlines &deadlines) { m_deadlines = deadlines; }
    [[nodiscard]] QString testBus() const;
    [[nodiscard]] bool agentRegistered() const;
    // bars for a signal in 100ths of a dBm (iwd's unit), and for a signal-level index
    [[nodiscard]] static int bars(int signal);
    [[nodiscard]] static int barsForLevel(int level);
    // iwd's error name for an action -> Error; passwordGiven: our agent answered with a password during it
    [[nodiscard]] static Error errorFor(const QString &dbusError, bool passwordGiven);

Q_SIGNALS:
    void availableChanged();
    void deviceChanged();
    void poweredChanged();
    void wifiStateChanged();
    void scanningChanged();
    void ssidChanged();
    void connectedPathChanged();
    void strengthChanged();
    void cableChanged();
    void wiredChanged();
    void onlineChanged();
    void phaseChanged();
    void actionFailed(Oblio::Core::Connectivity::Error error, const QString &path, const QString &name);

private:
    struct Attempt {
        quint64 id = 0;
        Phase phase = Phase::Idle;
        QString path;
        QString name;
        QString password;
        bool hidden = false;
        bool answered = false; // our agent gave iwd a password in this attempt
    };

    [[nodiscard]] bool refuse(const QString &path, const QString &name);
    void begin(Phase phase, const QString &path, const QString &name, int deadlineMs);
    void finish(quint64 id, Error error);
    void setPhase(Phase phase, int deadlineMs);
    void onPassphraseRequested(const QString &network);
    void refresh();
    void wipePassword();
    [[nodiscard]] QString nameOf(const QString &path) const;

    std::unique_ptr<Net::NetworkBus> m_bus; // first in, last out: closed after everything that uses it
    std::unique_ptr<Net::Iwd> m_iwd;
    std::unique_ptr<Net::NetworkdLinks> m_links;
    NetworkModel *m_model;
    bool m_readOnly;
    Deadlines m_deadlines;
    Attempt m_attempt;
    quint64 m_attempts = 0;
    QTimer m_deadline;

    bool m_available = false;
    QString m_device;
    bool m_powered = false;
    WifiState m_wifiState = WifiState::NoDevice;
    bool m_scanning = false;
    QString m_ssid;
    QString m_connectedPath;
    int m_strength = 0;
    bool m_cable = false;
    bool m_wired = false;
    bool m_online = false;
};

} // namespace Oblio::Core
