// SPDX-License-Identifier: GPL-3.0-or-later
// Connected monitors (Hyprland's monitor list), their modes and valid scales, and applying a
// change: it takes effect at once and goes back by itself unless kept within 15 seconds (the
// deadline is Lua's: modules/display.lua).
// Kept choices are saved in Settings; HyprConfig writes them into ~/.config/hypr/settings.lua.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: root

    // var: Hyprland's monitor objects as parsed from `j/monitors all` (also m below)
    property var monitors: []
    // { key, config, keep, previous, left }: a change waiting to be kept (left = secondsLeft, for views)
    property var pending: null
    readonly property int confirmSeconds: 15

    // the Display page: which monitor it shows (by key: a hotplug reorders the list), and choices made
    // there but not applied yet, which belong to that monitor only
    property int selected: 0
    property string selectedKey: ""
    readonly property var current: monitors.find(m => root.key(m) === root.selectedKey) ?? monitors[0] ?? null
    readonly property string currentKey: current ? key(current) : ""
    readonly property var base: current ? root.config(current) : null   // var: a config map or null
    // the page's changes: config values are all strings, numbers and booleans (Draft compares shallowly)
    readonly property Draft changes: Draft { applied: root.base ?? ({}) }
    readonly property var edited: base ? changes.edited : null
    readonly property bool dirty: base !== null && changes.dirty

    function edit(c: var): void { changes.edit(c) }
    function discard(): void { changes.discard() }
    onSelectedChanged: if (monitors[selected]) selectedKey = key(monitors[selected])
    onCurrentKeyChanged: {
        discard()
        Qt.callLater(adopt)
    }
    // a fallback monitor (the selected one went) becomes the selected one; later, not inside current's own update
    function adopt(): void {
        selectedKey = currentKey
        follow()
    }
    onMonitorsChanged: follow()
    // the page's index follows the selected monitor's place in the list
    function follow(): void {
        const i = monitors.findIndex(m => root.key(m) === root.selectedKey)
        if (i >= 0) selected = i
    }
    onPendingChanged: if (!pending) {
        discard()
        secondsLeft = 0
    }

    function refresh(): void { refreshTimer.restart() }

    // same as oblio.display_key in monitors.lua
    function key(m: var): string { return m.description ? "desc:" + m.description : m.name }
    function builtin(m: var): bool { return /^(eDP|LVDS|DSI)/.test(m.name) }
    function label(m: var): string {
        if (builtin(m)) return "Built-in screen"
        return `${m.make ?? ""} ${m.model ?? ""}`.trim() || m.name
    }
    function inches(m: var): real {
        if (!m.physicalWidth || !m.physicalHeight) return 0
        return Math.sqrt(m.physicalWidth ** 2 + m.physicalHeight ** 2) / 25.4
    }

    // var: a list of { width, height, rate }
    function modes(m: var): var {
        const list = []
        for (const s of m?.availableModes ?? []) {
            const r = s.match(/^(\d+)x(\d+)@([\d.]+)Hz$/)
            if (r) list.push({ width: +r[1], height: +r[2], rate: +r[3] })
        }
        return list
    }
    // "WxH", biggest first; the first mode a monitor lists is its native one
    // var: a list of { value, native }
    function resolutions(m: var): var {
        const seen = []
        for (const o of modes(m)) {
            const r = `${o.width}x${o.height}`
            if (!seen.includes(r)) seen.push(r)
        }
        const native = seen[0]
        return seen.sort((a, b) => {
            const [aw, ah] = a.split("x").map(Number), [bw, bh] = b.split("x").map(Number)
            return bw * bh - aw * ah || bw - aw
        }).map(r => ({ value: r, native: r === native }))
    }
    function rates(m: var, res: string): list<real> {
        const list = modes(m).filter(o => `${o.width}x${o.height}` === res).map(o => o.rate)
        return [...new Set(list)].sort((a, b) => b - a)
    }
    function closestRate(m: var, res: string, rate: real): real {
        const list = rates(m, res)
        return list.reduce((best, r) => Math.abs(r - rate) < Math.abs(best - rate) ? r : best, list[0] ?? 60)
    }

    // Hyprland takes scales in steps of 1/120 that give a whole number of logical pixels
    function valid(w: real, h: real, s: real): bool {
        const lw = w / s, lh = h / s
        return Math.abs(lw - Math.round(lw)) < 0.005 && Math.abs(lh - Math.round(lh)) < 0.005
    }
    function scales(res: string): list<real> {
        const [w, h] = res.split("x").map(Number)
        const list = []
        for (let k = 120; k <= 360; k++) {
            const s = k / 120
            if (valid(w, h, s)) list.push(Math.round(s * 1e6) / 1e6)
        }
        return list
    }
    // about 115 pixels per inch: shown as a hint, the default stays 100%
    function recommended(m: var, res: string): real {
        const [w, h] = res.split("x").map(Number)
        if (!m.physicalWidth || !m.physicalHeight) return 1
        const want = Math.sqrt(w * w + h * h) / inches(m) / 115
        let best = 1
        for (const s of [1, 1.25, 1.5, 1.75, 2, 2.5, 3])
            if (valid(w, h, s) && Math.abs(s - want) < Math.abs(best - want)) best = s
        return best
    }
    function closestScale(res: string, scale: real): real {
        return scales(res).reduce((best, s) => Math.abs(s - scale) < Math.abs(best - scale) ? s : best, 1)
    }

    function nameOf(id: var): string {
        const m = monitors.find(o => String(o.id) === String(id))
        return m ? m.name : ""
    }

    // what a monitor is set to now, in the shape the Display page edits
    // var: { resolution, rate, scale, transform, position, mirror, disabled }
    function config(m: var): var {
        const saved = Settings.opts.displays[key(m)]
        // a disabled monitor reports 0x0: its native mode instead
        const res = m.width > 0 && m.height > 0 ? `${m.width}x${m.height}` : resolutions(m)[0]?.value ?? `${m.width}x${m.height}`
        return {
            resolution: res,
            rate: closestRate(m, res, m.refreshRate),
            scale: closestScale(res, m.scale),
            transform: m.transform,
            position: saved ? saved.position : "auto",
            mirror: m.mirrorOf && m.mirrorOf !== "none" ? nameOf(m.mirrorOf) : "",
            disabled: m.disabled,
        }
    }

    // A change is tried in Lua (modules/display.lua), which owns the deadline: it goes back by itself
    // unless kept, even when this shell crashed or restarted meanwhile (a new shell sends any try
    // still waiting back at its start). The shell only shows the countdown (secondsLeft) and hears
    // the outcome over the channel (Windows.display). Every field of a rule is written: Hyprland
    // keeps fields a newer rule leaves out (mirror, disabled)
    readonly property bool confirming: pending !== null
    property int secondsLeft: 0
    function rule(k: string, c: var): var { return HyprConfig.monitor(k, c) }

    // keep: what keeping saves (a config, or null: forget the monitor's saved one)
    function tryChange(m: var, c: var, keep: var): void {
        if (!m || !c) return
        const k = key(m)
        // going back always means the last kept state, however many changes came in between; the
        // kept position ("auto", "auto-left", ...), not coordinates: the other monitors are placed
        // around it, and fixed coordinates would shuffle them
        const previous = pending && pending.key === k ? pending.previous : config(m)
        pending = { key: k, config: c, keep: keep, previous: previous, left: confirmSeconds }
        secondsLeft = confirmSeconds
        Windows.call("display_try", [k, rule(k, c), rule(k, previous), confirmSeconds])
        countdown.restart()
        refresh()
    }
    function apply(m: var, c: var): void { tryChange(m, c, c) }
    // the edits of the shown monitor (the draft protocol, services/SettingsPages.qml)
    function applyEdits(): void { root.apply(root.current, root.edited) }

    function keep(): void {
        if (!pending || secondsLeft <= 0) return
        const all = Object.assign({}, Settings.opts.displays)
        if (pending.keep) all[pending.key] = pending.keep
        else delete all[pending.key]
        Settings.set("displays", all)
        Windows.call("display_keep", [pending.key])
        pending = null
        countdown.stop()
    }

    function revert(): void {
        if (!pending) return
        Windows.call("display_revert", [])
        pending = null
        countdown.stop()
        refresh()
    }

    // back to the native mode at 100%, confirmed like any change; kept, nothing is saved for it
    function reset(m: var): void {
        const res = resolutions(m)[0]?.value ?? `${m.width}x${m.height}`
        tryChange(m, {
            resolution: res, rate: rates(m, res)[0] ?? 60, scale: 1,
            transform: 0, position: "auto", mirror: "", disabled: false,
        }, null)
    }

    Connections {
        target: Windows
        function onDisplay(key: string, state: string, seconds: int): void {
            if (!root.pending || root.pending.key !== key) return
            if (state === "trying") {
                root.secondsLeft = seconds
                return
            }
            root.pending = null
            countdown.stop()
            root.refresh()
        }
    }

    // counts down for the view; Lua goes back at 0. Should no word come from Lua by then (a config
    // without modules/display.lua), the shell asks for it once more
    readonly property int lateSeconds: 2
    Timer {
        id: countdown
        interval: 1000
        repeat: true
        onTriggered: {
            if (!root.pending) return stop()
            root.secondsLeft -= 1
            const p = Object.assign({}, root.pending)
            p.left = Math.max(0, root.secondsLeft)
            root.pending = p
            if (root.secondsLeft <= -root.lateSeconds) root.revert()
        }
    }

    // asked again 150 ms after the last change (Hyprland sends several events for one)
    property bool querying: false
    Timer {
        id: refreshTimer
        interval: 150
        onTriggered: {
            if (root.querying) {
                restart()
                return
            }
            root.querying = true
            Hypr.request("j/monitors all", text => {
                root.querying = false
                try { root.monitors = JSON.parse(text) } catch (e) { console.warn("Displays: no monitor list from Hyprland") }
            })
        }
    }

    Connections {
        target: Hypr
        function onMonitorsChanged(): void { root.refresh() }
        function onConfigReloaded(): void { root.refresh() }
    }

    Component.onCompleted: {
        refresh()
        // a try a crashed or restarted shell left: nobody is there to confirm it
        Windows.call("display_revert", [])
    }
}
