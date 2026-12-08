// SPDX-License-Identifier: GPL-3.0-or-later
// Cable and Wi-Fi (services/Network.qml): the icon says which and how strong. The popup turns
// Wi-Fi on or off and lists the networks in range: click one to connect (a new secured one asks
// for its password first; a saved one asks only if iwd says its password no longer works).
// Disconnecting and forgetting have their own buttons and ask for a second click: a stray click
// never drops the connection.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.controls
import qs.bar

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

        Column {
            id: list
            property string asking: ""          // the network (path) whose password is being typed
            ConfirmAction { id: confirm }       // disconnect / forget: clicked once
            // a wrong or malformed password: its field opens again
            Connections {
                target: Network
                function onFailed(failure: int, path: string): void {
                    if (failure === Network.WrongPassword || failure === Network.InvalidPassword) list.asking = path
                }
            }
            function words(failure: int, name: string): string {
                switch (failure) {
                case Network.NoFailure:
                case Network.Canceled: return ""
                case Network.Busy: return "Still busy with the last step"
                case Network.WrongPassword: return `Wrong password for ${name}`
                case Network.InvalidPassword: return "A Wi-Fi password has 8 to 63 characters"
                case Network.TimedOut: return `${name || "Wi-Fi"} didn't answer in time`
                case Network.NotFound: return `${name || "That network"} is out of range`
                case Network.Unsupported: return `${name} needs an enterprise setup, not available in Oblio yet`
                case Network.NoWifiDevice: return "No Wi-Fi device"
                case Network.NoService: return "The Wi-Fi service (iwd) isn't running"
                case Network.NotAllowed: return "Not allowed"
                case Network.Blocked: return "Network actions are off in this session"
                default: return "That didn't work"
                }
            }
            spacing: 2
            topPadding: 4
            bottomPadding: 4

            PopupHeader {
                title: "Wi-Fi"
                subtitle: Network.wifi === Network.NoDevice ? "No Wi-Fi device"
                    : Network.wifi === Network.Off ? "Off"
                    : Network.connecting ? `Connecting to ${Network.busyName}…`
                    : Network.wifi === Network.Connected ? `Connected to ${Network.ssid}`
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

            Divider { visible: Network.wifiPowered && Network.networks.count > 0 }

            Text {
                visible: text !== ""
                x: 12
                width: parent.width - 24
                topPadding: 4
                bottomPadding: 4
                textFormat: Text.PlainText
                text: list.words(Network.failure, Network.failedName)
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
                // rows keyed by iwd's object path: they (and a password being typed) survive every change
                model: Network.networks

                delegate: Column {
                    id: net
                    required property string path
                    required property string name
                    required property int security
                    required property int strength
                    required property bool known
                    required property bool connected
                    // iwd waits for this network's password (a saved one whose password changed)
                    readonly property bool iwdAsks: Network.asking && Network.busyPath === net.path
                    readonly property bool asking: list.asking === net.path || net.iwdAsks
                    readonly property string armed: confirm.armedFor(net.path)
                    // open and enterprise networks take no password here
                    readonly property bool needsPassword: net.security === Network.Psk && !net.known
                    width: nets.width

                    ListRow {
                        icon: Icons.wifi[net.strength]
                        title: net.name
                        subtitle: net.armed === "disconnect" ? "Click again to disconnect"
                            : net.armed === "forget" ? "Click again to forget it"
                            : net.iwdAsks ? "Password needed"
                            : Network.connecting && Network.busyPath === net.path ? "Connecting…"
                            : net.connected ? "Connected" : net.known ? "Saved" : ""
                        subtitleColor: net.armed ? Theme.danger : Theme.subtext
                        active: net.connected
                        clickable: !net.connected
                        onClicked: {
                            confirm.reset()
                            if (net.iwdAsks) Network.cancelPassword()
                            else if (net.needsPassword) list.asking = net.asking ? "" : net.path
                            else Network.connect(net.path, "")
                        }

                        Text {
                            visible: net.security !== Network.Open
                            anchors.verticalCenter: parent.verticalCenter
                            text: Icons.lock
                            color: Theme.subtext
                            font.family: Theme.iconFont
                            font.pixelSize: 12
                        }
                        IconButton {
                            visible: net.connected
                            size: 26
                            icon: Icons.disconnect
                            onClicked: if (confirm.ask("disconnect", net.path)) Network.disconnect()
                        }
                        IconButton {
                            visible: net.known
                            size: 26
                            icon: Icons.forget
                            onClicked: if (confirm.ask("forget", net.path)) Network.forget(net.path)
                        }
                    }

                    // a new secured network's password, or the one iwd asks for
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
                            // only Enter or the button sends it, never leaving the field
                            applyOnLeave: false
                            placeholder: "Password"
                            onEdited: v => { if (v) { Network.connect(net.path, v); reset(); list.asking = "" } }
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
