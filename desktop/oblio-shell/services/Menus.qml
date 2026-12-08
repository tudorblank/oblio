// SPDX-License-Identifier: GPL-3.0-or-later
// The shell's open menus (surfaces/Overlay.qml: settings, search, popovers). While one is open
// Hyprland switches to the "oblio-menu" submap (binds.lua), where no keybind reaches the windows;
// SUPER+Q there closes them; Escape leaves the submap when the shell is gone (SUPER+SHIFT+R restarts it).
// The menu keys (binds.lua) arrive as Hyprland global shortcuts (quickshell:oblio-NAME): no process
// per key. The one IPC surface for menus is here too: `qs -p ~/.config/oblio-shell ipc call menus ...`.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Singleton {
    id: root

    // each menu has close()
    property list<QtObject> open: []
    readonly property bool any: root.open.length > 0

    function add(menu: QtObject): void { if (!root.open.includes(menu)) root.open = root.open.concat([menu]) }
    function remove(menu: QtObject): void { root.open = root.open.filter(m => m !== menu) }
    function closeAll(): void { for (const m of root.open.slice()) m.close() }

    // asks a part (services/Parts.qml) to open, toggle..., with what it takes; the part listens
    signal requested(string part, string action, string arg)
    // arg may be left out (var: a string parameter would make that "undefined")
    function request(part: string, action: string, arg: var): void { root.requested(part, action, arg ?? "") }
    // opens Settings (SUPER+I), on a page by its id ("bar", services/SettingsPages.qml) or where it was
    function openSettings(page: var): void { root.request("settings", "open", page) }

    function submap(name: string): void { Hypr.dsp("submap", name) }
    onAnyChanged: submap(any ? "oblio-menu" : "reset")
    // a shell that restarted with a menu open
    Component.onCompleted: submap("reset")

    GlobalShortcut {
        name: "oblio-search"
        description: "Search"
        onPressed: root.request("search", "toggle")
    }
    GlobalShortcut {
        name: "oblio-settings"
        description: "Settings"
        onPressed: root.request("settings", "toggle")
    }
    GlobalShortcut {
        name: "oblio-close"
        description: "Close the shell's menus"
        onPressed: root.closeAll()
    }

    IpcHandler {
        target: "menus"
        function close(): void { root.closeAll() }
        // the right keybind mode for what's open
        function sync(): void { root.submap(root.any ? "oblio-menu" : "reset") }
        // qs -p ~/.config/oblio-shell ipc call menus request search toggle
        function request(part: string, action: string): void { root.request(part, action) }
    }
}
