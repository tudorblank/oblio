// SPDX-License-Identifier: GPL-3.0-or-later
// One app in the dock: icon, name on hover, and a dot per window on the edge side.
// Follows the dock's edge: grows away from it, names appear on the windows' side.

pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.dock
import qs.controls

Item {
    id: item

    required property string key
    required property Dock dock
    // looked up by key, so this icon lives on while the dock's app list is recomputed (var: { id, pinned, windows })
    readonly property var app: item.dock.apps[item.key] ?? { id: item.key, pinned: false, windows: [] }

    readonly property DesktopEntry entry: Apps.entry(item.app.id)
    readonly property bool running: item.app.windows.length > 0
    readonly property bool active: Windows.active !== null && item.app.windows.includes(Windows.active)
    readonly property bool allMinimized: item.running && item.app.windows.every(t => Windows.isMinimized(t))

    width: item.dock.iconSize
    height: item.dock.iconSize

    readonly property string edge: item.dock.edge
    readonly property bool vertical: item.dock.vertical

    Image {
        id: icon
        anchors.centerIn: parent
        width: item.dock.iconSize
        height: item.dock.iconSize
        sourceSize: Qt.size(item.dock.iconSize * 2, item.dock.iconSize * 2)
        smooth: true
        mipmap: true
        source: Apps.appIcon(item.app.id, "application-x-executable")
        transformOrigin: item.edge === "left" ? Item.Left : item.edge === "right" ? Item.Right
                       : item.edge === "top" ? Item.Top : Item.Bottom
        scale: item.dock.dragging ? 1 : mouse.pressed ? 0.92 : mouse.containsMouse && Settings.opts.dockMagnify ? 1.15 : 1

        Behavior on scale { NumberAnimation { duration: Theme.ms(160); easing.type: Easing.OutCubic } }
    }

    // one dot per window on the edge side of the icon, then a plus past dock.maxDots: accent when
    // the app has focus, soft white in the background, faint when all its windows are minimized.
    // Centered on the icon by its real size, on whole pixels.
    Grid {
        id: dots
        readonly property int count: item.app.windows.length
        readonly property color tint: item.active ? Theme.accentText : Theme.tint(Theme.text, 0.75)
        readonly property int d: item.dock.dot
        // the dots' line keeps its place when the (taller) plus shows up
        readonly property int lineAt: item.dock.dotGap + Math.round(dots.d / 2)
        x: !item.vertical ? Math.round((item.width - dots.width) / 2)
           : item.edge === "left" ? -dots.lineAt - Math.round(dots.width / 2) : item.width + dots.lineAt - Math.round(dots.width / 2)
        y: item.vertical ? Math.round((item.height - dots.height) / 2)
           : item.edge === "top" ? -dots.lineAt - Math.round(dots.height / 2) : item.height + dots.lineAt - Math.round(dots.height / 2)
        rows: item.vertical ? -1 : 1
        columns: item.vertical ? 1 : -1
        flow: item.vertical ? Grid.TopToBottom : Grid.LeftToRight
        spacing: item.dock.dotGap
        horizontalItemAlignment: Grid.AlignHCenter
        verticalItemAlignment: Grid.AlignVCenter
        opacity: item.allMinimized ? 0.35 : 1

        Behavior on opacity { NumberAnimation { duration: Theme.ms(200) } }
        Behavior on x { NumberAnimation { duration: Theme.ms(180); easing.type: Easing.OutCubic } }
        Behavior on y { NumberAnimation { duration: Theme.ms(180); easing.type: Easing.OutCubic } }

        Repeater {
            model: Math.min(dots.count, item.dock.maxDots)

            Rectangle {
                width: dots.d
                height: dots.d
                radius: dots.d / 2
                color: dots.tint

                Behavior on color { ColorAnimation { duration: Theme.ms(200) } }
                NumberAnimation on scale { from: 0.3; to: 1; duration: Theme.ms(220); easing.type: Easing.OutBack }
            }
        }

        // more windows than dots: a small plus, even sizes so it sits centered on the dots' line
        PlusMark {
            visible: dots.count > item.dock.maxDots
            stroke: 2 * Math.max(1, Math.round(dots.d / 6))
            width: 2 * Math.round(dots.d * 0.7)
            height: width
            color: dots.tint
        }
    }

    // app name on the windows' side of the icon
    Rectangle {
        id: nameTag
        readonly property real away: item.dock.pad + (mouse.containsMouse ? 12 : 6)
        x: item.edge === "left" ? parent.width + nameTag.away : item.edge === "right" ? -nameTag.width - nameTag.away : (parent.width - nameTag.width) / 2
        y: item.edge === "bottom" ? -nameTag.height - nameTag.away : item.edge === "top" ? parent.height + nameTag.away : (parent.height - nameTag.height) / 2
        width: label.implicitWidth + 20
        height: label.implicitHeight + 10
        radius: height / 2
        color: Theme.popup
        border.width: 1
        border.color: Theme.border
        opacity: mouse.containsMouse && !mouse.pressed && !item.dock.menuOpen && !item.dock.dragging
                 && item.dock.previewKey !== item.key ? 1 : 0
        visible: opacity > 0

        Behavior on opacity { NumberAnimation { duration: Theme.ms(150) } }
        Behavior on x { NumberAnimation { duration: Theme.ms(150); easing.type: Easing.OutCubic } }
        Behavior on y { NumberAnimation { duration: Theme.ms(150); easing.type: Easing.OutCubic } }

        Text {
            font.family: Theme.fontUi
            id: label
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: item.entry ? item.entry.name : item.app.id
            color: Theme.text
            font.pixelSize: Theme.textLabel
            font.weight: Font.Medium
        }
    }

    DragArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
        threshold: 8
        onContainsMouseChanged: item.dock.hoverIcon(item.key, item, mouse.containsMouse)
        onPressedChanged: if (mouse.pressed) item.dock.pressIcon(item.key)
        Component.onDestruction: item.dock.hoverIcon(item.key, item, false)

        // positions along the dock, and how far into the screen the pointer went past it
        function along(at: point): real { const p = mouse.mapToItem(item.dock.listItem, at.x, at.y); return item.vertical ? p.y : p.x }
        function inward(at: point): real {
            const l = item.dock.listItem, p = mouse.mapToItem(l, at.x, at.y)
            return item.edge === "bottom" ? -p.y : item.edge === "top" ? p.y - l.height
                 : item.edge === "left" ? p.x - l.width : -p.x
        }
        onDragStarted: at => item.dock.startDrag(item.key, icon.source, mouse.along(at))
        onDragMoved: at => item.dock.moveDrag(mouse.along(at))
        // let go well away from the dock, into the screen: nothing changes
        onDropped: at => item.dock.endDrag(mouse.inward(at) > item.dock.iconSize * 1.5)
        onDragCanceled: item.dock.endDrag(true)
        onClicked: event => {
            if (mouse.dragged) return
            if (event.button === Qt.MiddleButton) {
                Apps.launch(item.entry)
            } else if (event.button === Qt.RightButton) {
                item.dock.openMenu(item)
            } else {
                DockApps.activate(item.key)
            }
        }
    }
}
