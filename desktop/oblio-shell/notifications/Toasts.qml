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

    // the cards: what Notifications shows, and after it goes there, the ones still folding away
    property var rows: []               // var: entries (services/Notifications.qml), newest first
    // which fold as they go: every one, or only those whose time ran out or that × closed (or a click
    // with nothing to run). One its app closed, or clicked to run its action, is gone at once
    readonly property bool foldAll: false
    property list<string> folds: []
    function fold(key: string): void { if (!win.folds.includes(key)) win.folds = win.folds.concat([key]) }
    function folded(key: string): void {
        win.folds = win.folds.filter(k => k !== key)
        win.rows = win.rows.filter(e => e.key !== key)
    }
    function shown(key: string): bool { return Notifications.toasts.some(e => e.key === key) }
    function update(): void {
        const now = Notifications.toasts
        win.folds = win.folds.filter(k => !win.shown(k))
        const added = now.filter(e => !win.rows.some(r => r.key === e.key))
        const kept = win.rows.map(r => now.find(e => e.key === r.key) ?? r)
        win.rows = added.concat(kept.filter(r => win.foldAll || win.folds.includes(r.key) || win.shown(r.key)))
    }
    Connections {
        target: Notifications
        function onToastsChanged(): void { win.update() }
        function onExpired(key: string): void { win.fold(key) }
    }
    Component.onCompleted: win.update()

    // they stay on the screen they came on (another if it goes away)
    property string home: ""
    function screenNamed(name: string): ShellScreen { return Quickshell.screens.find(s => s.name === name) ?? null }
    readonly property string focused: Hyprland.focusedMonitor?.name ?? ""
    screen: win.screenNamed(win.home) ?? win.screenNamed(win.focused) ?? Quickshell.screens[0]
    visible: false
    readonly property bool needed: win.rows.length > 0
    onNeededChanged: {
        if (win.needed) win.home = win.focused
        win.visible = win.needed
    }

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
            model: ScriptModel { values: win.rows; objectProp: "key" }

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
                readonly property bool leaving: !win.shown(toast.key)
                function close(): void {
                    const key = toast.key     // a local first: closing it can remove this card
                    win.fold(key)
                    Notifications.hideToast(key, "dismissed")
                }
                width: list.width
                height: toast.leaving ? 0 : card.height
                clip: toast.leaving
                opacity: toast.leaving ? 0 : 1

                Behavior on height { Anim {} }
                Behavior on opacity { Anim {} }
                Timer {
                    running: toast.leaving
                    interval: Theme.motionNormal
                    onTriggered: { const key = toast.key; win.folded(key) }
                }

                NotificationCard {
                    id: card
                    width: toast.width
                    entry: toast.modelData
                    remaining: toast.modelData.critical ? -1 : toast.part
                    leaving: toast.leaving
                    onHoveredChanged: Notifications.hold(toast.key, card.hovered)
                    onClosed: toast.close()
                    onSeen: toast.close()

                    NumberAnimation on opacity { from: 0; to: 1; duration: Theme.ms(180); easing.type: Easing.OutCubic }
                }
            }
        }
    }
}
