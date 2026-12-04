// SPDX-License-Identifier: GPL-3.0-or-later
// The shell's open menus (controls/Overlay.qml: settings, search, popovers). While one is open
// Hyprland switches to the "oblio-menu" submap (binds.lua), where no keybind reaches the windows;
// SUPER+Q there closes them; Escape leaves the submap when the shell is gone (SUPER+SHIFT+R restarts it).
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Singleton {
    id: root

    // each menu has close()
    property var open: []
    readonly property bool any: open.length > 0

    function add(menu) { if (!open.includes(menu)) open = open.concat([menu]) }
    function remove(menu) { open = open.filter(m => m !== menu) }
    function closeAll() { for (const m of open.slice()) m.close() }

    // asks a part (services/Parts.qml) to open, toggle..., with what it takes; the part listens
    signal requested(string part, string action, string arg)
    function request(part, action, arg) { requested(part, action, arg ?? "") }
    // opens Settings (SUPER+I), on a page by its title ("Bar") or where it was
    function openSettings(page) { request("settings", "open", page) }

    function submap(name) { Hyprland.dispatch(`hl.dsp.submap("${name}")`) }
    onAnyChanged: submap(any ? "oblio-menu" : "reset")
    // a shell that restarted with a menu open
    Component.onCompleted: submap("reset")
    // started with the shell (shell.qml keeps Menus): Hyprland gets the settings at once
    readonly property var hyprConfig: HyprConfig

    IpcHandler {
        target: "menus"
        function close(): void { root.closeAll() }
        // the right keybind mode for what's open
        function sync(): void { root.submap(root.any ? "oblio-menu" : "reset") }
        // qs -p ~/.config/oblio-shell ipc call menus request search toggle
        function request(part: string, action: string): void { root.request(part, action) }
    }
}
