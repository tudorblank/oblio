// SPDX-License-Identifier: GPL-3.0-or-later
// The Settings pages, in the sidebar's order, each with a stable id (Menus.openSettings(id), IPC
// `settings page ID`): title, icon, subtitle, then what it shows. page: a hand-made page
// (settings/pages, by name in SettingsPanel); schema: groups of Settings keys, drawn by
// settings/kit/SchemaPage.qml; part: a shell part's options (services/Parts.qml, settings/kit/PartPage.qml).
// draft: the service whose edits wait for Apply, shown in the panel's banner (draftText, draftAccent):
// dirty, applyEdits(), discard(), and revert() if it has one; closing Settings drops the edits. A
// draft whose applied change waits to be kept (confirming, secondsLeft, keep(), revert()) shows
// keepText on every page.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: root

    // var: a list of plain page entries
    readonly property var list: [
        { id: "display", title: "Display", icon: Icons.display, subtitle: "Resolution, refresh rate, scale and arrangement",
          page: "display", draft: Displays, draftText: "Display changes not applied yet",
          keepText: "Keep these display settings?" },
        { id: "bar", title: "Bar", icon: Icons.bar, subtitle: "Its widgets, where it sits and its shape", page: "bar" },
        { id: "dock", title: "Dock", icon: Icons.dock, subtitle: "Where it sits, its shape and its icons", page: "dock" },
        { id: "windows", title: "Windows", icon: Icons.windows, subtitle: "Tiling, gaps, borders and focus",
          schema: [{ title: "FOCUS", keys: ["focusMode"] },
                   { title: "TILING", keys: ["layout", "gapsIn", "gapsOut"] },
                   { title: "WINDOWS", keys: ["borderSize", "rounding"] }] },
        { id: "appearance", title: "Appearance", icon: Icons.appearance,
          subtitle: "Light or dark, accent color, styles, fonts and animations", page: "appearance" },
        { id: "wallpaper", title: "Wallpaper", icon: Icons.wallpaper, subtitle: "Pictures for the desktop and the lock screen",
          page: "wallpaper", draft: Wallpaper, draftText: "Apply the wallpaper changes?", draftAccent: true },
        { id: "input", title: "Input", icon: Icons.input, subtitle: "Mouse, touchpad and keyboard",
          schema: [{ title: "MOUSE AND TOUCHPAD", keys: ["sensitivity", "naturalScroll", "touchpadNaturalScroll"] },
                   { title: "KEYBOARD", keys: ["repeatRate", "repeatDelay"] }] },
        { id: "battery", title: "Battery", icon: Icons.battery[8], subtitle: "Its state and the low and charged alerts", page: "battery" },
    ].concat(Parts.list.filter(p => p.options).map(p => ({ id: p.id, title: p.name, icon: p.icon, subtitle: p.subtitle ?? "", part: p.id })))

    // a page's index by its id (or, from older callers, its title); -1: none
    function find(key: string): int {
        const k = key.toLowerCase()
        const i = root.list.findIndex(p => p.id === k)
        return i >= 0 ? i : root.list.findIndex(p => p.title.toLowerCase() === k)
    }
}
