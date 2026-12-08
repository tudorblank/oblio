// SPDX-License-Identifier: GPL-3.0-or-later
// The dock, an edge panel (edges/EdgePanel.qml: space, shape, look, showing): pinned apps, a
// divider, then other running apps. Window actions go through Hyprland (services/Windows.qml),
// which never moves the pointer. Left click: open, focus, minimize when focused, or bring back.
// Middle click: new window. Right click: menu (its windows, new window, pin to dock, quit).
// Gone when it has no apps. Works on any edge.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import qs.services
import qs.edges

EdgePanel {
    id: root

    prefix: "dock"
    // proportions of the macOS dock: icons ~60% of its thickness, gaps ~30% of an icon
    readonly property int iconSize: Math.round(root.thickness * 0.6)
    readonly property int pad: Math.round((root.thickness - root.iconSize) / 2)
    // window dots under each icon, all sized from the icon: a dot, the gap between dots (also
    // between the icon and its dots), and how many before a plus takes over
    readonly property int dot: Math.max(3, Math.round(root.iconSize / 9))
    readonly property int dotGap: Math.max(2, Math.round(root.dot * 0.75))
    readonly property int maxDots: 4
    padding: root.pad
    contentLength: root.vertical ? list.implicitHeight : list.implicitWidth
    overflow: root.vertical ? 200 : 48   // room for the app names on hover
    empty: root.appKeys.length === 0
    // out while a window flies to or from it, so it flies into the icon
    forceShown: root.menuOpen || root.dragging || root.previewKey !== "" || genie.flying

    readonly property bool menuOpen: menu.shown
    DockMenu { id: menu; dock: root }
    DockPreviews { dock: root }
    Genie { id: genie; dock: root }

    // where a window's app icon is on this screen (minimize and restore fly to and from it); an
    // app without an icon here uses the middle of the dock
    function iconRect(address: string): rect {
        const t = Windows.toplevel(address)
        const key = t ? DockApps.keyOf(t) : ""
        for (const c of list.children)
            if (c.modelData === key) return root.shownRect(c)
        const r = root.shownRect(list)
        return Qt.rect(r.x + r.width / 2 - root.iconSize / 2, r.y + r.height / 2 - root.iconSize / 2, root.iconSize, root.iconSize)
    }

    // window previews of the running app under the pointer: they open after a moment, follow the
    // pointer to other running apps at once, and stay while the pointer moves over to them
    property string hoverKey: ""
    property Item hoverItem: null
    property string previewKey: ""
    property Item previewItem: null
    property bool previewHovered: false
    // a window was just closed from the card, which then shrinks: the pointer may end up outside
    // it for a moment without that meaning "away"
    property bool previewHeld: false
    function holdPreview(): void { root.previewHeld = true; holdTimer.restart() }
    // clicked: no previews for that icon until the pointer leaves it
    property string quietKey: ""
    function runningKey(k: string): bool { return k !== "" && (root.apps[k]?.windows.length ?? 0) > 0 }
    function hoverIcon(key: string, item: Item, on: bool): void {
        if (on) { root.hoverKey = key; root.hoverItem = item }
        else if (root.hoverKey === key) { root.hoverKey = ""; if (root.quietKey === key) root.quietKey = "" }
        root.syncPreview()
    }
    function pressIcon(key: string): void {
        root.quietKey = key
        root.syncPreview()
    }
    function showPreview(key: string): void {
        root.previewKey = key
        root.previewItem = key ? root.hoverItem : null
    }
    function syncPreview(): void {
        if (root.dragging || root.menuOpen || (root.previewKey && !root.runningKey(root.previewKey))) {
            showTimer.stop()
            root.showPreview("")
            return
        }
        if (root.runningKey(root.hoverKey) && root.hoverKey !== root.quietKey) {
            hideTimer.stop()
            if (root.previewKey) root.showPreview(root.hoverKey)
            else showTimer.restart()
        } else {
            showTimer.stop()
            if (root.hoverKey) root.showPreview("")
            else if (!root.previewHovered && !root.previewHeld) hideTimer.restart()
        }
    }
    onPreviewHoveredChanged: root.syncPreview()
    onDraggingChanged: root.syncPreview()
    onMenuOpenChanged: root.syncPreview()
    onAppsChanged: root.syncPreview()
    Timer {
        id: showTimer
        interval: 450
        onTriggered: if (root.runningKey(root.hoverKey) && root.hoverKey !== root.quietKey) root.showPreview(root.hoverKey)
    }
    Timer {
        id: hideTimer
        interval: 280
        onTriggered: if (!root.previewHovered && !root.previewHeld && !root.hoverKey) root.showPreview("")
    }
    Timer {
        id: holdTimer
        interval: 1500
        onTriggered: { root.previewHeld = false; root.syncPreview() }
    }

    // the apps (services/DockApps.qml), by key: pinned first, then everything else that has a window
    // var: key -> { id, pinned, windows }
    readonly property var apps: DockApps.apps
    // the icons are keyed by app, so a window opening elsewhere doesn't rebuild them (var: JS arrays
    // of keys, for ScriptModel)
    readonly property var appKeys: DockApps.keys
    readonly property var pinnedKeys: DockApps.pinnedKeys
    readonly property var otherKeys: DockApps.otherKeys

    // Dragging an icon rearranges it; dropping it before or after the divider pins or unpins
    // it. With nothing pinned there is no divider: the first pin comes from the right-click menu.
    // "|" is the divider in these lists. Positions are along the dock (x, or y on a side edge).
    readonly property var baseList: root.pinnedKeys.length ? root.pinnedKeys.concat(["|"], root.otherKeys) : root.otherKeys
    property string dragKey: ""
    property string dragIcon: ""
    property real dragPos: 0
    property int dropIndex: -1
    readonly property bool dragging: root.dragKey !== ""
    readonly property var shownList: {
        if (!root.dragging) return root.baseList
        const list = root.baseList.filter(k => k !== root.dragKey)
        list.splice(Math.max(0, Math.min(root.dropIndex, list.length)), 0, root.dragKey)
        return list
    }
    readonly property bool dividerShown: root.pinnedKeys.length > 0 && (root.dragging || (Settings.opts.dockDivider && root.otherKeys.length > 0))
    readonly property Item listItem: list

    function startDrag(key: string, icon: string, pos: real): void {
        root.dragKey = key
        root.dragIcon = icon
        root.dropIndex = root.baseList.indexOf(key)
        root.moveDrag(pos)
    }

    // the drop index is how many other slots sit before the pointer, measured where they are
    // drawn now (so a neighbour swaps once the pointer passes its middle)
    function moveDrag(pos: real): void {
        root.dragPos = pos
        let at = 0, index = 0
        for (const k of root.shownList) {
            const w = k === "|" ? (root.dividerShown ? 1 : 0) : root.iconSize
            if (k !== root.dragKey && at + w / 2 < pos) index++
            if (w) at += w + list.spacing
        }
        root.dropIndex = index
    }

    function endDrag(cancel: bool): void {
        if (!cancel && root.dragging) DockApps.commitOrder(root.shownList)
        root.dragKey = ""
        root.dropIndex = -1
    }

    // a minimized window's preview: brings that one back; the previews step aside for its flight
    function restoreWindow(t: HyprlandToplevel): void {
        root.quietKey = root.previewKey
        root.showPreview("")
        Windows.restore(t)
    }
    // one window from its preview (its X, or a middle click): the previews stay while the rest move up
    function closeWindow(t: HyprlandToplevel): void {
        root.holdPreview()
        Windows.close([t])
    }

    function openMenu(item: DockItem): void {
        menu.show(item)
    }

    // towards the screen (away from the edge): +1 or -1 along the depth axis
    readonly property real inward: root.edge === "bottom" || root.edge === "right" ? -1 : 1
    // only a dock longer than its icons has room to place them
    readonly property string align: root.shape === "full" || Settings.opts.dockLength === "fixed" ? Settings.opts.dockAlign : "center"
    function place(room: real, size: real): real { return root.align === "start" ? 0 : root.align === "end" ? room - size : (room - size) / 2 }

    // nudged off the edge a little, so icons and their dots sit centered together
    Grid {
        id: list
        x: root.vertical ? (parent.width - width) / 2 + 2 * root.inward : root.place(parent.width, width)
        y: root.vertical ? root.place(parent.height, height) : (parent.height - height) / 2 + 2 * root.inward
        rows: root.vertical ? -1 : 1
        columns: root.vertical ? 1 : -1
        flow: root.vertical ? Grid.TopToBottom : Grid.LeftToRight
        spacing: Math.round(root.iconSize * 0.3)

        move: Transition { NumberAnimation { properties: "x,y"; duration: Theme.ms(180); easing.type: Easing.OutCubic } }

        Repeater {
            model: ScriptModel { values: root.shownList }

            Item {
                id: slot
                required property string modelData
                readonly property bool divider: modelData === "|"
                visible: !divider || root.dividerShown
                width: divider && !root.vertical ? 1 : root.iconSize
                height: divider && root.vertical ? 1 : root.iconSize

                Rectangle {
                    visible: slot.divider
                    anchors.centerIn: parent
                    width: root.vertical ? parent.width * 0.7 : 1
                    height: root.vertical ? 1 : parent.height * 0.7
                    color: Theme.border
                }

                Loader {
                    active: !slot.divider
                    sourceComponent: DockItem {
                        key: slot.modelData
                        dock: root
                        // its place stays open while it's carried
                        opacity: root.dragKey === slot.modelData ? 0 : 1
                    }
                }
            }
        }
    }

    // the icon being dragged, under the pointer, lifted a little off the dock
    Image {
        visible: root.dragging
        x: list.x + (root.vertical ? 6 * root.inward : root.dragPos - width / 2)
        y: list.y + (root.vertical ? root.dragPos - height / 2 : 6 * root.inward)
        width: root.iconSize
        height: root.iconSize
        sourceSize: Qt.size(root.iconSize * 2, root.iconSize * 2)
        smooth: true
        mipmap: true
        scale: 1.1
        source: root.dragIcon
    }
}
