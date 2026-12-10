// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop-space engine: one panel along a screen edge (the bar, the dock), per screen.
// It owns:
//   space       it reserves exactly what it covers from the edge (its gap + its thickness),
//               nothing towards the windows: tiled windows keep their own outer gap on every side
//   placement   side panels fit between the top and bottom ones (services/Space.qml)
//   shape       floating, attached or full, and roundness (Surface.qml)
//   showing     always | autohide (the edge brings it back) | smart (hides while a window
//               reaches into it), sliding off the edge
// Its settings are Settings.opts.<prefix><Name> (EdgeConfig.qml); its look is the style of the
// shell part named by its prefix (services/Styles.qml), whose rule for the layer "oblio-<prefix>"
// blurs behind it. The content goes inside as children, laid out in contentItem, and says how long
// it is along the edge (contentLength) for the "fit" length. Hidden, none of it is drawn.
//
// Two layer surfaces: the panel itself, which ignores reserved space so it sits exactly at the
// screen's edge, and an invisible 1x1 one that only reserves the space.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import Quickshell.Hyprland
import qs.services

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

    readonly property EdgeConfig config: EdgeConfig { prefix: root.prefix }
    readonly property string edge: root.config.edge
    readonly property string shape: root.config.shape
    readonly property string mode: root.config.mode
    readonly property int thickness: root.config.size
    readonly property bool vertical: root.edge === "left" || root.edge === "right"
    readonly property bool floating: root.shape === "floating"

    // a floating island keeps this far from the screen's edges
    readonly property int gap: root.floating ? 8 : 0
    readonly property int extent: root.gap + root.thickness
    readonly property int reserved: root.mode === "always" && !root.empty ? root.extent : 0
    // roundness: 0 square .. 100 fully round ends
    function rounded(thick: real): real { return Theme.rounded(root.config.roundness, thick) }
    readonly property real radius: root.shape === "full" ? 0 : root.rounded(root.thickness)
    readonly property real fillet: root.shape === "attached" ? root.radius : 0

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
        const wanted = root.config.length === "fixed" ? fit + (room - fit) * root.config.lengthPercent / 100 : fit
        return Math.max(root.thickness, wanted)
    }
    readonly property real start: root.startInset + (root.available - root.length) / 2

    property bool hovering: false
    readonly property HyprlandMonitor monitor: Hyprland.monitorFor(root.screen)
    // smart: is a window on this screen's workspace reaching into the panel's band?
    readonly property bool watching: root.mode === "smart" && !root.empty
    readonly property int workspace: root.monitor?.activeWorkspace?.id ?? 0   // 0: none
    readonly property rect band: {
        const s = root.screen
        const x = s?.x ?? 0, y = s?.y ?? 0, w = s?.width ?? 0, h = s?.height ?? 0
        if (root.vertical) return Qt.rect(root.edge === "left" ? x : x + w - root.extent, y + root.start, root.extent, root.length)
        return Qt.rect(x + root.start, root.edge === "top" ? y : y + h - root.extent, root.length, root.extent)
    }
    readonly property bool covered: root.watching && root.workspace !== 0 && Space.covered(root.workspace, root.band)
    readonly property bool shown: !root.empty && (root.mode === "always" || root.hovering || root.forceShown || (root.mode === "smart" && !root.covered))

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
        mask: Region { item: root.empty ? nothing : root.shown ? shownArea : strip }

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
        Placed { id: shownArea; along: root.start; depth: 0; len: root.length; thick: root.extent }
        // a thin strip on the edge that brings a hidden panel back
        Placed { id: strip; along: root.start; depth: 0; len: root.length; thick: 3 }

        Placed {
            id: body
            along: root.startInset + (root.available - body.len) / 2
            depth: root.shown ? root.gap : body.hiddenDepth
            // just past the screen's edge; there, nothing is drawn
            readonly property real hiddenDepth: -(root.thickness + 4)
            visible: root.shown || body.depth > body.hiddenDepth
            len: root.length
            thick: root.thickness

            Behavior on depth { NumberAnimation { duration: Theme.ms(240); easing.type: Easing.OutCubic } }
            Behavior on len { NumberAnimation { duration: Theme.ms(220); easing.type: Easing.OutCubic } }

            Loader {
                anchors.fill: parent
                active: root.drawSurface
                sourceComponent: EdgeSurface {
                    part: root.prefix
                    edge: root.edge
                    shape: root.shape
                    radius: root.radius
                    fillet: root.fillet
                }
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
