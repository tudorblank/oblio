// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop and lock screen pictures. Settings > Wallpaper edits a draft (services/Draft.qml)
// that takes effect only when applied; the login screen gets its copy through scripts/apply-theme.
// pictures: the folder's pictures, listed (and watched) only while a page holds them (hold/release),
// null otherwise; pictureCount stays at the last full listing's while they're let go.
pragma Singleton
pragma ComponentBehavior: Bound

import QtQuick
import Qt.labs.folderlistmodel
import Quickshell

Singleton {
    id: root

    readonly property string folder: Settings.opts.wallpaperFolder || Paths.pictures + "/Wallpapers"

    // what the screens show now
    readonly property string desktop: Settings.opts.wallpaper
    readonly property string lock: Settings.opts.lockWallpaper === "same" ? desktop : Settings.opts.wallpaperLock

    // choices made in Settings, not applied yet; same: the lock screen shows the desktop's
    Draft {
        id: draft
        applied: ({ desktop: Settings.opts.wallpaper, lock: Settings.opts.wallpaperLock, same: Settings.opts.lockWallpaper === "same" })
    }
    // var: maps { desktop, lock, same }
    readonly property var applied: draft.applied
    readonly property var edited: draft.edited
    readonly property bool dirty: draft.dirty
    function edit(changes: var): void { draft.edit(changes) }
    function discard(): void { draft.discard() }
    function applyEdits(): void {
        const e = draft.edited
        Settings.set("wallpaper", e.desktop)
        Settings.set("wallpaperLock", e.lock)
        Settings.set("lockWallpaper", e.same ? "same" : "own")
        draft.discard()
    }
    // what a slot ("desktop" or "lock") shows now, and whether its edited picture differs from that
    function appliedFor(target: string): string { return target === "lock" && root.applied.same ? root.applied.desktop : root.applied[target] }
    function pendingFor(target: string, path: string): bool { return path !== appliedFor(target) }
    // a picture the draft uses (desktop, or the lock screen's own)
    function used(path: string): bool { return path === root.edited.desktop || path === (root.edited.same ? "" : root.edited.lock) }

    Demand { id: browsing }
    function hold(who: QtObject): void { browsing.hold(who) }
    function release(who: QtObject): void { browsing.release(who) }
    function need(who: QtObject, on: bool): void { browsing.need(who, on) }
    readonly property FolderListModel pictures: listing.item as FolderListModel
    property int pictureCount: 0
    LazyLoader {
        id: listing
        active: browsing.active
        FolderListModel {
            id: model
            folder: Paths.toUrl(root.folder)
            nameFilters: Paths.imageExtensions.map(e => "*." + e)
            caseSensitive: false
            showDirs: false
            showHidden: false
            onCountChanged: if (model.status === FolderListModel.Ready) root.pictureCount = model.count
            onStatusChanged: if (model.status === FolderListModel.Ready) root.pictureCount = model.count
        }
    }

    // a file picker for "desktop", "lock" or "folder" (services/Picker.qml)
    function pick(target: string): void {
        if (target === "folder")
            Picker.folder("Wallpaper folder", folder, p => Settings.set("wallpaperFolder", p))
        else
            Picker.file(target === "lock" ? "Lock screen wallpaper" : "Desktop wallpaper",
                        ["Pictures (" + Paths.imageExtensions.map(e => "*." + e).join(" ") + ")"], folder,
                        p => root.edit({ [target]: p }))
    }
}
