// SPDX-License-Identifier: GPL-3.0-or-later
// The shell's parts: everything it draws on a layer of its own, defined once here. A part is an id,
// a name and an icon (Settings, style pickers), its layer namespaces (the first is its own window's)
// and its options. Styles gives each part a look (services/Styles.qml), and Hyprland a rule for its
// layers; surfaces/Overlay.qml and surfaces/Card.qml draw a part from its id; a part with options
// gets a Settings page built from them (settings/kit/PartPage.qml).
// options: in the format of services/Schema.qml (key, label, kind, default, choices or from/to/step/unit,
// about), like the bar's widgets' and Settings' own. Values live in Settings.opts.parts, by part then
// key; option() falls back to the default here, set() refuses what doesn't fit.
// floor: the alpha Hyprland doesn't blur under, so what a surface draws around itself stays clear.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: root

    // var: a list of plain part objects (the schema above)
    readonly property var list: [
        { id: "bar", name: "Bar", icon: Icons.bar, namespaces: ["oblio-bar"] },
        { id: "dock", name: "Dock", icon: Icons.dock, namespaces: ["oblio-dock"] },
        // the Desktop folder's files over the wallpaper (services/Desktop.qml)
        { id: "desktop", name: "Desktop", icon: Icons.desktop, namespaces: ["oblio-desktop"],
          subtitle: "Files in your Desktop folder, over the wallpaper",
          options: [
            { key: "enabled", label: "Desktop icons", kind: "toggle", default: true },
            { key: "placement", label: "Placement", about: "Where an icon stays when you move it", kind: "choice",
              default: "free", choices: [{ value: "free", label: "Anywhere" }, { value: "grid", label: "Grid" }] },
            { key: "arrange", label: "Keep arranged by", about: "Sorted into the grid as files come and go",
              kind: "list", default: "none",
              choices: [{ value: "none", label: "None" }, { value: "name", label: "Name" }, { value: "kind", label: "Kind" },
                        { value: "modified", label: "Date modified" }, { value: "size", label: "Size" }] },
            { key: "iconSize", label: "Icon size", kind: "number", default: 64, from: 32, to: 128, step: 8, unit: " px" },
            { key: "spacing", label: "Spacing", about: "Room around each icon", kind: "number",
              default: 8, from: 0, to: 32, step: 2, unit: " px" },
            { key: "labelLines", label: "Name lines", about: "Longer names end in …", kind: "number", default: 2, from: 1, to: 3 },
            { key: "hidden", label: "Hidden files", about: "Names starting with a dot", kind: "toggle", default: false },
          ] },
        // everything the shell opens over the desktop for a moment: the bar's popups, right-click
        // menus, the dock's window previews, notification cards, the color picker
        { id: "menus", name: "Menus", icon: Icons.menu, namespaces: ["oblio-popup", "oblio-previews", "oblio-notifications"] },
        { id: "settings", name: "Settings", icon: Icons.settings, namespaces: ["oblio-settings"], floor: 0.12 },
        { id: "search", name: "Search Tool", icon: Icons.search, namespaces: ["oblio-search"],
          subtitle: "Apps by name, description or keyword (SUPER+R)",
          options: [
            { key: "width", label: "Width", about: "While you type; it starts narrower", kind: "number",
              default: 560, from: 400, to: 900, step: 20, unit: " px" },
            { key: "rows", label: "Results shown", about: "More scroll", kind: "number", default: 6, from: 3, to: 12 },
            { key: "top", label: "Height on the screen", about: "How far down from the top it opens", kind: "number",
              default: 20, from: 5, to: 50, unit: "%" },
            { key: "details", label: "Descriptions", about: "What each app is, under its name", kind: "toggle", default: true },
          ] },
    ]
    function part(id: string): var { return root.list.find(p => p.id === id) ?? null }
    // a part's own window's layer namespace
    function namespace(id: string): string { return root.part(id)?.namespaces[0] ?? "" }

    function definition(id: string, key: string): var { return (part(id)?.options ?? []).find(o => o.key === key) ?? null }
    // a part's option: what Settings has (when it fits), else its default
    function option(id: string, key: string): var {
        const def = definition(id, key)
        const saved = Settings.opts.parts?.[id]?.[key]
        if (saved !== undefined && def && !Schema.check(def, saved)) return saved
        return def?.default
    }
    // "" when set, else why not. preview: shown, saved by the set() that follows (a slider's drag)
    function set(id: string, key: string, value: var, preview: bool): string {
        const def = definition(id, key)
        value = def ? Schema.normalize(def, value) : value
        const err = def ? Schema.check(def, value) : "no such option"
        if (err) return Settings.refuse(`parts.${id}.${key}`, value, err)
        if (option(id, key) === value && !preview && !Settings.previewed) return ""
        const all = JSON.parse(JSON.stringify(Settings.opts.parts ?? {}))
        all[id] = Object.assign(all[id] ?? {}, { [key]: value })
        return Settings.set("parts", all, preview)
    }
}
