// SPDX-License-Identifier: GPL-3.0-or-later
// A choice shown as a picture: a frame holding the preview (its children), the label under it;
// the selected one has an accent frame. clicked() picks it.
import QtQuick
import qs.services

Item {
    id: tile

    required property string label
    property bool selected: false
    property real frameHeight: 76
    property real frameRadius: 10
    property color frameColor: Theme.card
    property bool clipPreview: false
    default property alias preview: frame.data
    signal clicked()

    Rectangle {
        id: frame
        width: parent.width
        height: tile.frameHeight
        radius: tile.frameRadius
        color: tile.frameColor
        border.width: tile.selected ? 2 : 1
        border.color: tile.selected ? Theme.accent : Theme.hairline
        clip: tile.clipPreview
    }
    Label {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        role: Label.Small
        subtle: !tile.selected
        text: tile.label
        font.weight: tile.selected ? Font.DemiBold : Font.Normal
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: tile.clicked()
    }
}
