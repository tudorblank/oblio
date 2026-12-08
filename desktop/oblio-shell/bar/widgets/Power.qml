// SPDX-License-Identifier: GPL-3.0-or-later
// Log out, sleep, restart, shut down (services/Session.qml). The ones that end the session ask for
// a second click.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.controls
import qs.surfaces
import qs.bar

BarWidget {
    id: w

    length: row.length
    popup: panel
    popupWidth: Theme.popupWidthPower

    readonly property var actions: [
        { id: "suspend", icon: Icons.sleep, text: "Sleep", run: () => Session.suspend() },
        { id: "logout", icon: Icons.logout, text: "Log out", confirm: true, run: () => Session.logout() },
        { id: "reboot", icon: Icons.restart, text: "Restart", confirm: true, run: () => Session.reboot() },
        { id: "poweroff", icon: Icons.power, text: "Shut down", confirm: true, run: () => Session.poweroff() },
    ]

    IconValue { id: row; widget: w; icon: Icons.power }

    Component {
        id: panel
        Column {
            id: list
            ConfirmAction { id: confirm }
            Repeater {
                model: w.actions
                MenuEntry {
                    required property var modelData
                    readonly property bool asking: confirm.armed(modelData.id, "")
                    icon: modelData.icon
                    text: asking ? `Click again to ${modelData.text.toLowerCase()}` : modelData.text
                    danger: asking
                    onClicked: {
                        if (modelData.confirm && !confirm.ask(modelData.id, "")) return
                        w.bar.closePopup()
                        modelData.run()
                    }
                }
            }
        }
    }
}
