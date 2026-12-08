// SPDX-License-Identifier: GPL-3.0-or-later
// The network as Oblio's base sets it up: systemd-networkd for cables, iwd for Wi-Fi, through oblio-core's
// Connectivity (D-Bus signals: nothing polls, no processes). A Wi-Fi password goes from connect() to iwd's agent in
// memory, never onto a command line. A network list that opens asks for one scan. One action at a time: `working`
// while it runs (connecting / asking: iwd waits for a password); a failure sets `failure` (+ the network) and fires
// failed(); the view picks the words. `available`: iwd is running. Reload: a new Connectivity with its own bus
// connection; the old one's agent leaves with it.
pragma Singleton

import QtQuick
import Quickshell
import Oblio.Core

Singleton {
    id: root

    // who has a network list open (services/Demand.qml): a list that opens scans once
    Demand { id: lists }
    function listing(who: QtObject, open: bool): void {
        if (open === lists.holds(who)) return
        lists.need(who, open)
        if (open) {
            root.failure = Network.NoFailure
            Connectivity.scan()
        }
    }

    readonly property bool available: Connectivity.available
    // cable: plugged in, and working (routable)
    readonly property bool cable: Connectivity.cable
    readonly property bool wired: Connectivity.wired
    // Wi-Fi: the interface in use (wlan0), its state
    readonly property string device: Connectivity.device
    readonly property bool wifiPowered: Connectivity.powered
    readonly property bool scanning: Connectivity.scanning
    readonly property string ssid: Connectivity.ssid
    readonly property int strength: Connectivity.strength       // 0..4
    // in range, strongest first; roles path, name, security (Network.Security), strength, known, connected
    readonly property NetworkModel networks: Connectivity.networks
    // the running action: which network, and whether iwd waits for its password
    readonly property string busyPath: Connectivity.busyPath
    readonly property string busyName: Connectivity.busyName
    readonly property bool working: Connectivity.phase !== Connectivity.Phase.Idle
    readonly property bool connecting: Connectivity.phase === Connectivity.Phase.Connecting
    readonly property bool asking: Connectivity.phase === Connectivity.Phase.NeedsPassword

    // the same order as Connectivity.WifiState
    enum Wifi { NoDevice, Off, Disconnected, Connecting, Connected }
    readonly property int wifi: Connectivity.wifiState
    // what the bar shows: a working cable first, then Wi-Fi
    enum Status { Wired, WifiConnected, WifiOff, CableDown, Offline }
    readonly property int status: wired ? Network.Wired : wifi === Network.Connected ? Network.WifiConnected
        : wifi === Network.Off ? Network.WifiOff : cable ? Network.CableDown : Network.Offline
    // the same order as NetworkModel.Security
    enum Security { Open, Psk, Enterprise }
    // a routable cable, or Wi-Fi connected and routable
    readonly property bool online: Connectivity.online

    // the same order as Connectivity.Error
    enum Failure { NoFailure, Busy, WrongPassword, InvalidPassword, TimedOut, NotFound, Canceled, Unsupported,
                   NoWifiDevice, NoService, NotAllowed, Blocked, OtherFailure }
    property int failure: Network.NoFailure
    property string failedPath: ""
    property string failedName: ""
    signal failed(int failure, string path)

    Connections {
        target: Connectivity
        function onActionFailed(error: int, path: string, name: string): void {
            root.failedPath = path
            root.failedName = name
            root.failure = error
            root.failed(error, path)
        }
    }

    // password: for a new secured network, or the answer while iwd asks (var: may be left out)
    function connect(path: string, password: var): void {
        root.failure = Network.NoFailure
        Connectivity.connectNetwork(path, password ?? "")
    }
    // a hidden network by name (var: as connect)
    function connectHidden(name: string, password: var): void {
        root.failure = Network.NoFailure
        Connectivity.connectHidden(name, password ?? "")
    }
    function cancelPassword(): void { Connectivity.cancelPassword() }
    function disconnect(): void { root.failure = Network.NoFailure; Connectivity.disconnectWifi() }
    function forget(path: string): void { root.failure = Network.NoFailure; Connectivity.forget(path) }
    function setPowered(on: bool): void { root.failure = Network.NoFailure; Connectivity.setPowered(on) }
    function scan(): void { Connectivity.scan() }
}
