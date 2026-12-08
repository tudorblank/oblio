// SPDX-License-Identifier: GPL-3.0-or-later
// The option format: one definition per value, used by Settings (services/SettingsSchema.qml), the
// shell's parts (Parts.qml) and the bar's widgets (BarWidgets.qml), and drawn by settings/kit/OptionRow.qml.
// An option has key, label, kind, default and about (shown under the label); by kind:
//   toggle   true or false
//   choice   one of choices (value, label: segments); list: the same in a dropdown; open: true takes
//            any value of the default's type (the choices are only offered)
//   number   from .. to, step (1), decimals (0: whole numbers), unit
//   text     any string (pattern: a RegExp it must match); color: #rrggbb
//   data     no row: a list or a map, checked by type (also: a second kind it takes) and by check(v)
//            (an error text or "")
// Rows may also have describe(v, o) (the text under the label for a value), choicesFor(o) (the
// choices as offered: labels or disabled ones that depend on other settings), visibleWhen(o),
// enabledWhen(o), mutedWhen(o) and width; o is Settings.opts. check() answers "" or what's wrong.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: root

    // a value's kind: bool, number, string, list, map or null
    function kindOf(v: var): string {
        if (v === null || v === undefined) return "null"
        if (Array.isArray(v)) return "list"
        if (typeof v === "object") return v.length !== undefined ? "list" : "map"
        return typeof v === "boolean" ? "bool" : typeof v
    }
    // the kind an option's values have
    function typeOf(opt: var): string {
        if (opt.kind === "toggle") return "bool"
        if (opt.kind === "number") return "number"
        if (opt.kind === "text" || opt.kind === "color") return "string"
        return kindOf(opt.default)
    }
    function whole(opt: var): bool { return opt.kind === "number" && !(opt.decimals > 0) }

    // float noise off a slider's value (0.15000000000000002), lists from QML made JS arrays
    function normalize(opt: var, v: var): var {
        if (typeof v === "number" && opt.kind === "number") {
            const k = Math.pow(10, opt.decimals ?? 0)
            const r = Math.round(v * k) / k
            return Math.abs(r - v) < 1e-6 ? r : v
        }
        if (v !== null && typeof v === "object") return JSON.parse(JSON.stringify(kindOf(v) === "list" ? Array.from(v) : v))
        return v
    }
    // a number pulled into its range (a file written by hand)
    function clamp(opt: var, v: real): real {
        return Math.max(opt.from ?? -Infinity, Math.min(opt.to ?? Infinity, v))
    }

    // "" when v fits the option, else what's wrong
    function check(opt: var, v: var): string {
        if (!opt) return "no such option"
        const want = typeOf(opt)
        const got = kindOf(v)
        if (got !== want && got !== opt.also) return `wants a ${want}, got a ${got}`
        if (want === "number") {
            if (!isFinite(v)) return "wants a finite number"
            if (whole(opt) && v !== Math.round(v)) return "wants a whole number"
            if (v < (opt.from ?? -Infinity) || v > (opt.to ?? Infinity)) return `wants ${opt.from} .. ${opt.to}`
        }
        if ((opt.kind === "choice" || opt.kind === "list") && !opt.open && opt.choices
            && !opt.choices.some(c => c.value === v))
            return "wants one of " + opt.choices.map(c => JSON.stringify(c.value)).join(", ")
        if (opt.kind === "color" && !/^#[0-9a-fA-F]{6}$/.test(v)) return "wants a color as #rrggbb"
        if (opt.pattern && !opt.pattern.test(v)) return "doesn't match " + opt.pattern
        return opt.check ? opt.check(v) : ""
    }
}
