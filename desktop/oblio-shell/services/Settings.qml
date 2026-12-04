// SPDX-License-Identifier: GPL-3.0-or-later
// Oblio's settings, saved in ~/.local/state/quickshell/by-shell/oblio/settings.json.
// Hyprland choices are applied live and also written to ~/.config/hypr/settings.lua,
// which hyprland.lua loads last.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Singleton {
    id: root

    readonly property string hyprDir: (Quickshell.env("XDG_CONFIG_HOME") || Quickshell.env("HOME") + "/.config") + "/hypr"
    readonly property alias opts: adapter
    readonly property string file: Quickshell.statePath("settings.json")

    // the file has been read (or found missing or broken): until then opts are the defaults
    property bool ready: false
    // the file didn't parse: it was copied aside and nothing is written until something changes
    property bool readOnly: false
    // each key's default and type, taken from opts before anything is read
    property var defaults: ({})
    // texts this shell wrote or read: the file watch brings them back, they aren't news
    property var known: []

    // preview: shown at once, saved by the set() that ends it (a slider while it's dragged)
    function set(key, value, preview) {
        takeDefaults()
        if (!(key in defaults)) return console.warn("Settings: no key", key)
        if (!fits(key, value)) return console.warn("Settings: wrong type for", key, JSON.stringify(value))
        if (preview) {
            adapter[key] = value
            previewed = true
            return
        }
        if (adapter[key] === value && !previewed) return
        previewed = false
        adapter[key] = value
        if (key === "barEdge" || key === "dockEdge" || key === "barEnabled") keepEdgesApart(key)
        readOnly = false
        if (!saveQueued) {
            saveQueued = true
            Qt.callLater(save)
        }
    }
    // saved right after the change (once for all the changes of one moment): a reload has no
    // destruction step to save one that waits
    property bool saveQueued: false
    property bool previewed: false

    // the bar and the dock never share an edge: the one that didn't just move goes to a free one
    function keepEdgesApart(changed) {
        const o = adapter
        if (!o.barEnabled || o.barEdge !== o.dockEdge) return
        const moveDock = changed !== "dockEdge"
        const order = moveDock ? ["bottom", "left", "right", "top"] : ["top", "bottom", "left", "right"]
        const free = order.find(e => e !== (moveDock ? o.barEdge : o.dockEdge))
        o[moveDock ? "dockEdge" : "barEdge"] = free
    }

    // a value has its default's kind: number, bool, string, list or map
    function kind(v) { return Array.isArray(v) ? "list" : v === null ? "null" : typeof v }
    function fits(key, v) {
        const d = defaults[key]
        if (v !== null && typeof v === "object" && !Array.isArray(v) && v.length !== undefined) v = Array.from(v)
        // the bar's layout from before islands is a map
        return (kind(v) === kind(d) || key === "barWidgets" && kind(v) === "object") && (typeof v !== "number" || isFinite(v))
    }

    function load(text) {
        takeDefaults()
        if (known.includes(text)) return
        let data = null
        try { data = JSON.parse(text) } catch (e) {}
        if (kind(data) !== "object") {
            const bad = root.file + ".bad-" + Qt.formatDateTime(new Date(), "yyyyMMdd-HHmmss")
            console.warn("Settings: " + root.file + " doesn't parse; kept as " + bad + (ready ? ", settings unchanged" : ", running on defaults"))
            Quickshell.execDetached(["cp", "-n", root.file, bad])
            remember(text)
            readOnly = true
        } else {
            for (const key in defaults) {
                if (!(key in data)) adapter[key] = JSON.parse(JSON.stringify(defaults[key]))
                else if (fits(key, data[key])) adapter[key] = data[key]
                else console.warn("Settings: ignored", key, JSON.stringify(data[key]))
            }
            remember(text)
            readOnly = false
        }
        ready = true
    }
    function remember(text) { known = known.concat([text]).slice(-8) }
    function save() {
        saveQueued = false
        if (readOnly || !ready) return
        const out = {}
        for (const key of Object.keys(defaults).sort()) out[key] = adapter[key]
        const text = JSON.stringify(out, null, 4) + "\n"
        remember(text)
        settingsFile.setText(text)
    }

    function takeDefaults() {
        if (Object.keys(defaults).length) return
        const d = {}
        for (const key in adapter) {
            const v = adapter[key]
            if (key !== "objectName" && typeof v !== "function") d[key] = JSON.parse(JSON.stringify(v))
        }
        defaults = d
    }
    Component.onCompleted: {
        takeDefaults()
        // read at once, so what's built next starts from the user's settings, not the defaults
        const text = settingsFile.text()
        if (settingsFile.loaded) load(text)
        Quickshell.execDetached(["mkdir", "-p", Quickshell.stateDir])
    }
    // on quit (a reload runs no destructors: the next shell writes settings.lua at its start)
    Component.onDestruction: {
        if (saveQueued) save()
        if (hyprTimer.running) writeHypr()
    }

    FileView {
        id: settingsFile
        path: root.file
        watchChanges: true
        blockLoading: true
        blockWrites: true
        printErrors: false
        onFileChanged: reload()
        onLoaded: root.load(text())
        onLoadFailed: root.ready = true
    }

    function hyprLua() {
        const o = adapter
        return `hl.config({
    general = {
        layout = "${o.layout}",
        gaps_in = ${o.gapsIn},
        gaps_out = ${o.gapsOut},
        border_size = ${o.borderSize},
        col = {
            active_border = "rgba(${Theme.accentHex.slice(1)}ee)",
            inactive_border = "${Theme.dark ? "rgba(595959aa)" : "rgba(b4b4bcaa)"}",
        },
    },
    decoration = {
        rounding = ${o.rounding},
        -- black only ever darkens what's under it, like a shadow multiplied over the desktop
        shadow = {
            enabled = ${o.shadowOpacity > 0},
            range = ${o.shadowSize},
            render_power = ${o.shadowSpread},
            color = 0x${Math.round(o.shadowOpacity / 100 * 255).toString(16).padStart(2, "0")}000000,
        },
    },
    input = {
        follow_mouse = ${o.focusKeyboard ? 1 : o.focusScroll ? 2 : 0},
        -- with click to focus, moving between tiled and floating windows mustn't move focus either
        float_switch_override_focus = ${o.focusKeyboard ? 1 : 0},
        sensitivity = ${o.sensitivity.toFixed(2)},
        natural_scroll = ${o.naturalScroll},
        repeat_rate = ${o.repeatRate},
        repeat_delay = ${o.repeatDelay},
        touchpad = { natural_scroll = ${o.touchpadNaturalScroll} },
    },
})
-- animations on or off, and their speed (modules/animations.lua)
if oblio and oblio.animate then oblio.animate(${(100 / Math.max(10, o.animationSpeed)).toFixed(3)}, ${o.animations}) end
`
    }

    // Settings > Display: one rule per monitor
    function displaysLua() {
        const keys = Object.keys(adapter.displays)
        if (!keys.length) return ""
        return "\n" + keys.map(k => Displays.rule(k, adapter.displays[k]) + "\n").join("")
    }

    // settings.lua is one text: Hyprland's settings, the monitors and the style rules
    // (services/Styles.qml). Hyprland gets the same settings and rules live (Styles sends its
    // own), and again after each reload of its config
    readonly property string hyprConfig: hyprLua()
    readonly property string hyprText: "-- written by Oblio's settings (SUPER+I), edits here get overwritten\n"
        + hyprConfig + displaysLua() + "\n" + Styles.hyprRules + "\n"
    // written once the file is read and oblio-glass was looked for, so the rules are the real ones
    readonly property bool hyprReady: ready && !readOnly && Glass.probed
    property string hyprWritten: ""
    function writeHypr() {
        hyprTimer.stop()
        if (!hyprReady || hyprText === hyprWritten) return
        hyprWritten = hyprText
        hyprFile.setText(hyprText)
    }
    onHyprTextChanged: if (hyprReady) hyprTimer.restart()
    onHyprReadyChanged: if (hyprReady) { writeHypr(); applyLive() }
    Timer {
        id: hyprTimer
        interval: 400
        onTriggered: root.writeHypr()
    }

    // live: at most once a frame, never held back by more changes
    onHyprConfigChanged: if (hyprReady && !liveTimer.running) liveTimer.start()
    function applyLive() { Hyprland.dispatch(`function() ${root.hyprConfig} end`) }
    Timer {
        id: liveTimer
        interval: 16
        onTriggered: root.applyLive()
    }
    Connections {
        target: Hyprland
        function onRawEvent(event) {
            if (event.name !== "configreloaded" || !root.hyprReady) return
            root.writeHypr()
            root.applyLive()
        }
    }

    FileView {
        id: hyprFile
        path: root.hyprDir + "/settings.lua"
        blockLoading: false
        preload: false
    }

    // the keys and their defaults; display: monitor key ("desc:..." or name) -> { resolution, rate, scale, transform, position, mirror, disabled }
    QtObject {
        id: adapter
        property var displays: ({})

        // edge panels (edges/EdgePanel.qml), the same settings for each prefix:
        //   Edge top|bottom|left|right, Shape floating|attached|full, Roundness 0..100 (square ..
        //   round ends), Length fit|fixed, LengthPercent (fixed: 0 just fits the content, 100 spans
        //   the edge), Mode always|autohide|smart, Size (thickness, px). Their look is a style.
        property bool barEnabled: true
        property string barEdge: "top"
        property string barShape: "floating"
        property int barRoundness: 100
        property string barLength: "fixed"
        property int barLengthPercent: 100
        property string barMode: "always"
        property int barSize: 35
        // floating bar: one surface (bar) or one per island (sections)
        property string barIslands: "sections"
        // services/BarWidgets.qml: the bar's islands in order, { uid, style, widgets: [{ uid, type, ...options }] }
        property var barWidgets: [
            { uid: "start", style: "continuous", widgets: [{ uid: "settings", type: "settings" }] },
            { uid: "center", style: "continuous", widgets: [
                { uid: "brightness", type: "brightness" }, { uid: "volume", type: "volume" },
                { uid: "spacer-left", type: "spacer", length: 132 },
                { uid: "clock", type: "clock", format: "d MMM   HH:mm", language: "en_US" },
                { uid: "workspaces", type: "workspaces" }, { uid: "media", type: "media", hideIdle: true },
                { uid: "spacer-right", type: "spacer", length: 132 },
                { uid: "notifications", type: "notifications" }, { uid: "network", type: "network" },
                { uid: "bluetooth", type: "bluetooth" }, { uid: "battery", type: "battery" }] },
            { uid: "end", style: "continuous", widgets: [{ uid: "power", type: "power" }] },
        ]

        // notifications: Do Not Disturb keeps them in the list without showing cards
        property bool notifyDnd: false

        // dock: pinned apps are desktop file ids (without .desktop)
        property var dockPinned: ["org.gnome.Nautilus", "Alacritty"]
        property string dockEdge: "bottom"
        property string dockShape: "floating"
        property int dockRoundness: 100
        property string dockLength: "fit"
        property int dockLengthPercent: 40
        property string dockMode: "always"
        property int dockSize: 52
        property bool dockMagnify: true
        property bool dockDivider: true
        // where the icons sit along a dock longer than they need (full, or a fixed length):
        // start (left / top) | center | end (right / bottom)
        property string dockAlign: "center"
        // previews of minimized windows in muted colors
        property bool dockMutedMinimized: true

        // windows
        property string layout: "dwindle"
        property int gapsIn: 5
        property int gapsOut: 20
        property int borderSize: 2
        property int rounding: 10
        // keyboard focus follows the pointer (follow_mouse 1); otherwise click to focus,
        // with scrolling still going to the window under the pointer (2) or not (0)
        property bool focusKeyboard: false
        property bool focusScroll: true

        // look (Theme.qml); a font that isn't installed falls back to Inter / monospace
        property string themeMode: "dark"    // dark | light
        property string accent: "#e6c784"
        property string fontUi: "SF Pro"
        property string fontMono: "JetBrains Mono"
        property int fontSize: 11            // points, for apps; the shell scales its own text
        // animations, and their speed (% of their own pace: 200 = twice as fast), for windows,
        // workspaces and the shell (Theme.ms)
        property bool animations: true
        property int animationSpeed: 100
        // windows' drop shadow: opacity (%, 0 = none), size (px), spread (1 soft .. 4 hard edge)
        property int shadowOpacity: 93
        property int shadowSize: 4
        property int shadowSpread: 3

        // the shell's parts' options (services/Parts.qml), by part then key: only the ones changed
        property var parts: ({})

        // styles (services/Styles.qml): Default first, then the ones made in Settings; targets are
        // shell parts (services/Parts.qml), "apps" or "app:CLASS"
        property var styles: [
            { uid: "default", name: "Default", material: "blur", opacity: 30, tint: "theme", tintLight: "theme",
              blur: 6, contrast: 89, saturation: 112, noise: 6, targets: [] },
        ]

        // wallpaper (services/Wallpaper.qml): picture paths, "" = none; the lock screen shows
        // the desktop's while wallpaperLockSame; the folder Settings lists ("" = Pictures/Wallpapers)
        property string wallpaper: ""
        property string wallpaperLock: ""
        property bool wallpaperLockSame: true
        property string wallpaperFolder: ""

        // battery alerts (services/Battery.qml): low while discharging, high while charging (%)
        property bool batteryAlertLow: true
        property int batteryLow: 20
        property bool batteryAlertHigh: false
        property int batteryHigh: 80

        // input
        property real sensitivity: 0
        property bool naturalScroll: false
        property bool touchpadNaturalScroll: true
        property int repeatRate: 25
        property int repeatDelay: 600
    }
}
