// SPDX-License-Identifier: GPL-3.0-or-later
// What every bar widget (bar/widgets/) is: content as long as `length` along the bar (0 hides
// it), as thick as the bar. On a side bar (vertical) the widget lays itself out in a column. Every
// size comes from m, the bar's one scale (BarWidgets.metrics); icons are Glyphs in an m.icon square.
// The bar adds the padding, the hover highlight and, when scattered, its island.
// A widget with a popup opens it on a left click; a right click opens the bar's menu unless the
// widget handles it (handlesRightClick).
import QtQuick
import qs.services

Item {
    id: w

    required property Bar bar           // the Bar it sits on
    required property var entry         // var: its settings, { uid, type, ...options }
    property real length: 0             // along the bar
    property bool island: true          // its own island when the bar is scattered
    property bool interactive: true     // hover highlight and clicks (scrolling works either way)
    property bool expand: false         // spacers: take the lane's free space
    property real reveal: 1             // 0..1: how much of it is out (with its padding), for widgets that come and go
    property bool handlesRightClick: false
    property bool inScattered: false    // its section is one island per widget (set by the bar)
    property Component popup: null      // opened by a left click, next to the widget
    property real popupWidth: 300

    signal activated(int button)
    signal scrolled(int steps)          // +1 up, -1 down

    readonly property bool vertical: w.bar ? w.bar.vertical : false
    readonly property real thickness: w.bar ? w.bar.thickness : 32
    readonly property var m: BarWidgets.metrics(w.thickness)   // var: the metrics map
    readonly property bool hovered: hover.hovered
    readonly property bool popupOpen: w.bar !== null && w.bar.popupOwner === w
    function opt(key: string): var { return BarWidgets.option(w.entry, key) }
    function openPopup(): void { if (w.bar && w.popup) w.bar.openPopup(w, w.popup, w.popupWidth) }

    implicitWidth: w.vertical ? w.thickness : w.length
    implicitHeight: w.vertical ? w.length : w.thickness

    HoverHandler { id: hover; enabled: w.interactive }

    MouseArea {
        id: area
        anchors.fill: parent
        acceptedButtons: w.interactive ? Qt.LeftButton | Qt.MiddleButton | Qt.RightButton : Qt.NoButton
        cursorShape: w.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
        property real wheel: 0
        onClicked: m => {
            if (m.button === Qt.LeftButton && w.popup) w.openPopup()
            else if (m.button === Qt.RightButton && !w.handlesRightClick && w.bar) w.bar.openMenu(area, m.x, m.y)
            else w.activated(m.button)
        }
        onWheel: e => {
            area.wheel += e.angleDelta.y
            while (Math.abs(area.wheel) >= 120) {
                w.scrolled(area.wheel > 0 ? 1 : -1)
                area.wheel -= area.wheel > 0 ? 120 : -120
            }
        }
    }
}
