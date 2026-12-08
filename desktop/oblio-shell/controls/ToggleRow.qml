// SPDX-License-Identifier: GPL-3.0-or-later
// A line of text with a switch at its end. Set its height; `inset` is the room on both sides.
import QtQuick

Item {
    id: row

    required property string text
    required property bool checked
    property int role: Label.Body
    property real inset: 0
    signal toggled(bool value)

    width: parent ? parent.width : 0

    Label {
        x: row.inset
        anchors.verticalCenter: parent.verticalCenter
        role: row.role
        text: row.text
    }
    Toggle {
        anchors.right: parent.right
        anchors.rightMargin: row.inset
        anchors.verticalCenter: parent.verticalCenter
        checked: row.checked
        onToggled: v => row.toggled(v)
    }
}
