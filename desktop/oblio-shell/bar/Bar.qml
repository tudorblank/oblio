// SPDX-License-Identifier: GPL-3.0-or-later
// The bar, an edge panel (edges/EdgePanel.qml: space, shape, look, showing) on any edge. Its
// widgets (services/BarWidgets.qml) sit in islands, groups of widgets in order along the bar.
// Floating, the bar is one surface, or split into its islands: each is one (continuous) or one
// per widget (scattered). Fit length packs the islands together; fixed and full spread them out
// (starts), and expanding spacers take the free room next to the first and the last island.
// "Along" is x on a top/bottom bar and y on a side bar. A right click opens the bar's menu.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.edges
import qs.bar
// also what makes the folder known to the widgets: Quickshell sets up only the folders imported by
// files it finds from shell.qml, and the widgets are loaded by name
import qs.bar.popups
import qs.surfaces

EdgePanel {
    id: root

    prefix: "bar"

    // floating: one surface, or split into its islands
    readonly property bool split: root.floating && Settings.opts.barIslands === "sections"
    readonly property bool spread: root.shape === "full" || Settings.opts.barLength === "fixed"
    readonly property BarMetrics m: BarMetrics { thickness: root.thickness }
    readonly property int laneGap: root.split ? root.m.gap : root.m.pad
    padding: root.split ? 0 : root.floating ? root.m.gap : root.m.pad
    drawSurface: !root.split

    // an island of a split bar: a group's, or a widget's
    readonly property Component island: Component {
        EdgeSurface {
            part: root.prefix
            edge: root.edge
            shape: "floating"
            radius: root.rounded(root.thickness)
        }
    }
    forceShown: popover.shown

    // the islands with something to show, in order, and the room along the bar they go in: as long as
    // the bar is now, so they move with it while it grows
    // var: JS arrays of BarLane (a typed list of the shell's own types refuses them after a shell reload)
    property var allLanes: []
    function addLane(lane: BarLane): void { root.allLanes = root.allLanes.concat([lane]) }
    function removeLane(lane: BarLane): void { root.allLanes = root.allLanes.filter(l => l !== lane) }
    readonly property var lanes: root.allLanes.filter(l => l.shows).sort((a, b) => a.order - b.order)
    readonly property real span: root.vertical ? root.contentItem.height : root.contentItem.width
    // Where each of them starts, before any stretching: island i of n sits i/(n-1) of the way along the
    // free travel, so the first at the start, the last at the end and the ones between spread evenly
    // (with three, the middle one centered), moved aside where a neighbour is too long; a lone island
    // in the middle
    // var: JS arrays of numbers, worked out every frame while the bar's length moves (typed lists are slower)
    readonly property var lengths: root.lanes.map(l => l.natural)
    readonly property var starts: {
        const len = root.lengths, n = len.length, gap = root.laneGap, span = root.span
        const at = len.map((l, i) => (span - l) * (n === 1 ? 0.5 : i / (n - 1)))
        for (let i = 1; i < n - 1; i++) at[i] = Math.max(at[i], at[i - 1] + len[i - 1] + gap)
        for (let i = n - 2; i >= 1; i--) at[i] = Math.min(at[i], at[i + 1] - gap - len[i])
        return at
    }
    contentLength: root.lengths.reduce((n, l) => n + l, 0) + Math.max(0, root.lengths.length - 1) * root.laneGap

    function openPopup(widget: BarWidget, component: Component, width: real): void {
        popupContent.sourceComponent = component
        popover.cardWidth = width
        popover.open(root.screen, root.screenRect(widget), root.edge, widget)
    }
    // the bar's own menu, at the pointer
    function openMenu(item: Item, x: real, y: real): void {
        const r = root.screenRect(item)
        popupContent.sourceComponent = barMenu
        popover.cardWidth = Theme.menuWidthBar
        popover.open(root.screen, Qt.rect(r.x + x, r.y + y, 0, 0), root.edge, "bar-menu")
    }
    Component {
        id: barMenu
        BarMenu { onDone: root.closePopup() }
    }

    // right clicks between widgets
    MouseArea {
        id: back
        anchors.fill: parent
        acceptedButtons: Qt.RightButton
        onClicked: e => root.openMenu(back, e.x, e.y)
    }

    // the tallest popup content that fits between the bar and the far side of the screen (beside a side
    // bar: on the screen), with the popover's 8 px of room at both ends
    readonly property real popupMaxHeight: (root.screen?.height ?? 0) - (root.vertical ? 0 : root.extent) - 2 * (8 + popover.padding)
    function closePopup(): void { popover.close() }
    // the widget whose popup is open (var: Popover.owner is a widget or a name)
    readonly property var popupOwner: popover.shown ? popover.owner : null

    Popover {
        id: popover
        Loader {
            id: popupContent
            active: popover.showing
            width: parent.width
        }
    }

    Repeater {
        model: ScriptModel { values: BarWidgets.islandUids }
        BarLane { bar: root }
    }
}
