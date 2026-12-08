// SPDX-License-Identifier: GPL-3.0-or-later
// Hypr: the only place the shell writes Lua for Hyprland or talks to its sockets.
//   lua(v) / luaPretty(v)  a value as a Lua literal: strings with Lua escapes, finite numbers,
//                          booleans, lists and maps as tables, null as nil
//   run(code)              dispatches a function body; call(fn, args) runs fn(args...); dsp(name, arg)
//                          dispatches hl.dsp.name(arg), or hl.dsp.name() without one. Fire and forget (Quickshell logs a failed reply)
//   checked(what, code)    run(), with the reply read: a Lua error is logged and sent as failed()
//   request(cmd, reply)    one request on Hyprland's socket, like hyprctl ("j/monitors all"); reply(text)
//                          gets the answer, "" when there is none
// configReloaded / monitorsChanged: Hyprland's events, parsed once here for every service.
// A reload drops requests in flight (their sockets go with the old shell).
pragma Singleton
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Singleton {
    id: root

    signal failed(string what, string reply)
    signal configReloaded()
    signal monitorsChanged()

    // a request with no answer by then is given up
    readonly property int requestTimeout: 3000

    readonly property list<string> keywords: ["and", "break", "do", "else", "elseif", "end", "false", "for", "function", "global",
        "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"]

    function luaString(s: string): string {
        const named = { "\\": "\\\\", "\"": "\\\"", "\n": "\\n", "\r": "\\r", "\t": "\\t" }
        // decimal escapes take up to three digits: always three, so a digit after one stays a digit
        return "\"" + s.replace(/[\\"\x00-\x1f\x7f]/g, c => named[c] ?? "\\" + String(c.charCodeAt(0)).padStart(3, "0")) + "\""
    }
    function key(k: string): string {
        return /^[A-Za-z_][A-Za-z0-9_]*$/.test(k) && !keywords.includes(k) ? k : "[" + luaString(k) + "]"
    }
    function isList(v: var): bool {
        return Array.isArray(v) || (typeof v === "object" && typeof v.length === "number")
    }
    // indent: null = one line; a string = one entry per line under it, for a table that holds tables
    // of tables or doesn't fit a line
    readonly property int lineLength: 160
    function deep(v: var): bool {
        return v !== null && typeof v === "object" && Object.keys(v).some(k => v[k] !== null && typeof v[k] === "object")
    }
    function encode(v: var, indent: var): string {
        if (v === null || v === undefined) return "nil"
        if (typeof v === "boolean") return v ? "true" : "false"
        if (typeof v === "number") {
            if (isFinite(v)) return String(v)
            console.warn("Hypr: not a number for Lua:", v)
            return "nil"
        }
        if (typeof v === "string") return luaString(v)
        if (typeof v !== "object") return "nil"
        const list = isList(v)
        const items = list ? Array.from(v) : Object.keys(v).filter(k => v[k] !== undefined && typeof v[k] !== "function")
        if (!items.length) return "{}"
        const line = "{ " + items.map(x => list ? encode(x, null) : key(x) + " = " + encode(v[x], null)).join(", ") + " }"
        if (indent === null || (!items.some(x => deep(list ? x : v[x])) && indent.length + line.length <= lineLength)) return line
        const inner = indent + "    "
        const parts = items.map(x => list ? encode(x, inner) : key(x) + " = " + encode(v[x], inner))
        return "{\n" + parts.map(p => inner + p + ",\n").join("") + indent + "}"
    }
    function lua(v: var): string { return encode(v, null) }
    function luaPretty(v: var): string { return encode(v, "") }

    function expr(fn: string, args: var): string { return fn + "(" + Array.from(args).map(a => lua(a)).join(", ") + ")" }
    function run(code: string): void { Hyprland.dispatch("function() " + code + " end") }
    function call(fn: string, args: var): void { run(expr(fn, args)) }
    // no arg: hl.dsp.name() (hl.dsp.exit takes none)
    function dsp(name: string, arg: var): void { Hyprland.dispatch("hl.dsp." + name + "(" + (arg === undefined ? "" : lua(arg)) + ")") }
    function checked(what: string, code: string): void {
        send("dispatch function() " + code + " end", true, reply => {
            if (reply.trim() === "ok") return
            console.warn("Hypr:", what, "failed:", reply.trim() || "no reply")
            root.failed(what, reply.trim())
        })
    }

    // reply: a function, called with the reply text ("" when there's none)
    function request(command: string, reply: var): void { send(command, false, reply) }
    // short: the reply comes in one piece ("ok" or an error). The socket closes once the reply is
    // whole (short, or JSON that parses); otherwise Hyprland closes it, which Quickshell logs as an error
    function send(command: string, short: bool, reply: var): void {
        const path = Hyprland.requestSocketPath
        if (!path) {
            reply("")
            return
        }
        if (!requestSocket.createObject(root, { path: path, command: command, short: short, done: reply })) reply("")
    }
    Component {
        id: requestSocket
        Socket {
            id: socket
            required property string command
            required property bool short
            required property var done   // var: a function
            property string text: ""
            property bool over: false
            parser: SplitParser {
                splitMarker: ""
                onRead: data => {
                    socket.text += data
                    // not inside the socket's own read: closing it there frees it under Quickshell
                    if (socket.whole()) Qt.callLater(socket.close)
                }
            }
            onConnectionStateChanged: {
                if (connected) {
                    write(command)
                    flush()
                } else finish()
            }
            onError: finish()
            Component.onCompleted: connected = true
            function close(): void { connected = false }
            // the whole reply is in: a short one always, JSON once it parses
            function whole(): bool {
                if (short) return true
                if (!command.startsWith("j/")) return false
                try { JSON.parse(text); return true } catch (e) { return false }
            }
            function finish(): void {
                if (over) return
                over = true
                done(text)
                destroy()
            }
            property Timer timeout: Timer {
                running: true
                interval: root.requestTimeout
                onTriggered: socket.finish()
            }
        }
    }

    Connections {
        target: Hyprland
        function onRawEvent(event: HyprlandEvent): void {
            if (event.name === "configreloaded") root.configReloaded()
            else if (event.name === "monitoradded" || event.name === "monitorremoved"
                     || event.name === "monitoraddedv2" || event.name === "monitorremovedv2") root.monitorsChanged()
        }
    }
}
