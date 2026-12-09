// SPDX-License-Identifier: GPL-3.0-or-later
// Glass: the shell's side of oblio-glass (desktop/glass), the Hyprland plugin that draws blur and glass.
// The plugin draws it behind the shapes the shell sends for each layer surface; GlassShape items
// (surfaces/GlassShape.qml) register here, and their shapes go out per layer and screen, live, once
// per frame while anything moves (coalesced, never held back) and only when they changed. available: the plugin is loaded and active
// (a Hyprland update pauses it until setup builds it again); without it Hyprland's blur draws them.
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    id: root

    // the plugin this shell talks to (Diagnostics.cpp STATUS_SCHEMA): an older one stays loaded until
    // the next login when Hyprland itself was updated since the last
    readonly property int schema: 3
    property bool available: false
    property string status: "Checking"
    // the first look is done (or Hyprland never answered): available is the real answer
    property bool probed: false

    // the newest probe's number: an older answer that comes later doesn't count. The plugin answers
    // `oblio_glass status` only while it runs; otherwise the plugin list says why (missing or paused)
    property int asked: 0
    function probe(): void {
        const n = ++asked
        Hypr.request("j/oblio_glass status", text => {
            if (n !== root.asked) return
            let status = null
            try { status = JSON.parse(text) } catch (e) {}
            if (status && status.active) {
                root.settle(status.schema === root.schema ? "" : "oblio-glass changes at the next login")
                return
            }
            Hypr.request("j/plugin list", text => {
                if (n !== root.asked) return
                let list = []
                try { list = JSON.parse(text) } catch (e) {}
                const p = Array.isArray(list) ? list.find(p => p.name === "oblio-glass") : null
                root.settle(!p ? "oblio-glass isn't loaded" : /^Paused/.test(p.description ?? "") ? p.description : "oblio-glass isn't active")
            })
        })
    }
    function settle(why: string): void {
        root.status = why
        root.available = why === ""
        root.probed = true
        root.sent = ({})
        root.changed()
    }
    Component.onCompleted: probe()
    Timer {
        running: !root.probed
        interval: 3000
        onTriggered: root.probed = true
    }
    // a reload can load, pause or drop the plugin
    Connections {
        target: Hypr
        function onConfigReloaded(): void { root.probe() }
    }

    // the plugin drops a screen's shapes with the screen: sent again if it comes back
    Connections {
        target: Quickshell
        function onScreensChanged(): void {
            const names = Quickshell.screens.map(s => s.name)
            const kept = {}
            for (const key in root.sent) if (names.includes(key.slice(key.lastIndexOf("@") + 1))) kept[key] = root.sent[key]
            root.sent = kept
        }
    }

    // the GlassShape items on screen
    property list<Item> items: []
    function register(item: Item): void { if (!root.items.includes(item)) { root.items = root.items.concat([item]); root.changed() } }
    function unregister(item: Item): void { if (root.items.includes(item)) { root.items = root.items.filter(i => i !== item); root.changed() } }
    // all the shapes a frame changed go out together, right after it
    property bool pending: false
    function changed(): void {
        if (pending) return
        pending = true
        Qt.callLater(flush)
    }

    function num(v: real): real { return Math.round(v * 2) / 2 }
    // s: a GlassShape.shape(); var: the Lua table for it
    function shapeData(s: var): var {
        const r = Array.isArray(s.radius) ? s.radius.map(num) : num(s.radius)
        return { x: num(s.x), y: num(s.y), w: num(s.w), h: num(s.h), radius: r, strength: Math.round(s.strength * 100) / 100 }
    }

    // layer + screen -> the Lua call that gives the plugin its shapes (og.shapes(ns, screen, shapes,
    // style), og.shapes(ns, screen) takes them away); what it last got (shapes taken away aren't
    // kept: nothing to take away again). A call the plugin refuses is in Hyprland's log
    property var sent: ({})   // var: a map, layer@screen -> Lua call
    function flush(): void {
        pending = false
        const calls = {}, gone = {}
        if (root.available) {
            const groups = {}
            for (const item of root.items) {
                const s = item.shape()
                if (!s) continue
                const key = item.namespace + "@" + item.screenName
                if (!groups[key]) groups[key] = { ns: item.namespace, screen: item.screenName, style: item.style, shapes: [] }
                groups[key].shapes.push(s)
            }
            for (const key in groups) {
                const g = groups[key]
                calls[key] = Hypr.expr("og.shapes", [g.ns, g.screen, g.shapes.map(root.shapeData), g.style])
            }
        }
        // ones no longer drawn get no glass
        for (const key in root.sent) if (!(key in calls)) {
            const at = key.lastIndexOf("@")
            const screen = key.slice(at + 1)
            calls[key] = Hypr.expr("og.shapes", [key.slice(0, at), screen])
            gone[key] = true
        }
        const out = Object.keys(calls).filter(k => root.sent[k] !== calls[k])
        if (!out.length) return
        Hypr.run("local og = hl.plugin.oblio_glass; if og then " + out.map(k => calls[k]).join(" ") + " end")
        const s = {}
        for (const k in calls) if (!gone[k]) s[k] = calls[k]
        root.sent = s
    }
}
