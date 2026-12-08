// SPDX-License-Identifier: GPL-3.0-or-later
// A floating pill at the bottom of the Settings panel: a message, a note, its buttons. The panel
// shows one for a page whose edits wait for Apply and one while a change waits to be kept
// (services/SettingsPages.qml: draft); `room` is what it covers, kept free under the page.
import QtQuick
import qs.services

Rectangle {
    id: banner

    property string text
    property string note: ""
    property bool accent: false
    default property alias buttons: row.data
    readonly property real room: height + 2 * anchors.bottomMargin

    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: 18
    width: row.implicitWidth + 32
    height: 50
    radius: height / 2
    color: Theme.popup
    border.width: 1
    border.color: banner.accent ? Theme.tint(Theme.accent, 0.55) : Theme.hairline

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 12
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: banner.text
            color: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: Theme.textBody
            font.weight: Font.Medium
        }
        Text {
            visible: banner.note !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: banner.note
            color: Theme.subtext
            font.family: Theme.fontUi
            font.pixelSize: Theme.textLabel
            font.features: { "tnum": 1 }
        }
    }
}
