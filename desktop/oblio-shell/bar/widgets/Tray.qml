// SPDX-License-Identifier: GPL-3.0-or-later
// Status icons of apps running in the background (StatusNotifierItem). Left click: the app's
// action (or its menu), right click: its menu, middle click: its second action.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell.Widgets
import Quickshell.Services.SystemTray
import qs.bar
import qs.bar.parts

BarWidget {
    id: w

    interactive: false
    length: SystemTray.items.values.length > 0 ? row.length : 0

    BarFlow {
        id: row
        anchors.centerIn: parent
        vertical: w.vertical
        spacing: w.opt("spacing")

        Repeater {
            model: SystemTray.items

            Item {
                id: slot
                required property SystemTrayItem modelData
                width: w.m.cell
                height: width

                function menu(): void {
                    // next to the icon, on the screen's side of the bar
                    const p = slot.mapToItem(null, w.bar.edge === "left" ? slot.width + 6 : 0,
                                             w.bar.edge === "top" ? slot.height + 6 : 0)
                    slot.modelData.display(w.bar.window, p.x, p.y)
                }

                BarCell {
                    anchors.fill: parent
                    bar: w.bar
                    hovered: area.containsMouse
                }
                IconImage {
                    anchors.centerIn: parent
                    implicitSize: w.m.icon
                    source: slot.modelData.icon
                }
                MouseArea {
                    id: area
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: e => {
                        const item = slot.modelData
                        if (e.button === Qt.MiddleButton) item.secondaryActivate()
                        else if (e.button === Qt.RightButton || item.onlyMenu) { if (item.hasMenu) slot.menu() }
                        else item.activate()
                    }
                    onWheel: e => slot.modelData.scroll(e.angleDelta.y / 120, false)
                }
            }
        }
    }
}
