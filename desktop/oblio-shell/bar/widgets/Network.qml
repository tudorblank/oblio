// SPDX-License-Identifier: GPL-3.0-or-later
// Cable and Wi-Fi (services/Network.qml): the icon says which and how strong. The popup turns
// Wi-Fi on or off and lists the networks in range: click one to connect (a new secured one asks
// for its password). Disconnecting and forgetting have their own buttons and ask for a second
// click: a stray click never drops the connection.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.controls
import qs.bar

BarWidget {
    id: w

    readonly property string glyph: Network.status === Network.Wired ? Icons.ethernet
        : Network.status === Network.WifiConnected ? Icons.wifi[Network.strength]
        : Network.status === Network.WifiOff ? Icons.wifiOff
        : Network.status === Network.CableDown ? Icons.cableUnplugged : Icons.wifi[0]

    Component.onCompleted: Network.hold(w)
    Component.onDestruction: Network.release(w)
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

        Column {
            id: list
            property string asking: ""          // the network whose password is being typed
            ConfirmAction { id: confirm }       // disconnect / forget: clicked once
            spacing: 2
            topPadding: 4
            bottomPadding: 4

            PopupHeader {
                title: "Wi-Fi"
                subtitle: Network.wifi === Network.NoDevice ? "No Wi-Fi device"
                    : Network.wifi === Network.Off ? "Off"
                    : Network.wifi === Network.Connected ? `Connected to ${Network.ssid}`
                    : Network.busy ? `Connecting to ${Network.busy}…`
                    : Network.scanning ? "Looking for networks…" : "Not connected"
                Toggle {
                    visible: Network.device !== ""
                    checked: Network.wifiPowered
                    onToggled: v => Network.setPowered(v)
                }
            }

            ListRow {
                visible: Network.cable
                clickable: false
                icon: Icons.ethernet
                title: "Cable"
                subtitle: Network.wired ? "Connected" : "Plugged in, no connection"
                active: Network.wired
            }

            Divider { visible: Network.wifiPowered && Network.networks.length > 0 }

            Text {
                visible: Network.error !== ""
                x: 12
                width: parent.width - 24
                topPadding: 4
                bottomPadding: 4
                textFormat: Text.PlainText
                text: Network.error
                wrapMode: Text.Wrap
                color: Theme.danger
                font.family: Theme.fontUi
                font.pixelSize: Theme.textCaption
            }

            ListView {
                id: nets
                visible: Network.wifiPowered
                width: parent.width
                height: Math.min(contentHeight, 340)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 2
                // keyed by name: rows (and a password being typed) survive every poll
                model: ScriptModel { values: Network.networks.map(n => n.name) }

                delegate: Column {
                    id: net
                    required property string modelData
                    // var: the network's map from the service
                    readonly property var n: Network.networks.find(x => x.name === net.modelData) ?? ({ name: net.modelData })
                    readonly property bool asking: list.asking === net.modelData
                    readonly property string armed: confirm.armedFor(net.modelData)
                    readonly property bool open: net.n.security === Network.Open
                    width: nets.width

                    ListRow {
                        icon: Icons.wifi[net.n.strength ?? 0]
                        title: net.modelData
                        subtitle: net.armed === "disconnect" ? "Click again to disconnect"
                            : net.armed === "forget" ? "Click again to forget it"
                            : Network.busy === net.modelData ? "Connecting…"
                            : net.n.connected ? "Connected" : net.n.known ? "Saved" : ""
                        subtitleColor: net.armed ? Theme.danger : Theme.subtext
                        active: net.n.connected === true
                        clickable: !net.n.connected
                        onClicked: {
                            confirm.reset()
                            if (net.n.known || net.open) Network.connect(net.modelData)
                            else list.asking = net.asking ? "" : net.modelData
                        }

                        Text {
                            visible: !net.open
                            anchors.verticalCenter: parent.verticalCenter
                            text: Icons.lock
                            color: Theme.subtext
                            font.family: Theme.iconFont
                            font.pixelSize: 12
                        }
                        IconButton {
                            visible: net.n.connected === true
                            size: 26
                            icon: Icons.disconnect
                            onClicked: if (confirm.ask("disconnect", net.modelData)) Network.disconnect()
                        }
                        IconButton {
                            visible: net.n.known === true
                            size: 26
                            icon: Icons.forget
                            onClicked: if (confirm.ask("forget", net.modelData)) Network.forget(net.modelData)
                        }
                    }

                    // a new secured network: its password
                    Row {
                        visible: net.asking
                        x: 12
                        spacing: 8
                        topPadding: 4
                        bottomPadding: 6
                        TextBox {
                            id: pass
                            width: net.width - 24 - connectButton.width - 8
                            password: true
                            placeholder: "Password"
                            onEdited: v => { if (v) { Network.connect(net.modelData, v); reset(); list.asking = "" } }
                            onVisibleChanged: if (visible) focusInput()
                        }
                        Button {
                            id: connectButton
                            text: "Connect"
                            primary: true
                            onClicked: pass.submit()
                        }
                    }
                }
            }
        }
    }
}
