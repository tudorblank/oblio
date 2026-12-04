// SPDX-License-Identifier: GPL-3.0-or-later
// Picks an edge panel's shape from small previews, drawn with the panel's own Surface in its tint.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.controls
import qs.edges

Row {
    id: picker

    property string edge: "bottom"
    property string value
    property real roundness: 65
    property color tint: Theme.solid
    signal picked(string value)

    spacing: 14

    Repeater {
        model: [
            { value: "floating", label: "Floating" },
            { value: "attached", label: "Attached" },
            { value: "full", label: picker.edge === "left" || picker.edge === "right" ? "Full height" : "Full width" },
        ]

        PreviewTile {
            id: tile
            required property var modelData
            readonly property bool vertical: picker.edge === "left" || picker.edge === "right"
            selected: modelData.value === picker.value
            label: modelData.label
            width: 132
            height: 104
            frameHeight: 76
            frameRadius: 10
            frameColor: Theme.dark ? "#101013" : "#e4e4e8"
            clipPreview: true
            onClicked: picker.picked(tile.modelData.value)

            // the panel in miniature: same shapes, scaled down
            Surface {
                readonly property real thickness: 9
                readonly property real gap: tile.modelData.value === "floating" ? 5 : 0
                readonly property real fil: tile.modelData.value === "attached" ? radius : 0
                readonly property real len: tile.modelData.value === "full"
                    ? (tile.vertical ? tile.frameHeight : tile.width)
                    : (tile.vertical ? tile.frameHeight * 0.5 : tile.width * 0.42) + 2 * fil
                edge: picker.edge
                shape: tile.modelData.value
                fill: Qt.rgba(picker.tint.r, picker.tint.g, picker.tint.b, 0.85)
                line: Theme.border
                radius: Theme.rounded(picker.roundness, thickness)
                fillet: fil
                width: tile.vertical ? thickness : len
                height: tile.vertical ? len : thickness
                x: !tile.vertical ? (tile.width - width) / 2
                   : picker.edge === "left" ? gap : tile.width - gap - width
                y: tile.vertical ? (tile.frameHeight - height) / 2
                   : picker.edge === "top" ? gap : tile.frameHeight - gap - height
            }
        }
    }
}
