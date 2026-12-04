// SPDX-License-Identifier: GPL-3.0-or-later
// The shell's side of Hyprland's windows.lua: every window action the shell asks for goes through
// here, and so does its half of minimize and restore. windows.lua owns the windows, their phases
// and every timing; the shell only draws (dock/Genie.qml) and reports back. Messages from
// windows.lua arrive as lines in $XDG_RUNTIME_DIR/oblio-fx (watched, so they take a millisecond,
// not a process start), each "EPOCH SEQ VERB ARGS": EPOCH is new with every Lua state (a config
// reload), SEQ counts 1, 2, ... within it. A line is taken once: an epoch not seen before starts
// over, lines of an epoch already left are old. The verbs:
//   leave ADDR X Y W H ACTIVE  put a picture of the window exactly over it; report ready
//   arrive ADDR X Y W H        the window is coming back, invisible, to this place: ready a picture
//                              of it, unseen in the dock icon; report ready
//   go ADDR MS                 fly the picture (into the dock, or out of it into the window's
//                              place) in MS; report done
//   drop ADDR                  the picture goes
//   keys                       a window takes focus: the desktop lets go of the keyboard
// Calls and reports go straight to Hyprland's socket. Reports carry the flight's way (out | in),
// so one about a dropped flight can't finish the next. Rects are in layout coordinates.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Singleton {
    id: root

    readonly property string minimizedWorkspace: "special:minimized"

    signal leaving(string address, rect from, bool active)
    signal arriving(string address, rect to)
    signal going(string address, int duration)
    signal dropped(string address)
    signal keysTaken()

    // a toplevel's address as windows.lua takes it
    function address(t) { return t.address.startsWith("0x") ? t.address : "0x" + t.address }
    function isMinimized(t) { return t.workspace !== null && t.workspace.name === minimizedWorkspace }

    function call(fn, arg) { Hyprland.dispatch(`function() oblio.${fn}(${arg}) end`) }
    function list(toplevels) { return "{ " + toplevels.map(t => `"${address(t)}"`).join(", ") + " }" }

    // the dock's left click on a running app; see windows.lua
    function toggleApp(toplevels) { call("toggle_app", list(toplevels)) }
    function focus(t) { call("focus", `"${address(t)}"`) }
    function restore(t) { call("restore", `"${address(t)}"`) }
    function close(toplevels) { call("close", list(toplevels)) }
    // whether the desktop (desktop/DesktopWindow.qml) has the keyboard: a click on the active window
    // then gives it back. Desktop.qml says it on every change; sent only when it differs, once at
    // the start (a shell that restarted while the desktop had the keys) and after a reload
    // (windows.lua starts over)
    property bool desktopHasKeys: false
    function desktopKeys(on) {
        if (!!on === desktopHasKeys) return
        desktopHasKeys = !!on
        call("desktop_keys", desktopHasKeys)
    }
    Connections {
        target: Hyprland
        function onRawEvent(event) { if (event.name === "configreloaded") root.call("desktop_keys", root.desktopHasKeys) }
    }

    function ready(address, way) { call("ready", `"${address}", "${way}"`) }
    function done(address, way) { call("done", `"${address}", "${way}"`) }

    // the epoch and the last message handled in it; -1 until the file is first read (what's in it
    // then is old); every epoch met so far
    property string epoch: ""
    property int last: -1
    property var epochs: ({})

    function read(text) {
        const lines = text.split("\n").map(l => l.split(" ")).filter(f => f.length > 2 && /^[0-9]+$/.test(f[1]))
        if (last < 0) {
            for (const f of lines) epochs[f[0]] = true
            const f = lines[lines.length - 1]
            epoch = f ? f[0] : ""
            last = f ? parseInt(f[1]) : 0
            return
        }
        for (const f of lines) {
            if (f[0] !== epoch) {
                if (epochs[f[0]]) continue
                epochs[f[0]] = true
                epoch = f[0]
                last = 0
            }
            const seq = parseInt(f[1])
            if (seq <= last) continue
            last = seq
            const n = i => parseInt(f[i])
            if (f[2] === "leave") leaving(f[3], Qt.rect(n(4), n(5), n(6), n(7)), f[8] === "true")
            else if (f[2] === "arrive") arriving(f[3], Qt.rect(n(4), n(5), n(6), n(7)))
            else if (f[2] === "go") going(f[3], n(4))
            else if (f[2] === "drop") dropped(f[3])
            else if (f[2] === "keys") keysTaken()
        }
    }

    // without a runtime dir windows.lua sends nothing (and says so in Hyprland's log)
    readonly property string runtime: Quickshell.env("XDG_RUNTIME_DIR") ?? ""
    Component.onCompleted: {
        if (!runtime) console.warn("Windows: XDG_RUNTIME_DIR is not set, no window animations")
        call("desktop_keys", false)
    }

    FileView {
        path: root.runtime ? root.runtime + "/oblio-fx" : ""
        watchChanges: true
        onFileChanged: reload()
        onLoaded: root.read(text())
        onLoadFailed: if (root.last < 0) root.last = 0
    }
}
