// SPDX-License-Identifier: GPL-3.0-or-later
// The one file and folder picker (GTK's chooser, through Qt): a normal window, so the settings
// panel steps aside while `picking`. One at a time: a new request while one is open is ignored.
// The answer goes to the request's callback as a path; cancelling calls nothing.
pragma Singleton

import QtQuick
import QtQuick.Dialogs
import Quickshell

Singleton {
    id: root

    readonly property bool picking: root.kind !== ""
    property string kind: ""          // "file" | "folder" while one is open
    property var done: null           // var: the request's callback, path => ...

    // filters: Qt name filters ("Pictures (*.png *.jpg)"); folder: where it starts (a path)
    function file(title: string, filters: list<string>, folder: string, done: var): void {
        if (root.picking) return
        root.kind = "file"
        root.done = done
        fileDialog.title = title
        fileDialog.nameFilters = filters
        fileDialog.currentFolder = Paths.toUrl(folder)
        fileDialog.open()
    }
    function folder(title: string, folder: string, done: var): void {
        if (root.picking) return
        root.kind = "folder"
        root.done = done
        folderDialog.title = title
        folderDialog.currentFolder = Paths.toUrl(folder)
        folderDialog.open()
    }
    function finish(url: string): void {
        const done = root.done
        root.kind = ""
        root.done = null
        if (url && done) done(Paths.fromUrl(url))
    }

    FileDialog {
        id: fileDialog
        onAccepted: root.finish(String(selectedFile))
        onRejected: root.finish("")
    }
    FolderDialog {
        id: folderDialog
        onAccepted: root.finish(String(selectedFolder))
        onRejected: root.finish("")
    }
}
