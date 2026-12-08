// SPDX-License-Identifier: GPL-3.0-or-later
// The network as Oblio's base sets it up: systemd-networkd for cables, iwd for Wi-Fi. Read over
// D-Bus (busctl, as JSON) and networkctl; Wi-Fi actions go through iwctl. It polls only while
// something shows it (hold/release), more often while a network list is open (scanning), and
// right after every action.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    // who shows it / has a network list open (services/Demand.qml)
    Demand { id: shown }
    Demand { id: lists }
    function hold(who: QtObject): void { shown.hold(who) }
    function release(who: QtObject): void { shown.release(who); listing(who, false) }
    function listing(who: QtObject, open: bool): void {
        if (open === lists.holds(who)) return
        lists.need(who, open)
        if (open) { error = ""; scan() }
    }

    // cable: plugged in, and working (an address and a route)
    property bool cable: false
    property bool wired: false
    // Wi-Fi: the iwd device, its station
    property string device: ""          // wlan0
    property string devicePath: ""
    property bool wifiPowered: false
    property string stationState: ""    // iwd's Station.State: connected | connecting | disconnected | roaming ...
    property bool scanning: false
    property string ssid: ""
    property int strength: 0            // 0..4
    // in range, strongest first: { name, path, security (Network.Security), known, connected, strength } (var: plain objects)
    property var networks: []
    property string busy: ""            // the network being connected to
    property string error: ""

    enum Wifi { NoDevice, Off, Disconnected, Connecting, Connected }
    readonly property int wifi: !device ? Network.NoDevice : !wifiPowered ? Network.Off
        : stationState === "connected" ? Network.Connected : stationState === "connecting" ? Network.Connecting : Network.Disconnected
    // what the bar shows: a working cable first, then Wi-Fi
    enum Status { Wired, WifiConnected, WifiOff, CableDown, Offline }
    readonly property int status: wired ? Network.Wired : wifi === Network.Connected ? Network.WifiConnected
        : wifi === Network.Off ? Network.WifiOff : cable ? Network.CableDown : Network.Offline
    enum Security { Open, Psk, Enterprise }
    function security(iwdType: string): int { return iwdType === "open" ? Network.Open : iwdType === "8021x" ? Network.Enterprise : Network.Psk }

    readonly property bool online: wired || wifi === Network.Connected

    readonly property int pollShown: 6000      // ms between reads while something shows it
    readonly property int pollListing: 2500    // while a network list is open
    // iwd gives the signal in 100ths of a dBm: -60, -67, -75 dBm are the steps between 4 and 1 bars
    function bars(dbm100: real): int { return dbm100 >= -6000 ? 4 : dbm100 >= -6700 ? 3 : dbm100 >= -7500 ? 2 : 1 }
    // a busctl --json value: its data, or the value itself (var: any JSON)
    function prop(v: var): var { return v && v.data !== undefined ? v.data : v }

    function refresh(): void {
        if (!objects.running) objects.running = true
        if (!links.running) links.running = true
    }
    // false when another action is still running
    function run(args: list<string>): bool {
        if (action.running) return false
        root.error = ""
        action.command = args
        action.running = true
        return true
    }
    // passphrase may be left out (var: a string parameter would make that "undefined")
    function connect(name: string, passphrase: var): void {
        if (root.run(passphrase ? ["iwctl", "--passphrase", passphrase, "station", root.device, "connect", name]
                       : ["iwctl", "station", root.device, "connect", name])) root.busy = name
    }
    function disconnect(): void { root.run(["iwctl", "station", root.device, "disconnect"]) }
    function forget(name: string): void { root.run(["iwctl", "known-networks", name, "forget"]) }
    function setPowered(on: bool): void { root.run(["iwctl", "device", root.device, "set-property", "Powered", on ? "on" : "off"]) }
    function scan(): void { if (root.device && root.wifiPowered) Quickshell.execDetached(["iwctl", "station", root.device, "scan"]) }

    Timer {
        running: shown.active
        interval: lists.active ? root.pollListing : root.pollShown
        repeat: true
        triggeredOnStart: true
        onTriggered: root.refresh()
    }

    Process {
        id: links
        command: ["networkctl", "list", "--json=short"]
        stdout: StdioCollector {
            onStreamFinished: {
                try {
                    const ifs = JSON.parse(text).Interfaces.filter(i => i.Type === "ether")
                    root.cable = ifs.some(i => i.CarrierState === "carrier" || i.OperationalState === "routable")
                    root.wired = ifs.some(i => i.OperationalState === "routable")
                } catch (e) {}
            }
        }
    }

    // everything iwd knows: devices, stations, networks, saved networks
    Process {
        id: objects
        command: ["busctl", "--json=short", "call", "net.connman.iwd", "/", "org.freedesktop.DBus.ObjectManager", "GetManagedObjects"]
        stdout: StdioCollector {
            onStreamFinished: {
                let all
                try { all = JSON.parse(text).data[0] } catch (e) { root.device = ""; return }
                const nets = {}
                let dev = null, station = null
                for (const path in all) {
                    const o = all[path]
                    if (o["net.connman.iwd.Device"] && !dev) dev = { path, d: o["net.connman.iwd.Device"], s: o["net.connman.iwd.Station"] }
                    if (o["net.connman.iwd.Network"]) nets[path] = o["net.connman.iwd.Network"]
                }
                root.device = dev ? root.prop(dev.d.Name) : ""
                root.devicePath = dev ? dev.path : ""
                root.wifiPowered = dev ? root.prop(dev.d.Powered) === true : false
                station = dev ? dev.s : null
                root.stationState = station ? root.prop(station.State) : ""
                root.scanning = station ? root.prop(station.Scanning) === true : false
                const connectedPath = station ? root.prop(station.ConnectedNetwork) : ""
                root.ssid = connectedPath && nets[connectedPath] ? root.prop(nets[connectedPath].Name) : ""
                root.pending = nets
                if (station) {
                    ordered.command = ["busctl", "--json=short", "call", "net.connman.iwd", root.devicePath,
                                       "net.connman.iwd.Station", "GetOrderedNetworks"]
                    if (!ordered.running) ordered.running = true
                } else {
                    root.networks = []
                    root.strength = 0
                }
            }
        }
    }
    property var pending: ({})   // var: path -> iwd's Network properties, for the ordered list

    // networks in range with their signal, strongest first
    Process {
        id: ordered
        stdout: StdioCollector {
            onStreamFinished: {
                let list
                try { list = JSON.parse(text).data[0] } catch (e) { return }
                const nets = root.pending
                const out = []
                for (const [path, dbm] of list) {
                    const n = nets[path]
                    if (!n) continue
                    out.push({
                        name: root.prop(n.Name), path, security: root.security(root.prop(n.Type)),
                        known: n.KnownNetwork !== undefined, connected: root.prop(n.Connected) === true,
                        strength: root.bars(dbm),
                    })
                }
                root.networks = out
                const c = out.find(n => n.connected)
                root.strength = c ? c.strength : 0
            }
        }
    }

    Process {
        id: action
        stdout: StdioCollector { id: actionOut }
        stderr: StdioCollector { id: actionErr }
        // the command can hold a Wi-Fi passphrase: gone as soon as the process is (also when it never started)
        onRunningChanged: if (!running) command = []
        onExited: code => {
            const said = (actionErr.text + "\n" + actionOut.text).replace(/\x1b\[[0-9;]*m/g, "").trim()
            if (code !== 0) root.error = said || "That didn't work"
            root.busy = ""
            root.refresh()
        }
    }
}
