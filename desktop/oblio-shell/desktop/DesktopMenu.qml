// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop's right-click menus and questions, opened by services/Desktop.qml. For files: open,
// open with, rename, copy, cut, trash, show in Files, a launcher's trust. For the desktop: new
// folder, paste, arrange by, keep arranged, terminal, wallpaper, settings. Menus open with their
// corner at the pointer. Questions: running a launcher that isn't trusted, deleting for good,
// opening many files at once.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io
import qs.services
import qs.controls
import qs.surfaces

Scope {
    id: root

    function screen(name: string): ShellScreen { return Quickshell.screens.find(s => s.name === name) ?? Quickshell.screens[0] }

    // what the menu is for: files (none: the desktop) and the spot it opened at (var: { screen, x, y })
    property list<string> files: []
    property var at: null
    readonly property bool forFiles: root.files.length > 0
    readonly property var first: root.forFiles ? Desktop.info[root.files[0]] ?? null : null   // var: the file's info map
    readonly property bool oneLauncher: root.files.length === 1 && Desktop.isLauncher(root.files[0])
    // the order kept, or the one to keep once "Keep arranged" is on
    readonly property string keep: Parts.option("desktop", "arrange")
    property string sortBy: "name"

    Connections {
        target: Desktop
        // where: { screen, x, y, paths, at }
        function onMenuAsked(where: var): void {
            root.files = where.paths
            root.at = where.at
            let type = ""
            if (root.forFiles) {
                // apps for the files' kind, when they're all one kind
                const types = new Set(root.files.map(p => Desktop.info[p]?.type ?? ""))
                if (types.size === 1 && !root.first?.isDir && !root.oneLauncher) type = [...types][0]
            } else Desktop.checkPaste()
            apps.ask(type)
            menu.open(root.screen(where.screen), Qt.rect(where.x, where.y, 0, 0), "pointer")
        }
        function onAsked(what: string, paths: list<string>): void {
            prompt.what = what
            prompt.files = paths
            const s = root.screen(Desktop.placed[paths[0]]?.screen ?? "")
            prompt.open(s, Qt.rect(s.width / 2, s.height / 2, 0, 0), "center")
        }
    }

    // the apps registered for a kind of file (gio mime lists them indented). One question at a time:
    // a newer one waits for it, and an answer (it starts with its kind) for another kind is dropped
    Process {
        id: apps
        property var list: []   // var: [{ id, name }]
        property string wanted: ""
        property string asked: ""
        function ask(type: string): void {
            apps.list = []
            apps.wanted = type
            if (type && !apps.running) apps.start()
        }
        function start(): void {
            apps.asked = apps.wanted
            apps.command = ["sh", "-c", 'echo "$1"; exec gio mime "$1"', "sh", apps.wanted]
            apps.running = true
        }
        onExited: if (apps.wanted && apps.asked !== apps.wanted) apps.start()
        stdout: StdioCollector {
            id: mime
            onStreamFinished: {
                const text = mime.text
                if (text.slice(0, text.indexOf("\n")) !== apps.wanted) return
                const ids = [...new Set(text.split("\n").filter(l => l.startsWith("\t")).map(l => l.trim()))]
                apps.list = ids.map(id => ({ id, name: Apps.entry(id.replace(/\.desktop$/, ""))?.name ?? id })).slice(0, 4)
            }
        }
    }

    Popover {
        id: menu
        cardWidth: Theme.popupWidthS
        padding: 6

        // a menu row that closes the menu first
        // rows of this menu: they close it first
        component Entry: MenuEntry {
            popover: menu
            inset: menu.padding
            iconColumn: true
        }

        Column {
            width: parent.width

            // files
            Entry {
                visible: root.forFiles
                text: "Open"
                onClicked: Desktop.open(root.files)
            }
            Repeater {
                model: root.forFiles ? apps.list : []
                Entry {
                    id: withApp
                    required property var modelData   // var: { id, name }
                    text: "Open with " + withApp.modelData.name
                    onClicked: Desktop.openWith(root.files, withApp.modelData.id)
                }
            }
            Entry {
                visible: root.files.length === 1
                text: "Rename…"
                onClicked: Desktop.renaming = root.files[0]
            }
            Divider { visible: root.forFiles }
            Entry {
                visible: root.forFiles
                text: "Copy"
                onClicked: Desktop.copy(root.files, false)
            }
            Entry {
                visible: root.forFiles
                text: "Cut"
                onClicked: Desktop.copy(root.files, true)
            }
            Entry {
                visible: root.forFiles
                icon: Icons.trash
                text: "Move to Trash"
                danger: true
                onClicked: Desktop.trash(root.files)
            }
            Divider { visible: root.forFiles }
            Entry {
                visible: root.oneLauncher
                icon: root.first?.trusted ? Icons.check : ""
                text: "Allow Launching"
                onClicked: Desktop.trust(root.files[0], !root.first?.trusted)
            }
            Entry {
                visible: root.forFiles
                icon: Icons.folder
                text: "Show in Files"
                onClicked: Desktop.showInFiles(root.files)
            }

            // the desktop
            Entry {
                visible: !root.forFiles
                text: "New Folder"
                onClicked: Desktop.newFolder(root.at)
            }
            Entry {
                visible: !root.forFiles
                text: "Paste"
                dim: !Desktop.canPaste
                onClicked: if (Desktop.canPaste) Desktop.paste(root.at)
            }
            Divider { visible: !root.forFiles }
            Entry {
                visible: !root.forFiles
                heading: true
                text: "Arrange by"
            }
            Repeater {
                model: root.forFiles ? [] : [{ key: "name", label: "Name" }, { key: "kind", label: "Kind" },
                                             { key: "modified", label: "Date modified" }, { key: "size", label: "Size" }]
                // kept arranged: the order to keep; else they're sorted once
                Entry {
                    id: sortEntry
                    required property var modelData   // var: { key, label }
                    icon: root.keep === sortEntry.modelData.key ? Icons.check : ""
                    text: sortEntry.modelData.label
                    onClicked: {
                        root.sortBy = sortEntry.modelData.key
                        if (root.keep !== "none") Parts.set("desktop", "arrange", sortEntry.modelData.key)
                        else Desktop.arrange(sortEntry.modelData.key)
                    }
                }
            }
            Entry {
                visible: !root.forFiles
                icon: root.keep !== "none" ? Icons.check : ""
                text: "Keep Arranged"
                onClicked: Parts.set("desktop", "arrange", root.keep !== "none" ? "none" : root.sortBy)
            }
            Divider { visible: !root.forFiles }
            Entry {
                visible: !root.forFiles
                text: "Open Terminal Here"
                onClicked: Desktop.terminalHere()
            }
            Entry {
                visible: !root.forFiles
                icon: Icons.wallpaper
                text: "Change Wallpaper…"
                onClicked: Menus.openSettings("wallpaper")
            }
            Entry {
                visible: !root.forFiles
                icon: Icons.settings
                text: "Desktop Settings…"
                onClicked: Menus.openSettings("desktop")
            }
        }
    }

    // a question in the middle of the screen
    Popover {
        id: prompt
        property string what: ""
        property list<string> files: []
        readonly property string name: Desktop.label(prompt.files[0] ?? "")
        cardWidth: 340
        padding: 18

        Column {
            width: parent.width
            spacing: 14

            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: prompt.what === "erase"
                      ? (prompt.files.length === 1 ? `Delete “${prompt.name}” for good?` : `Delete ${prompt.files.length} items for good?`)
                      : prompt.what === "open" ? `Open ${prompt.files.length} items?`
                      : `Run “${prompt.name}”?`
                textFormat: Text.PlainText
                color: Theme.text
                font.family: Theme.fontUi
                font.pixelSize: Theme.textTitle
                font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                text: prompt.what === "erase" ? `${prompt.files.length === 1 ? "It" : "They"} won't go to the Trash, and this can't be undone.`
                    : prompt.what === "open" ? "Each one opens in its app, so this may open many windows."
                    : "This launcher isn't marked as trusted. Only run it if you know where it came from."
                textFormat: Text.PlainText
                color: Theme.subtext
                font.family: Theme.fontUi
                font.pixelSize: Theme.textBody
                lineHeight: 1.2
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                Button {
                    text: "Cancel"
                    onClicked: prompt.close()
                }
                Button {
                    primary: true
                    text: ({ erase: "Delete", open: "Open All" })[prompt.what] ?? "Trust and Run"
                    onClicked: {
                        prompt.close()
                        if (prompt.what === "erase") Desktop.erase(prompt.files)
                        else if (prompt.what === "open") Desktop.open(prompt.files, true)
                        else Desktop.trust(prompt.files[0], true, true)
                    }
                }
            }
        }
    }
}
