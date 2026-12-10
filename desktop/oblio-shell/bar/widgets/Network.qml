// SPDX-License-Identifier: GPL-3.0-or-later
// Cable and Wi-Fi (services/Network.qml): the icon says which and how strong; the networks are in
// its popup (NetworkPopup).
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.bar
import qs.bar.parts
import qs.bar.popups

BarWidget {
    id: w

    readonly property string glyph: Network.status === Network.Wired ? Icons.ethernet
        : Network.status === Network.WifiConnected ? Icons.wifi[Network.strength]
        : Network.status === Network.WifiOff ? Icons.wifiOff
        : Network.status === Network.CableDown ? Icons.cableUnplugged : Icons.wifi[0]

    onPopupOpenChanged: Network.listing(w, popupOpen)

    length: row.length
    popup: panel
    popupWidth: Theme.popupWidthM

    IconValue {
        id: row
        widget: w
        icon: w.glyph
        value: Network.wired ? "Wired" : Network.ssid
        showValue: w.opt("name") && !w.vertical
        color: Network.online ? Theme.text : Theme.subtext
    }

    Component {
        id: panel
        NetworkPopup {}
    }
}
