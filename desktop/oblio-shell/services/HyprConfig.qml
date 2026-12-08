// SPDX-License-Identifier: GPL-3.0-or-later
// HyprConfig: the only writer of Hyprland's settings. It composes plain data from Settings (windows,
// input, animations, the terminal and file manager binds.lua starts), Styles (blur, one named rule per target, oblio-glass presets) and the kept
// monitors, writes it to ~/.config/hypr/settings.lua as one returned Lua table (modules/apply.lua applies
// it at every config load) and sends the same tables live through Hypr. The file is written only
// when its text changes, once Settings is read and oblio-glass was looked for (so the rules are the
// real ones); never over a settings.json that failed to read. Live: at most once a frame, never held
// back by more changes, and again after every reload of Hyprland's config. Failures from Lua come
// back as error (and in the log).
// The `var` properties hold Lua data: maps and lists of maps, encoded by Hypr.lua.
pragma Singleton
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    readonly property string file: (Quickshell.env("XDG_CONFIG_HOME") || Quickshell.env("HOME") + "/.config") + "/hypr/settings.lua"
    readonly property int format: 1
    // the file waits for changes to stop this long (a slider's drag)
    readonly property int writeDelay: 400
    // the last error Hyprland gave back, "" while all went well
    property string error: ""

    function round(v: real, places: int): real { const k = Math.pow(10, places); return Math.round(v * k) / k }
    // a color as Hyprland writes it: rgba(RRGGBBAA)
    function rgba(c: color): string {
        const h = v => Math.round(v * 255).toString(16).padStart(2, "0")
        return "rgba(" + h(c.r) + h(c.g) + h(c.b) + h(c.a) + ")"
    }

    // windows, input, animations and apps: what modules/apply.lua's apply_settings takes
    readonly property var settings: {
        const o = Settings.opts
        return {
            config: {
                general: {
                    layout: o.layout,
                    gaps_in: o.gapsIn,
                    gaps_out: o.gapsOut,
                    border_size: o.borderSize,
                    col: { active_border: rgba(Theme.windowBorderActive), inactive_border: rgba(Theme.windowBorderInactive) },
                },
                decoration: {
                    rounding: o.rounding,
                    // black only ever darkens what's under it, like a shadow multiplied over the desktop
                    shadow: {
                        enabled: o.shadowOpacity > 0,
                        range: o.shadowSize,
                        render_power: o.shadowSpread,
                        color: Math.round(o.shadowOpacity / 100 * 255) * 0x1000000,
                    },
                },
                input: {
                    follow_mouse: ({ hover: 1, clickScroll: 2, click: 0 })[o.focusMode] ?? 2,
                    // with click to focus, moving between tiled and floating windows mustn't move focus either
                    float_switch_override_focus: o.focusMode === "hover" ? 1 : 0,
                    sensitivity: round(o.sensitivity, 2),
                    natural_scroll: o.naturalScroll,
                    repeat_rate: o.repeatRate,
                    repeat_delay: o.repeatDelay,
                    touchpad: { natural_scroll: o.touchpadNaturalScroll },
                },
            },
            animations: { enabled: o.animations, factor: round(Theme.speedFactor, 3) },
            apps: apps,
        }
    }
    // the apps chosen in Settings, as their command lines, for binds.lua; one not installed (or
    // desktop entries not read yet) is left out and binds.lua starts its own default
    readonly property var apps: {
        const r = {}
        for (const k of ["terminal", "fileManager"]) {
            const c = Array.from(Apps.command(Settings.opts[k]))
            if (c.length) r[k] = c
        }
        return r
    }

    // Settings > Display: one rule per kept monitor, every field given
    function monitor(key: string, c: var): var {
        return {
            output: key, mode: c.resolution + "@" + c.rate, position: c.position, scale: c.scale,
            transform: c.transform, mirror: c.mirror, disabled: c.disabled,
        }
    }
    readonly property var monitors: Object.keys(Settings.opts.displays).map(k => monitor(k, Settings.opts.displays[k]))

    // styles (services/Styles.qml): one named rule per target, so sending a name again replaces it
    function esc(s: string): string { return s.replace(/[.*+?^$()[\]{}|\\]/g, "\\$&") }
    readonly property var layerRules: Styles.parts.map(p => ({
        name: "oblio-style-" + p.id,
        match: { namespace: "^(" + p.namespaces.map(esc).join("|") + ")$" },
        blur: Styles.blurs(Styles.styleOf(p.id)),
        ignore_alpha: p.floor ?? 0.01,
        no_anim: true,
    }))
    readonly property var windowRules: {
        const r = []
        // all apps leaves out the ones with a style of their own, so no two rules meet
        const own = []
        for (const s of Styles.list) for (const t of s.targets) if (t.startsWith("app:")) own.push(esc(t.slice(4)))
        // an app oblio-glass draws: its window rule, and two tags that give it oblio-glass in its preset
        const add = (target, cls, s) => {
            const a = (s.opacity / 100).toFixed(2)
            const match = { class: cls }
            r.push({ name: "oblio-style-" + target, match: match, opacity: `${a} override ${a} override`,
                     no_blur: s.material === "solid" || Styles.engine(s) })
            if (Styles.engine(s)) {
                r.push({ name: "oblio-glass-" + target, match: match, tag: "+oblio_glass_enabled" })
                r.push({ name: "oblio-glass-preset-" + target, match: match, tag: "+oblio_glass_preset_" + Styles.appPresetName(s) })
            }
        }
        for (const s of Styles.list) for (const t of s.targets) {
            if (t === Styles.allApps) add("apps", own.length ? `negative:(?i)^(${own.join("|")})$` : ".*", s)
            else if (t.startsWith("app:")) add(t, `(?i)^(${esc(t.slice(4))})$`, s)
        }
        return r
    }

    // each blur and glass style as an oblio-glass preset, on Apple's look ("pomme"). Tint and tone go
    // in both theme variants (the current mode's), so the preset's own never win. Refraction 100 % =
    // 4, twice pomme's; the highlight's opacity is the rim line, its strength the glow at the pointer.
    // Blur is the same glass with no bending, no fringing and no light. A style with apps also gets
    // its app preset, untinted (the window draws its own background)
    function hex(t: string, fallback: color): string { return String(/^#[0-9a-fA-F]{6}$/.test(t) ? t : fallback).slice(1, 7) }
    function preset(s: var, tinted: bool): var {
        const tintHex = Theme.dark ? hex(s.tint, Theme.solidDark) : hex(s.tintLight, Theme.solidLight)
        const alpha = tinted ? Math.round(s.opacity / 100 * 255) : 0
        const mode = {
            tint_color: parseInt(tintHex + alpha.toString(16).padStart(2, "0"), 16),
            brightness: round(s.brightness / 100, 2), saturation: round(s.saturation / 100, 2), contrast: round(s.contrast / 100, 2),
        }
        const p = { inherits: "pomme", blur_strength: round(s.blur, 2), noise_strength: round(s.noise / 100, 2) }
        if (s.material === "glass") {
            Object.assign(p, {
                refraction_strength: round(s.refraction / 25, 2), refraction_mode: s.refractionMode === "concave" ? 1 : 0,
                edge_thickness_px: round(s.edge, 2), refraction_falloff: round(s.falloff, 2),
                chromatic_aberration: round(s.fringing / 100, 2), bevel_size: round(s.highlightSize, 2),
                bevel_angle: round(s.highlightAngle, 2), bevel_strength: round(s.highlightOpacity / 100, 2),
                pointer_glow: round(s.highlightFollow ? s.highlightStrength / 100 : 0, 2),
            })
            if (s.cornerRadius >= 0) p.refraction_corner_radius = round(s.cornerRadius, 2)
        } else {
            Object.assign(p, { refraction_strength: 0, chromatic_aberration: 0, fresnel_strength: 0,
                               specular_strength: 0, bevel_strength: 0, pointer_glow: 0 })
        }
        p.dark = mode
        p.light = mode
        return p
    }
    readonly property var presets: {
        const r = []
        for (const s of Styles.list) {
            if (s.material === "solid") continue
            r.push({ name: Styles.presetName(s), preset: preset(s, true) })
            if (s.targets.some(t => Styles.isApp(t))) r.push({ name: Styles.appPresetName(s), preset: preset(s, false) })
        }
        return r
    }

    // Hyprland's own blur: the fallback while oblio-glass isn't loaded, and what blurs translucent
    // apps in no style. Default's look, converted so both draw alike. Measured:
    // a sharp edge blurs to 14.4 px (10-90 %) per unit of strength in oblio-glass; in Hyprland to
    // 10.71 px per size + 4.5 at 3 passes, 5.02 + 2.5 at 2, 2.8 + 0.4 at 1. Contrast is the same
    // curve in both; vibrancy can only add color (1 ~ saturation 150 %); Hyprland's noise lies under
    // the tint and shows 1.73 times weaker than oblio-glass's, which lies on top
    readonly property var blur: {
        const s = Styles.list[0], width = 14.4 * s.blur
        const fits = [{ passes: 3, a: 10.71, b: 4.5 }, { passes: 2, a: 5.02, b: 2.5 }, { passes: 1, a: 2.8, b: 0.4 }]
        const fit = fits.find(p => Math.round((width - p.b) / p.a) >= 1) ?? fits[2]
        return {
            size: Math.max(1, Math.round((width - fit.b) / fit.a)), passes: fit.passes,
            brightness: round(s.brightness / 100, 2), contrast: round(s.contrast / 100, 2),
            vibrancy: round(Math.min(1, Math.max(0, (s.saturation - 100) / 50)), 2),
            noise: round(s.noise / 100 * 0.1 * 1.73 / Math.max(0.05, 1 - s.opacity / 100), 4),
        }
    }
    readonly property var styles: ({ blur: blur, layers: layerRules, windows: windowRules, presets: presets })

    // settings.lua: one text, the same data as live. Built only when it's about to be written: as a
    // binding it was rebuilt for every input that changed (4 times per style preview, 2.1 ms each)
    function text(): string {
        return "-- written by Oblio's settings (SUPER+I), edits here get overwritten\nreturn "
            + Hypr.luaPretty({ version: root.format, settings: root.settings, monitors: root.monitors, styles: root.styles }) + "\n"
    }
    readonly property bool ready: Settings.ready && !Settings.readOnly && Glass.probed
    property string written: ""
    function write(): void {
        writeTimer.stop()
        if (!ready) return
        const t = text()
        if (t === written) return
        written = t
        hyprFile.setText(t)
    }
    function queueWrite(): void { if (ready) writeTimer.restart() }
    onMonitorsChanged: queueWrite()
    onReadyChanged: if (ready) { write(); applySettings() }
    Timer {
        id: writeTimer
        interval: root.writeDelay
        onTriggered: root.write()
    }
    // on quit (a reload runs no destructors: the next shell writes it at its start)
    Component.onDestruction: if (writeTimer.running) write()

    FileView {
        id: hyprFile
        path: root.file
        blockLoading: true
        printErrors: false
    }

    function failed(what: string, reply: string): void { error = what + ": " + reply }
    Connections {
        target: Hypr
        function onFailed(what: string, reply: string): void { root.failed(what, reply) }
        function onConfigReloaded(): void {
            if (root.ready) {
                // the file may have been changed meanwhile (by hand, broken): it is the shell's again.
                // Read again by setting the path anew: reload() keeps what this FileView last wrote,
                // and setText() of that same text writes nothing
                hyprFile.path = ""
                hyprFile.path = root.file
                if (hyprFile.text() !== root.text()) {
                    root.written = ""
                    root.write()
                }
                root.applySettings()
            }
            root.queueStyles()
        }
    }

    // live: windows, input and animations
    onSettingsChanged: {
        queueWrite()
        if (ready && !settingsTimer.running) settingsTimer.start()
    }
    function applySettings(): void {
        error = ""
        Hypr.checked("settings", "oblio.apply_settings(" + Hypr.lua(settings) + ")")
    }
    Timer {
        id: settingsTimer
        interval: 16
        onTriggered: root.applySettings()
    }

    // live: the style rules as they are, and the ones gone since switched off. Names sent before this
    // shell started are read back from the file, so a rule that went meanwhile is switched off too
    property var applied: ({ layers: [], windows: [] })
    function readApplied(): void {
        const names = (hyprFile.text().match(/name = "oblio-(style|glass)-[^"]*"/g) ?? []).map(m => m.slice(8, -1))
        const layer = n => Styles.parts.some(p => n === "oblio-style-" + p.id)
        applied = { layers: names.filter(layer), windows: names.filter(n => !layer(n)) }
    }
    onStylesChanged: { queueStyles(); queueWrite() }
    Connections {
        target: Settings
        function onReadyChanged(): void { root.queueStyles() }
    }
    function queueStyles(): void { if (Settings.ready && !stylesTimer.running) stylesTimer.start() }
    function applyStyles(): void {
        const layers = layerRules.map(x => x.name), windows = windowRules.map(x => x.name)
        const off = {
            layers: applied.layers.filter(n => !layers.includes(n)),
            windows: applied.windows.filter(n => !windows.includes(n)),
        }
        Hypr.checked("styles", "oblio.apply_styles(" + Hypr.lua(Object.assign({ off: off }, styles)) + ")")
        applied = { layers: layers, windows: windows }
    }
    Timer {
        id: stylesTimer
        interval: 16
        onTriggered: root.applyStyles()
    }

    Component.onCompleted: {
        readApplied()
        queueStyles()
    }
}
