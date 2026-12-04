// SPDX-License-Identifier: GPL-3.0-or-later
// Every setting Oblio keeps (services/Settings.qml), once: its kind, default, range or choices, label and
// about, in the option format of services/Schema.qml. Settings takes its defaults and checks from here,
// Settings pages draw their rows from here (settings/OptionList.qml). A virtual key (get, put) isn't
// stored: it reads and writes others (the two focus toggles over focusMode), so older names keep working.
// version: the settings file's format; migrate() brings an older file's data up to it.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: root

    readonly property int version: 2

    readonly property var edges: [{ value: "top", label: "Top" }, { value: "bottom", label: "Bottom" },
                                  { value: "left", label: "Left" }, { value: "right", label: "Right" }]

    // edge panels (edges/EdgePanel.qml), the same keys for each prefix. taken(o): the edge the other
    // panel uses (offered greyed out)
    function edgeKeys(p: string, noun: string, d: var, taken: var): var {
        const edge = o => o[p + "Edge"]
        const l = [
            { key: p + "Edge", label: "Position", about: "The screen edge it sits on", kind: "choice", default: d.edge,
              choices: edges, choicesFor: o => edges.map(e => Object.assign({}, e, { disabled: e.value === taken(o) })) },
            { key: p + "Mode", label: "Show", kind: "choice", default: "always",
              choices: [{ value: "always", label: "Always" }, { value: "autohide", label: "Auto-hide" }, { value: "smart", label: "Smart" }],
              describe: (v, o) => v === "autohide" ? `Hidden until the pointer touches the ${edge(o)} edge`
                  : v === "smart" ? `Hides while a window reaches into it; the ${edge(o)} edge brings it back`
                  : "Always on screen; windows keep their gap from it" },
            // drawn by settings/ShapePicker.qml
            { key: p + "Shape", label: "Shape", kind: "choice", default: "floating",
              choices: [{ value: "floating", label: "Floating" }, { value: "attached", label: "Attached" }, { value: "full", label: "Full" }] },
            { key: p + "Roundness", label: "Roundness", about: "From square corners to fully round ends", kind: "number",
              default: 100, from: 0, to: 100, step: 5, unit: "%", visibleWhen: o => o[p + "Shape"] !== "full" },
            { key: p + "Length", label: "Length", kind: "choice", default: d.length,
              choices: [{ value: "fit", label: "Fit" }, { value: "fixed", label: "Fixed" }],
              describe: (v, o) => v === "fixed" ? `A share of the ${edge(o)} edge` : "Grows and shrinks with what it holds",
              visibleWhen: o => o[p + "Shape"] !== "full" },
            { key: p + "LengthPercent", label: "Share of the edge", about: "0% just fits what it holds, 100% spans the whole edge",
              kind: "number", default: d.lengthPercent, from: 0, to: 100, step: 5, unit: "%",
              visibleWhen: o => o[p + "Shape"] !== "full" && o[p + "Length"] === "fixed" },
            { key: p + "Size", label: "Size", about: `Thickness of the ${noun}`, kind: "number", default: d.size,
              from: d.sizeFrom, to: d.sizeTo, unit: " px" },
        ]
        return l
    }

    readonly property var keys: [
        // Settings > Display (services/Displays.qml): monitor key ("desc:..." or name) -> its kept mode
        { key: "displays", kind: "data", default: ({}) },

        // the bar
        { key: "barEnabled", label: "Show the bar", about: "A bar along an edge of every screen", kind: "toggle", default: true },
        ...edgeKeys("bar", "bar", { edge: "top", length: "fixed", lengthPercent: 100, size: 35, sizeFrom: 24, sizeTo: 56 }, o => o.dockEdge),
        // a floating bar: one surface, or each island on its own (continuous or scattered: BarLayout)
        { key: "barIslands", label: "Islands", kind: "choice", default: "sections",
          choices: [{ value: "bar", label: "One bar" }, { value: "sections", label: "Sections" }],
          describe: v => v === "sections" ? "Each island stands on its own" : "One bar holding every island",
          visibleWhen: o => o.barShape === "floating" },
        // services/BarWidgets.qml: the islands in order (the layout from before islands is a map)
        { key: "barWidgets", kind: "data", also: "map", default: [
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
        ] },

        // notifications: Do Not Disturb keeps them in the list without showing cards
        { key: "notifyDnd", label: "Do Not Disturb", kind: "toggle", default: false },

        // the dock; pinned apps are desktop entry ids (without .desktop)
        { key: "dockPinned", kind: "data", default: ["org.gnome.Nautilus", "Alacritty"],
          check: v => v.every(i => typeof i === "string") ? "" : "wants desktop entry ids" },
        ...edgeKeys("dock", "dock", { edge: "bottom", length: "fit", lengthPercent: 40, size: 52, sizeFrom: 40, sizeTo: 96 },
                    o => o.barEnabled ? o.barEdge : ""),
        { key: "dockAlign", label: "Position", about: "Where the icons sit along the dock", kind: "choice", default: "center",
          choices: [{ value: "start", label: "Start" }, { value: "center", label: "Center" }, { value: "end", label: "End" }],
          choicesFor: o => {
              const side = o.dockEdge === "left" || o.dockEdge === "right"
              return [{ value: "start", label: side ? "Top" : "Left" }, { value: "center", label: "Center" },
                      { value: "end", label: side ? "Bottom" : "Right" }]
          },
          visibleWhen: o => o.dockShape === "full" || o.dockLength === "fixed" },
        { key: "dockMagnify", label: "Magnify on hover", kind: "toggle", default: true },
        { key: "dockMutedMinimized", label: "Muted minimized windows", about: "Previews of minimized windows show in faded colors",
          kind: "toggle", default: true },
        { key: "dockDivider", label: "Divider", about: "A line between pinned apps and other open apps", kind: "toggle", default: true },

        // windows. Focus: hover = keyboard focus follows the pointer (follow_mouse 1); click to focus,
        // scrolling still going to the window under the pointer (clickScroll, 2) or not (click, 0)
        { key: "focusMode", label: "Focus", kind: "choice", default: "clickScroll",
          choices: [{ value: "hover", label: "Follows the mouse" }, { value: "clickScroll", label: "Click, scroll follows" },
                    { value: "click", label: "Click" }] },
        { key: "focusKeyboard", label: "Typing follows the mouse", kind: "toggle", virtual: true,
          about: "Hovering a window focuses it for the keyboard. Off: click a window to type in it",
          get: o => o.focusMode === "hover", put: (v, o) => ({ focusMode: v ? "hover" : "clickScroll" }) },
        { key: "focusScroll", label: "Scrolling follows the mouse", kind: "toggle", virtual: true,
          about: "Scroll the window under the pointer without clicking it first",
          get: o => o.focusMode !== "click", enabledWhen: o => o.focusMode !== "hover",
          put: (v, o) => o.focusMode === "hover" ? ({}) : ({ focusMode: v ? "clickScroll" : "click" }) },
        { key: "layout", label: "Layout", about: "How tiled windows share the screen", kind: "choice", default: "dwindle",
          choices: [{ value: "dwindle", label: "Dwindle" }, { value: "master", label: "Master" }, { value: "scrolling", label: "Scrolling" }] },
        { key: "gapsIn", label: "Gaps between windows", kind: "number", default: 5, from: 0, to: 30, unit: " px" },
        { key: "gapsOut", label: "Gaps at screen edges", kind: "number", default: 20, from: 0, to: 60, unit: " px" },
        { key: "borderSize", label: "Border width", kind: "number", default: 2, from: 0, to: 6, unit: " px" },
        { key: "rounding", label: "Corner rounding", kind: "number", default: 10, from: 0, to: 24, unit: " px" },

        // look (Theme.qml); a font that isn't installed falls back to Inter / monospace
        { key: "themeMode", label: "Mode", kind: "choice", default: "dark",
          choices: [{ value: "dark", label: "Dark" }, { value: "light", label: "Light" }] },
        { key: "accent", label: "Accent", about: "Window borders, selections, Oblio's controls, and apps that follow it",
          kind: "color", default: "#e6c784" },
        { key: "fontUi", label: "Interface", about: "Menus, labels and windows", kind: "list", open: true, default: "SF Pro", choices: [], width: 250 },
        { key: "fontMono", label: "Monospace", about: "The terminal and code", kind: "list", open: true, default: "JetBrains Mono", choices: [], width: 250 },
        // points, for apps; the shell scales its own text
        { key: "fontSize", label: "Text size", about: "For apps and the terminal", kind: "number", default: 11, from: 8, to: 16, unit: " pt" },
        // windows, workspaces and the shell (Theme.ms); speed in % of their own pace (200 = twice as fast)
        { key: "animations", label: "Animations", about: "Windows, workspaces and the shell", kind: "toggle", default: true },
        { key: "animationSpeed", label: "Speed", kind: "number", default: 100, from: 50, to: 200, step: 10, unit: "%",
          describe: v => v === 100 ? "Oblio's own pace" : v > 100 ? "Faster than Oblio's own pace" : "Slower than Oblio's own pace",
          enabledWhen: o => o.animations },
        // windows' drop shadow: opacity (0 = none), size, spread (1 soft .. 4 hard edge)
        { key: "shadowOpacity", label: "Opacity", kind: "number", default: 93, from: 0, to: 100, unit: "%",
          describe: v => v > 0 ? "How dark the shadow under windows is" : "No shadow" },
        { key: "shadowSize", label: "Size", about: "How far it reaches around the window", kind: "number",
          default: 4, from: 1, to: 60, unit: " px" },
        { key: "shadowSpread", label: "Spread", about: "Soft fades out gently, hard keeps a firm edge", kind: "choice", default: 3,
          choices: [{ value: 1, label: "Soft" }, { value: 2, label: "Medium" }, { value: 3, label: "Firm" }, { value: 4, label: "Hard" }] },

        // the shell's parts' options (services/Parts.qml), by part then key: only the ones changed
        { key: "parts", kind: "data", default: ({}) },
        // styles (services/Styles.qml): Default first, then the ones made in Settings; targets are shell
        // parts, "apps" or "app:CLASS". This Default is the one a new settings file starts with
        { key: "styles", kind: "data", default: [
            { uid: "default", name: "Default", material: "blur", opacity: 30, tint: "theme", tintLight: "theme",
              blur: 6, contrast: 89, saturation: 112, noise: 6, targets: [] },
          ],
          check: v => v.every(s => s && typeof s.uid === "string") ? "" : "wants styles with a uid" },

        // wallpaper (services/Wallpaper.qml): picture paths, "" = none; the lock screen shows the
        // desktop's (same) or its own (own: wallpaperLock); the folder Settings lists ("" = Pictures/Wallpapers)
        { key: "wallpaper", label: "Desktop", kind: "text", default: "" },
        { key: "lockWallpaper", label: "Lock screen", kind: "choice", default: "same",
          choices: [{ value: "same", label: "Same as the desktop" }, { value: "own", label: "Its own" }] },
        { key: "wallpaperLock", label: "Lock screen picture", kind: "text", default: "" },
        { key: "wallpaperLockSame", label: "Lock screen like the desktop", kind: "toggle", virtual: true,
          get: o => o.lockWallpaper === "same", put: v => ({ lockWallpaper: v ? "same" : "own" }) },
        { key: "wallpaperFolder", label: "Wallpaper folder", kind: "text", default: "" },

        // battery alerts (services/Battery.qml): low while discharging, high while charging (%)
        { key: "batteryAlertLow", label: "Low battery", kind: "toggle", default: true,
          about: "A notification when the charge drops to this level while it's running on battery" },
        { key: "batteryLow", label: "Low level", kind: "number", default: 20, from: 5, to: 50, step: 5, unit: " %",
          mutedWhen: o => !o.batteryAlertLow },
        { key: "batteryAlertHigh", label: "Charged", kind: "toggle", default: false,
          about: "A notification when the charge reaches this level while it's charging. Keeping a battery below full makes it last longer" },
        { key: "batteryHigh", label: "Charged level", kind: "number", default: 80, from: 50, to: 100, step: 5, unit: " %",
          mutedWhen: o => !o.batteryAlertHigh },

        // input
        { key: "sensitivity", label: "Pointer speed", kind: "number", default: 0, from: -1, to: 1, step: 0.05, decimals: 2 },
        { key: "naturalScroll", label: "Natural scrolling (mouse)", about: "Content follows your fingers, like a phone",
          kind: "toggle", default: false },
        { key: "touchpadNaturalScroll", label: "Natural scrolling (touchpad)", kind: "toggle", default: true },
        { key: "repeatRate", label: "Repeat rate", about: "Characters per second while a key is held", kind: "number",
          default: 25, from: 10, to: 60, unit: "/s" },
        { key: "repeatDelay", label: "Repeat delay", about: "How long to hold a key before it repeats", kind: "number",
          default: 600, from: 150, to: 1000, step: 25, unit: " ms" },

        // the apps Oblio opens for a folder and for a terminal: desktop entry ids (without .desktop)
        { key: "terminal", label: "Terminal", kind: "text", default: "Alacritty", pattern: /^[A-Za-z0-9._-]+$/ },
        { key: "fileManager", label: "Files", kind: "text", default: "org.gnome.Nautilus", pattern: /^[A-Za-z0-9._-]+$/ },
    ]
    readonly property var byKey: {
        const m = {}
        for (const k of root.keys) m[k.key] = k
        return m
    }
    function option(key: string): var { return root.byKey[key] ?? null }

    // an older file's data brought up to this version, in place
    function migrate(d: var, from: int): void {
        if (from < 2) {
            // two toggles -> one mode; the scroll one meant nothing while typing followed the mouse
            if ("focusKeyboard" in d || "focusScroll" in d)
                d.focusMode = d.focusKeyboard === true ? "hover" : d.focusScroll === false ? "click" : "clickScroll"
            if ("wallpaperLockSame" in d) d.lockWallpaper = d.wallpaperLockSame === false ? "own" : "same"
            delete d.focusKeyboard
            delete d.focusScroll
            delete d.wallpaperLockSame
        }
    }
}
