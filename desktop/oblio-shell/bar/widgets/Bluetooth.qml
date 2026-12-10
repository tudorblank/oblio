// SPDX-License-Identifier: GPL-3.0-or-later
// Bluetooth (services/Bt.qml): on or off, connected devices. While its popup (BluetoothPopup) is
// open it looks for new ones.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell.Bluetooth
import qs.services
import qs.bar
import qs.bar.parts
import qs.bar.popups

BarWidget {
    id: w

    readonly property bool on: Bt.on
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

    Component {
        id: panel
        BluetoothPopup { maxHeight: w.bar.popupMaxHeight }
    }
}
