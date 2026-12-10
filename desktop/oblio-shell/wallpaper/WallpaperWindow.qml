// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop's picture on one screen, under every window; a new one fades in over the old. Two
// Pictures take turns: `front` is the one shown, `back` loads the next one, fades in over it and
// becomes the front; the old one lets its picture go. A change during a fade waits for its end.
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
    // the last size while the screen goes away (null then): another one would load the picture again
    property size room: Qt.size(0, 0)
    Binding {
        target: win
        property: "room"
        value: Qt.size(win.shellScreen?.width ?? 0, win.shellScreen?.height ?? 0)
        when: win.shellScreen !== null
        restoreMode: Binding.RestoreNone
    }

    property Picture front: one
    readonly property Picture back: win.front === one ? two : one

    function change(): void {
        const url = Paths.toUrl(Wallpaper.desktop)
        if (url === "") {
            fade.stop()
            win.back.opacity = 0
            win.front.url = win.back.url = ""
        } else if (!fade.running) {
            win.back.url = url === win.front.url ? "" : url
        }
    }
    Component.onCompleted: win.front.url = Paths.toUrl(Wallpaper.desktop)
    Connections {
        target: Wallpaper
        function onDesktopChanged(): void { win.change() }
    }

    component Picture: Image {
        id: picture
        property string url: ""
        anchors.fill: parent
        z: win.front === picture ? 0 : 1
        source: picture.url
        fillMode: Image.PreserveAspectCrop
        sourceSize: win.room
        asynchronous: true
        onStatusChanged: if (picture.status === Image.Ready && win.back === picture && !fade.running) fade.start()
    }
    Picture { id: one }
    Picture { id: two; opacity: 0 }

    NumberAnimation {
        id: fade
        target: win.back
        property: "opacity"
        to: 1
        duration: Theme.ms(450)
        easing.type: Easing.InOutCubic
        onFinished: {
            const old = win.front
            old.opacity = 0
            old.url = ""
            win.front = win.back
            win.change()
        }
    }
}
