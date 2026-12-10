// SPDX-License-Identifier: GPL-3.0-or-later
// Log out, sleep, restart, shut down (services/Session.qml). The ones that end the session ask for
// a second click.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.controls
import qs.surfaces

Column {
    id: list

    signal done()      // something was chosen

    readonly property var actions: [   // var: maps with a run function
        { id: "suspend", icon: Icons.sleep, text: "Sleep", run: () => Session.suspend() },
        { id: "logout", icon: Icons.logout, text: "Log out", confirm: true, run: () => Session.logout() },
        { id: "reboot", icon: Icons.restart, text: "Restart", confirm: true, run: () => Session.reboot() },
        { id: "poweroff", icon: Icons.power, text: "Shut down", confirm: true, run: () => Session.poweroff() },
    ]

    ConfirmAction { id: confirm }
    Repeater {
        model: list.actions
        MenuEntry {
            id: action
            required property var modelData   // var: one of list.actions
            readonly property bool asking: confirm.armed(action.modelData.id, "")
            icon: action.modelData.icon
            text: action.asking ? `Click again to ${action.modelData.text.toLowerCase()}` : action.modelData.text
            danger: action.asking
            onClicked: {
                if (action.modelData.confirm && !confirm.ask(action.modelData.id, "")) return
                list.done()
                action.modelData.run()
            }
        }
    }
}
