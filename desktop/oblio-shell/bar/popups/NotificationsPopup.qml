// SPDX-License-Identifier: GPL-3.0-or-later
// The notification history, newest first, and Do Not Disturb.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.controls
import qs.notifications

Column {
    spacing: 6
    topPadding: 4
    bottomPadding: 4

    Item {
        width: parent.width
        height: 40
        Text {
            x: 10
            anchors.verticalCenter: parent.verticalCenter
            text: "Notifications"
            color: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: Theme.textTitle
            font.weight: Font.DemiBold
        }
        Button {
            visible: Notifications.history.length > 0
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            text: "Clear all"
            onClicked: Notifications.clear()
        }
    }

    ToggleRow {
        height: 36
        inset: 10
        text: "Do Not Disturb"
        checked: Notifications.dnd
        onToggled: v => Notifications.setDnd(v)
    }

    Text {
        visible: Notifications.history.length === 0
        width: parent.width
        topPadding: 18
        bottomPadding: 22
        horizontalAlignment: Text.AlignHCenter
        text: "No notifications"
        color: Theme.subtext
        font.family: Theme.fontUi
        font.pixelSize: Theme.textLabel
    }

    ListView {
        visible: Notifications.history.length > 0
        width: parent.width
        height: Math.min(contentHeight, 460)
        clip: true
        spacing: 6
        boundsBehavior: Flickable.StopAtBounds
        model: ScriptModel { values: Notifications.history; objectProp: "key" }
        delegate: NotificationCard {
            id: card
            required property var modelData   // var: a history entry map
            width: ListView.view.width
            entry: card.modelData
            compact: true
            // a local first: removing it removes this card
            onClosed: { const key = card.modelData.key; Notifications.remove(key) }
        }
    }
}
