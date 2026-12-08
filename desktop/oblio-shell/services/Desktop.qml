// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop's files: the Desktop folder (XDG, UserDirs), read and watched by oblio-core's DesktopFolder (GIO, the
// same as Files sees it: names, hidden, modified, icon names, kind, the thumbnail Files made or, for videos, one
// made here; launchers' own names and icons). Files are changed by FileOps (one job queue, part folders), opened by
// Launch, and go through the clipboard with FileClipboard. Drawn by desktop/DesktopWindow.qml, one per screen.
// Where each icon is: a position per screen and file name, kept in desktop.json (statePath), in
// pixels from the top left of the screen's free area. Placement "free" keeps any spot, "grid" snaps
// to cells; a new file takes the first free cell, top to bottom, then the next column. "Keep
// arranged by" sorts them into the cells instead, as files come and go. A file whose screen isn't
// there shows on the focused screen until it's back.
pragma Singleton
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland
import Oblio.Core

Singleton {
    id: root

    // var properties: maps by path, screen or name, plain objects, or JS arrays of paths (ScriptModel takes
    // no typed list)
    readonly property string home: Quickshell.env("HOME")
    // a Desktop folder that is home itself means there is none (UserDirs gives "")
    readonly property string folder: UserDirs.desktop
    readonly property bool enabled: option("enabled")
    onFolderChanged: restart()
    // what was shown and chosen for the folder before goes; its saved spots are kept by folder
    function restart(): void {
        info = ({})
        paths = []
        leaving = ({})
        selection = ({})
        listed = false
        usePositions()
        if (folder) FileOps.sweep(folder)
    }
    Component.onCompleted: restart()

    // the folder's files (rows only after a whole listing; then one by one)
    DesktopFolder {
        id: dir
        path: root.folder
        active: root.enabled
        // a file that went stays this long (its icon fades)
        removeDelay: Theme.ms(300)
        thumbnailDir: Quickshell.cachePath("thumbnails")
        onRenamed: (from, to) => root.renamedFile(from, to)
        onChanged: paths => root.sync(paths)
        onStatusChanged: {
            root.listed = dir.status === DesktopFolder.Ready
            if (dir.status === DesktopFolder.Failed) console.warn(`Desktop: ${root.folder} can't be read: ${dir.error}`)
        }
    }

    function option(key: string): var { return Parts.option("desktop", key) }
    // a file:// URI's path ("" for any other URI or a malformed one)
    function pathOf(uri: var): string { return Paths.fromUrl(String(uri)) }
    // a file right in the Desktop folder (none while there's no folder)
    function inFolder(p: string): bool { return folder !== "" && p.length > folder.length + 1 && p.lastIndexOf("/") === folder.length && p.startsWith(folder + "/") }

    // one cell: a name as wide as one and a half icons, under the icon
    readonly property int iconSize: option("iconSize")
    readonly property int spacing: option("spacing")
    readonly property int labelLines: option("labelLines")
    readonly property int labelGap: 4
    readonly property int cellWidth: Math.round(iconSize * 1.5)
    readonly property int cellHeight: iconSize + labelGap + Math.ceil(labelLines * metrics.height)
    readonly property alias labelFont: metrics.font
    FontMetrics {
        id: metrics
        font.family: Theme.fontUi
        font.pixelSize: Theme.textLabel
        font.weight: Font.Medium
    }

    // by path: name, display (the name as shown), uri, isDir, hidden, exec (can be run), trusted, size, modified (usec),
    // icons (theme names, most specific first), type (content type), thumb (a valid thumbnail file), launcher ({ name,
    // nameKey, icon, takesFiles, link } for a .desktop that is one)
    property var info: ({})
    // a whole listing is in: only then do the spots of files that are gone go
    property bool listed: false
    // the folder's changes into info: what went fades where it was (not a rename), what came back stops leaving
    function sync(changed: var): void {
        const next = Object.assign({}, info), left = Object.assign({}, leaving)
        let reorder = false
        for (const p of changed) {
            const f = dir.get(p), was = info[p]
            if (f.path && !f.gone) {
                reorder = reorder || !was || was.name !== f.name || was.isDir !== f.isDir || was.hidden !== f.hidden
                next[p] = f
                delete left[p]
                continue
            }
            if (info[p] && placed[p] && started && !isQuiet(p))
                left[p] = { info: info[p], at: placed[p], picture: picture(p) }
            else if (!f.path) delete left[p]
            reorder = reorder || was !== undefined
            delete next[p]
        }
        leaving = left
        info = next
        // kept arranged by size or date: any change may move it
        if (reorder) resort()
        else if (keepArranged !== "none" && keepArranged !== "name") relayout()
    }
    // renamed (here or by any app): its spot and selection go with it, and it doesn't fade
    function renamedFile(from: string, to: string): void {
        const a = from.slice(from.lastIndexOf("/") + 1), b = to.slice(to.lastIndexOf("/") + 1)
        const until = Date.now() + 10000
        quiet = Object.assign({}, quiet, { [from]: until, [to]: until })
        const pos = JSON.parse(JSON.stringify(positions))
        let moved = false
        for (const s in pos) if (pos[s][a]) {
            pos[s][b] = pos[s][a]
            delete pos[s][a]
            moved = true
        }
        if (moved) save(pos)
        if (selection[from]) {
            const sel = Object.assign({}, selection, { [to]: true })
            delete sel[from]
            selection = sel
        }
        if (anchor === from) anchor = to
        if (cursor === from) cursor = to
        if (renaming === from) renaming = to
    }
    // the paths shown, folders first, then by name
    // (sorted again only when that order can change: a file came or went, or changed its name, kind or hidden;
    // a download growing changes only its size)
    property var paths: []
    readonly property bool showHidden: option("hidden")
    onShowHiddenChanged: resort()
    function resort(): void { paths = sorted(Object.keys(info).filter(p => showHidden || !info[p].hidden), "name") }
    // paths in an order: folders first, then by name, kind, date modified (newest first) or size
    // (largest first), then by name
    function sorted(list: list<string>, key: string): var {
        const by = ({
            kind: (a, b) => a.type.localeCompare(b.type),
            modified: (a, b) => b.modified - a.modified,
            size: (a, b) => b.size - a.size,
        })[key] ?? (() => 0)
        return list.slice().sort((p, q) => {
            const a = info[p], b = info[q]
            return (b.isDir - a.isDir) || by(a, b) || compareNames(a.name, b.name)
        })
    }
    // names in the order Files gives them: numbers by value ("2" before "10"), case aside (Qt's
    // localeCompare ignores its numeric option)
    function compareNames(a: string, b: string): real {
        const x = a.toLowerCase().match(/\d+|\D+/g) ?? [], y = b.toLowerCase().match(/\d+|\D+/g) ?? []
        for (let i = 0; i < Math.min(x.length, y.length); i++) {
            if (x[i] === y[i]) continue
            if (/^\d/.test(x[i]) && /^\d/.test(y[i])) return (Number(x[i]) - Number(y[i])) || (x[i].length - y[i].length)
            return x[i].localeCompare(y[i])
        }
        return x.length - y.length
    }

    // the free area of each screen with a desktop (DesktopWindow reports it), by screen name
    property var areas: ({})
    function setArea(name: string, w: real, h: real): void {
        const a = areas[name]
        if (a && a.w === w && a.h === h) return
        areas = Object.assign({}, areas, { [name]: { w, h } })
        relayout()
    }
    function removeArea(name: string): void {
        const a = Object.assign({}, areas)
        delete a[name]
        areas = a
        relayout()
    }
    // where new files and icons whose screen is gone go: the focused screen (else the first)
    readonly property string primary: {
        const f = Hyprland.focusedMonitor?.name ?? ""
        return areas[f] ? f : Quickshell.screens[0]?.name ?? ""
    }

    // the grid: cells top to bottom, then the next column, with spacing around them
    readonly property int pitchX: cellWidth + spacing
    readonly property int pitchY: cellHeight + spacing
    function columns(screen: string): int { return Math.max(1, Math.floor((areas[screen].w - spacing) / pitchX)) }
    function rows(screen: string): int { return Math.max(1, Math.floor((areas[screen].h - spacing) / pitchY)) }
    function cellX(c: int): real { return spacing + c * pitchX }
    function cellY(r: int): real { return spacing + r * pitchY }
    // a saved spot that fits this screen now (it may have shrunk): inside it, on a cell in a grid
    function fit(screen: string, x: real, y: real): var {
        const a = areas[screen]
        x = Math.max(0, Math.min(x, a.w - cellWidth))
        y = Math.max(0, Math.min(y, a.h - cellHeight))
        if (option("placement") !== "grid") return [x, y]
        return [cellX(Math.min(columns(screen) - 1, Math.max(0, Math.round((x - spacing) / pitchX)))),
                cellY(Math.min(rows(screen) - 1, Math.max(0, Math.round((y - spacing) / pitchY))))]
    }

    // which cells icons cover, by screen ("column,row"): an icon anywhere covers every cell it overlaps
    function occupancy(): var {
        const taken = {}
        return {
            mark(screen, x, y) {
                if (!taken[screen]) taken[screen] = new Set()
                const set = taken[screen]
                for (let c = Math.floor((x - spacing) / pitchX); c <= Math.ceil((x - spacing) / pitchX); c++)
                    for (let r = Math.floor((y - spacing) / pitchY); r <= Math.ceil((y - spacing) / pitchY); r++)
                        if (Math.abs(cellX(c) - x) < cellWidth && Math.abs(cellY(r) - y) < cellHeight) set.add(c + "," + r)
            },
            free(screen, c, r) { return !taken[screen]?.has(c + "," + r) },
        }
    }
    // the first free cell: on one screen (the main one unless told), then the others; when all
    // are taken, that screen's last cell
    function firstFree(taken: var, first: var): var {
        const s0 = first ?? root.primary
        const screens = [s0].concat(Object.keys(areas).filter(s => s !== s0))
        for (const s of screens)
            for (let c = 0; c < columns(s); c++)
                for (let r = 0; r < rows(s); r++)
                    if (taken.free(s, c, r)) return { screen: s, x: cellX(c), y: cellY(r) }
        return { screen: s0, x: cellX(columns(s0) - 1), y: cellY(rows(s0) - 1) }
    }
    // the free cell nearest a spot on a screen; toward ({ x, y }, a move's direction): of cells about
    // as near, the ones that way win (icons that find room go on with the move, not back)
    function nearestFree(taken: var, screen: string, x: real, y: real, toward: var): var {
        let best = null, d = Infinity
        const len = toward ? Math.hypot(toward.x, toward.y) : 0
        for (let c = 0; c < columns(screen); c++)
            for (let r = 0; r < rows(screen); r++) {
                const bias = len ? ((cellX(c) - x) * toward.x + (cellY(r) - y) * toward.y) / len * pitchX / 2 : 0
                const e = (cellX(c) - x) ** 2 + (cellY(r) - y) ** 2 - bias
                if (e < d && taken.free(screen, c, r)) { d = e; best = { screen, x: cellX(c), y: cellY(r) } }
            }
        return best ?? firstFree(taken)
    }

    // where every shown icon is: by path { screen, x, y, away (its own screen isn't there) };
    // paths by screen, for each screen's window (leaving ones too, while they fade)
    property var placed: ({})
    property var onScreen: ({})
    // icons whose screen is gone: the screen each borrows a cell on, by file name, kept until
    // it's back (so they don't follow the focus around)
    property var borrowed: ({})
    // icons that come and go fade, except at the start and when renamed (quiet: path -> until)
    property bool started: false
    // (by path: { info, at, picture }: what it showed, its file is gone)
    property var leaving: ({})
    onLeavingChanged: relayout()
    property var quiet: ({})
    function isQuiet(path: string): bool { return (quiet[path] ?? 0) > Date.now() }
    // a screen whose window never reports (a mirrored output?) doesn't keep icons off the others
    property bool waited: false
    Timer {
        running: root.loaded && !root.waited
        interval: 1000
        onTriggered: {
            root.waited = true
            root.relayout()
        }
    }
    function relayout(): void { Qt.callLater(layout) }
    function layout(): void {
        // every screen's window has reported its area (or a second has passed), and the saved
        // spots are read
        if (!loaded || !areas[primary] || (!waited && Quickshell.screens.some(s => !areas[s.name]))) return
        const pos = JSON.parse(JSON.stringify(positions))
        const placed = {}, taken = occupancy()
        let changed = false
        const put = (p, at, away) => {
            placed[p] = { screen: at.screen, x: at.x, y: at.y, away }
            taken.mark(at.screen, at.x, at.y)
        }
        const keep = option("arrange")
        if (keep !== "none") {
            for (const p of sorted(paths, keep)) put(p, firstFree(taken), false)
        } else {
            const later = []
            for (const p of paths) {
                const n = info[p].name
                const s = Object.keys(areas).find(s => pos[s]?.[n])
                if (!s) {
                    later.push(p)
                    continue
                }
                const [x, y] = fit(s, pos[s][n][0], pos[s][n][1])
                put(p, { screen: s, x, y }, false)
            }
            // new files take the spot kept for them (dropped, pasted, renamed) or the first free cell;
            // one saved on a screen that's gone only borrows it
            const borrows = {}
            for (const p of later) {
                const n = info[p].name, away = Object.keys(pos).some(s => pos[s][n])
                const e = expected[n] && areas[expected[n].screen] ? expected[n] : null
                if (away) borrows[n] = areas[borrowed[n]] ? borrowed[n] : primary
                const at = e ? { screen: e.screen, x: fit(e.screen, e.x, e.y)[0], y: fit(e.screen, e.x, e.y)[1] }
                             : firstFree(taken, away ? borrows[n] : primary)
                put(p, at, away)
                if (!away) {
                    spot(pos, n, at)
                    changed = true
                }
            }
            if (JSON.stringify(borrows) !== JSON.stringify(borrowed)) borrowed = borrows
        }
        // spots of files that are gone (hidden ones keep theirs, and ones about to appear)
        const names = new Set(Object.values(info).map(f => f.name))
        const now = Date.now(), kept = {}
        for (const n in expected) if (expected[n].until > now && !names.has(n)) kept[n] = expected[n]
        if (Object.keys(kept).length !== Object.keys(expected).length) expected = kept
        // (keys taken first: deleting while for-in walks the same object skips some)
        if (listed) for (const s in pos) for (const n of Object.keys(pos[s])) if (!names.has(n) && !kept[n]) {
            delete pos[s][n]
            changed = true
        }
        const on = {}
        for (const p in leaving) if (!info[p]) placed[p] = leaving[p].at
        for (const p of paths.concat(Object.keys(leaving).filter(p => !info[p])))
            on[placed[p].screen] = (on[placed[p].screen] ?? []).concat([p])
        root.placed = placed
        root.onScreen = on
        // a renamed file's icon is made now (quietly): its name needn't stay quiet any longer
        if (Object.keys(quiet).some(p => info[p])) {
            const q = {}
            for (const p in quiet) if (!info[p]) q[p] = quiet[p]
            quiet = q
        }
        if (changed) save(pos)
        if (!started) Qt.callLater(() => root.started = true)
    }

    // a file's one saved spot: { screen, x, y }
    function spot(pos: var, name: string, at: var): void {
        for (const s in pos) delete pos[s][name]
        if (!pos[at.screen]) pos[at.screen] = {}
        pos[at.screen][name] = [at.x, at.y]
    }
    // saves new spots for some icons, in order: where(path, taken) gives each one's; the spots of
    // fixed (paths) count as taken
    function place(order: list<string>, where: var, fixed: var): void {
        // never before the saved spots are read: they'd be written over
        if (!loaded) return
        const pos = JSON.parse(JSON.stringify(positions)), taken = occupancy()
        for (const p of fixed ?? []) if (placed[p]) taken.mark(placed[p].screen, placed[p].x, placed[p].y)
        for (const p of order) {
            const at = where(p, taken)
            taken.mark(at.screen, at.x, at.y)
            spot(pos, info[p].name, at)
        }
        save(pos, true)
        relayout()
    }
    // every icon kept where it is now (not the ones only borrowing a screen); snapped: each on the
    // free cell nearest it, in reading order
    function keepPlaces(snap: bool): void {
        const order = paths.filter(p => placed[p] && !placed[p].away)
            .sort((a, b) => (placed[a].x - placed[b].x) || (placed[a].y - placed[b].y))
        place(order, (p, taken) => snap ? nearestFree(taken, placed[p].screen, placed[p].x, placed[p].y) : placed[p])
    }
    // sorts every icon into the cells once (the desktop menu's Arrange by)
    function arrange(key: string): void { place(sorted(paths, key), (p, taken) => firstFree(taken)) }

    onPathsChanged: {
        relayout()
        // what's gone isn't selected; a folder just made is renamed right away
        const sel = {}
        for (const p of paths) if (selection[p]) sel[p] = true
        if (Object.keys(sel).length !== Object.keys(selection).length) selection = sel
        const fresh = folder + "/" + renameNext
        if (renameNext && info[fresh]) {
            renameNext = ""
            select(fresh, "only")
            renaming = fresh
        }
    }

    // spots kept for files about to appear (dropped, pasted, renamed, a new folder), by name:
    // { screen, x, y, until }
    property var expected: ({})
    function expect(name: string, at: var): void {
        expected = Object.assign({}, expected, { [name]: { screen: at.screen, x: at.x, y: at.y, until: Date.now() + 30000 } })
    }
    // n spots from a place on: there (free placement) or the nearest free cells
    function spotsNear(at: var, n: int): var {
        const taken = occupancy(), out = []
        for (const p of paths) if (placed[p]) taken.mark(placed[p].screen, placed[p].x, placed[p].y)
        for (let i = 0; i < n; i++) {
            const s = placement !== "grid" && i === 0 ? at : nearestFree(taken, at.screen, at.x, at.y)
            taken.mark(s.screen, s.x, s.y)
            out.push({ screen: s.screen, x: s.x, y: s.y })
        }
        return out
    }

    // the selected paths (path -> true); the anchor is where a Shift range starts, the cursor where
    // the arrows move from (the last one picked)
    property var selection: ({})
    property string anchor: ""
    property string cursor: ""
    readonly property var selected: paths.filter(p => selection[p])
    // reading order: screen by screen, down each column, then the next
    function order(): var {
        const rank = s => Math.max(0, Quickshell.screens.findIndex(x => x.name === s))
        return paths.filter(p => placed[p]).sort((a, b) =>
            (rank(placed[a].screen) - rank(placed[b].screen)) || (placed[a].x - placed[b].x) || (placed[a].y - placed[b].y))
    }
    // how: only (just this one), add, toggle, range (from the anchor, in reading order)
    function select(path: string, how: string): void {
        let sel = how === "only" ? {} : Object.assign({}, selection)
        if (how === "toggle" && sel[path]) delete sel[path]
        else if (how === "range" && placed[anchor]) {
            const o = order(), a = o.indexOf(anchor), b = o.indexOf(path)
            sel = {}
            for (let i = Math.min(a, b); i <= Math.max(a, b); i++) sel[o[i]] = true
        } else sel[path] = true
        selection = sel
        if (how !== "range" || !placed[anchor]) anchor = path
        cursor = path
    }
    function selectAll(): void {
        const sel = {}
        for (const p of paths) sel[p] = true
        selection = sel
    }
    function clearSelection(): void { selection = ({}) }
    // the icons a rectangle on a screen meets, with base (a selection) kept
    function selectArea(screen: string, r: rect, base: var): void {
        const sel = Object.assign({}, base)
        for (const p of paths) {
            const at = placed[p]
            if (at && at.screen === screen && at.x < r.x + r.width && at.x + cellWidth > r.x
                && at.y < r.y + r.height && at.y + cellHeight > r.y) sel[p] = true
        }
        selection = sel
    }
    // the nearest icon from the cursor in a direction (arrow keys), on to the next screen that way
    // when there's none further on this one (screens compared where they sit in the layout)
    function neighbour(dx: int, dy: int): string {
        const from = placed[cursor] ? cursor : anchor
        const spot = p => {
            const s = Quickshell.screens.find(s => s.name === placed[p].screen)
            return { x: (s?.x ?? 0) + placed[p].x, y: (s?.y ?? 0) + placed[p].y }
        }
        if (!placed[from]) return order()[0] ?? ""
        const a = spot(from)
        let best = from, d = Infinity
        for (const p of paths) {
            if (!placed[p] || p === from) continue
            const b = spot(p)
            const along = (b.x - a.x) * dx + (b.y - a.y) * dy
            const across = Math.abs((b.x - a.x) * dy) + Math.abs((b.y - a.y) * dx)
            if (along > 0 && along + 2 * across < d) {
                d = along + 2 * across
                best = p
            }
        }
        return best
    }
    // typing a name's first letters picks it, like Files; a pause starts over
    property string typed: ""
    Timer {
        id: typing
        interval: 1000
        onTriggered: root.typed = ""
    }
    function typeAhead(text: string): void {
        typed += text.toLowerCase()
        typing.restart()
        const p = order().find(p => label(p).toLowerCase().startsWith(typed))
        if (p) select(p, "only")
    }

    // the desktop's menus and questions (desktop/DesktopMenu.qml): a menu { screen, x, y (in the
    // screen), paths (none: the desktop's own), at (a spot there: new folder, paste) }; a question:
    // "launch" an untrusted launcher, "erase" files for good, "open" many at once
    signal menuAsked(var where)
    signal asked(string what, list<string> paths)
    function tell(title: string, body: string): void {
        Notifications.post({ app: "Desktop", icon: "dialog-warning", summary: title, body, transient: true })
    }
    function nameOf(path: string): string { return info[path]?.display ?? path.slice(path.lastIndexOf("/") + 1) }

    // file jobs (FileOps) by id: { failure (what couldn't be done), spots (by source: where it lands
    // on the desktop), at + renames (a new folder), done (called when all went well), path + andRun (trust) }
    property var jobs: ({})
    function job(id: int, what: var): void {
        if (id > 0) jobs = Object.assign({}, jobs, { [id]: what })
    }
    // it's running (no longer queued: a reload stops it rather than carrying it on)
    function jobStarted(id: int): void {
        const j = jobs[id]
        if (j && !j.started) jobs = Object.assign({}, jobs, { [id]: Object.assign({}, j, { started: true }) })
    }
    Connections {
        target: FileOps
        function onPlaced(id: int, source: string, target: string): void {
            const j = root.jobs[id]
            if (!j) return
            root.jobStarted(id)
            const name = target.slice(target.lastIndexOf("/") + 1)
            if (!root.inFolder(target)) return
            const at = j.spots?.[source] ?? j.at
            if (at) root.expect(name, at)
            if (j.renames) root.renameNext = name
        }
        function onProgress(id: int, done: real, total: real): void {
            root.jobStarted(id)
        }
        function onFinished(id: int, kind: var, ok: bool, failed: list<string>, message: string): void {
            const j = root.jobs[id]
            if (!j) return
            const rest = Object.assign({}, root.jobs)
            delete rest[id]
            root.jobs = rest
            if (!ok) {
                const n = failed.length > 1 ? ` and ${failed.length - 1} more` : ""
                root.tell(j.failure.replace("%1", root.nameOf(failed[0] ?? "")) + n, message || "It may be in use, or you can't change it there")
            }
            if (j.path) dir.refresh(j.path)
            if (j.andRun) Launch.launch(j.path, [], Launch.Confirmed)
            if (ok && j.done) j.done()
        }
    }
    Connections {
        target: Launch
        function onFailed(action: var, subject: string, message: string): void {
            const what = action === Launch.ShowInFiles ? "Couldn't show it in Files"
                       : action === Launch.Run ? `Couldn't start “${subject}”`
                       : `Couldn't open “${root.nameOf(subject)}”`
            root.tell(what, message)
        }
    }

    // folders open in Files, launchers run (an untrusted one asks first), files open in their app
    // more than ten at once asks first (sure: asked already)
    function open(list: list<string>, sure: bool): void {
        if (!sure && list.length > 10) return asked("open", list)
        const files = []
        for (const p of list) {
            const f = info[p]
            if (!f) continue
            if (f.isDir) runApp(Settings.opts.fileManager, [p], "", "Couldn't open the folder")
            else if (isLauncher(p)) launch(p)
            else files.push(p)
        }
        if (files.length) Launch.open(files)
    }
    // a launcher runs only when trusted (else it asks first)
    function launch(path: string): void {
        if (trusted(path)) Launch.launch(path, [], Launch.Checked)
        else asked("launch", [path])
    }
    // trusted: executable and marked trusted (metadata::trusted, as GNOME's desktop), set only here
    // by "Allow Launching"; files from archives or downloads never have the mark. andRun: the user
    // said "Trust and Run", so it runs once even if the mark can't be set
    function trusted(path: string): bool { return isLauncher(path) && info[path]?.trusted === true }
    function trust(path: string, on: bool, andRun: var): void {   // var: andRun may be left out
        job(FileOps.setTrusted(path, on), { failure: "Couldn't change “%1”", path, andRun: andRun === true })
    }
    // with an app, by its desktop entry id
    function openWith(list: list<string>, app: string): void { Launch.openWith(app, list) }
    function appsFor(type: string): var { return Launch.appsFor(type) }
    function showInFiles(list: list<string>): void { Launch.showInFiles(list) }
    // an app chosen in Settings (a desktop entry id: terminal, fileManager) by its own command
    // (field codes dropped), with args, in a folder ("": the shell's)
    function runApp(id: string, args: list<string>, dir: string, failure: string): void {
        const command = Array.from(Apps.command(id))
        if (!command.length) return tell(failure, `No app “${id}” is installed`)
        Launch.run(command.concat(args), dir)
    }
    function terminalHere(): void { runApp(Settings.opts.terminal, [], root.folder, "Couldn't open a terminal") }

    // only what's in the Desktop folder; erase: for good (after asking)
    function trash(list: list<string>): void {
        job(FileOps.trash(list.filter(inFolder), folder), { failure: "Couldn't move “%1” to the Trash" })
    }
    function erase(list: list<string>): void {
        job(FileOps.erase(list.filter(inFolder), folder), { failure: "Couldn't delete “%1”" })
    }

    // the icon being renamed in place, and a new folder's name to rename once it shows
    property string renaming: ""
    property string renameNext: ""
    function rename(path: string, name: string): void {
        renaming = ""
        const f = info[path]
        name = String(name).replace(/[\r\n]+/g, " ").trim()
        // a launcher keeps its file and gets a new name inside (the one it shows)
        const e = entry(path)
        if (f && name && e) {
            if (name !== e.name) job(FileOps.setLauncherName(path, e.nameKey, name), { failure: "Couldn't rename “%1”" })
            return
        }
        if (!f || !name || name === f.name) return
        if (name.includes("/") || name === "." || name === "..") return tell(`Can't rename “${f.name}”`, "A name can't have / in it")
        if (info[folder + "/" + name]) return tell(`Can't rename “${f.name}”`, `There's already a “${name}” on the desktop`)
        selection = { [path]: true }
        anchor = path
        job(FileOps.rename(path, name), { failure: "Couldn't rename “%1”" })
    }
    function newFolder(at: var): void {
        job(FileOps.makeFolder(folder, "New Folder"), { failure: "Couldn't make a folder", at, renames: true })
    }

    // copies or moves files into a folder (to; "" for the desktop) under free names (FileOps: "name
    // (2).ext", like Files); on the desktop they land on spots from at ({ screen, x, y }) on. Moving a
    // file that's already there only moves its icon. done: called once every file got there
    function transfer(list: list<string>, to: string, copy: bool, at: var, done: var): void {
        const dest = to || folder, spots = at && !to ? spotsNear(at, list.length) : []
        const send = [], stay = [], spotOf = {}
        list.forEach((src, i) => {
            if (src === dest || dest.startsWith(src + "/")) return
            if (!copy && src.slice(0, src.lastIndexOf("/")) === dest) {
                if (!to && spots[i] && info[src]) stay.push({ path: src, at: spots[i] })
                return
            }
            send.push(src)
            if (spots[i]) spotOf[src] = spots[i]
        })
        if (stay.length) place(stay.map(s => s.path), p => stay.find(s => s.path === p).at,
                               paths.filter(p => !stay.some(s => s.path === p)))
        if (send.length) job(copy ? FileOps.copy(send, dest) : FileOps.move(send, dest),
                             { failure: "Couldn't copy or move “%1”", spots: spotOf, done, op: copy ? "copy" : "move", items: send, to: dest })
        else if (done) done()
    }
    // a shell reload stops the copy or move running (FileOps removes its part folder; said so) and
    // the queued ones carry on in the new shell (as JSON: JS values don't outlive the old shell)
    onJobsChanged: {
        const moves = Object.values(jobs).filter(j => j.op)
        carried.running = JSON.stringify(moves.filter(j => j.started).map(j => ({ op: j.op, items: j.items })))
        carried.queued = JSON.stringify(moves.filter(j => !j.started).map(j => ({ op: j.op, items: j.items, to: j.to })))
    }
    PersistentProperties {
        id: carried
        reloadableId: "desktopTransfers"
        property string queued: "[]"
        property string running: "[]"
        onReloaded: {
            const stopped = JSON.parse(carried.running || "[]"), next = JSON.parse(carried.queued || "[]")
            for (const s of stopped) {
                console.warn(`Desktop: a shell reload stopped a ${s.op} of ${s.items.join(", ")}`)
                root.tell(`A ${s.op} was stopped`, `${s.items.length} item${s.items.length === 1 ? "" : "s"}: some may not have arrived`)
            }
            for (const n of next) root.transfer(n.items, n.to === root.folder ? "" : n.to, n.op === "copy", null, null)
        }
    }

    // the clipboard, the way Files uses it: "copy" or "cut", then the files' URIs (and a uri-list, and
    // the paths as text)
    function copy(list: list<string>, cut: bool): void {
        if (list.length) FileClipboard.setFiles(list.map(p => info[p]?.uri ?? Paths.toUrl(p)), cut ? FileClipboard.Cut : FileClipboard.Copy)
    }
    // files from the clipboard onto the desktop (at: where, else the first free cells); cut ones move
    // and then leave the clipboard. Read only while the desktop holds the keys (a key or a click)
    function paste(at: var): void {
        const uris = FileClipboard.files(), cut = FileClipboard.mode() === FileClipboard.Cut
        const list = uris.map(pathOf).filter(p => p)
        if (list.length) transfer(list, "", !cut, at ?? null, cut ? () => FileClipboard.clearIf(uris) : null)
    }
    readonly property bool canPaste: FileClipboard.hasFiles

    // our own drags carry dragKey; dragging is what moves, the icon held, where it was held (dx, dy
    // from its cell's top left) and copy (Ctrl was down when it started)
    readonly property string dragKey: "application/x-oblio-desktop"
    property var dragging: null
    function dropPaths(drop: DragEvent): var {
        return drop.urls.map(pathOf).filter(p => p)
    }
    function own(drop: DragEvent): bool { return dragging !== null && drop.formats.includes(dragKey) }
    // a drop on the desktop at x, y on a screen: our icons move there; files come in, copied (Shift
    // in Files: moved)
    function dropped(screen: string, x: real, y: real, drop: DragEvent): void {
        if (own(drop)) return moveIcons(screen, x - dragging.dx, y - dragging.dy)
        transfer(dropPaths(drop), "", drop.proposedAction !== Qt.MoveAction,
                 { screen, x: Math.round(x - cellWidth / 2), y: Math.round(y - iconSize / 2) })
    }
    // the cell the held icon of our drag would land on in a grid (drawn while dragging), or null
    function landing(screen: string, x: real, y: real): var {
        if (!dragging || placement !== "grid" || keepArranged !== "none" || !areas[screen]) return null
        const taken = occupancy()
        for (const p of paths) if (placed[p] && !dragging.paths.includes(p)) taken.mark(placed[p].screen, placed[p].x, placed[p].y)
        return nearestFree(taken, screen, x - dragging.dx, y - dragging.dy)
    }
    // a drop on a folder's icon: into that folder
    function droppedOn(target: string, drop: DragEvent): void {
        if (own(drop)) transfer(dragging.paths.filter(p => p !== target && inFolder(p)), target, dragging.copy)
        else transfer(dropPaths(drop), target, drop.proposedAction !== Qt.MoveAction)
    }
    // the dragged icons (a drop from our own Wayland drag: another screen) to x, y on a screen
    function moveIcons(screen: string, x: real, y: real): void { land(dragging.paths, dragging.held, screen, x, y) }
    // icons moved together: the held one's cell goes to x, y (in a grid, the free cell nearest it);
    // the others keep their places around it, but one that would land on an icon that stays (or
    // one already landed) takes the nearest free room instead; kept arranged, nothing moves
    function land(paths: list<string>, held: string, screen: string, x: real, y: real): void {
        const h = placed[held]
        if (!h || keepArranged !== "none" || !areas[screen]) return
        const moving = paths.filter(p => placed[p])
        const order = [held].concat(root.order().filter(p => p !== held && moving.includes(p)))
        const stays = root.paths.filter(p => !moving.includes(p) && placed[p] && placed[p].screen === screen)
        const landed = stays.map(p => placed[p])
        const crowded = (nx, ny) => landed.some(o => Math.abs(o.x - nx) < cellWidth / 2 && Math.abs(o.y - ny) < cellHeight / 2)
        place(order, (p, taken) => {
            const nx = Math.round(x + placed[p].x - h.x), ny = Math.round(y + placed[p].y - h.y)
            const at = placement === "grid" || (p !== held && crowded(nx, ny)) ? nearestFree(taken, screen, nx, ny, { x: x - h.x, y: y - h.y })
                     : { screen, x: nx, y: ny }
            landed.push(at)
            return at
        }, stays)
    }

    // a move that follows the pointer: the carried icons are only drawn moved (carryX, carryY, the
    // GPU's work) and the files stay put until it ends. Ended on a folder: into it (Ctrl at the
    // start: copied); on a launcher: opened with it; elsewhere: landed (see land). landedInto tells
    // the icons whether they went into something (they fade where they were let go)
    property var carryPaths: ({})
    property real carryX: 0
    property real carryY: 0
    property string carryOver: ""
    // in a grid: the cell the held icon would land on (drawn while carrying)
    property var carryLanding: null
    property var carry: null
    property bool landedInto: false
    function carryStart(screen: string, paths: list<string>, held: string, copy: bool): void {
        carry = { paths, held, screen, copy }
        const c = {}
        for (const p of paths) c[p] = true
        carryPaths = c
    }
    function carryMove(dx: real, dy: real, over: string): void {
        carryX = dx
        carryY = dy
        // a folder takes them; a trusted launcher whose app takes files opens them
        const launches = over && entry(over)?.takesFiles
        carryOver = over && info[over] && (info[over].isDir || launches) && !carryPaths[over] ? over : ""
        const h = placed[carry.held]
        if (placement !== "grid" || keepArranged !== "none" || carryOver || !h) {
            carryLanding = null
            return
        }
        const taken = occupancy()
        for (const p of paths) if (placed[p] && !carryPaths[p]) taken.mark(placed[p].screen, placed[p].x, placed[p].y)
        carryLanding = nearestFree(taken, carry.screen, h.x + dx, h.y + dy)
    }
    // let go where it's been carried to
    function carryEnd(): void {
        // (what it's over may be gone by now: then it lands)
        const c = carry, over = carryOver, dx = carryX, dy = carryY, h = c ? placed[c.held] : null
        const into = over !== "" && info[over]?.isDir === true
        const runs = over !== "" && !into && entry(over)?.takesFiles === true
        landedInto = into
        carryStop()
        if (!c) return
        if (into) transfer(c.paths.filter(inFolder), over, c.copy)
        else if (runs) Launch.launch(over, c.paths, Launch.Checked)
        else if (h) land(c.paths, c.held, c.screen, Math.round(h.x + dx), Math.round(h.y + dy))
    }
    // handed over to a real drag (it left the desktop): they go back where they were
    function carryCancel(): void {
        landedInto = false
        carryStop()
    }
    function carryStop(): void {
        carry = null
        carryOver = ""
        carryLanding = null
        carryPaths = ({})
        carryX = 0
        carryY = 0
    }
    // the icon whose cell holds a point on a screen ("" for none)
    function iconAt(screen: string, x: real, y: real): string {
        for (const p of onScreen[screen] ?? []) {
            const a = placed[p]
            if (a && x >= a.x && x < a.x + cellWidth && y >= a.y && y < a.y + cellHeight) return p
        }
        return ""
    }
    readonly property string placement: option("placement")
    readonly property string keepArranged: option("arrange")
    // what it was before a change (a plain value: a binding would already have the new one)
    property string lastArranged: "none"
    // to a grid: every icon onto a cell; no longer kept arranged: they stay where they were
    onPlacementChanged: if (placement === "grid") keepPlaces(true)
    onKeepArrangedChanged: {
        if (keepArranged === "none" && lastArranged !== "none") keepPlaces(false)
        lastArranged = keepArranged
        relayout()
    }
    // a different cell size: grid icons onto the new cells, once width and height have both changed
    onPitchXChanged: Qt.callLater(resized)
    onPitchYChanged: Qt.callLater(resized)
    function resized(): void { placement === "grid" && keepArranged === "none" ? keepPlaces(true) : relayout() }

    // the shown folder's saved spots, by screen name, then file name: [x, y]; every folder's are kept
    // (by its path). Kept as plain JSON: a JsonAdapter property holding this map ignored a second
    // change made right after the first
    property var positions: ({})
    property var folders: ({})
    // spots saved before they were kept per folder: they become the first folder's
    property var unfiled: null
    property bool loaded: false
    // a desktop.json that can't be read is copied to desktop.json.bak and not written over until the
    // user places something (byUser)
    property bool held: false
    function usePositions(): void {
        if (unfiled && folder && !folders[folder]) {
            folders = Object.assign({}, folders, { [folder]: unfiled })
            unfiled = null
        }
        positions = folders[folder] ?? {}
    }
    function save(pos: var, byUser: bool): void {
        positions = pos
        if (!folder) return
        folders = Object.assign({}, folders, { [folder]: pos })
        if (held && !byUser) return
        held = false
        store.setText(JSON.stringify({ folders }, null, 2))
    }
    FileView {
        id: store
        path: Quickshell.statePath("desktop.json")
        onLoaded: {
            try {
                const j = JSON.parse(text())
                root.folders = j.folders ?? {}
                root.unfiled = j.positions ?? null
            } catch (e) {
                root.held = true
                console.warn(`Desktop: ${path} can't be read (${e}); kept as ${path}.bak, icons keep their spots only once one is moved`)
                Quickshell.execDetached(["cp", "-f", "--", path, path + ".bak"])
            }
            root.loaded = true
            root.usePositions()
            root.relayout()
        }
        onLoadFailed: {
            root.loaded = true
            root.relayout()
        }
    }

    IpcHandler {
        target: "desktop"
        // qs -p ~/.config/oblio-shell ipc call desktop arrange name
        function arrange(key: string): void { root.arrange(key) }
    }

    // what to draw for a file: its picture ("" for none), else its icon
    // (with its modification time: a file changed under the same name shows its new picture)
    function picture(path: string): string {
        const i = info[path], v = "?v=" + (i?.modified ?? 0)
        // (a file that's gone has nothing to show: its icon is on its way out)
        if (!i) return ""
        if (i.thumb) return Paths.toUrl(i.thumb) + v
        if (Paths.isImage(path, i?.type ?? "")) return Paths.toUrl(path) + v
        return ""
    }
    function icon(path: string): string {
        const i = info[path] ?? leaving[path]?.info
        return Apps.themed(i?.icons, i?.isDir ? "folder" : "text-x-generic")
    }
    function isLauncher(path: string): bool { return path.endsWith(".desktop") }
    // a trusted launcher shows its own name ({ name, nameKey, icon, takesFiles, link }, or null)
    function entry(path: string): var {
        const i = info[path] ?? leaving[path]?.info
        return i?.trusted ? i.launcher ?? null : null
    }
    function label(path: string): string {
        const i = info[path] ?? leaving[path]?.info
        return entry(path)?.name || i?.display || ""
    }
}
