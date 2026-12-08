// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop-space engine: one panel along a screen edge (the bar, the dock), per screen.
// It owns:
//   space       it reserves exactly what it covers from the edge (its gap + its thickness),
//               nothing towards the windows: tiled windows keep their own outer gap on every side
//   placement   side panels fit between the top and bottom ones (services/Space.qml)
//   shape       floating, attached or full, and roundness (Surface.qml)
//   showing     always | autohide (the edge brings it back) | smart (hides while a window
//               reaches into it), sliding off the edge
// Its settings are Settings.opts.<prefix><Name> (Edge, Shape, Roundness, Length, LengthPercent,
// Mode, Size); its look is the style of the shell part named by its prefix (services/Styles.qml),
// whose rule for the layer "oblio-<prefix>" blurs behind it. The content goes inside as children,
// laid out in contentItem, and says how long it is along the edge (contentLength) for the "fit" length.
//
// Two layer surfaces: the panel itself, which ignores reserved space so it sits exactly at the
// screen's edge, and an invisible 1x1 one that only reserves the space.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import Quickshell.Hyprland
import qs.services
import qs.surfaces

Scope {
    id: root

    required property ShellScreen screen
    property string prefix
    property real contentLength: 0
    property real padding: 12          // between the panel's ends and its content
    property real overflow: 0          // room past the inner face, e.g. for labels (no input there)
    property bool empty: false         // nothing to show: no panel, no space
    property bool forceShown: false    // shown whatever the mode, e.g. while a menu is open
    property bool drawSurface: true    // false: the content draws its own islands
    default property alias content: contentArea.data
    readonly property Item contentItem: contentArea

    // Settings.opts keys by prefix: <prefix>Edge, <prefix>Shape...
    readonly property QtObject o: Settings.opts
    readonly property string edge: root.o[root.prefix + "Edge"]
    readonly property string shape: root.o[root.prefix + "Shape"]
    readonly property string mode: root.o[root.prefix + "Mode"]
    readonly property int thickness: root.o[root.prefix + "Size"]
    readonly property bool vertical: root.edge === "left" || root.edge === "right"
    readonly property bool floating: root.shape === "floating"
    readonly property var look: Styles.look(root.prefix)   // var: { tint, fill, line, lineWidth }

    // a floating island keeps this far from the screen's edges
    readonly property int gap: root.floating ? 8 : 0
    readonly property int extent: root.gap + root.thickness
    readonly property int reserved: root.mode === "always" && !root.empty ? root.extent : 0
    // roundness: 0 square .. 100 fully round ends
    function rounded(thick: real): real { return Theme.rounded(root.o[root.prefix + "Roundness"], thick) }
    readonly property real radius: root.shape === "full" ? 0 : root.rounded(root.thickness)
    readonly property real fillet: root.shape === "attached" ? root.radius : 0
    // its glass (GlassShape): rounded all round floating, square full, attached only away from the edge
    // (var: a radius or [tl, tr, br, bl])
    readonly property var glassRadii: {
        const edge = root.edge
        if (root.shape === "floating") return root.radius
        if (root.shape === "full") return 0
        const r = root.radius
        return edge === "bottom" ? [r, r, 0, 0] : edge === "top" ? [0, 0, r, r] : edge === "left" ? [0, r, r, 0] : [r, 0, 0, r]
    }

    // along the edge: side panels fit between the top and bottom ones
    // (screen is null for a moment while a monitor goes away)
    readonly property real startInset: root.vertical && root.screen ? Space.occupied(root.screen.name, "top") : 0
    readonly property real endInset: root.vertical && root.screen ? Space.occupied(root.screen.name, "bottom") : 0
    readonly property real available: (root.vertical ? root.screen?.height ?? 0 : root.screen?.width ?? 0) - root.startInset - root.endInset
    // fit: just what it holds; fixed: a share of the room between that and the whole edge (0% fits
    // what it holds, 100% spans the edge), so what it holds always fits
    readonly property real fitLength: root.contentLength + 2 * root.padding
    readonly property real length: {
        if (root.shape === "full") return root.available
        const room = root.available - 2 * (root.gap + root.fillet)
        const fit = Math.min(root.fitLength, room)
        const wanted = root.o[root.prefix + "Length"] === "fixed" ? fit + (room - fit) * root.o[root.prefix + "LengthPercent"] / 100 : fit
        return Math.max(root.thickness, wanted)
    }
    readonly property real start: root.startInset + (root.available - root.length) / 2

    property bool hovering: false
    readonly property HyprlandMonitor monitor: Hyprland.monitorFor(root.screen)
    // smart: is a window on this screen's workspace reaching into the panel's band?
    readonly property bool covered: {
        const s = root.screen, m = root.monitor, ex = root.extent
        if (root.mode !== "smart" || !m || !m.activeWorkspace) return false
        let x0, y0, x1, y1
        if (root.vertical) {
            y0 = s.y + root.start; y1 = y0 + root.length
            x0 = root.edge === "left" ? s.x : s.x + s.width - ex; x1 = x0 + ex
        } else {
            x0 = s.x + root.start; x1 = x0 + root.length
            y0 = root.edge === "top" ? s.y : s.y + s.height - ex; y1 = y0 + ex
        }
        for (const t of Hyprland.toplevels.values) {
            if (t.workspace !== m.activeWorkspace) continue
            const w = t.lastIpcObject
            if (!w || !w.at || !w.size) continue
            if (w.at[0] < x1 && w.at[0] + w.size[0] > x0 && w.at[1] < y1 && w.at[1] + w.size[1] > y0) return true
        }
        return false
    }
    readonly property bool shown: !root.empty && (root.mode === "always" || root.hovering || root.forceShown || (root.mode === "smart" && !root.covered))

    readonly property bool watching: root.mode === "smart" && !root.empty
    Component.onCompleted: {
        Space.add(root)
        Hyprland.refreshToplevels()
    }
    Component.onDestruction: {
        Space.remove(root)
    }

    // the panel's window (tray menus open from it), and where an item inside it is in the
    // screen's coordinates (for popovers)
    readonly property PanelWindow window: win
    function screenRect(item: Item): rect {
        const p = item.mapToItem(null, 0, 0)
        const wx = root.edge === "right" ? root.screen.width - win.width : 0
        const wy = root.edge === "bottom" ? root.screen.height - win.height : 0
        return Qt.rect(wx + p.x, wy + p.y, item.width, item.height)
    }
    // the same, where it is once the panel is all the way out (it may be hidden or sliding)
    function shownRect(item: Item): rect {
        const r = root.screenRect(item), d = root.gap - body.depth, edge = root.edge
        return Qt.rect(r.x + (edge === "left" ? d : edge === "right" ? -d : 0),
                       r.y + (edge === "top" ? d : edge === "bottom" ? -d : 0), r.width, r.height)
    }

    // something placed in the panel's window by its distance along the edge and from the edge
    component Placed: Item {
        id: placed
        property real along
        property real depth
        property real len
        property real thick
        x: !root.vertical ? placed.along : root.edge === "left" ? placed.depth : parent.width - placed.depth - placed.thick
        y: root.vertical ? placed.along : root.edge === "top" ? placed.depth : parent.height - placed.depth - placed.thick
        width: root.vertical ? placed.thick : placed.len
        height: root.vertical ? placed.len : placed.thick
    }

    PanelWindow {
        id: win
        screen: root.screen
        anchors {
            top: root.edge !== "bottom"
            bottom: root.edge !== "top"
            left: root.edge !== "right"
            right: root.edge !== "left"
        }
        implicitWidth: root.vertical ? root.extent + root.overflow : 1
        implicitHeight: root.vertical ? 1 : root.extent + root.overflow
        exclusionMode: ExclusionMode.Ignore
        color: "transparent"
        WlrLayershell.namespace: "oblio-" + root.prefix
        mask: Region { item: root.empty ? nothing : root.shown ? band : strip }

        HoverHandler {
            id: hover
            onHoveredChanged: {
                if (hover.hovered) {
                    hideTimer.stop()
                    root.hovering = true
                } else {
                    hideTimer.restart()
                }
            }
        }
        Timer {
            id: hideTimer
            interval: 400
            onTriggered: root.hovering = false
        }

        Item { id: nothing }
        // the panel and the gap to the edge, so the pointer resting on the edge keeps it shown
        Placed { id: band; along: root.start; depth: 0; len: root.length; thick: root.extent }
        // a thin strip on the edge that brings a hidden panel back
        Placed { id: strip; along: root.start; depth: 0; len: root.length; thick: 3 }

        Placed {
            id: body
            along: root.startInset + (root.available - body.len) / 2
            depth: root.shown ? root.gap : -(root.thickness + 4)
            len: root.length
            thick: root.thickness

            Behavior on depth { NumberAnimation { duration: Theme.ms(240); easing.type: Easing.OutCubic } }
            Behavior on len { NumberAnimation { duration: Theme.ms(220); easing.type: Easing.OutCubic } }

            Surface {
                visible: root.drawSurface
                anchors.fill: parent
                anchors.leftMargin: root.vertical ? 0 : -root.fillet
                anchors.rightMargin: root.vertical ? 0 : -root.fillet
                anchors.topMargin: root.vertical ? -root.fillet : 0
                anchors.bottomMargin: root.vertical ? -root.fillet : 0
                edge: root.edge
                shape: root.shape
                fill: root.look.fill
                line: root.look.line
                lineWidth: root.look.lineWidth
                radius: root.radius
                fillet: root.fillet
            }
            GlassShape {
                visible: root.drawSurface
                anchors.fill: parent
                namespace: "oblio-" + root.prefix
                part: root.prefix
                radius: root.glassRadii
            }

            Item {
                id: contentArea
                anchors.fill: parent
                anchors.leftMargin: root.vertical ? 0 : root.padding
                anchors.rightMargin: root.vertical ? 0 : root.padding
                anchors.topMargin: root.vertical ? root.padding : 0
                anchors.bottomMargin: root.vertical ? root.padding : 0
            }
        }
    }

    // reserves the space; the panel above ignores reserved space to sit exactly at the edge
    PanelWindow {
        screen: root.screen
        anchors {
            top: root.edge === "top"
            bottom: root.edge === "bottom"
            left: root.edge === "left"
            right: root.edge === "right"
        }
        implicitWidth: 1
        implicitHeight: 1
        exclusiveZone: root.reserved
        color: "transparent"
        mask: Region {}
        WlrLayershell.namespace: "oblio-space"
    }
}
