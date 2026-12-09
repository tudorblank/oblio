// SPDX-License-Identifier: GPL-3.0-or-later
// Styles: the one place the look of the shell's parts and of apps comes from. A style is a
// material (solid, blur or glass), an opacity and a tint (one for dark mode, one for light), applied
// to targets: parts of the shell (services/Parts.qml) and apps
// (by window class, or all apps at once), added by hand. A target is in one style at most: once in
// one, no other can take it. Shell parts in no style follow Default, which is always first, can't
// be removed and takes no apps; apps in no style are left as they are.
// Settings.opts.styles holds them in order: uid, name, material, opacity, tint, tintLight, targets,
// (fresh lists the rest with their defaults) for every material the outline around a shell part:
// outlineWidth (px, 0 = none), outlineOpacity (%), outlineColor (theme: white in dark mode, black
// in light, or #hex); for blur and glass: blur (strength, 0..12), brightness,
// saturation, contrast, noise (%); for glass only: refraction (%), refractionMode bulge|concave, edge
// (px), falloff, cornerRadius (px, -1 = the shape's), fringing (%); highlightSize (px),
// highlightAngle (deg), highlightOpacity (%), highlightFollow (the rim lights up around the pointer)
// and highlightStrength (% of that).
// Blur and glass are drawn by oblio-glass (services/Glass.qml), each style a complete og.style
// (glassBase with the style's own fields; blur: glass with no bending and no light). Without the
// plugin Hyprland's blur draws them, in Default's look. What Hyprland gets from the styles (rules, presets, its blur) is composed by
// services/HyprConfig.qml.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: root

    // var throughout: parts and styles are plain objects (a style: the fields of fresh + uid, name, targets)
    // the shell's parts (services/Parts.qml)
    readonly property var parts: Parts.list
    function part(id: string): var { return root.parts.find(p => p.id === id) ?? null }

    // apps: "apps" is every app not in a style of its own, "app:CLASS" one app's windows
    readonly property string allApps: "apps"
    function isApp(target: string): bool { return target === root.allApps || target.startsWith("app:") }

    readonly property var fresh: ({
        material: "blur", opacity: 70, tint: "theme", tintLight: "theme",
        outlineWidth: 1, outlineOpacity: 9, outlineColor: "theme",
        blur: 4, refraction: 50, refractionMode: "bulge", edge: 16, falloff: 1.0, cornerRadius: -1, fringing: 0,
        brightness: 100, saturation: 100, contrast: 100, noise: 0,
        highlightSize: 4, highlightAngle: 315, highlightOpacity: 50, highlightFollow: true, highlightStrength: 50,
    })
    readonly property var list: {
        const l = Array.from(Settings.opts.styles ?? []).map(s => Object.assign({}, fresh, s, { targets: Array.from(s.targets ?? []) }))
        const at = l.findIndex(s => s.uid === "default")
        // no Default in the file: the one a new settings file starts with
        const d = at < 0 ? Object.assign({}, fresh, Settings.defaultOf("styles")[0], { uid: "default", targets: [] }) : l.splice(at, 1)[0]
        d.name = "Default"
        d.targets = []
        return [d].concat(l)
    }
    readonly property var uids: list.map(s => s.uid)
    function style(uid: string): var { return root.list.find(s => s.uid === uid) ?? null }

    // the style a target follows: shell parts fall back to Default, apps to none (null)
    function styleOf(target: string): var {
        return root.list.find(s => s.targets.includes(target)) ?? (root.isApp(target) ? null : root.list[0])
    }
    // how opaque an app's windows are (1: no style has it), as its rule matches them: the class
    // in any case, else all apps. The dock's flying pictures of windows match it
    function appOpacity(cls: string): real {
        const c = Apps.key(cls)
        const s = root.list.find(s => s.targets.some(t => t.startsWith("app:") && Apps.key(t.slice(4)) === c)) ?? root.styleOf(root.allApps)
        return s ? s.opacity / 100 : 1
    }
    // the shell parts no other style has
    readonly property var defaultParts: parts.filter(p => !list.some(s => s.targets.includes(p.id)))

    // oblio-glass draws blur and glass; while it isn't loaded both are Hyprland's blur. Opaque blur
    // shows nothing behind it (opaque glass still has its light)
    function engine(s: var): bool {
        return Glass.available && (s.material === "glass" || (s.material === "blur" && s.opacity < 100))
    }
    function blurs(s: var): bool { return s.material !== "solid" && !root.engine(s) && s.opacity < 100 }
    function presetName(s: var): string { return "oblio-style-" + s.uid }
    // every og.style field at the value a style leaves as it is (Apple's look, "pomme"); the
    // style's own fields and the current mode's tint and tone go over it (HyprConfig.preset)
    readonly property var glassBase: ({
        blur_strength: 1, blur_iterations: 2, noise_strength: 0,
        refraction_strength: 2, refraction_mode: 0, refraction_falloff: 1, refraction_corner_radius: -1,
        refraction_flow: 1, refraction_spread: 1, chromatic_aberration: 0, lens_distortion: 0,
        fresnel_strength: 0.1, fresnel_tint: 0, fresnel_color: 0xffffff00, specular_strength: 0.4, specular_angle: 0,
        bevel_strength: 0.5, bevel_size: 4, bevel_tint: 0.5, bevel_angle: 315, bevel_shadow: 0, bevel_color: 0xffffff00,
        glass_opacity: 1, edge_thickness: 0.024, edge_thickness_px: 0, pointer_glow: 0,
        brightness: 1.1, contrast: 0.9, saturation: 1, vibrancy: 0, vibrancy_darkness: 0, adaptive_dim: 0, adaptive_boost: 0,
        tint_color: 0x1a1a1a4a,
    })
    // apps draw their own background at the style's opacity: theirs is the preset with no tint
    function appPresetName(s: var): string { return root.presetName(s) + "-app" }
    // the oblio-glass preset a shell part is drawn in, "" when oblio-glass doesn't draw it
    function glassStyle(target: string): string {
        const s = root.styleOf(target)
        return s && root.engine(s) ? root.presetName(s) : ""
    }
    // the tint for the current mode: a chosen one keeps text drawn for the mode readable
    function tint(s: var): color {
        const t = Theme.dark ? s.tint : s.tintLight
        return Qt.color(/^#[0-9a-fA-F]{6}$/.test(t) ? t : Theme.solid)
    }
    // the outline's color at its opacity, transparent when it has no width
    function outline(s: var): color {
        const t = s.outlineColor
        const c = Qt.color(/^#[0-9a-fA-F]{6}$/.test(t) ? t : Theme.dark ? "#ffffff" : "#000000")
        return Qt.rgba(c.r, c.g, c.b, s.outlineWidth > 0 ? s.outlineOpacity / 100 : 0)
    }
    // how a style draws a surface: fill (the tint at the opacity, kept above floor while it blurs
    // so Hyprland still blurs under it; oblio-glass carries the tint itself, so then nothing),
    // line and lineWidth (its outline)
    // var: { tint, fill, line, lineWidth }
    function paint(s: var, floor: real): var {
        const c = root.tint(s)
        return {
            tint: c,
            fill: root.engine(s) ? "transparent" : Qt.rgba(c.r, c.g, c.b, Math.max(s.opacity / 100, root.blurs(s) ? floor + 0.01 : 0)),
            line: root.outline(s),
            lineWidth: s.outlineWidth,
        }
    }
    // how a shell part draws its surface
    function look(target: string): var { return root.paint(root.styleOf(target) ?? root.list[0], root.part(target)?.floor ?? 0.01) }

    // what a target is called and shows: a shell part's glyph, an app's icon
    // var: { name, glyph, image }
    function describe(target: string): var {
        const p = root.part(target)
        if (p) return { name: p.name, glyph: p.icon, image: "" }
        if (target === root.allApps) return { name: "All apps", glyph: Icons.windows, image: "" }
        const cls = target.slice(4)
        const e = Apps.entry(cls)
        return { name: e?.name || cls, glyph: "", image: Apps.appIcon(cls, "application-x-executable") }
    }

    // changes: each works on a copy and saves it whole; a preview only shows it (a slider's drag)
    // fn(list) edits a copy of the styles; what it returns is returned
    function change(fn: var, preview: bool): var {
        const l = JSON.parse(JSON.stringify(root.list))
        const r = fn(l)
        Settings.set("styles", l, preview)
        return r
    }
    function add(): string {
        return root.change(l => {
            const uid = "style-" + Date.now().toString(36) + Math.floor(Math.random() * 1296).toString(36)
            let n = l.length
            while (l.some(s => s.name === "Style " + n)) n++
            l.push(Object.assign({ uid, name: "Style " + n, targets: [] }, root.fresh))
            return uid
        })
    }
    // its targets go back to Default (shell parts) or to how they were (apps)
    function remove(uid: string): void {
        root.change(l => { const at = l.findIndex(s => s.uid === uid); if (at > 0) l.splice(at, 1) })
    }
    // changes: { material, opacity, tint, tintLight }
    function set(uid: string, changes: var, preview: bool): void {
        root.change(l => { const s = l.find(s => s.uid === uid); if (s) Object.assign(s, changes) }, preview)
    }
    function rename(uid: string, name: string): void {
        if (uid !== "default" && name.trim()) root.set(uid, { name: name.trim() }, false)
    }
    // a target in no style yet (shell parts in Default count as none): only those can be added
    function free(target: string): bool { return !root.list.some(s => s.targets.includes(target)) }
    // a target follows one style: giving it to one takes it from the others; Default takes none
    function assign(uid: string, target: string): void {
        root.change(l => {
            for (const s of l) s.targets = s.targets.filter(t => t !== target)
            if (uid !== "default") l.find(s => s.uid === uid)?.targets.push(target)
        })
    }
    function unassign(target: string): void { root.assign("default", target) }
}
