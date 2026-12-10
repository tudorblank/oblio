// SPDX-License-Identifier: GPL-3.0-or-later
// New notifications as cards in the corner of the focused screen, on the bar's side (top or
// bottom). Each one counts down its time (Notifications.timeout) on a line along its bottom, paused
// while the pointer is on it, then folds away; critical ones stay until closed. The window keeps
// one size (the screen's side) and takes the pointer only on the cards: a layer resized every
// frame of a fold is what made closing a card jerky.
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
    screen: Quickshell.screens.find(s => Hyprland.focusedMonitor && s.name === Hyprland.focusedMonitor.name) ?? Quickshell.screens[0]
    visible: Notifications.toasts.length > 0
    anchors { top: true; bottom: true; right: true }
    margins { top: 8; bottom: 8; right: 8 }
    exclusionMode: ExclusionMode.Normal
    exclusiveZone: 0
    implicitWidth: 372
    color: "transparent"
    mask: Region { item: list }
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "oblio-notifications"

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
                readonly property bool critical: toast.modelData.critical
                property bool leaving: false
                property string reason: "expired"
                function leave(why: string): void { toast.reason = why; toast.leaving = true }
                // the app replaced it: the new text gets its full time again
                readonly property int rev: toast.modelData.rev ?? 0
                onRevChanged: {
                    toast.leaving = false
                    if (!toast.critical) countdown.restart()
                }
                width: list.width
                height: toast.leaving ? 0 : card.height
                clip: toast.leaving
                opacity: toast.leaving ? 0 : 1

                Behavior on height { Anim {} }
                Behavior on opacity { Anim {} }
                // gone from the list once folded (a local first: hiding it removes this toast)
                Timer {
                    running: toast.leaving
                    interval: Theme.motionNormal
                    onTriggered: { const key = toast.modelData.key, why = toast.reason; Notifications.hideToast(key, why) }
                }

                NotificationCard {
                    id: card
                    width: toast.width
                    entry: toast.modelData
                    remaining: toast.critical ? -1 : card.timeLeft
                    property real timeLeft: 1
                    onClosed: toast.leave("dismissed")
                    onSeen: toast.leave("dismissed")

                    NumberAnimation on timeLeft {
                        id: countdown
                        running: !toast.critical
                        paused: running && card.hovered
                        from: 1; to: 0
                        duration: Notifications.timeout(toast.modelData)
                        onFinished: toast.leave("expired")
                    }
                    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.ms(180); easing.type: Easing.OutCubic }
                }
            }
        }
    }
}
