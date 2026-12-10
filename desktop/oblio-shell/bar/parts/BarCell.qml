// SPDX-License-Identifier: GPL-3.0-or-later
// The highlight under the pointer on the bar: a widget's, a tray icon's. As round as the bar.
import QtQuick
import qs.services
import qs.bar

Rectangle {
    id: cell

    required property Bar bar
    property bool hovered: false

    radius: cell.bar.rounded(cell.height)
    color: cell.hovered ? Theme.hover : "transparent"
}
