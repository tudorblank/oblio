// SPDX-License-Identifier: GPL-3.0-or-later
// The list at the end of a popup: as tall as what's in it, up to maxHeight, then it scrolls.
import QtQuick

Flickable {
    id: list

    required property real maxHeight
    property real spacing: 0
    default property alias rows: column.data

    width: parent ? parent.width : 0
    height: Math.min(column.height, Math.max(0, list.maxHeight))
    contentHeight: column.height
    interactive: list.contentHeight > list.height
    clip: list.interactive
    boundsBehavior: Flickable.StopAtBounds

    Column {
        id: column
        width: list.width
        spacing: list.spacing
    }
}
