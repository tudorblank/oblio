// SPDX-License-Identifier: GPL-3.0-or-later
// Oblio's notification server. Each new notification is an entry: shown as a card for a while
// (notifications/Toasts.qml) unless Do Not Disturb is on (critical ones still are), and kept in the
// history the bar's bell lists, saved in the shell's state folder so it outlasts restarts, until
// removed there. Transient ones (notices like the floating mode's) are only cards.
// An entry: key, app, icon, summary, body, image, time (ms), critical, transient. While the app
// keeps its notification, live[key] is it: its actions work. The shell's own notices (battery,
// desktop errors) come through post(): an entry at once, no D-Bus round trip, no actions.
pragma Singleton
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Services.Notifications

Singleton {
    id: root

    readonly property int keep: 100              // entries the history holds
    readonly property int defaultTimeout: 7000   // how long a card stays when the app doesn't say
    readonly property int shortestTimeout: 3000

    // var: entries are plain objects (entry() below), live and relinks are maps
    // newest first; this is the history, the file is only written from it (read once, at start)
    property var history: []
    property real readAt: 0
    readonly property int unread: history.filter(e => e.time > readAt).length
    // the file didn't parse: it was copied to .bak and isn't written over until a new entry comes
    property bool held: false
    property var toasts: []                      // entries shown as cards right now, newest first
    property var live: ({})                      // key -> the server's notification
    readonly property bool dnd: Settings.opts.notifyDnd
    function setDnd(on: bool): void { Settings.set("notifyDnd", on) }
    // across shell reloads (the server keeps the live ones): id -> { key, time, shown }. First child: kept by position
    PersistentProperties {
        id: memory
        reloadableId: "notifications"
        property string links: ""
        onLoaded: { try { root.relinks = JSON.parse(links || "{}") } catch (err) { root.relinks = {} } }
    }
    property var relinks: ({})
    function remember(): void {
        const l = {}
        for (const k in live) {
            const n = live[k]
            const e = toasts.find(t => t.key === k) ?? history.find(h => h.key === k)
            if (n && e) l[n.id] = { key: k, time: e.time, shown: toasts.includes(e) }
        }
        memory.links = JSON.stringify(l)
    }
    onLiveChanged: remember()
    onToastsChanged: remember()
    onHistoryChanged: remember()

    // ticks while anything is listed, so "5 min ago" moves on
    property real now: Date.now()
    readonly property int tick: 30000            // "N min ago" is in minutes: twice a minute is enough
    Timer { running: root.history.length > 0; interval: root.tick; repeat: true; onTriggered: root.now = Date.now() }

    // how long an entry's card stays
    function timeout(e: var): int {
        const t = root.live[e.key]?.expireTimeout ?? -1
        return t > 0 ? Math.max(t, root.shortestTimeout) : root.defaultTimeout
    }
    // nothing needs the app's notification once its card is gone, unless the history can still run its actions
    // var: qmllint can't read the length of Notification.actions
    function needed(n: var): bool { return !n.transient && n.actions.length > 0 }
    // its card is done (reason "expired": its time ran out; "dismissed": the user closed it): the app's
    // notification goes too, unless its actions are still wanted
    function hideToast(key: string, reason: string): void {
        toasts = toasts.filter(e => e.key !== key)
        const n = live[key]
        if (n && !needed(n)) reason === "expired" ? n.expire() : n.dismiss()
    }
    function remove(key: string): void {
        live[key]?.dismiss()
        history = history.filter(e => e.key !== key)
        save()
    }
    function clear(): void {
        for (const e of history) live[e.key]?.dismiss()
        history = []
        save()
    }
    function markRead(): void { readAt = Date.now(); save() }

    function save(): void {
        if (!held) file.setText(JSON.stringify({ items: history, readAt }))
    }
    property bool loaded: false
    function load(): void {
        if (loaded) return
        loaded = true
        const text = file.text()
        if (!text) return
        try {
            const d = JSON.parse(text)
            if (!Array.isArray(d.items)) throw new Error("no items list")
            history = d.items.filter(e => e && typeof e.key === "string" && typeof e.time === "number")
            readAt = Number(d.readAt) || 0
        } catch (err) {
            held = true
            backup.setText(text)
            console.warn(`notifications: ${file.path} doesn't parse (${err.message}); kept as notifications.json.bak, history starts empty`)
        }
    }
    Component.onCompleted: load()
    // runs an action of a live one (the default one when id is "default"); false when it's gone
    function invoke(key: string, id: string): bool {
        const a = live[key]?.actions.find(a => a.identifier === id)
        if (!a) return false
        a.invoke()
        hideToast(key, "dismissed")
        return true
    }
    // var: a JS array of the live notification's NotificationActions
    function actions(key: string): var { return (live[key]?.actions ?? []).filter(a => a.identifier !== "default") }
    function ago(e: var): string { return Format.ago(e.time, now) }
    // the app's icon: what it sent, or its desktop entry's (by id, or found by the app's name)
    function icon(e: var): string { return Apps.icon(e.icon) }

    function entry(n: Notification, key: string, time: real): var {
        return {
            key, time,
            app: n.appName || "Notification",
            icon: n.appIcon || n.desktopEntry || n.appName,
            summary: n.summary, body: n.body, image: n.image,
            critical: n.urgency === NotificationUrgency.Critical,
            transient: n.transient,
        }
    }
    function track(n: Notification, key: string): void {
        n.tracked = true
        live = Object.assign({}, live, { [key]: n })
    }
    // newest first in the history; pictures the app sent as data don't outlast the shell: files only
    function record(e: var): void {
        load()
        const kept = Object.assign({}, e, { image: /^(\/|file:)/.test(e.image) ? e.image : "", rev: undefined })
        const all = [kept].concat(history.filter(h => h.key !== e.key))
        for (const h of all.slice(keep)) live[h.key]?.expire()
        history = all.slice(0, keep)
        held = false
        save()
    }
    function show(e: var): void { toasts = [e].concat(toasts.filter(t => t.key !== e.key)) }
    // an app replaced one: the server changed it in place. Its entry follows, newest again; its card shows the new
    // text with a fresh countdown (rev)
    property var updated: []   // var: a JS array the next applyUpdates() takes
    function changed(n: Notification): void {
        if (!updated.includes(n)) updated.push(n)
        Qt.callLater(applyUpdates)
    }
    function applyUpdates(): void {
        const list = updated
        updated = []
        for (const n of list) {
            const key = Object.keys(live).find(k => live[k] === n)
            if (key === undefined || !n.tracked) continue
            const old = toasts.find(t => t.key === key)
            const e = entry(n, key, Date.now())
            e.rev = (old?.rev ?? 0) + 1
            now = e.time
            if (!e.transient) record(e)
            if (old) toasts = toasts.map(t => t.key === key ? e : t)
            else if (!dnd || e.critical) show(e)
            else if (!needed(n)) n.expire()
        }
    }
    // a notice from the shell itself: { app, summary, body, urgency (NotificationUrgency), icon (a name
    // or path), transient }. Shown and kept like any other (not shown under Do Not Disturb unless critical)
    property int posted: 0
    function post(n: var): string {
        const time = Date.now()
        const e = {
            key: time.toString(36) + "-shell" + (++posted), time,
            app: n.app || "Oblio", icon: n.icon ?? "", summary: n.summary ?? "", body: n.body ?? "", image: "",
            critical: n.urgency === NotificationUrgency.Critical, transient: n.transient === true,
        }
        now = time
        if (!e.transient) record(e)
        if (!dnd || e.critical) show(e)
        return e.key
    }
    // after a reload the server hands back what it kept: each goes back to its entry and card, never a new one;
    // one the shell can't place, or nothing needs any more, is released
    function relink(n: Notification): void {
        const link = root.relinks[n.id]
        const listed = link !== undefined && root.history.some(h => h.key === link.key)
        if (!link || !(link.shown || listed && root.needed(n))) {
            n.expire()
            return
        }
        track(n, link.key)
        if (link.shown) show(entry(n, link.key, link.time))
    }

    NotificationServer {
        id: server
        keepOnReload: true
        persistenceSupported: true
        bodySupported: true
        bodyMarkupSupported: true
        bodyHyperlinksSupported: true
        actionsSupported: true
        imageSupported: true

        onNotification: n => {
            if (n.lastGeneration) return root.relink(n)
            const e = root.entry(n, Date.now().toString(36) + "-" + n.id, Date.now())
            const shown = !root.dnd || e.critical
            // never shown and nothing to run later: released at once (untracked = closed as expired)
            if (!shown && !root.needed(n)) n.expire()
            else root.track(n, e.key)
            root.now = e.time
            if (!e.transient) root.record(e)
            if (shown) root.show(e)
        }
    }

    Instantiator {
        model: server.trackedNotifications
        delegate: Connections {
            id: follow
            required property Notification modelData
            target: follow.modelData
            function onSummaryChanged(): void { root.changed(follow.modelData) }
            function onBodyChanged(): void { root.changed(follow.modelData) }
            function onImageChanged(): void { root.changed(follow.modelData) }
            function onActionsChanged(): void { root.changed(follow.modelData) }
            function onExpireTimeoutChanged(): void { root.changed(follow.modelData) }
            function onUrgencyChanged(): void { root.changed(follow.modelData) }
            function onAppNameChanged(): void { root.changed(follow.modelData) }
            function onAppIconChanged(): void { root.changed(follow.modelData) }
            function onTransientChanged(): void { root.changed(follow.modelData) }
        }
    }

    // the app closed one: its card goes, its entry stays in the history
    Connections {
        target: server.trackedNotifications
        function onValuesChanged(): void {
            const l = {}
            for (const k in root.live) if (root.live[k]?.tracked) l[k] = root.live[k]
            root.live = l
            const kept = root.toasts.filter(e => l[e.key] !== undefined)
            if (kept.length !== root.toasts.length) root.toasts = kept
        }
    }

    // nobody else writes it: no watching (own writes came back as changes and reverted newer entries)
    FileView {
        id: file
        path: Quickshell.statePath("notifications.json")
        blockLoading: true
        printErrors: false
    }
    FileView {
        id: backup
        path: Quickshell.statePath("notifications.json.bak")
        preload: false
    }
}
