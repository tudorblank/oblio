// SPDX-License-Identifier: GPL-3.0-or-later
// Bluetooth (BlueZ): on or off, connected devices. The popup lists paired devices (click to
// connect or disconnect) and, while it's open, looks for new ones (click to pair). All through
// services/Bt.qml.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Bluetooth
import qs.services
import qs.controls
import qs.bar

BarWidget {
    id: w

    readonly property bool on: Bt.on
    readonly property list<BluetoothDevice> devices: Bt.devices
    readonly property list<BluetoothDevice> connected: Bt.connected

    // looks for devices while the list is open
    onPopupOpenChanged: Bt.discover(w, popupOpen)
    Component.onDestruction: Bt.discover(w, false)

    length: Bt.present ? row.length : 0
    popup: panel
    popupWidth: Theme.popupWidthM

    IconValue {
        id: row
        widget: w
        icon: !w.on ? Icons.bluetoothOff : w.connected.length ? Icons.bluetoothConnected : Icons.bluetooth
        readonly property BluetoothDevice first: w.connected[0] ?? null
        value: !row.first ? "" : [w.opt("name") ? row.first.name : "",
                              w.opt("battery") && row.first.batteryAvailable ? Math.round(row.first.battery * 100) + "%" : ""].filter(s => s).join("  ")
        showValue: !w.vertical
        color: w.on ? Theme.text : Theme.subtext
    }

    // one device, looked up by address so the row survives the list changing
    component Device: ListRow {
        id: dev
        required property string modelData
        readonly property BluetoothDevice d: Bt.device(dev.modelData)
        readonly property int status: dev.d ? Bt.status(dev.d) : Bt.New
        visible: dev.d !== null
        icon: dev.d ? Icons.device(dev.d.icon) : Icons.bluetooth
        title: dev.d ? (dev.d.name || dev.d.address) : ""
        active: dev.d !== null && dev.d.connected
        subtitle: !dev.d ? ""
            : dev.status === Bt.Pairing ? "Pairing…"
            : dev.status === Bt.Connecting ? "Connecting…"
            : dev.status === Bt.Disconnecting ? "Disconnecting…"
            : dev.status === Bt.Connected ? "Connected" + (dev.d.batteryAvailable ? ` · ${Math.round(dev.d.battery * 100)}%` : "")
            : dev.status === Bt.Paired ? "" : "Click to pair"
        onClicked: Bt.activate(dev.modelData)

        IconButton {
            visible: dev.d !== null && dev.d.paired
            size: 26
            icon: Icons.forget
            onClicked: Bt.forget(dev.modelData)
        }
    }

    Component {
        id: panel

        Column {
            spacing: 2
            topPadding: 4
            bottomPadding: 4

            PopupHeader {
                title: "Bluetooth"
                subtitle: !Bt.present ? "No Bluetooth adapter" : !w.on ? "Off"
                    : w.connected.length ? `Connected to ${w.connected.map(d => d.name).join(", ")}`
                    : Bt.discovering ? "Looking for devices…" : "On"
                Toggle {
                    visible: Bt.present
                    checked: w.on
                    onToggled: v => Bt.setOn(v)
                }
            }

            // this computer: its name for others, and whether they can find it
            Column {
                visible: w.on
                x: 10
                width: parent.width - 20
                spacing: 6
                bottomPadding: 6

                FieldRow {
                    text: "Name"
                    value: Bt.name
                    placeholder: "This computer's name"
                    onEdited: v => Bt.rename(v)
                }
                ToggleRow {
                    height: 28
                    role: Label.Small
                    text: "Visible to nearby devices"
                    checked: Bt.discoverable
                    onToggled: v => Bt.setDiscoverable(v)
                }
            }

            Repeater {
                model: ScriptModel { values: w.on ? w.devices.filter(d => d.paired).map(d => d.address) : [] }
                Device {}
            }

            SectionLabel {
                visible: w.on
                leftPadding: 10
                topPadding: 8
                bottomPadding: 2
                text: "NEARBY"
            }
            Repeater {
                // unnamed devices only show an address: nobody recognizes those
                model: ScriptModel { values: w.on ? w.devices.filter(d => !d.paired && d.deviceName).map(d => d.address) : [] }
                Device {}
            }
            Text {
                visible: w.on && !w.devices.some(d => !d.paired && d.deviceName)
                leftPadding: 10
                bottomPadding: 6
                text: "Nothing new nearby yet"
                color: Theme.subtext
                font.family: Theme.fontUi
                font.pixelSize: Theme.textLabel
            }
        }
    }
}
