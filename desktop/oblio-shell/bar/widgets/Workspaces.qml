// SPDX-License-Identifier: GPL-3.0-or-later
// This screen's workspaces: the first few always, more when they're in use. Click to go there,
// scroll to move through them.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import qs.services
import qs.bar
import qs.bar.parts

BarWidget {
    id: w

    readonly property HyprlandMonitor monitor: w.bar.monitor
    readonly property int active: w.monitor && w.monitor.activeWorkspace ? w.monitor.activeWorkspace.id : 1
    // this screen's: other monitors' windows don't make a pill look busy here
    // var: a JS array of HyprlandWorkspace
    readonly property var used: Hyprland.workspaces.values.filter(ws => ws.id > 0 && (!w.monitor || ws.monitor === w.monitor))
    readonly property int last: Math.max(w.opt("count"), w.active, ...w.used.map(ws => ws.id))
    readonly property bool numbers: w.opt("style") === "numbers"
    // var: a JS array of ids
    readonly property var busy: w.used.filter(ws => ws.toplevels.values.length > 0).map(ws => ws.id)
    // target: a workspace number or a relative one like "m+1"
    function go(target: var): void { Hypr.dsp("focus", { workspace: target }) }

    interactive: false
    onScrolled: s => w.go(s > 0 ? "m-1" : "m+1")
    length: row.length

    // pills along the bar: a row, or a column on a side bar
    BarFlow {
        id: row
        anchors.centerIn: parent
        vertical: w.vertical
        horizontalItemAlignment: Grid.AlignHCenter
        verticalItemAlignment: Grid.AlignVCenter
        spacing: w.numbers ? 0 : w.m.gap

        Repeater {
            // keyed by number, so the pills that stay keep moving when one comes or goes
            model: ScriptModel { values: Array.from({ length: w.last }, (_, i) => i + 1) }

            Item {
                id: ws
                required property int modelData
                readonly property int number: ws.modelData
                readonly property bool current: ws.number === w.active
                readonly property bool occupied: w.busy.includes(ws.number)
                // the current one is a longer pill along the bar
                readonly property real along: w.numbers ? w.m.cell : ws.current ? w.m.pill : w.m.dot
                readonly property real across: w.numbers ? w.m.cell : w.m.dot
                width: w.vertical ? ws.across : ws.along
                height: w.vertical ? ws.along : ws.across

                Behavior on width { NumberAnimation { duration: Theme.ms(200); easing.type: Easing.OutCubic } }
                Behavior on height { NumberAnimation { duration: Theme.ms(200); easing.type: Easing.OutCubic } }

                Rectangle {
                    anchors.fill: parent
                    radius: Math.min(width, height) / 2
                    color: ws.current ? Theme.accent
                         : w.numbers ? (area.containsMouse ? Theme.hover : "transparent")
                         : Theme.tint(Theme.text, ws.occupied ? (area.containsMouse ? 0.75 : 0.55) : (area.containsMouse ? 0.4 : 0.2))
                    Behavior on color { ColorAnimation { duration: Theme.ms(160) } }
                }

                Text {
                    visible: w.numbers
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: ws.number
                    color: ws.current ? Theme.accentFg : Theme.text
                    opacity: ws.current || ws.occupied ? 1 : 0.45
                    font.family: Theme.fontUi
                    font.pixelSize: w.m.text
                    font.weight: ws.current ? Font.Bold : Font.Medium
                    font.features: { "tnum": 1 }
                }

                MouseArea {
                    id: area
                    anchors.fill: parent
                    anchors.margins: w.numbers ? 0 : -4
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: w.go(ws.number)
                }
            }
        }
    }
}
