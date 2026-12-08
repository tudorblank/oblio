// SPDX-License-Identifier: GPL-3.0-or-later
// Bluetooth (BlueZ, through Quickshell.Bluetooth): the default adapter, on/off, visible to others,
// its name, devices and what each is doing. Looking for new devices is shared: it runs while
// anyone asked for it (discover(who, true)) and the adapter is on, and stops when the last one
// lets go, or when the shell reloads. A rename that fails sets `error` and emits failed().
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Bluetooth

Singleton {
    id: root

    // var: qmllint can't resolve BluetoothAdapter
    readonly property var adapter: Bluetooth.defaultAdapter
    readonly property bool present: root.adapter !== null
    readonly property bool on: root.adapter !== null && root.adapter.enabled
    readonly property bool discoverable: root.adapter !== null && root.adapter.discoverable
    readonly property bool discovering: root.adapter !== null && root.adapter.discovering
    readonly property string name: root.adapter ? root.adapter.name : ""
    readonly property list<BluetoothDevice> devices: root.adapter ? root.adapter.devices.values : []
    readonly property list<BluetoothDevice> connected: root.devices.filter(d => d.connected)
    function device(address: string): BluetoothDevice { return root.devices.find(d => d.address === address) ?? null }

    function setOn(v: bool): void { if (root.adapter) root.adapter.enabled = v }
    function setDiscoverable(v: bool): void { if (root.adapter) root.adapter.discoverable = v }

    // what a device is doing (the views word it)
    enum Status { Pairing, Connecting, Disconnecting, Connected, Paired, New }
    // var: qmllint can't resolve the type of BluetoothDevice.state
    function status(d: var): int {
        return d.pairing ? Bt.Pairing : d.state === BluetoothDeviceState.Connecting ? Bt.Connecting
            : d.state === BluetoothDeviceState.Disconnecting ? Bt.Disconnecting : d.connected ? Bt.Connected
            : d.paired ? Bt.Paired : Bt.New
    }
    // a click on a device: disconnect, connect, or pair (trusted, so it can reconnect by itself)
    function activate(address: string): void {
        const d = device(address)
        if (!d) return
        if (d.connected) d.disconnect()
        else if (d.paired) d.connect()
        else { d.trusted = true; d.pair() }
    }
    function forget(address: string): void { device(address)?.forget() }

    // looking for devices, shared
    Demand { id: discovery }
    function discover(who: QtObject, on: bool): void { discovery.need(who, on) }
    readonly property bool looking: root.on && discovery.active
    onLookingChanged: if (root.adapter) root.adapter.discovering = root.looking
    Component.onDestruction: if (root.looking && root.adapter) root.adapter.discovering = false

    // the name other devices see this computer by: BlueZ's Alias (Quickshell only reads it)
    property string error: ""
    signal failed(string message)
    function rename(name: string): void {
        name = name.trim()
        if (!root.adapter || !name || alias.running) return
        root.error = ""
        alias.command = ["busctl", "set-property", "org.bluez", root.adapter.dbusPath, "org.bluez.Adapter1", "Alias", "s", name]
        alias.running = true
    }
    Process {
        id: alias
        stderr: StdioCollector { id: aliasErr }
        onExited: code => {
            if (code === 0) return
            root.error = aliasErr.text.trim() || "The name couldn't be changed"
            console.warn(`bluetooth: rename failed (${code}): ${root.error}`)
            root.failed(root.error)
        }
    }
}
