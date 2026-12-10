// SPDX-License-Identifier: GPL-3.0-or-later
// Bluetooth on or off, this computer's name, the paired devices (click to connect or disconnect)
// and the ones nearby (click to pair).
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Bluetooth
import qs.services
import qs.controls

Column {
    id: pop

    required property real maxHeight     // what fits on the screen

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

    spacing: 2
    topPadding: 4
    bottomPadding: 4

    PopupHeader {
        title: "Bluetooth"
        subtitle: !Bt.present ? "No Bluetooth adapter" : !Bt.on ? "Off"
            : Bt.connected.length ? `Connected to ${Bt.connected.map(d => d.name).join(", ")}`
            : Bt.discovering ? "Looking for devices…" : "On"
        Toggle {
            visible: Bt.present
            checked: Bt.on
            onToggled: v => Bt.setOn(v)
        }
    }

    // this computer: its name for others, and whether they can find it
    Column {
        visible: Bt.on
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

    PopupScroll {
        visible: Bt.on
        maxHeight: pop.maxHeight - y - pop.bottomPadding
        spacing: pop.spacing

        Repeater {
            model: ScriptModel { values: Bt.on ? Bt.devices.filter(d => d.paired).map(d => d.address) : [] }
            Device {}
        }

        SectionLabel {
            visible: Bt.on
            leftPadding: 10
            topPadding: 8
            bottomPadding: 2
            text: "NEARBY"
        }
        Repeater {
            // unnamed devices only show an address: nobody recognizes those
            model: ScriptModel { values: Bt.on ? Bt.devices.filter(d => !d.paired && d.deviceName).map(d => d.address) : [] }
            Device {}
        }
        Text {
            visible: Bt.on && !Bt.devices.some(d => !d.paired && d.deviceName)
            leftPadding: 10
            bottomPadding: 6
            text: "Nothing new nearby yet"
            color: Theme.subtext
            font.family: Theme.fontUi
            font.pixelSize: Theme.textLabel
        }
    }
}
