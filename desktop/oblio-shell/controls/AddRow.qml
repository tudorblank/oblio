// SPDX-License-Identifier: GPL-3.0-or-later
// A row that adds something new at the end of a list: + and a title. framed: its own outlined
// card; else it sits inside a group and lights up inset from the group's edges.
import QtQuick
import qs.services

Item {
    id: row

    required property string text
    property bool framed: true
    signal clicked()

    width: parent ? parent.width : 0
    height: Theme.controlHeight + 16

    Rectangle {
        anchors.fill: parent
        anchors.margins: row.framed ? 0 : 4
        radius: row.framed ? Theme.groupRadius : Theme.groupRadius - 4
        color: area.containsMouse ? Theme.hover : "transparent"
        border.width: row.framed ? 1 : 0
        border.color: Theme.hairline
    }
    Row {
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        PlusMark { anchors.verticalCenter: parent.verticalCenter; width: 12; height: 12; color: Theme.subtext }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            role: Label.Title
            text: row.text
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.clicked()
    }
}
