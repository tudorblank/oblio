// SPDX-License-Identifier: GPL-3.0-or-later
// A menu row: optional icon, text. `inset` is how far the menu's edge is, for the corners. A
// heading is a small caption over the rows after it, lined up with their text, not clickable. In a
// Popover, `popover` closes it before clicked() runs.
import QtQuick
import qs.services

Rectangle {
    id: e

    property string icon: ""
    required property string text
    property bool danger: false
    property bool dim: false
    // keeps the icon's room when there's none, so rows line up in a menu where only some have one
    property bool iconColumn: false
    property bool heading: false
    property real inset: Theme.popupInset
    property Popover popover: null
    signal clicked()

    width: parent ? parent.width : 0
    height: heading ? Theme.popupHeadingHeight : Theme.popupRowHeight
    radius: Theme.inner(inset)
    color: area.containsMouse && !heading ? (danger ? Theme.tint(Theme.danger, 0.14) : Theme.hover) : "transparent"

    Text {
        id: glyph
        visible: e.icon !== "" || e.iconColumn
        anchors.left: parent.left
        anchors.leftMargin: Theme.popupRowInset
        anchors.verticalCenter: parent.verticalCenter
        width: 18
        horizontalAlignment: Text.AlignHCenter
        text: e.icon
        color: e.danger ? Theme.danger : Theme.subtext
        font.family: Theme.iconFont
        font.pixelSize: 15
    }
    Text {
        anchors.left: glyph.visible ? glyph.right : parent.left
        anchors.leftMargin: Theme.popupRowInset
        anchors.right: parent.right
        anchors.rightMargin: Theme.popupRowInset
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: e.heading ? e.text.toUpperCase() : e.text
        elide: Text.ElideRight
        color: e.danger ? Theme.danger : e.heading ? Theme.subtext : Theme.text
        opacity: e.dim ? 0.55 : 1
        font.family: Theme.fontUi
        font.pixelSize: e.heading ? Theme.textCaption : Theme.textBody
        font.weight: e.heading ? Font.DemiBold : Font.Normal
        font.letterSpacing: e.heading ? 0.5 : 0
    }
    MouseArea {
        id: area
        anchors.fill: parent
        enabled: !e.heading
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            if (e.popover) e.popover.close()
            e.clicked()
        }
    }
}
