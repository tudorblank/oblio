// SPDX-License-Identifier: GPL-3.0-or-later
// The shell's side of Hyprland's windows/ modules: every window action the shell asks for goes
// through here, and so does its half of minimize and restore. Lua owns the windows, their phases
// and every timing; the shell only draws (dock/Genie.qml) and reports back.
//   Shell -> Lua: call(verb, args) = oblio.call(1, verb, ...) over Hyprland's socket, the only way
//     (windows/api.lua checks every argument). Reports carry the flight's way (out | in), so one
//     about a dropped flight can't finish the next.
//   Lua -> shell: lines in $XDG_RUNTIME_DIR/oblio-fx (watched: a millisecond, not a process start),
//     channel version 1, specified in hypr/lib/channel.lua: "oblio1 EPOCH SEQ VERB ARGS". Each line
//     is taken once; the file is read on from where the last read stopped, and from the start when
//     it started over (its first line changed). A line that doesn't fit the spec is logged and skipped.
// Fails: without XDG_RUNTIME_DIR nothing arrives (no animations, a warning); calls still work.
// Reload: a new shell takes the file as it is as old and tells Lua again whether the desktop has the
// keys; Hyprland's config reloads start a new epoch, which the reader follows.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Singleton {
    id: root

    readonly property string minimizedWorkspace: "special:minimized"

    signal leaving(string address, rect from, bool active, int deadline)
    signal arriving(string address, rect to, int deadline)
    signal going(string address, int duration)
    signal dropped(string address)
    signal keysTaken()
    // a monitor change in Lua (modules/display.lua): state "trying" (seconds left), "kept", "reverted"
    signal display(string key, string state, int seconds)

    // a toplevel's address as Lua takes it
    function address(t: HyprlandToplevel): string { return t.address.startsWith("0x") ? t.address : "0x" + t.address }
    function isMinimized(t: HyprlandToplevel): bool { return t.workspace !== null && t.workspace.name === root.minimizedWorkspace }
    // the toplevel with an address (0x... or bare), null when there's none
    function toplevel(addr: string): HyprlandToplevel {
        const a = addr.startsWith("0x") ? addr.slice(2) : addr
        return Hyprland.toplevels.values.find(t => t.address === a) ?? null
    }
    // a window's app id: Wayland's, else what Hyprland calls its class (XWayland); "" when unknown
    // var: qmllint's Hyprland types have no Toplevel.appId
    function appId(t: var): string {
        if (!t) return ""
        if (t.wayland && t.wayland.appId) return t.wayland.appId
        const ipc = t.lastIpcObject
        return ipc && ipc.class ? ipc.class : ""
    }
    // the focused window. Hyprland's own focus state is empty until focus first changes; the
    // Wayland side knows it
    readonly property HyprlandToplevel active: Hyprland.toplevels.values.find(t => t.wayland ? t.wayland.activated : t.activated) ?? null

    readonly property int version: 1
    function call(verb: string, args: var): void { Hypr.call("oblio.call", [root.version, verb].concat(Array.from(args))) }
    // var: toplevels and the result are JS arrays (Hypr.lua encodes them as Lua lists)
    function list(toplevels: var): var { return Array.from(toplevels).map(t => root.address(t)) }

    // the dock's left click on a running app; see windows/api.lua
    function toggleApp(toplevels: var): void { root.call("toggle_app", [root.list(toplevels)]) }
    function focus(t: HyprlandToplevel): void { root.call("focus", [root.address(t)]) }
    function restore(t: HyprlandToplevel): void { root.call("restore", [root.address(t)]) }
    function close(toplevels: var): void { root.call("close", [root.list(toplevels)]) }
    // whether the desktop (desktop/DesktopWindow.qml) has the keyboard: a click on the active window
    // then gives it back. Desktop.qml says it on every change; sent only when it differs, once at
    // the start (a shell that restarted while the desktop had the keys) and after a reload
    // (Lua starts over)
    property bool desktopHasKeys: false
    function desktopKeys(on: bool): void {
        if (on === root.desktopHasKeys) return
        root.desktopHasKeys = on
        root.call("desktop_keys", [root.desktopHasKeys])
    }
    Connections {
        target: Hypr
        function onConfigReloaded(): void { root.call("desktop_keys", [root.desktopHasKeys]) }
    }

    function ready(address: string, way: string): void { root.call("ready", [address, way]) }
    function done(address: string, way: string): void { root.call("done", [address, way]) }

    // the channel's verbs and how many arguments each has (hypr/lib/channel.lua)
    // var: a map, verb -> argument count
    readonly property var arity: ({ epoch: 1, leave: 7, arrive: 6, go: 2, drop: 1, keys: 0, display: 3 })
    readonly property list<string> addressed: ["leave", "arrive", "go", "drop"]

    // the epoch and the last message handled in it; every epoch met so far. offset: how much of the
    // file is read (-1 until the first read: what's in it then is old); head: its first line then
    property string epoch: ""
    property int last: -1
    property var epochs: ({})   // var: a set, epoch -> true
    property int offset: -1
    property string head: ""

    function bad(line: string, why: string): void { console.warn("Windows: channel line skipped (" + why + "):", line) }

    function read(text: string): void {
        const first = text.slice(0, text.indexOf("\n") + 1)
        if (offset < 0 || text.length < offset || first !== head) {
            const fresh = offset < 0
            offset = 0
            head = first
            if (fresh) {
                // all old: only where things stand
                for (const l of text.split("\n")) {
                    const f = l.split(" ")
                    if (f[0] !== "oblio1" || f.length < 4) continue
                    epochs[f[1]] = true
                    const seq = parseInt(f[2])
                    last = f[1] === epoch ? Math.max(last, seq) : seq
                    epoch = f[1]
                }
                if (last < 0) last = 0
                offset = text.lastIndexOf("\n") + 1
                return
            }
        }
        const end = text.lastIndexOf("\n") + 1
        if (end <= offset) return
        const lines = text.slice(offset, end).split("\n")
        offset = end
        for (const l of lines) if (l) take(l)
    }

    function take(line: string): void {
        const f = line.split(" ")
        if (f[0] !== "oblio1") return bad(line, "not version 1")
        const verb = f[3], args = f.slice(4)
        if (!(verb in arity)) return bad(line, "unknown verb")
        if (args.length !== arity[verb]) return bad(line, "arguments")
        if (!/^[0-9]+$/.test(f[2])) return bad(line, "sequence")
        if (addressed.includes(verb) && !/^0x[0-9a-f]+$/.test(args[0])) return bad(line, "address")
        if (f[1] !== epoch) {
            if (epochs[f[1]]) return
            epochs[f[1]] = true
            epoch = f[1]
            last = 0
        }
        const seq = parseInt(f[2])
        if (seq <= last) return
        last = seq
        const n = i => parseInt(args[i])
        if (verb === "leave") leaving(args[0], Qt.rect(n(1), n(2), n(3), n(4)), args[5] === "1", n(6))
        else if (verb === "arrive") arriving(args[0], Qt.rect(n(1), n(2), n(3), n(4)), n(5))
        else if (verb === "go") going(args[0], n(1))
        else if (verb === "drop") dropped(args[0])
        else if (verb === "keys") keysTaken()
        else if (verb === "display") display(decodeURIComponent(args[0]), args[1], n(2))
    }

    // without a runtime dir Lua sends nothing (and says so in Hyprland's log)
    readonly property string runtime: Quickshell.env("XDG_RUNTIME_DIR") ?? ""
    Component.onCompleted: {
        if (!runtime) console.warn("Windows: XDG_RUNTIME_DIR is not set, no window animations")
        call("desktop_keys", [false])
    }

    FileView {
        path: root.runtime ? root.runtime + "/oblio-fx" : ""
        watchChanges: true
        onFileChanged: reload()
        onLoaded: root.read(text())
        onLoadFailed: if (root.offset < 0) { root.offset = 0; root.last = 0 }
    }
}
