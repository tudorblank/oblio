// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop's picture on one screen, under every window; a new one fades in over the old.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import qs.services

PanelWindow {
    id: win

    anchors { top: true; bottom: true; left: true; right: true }
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.layer: WlrLayer.Background
    WlrLayershell.namespace: "oblio-wallpaper"
    color: Theme.background

    // ShellScreen: qmllint can't see the members of PanelWindow.screen's type
    readonly property ShellScreen shellScreen: win.screen
    readonly property string source: Paths.toUrl(Wallpaper.desktop)
    onSourceChanged: {
        fade.stop()
        next.opacity = 0
        next.source = win.source
        if (!win.source) shown.source = ""
    }

    component Picture: Image {
        anchors.fill: parent
        fillMode: Image.PreserveAspectCrop
        sourceSize: Qt.size(win.shellScreen.width, win.shellScreen.height)
        asynchronous: true
    }

    Picture { id: shown; Component.onCompleted: shown.source = win.source }

    Picture {
        id: next
        opacity: 0
        onStatusChanged: if (next.status === Image.Ready && next.source !== shown.source) fade.restart()
    }

    // the new picture stays on top until the next change; the one under it catches up meanwhile
    SequentialAnimation {
        id: fade
        NumberAnimation { target: next; property: "opacity"; to: 1; duration: Theme.ms(450); easing.type: Easing.InOutCubic }
        ScriptAction { script: shown.source = next.source }
    }
}
