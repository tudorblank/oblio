// SPDX-License-Identifier: GPL-3.0-or-later
// A round button with a Nerd Font icon. primary: filled with the accent. danger: something that
// can't be undone: red on hover (with primary: red all the time). highlight shows the hover
// background without the pointer on it (a row being hovered); reach grows the clickable area.
import QtQuick
import qs.services

Rectangle {
    id: b

    property string icon
    property int size: 34
    property int iconSize: Math.round(b.size * 0.5)
    property color iconColor: Theme.text
    property bool primary: false
    property bool danger: false
    property bool highlight: false
    property real reach: 0
    signal clicked()

    // TODO(Theme): dangerFill and onDanger tokens
    readonly property color dangerFill: "#e5484d"
    readonly property bool hovered: area.containsMouse

    width: size
    height: size
    radius: size / 2
    opacity: enabled ? 1 : Theme.disabledOpacity
    color: b.primary ? (b.danger ? (b.hovered ? Qt.lighter(b.dangerFill, 1.12) : b.dangerFill) : b.hovered ? Theme.accentHover : Theme.accent)
         : b.danger && b.hovered ? b.dangerFill
         : b.hovered || b.highlight ? Theme.hover : "transparent"

    Behavior on color { ColorAnimation { duration: Theme.ms(120) } }

    Text {
        anchors.centerIn: parent
        text: b.icon
        color: b.danger && (b.primary || b.hovered) ? "white" : b.primary ? Theme.accentFg : b.iconColor
        font.family: Theme.iconFont
        font.pixelSize: b.iconSize
    }
    MouseArea {
        id: area
        anchors.fill: parent
        anchors.margins: -b.reach
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: b.clicked()
    }
}
