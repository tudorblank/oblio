// SPDX-License-Identifier: GPL-3.0-or-later
// The current app: the focused window's app icon and title, on the screen it's on. A side bar
// shows the icon only.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell.Widgets
import Quickshell.Hyprland
import qs.services
import qs.bar
import qs.bar.parts

BarWidget {
    id: w

    readonly property HyprlandToplevel window: Windows.active
    readonly property HyprlandMonitor monitor: w.bar.monitor
    readonly property bool here: w.window !== null && w.window.workspace !== null && w.monitor !== null
                                 && w.window.workspace === w.monitor.activeWorkspace
    readonly property string title: w.here ? w.window.title : ""
    readonly property string appId: w.here ? Windows.appId(w.window) : ""
    readonly property string iconSource: w.appId ? Apps.appIcon(w.appId, "application-x-executable") : ""
    readonly property bool showIcon: w.opt("icon") || w.vertical
    readonly property bool showTitle: w.opt("title") && !w.vertical

    interactive: false
    length: !w.here ? 0 : w.vertical ? (w.showIcon ? w.m.icon : 0)
        : Math.min((w.showIcon ? w.m.icon : 0) + (w.showIcon && w.showTitle ? w.m.gap : 0)
                   + (w.showTitle ? label.fullLength : 0), w.opt("maxLength"))

    Row {
        anchors.centerIn: parent
        spacing: w.m.gap

        IconImage {
            visible: w.showIcon
            anchors.verticalCenter: parent.verticalCenter
            implicitSize: w.m.icon
            source: w.iconSource
        }
        BarLabel {
            id: label
            visible: w.showTitle
            anchors.verticalCenter: parent.verticalCenter
            maxLength: w.opt("maxLength") - (w.showIcon ? w.m.icon + w.m.gap : 0)
            text: w.title
            opacity: 0.8
            font.pixelSize: w.m.text
        }
    }
}
