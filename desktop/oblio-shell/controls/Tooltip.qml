// SPDX-License-Identifier: GPL-3.0-or-later
// A tooltip: a line or two of text on a small card (Theme.popup: readable over anything, even what
// shares its layer), shown once the pointer has rested on its target for a moment (hovered), gone
// as soon as it leaves. Place it next to the target.
import QtQuick
import qs.services

Rectangle {
    id: tip

    required property string text
    property bool hovered: false
    property real maxWidth: 320
    property bool open: false

    radius: Theme.inner(label.x)
    color: Theme.popup
    border.width: 1
    border.color: Theme.hairline
    width: Math.min(label.implicitWidth, maxWidth - 2 * label.x) + 2 * label.x
    height: label.implicitHeight + 2 * label.y
    visible: opacity > 0
    opacity: open ? 1 : 0
    Behavior on opacity { Anim { duration: Theme.motionQuick } }

    onHoveredChanged: open = false
    Timer {
        running: tip.hovered && !tip.open
        interval: 600
        onTriggered: tip.open = true
    }

    Text {
        id: label
        x: 10
        y: 5
        width: Math.min(implicitWidth, tip.maxWidth - 2 * x)
        textFormat: Text.PlainText
        text: tip.text
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        color: Theme.text
        font.family: Theme.fontUi
        font.pixelSize: Theme.textLabel
    }
}
