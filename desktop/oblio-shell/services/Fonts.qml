// SPDX-License-Identifier: GPL-3.0-or-later
// Installed fonts. families: what Qt can draw (Qt.fontFamilies, read at start), for installed().
// ui and mono: the lists Settings offers, from fontconfig (fc-list: Qt can't tell monospace ones),
// read once on the first load() and kept until the shell restarts (desktop/setup restarts it after
// installing fonts). A failed fc-list leaves its list empty and logs why.
pragma Singleton
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    readonly property list<string> families: Qt.fontFamilies()
    // name when Qt has it, else fallback
    function installed(name: string, fallback: string): string { return root.families.includes(name) ? name : fallback }

    // { value, label, font } per family, sorted; icon, emoji and cursor fonts left out
    property var ui: []
    property var mono: []
    property bool requested: false
    function load(): void {
        if (root.requested) return
        root.requested = true
        uiList.running = true
        monoList.running = true
    }

    function familyList(text: string): var {
        const seen = new Set()
        for (const line of text.split("\n"))
            for (const f of line.split(",")) {
                const name = f.trim()
                if (name && !/Nerd Font|Symbols|Emoji|Cursor|DejaVu Math/i.test(name)) seen.add(name)
            }
        return [...seen].sort((a, b) => a.localeCompare(b)).map(f => ({ value: f, label: f, font: f }))
    }

    Process {
        id: uiList
        command: ["fc-list", ":", "family"]
        stdout: StdioCollector { onStreamFinished: root.ui = root.familyList(text) }
        onExited: code => { if (code !== 0) console.warn("Fonts: fc-list failed with", code) }
    }
    Process {
        id: monoList
        command: ["fc-list", ":spacing=mono", "family"]
        stdout: StdioCollector { onStreamFinished: root.mono = root.familyList(text) }
        onExited: code => { if (code !== 0) console.warn("Fonts: fc-list (monospace) failed with", code) }
    }
}
