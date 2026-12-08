// SPDX-License-Identifier: GPL-3.0-or-later
// Who needs a service's live data right now: the one demand pattern. A widget holds while it shows
// something, releases when it stops (or is destroyed); holding or releasing twice changes nothing.
// The service polls or listens only while `active`. Not a singleton: one per service.
import QtQuick

QtObject {
    id: root

    // any QML objects (widgets, popups), compared by identity
    property list<QtObject> holders: []
    readonly property bool active: holders.length > 0

    function hold(who: QtObject): void { if (!root.holders.includes(who)) root.holders = root.holders.concat([who]) }
    function release(who: QtObject): void { if (root.holders.includes(who)) root.holders = root.holders.filter(h => h !== who) }
    function holds(who: QtObject): bool { return root.holders.includes(who) }
    // hold while on, release when off
    function need(who: QtObject, on: bool): void { if (on) root.hold(who); else root.release(who) }
}
