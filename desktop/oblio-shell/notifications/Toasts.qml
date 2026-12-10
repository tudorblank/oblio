// SPDX-License-Identifier: GPL-3.0-or-later
// New notifications as cards in the corner of the screen that had the focus when the first one came,
// on the bar's side (top or bottom). Each one counts down its time (services/Notifications.qml),
// standing still while the pointer is on it, then folds away; critical ones stay until closed. The
// window keeps one size (the screen's side) and takes the pointer only on the cards: a layer
// resized every frame of a fold is what made closing a card jerky.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import Quickshell.Hyprland
import qs.services
import qs.controls

PanelWindow {
    id: win

    readonly property bool bottom: Settings.opts.barEnabled && Settings.opts.barEdge === "bottom"

    // they stay on the screen they came on (another if it goes away)
    property string home: ""
    function screenNamed(name: string): ShellScreen { return Quickshell.screens.find(s => s.name === name) ?? null }
    readonly property string focused: Hyprland.focusedMonitor?.name ?? ""
    screen: win.screenNamed(win.home) ?? win.screenNamed(win.focused) ?? Quickshell.screens[0]
    visible: false
    readonly property bool needed: Notifications.toasts.length > 0
    function update(): void {
        if (win.needed && !win.visible) win.home = win.focused
        win.visible = win.needed
    }
    onNeededChanged: win.update()
    Component.onCompleted: win.update()

    anchors { top: true; bottom: true; right: true }
    margins { top: 8; bottom: 8; right: 8 }
    exclusionMode: ExclusionMode.Normal
    exclusiveZone: 0
    implicitWidth: 372
    color: "transparent"
    mask: Region { item: list }
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "oblio-notifications"

    // the lines on the cards all move at once, under a pixel at a time: moving them at the screen's
    // rate (165 Hz) took twice the CPU
    Timer {
        id: steps
        interval: 16
        repeat: true
        running: Object.values(Notifications.clocks).some(c => c.since >= 0)
    }
    Column {
        id: list
        width: parent.width
        y: win.bottom ? win.height - height : 0
        spacing: 8

        Repeater {
            model: ScriptModel { values: Notifications.toasts; objectProp: "key" }

            // the card, folding its room away as it goes
            Item {
                id: toast
                required property var modelData   // var: a notification entry map
                readonly property string key: toast.modelData.key
                // how much of its time is left (0..1); as it was while the card folds
                readonly property var clock: Notifications.clocks[toast.key] ?? null   // var: a map, or null
                property real part: 1
                function follow(): void { if (toast.clock) toast.part = Notifications.leftOf(toast.clock) / toast.clock.total }
                onClockChanged: toast.follow()
                Connections {
                    target: steps
                    function onTriggered(): void { toast.follow() }
                }
                readonly property bool leaving: toast.key in Notifications.leaving
                function close(): void { Notifications.leave(toast.key, "dismissed") }
                width: list.width
                height: toast.leaving ? 0 : card.height
                clip: toast.leaving
                opacity: toast.leaving ? 0 : 1

                Behavior on height { Anim {} }
                Behavior on opacity { Anim {} }
                Timer {
                    running: toast.leaving
                    interval: Theme.motionNormal
                    onTriggered: Notifications.folded(toast.key)
                }

                NotificationCard {
                    id: card
                    width: toast.width
                    entry: toast.modelData
                    remaining: toast.modelData.critical ? -1 : toast.part
                    onHoveredChanged: Notifications.hold(toast.key, card.hovered)
                    onClosed: toast.close()
                    onSeen: toast.close()

                    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.ms(180); easing.type: Easing.OutCubic }
                }
            }
        }
    }
}
