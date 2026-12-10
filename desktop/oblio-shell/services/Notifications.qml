// SPDX-License-Identifier: GPL-3.0-or-later
// Oblio's notification server. Each new notification is an entry: shown as a card for a while
// (notifications/Toasts.qml; clocks: the time each has left) unless Do Not Disturb is on (critical
// ones still are), and kept in the history the bar's bell lists, saved in the shell's state folder so
// it outlasts restarts, until removed there (oblio-core NotificationStore writes the file: off the GUI
// thread, a broken one is moved aside, never written over). Transient ones (notices like the floating
// mode's) are only cards.
// An entry: key, app, icon, summary, body, image, time (ms), critical, transient. While the app
// keeps its notification, live[key] is it: its actions work. The shell's own notices (battery,
// desktop errors) come through post(): an entry at once, no D-Bus round trip, no actions.
pragma Singleton
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Services.Notifications
import Oblio.Core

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
    // the file is left alone (written by a newer Oblio, or unreadable): the history isn't saved
    readonly property bool held: store.held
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
    onToastsChanged: { remember(); trim() }
    onHistoryChanged: remember()

    // moves "5 min ago" on, only while a card is on screen (each one needs it: NotificationCard)
    property real now: Date.now()
    readonly property int tick: 30000            // "N min ago" is in minutes: twice a minute is enough
    Demand { id: cards; onActiveChanged: if (cards.active) root.now = Date.now() }
    function need(who: QtObject, on: bool): void { cards.need(who, on) }
    Timer { running: cards.active; interval: root.tick; repeat: true; onTriggered: root.now = Date.now() }

    // how long each card has left, by key: { total, left (ms, when it last started or stopped), since
    // (the watch's time then; -1 while it stands still: the pointer is on it) }. A critical one has
    // none (it stays until closed), nor one on its way out
    property var clocks: ({})                    // var: a map, replaced on every change
    property string pointed: ""                   // the card the pointer is on
    ElapsedTimer { id: watch }                   // the date can be set while a card counts
    function setClock(key: string, total: real, left: real): void {
        clocks = Object.assign({}, clocks, { [key]: { total, left, since: pointed === key ? -1 : watch.elapsedMs() } })
        schedule()
    }
    // c: a clocks entry (var: a plain object)
    function leftOf(c: var): real { return c.since < 0 ? c.left : Math.max(0, c.left - (watch.elapsedMs() - c.since)) }
    // the pointer is on a card (it stands still meanwhile), or left it
    function hold(key: string, on: bool): void {
        if (on === (pointed === key)) return
        const before = pointed
        pointed = on ? key : ""
        for (const k of new Set([before, key])) if (clocks[k]) setClock(k, clocks[k].total, leftOf(clocks[k]))
    }
    // cards on their way out, folding (Toasts says when they have: folded()): key -> why. Until then they
    // and their notifications are still here: one its app replaces meanwhile opens again
    property var leaving: ({})                   // var: a map, replaced on every change
    function leave(key: string, reason: string): void {
        leaving = Object.assign({}, leaving, { [key]: reason })
        trim()
    }
    function folded(key: string): void { if (key in leaving) hideToast(key, leaving[key]) }
    // one its app closed, or clicked to run its action, is gone at once (true: it folds like the others)
    readonly property bool foldAll: false
    function drop(key: string): void { if (foldAll) leave(key, "dismissed"); else hideToast(key, "dismissed") }
    // only the cards shown have a clock or are leaving
    function trim(): void {
        const going = {}, kept = {}
        for (const e of toasts) {
            if (e.key in leaving) going[e.key] = leaving[e.key]
            else if (clocks[e.key] && !e.critical) kept[e.key] = clocks[e.key]
        }
        leaving = going
        clocks = kept
        if (!toasts.some(e => e.key === pointed)) pointed = ""
        schedule()
    }
    // one timer, for the next one to run out
    function schedule(): void {
        const running = Object.values(clocks).filter(c => c.since >= 0).map(c => leftOf(c))
        expiry.stop()
        if (!running.length) return
        expiry.interval = Math.ceil(Math.min(...running))
        expiry.start()
    }
    Timer {
        id: expiry
        onTriggered: {
            for (const k of Object.keys(root.clocks).filter(k => root.leftOf(root.clocks[k]) === 0)) root.leave(k, "expired")
            root.schedule()
        }
    }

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

    function save(): void { store.save(history, readAt) }
    property bool loaded: false
    function load(): void {
        if (loaded) return
        loaded = true
        const d = store.load()
        history = d.items
        readAt = d.readAt
    }
    Component.onCompleted: load()
    // runs an action of a live one (the default one when id is "default"); false when it's gone
    function invoke(key: string, id: string): bool {
        const a = live[key]?.actions.find(a => a.identifier === id)
        if (!a) return false
        a.invoke()
        drop(key)
        return true
    }
    // var: the buttons of a live one, [{ id, text }]
    function actions(key: string): var {
        return (live[key]?.actions ?? []).filter(a => a.identifier !== "default").map(a => ({ id: a.identifier, text: a.text }))
    }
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
        const kept = Object.assign({}, e, { image: /^(\/|file:)/.test(e.image) ? e.image : "" })
        const all = [kept].concat(history.filter(h => h.key !== e.key))
        for (const h of all.slice(keep)) live[h.key]?.expire()
        history = all.slice(0, keep)
        save()
    }
    // a new card on top, or one's new text in its place; its time starts over
    function show(e: var): void {
        delete leaving[e.key]
        toasts = toasts.some(t => t.key === e.key) ? toasts.map(t => t.key === e.key ? e : t) : [e].concat(toasts)
        if (!e.critical) setClock(e.key, timeout(e), timeout(e))
    }
    // an app replaced one: the server changed it in place. Its entry follows, newest again, and so does its card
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
            const e = entry(n, key, Date.now())
            now = e.time
            if (!e.transient) record(e)
            if (!dnd || e.critical || toasts.some(t => t.key === key)) show(e)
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
            for (const e of root.toasts.filter(e => l[e.key] === undefined)) root.drop(e.key)
        }
    }

    // nobody else writes it: not watched (own writes came back as changes and reverted newer entries)
    NotificationStore {
        id: store
        path: Quickshell.statePath("notifications.json")
    }
}
