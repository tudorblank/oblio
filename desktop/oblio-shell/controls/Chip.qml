// SPDX-License-Identifier: GPL-3.0-or-later
// A pill naming something: a glyph or a picture, then its name; `removable` adds a × at the end
// (removed()). `lit` shows the glyph in the accent. Children go on top (a drag area), the × above them.
import QtQuick
import qs.services

Rectangle {
    id: chip

    property string glyph: ""
    property string image: ""
    required property string text
    property bool lit: false
    property bool removable: false
    // room after the name: the × and its margins, or a plain end
    property real trailing: chip.removable ? removeButton.width + 11 : 12
    signal removed()

    width: label.x + label.implicitWidth + chip.trailing
    height: Theme.controlHeight
    radius: height / 2
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline

    Row {
        id: label
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        spacing: 7
        Text {
            visible: chip.glyph !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: chip.glyph
            color: chip.lit ? Theme.accentText : Theme.subtext
            font.family: Theme.iconFont
            font.pixelSize: 13
        }
        Image {
            visible: chip.image !== ""
            anchors.verticalCenter: parent.verticalCenter
            width: 16
            height: 16
            source: chip.image
            sourceSize: Qt.size(32, 32)
            asynchronous: true
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            role: Label.Small
            text: chip.text
            font.weight: Font.Medium
        }
    }

    Rectangle {
        id: removeButton
        visible: chip.removable
        z: 1
        anchors.right: parent.right
        anchors.rightMargin: 5
        anchors.verticalCenter: parent.verticalCenter
        width: parent.height - 10
        height: width
        radius: width / 2
        color: removeArea.containsMouse ? Theme.tint(Theme.danger, 0.18) : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.ms(120) } }
        Text {
            anchors.centerIn: parent
            text: Icons.close
            color: removeArea.containsMouse ? Theme.danger : Theme.subtext
            font.family: Theme.iconFont
            font.pixelSize: 12
        }
        MouseArea {
            id: removeArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: chip.removed()
        }
    }
}
