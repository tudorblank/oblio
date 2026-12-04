// SPDX-License-Identifier: GPL-3.0-or-later
// A round + the size of a chip, to add one; `open` keeps it lit while what it opened is open.
import QtQuick
import qs.services

Rectangle {
    id: add

    property bool open: false
    signal clicked()

    width: Theme.controlHeight
    height: width
    radius: width / 2
    color: area.containsMouse || add.open ? Theme.hover : "transparent"
    border.width: 1
    border.color: Theme.hairline

    PlusMark { anchors.centerIn: parent; width: 12; height: 12; color: Theme.subtext }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: add.clicked()
    }
}
