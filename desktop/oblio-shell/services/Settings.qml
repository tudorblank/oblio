// SPDX-License-Identifier: GPL-3.0-or-later
// Oblio's settings, saved in ~/.local/state/quickshell/by-shell/oblio/settings.json: the store. Keys,
// kinds, defaults and ranges come from services/SettingsSchema.qml; set() refuses what doesn't fit and
// says why. Reading: an older file is migrated (and saved at once), a value out of its range is pulled
// in, a wrong one is skipped; a file that doesn't parse, or comes from a newer Oblio, is kept aside and
// never written over (readOnly) until something changes. A store only: services read it and push
// (HyprConfig to Hyprland, SystemTheme to the system). IPC `settings set KEY JSON` answers ok or the error.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    readonly property alias opts: adapter
    readonly property string file: Quickshell.statePath("settings.json")

    // the file has been read (or found missing or broken): until then opts are the defaults
    property bool ready: false
    // the file couldn't be used: it was copied aside and nothing is written until something changes
    property bool readOnly: false
    // texts this shell wrote or read: the file watch brings them back, they aren't news
    property list<string> known: []
    // saved right after the change (once for all the changes of one moment): a reload has no
    // destruction step to save one that waits
    property bool saveQueued: false
    property bool previewed: false
    property bool filled: false

    // the keys kept in the file
    readonly property list<string> stored: SettingsSchema.keys.map(k => k.key)
    function option(key: string): var { return SettingsSchema.option(key) }
    function copy(v: var): var { return v !== null && typeof v === "object" ? JSON.parse(JSON.stringify(v)) : v }
    function defaultOf(key: string): var {
        const o = option(key)
        return o ? copy(o.default) : undefined
    }

    // "" when set, else why not. preview: shown at once, saved by the set() that ends it (a slider
    // while it's dragged)
    function set(key: string, value: var, preview: bool): string {
        fill()
        const opt = option(key)
        if (!opt) return refuse(key, value, "no such setting")
        value = Schema.normalize(opt, value)
        const err = Schema.check(opt, value)
        if (err) return refuse(key, value, err)
        if (preview) {
            adapter[key] = value
            previewed = true
            return ""
        }
        if (adapter[key] === value && !previewed) return ""
        previewed = false
        adapter[key] = value
        keepEdgesApart(key)
        readOnly = false
        queueSave()
        return ""
    }
    function queueSave(): void {
        if (saveQueued) return
        saveQueued = true
        Qt.callLater(save)
    }
    function refuse(key: string, value: var, why: string): string {
        const text = `${key} = ${JSON.stringify(value)}: ${why}`
        console.warn("Settings:", text)
        return text
    }

    // the edge panel settings of a prefix ("bar", "dock") as one value
    function edge(prefix: string): var {
        const o = adapter
        return {
            edge: o[prefix + "Edge"], shape: o[prefix + "Shape"], roundness: o[prefix + "Roundness"],
            length: o[prefix + "Length"], lengthPercent: o[prefix + "LengthPercent"], mode: o[prefix + "Mode"],
            size: o[prefix + "Size"],
        }
    }
    function setEdge(prefix: string, name: string, value: var, preview: bool): string {
        return set(prefix + name, value, preview)
    }

    // The edge panels never share an edge: the one that was just moved or turned on keeps its edge,
    // another one on it goes to the first free edge in its own order. One that's off doesn't count.
    // var: { prefix, enabled (the key that turns it on, "" for always), order }
    readonly property var edgePanels: [
        { prefix: "bar", enabled: "barEnabled", order: ["top", "bottom", "left", "right"] },
        { prefix: "dock", enabled: "", order: ["bottom", "left", "right", "top"] },
    ]
    function keepEdgesApart(changed: string): void {
        const on = root.edgePanels.filter(p => p.enabled === "" || adapter[p.enabled])
        const kept = on.find(p => changed === p.prefix + "Edge" || changed === p.enabled)
        if (!kept) return
        for (const p of on) {
            if (p === kept || adapter[p.prefix + "Edge"] !== adapter[kept.prefix + "Edge"]) continue
            const taken = on.filter(x => x !== p).map(x => adapter[x.prefix + "Edge"])
            adapter[p.prefix + "Edge"] = p.order.find(e => !taken.includes(e))
        }
    }

    // every key at its default, once, before anything is read
    function fill(): void {
        if (filled) return
        filled = true
        for (const key of stored) {
            if (!(key in adapter)) console.error("Settings: no property for", key)
            else adapter[key] = defaultOf(key)
        }
    }

    function load(text: string): void {
        fill()
        if (known.includes(text)) return
        let data = null
        try { data = JSON.parse(text) } catch (e) {}
        const version = Schema.kindOf(data) === "map" ? (data.version ?? 1) : 0
        if (typeof version !== "number" || version < 1 || version > SettingsSchema.version) {
            const why = version ? `is from a newer Oblio (format ${version})` : "doesn't parse"
            const aside = root.file + (version ? ".v" + version + "-" : ".bad-") + Qt.formatDateTime(new Date(), "yyyyMMdd-HHmmss")
            console.warn(`Settings: ${root.file} ${why}; kept as ${aside}` + (ready ? ", settings unchanged" : ", running on defaults"))
            Quickshell.execDetached(["cp", "-n", root.file, aside])
            remember(text)
            readOnly = true
            ready = true
            return
        }
        SettingsSchema.migrate(data, version)
        for (const key of stored) {
            const opt = option(key)
            if (!(key in data)) {
                adapter[key] = defaultOf(key)
                continue
            }
            let v = Schema.normalize(opt, data[key])
            if (opt.kind === "number" && typeof v === "number" && isFinite(v) && Schema.check(opt, v)) {
                const fixed = Schema.clamp(opt, opt.decimals > 0 ? v : Math.round(v))
                console.warn("Settings:", key, v, "out of range, using", fixed)
                v = fixed
            }
            const err = Schema.check(opt, v)
            if (err) console.warn("Settings: ignored", key, JSON.stringify(data[key]) + ":", err)
            else adapter[key] = v
        }
        remember(text)
        readOnly = false
        ready = true
        if (version < SettingsSchema.version) {
            console.info(`Settings: ${root.file} moved from format ${version} to ${SettingsSchema.version}`)
            queueSave()
        }
    }
    function remember(text: string): void { known = known.concat([text]).slice(-8) }
    function save(): void {
        saveQueued = false
        if (readOnly || !ready) return
        const out = { version: SettingsSchema.version }
        for (const key of stored.slice().sort()) out[key] = adapter[key]
        const text = JSON.stringify(out, null, 4) + "\n"
        remember(text)
        settingsFile.setText(text)
    }

    Component.onCompleted: {
        fill()
        // read at once, so what's built next starts from the user's settings, not the defaults
        const text = settingsFile.text()
        if (settingsFile.loaded) load(text)
        Quickshell.execDetached(["mkdir", "-p", Quickshell.stateDir])
    }
    // on quit (a reload runs no destructors)
    Component.onDestruction: if (saveQueued) save()

    FileView {
        id: settingsFile
        path: root.file
        watchChanges: true
        blockLoading: true
        blockWrites: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: root.load(text())
        onLoadFailed: { root.fill(); root.ready = true }
    }

    // `qs -p ~/.config/oblio-shell ipc call settings set gapsOut 10` (value is JSON: 10, true, '"#5b9cf5"');
    // toggle, open, page ID and close go to the panel (kept here for binds.lua and scripts)
    IpcHandler {
        target: "settings"
        function set(key: string, value: string): string {
            let v
            try { v = JSON.parse(value) } catch (e) { return root.refuse(key, value, "not JSON") }
            return root.set(key, v) || "ok"
        }
        function get(key: string): string {
            const opt = root.option(key)
            return opt ? JSON.stringify(root.opts[key]) : "no such setting"
        }
        function toggle(): void { Menus.request("settings", "toggle") }
        function open(): void { Menus.request("settings", "open") }
        function page(id: string): void { Menus.request("settings", "open", id) }
        function close(): void { Menus.request("settings", "close") }
    }

    // one property per stored key, with its type; defaults and ranges are in SettingsSchema.qml. var: JSON
    // values the Schema checks as maps or lists (Array.isArray), which a typed list wouldn't pass
    QtObject {
        id: adapter

        property var displays

        property bool barEnabled
        property string barEdge
        property string barShape
        property int barRoundness
        property string barLength
        property int barLengthPercent
        property string barMode
        property int barSize
        property string barIslands
        property var barWidgets

        property bool notifyDnd

        property var dockPinned
        property string dockEdge
        property string dockShape
        property int dockRoundness
        property string dockLength
        property int dockLengthPercent
        property string dockMode
        property int dockSize
        property string dockAlign
        property bool dockMagnify
        property bool dockMutedMinimized
        property bool dockDivider

        property string focusMode
        property string layout
        property int gapsIn
        property int gapsOut
        property int borderSize
        property int rounding

        property string themeMode
        property string accent
        property string fontUi
        property string fontMono
        property int fontSize
        property bool animations
        property int animationSpeed
        property int shadowOpacity
        property int shadowSize
        property int shadowSpread

        property var parts
        property var styles

        property string wallpaper
        property string lockWallpaper
        property string wallpaperLock
        property string wallpaperFolder

        property bool batteryAlertLow
        property int batteryLow
        property bool batteryAlertHigh
        property int batteryHigh

        property real sensitivity
        property bool naturalScroll
        property bool touchpadNaturalScroll
        property int repeatRate
        property int repeatDelay

        property string terminal
        property string fileManager
    }
}
