// SPDX-License-Identifier: GPL-3.0-or-later
// The dock's apps, shared by its copies on every screen: pinned ones (Settings dockPinned, ids in
// order) and every app with a window, grouped by app (Apps.key). An app has an id, pinned, windows;
// the object stays the same while nothing about that app changes, so its icon doesn't re-evaluate
// when another app's windows come and go. The order of apps that aren't pinned is kept for the
// session (not saved). Window truth stays with Hyprland; this is only a projection of it.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Hyprland

Singleton {
    id: root

    readonly property var pinned: Settings.opts.dockPinned
    // keys of unpinned apps in the order they were dragged to; new ones go last
    property list<string> otherOrder: []

    // a window's app id: Wayland's, else what Hyprland calls its class (XWayland)
    function idOf(t: var): string {
        if (t.wayland && t.wayland.appId) return t.wayland.appId
        const ipc = t.lastIpcObject
        return ipc && ipc.class ? ipc.class : ""
    }
    function keyOf(t: var): string { return Apps.key(idOf(t)) }

    // apps by key: pinned first, then everything else that has a window
    readonly property var groups: {
        const g = {}
        for (const id of root.pinned)
            g[Apps.key(id)] = { id, pinned: true, windows: [] }
        for (const t of Hyprland.toplevels.values) {
            const id = idOf(t)
            if (!id) continue
            const k = Apps.key(id)
            if (!g[k]) g[k] = { id, pinned: false, windows: [] }
            g[k].windows.push(t)
        }
        return g
    }
    // groups, keeping the previous object of every app that didn't change
    property var apps: ({})
    onGroupsChanged: root.apps = reuse(root.apps, root.groups)
    Component.onCompleted: root.apps = reuse({}, root.groups)
    function reuse(old: var, fresh: var): var {
        const same = (a, b) => a.id === b.id && a.pinned === b.pinned && a.windows.length === b.windows.length
            && a.windows.every((t, i) => t === b.windows[i])
        const out = {}
        for (const k in fresh) out[k] = old[k] && same(old[k], fresh[k]) ? old[k] : fresh[k]
        return out
    }
    function app(key: string): var { return root.apps[key] ?? null }

    readonly property var keys: Object.keys(root.apps)
    readonly property var pinnedKeys: root.keys.filter(k => root.apps[k].pinned)
    readonly property var otherKeys: {
        const rank = k => { const i = root.otherOrder.indexOf(k); return i < 0 ? Number.MAX_SAFE_INTEGER : i }
        return root.keys.filter(k => !root.apps[k].pinned)
            .map((k, i) => [k, i]).sort((a, b) => rank(a[0]) - rank(b[0]) || a[1] - b[1]).map(p => p[0])
    }

    function isPinned(id: string): bool { return root.pinned.some(p => Apps.key(p) === Apps.key(id)) }
    function pin(id: string): void { if (!isPinned(id)) Settings.set("dockPinned", root.pinned.concat([id])) }
    function unpin(id: string): void { Settings.set("dockPinned", root.pinned.filter(p => Apps.key(p) !== Apps.key(id))) }
    function togglePin(id: string): void { if (isPinned(id)) unpin(id); else pin(id) }

    // a new order from the dock: keys, "|" between pinned and the rest (no "|": nothing pinned).
    // Keys of apps gone by now (their last window closed) are dropped
    function commitOrder(list: var): void {
        const l = list.filter(k => k === "|" || k in root.apps)
        const cut = l.indexOf("|")
        if (cut >= 0) {
            const ids = l.slice(0, cut).map(k => root.apps[k].id)
            if (JSON.stringify(ids) !== JSON.stringify(root.pinned)) Settings.set("dockPinned", ids)
        }
        root.otherOrder = cut >= 0 ? l.slice(cut + 1) : l
    }

    // a click: start it when it has no window, else focus, minimize or bring back its windows
    function activate(key: string): void {
        const a = app(key)
        if (!a) return
        if (a.windows.length === 0) Apps.launch(a.id)
        else Windows.toggleApp(a.windows)
    }
}
