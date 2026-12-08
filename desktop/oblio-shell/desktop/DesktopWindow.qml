// SPDX-License-Identifier: GPL-3.0-or-later
// The desktop's files on one screen: over the wallpaper, under every window. Anchored to every
// edge with no space of its own, Hyprland fits the layer between the bar and the dock and resizes
// it when they change (the same room windows get); services/Desktop.qml places the icons in it.
// A click on it takes the keyboard (windows/focus.lua gives it back when a window is clicked); a click
// on empty space clears the selection, a drag there selects with a band, a right click opens the
// desktop's menu; files dropped on it come in.
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import Quickshell
import Quickshell.Wayland
import Quickshell.Hyprland
import qs.services
import qs.controls

PanelWindow {
    id: win

    anchors { top: true; bottom: true; left: true; right: true }
    exclusionMode: ExclusionMode.Normal
    exclusiveZone: 0
    WlrLayershell.layer: WlrLayer.Bottom
    WlrLayershell.namespace: Parts.namespace("desktop")
    // the keyboard after a click on it, until a window takes focus (windows/focus.lua says so: Hyprland
    // keeps the keys on a layer that has them, even for a window it focuses); then none for a moment
    WlrLayershell.keyboardFocus: letGo.running ? WlrKeyboardFocus.None : WlrKeyboardFocus.OnDemand
    Timer { id: letGo; interval: 100 }
    Connections {
        target: Windows
        function onKeysTaken(): void { letGo.restart() }
    }
    color: "transparent"

    // ShellScreen: qmllint can't see the members of PanelWindow.screen's type
    readonly property ShellScreen shellScreen: win.screen
    readonly property string name: win.shellScreen?.name ?? ""
    function report(): void {
        if (!win.name || win.width <= 0 || win.height <= 0) return
        Desktop.setArea(win.name, win.width, win.height)
        Hyprland.refreshMonitors()
    }
    onWidthChanged: win.report()
    onHeightChanged: win.report()
    onNameChanged: win.report()
    Component.onCompleted: win.report()
    Component.onDestruction: {
        if (scope.activeFocus) Windows.desktopKeys(false)
        Desktop.removeArea(win.name)
    }

    // where the window sits on its screen: inside the space the bar and dock keep (Hyprland's
    // reserved, read again whenever the window resizes)
    // var: [left, top, right, bottom] from Hyprland's JSON
    readonly property var reserved: Hyprland.monitorFor(win.screen)?.lastIpcObject?.reserved ?? [0, 0, 0, 0]
    // a menu at a point in the window, for some files or (none) the desktop
    // (a JS array in the payload: an empty typed list inside a var signal argument arrives as undefined)
    function menuAt(x: real, y: real, paths: list<string>): void {
        Desktop.menuAsked({ screen: win.name, x: win.reserved[0] + x, y: win.reserved[1] + y, paths: Array.from(paths),
                            at: { screen: win.name, x: x - Desktop.cellWidth / 2, y: y - Desktop.iconSize / 2 } })
    }

    // the desktop's keys go here (it has the keyboard after a click on it); a click anywhere on it
    // ends a rename without renaming (the field keeps its focus inside the desktop otherwise)
    function takeKeys(): void {
        Desktop.renaming = ""
        scope.forceActiveFocus()
    }
    // a point in this window that's past its edge (the bar, the dock, another screen) or over an
    // app's window: a carry there becomes a real drag
    function leavesDesktop(x: real, y: real): bool {
        if (x < 0 || y < 0 || x >= win.width || y >= win.height) return true
        const gx = win.shellScreen.x + win.reserved[0] + x, gy = win.shellScreen.y + win.reserved[1] + y
        const ws = Hyprland.monitorFor(win.screen)?.activeWorkspace
        for (const t of Hyprland.toplevels.values) {
            const w = t.lastIpcObject
            if (t.workspace !== ws || !w?.at || !w?.size || w.hidden) continue
            if (gx >= w.at[0] && gx < w.at[0] + w.size[0] && gy >= w.at[1] && gy < w.at[1] + w.size[1]) return true
        }
        return false
    }
    function key(e: KeyEvent): void {
        const ctrl = e.modifiers & Qt.ControlModifier, shift = e.modifiers & Qt.ShiftModifier
        const sel = Desktop.selected
        const step = ({ [Qt.Key_Left]: [-1, 0], [Qt.Key_Right]: [1, 0], [Qt.Key_Up]: [0, -1], [Qt.Key_Down]: [0, 1] })[e.key]
        if (step) {
            const p = Desktop.neighbour(step[0], step[1])
            if (p) Desktop.select(p, shift ? "range" : "only")
        } else if (e.key === Qt.Key_Menu || (shift && e.key === Qt.Key_F10)) {
            // the selection's menu at its icon, or the desktop's in the middle
            const at = Desktop.placed[Desktop.cursor]
            if (sel.length && at && at.screen === win.name) win.menuAt(at.x + Desktop.cellWidth / 2, at.y + Desktop.iconSize / 2, sel)
            else win.menuAt(win.width / 2, win.height / 2, [])
        } else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) Desktop.open(sel)
        else if (e.key === Qt.Key_F2 && sel.length === 1) Desktop.renaming = sel[0]
        else if (e.key === Qt.Key_Delete && shift) { if (sel.length) Desktop.asked("erase", sel) }
        else if (e.key === Qt.Key_Delete) Desktop.trash(sel)
        else if (ctrl && e.key === Qt.Key_A) Desktop.selectAll()
        else if (ctrl && e.key === Qt.Key_C) Desktop.copy(sel, false)
        else if (ctrl && e.key === Qt.Key_X) Desktop.copy(sel, true)
        else if (ctrl && e.key === Qt.Key_V) Desktop.paste(null)
        else if (e.key === Qt.Key_Escape) Desktop.clearSelection()
        else if (!ctrl && !(e.modifiers & Qt.AltModifier) && e.text.length === 1 && e.text > " ") Desktop.typeAhead(e.text)
        else return
        e.accepted = true
    }

    FocusScope {
        id: scope
        anchors.fill: parent
        focus: true
        onActiveFocusChanged: Windows.desktopKeys(scope.activeFocus)
        Keys.onPressed: e => win.key(e)

        MouseArea {
            id: space
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            property point from
            property var base: ({})   // var: the selection map a band adds to
            property bool banding: false
            onPressed: m => {
                win.takeKeys()
                if (m.button === Qt.RightButton) {
                    Desktop.clearSelection()
                    win.menuAt(m.x, m.y, [])
                    return
                }
                // Ctrl or Shift adds to what's selected
                const adding = m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)
                space.base = adding ? Desktop.selection : ({})
                if (!adding) Desktop.clearSelection()
                space.from = Qt.point(m.x, m.y)
            }
            onPositionChanged: m => {
                if (!(m.buttons & Qt.LeftButton)) return
                if (!space.banding) {
                    fade.stop()
                    band.opacity = 1
                }
                space.banding = true
                const f = space.from
                band.area = Qt.rect(Math.min(f.x, m.x), Math.min(f.y, m.y), Math.abs(m.x - f.x), Math.abs(m.y - f.y))
                Desktop.selectArea(win.name, band.area, space.base)
            }
            onReleased: space.endBand()
            onCanceled: space.endBand()
            function endBand(): void {
                if (space.banding) fade.start()
                space.banding = false
            }
        }
        // the band: the accent only, whatever the style's material. Let go, it fades where it was
        Rectangle {
            id: band
            property rect area
            visible: band.opacity > 0
            opacity: 0
            Anim { id: fade; target: band; property: "opacity"; to: 0 }
            x: band.area.x
            y: band.area.y
            width: band.area.width
            height: band.area.height
            radius: Theme.inner(Theme.radius)
            color: Theme.tint(Theme.accent, 0.15)
            border.width: 1
            border.color: Theme.tint(Theme.accent, 0.6)
        }

        DropArea {
            id: dropArea
            anchors.fill: parent
            keys: ["text/uri-list", Desktop.dragKey]
            // in a grid: where the held icon would land
            property var landing: null   // var: a cell { screen, x, y } or null
            onPositionChanged: d => dropArea.landing = Desktop.own(d) ? Desktop.landing(win.name, d.x, d.y) : null
            onExited: dropArea.landing = null
            onDropped: d => {
                dropArea.landing = null
                Desktop.dropped(win.name, d.x, d.y, d)
                d.accept(d.proposedAction)
            }
        }
        Rectangle {
            id: landingMark
            readonly property var cellAt: dropArea.landing ?? (Desktop.carry?.screen === win.name ? Desktop.carryLanding : null)   // var: a cell or null
            visible: landingMark.cellAt !== null
            x: landingMark.cellAt?.x ?? 0
            y: landingMark.cellAt?.y ?? 0
            width: Desktop.cellWidth
            height: Desktop.cellHeight
            radius: Theme.inner(Desktop.spacing)
            color: "transparent"
            border.width: 1
            border.color: Theme.tint(Theme.onWallpaper, 0.5)
        }

        // every name on this screen, white under one soft shadow: one effect for the screen, not
        // one per name (300 of those cost ~16 ms a frame); none while the screen has no icons. Below
        // the icons, so a selected name's card and a tooltip stay on top
        Item {
            id: namesLayer
            anchors.fill: parent
            layer.enabled: (Desktop.onScreen[win.name]?.length ?? 0) > 0
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: Theme.wallpaperShadow
                shadowOpacity: 1
                blurMax: 4
                shadowBlur: 0.7
                shadowVerticalOffset: 1
                shadowHorizontalOffset: 0
            }
        }

        Repeater {
            model: ScriptModel { values: Desktop.onScreen[win.name] ?? [] }
            DesktopIcon { window: win; names: namesLayer }
        }
    }
}
