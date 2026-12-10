// SPDX-License-Identifier: GPL-3.0-or-later
// The bell: the notification history (services/Notifications.qml), with the unread count if its
// option says so, and Do Not Disturb. Opening it (NotificationsPopup) marks them read.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.bar
import qs.bar.parts
import qs.bar.popups

BarWidget {
    id: w

    onPopupOpenChanged: if (popupOpen) Notifications.markRead()

    length: row.length
    popup: panel
    popupWidth: Theme.popupWidthL
    onActivated: b => { if (b === Qt.MiddleButton) Notifications.setDnd(!Notifications.dnd) }

    IconValue {
        id: row
        widget: w
        icon: Notifications.dnd ? Icons.bellOff : Notifications.unread > 0 ? Icons.bellUnread : Icons.bell
        value: Notifications.unread > 0 ? String(Notifications.unread) : ""
        showValue: w.opt("count")
        color: Notifications.unread > 0 && !Notifications.dnd ? Theme.accentText : Theme.text
    }

    Component {
        id: panel
        NotificationsPopup {}
    }
}
