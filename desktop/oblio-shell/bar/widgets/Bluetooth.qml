// SPDX-License-Identifier: GPL-3.0-or-later
// Bluetooth (BlueZ): on or off, connected devices. The popup lists paired devices (click to
// connect or disconnect) and, while it's open, looks for new ones (click to pair). All through
// services/Bt.qml.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.controls
import qs.bar

BarWidget {
    id: w

    readonly property bool on: Bt.on
    readonly property var devices: Bt.devices
    readonly property var connected: Bt.connected

    // looks for devices while the list is open
    onPopupOpenChanged: Bt.discover(w, popupOpen)
    Component.onDestruction: Bt.discover(w, false)

    length: Bt.present ? row.length : 0
    popup: panel
    popupWidth: 320

    IconValue {
        id: row
        widget: w
        icon: !w.on ? Icons.bluetoothOff : w.connected.length ? Icons.bluetoothConnected : Icons.bluetooth
        readonly property var first: w.connected[0] ?? null
        value: !first ? "" : [w.opt("name") ? first.name : "",
                              w.opt("battery") && first.batteryAvailable ? Math.round(first.battery * 100) + "%" : ""].filter(s => s).join("  ")
        showValue: !w.vertical
        color: w.on ? Theme.text : Theme.subtext
    }

    // one device, looked up by address so the row survives the list changing
    component Device: ListRow {
        id: dev
        required property string modelData
        readonly property var d: Bt.device(modelData)
        readonly property int status: d ? Bt.status(d) : Bt.New
        visible: d !== null
        icon: d ? Icons.device(d.icon) : Icons.bluetooth
        title: d ? (d.name || d.address) : ""
        active: d !== null && d.connected
        subtitle: !d ? ""
            : status === Bt.Pairing ? "Pairing…"
            : status === Bt.Connecting ? "Connecting…"
            : status === Bt.Disconnecting ? "Disconnecting…"
            : status === Bt.Connected ? "Connected" + (d.batteryAvailable ? ` · ${Math.round(d.battery * 100)}%` : "")
            : status === Bt.Paired ? "" : "Click to pair"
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

                Item {
                    width: parent.width
                    height: Theme.controlHeight
                    Text {
                        id: nameLabel
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Name"
                        color: Theme.text
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.textLabel
                    }
                    TextBox {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - nameLabel.width - 16
                        value: Bt.name
                        placeholder: "This computer's name"
                        onEdited: v => Bt.rename(v)
                    }
                }
                Item {
                    width: parent.width
                    height: 28
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Visible to nearby devices"
                        color: Theme.text
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.textLabel
                    }
                    Toggle {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        checked: Bt.discoverable
                        onToggled: v => Bt.setDiscoverable(v)
                    }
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
