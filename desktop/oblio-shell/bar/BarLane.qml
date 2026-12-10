// SPDX-License-Identifier: GPL-3.0-or-later
// One island of the bar: its widgets one after another, where the bar says it starts (Bar.starts).
// The free room next to the first and the last island is theirs to stretch into, through their
// expanding spacers (shared when both want the same room); the others keep their place.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.bar
import qs.bar.parts

Item {
    id: root

    required property string modelData        // the island's uid
    required property Bar bar
    readonly property int order: BarWidgets.islandUids.indexOf(root.modelData)
    readonly property var settings: BarWidgets.island(root.modelData)   // var: the island's map
    readonly property bool scattered: root.bar.split && root.settings?.style === "scattered"
    // a continuous island of a split bar is drawn as one, with room at its ends
    readonly property bool boxed: root.bar.split && !root.scattered
    readonly property real pad: root.boxed ? root.bar.m.gap : 0

    // its slots, in no order (var: a JS array of BarSlot; a typed list refuses them after a shell reload)
    property var slots: []
    function add(slot: BarSlot): void { root.slots = root.slots.concat([slot]) }
    function remove(slot: BarSlot): void { root.slots = root.slots.filter(s => s !== slot) }
    readonly property int shownCount: root.slots.filter(s => s.natural > 0).length
    readonly property int stretchyCount: root.slots.filter(s => s.stretchy).length
    // something to show
    readonly property bool shows: root.shownCount > 0
    readonly property bool stretchy: root.stretchyCount > 0
    // how long it is without expanding spacers
    readonly property real natural: root.shows
        ? root.slots.reduce((n, s) => n + s.natural, 0) + (root.shownCount - 1) * row.spacing + 2 * root.pad : 0

    Component.onCompleted: root.bar.addLane(root)
    Component.onDestruction: root.bar.removeLane(root)

    // its place among the islands with something to show
    readonly property int index: root.bar.lanes.indexOf(root)
    readonly property int count: root.bar.lanes.length
    readonly property bool first: root.index === 0
    readonly property bool last: root.index >= 0 && root.index === root.count - 1
    readonly property bool alone: root.first && root.last
    // where it starts without stretching
    readonly property real startAt: root.index >= 0 ? root.bar.starts[root.index] ?? 0 : 0

    // only the first and the last have room of their own to stretch into: how long it may get
    readonly property bool grows: root.stretchy && (root.first || root.last)
    readonly property real room: {
        if (!root.grows) return root.natural
        if (root.alone) return root.bar.span
        const at = root.first ? 0 : root.count - 2           // the gap's, between islands at and at + 1
        const a = root.bar.lanes[at], b = root.bar.lanes[at + 1]
        if (!a || !b) return root.natural
        const free = Math.max(0, root.bar.starts[at + 1] - root.bar.starts[at] - a.natural - root.bar.laneGap)
        return root.natural + free / (root.count === 2 && a.stretchy && b.stretchy ? 2 : 1)
    }
    // what each expanding spacer gets
    readonly property real extra: root.grows ? Math.max(0, root.room - root.natural) / root.stretchyCount : 0
    readonly property real size: root.bar.vertical ? root.height : root.width
    // the last island keeps to the far end, however long its spacers make it
    readonly property real at: root.alone ? (root.grows ? 0 : root.startAt) : root.last ? root.bar.span - root.size : root.startAt

    x: root.bar.vertical ? 0 : root.at
    y: root.bar.vertical ? root.at : 0
    width: root.bar.vertical ? root.bar.thickness : root.shows ? row.width + 2 * root.pad : 0
    height: !root.bar.vertical ? root.bar.thickness : root.shows ? row.height + 2 * root.pad : 0

    Loader {
        anchors.fill: parent
        active: root.boxed && root.shows
        sourceComponent: root.bar.island
    }

    BarFlow {
        id: row
        x: root.bar.vertical ? 0 : root.pad
        y: root.bar.vertical ? root.pad : 0
        vertical: root.bar.vertical
        // between its widgets only: a Grid leaves the ends alone
        spacing: (root.scattered ? root.bar.m.gap : 0) + (root.settings?.spacing ?? 0)

        Repeater {
            model: ScriptModel { values: BarWidgets.uids(root.modelData) }
            BarSlot { lane: root; bar: root.bar }
        }
    }
}
