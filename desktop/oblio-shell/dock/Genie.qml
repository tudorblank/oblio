// SPDX-License-Identifier: GPL-3.0-or-later
// Windows flying into and out of the dock: the drawing half of minimize and restore
// (services/Windows.qml says who does what). A live picture of the window, over everything,
// between where the window is and its app's icon. The side across the dock gathers in a little
// ahead of the move towards it: a light magic lamp.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import Quickshell.Widgets
import qs.services
import qs.dock

Scope {
    id: fx

    required property Dock dock
    readonly property ShellScreen screen: fx.dock.screen
    readonly property bool sideways: fx.dock.vertical

    ListModel { id: flights }
    readonly property bool flying: flights.count > 0

    function onScreen(r: rect): bool {
        const s = fx.screen, cx = r.x + r.width / 2, cy = r.y + r.height / 2
        return cx >= s.x && cx < s.x + s.width && cy >= s.y && cy < s.y + s.height
    }
    function start(kind: string, address: string, r: rect, active: bool, deadline: int): void {
        if (!fx.onScreen(r)) return
        for (let i = flights.count - 1; i >= 0; i--)
            if (flights.get(i).address === address) flights.remove(i)
        const icon = fx.dock.iconRect(address)
        flights.append({
            kind: kind, address: address, active: active, deadline: deadline,
            wx: r.x - fx.screen.x, wy: r.y - fx.screen.y, ww: r.width, wh: r.height,
            ix: icon.x, iy: icon.y, iw: icon.width, ih: icon.height,
        })
    }

    Connections {
        target: Windows
        function onLeaving(address: string, from: rect, active: bool, deadline: int): void { fx.start("out", address, from, active, deadline) }
        function onArriving(address: string, to: rect, deadline: int): void { fx.start("in", address, to, true, deadline) }
    }

    // always mapped, as an empty 1x1 surface while nothing flies: Hyprland fades in every layer
    // that appears (its no_anim rule doesn't stop that), which would show the picture half
    // transparent over the window; growing an existing surface has no fade
    PanelWindow {
        id: win
        readonly property bool flying: flights.count > 0
        readonly property bool ready: win.flying && win.width === fx.screen.width && win.height === fx.screen.height
        screen: fx.screen
        anchors { top: true; left: true }
        implicitWidth: win.flying ? fx.screen.width : 1
        implicitHeight: win.flying ? fx.screen.height : 1
        exclusionMode: ExclusionMode.Ignore
        color: "transparent"
        mask: Region {}
        WlrLayershell.layer: WlrLayer.Top
        WlrLayershell.namespace: "oblio-fx"

        Repeater {
            model: flights

            Item {
                id: flight
                required property int index
                required property string kind
                required property string address
                required property bool active
                required property int deadline
                required property real wx
                required property real wy
                required property real ww
                required property real wh
                required property real ix
                required property real iy
                required property real iw
                required property real ih

                readonly property HyprlandToplevel toplevel: Windows.toplevel(flight.address)
                // the picture is on screen, at full size (or there won't be one)
                readonly property bool shown: (shot.hasContent || noPicture.fired) && win.ready
                property bool reported: false

                // 0: where the window is, 1: in the icon
                property real p: flight.kind === "out" ? 0 : 1
                function ease(t: real): real { t = Math.max(0, Math.min(1, t)); return t < 0.5 ? 4 * t * t * t : 1 - Math.pow(-2 * t + 2, 3) / 2 }
                function lerp(a: real, b: real, t: real): real { return a + (b - a) * t }
                readonly property real across: flight.ease(flight.p / 0.85)
                readonly property real toward: flight.ease((flight.p - 0.08) / 0.92)
                readonly property real cx: flight.lerp(flight.wx + flight.ww / 2, flight.ix + flight.iw / 2, fx.sideways ? flight.toward : flight.across)
                readonly property real cy: flight.lerp(flight.wy + flight.wh / 2, flight.iy + flight.ih / 2, fx.sideways ? flight.across : flight.toward)
                readonly property real w: flight.lerp(flight.ww, flight.iw, fx.sideways ? flight.toward : flight.across)
                readonly property real h: flight.lerp(flight.wh, flight.ih, fx.sideways ? flight.across : flight.toward)

                x: Math.round(flight.cx - flight.w / 2)
                y: Math.round(flight.cy - flight.h / 2)
                width: Math.max(1, Math.round(flight.w))
                height: Math.max(1, Math.round(flight.h))
                // as see-through as the window (its style); fades as it reaches the icon, so it ends
                // inside it, not on top of it
                opacity: Styles.appOpacity(Windows.appId(flight.toplevel)) * (flight.p < 0.7 ? 1 : 1 - (flight.p - 0.7) / 0.3)

                // once the picture is up, the next frame on screen has it: then tell Lua; it answers with go.
                // A frame is asked for, in case nothing else changes (no picture)
                onShownChanged: if (flight.shown && flight.Window.window) flight.Window.window.update()
                Connections {
                    target: flight.shown && !flight.reported ? flight.Window.window : null
                    function onFrameSwapped(): void {
                        if (flight.reported) return
                        flight.reported = true
                        Windows.ready(flight.address, flight.kind)
                    }
                }
                // Lua finishes a flight long before this (windows/fx.lua); a picture never outlives it
                Timer {
                    running: true
                    interval: Math.max(1, flight.deadline)
                    onTriggered: flights.remove(flight.index)
                }
                Connections {
                    target: Windows
                    function onGoing(address: string, duration: int): void {
                        if (address !== flight.address) return
                        run.duration = duration
                        run.start()
                    }
                    function onDropped(address: string): void { if (address === flight.address) flights.remove(flight.index) }
                }
                // a window that gives no picture (yet) flies as its border only, after this long
                Timer {
                    id: noPicture
                    property bool fired: false
                    running: true
                    interval: 250
                    onTriggered: noPicture.fired = true
                }

                NumberAnimation {
                    id: run
                    target: flight
                    property: "p"
                    to: flight.kind === "out" ? 1 : 0
                    easing.type: Easing.Linear
                    onFinished: {
                        Windows.done(flight.address, flight.kind)
                        // arriving: the picture, a live copy exactly over the window that takes no
                        // clicks, stays until Lua drops it (the window fades in under it)
                        if (flight.kind === "out") flights.remove(flight.index)
                    }
                }

                // the picture at the window's own size, where it fills exactly, then stretched to the
                // flight's shape (a capture keeps its proportions inside a differently shaped box)
                Item {
                    width: flight.ww
                    height: flight.wh
                    transform: Scale { xScale: flight.w / flight.ww; yScale: flight.h / flight.wh }

                    // the window's border, as Hyprland draws it around the content
                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: -Settings.opts.borderSize
                        radius: Settings.opts.rounding + Settings.opts.borderSize
                        color: "transparent"
                        border.width: Settings.opts.borderSize
                        border.color: flight.active ? Theme.windowBorderActive : Theme.windowBorderInactive
                    }

                    ClippingRectangle {
                        anchors.fill: parent
                        radius: Settings.opts.rounding
                        color: "transparent"

                        ScreencopyView {
                            id: shot
                            anchors.fill: parent
                            captureSource: flight.toplevel?.wayland ?? null
                            live: true
                        }
                    }
                }
            }
        }
    }
}
