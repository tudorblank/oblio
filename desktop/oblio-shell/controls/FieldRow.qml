// SPDX-License-Identifier: GPL-3.0-or-later
// A label and a text field taking the rest of the line; edited(value) on Enter or leaving it.
import QtQuick
import qs.services

Item {
    id: row

    required property string text
    required property string value
    property string placeholder: ""
    property int role: Label.Small
    signal edited(string value)

    width: parent ? parent.width : 0
    height: Theme.controlHeight

    Label {
        id: label
        anchors.verticalCenter: parent.verticalCenter
        role: row.role
        text: row.text
    }
    TextBox {
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - label.width - 16
        value: row.value
        placeholder: row.placeholder
        onEdited: v => row.edited(v)
    }
}
