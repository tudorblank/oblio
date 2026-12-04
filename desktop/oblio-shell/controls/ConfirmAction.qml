// SPDX-License-Identifier: GPL-3.0-or-later
// Click twice to do something that can't be undone (log out, disconnect, forget): the first
// ask() arms it and returns false, a second ask() for the same action and target returns true.
// Asking for anything else, or reset(), disarms it.
import QtQuick

QtObject {
    id: root

    property string action: ""
    property string target: ""

    function ask(action: string, target: string): bool {
        if (root.armed(action, target)) { root.reset(); return true }
        root.action = action
        root.target = target
        return false
    }
    function armed(action: string, target: string): bool { return root.action === action && root.target === target }
    function armedFor(target: string): string { return root.target === target ? root.action : "" }
    function reset(): void { root.action = ""; root.target = "" }
}
