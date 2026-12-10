// SPDX-License-Identifier: GPL-3.0-or-later
// Shared state of the desktop-space engine (edges/EdgePanel): the panels on each screen, so panels
// on the left and right fit between the top and bottom ones; and which windows reach into a band of
// a screen, for panels that hide then (covered()).
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Hyprland

Singleton {
    id: root

    // EdgePanel scopes (QtObject: importing qs.edges here would be a cycle)
    property list<QtObject> panels: []
    function add(panel: QtObject): void { root.panels = root.panels.concat([panel]) }
    function remove(panel: QtObject): void { root.panels = root.panels.filter(p => p !== panel) }

    // how far into the screen the panels along one edge reach, shown or hidden: side panels keep
    // clear of them in every mode (a hidden panel slides back in over that space)
    function occupied(screenName: string, edge: string): real {
        let n = 0
        for (const p of root.panels)
            if (p.screen && p.screen.name === screenName && p.edge === edge && !p.empty) n += p.extent
        return n
    }

    // Where the windows are, for the panels that hide smartly: one list for all of them, empty while
    // there are none. Hyprland has no event for a window moving or resizing, so it's asked right
    // after each event, and twice a second while one of those panels' workspaces has windows
    // var: { workspace, x0, y0, x1, y1 } per window, in layout coordinates
    readonly property bool watching: root.panels.some(p => p.watching)
    readonly property var windows: {
        const list = []
        if (!root.watching) return list
        for (const t of Hyprland.toplevels.values) {
            const w = t.lastIpcObject
            if (!t.workspace || !w || !w.at || !w.size) continue
            list.push({ workspace: t.workspace.id, x0: w.at[0], y0: w.at[1], x1: w.at[0] + w.size[0], y1: w.at[1] + w.size[1] })
        }
        return list
    }
    // does a window on a workspace reach into a rectangle (layout coordinates)?
    function covered(workspace: int, r: rect): bool {
        return root.windows.some(w => w.workspace === workspace && w.x0 < r.right && w.x1 > r.left && w.y0 < r.bottom && w.y1 > r.top)
    }

    readonly property int pollMs: 500
    readonly property int eventMs: 60    // after an event, once Hyprland is done with it
    Timer {
        // asks the window list itself: a window nobody has asked about yet has no place in `windows`
        running: root.watching && Hyprland.toplevels.values.some(t => root.panels.some(p => p.watching && p.workspace === t.workspace?.id))
        interval: root.pollMs
        repeat: true
        onTriggered: Hyprland.refreshToplevels()
    }
    Timer {
        id: soon
        interval: root.eventMs
        onTriggered: Hyprland.refreshToplevels()
    }
    Connections {
        target: Hyprland
        enabled: root.watching
        function onRawEvent(event: HyprlandEvent): void { soon.restart() }
    }
}
