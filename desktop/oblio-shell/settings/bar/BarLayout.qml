// SPDX-License-Identifier: GPL-3.0-or-later
// Settings > Bar > Widgets: the bar's islands, in order along it, as rows of chips. Drag a chip to
// move it (into another island too), × removes it, + adds one; a click on a chip shows its
// options. Drag an island by its header to move it along the bar; the header also removes it and
// (bar split into its islands) picks continuous or scattered.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.controls
import qs.settings.kit

Item {
    id: ed

    property string selected: ""
    // var: the widget's settings map and its catalog entry
    readonly property var selectedEntry: ed.selected ? BarWidgets.entry(ed.selected) : null
    // its widget gone (with its island, or removed): nothing selected
    onSelectedEntryChanged: if (ed.selected && !ed.selectedEntry) ed.selected = ""
    readonly property var selectedInfo: ed.selectedEntry ? BarWidgets.info(ed.selectedEntry.type) : null

    // dragging a chip
    property string dragging: ""
    property point dragPos
    property string dropIsland: ""
    property int dropIndex: -1
    property var flows: ({})   // var: island uid -> its chips' Flow
    function endDrag(): void { ed.dragging = ""; ed.dropIsland = ""; ed.dropIndex = -1 }

    // dragging an island by its header: where it goes, before the island at islandTo
    property string movingIsland: ""
    property int islandTo: -1
    property var rows: ({})    // var: island uid -> its row
    function islandAt(y: real): int {
        let i = 0
        for (const uid of BarWidgets.islandUids) {
            const r = ed.rows[uid]
            if (r && y > r.mapToItem(ed, 0, r.height / 2).y) i++
        }
        return i
    }
    // where a dragged island would go: an accent line along the top of its row
    component IslandMark: Rectangle {
        id: islandMark
        property bool on: false
        visible: islandMark.on
        x: 16
        width: parent.width - 32
        height: 2
        radius: 1
        color: Theme.accent
    }
    readonly property bool split: Settings.opts.barShape === "floating" && Settings.opts.barIslands === "sections"

    width: parent ? parent.width : 0
    height: content.implicitHeight

    // where a point (in ed's coordinates) drops: the island under it, the place between chips
    function dropAt(p: point): void {
        ed.dropIsland = ""
        ed.dropIndex = -1
        for (const island of BarWidgets.islandUids) {
            const row = ed.flows[island]
            if (!row || !row.parent) continue
            const box = row.parent.mapToItem(ed, 0, 0)
            if (p.y < box.y || p.y > box.y + row.parent.height) continue
            const q = row.mapFromItem(ed, p.x, p.y)
            const chips = row.children.filter(c => c.uid !== undefined)
            let i = chips.findIndex(c => q.y < c.y || (q.y <= c.y + c.height && q.x < c.x + c.width / 2))
            ed.dropIsland = island
            ed.dropIndex = i < 0 ? chips.length : i
            return
        }
    }

    // where a dragged chip would go: a bar just before the item it's on
    component DropMark: Rectangle {
        id: dropMark
        property bool on: false
        visible: dropMark.on
        x: -5
        y: 3
        width: 2
        height: parent.height - 6
        radius: 1
        color: Theme.accent
    }

    Column {
        id: content
        width: parent.width
        spacing: 8

        SettingGroup {
            title: "WIDGETS"

            Repeater {
                model: ScriptModel { values: BarWidgets.islandUids }

                Item {
                    id: laneRow
                    required property string modelData
                    required property int index
                    readonly property var island: BarWidgets.island(laneRow.modelData)   // var: the island's map
                    readonly property bool dropHere: ed.dragging !== "" && ed.dropIsland === laneRow.modelData
                    // the chips in order (the Flow also holds the Repeater and the + chip); var: a JS array
                    function chips(): var { return chipFlow.children.filter(c => c.uid !== undefined) }
                    width: parent.width
                    height: spacingRow.y + spacingRow.height + 12
                    opacity: ed.movingIsland === laneRow.modelData ? 0.35 : 1
                    Component.onCompleted: ed.rows[laneRow.modelData] = laneRow
                    Component.onDestruction: if (ed.rows[laneRow.modelData] === laneRow) delete ed.rows[laneRow.modelData]

                    Divider { visible: laneRow.index > 0; inset: 16; space: 1 }
                    IslandMark { on: ed.movingIsland !== "" && ed.islandTo === laneRow.index }

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: Theme.groupRadius - 4
                        color: laneRow.dropHere ? Theme.tint(Theme.accent, 0.08) : "transparent"
                    }

                    // Island N, dragged to move it along the bar, then its style
                    Item {
                        id: head
                        x: 16
                        y: 10
                        width: parent.width - 32
                        height: Theme.controlHeight

                        DragArea {
                            id: headDrag
                            anchors.fill: parent
                            cursorShape: headDrag.carrying ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                            function follow(at: point): void { ed.islandTo = ed.islandAt(headDrag.mapToItem(ed, at.x, at.y).y) }
                            onDragStarted: at => { ed.movingIsland = laneRow.modelData; headDrag.follow(at) }
                            onDragMoved: at => headDrag.follow(at)
                            onDropped: {
                                // moving it rebuilds the rows: finish the drag first
                                const uid = ed.movingIsland, to = ed.islandTo
                                ed.movingIsland = ""
                                ed.islandTo = -1
                                BarWidgets.placeIsland(uid, to)
                            }
                            onDragCanceled: { ed.movingIsland = ""; ed.islandTo = -1 }
                        }
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Glyph {
                                anchors.verticalCenter: parent.verticalCenter
                                text: Icons.drag
                                color: Theme.subtext
                                size: 14
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "Island " + (laneRow.index + 1)
                                color: Theme.text
                                font.family: Theme.fontUi
                                font.pixelSize: Theme.textTitle
                            }
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 4

                            Segmented {
                                visible: ed.split
                                anchors.verticalCenter: parent.verticalCenter
                                options: [{ value: "continuous", label: "Continuous" }, { value: "scattered", label: "Scattered" }]
                                value: laneRow.island?.style ?? "continuous"
                                onPicked: v => BarWidgets.setStyle(laneRow.modelData, v)
                            }
                            Item { visible: ed.split; width: 6; height: 1 }
                            IconButton {
                                size: 28
                                icon: Icons.trash
                                enabled: BarWidgets.islandUids.length > 1
                                onClicked: BarWidgets.removeIsland(laneRow.modelData)
                            }
                        }
                    }

                    Flow {
                        id: chipFlow
                        x: 16
                        y: head.y + head.height + 8
                        width: parent.width - 32
                        spacing: 6
                        Component.onCompleted: ed.flows[laneRow.modelData] = chipFlow
                        Component.onDestruction: if (ed.flows[laneRow.modelData] === chipFlow) delete ed.flows[laneRow.modelData]

                        Repeater {
                            model: ScriptModel { values: BarWidgets.uids(laneRow.modelData) }

                            Chip {
                                id: chip
                                required property string modelData
                                readonly property string uid: chip.modelData
                                readonly property var info: BarWidgets.info(BarWidgets.entry(chip.modelData)?.type ?? "")   // var: catalog entry
                                readonly property bool isSelected: ed.selected === chip.uid
                                glyph: chip.info ? chip.info.icon : ""
                                text: chip.info ? chip.info.name : ""
                                lit: chip.isSelected
                                removable: true
                                opacity: ed.dragging === chip.uid ? 0.35 : 1
                                color: chip.isSelected ? Theme.tint(Theme.accent, 0.16) : chipDrag.containsMouse ? Theme.hover : Theme.card
                                border.color: chip.isSelected ? Theme.tint(Theme.accent, 0.6) : Theme.hairline
                                onRemoved: {
                                    const uid = chip.uid
                                    if (ed.selected === uid) ed.selected = ""
                                    BarWidgets.remove(uid)
                                }

                                DropMark { on: laneRow.dropHere && ed.dropIndex === laneRow.chips().indexOf(chip) }

                                DragArea {
                                    id: chipDrag
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: chipDrag.carrying ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                                    function follow(at: point): void {
                                        ed.dragPos = chipDrag.mapToItem(ed, at.x, at.y)
                                        ed.dropAt(ed.dragPos)
                                    }
                                    onDragStarted: at => { ed.dragging = chip.uid; chipDrag.follow(at) }
                                    onDragMoved: at => chipDrag.follow(at)
                                    onDropped: {
                                        // moving it can destroy this chip: finish the drag first
                                        const uid = chip.uid, island = ed.dropIsland, index = ed.dropIndex
                                        ed.endDrag()
                                        if (island) BarWidgets.move(uid, island, index)
                                    }
                                    onDragCanceled: ed.endDrag()
                                    onClicked: if (!chipDrag.dragged) ed.selected = ed.selected === chip.uid ? "" : chip.uid
                                }
                            }
                        }

                        // add a widget to this island
                        AddChip {
                            id: addChip
                            open: picker.opened
                            onClicked: picker.opened ? picker.close() : picker.open()

                            DropMark { on: laneRow.dropHere && ed.dropIndex === laneRow.chips().length }

                            PopupList {
                                id: picker
                                y: addChip.height + 6
                                width: 300
                                maxHeight: 320
                                model: BarWidgets.catalog

                                delegate: Rectangle {
                                    id: option
                                    required property var modelData   // var: a catalog entry
                                    width: ListView.view.width
                                    height: 46
                                    radius: Theme.inner(picker.padding)
                                    color: optionArea.containsMouse ? Theme.hover : "transparent"

                                    Text {
                                        id: optionIcon
                                        x: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 22
                                        horizontalAlignment: Text.AlignHCenter
                                        text: option.modelData.icon
                                        color: Theme.subtext
                                        font.family: Theme.iconFont
                                        font.pixelSize: 16
                                    }
                                    Column {
                                        anchors.left: optionIcon.right
                                        anchors.leftMargin: 10
                                        anchors.right: parent.right
                                        anchors.rightMargin: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                        spacing: 1
                                        Text {
                                            text: option.modelData.name
                                            color: Theme.text
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.textBody
                                            font.weight: Font.Medium
                                        }
                                        Text {
                                            width: parent.width
                                            text: option.modelData.about
                                            elide: Text.ElideRight
                                            color: Theme.subtext
                                            font.family: Theme.fontUi
                                            font.pixelSize: Theme.textCaption
                                        }
                                    }
                                    MouseArea {
                                        id: optionArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: {
                                            picker.close()
                                            ed.selected = BarWidgets.add(laneRow.modelData, option.modelData.type)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // room between the island's widgets (not at its ends)
                    Item {
                        id: spacingRow
                        x: 16
                        y: chipFlow.y + Math.max(chipFlow.implicitHeight, Theme.controlHeight) + 10
                        width: parent.width - 32
                        height: 24
                        Text {
                            id: spacingLabel
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Spacing"
                            color: Theme.subtext
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.textLabel
                        }
                        ValueSlider {
                            anchors.left: spacingLabel.right
                            anchors.leftMargin: 14
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            from: 0
                            to: 32
                            unit: " px"
                            value: laneRow.island?.spacing ?? 0
                            onMoved: (v, done) => BarWidgets.setSpacing(laneRow.modelData, Math.round(v), !done)
                        }
                    }
                }
            }
            // a new, empty island at the end of the bar
            AddRow {
                framed: false
                text: "Add island"
                onClicked: BarWidgets.addIsland()

                Divider { inset: 16; space: 1 }
                IslandMark { on: ed.movingIsland !== "" && ed.islandTo === BarWidgets.islandUids.length }
            }
        }

        Text {
            leftPadding: 4
            width: parent.width
            text: "Drag a widget to move it, + to add, × to remove, click one for its options. Drag an island by its name to move it: islands spread out along the bar in this order, the first at its start, the last at its end."
            wrapMode: Text.WordWrap
            color: Theme.subtext
            font.family: Theme.fontUi
            font.pixelSize: Theme.textLabel
        }

        // the selected widget's options, one card per section
        Repeater {
            model: {
                const opts = ed.selectedInfo ? ed.selectedInfo.options : []
                const sections = []
                for (const o of opts) if (!sections.includes(o.section ?? "")) sections.push(o.section ?? "")
                return sections
            }

            Column {
                id: section
                required property string modelData
                width: parent.width
                topPadding: 14
                SettingGroup {
                    title: ed.selectedInfo.name.toUpperCase() + (section.modelData ? "  ·  " + section.modelData.toUpperCase() : "")

                    Repeater {
                        model: ed.selectedInfo.options.filter(o => (o.section ?? "") === section.modelData)

                        OptionRow {
                            id: optionRow
                            required property var modelData   // var: an option of the catalog entry
                            option: optionRow.modelData
                            value: BarWidgets.option(ed.selectedEntry, optionRow.modelData.key)
                            locked: BarWidgets.locked(ed.selected, optionRow.modelData.key)
                            onPicked: (v, preview) => BarWidgets.setOption(ed.selected, optionRow.modelData.key, v, preview)
                        }
                    }
                }
            }
        }
    }

    // the chip being dragged
    Chip {
        id: carried
        readonly property var info: ed.dragging ? BarWidgets.info(BarWidgets.entry(ed.dragging)?.type ?? "") : null   // var: catalog entry
        visible: ed.dragging !== ""
        x: ed.dragPos.x - carried.width / 2
        y: ed.dragPos.y - carried.height / 2
        z: 100
        trailing: 10
        glyph: carried.info ? carried.info.icon : ""
        text: carried.info ? carried.info.name : ""
        lit: true
        color: Theme.popup
        border.color: Theme.tint(Theme.accent, 0.6)
    }
}
