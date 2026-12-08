// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop's files: the Desktop folder (XDG, services/Paths.qml), all from GIO, the same as Files
// sees them: gio monitor reports every change in the folder (a file's contents too), then one gio
// info reads every file: name, hidden, modified, icon names, kind and the thumbnail Files made, if
// any. Pictures without one are drawn themselves; videos get one made here (ffmpegthumbnailer,
// into the shell's cache: GLib takes the ones it writes for the shared cache as invalid).
// Launchers (.desktop) show their own name and icon. Drawn by desktop/DesktopWindow.qml, one per
// screen.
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

Singleton {
    id: root

    // var properties: maps by path, screen or name, plain objects, or JS arrays of paths (ScriptModel takes
    // no typed list)
    readonly property string home: Quickshell.env("HOME")
    // a Desktop folder that is home itself means there is none
    property string folder: ""
    readonly property bool enabled: option("enabled")
    onFolderChanged: restart()
    onEnabledChanged: restart()
    // the folder is watched only while there are icons to show; work still running for the one
    // before (an older generation) is ignored when it ends
    property int generation: 0
    function restart(): void {
        generation++
        look.stop()
        rewatch.stop()
        leave.stop()
        monitor.running = false
        parentMonitor.running = false
        reader.again = false
        thumbnailer.again = false
        thumbnailer.running = false
        info = ({})
        leaving = ({})
        made = ({})
        making = ({})
        listed = false
        usePositions()
        if (folder && enabled) watch()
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

    // by path: name, display (the name as shown), uri, isDir, hidden, exec (can be run), trusted, size, modified (seconds), icons (theme
    // names, most specific first), type (content type), thumb (a valid thumbnail file)
    property var info: ({})
    // the paths shown, folders first, then by name
    readonly property var paths: {
        const showHidden = option("hidden")
        return sorted(Object.keys(info).filter(p => showHidden || !info[p].hidden), "name")
    }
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
    property var leaving: ({})
    property var quiet: ({})
    function isQuiet(path: string): bool { return (quiet[path] ?? 0) > Date.now() }
    Timer {
        id: leave
        interval: Theme.ms(300)
        onTriggered: {
            root.leaving = ({})
            root.relayout()
        }
    }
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
        const kept = {}
        for (const p in launchers) if (info[p] || leaving[p]) kept[p] = launchers[p]
        if (Object.keys(kept).length !== Object.keys(launchers).length) launchers = kept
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
    // "launch" an untrusted launcher, "erase" files for good
    signal menuAsked(var where)
    signal asked(string what, list<string> paths)
    function tell(title: string, body: string): void {
        Notifications.post({ app: "Desktop", icon: "dialog-warning", summary: title, body, transient: true })
    }
    // runs a file action; when it fails, says so (title: what couldn't be done)
    function act(title: string, cmd: list<string>): void {
        const p = job.createObject(root, { failure: title, command: ["sh", "-c", '"$@" >/dev/null 2>&1; exit $?', "sh"].concat(cmd) })
        p.running = true
    }
    // one file action. sh doesn't exec the command (the exit after it), so a shell reload kills only
    // the sh: the action itself still finishes, only its failure notice is lost
    Component {
        id: job
        Process {
            id: proc
            property string failure
            onExited: code => {
                if (code !== 0) root.tell(proc.failure, "It may be in use, or you can't change it there")
                proc.destroy()
            }
        }
    }

    // folders open in Files, launchers run (an untrusted one asks first), files open in their app
    // more than ten at once asks first (sure: asked already)
    function open(list: list<string>, sure: bool): void {
        if (!sure && list.length > 10) return asked("open", list)
        for (const p of list) {
            const f = info[p]
            if (!f) continue
            if (f.isDir) runApp(Settings.opts.fileManager, [p], "", "Couldn't open the folder")
            else if (isLauncher(p)) launch(p)
            else Quickshell.execDetached(["gio", "open", p])
        }
    }
    // a launcher runs only when trusted (else it asks first)
    function launch(path: string): void {
        if (trusted(path)) run(path)
        else asked("launch", [path])
    }
    function run(path: string): void { Quickshell.execDetached(["gio", "launch", path]) }
    // trusted: executable and marked trusted (metadata::trusted, as GNOME's desktop), set only here
    // by "Allow Launching"; files from archives or downloads never have the mark. andRun: the user
    // said "Trust and Run", so it runs once even if the mark can't be set
    function trusted(path: string): bool { return isLauncher(path) && info[path]?.trusted === true }
    function trust(path: string, on: bool, andRun: bool): void {
        if (truster.running) return
        truster.path = path
        truster.andRun = andRun === true
        truster.command = on ? ["sh", "-c", 'chmod +x -- "$1" && gio set -- "$1" metadata::trusted true', "sh", path]
                             : ["gio", "set", "--", path, "metadata::trusted", "false"]
        truster.running = true
    }
    Process {
        id: truster
        property string path: ""
        property bool andRun: false
        onExited: code => {
            if (code !== 0) root.tell(`Couldn't change “${root.label(path)}”`, "It may be in use, or you can't change it there")
            if (andRun) root.run(path)
            // the mark isn't seen by the folder's watch
            look.restart()
        }
    }
    // with an app, by its desktop entry id (from gio mime)
    function openWith(list: list<string>, app: string): void {
        Quickshell.execDetached(["sh", "-c", 'app=$1; shift; IFS=:; for d in "${XDG_DATA_HOME:-$HOME/.local/share}" ${XDG_DATA_DIRS:-/usr/local/share:/usr/share}; do [ -f "$d/applications/$app" ] && exec gio launch "$d/applications/$app" "$@"; done', "sh", app].concat(list))
    }
    function showInFiles(list: list<string>): void {
        Quickshell.execDetached(["gdbus", "call", "--session", "--dest", "org.freedesktop.FileManager1",
            "--object-path", "/org/freedesktop/FileManager1", "--method", "org.freedesktop.FileManager1.ShowItems",
            "[" + list.map(p => JSON.stringify(info[p]?.uri ?? "file://" + p)).join(", ") + "]", ""])
    }
    // an app chosen in Settings (a desktop entry id: terminal, fileManager) by its own command
    // (field codes dropped), with args, in a folder ("": the shell's)
    function runApp(id: string, args: list<string>, dir: string, failure: string): void {
        const command = Array.from(Apps.command(id))
        if (!command.length) return tell(failure, `No app “${id}” is installed`)
        Quickshell.execDetached(dir ? { command: command.concat(args), workingDirectory: dir } : command.concat(args))
    }
    function terminalHere(): void { runApp(Settings.opts.terminal, [], root.folder, "Couldn't open a terminal") }

    // only what's in the Desktop folder; erase: for good (after asking)
    function trash(list: list<string>): void {
        const l = list.filter(inFolder)
        if (l.length) act("Couldn't move to the Trash", ["gio", "trash", "--"].concat(l))
    }
    function erase(list: list<string>): void {
        const l = list.filter(inFolder)
        if (l.length) act("Couldn't delete everything", ["rm", "-rf", "--"].concat(l))
    }

    // a name no file on the desktop has: "name (2).ext", like Files
    function freeName(name: string, isDir: bool, taken: var): string {
        if (!taken.has(name)) return name
        const dot = isDir ? -1 : name.lastIndexOf(".")
        const base = dot > 0 ? name.slice(0, dot) : name, ext = dot > 0 ? name.slice(dot) : ""
        for (let i = 2; ; i++) if (!taken.has(`${base} (${i})${ext}`)) return `${base} (${i})${ext}`
    }
    function names(): var { return new Set(Object.values(info).map(f => f.name)) }

    // the icon being renamed in place, and a new folder's name to rename once it shows
    property string renaming: ""
    property string renameNext: ""
    function rename(path: string, name: string): void {
        renaming = ""
        const f = info[path]
        name = String(name).replace(/[\r\n]+/g, " ").trim()
        // a launcher keeps its file and gets a new name inside (the one it shows)
        if (f && name && trusted(path) && launchers[path]) {
            if (name !== launchers[path].name) setName(path, launchers[path].nameKey, name)
            return
        }
        if (!f || !name || name === f.name) return
        if (name.includes("/") || name === "." || name === "..") return tell(`Can't rename “${f.name}”`, "A name can't have / in it")
        if (names().has(name)) return tell(`Can't rename “${f.name}”`, `There's already a “${name}” on the desktop`)
        if (placed[path]) expect(name, placed[path])
        const until = Date.now() + 10000
        quiet = Object.assign({}, quiet, { [path]: until, [folder + "/" + name]: until })
        selection = { [folder + "/" + name]: true }
        anchor = folder + "/" + name
        act(`Couldn't rename “${f.name}”`, ["gio", "rename", "--", path, name])
    }
    function newFolder(at: var): void {
        const name = freeName("New Folder", true, names())
        if (at) expect(name, at)
        renameNext = name
        act("Couldn't make a folder", ["mkdir", "--", folder + "/" + name])
    }

    // copies or moves files into a folder (to; "" for the desktop) under free names; on the desktop
    // they land on spots from at ({ screen, x, y }) on. Moving a file that's already there only
    // moves its icon. done: called once every file got there
    function transfer(list: list<string>, to: string, copy: bool, at: var, done: var): void {
        const dest = to || folder, taken = names(), spots = at ? spotsNear(at, list.length) : []
        const args = [], stay = []
        list.forEach((src, i) => {
            if (src === dest || dest.startsWith(src + "/")) return
            if (!copy && src.slice(0, src.lastIndexOf("/")) === dest) {
                if (!to && spots[i] && info[src]) stay.push({ path: src, at: spots[i] })
                return
            }
            let name = ""
            if (!to) {
                name = freeName(src.split("/").pop(), info[src]?.isDir ?? false, taken)
                taken.add(name)
                if (spots[i]) expect(name, spots[i])
            }
            args.push(src, dest, name)
        })
        if (stay.length) place(stay.map(s => s.path), p => stay.find(s => s.path === p).at,
                               paths.filter(p => !stay.some(s => s.path === p)))
        if (args.length) {
            jobs = jobs.concat([{ args: [copy ? "copy" : "move"].concat(args), done }])
            if (!mover.running) mover.next()
        } else if (done) done()
    }
    property var jobs: []
    // a shell reload stops the running one (said so, its hidden part folder goes) and the queued
    // ones carry on in the new shell
    // (as JSON: JS values don't outlive the old shell)
    onJobsChanged: carried.queued = JSON.stringify(jobs.map(j => j.args))
    PersistentProperties {
        id: carried
        reloadableId: "desktopTransfers"
        property string queued: "[]"
        property string running: ""
        onReloaded: {
            const stopped = running ? JSON.parse(running) : null, next = JSON.parse(queued)
            running = ""
            if (stopped) {
                const srcs = stopped.filter((a, i) => i % 3 === 1)
                console.warn(`Desktop: a shell reload stopped a ${stopped[0]} of ${srcs.join(", ")}`)
                root.tell(`A ${stopped[0]} was stopped`, `${srcs.length} item${srcs.length === 1 ? "" : "s"}: some may not have arrived`)
                Quickshell.execDetached(["sh", "-c", 'sleep 1; for d; do rm -rf -- "$d"/.oblio-part-*; done', "sh"].concat([...new Set(stopped.filter((a, i) => i % 3 === 2))]))
            }
            if (next.length) {
                root.jobs = next.map(args => ({ args }))
                mover.next()
            }
        }
    }
    Process {
        id: mover
        // each SRC DIR NAME: NAME (or the source's) made free in DIR the way Files does; prints what
        // failed (and then exits 1). A copy (or a move to another disk) goes to a hidden folder in DIR
        // first and is renamed into place, so a stopped one never leaves half a file under its name;
        // everything ends with the shell
        property var job: null
        function next(): void {
            if (!root.jobs.length) return
            mover.job = root.jobs[0]
            carried.running = JSON.stringify(mover.job.args)
            mover.command = ["setpriv", "--pdeathsig", "TERM", "--", "sh", "-c", `op=$1 f=0 part= c=; shift
tied() { setpriv --pdeathsig TERM -- "$@"; }
trap '[ -n "$c" ] && kill "$c" 2>/dev/null && wait "$c"; [ -n "$part" ] && rm -rf -- "$part"; exit 143' TERM
while [ $# -ge 3 ]; do
    src=$1 dir=$2 name=\${3:-\${1##*/}}; shift 3
    base=$name ext=
    [ -d "$src" ] || case $name in ?*.*) base=\${name%.*}; ext=.\${name##*.} ;; esac
    t=$dir/$name i=2
    while [ -e "$t" ] || [ -L "$t" ]; do t="$dir/$base ($i)$ext"; i=$((i+1)); done
    if [ "$op" = move ] && [ "$(stat -c %d -- "$src" 2>/dev/null)" = "$(stat -c %d -- "$dir")" ]; then
        mv -T -- "$src" "$t" 2>/dev/null || { echo "\${src##*/}"; f=1; }
    elif part=$(mktemp -d -p "$dir" .oblio-part-XXXXXX); then
        tied cp -a -- "$src" "$part/x" 2>/dev/null & c=$!
        wait "$c" && c= && mv -T -- "$part/x" "$t" && { [ "$op" = copy ] || rm -rf -- "$src"; } || { echo "\${src##*/}"; f=1; }
        rm -rf -- "$part"; part= c=
    else echo "\${src##*/}"; f=1; fi
done
exit $f`, "sh"].concat(mover.job.args)
            root.jobs = root.jobs.slice(1)
            mover.running = true
        }
        stdout: SplitParser { onRead: name => root.tell(`Couldn't copy or move “${name}”`, "It may be in use, or you can't write there") }
        onExited: code => {
            const done = mover.job?.done
            mover.job = null
            carried.running = ""
            if (done && code === 0) done()
            mover.next()
        }
    }

    // the clipboard, the way Files uses it: "copy" or "cut", then the files' URIs
    function copy(list: list<string>, cut: bool): void {
        if (!list.length) return
        const text = (cut ? "cut" : "copy") + "\n" + list.map(p => info[p]?.uri ?? "file://" + p).join("\n")
        Quickshell.execDetached(["sh", "-c", 'printf %s "$1" | wl-copy -t x-special/gnome-copied-files', "sh", text])
    }
    // files from the clipboard onto the desktop (at: where, else the first free cells); cut ones move
    function paste(at: var): void {
        if (clip.running) return
        clip.at = at ?? null
        clip.generation = generation
        clip.running = true
    }
    Process {
        id: clip
        property var at: null
        property int generation: -1
        command: ["setpriv", "--pdeathsig", "TERM", "--", "sh", "-c", "setpriv --pdeathsig TERM -- wl-paste -n -t x-special/gnome-copied-files 2>/dev/null || { echo copy; exec setpriv --pdeathsig TERM -- wl-paste -n -t text/uri-list 2>/dev/null; }"]
        stdout: StdioCollector {
            onStreamFinished: {
                if (clip.generation !== root.generation) return
                const lines = text.split(/\r?\n/).filter(l => l)
                const op = lines.shift()
                const list = lines.map(root.pathOf).filter(p => p)
                if (!list.length) return
                // cut ones leave the clipboard once they've moved
                root.transfer(list, "", op !== "cut", clip.at, op === "cut" ? () => Quickshell.execDetached(["wl-copy", "--clear"]) : null)
            }
        }
    }
    // whether there are files to paste (asked when the desktop's menu opens)
    property bool canPaste: false
    function checkPaste(): void {
        pasteCheck.generation = generation
        pasteCheck.running = true
    }
    Process {
        id: pasteCheck
        property int generation: -1
        command: ["setpriv", "--pdeathsig", "TERM", "--", "wl-paste", "--list-types"]
        stdout: StdioCollector {
            onStreamFinished: if (pasteCheck.generation === root.generation) root.canPaste = /^(x-special\/gnome-copied-files|text\/uri-list)$/m.test(text)
        }
    }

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
        const launches = over && trusted(over) && launchers[over]?.takesFiles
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
        const runs = over !== "" && !into && trusted(over) && launchers[over]?.takesFiles === true
        landedInto = into
        carryStop()
        if (!c) return
        if (into) transfer(c.paths.filter(inFolder), over, c.copy)
        else if (runs) Quickshell.execDetached(["gio", "launch", over].concat(c.paths))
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

    // thumbnails made here, by path
    property var made: ({})

    // what to draw for a file: its picture ("" for none), else its icon
    // (with its modification time: a file changed under the same name shows its new picture)
    function picture(path: string): string {
        const i = info[path], v = "?v=" + (i?.modified ?? 0)
        if (i?.thumb) return Paths.toUrl(i.thumb) + v
        if (Paths.isImage(path, i?.type ?? "")) return Paths.toUrl(path) + v
        return made[path] ? Paths.toUrl(made[path]) : ""
    }
    function icon(path: string): string {
        const i = info[path] ?? leaving[path]?.info
        return Apps.themed(i?.icons, i?.isDir ? "folder" : "text-x-generic")
    }
    function isLauncher(path: string): bool { return path.endsWith(".desktop") }
    // launchers' own names and icons (by path; their icons read them), and what to call any file
    property var launchers: ({})
    function setLauncher(path: string, entry: var): void { launchers = Object.assign({}, launchers, { [path]: entry }) }
    function label(path: string): string {
        const i = info[path] ?? leaving[path]?.info
        return (i?.trusted && launchers[path]?.name) || i?.display || ""
    }
    // the languages launchers are read in, most specific first ("ro_RO.UTF-8": ro_RO, ro)
    readonly property list<string> languages: {
        const l = (Quickshell.env("LC_ALL") || Quickshell.env("LC_MESSAGES") || Quickshell.env("LANG") || "").split(/[.@]/)[0]
        return l && l !== "C" && l !== "POSIX" ? [l, l.split("_")[0]] : []
    }
    // a launcher's [Desktop Entry] name (in the user's language when it has one), the key it came
    // from, its icon, and whether its command takes files (%f %F %u %U: without one GLib adds them
    // anyway and most apps refuse them)
    function launcher(text: string): var {
        let group = "", icon = "", exec = ""
        const names = {}
        for (const line of String(text).split("\n")) {
            const l = line.trim(), m = l.match(/^Name(\[([^\]]+)\])?=(.*)$/)
            if (l.startsWith("[")) group = l
            else if (group !== "[Desktop Entry]") continue
            else if (m && names[m[2] ?? ""] === undefined) names[m[2] ?? ""] = m[3]
            else if (l.startsWith("Icon=") && !icon) icon = l.slice(5)
            else if (l.startsWith("Exec=") && !exec) exec = l.slice(5)
        }
        const lang = languages.find(k => names[k] !== undefined)
        return { name: names[lang ?? ""] ?? "", nameKey: lang ? `Name[${lang}]` : "Name", icon, takesFiles: /%[fFuU]/.test(exec) }
    }
    // a launcher's name, written to a file beside it that then replaces it (its file keeps its name
    // and mode; never half written)
    function setName(path: string, key: string, name: string): void {
        act(`Couldn't rename “${label(path)}”`, ["sh", "-c", `t=$(mktemp -p "\${1%/*}" .oblio-XXXXXX) || exit 1; K="$2" V="$3" awk '/^\\[/ { g = $0 == "[Desktop Entry]" } g && !done && index($0, ENVIRON["K"] "=") == 1 { print ENVIRON["K"] "=" ENVIRON["V"]; done = 1; next } { print }' "$1" > "$t" && chmod --reference="$1" -- "$t" && mv -f -- "$t" "$1"; s=$?; rm -f -- "$t"; exit $s`, "sh", path, key, name])
    }

    // any change in the folder: read it again, once things settle. Its parent too: a watch on a
    // folder that doesn't exist yet, or was deleted and made again, never reports anything, so the
    // folder showing up there starts a new one. Both end with the shell (it leaves them running
    // otherwise)
    function watch(): void {
        monitor.command = ["setpriv", "--pdeathsig", "TERM", "--", "gio", "monitor", "-d", folder]
        monitor.running = true
        parentMonitor.command = ["setpriv", "--pdeathsig", "TERM", "--", "gio", "monitor", "-d", folder.slice(0, folder.lastIndexOf("/")) || "/"]
        parentMonitor.running = true
    }
    Process {
        id: monitor
        stdout: SplitParser { onRead: look.restart() }
        onStarted: look.restart()
    }
    Process {
        id: parentMonitor
        stdout: SplitParser {
            onRead: line => {
                if (line.includes(" " + root.folder + ": ") || line.endsWith(" " + root.folder)) rewatch.restart()
            }
        }
    }
    Timer {
        id: rewatch
        interval: 200
        onTriggered: {
            monitor.running = false
            Qt.callLater(() => { if (root.folder && root.enabled) monitor.running = true })
        }
    }
    Timer {
        id: look
        interval: 100
        onTriggered: {
            if (!root.folder || !root.enabled) return
            if (reader.running) reader.again = true
            else reader.read()
        }
    }
    Process {
        id: reader
        property bool again: false
        property int generation: -1
        function read(): void {
            reader.generation = root.generation
            reader.running = true
        }
        onExited: if (reader.again) {
            reader.again = false
            if (root.folder && root.enabled) reader.read()
        }
        // ends with "#listed N STATUS" (N names, gio's status): only a whole listing lets spots of gone files go
        command: ["setpriv", "--pdeathsig", "TERM", "--", "bash", "-c", 'shopt -s nullglob dotglob; cd -- "$1" || exit 3; a=$2; set -- *; s=0; [ $# -eq 0 ] || printf "%s\\0" "$@" | setpriv --pdeathsig TERM -- xargs -0 gio info -a "$a" -- 2>/dev/null || s=$?; echo "#listed $# $s"', "bash", root.folder,
                  "standard::display-name,standard::is-hidden,standard::size,access::can-execute,standard::icon,standard::content-type,time::modified,thumbnail::path,thumbnail::is-valid,metadata::trusted"]
        stdout: StdioCollector {
            onStreamFinished: {
                if (reader.generation !== root.generation) return
                // a file's path and name come from its URI: gio prints names with \x escapes and puts
                // a ↵ for a newline in its "local path"
                const found = {}
                let cur = null, uris = 0, end = null
                for (const line of text.split("\n")) {
                    if (line.startsWith("#listed ")) end = line.split(" ")
                    else if (line.startsWith("uri: ")) {
                        uris++
                        const path = root.pathOf(line.slice(5))
                        if (!root.inFolder(path)) {
                            cur = null
                            continue
                        }
                        const name = path.slice(path.lastIndexOf("/") + 1)
                        found[path] = cur = { uri: line.slice(5), name, display: name, hidden: false, exec: false, size: 0, modified: 0, icons: [], type: "", thumb: "" }
                    }
                    else if (!cur) continue
                    else if (line.startsWith("  standard::display-name: ")) cur.display = line.slice(26)
                    else if (line === "  standard::is-hidden: TRUE") cur.hidden = true
                    else if (line === "  access::can-execute: TRUE") cur.exec = true
                    else if (line.startsWith("  standard::icon: ")) cur.icons = line.slice(18).split(", ")
                    else if (line.startsWith("  standard::content-type: ")) cur.type = line.slice(26)
                    else if (line.startsWith("  time::modified: ")) cur.modified = Number(line.slice(18))
                    else if (line.startsWith("  standard::size: ")) cur.size = Number(line.slice(18))
                    else if (line.startsWith("  thumbnail::path: ")) cur.thumbPath = line.slice(19)
                    else if (line === "  thumbnail::is-valid: TRUE") cur.valid = true
                    else if (line === "  metadata::trusted: true") cur.marked = true
                }
                for (const p in found) {
                    const f = found[p]
                    f.isDir = f.type === "inode/directory"
                    f.trusted = f.exec && f.marked === true
                    delete f.marked
                    if (f.valid) f.thumb = f.thumbPath
                    delete f.thumbPath
                    delete f.valid
                }
                // what went fades where it was (a rename doesn't)
                const went = Object.keys(root.info).filter(p => !found[p])
                const gone = went.filter(p => root.placed[p] && !root.isQuiet(p))
                // a renamed file's old name has left: no longer quiet
                if (went.some(p => root.quiet[p] !== undefined)) {
                    const q = Object.assign({}, root.quiet)
                    for (const p of went) delete q[p]
                    root.quiet = q
                }
                if (gone.length && root.started) {
                    const l = Object.assign({}, root.leaving)
                    // (with what it showed: its file, thumbnail and launcher are gone by now)
                    for (const p of gone) l[p] = { info: root.info[p], at: root.placed[p], picture: root.picture(p) }
                    root.leaving = l
                    leave.restart()
                }
                root.listed = end !== null && end[2] === "0" && Number(end[1]) === uris
                root.info = found
                root.makeThumbnails()
            }
        }
    }

    // videos with no thumbnail: one made each, named by the file's URI and modification time, so a
    // changed file gets a new one; ones no file needs any more go
    readonly property string thumbDir: Quickshell.cachePath("thumbnails")
    property var making: ({})
    function makeThumbnails(): void {
        const args = [], making = {}
        for (const path in info) {
            const f = info[path]
            if (f.thumb || !f.type.startsWith("video/")) continue
            const out = `${thumbDir}/${Qt.md5(f.uri)}-${f.modified}.png`
            args.push(path, out)
            making[out] = path
        }
        root.making = making
        const made = {}
        for (const p in root.made) if (making[root.made[p]] === p) made[p] = root.made[p]
        root.made = made
        if (thumbnailer.running) thumbnailer.again = true
        else thumbnailer.start(args)
    }
    Process {
        id: thumbnailer
        property bool again: false
        property int generation: -1
        function start(a: list<string>): void {
            thumbnailer.generation = root.generation
            thumbnailer.command = ["setpriv", "--pdeathsig", "TERM", "--", "sh", "-c", `dir=$1; shift; mkdir -p "$dir"; keep=
while [ $# -gt 1 ]; do
    [ -s "$2" ] || { setpriv --pdeathsig TERM -- ffmpegthumbnailer -i "$1" -o "$2.part" -s 256 -c png >/dev/null 2>&1 && mv -f "$2.part" "$2"; } || rm -f "$2.part"
    [ -s "$2" ] && echo "$2"
    keep="$keep \${2##*/}"; shift 2
done
for f in "$dir"/*.png "$dir"/*.part; do case " $keep " in *" \${f##*/} "*) ;; *) rm -f "$f" ;; esac; done`, "sh", root.thumbDir].concat(a)
            thumbnailer.running = true
        }
        stdout: SplitParser {
            onRead: out => {
                if (thumbnailer.generation !== root.generation) return
                const path = root.making[out]
                if (path) root.made = Object.assign({}, root.made, { [path]: out })
            }
        }
        onExited: if (thumbnailer.again) {
            thumbnailer.again = false
            root.makeThumbnails()
        }
    }

    // the folder, again whenever the user's folders change
    property bool listed: false
    FileView {
        path: (Quickshell.env("XDG_CONFIG_HOME") || root.home + "/.config") + "/user-dirs.dirs"
        watchChanges: true
        onFileChanged: root.folder = Paths.desktop()
    }
    // after start, as the process it replaced did: restart() needs everything else in place
    Component.onCompleted: Qt.callLater(() => root.folder = Paths.desktop())
}
