// SPDX-License-Identifier: GPL-3.0-or-later
// Items one after another along the bar: a row, or a column on a side bar.
import QtQuick

Grid {
    id: line

    required property bool vertical
    readonly property real length: line.vertical ? line.implicitHeight : line.implicitWidth

    rows: line.vertical ? -1 : 1
    columns: line.vertical ? 1 : -1
    flow: line.vertical ? Grid.TopToBottom : Grid.LeftToRight
}
