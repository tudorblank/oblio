// SPDX-License-Identifier: GPL-3.0-or-later
// One widget on the bar: its padding, its island (scattered) or hover highlight, the widget file.
import QtQuick
import qs.services
import qs.bar
import qs.bar.parts

Item {
    id: slot

    required property string modelData        // the widget's uid
    required property BarLane lane
    required property Bar bar
    readonly property bool vertical: slot.bar.vertical
    // (its island goes first when both go)
    readonly property bool scattered: slot.lane?.scattered ?? false
    readonly property var entry: BarWidgets.entry(slot.modelData)       // var: the widget's settings map
    readonly property var info: slot.entry ? BarWidgets.info(slot.entry.type) : null   // var: its catalog entry
    readonly property BarWidget item: loader.item as BarWidget
    readonly property bool shows: slot.item !== null && slot.item.length > 0
    // continuous: room around each widget for its hover highlight; scattered: inside its island
    readonly property real pad: slot.item && slot.item.island ? (slot.scattered ? slot.bar.m.padIsland : slot.bar.m.pad) * slot.item.reveal : 0
    readonly property real natural: slot.shows ? slot.item.length + 2 * slot.pad : 0
    // an expanding spacer, on a bar with room to give
    readonly property bool stretchy: slot.shows && slot.item.expand && slot.bar.spread
    readonly property real along: slot.natural + (slot.stretchy && slot.lane?.grows ? slot.lane.extra : 0)

    visible: slot.shows
    width: slot.vertical ? slot.bar.thickness : slot.along
    height: slot.vertical ? slot.along : slot.bar.thickness

    // a removed widget keeps its last settings until it's gone
    onEntryChanged: if (slot.entry && slot.item) slot.item.entry = slot.entry

    Component.onCompleted: slot.lane.add(slot)
    Component.onDestruction: {
        // its popup goes with it
        if (slot.item && slot.bar && slot.bar.popupOwner === slot.item) slot.bar.closePopup()
        slot.lane?.remove(slot)
    }

    Loader {
        anchors.fill: parent
        active: slot.scattered && slot.item !== null && slot.item.island
        sourceComponent: slot.bar.island
    }

    BarCell {
        visible: slot.item !== null && slot.item.interactive && slot.item.hovered
        anchors.fill: parent
        anchors.margins: slot.bar.m.inset
        bar: slot.bar
        hovered: true
    }

    Loader {
        id: loader
        x: slot.vertical ? 0 : slot.pad
        y: slot.vertical ? slot.pad : 0
        width: slot.vertical ? parent.width : parent.width - 2 * slot.pad
        height: slot.vertical ? parent.height - 2 * slot.pad : parent.height
        // made with its bar, settings and section already set, so its first bindings see them
        readonly property string file: slot.info ? Qt.resolvedUrl("widgets/" + slot.info.file + ".qml") : ""
        function make(): void {
            if (loader.file === "") loader.source = ""
            else loader.setSource(loader.file, { bar: slot.bar, entry: slot.entry, inScattered: slot.scattered })
        }
        onFileChanged: loader.make()
        Component.onCompleted: loader.make()
    }
    Binding {
        when: loader.item !== null
        target: loader.item
        property: "inScattered"
        value: slot.scattered
    }
}
