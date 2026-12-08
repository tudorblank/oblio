// SPDX-License-Identifier: GPL-3.0-or-later
// One file on the desktop: its picture or icon and its name under it (a launcher's own), white with
// a soft shadow. A click selects it (Ctrl: adds or takes away, Shift: everything from the last one),
// a double click opens the selection, a right click opens its menu, F2 or the menu renames it in
// place. Selected, its name is on a card in the Desktop style, whole when it's the only one; a cut
// name shows whole in a tooltip. Dragging takes the selection along (a badge counts it): onto another spot or screen,
// into a folder, or out to an app; Ctrl held when the drag starts copies. A folder takes files
// dropped on it. Icons fade in and out as files come and go (not when renamed).
import QtQuick
import QtQuick.Window
import Quickshell.Io
import Quickshell.Hyprland
import qs.services
import qs.controls
import qs.surfaces

Item {
    id: cell

    // the file's path (services/Desktop.qml: paths are the icons' keys)
    required property string modelData
    required property var window
    // where the name is drawn: the screen's names layer (one shadow for all, DesktopWindow)
    required property Item names
    readonly property string path: modelData
    readonly property bool leaving: !Desktop.info[path] && Desktop.leaving[path] !== undefined
    readonly property var file: Desktop.info[path] ?? Desktop.leaving[path]?.info ?? ({ name: "", isDir: false })
    readonly property bool selected: Desktop.selection[path] === true
    readonly property bool renaming: Desktop.renaming === path
    // the one selected icon shows its whole name (several would cover each other)
    readonly property bool whole: selected && Desktop.selected.length === 1

    width: Desktop.cellWidth
    height: Desktop.cellHeight
    // a whole name or a tooltip may reach over the icons around it
    z: whole || (tip.item?.open ?? false) || renaming ? 1 : 0

    // its spot (services/Desktop.qml); it moves there once it has appeared where it was first put
    readonly property var at: Desktop.placed[path]
    property bool settled: false
    Behavior on x { enabled: cell.settled && !cell.lifted && !cell.carried; Anim {} }
    Behavior on y { enabled: cell.settled && !cell.lifted && !cell.carried; Anim {} }

    // carried with the pointer, it's only drawn moved (a translation: the GPU's work, nothing laid out
    // again). Let go, it stays exactly where it is on the screen while its new spot arrives under it
    // (lift), then glides the rest of the way, if any (an icon that had to find room)
    readonly property bool carried: Desktop.carryPaths[path] === true
    property real liftX: 0
    property real liftY: 0
    readonly property bool lifted: liftX !== 0 || liftY !== 0
    property point heldAt
    transform: Translate {
        x: cell.carried ? Desktop.carryX : cell.liftX
        y: cell.carried ? Desktop.carryY : cell.liftY
    }
    onCarriedChanged: {
        if (carried) return
        liftX = Desktop.carryX
        liftY = Desktop.carryY
        heldAt = Qt.point(x + liftX, y + liftY)
        // gone into a folder: it fades where it was let go (unless that failed: then it goes back)
        settle.interval = Desktop.landedInto ? 1500 : 40
        settle.restart()
    }
    // to a new spot: glides there, or (lifted) goes there unseen, the lift keeping it in place on the
    // screen; position first, while it's still lifted (no Behavior), then the lift, in one go
    function follow() {
        if (!at) return
        const lifting = lifted
        x = at.x
        y = at.y
        if (!lifting) return
        liftX = heldAt.x - at.x
        liftY = heldAt.y - at.y
    }
    onAtChanged: follow()
    Timer {
        id: settle
        onTriggered: {
            glideX.restart()
            glideY.restart()
        }
    }
    Anim { id: glideX; target: cell; property: "liftX"; to: 0 }
    Anim { id: glideY; target: cell; property: "liftY"; to: 0 }

    // coming and going
    property real shown: 1
    opacity: shown
    scale: 0.9 + 0.1 * shown
    Anim { id: appear; target: cell; property: "shown"; to: 1 }
    Anim { id: fade; target: cell; property: "shown"; to: 0 }
    onLeavingChanged: if (leaving) fade.restart()
    Component.onCompleted: {
        follow()
        if (Desktop.started && !Desktop.isQuiet(path)) {
            shown = 0
            appear.restart()
        }
        Qt.callLater(() => settled = true)
    }

    readonly property bool launcher: !file.isDir && Desktop.isLauncher(path)
    // an untrusted launcher shows its file's name and a plain icon (services/Desktop.qml trusted)
    readonly property bool trusted: launcher && file.trusted === true
    readonly property var entry: trusted ? Desktop.launchers[path] ?? null : null
    FileView {
        path: cell.trusted && !cell.leaving ? cell.path : ""
        watchChanges: true
        onFileChanged: reload()
        onLoaded: Desktop.setLauncher(cell.path, Desktop.launcher(text()))
    }

    readonly property string picture: launcher ? "" : leaving ? Desktop.leaving[path].picture : Desktop.picture(path)
    // a picture that can't be read falls back to the icon
    property bool unreadable: false
    onPictureChanged: unreadable = false

    // what marks a selection: the accent only, whatever the style's material
    component Mark: Rectangle {
        radius: Theme.inner(Desktop.spacing)
        color: Theme.tint(Theme.accent, 0.25)
        border.width: 1
        border.color: Theme.tint(Theme.accent, 0.7)
    }

    // under the pointer, selected, or a folder (or launcher) something is dragged onto
    readonly property bool dropTarget: drop.containsDrag || Desktop.carryOver === path
    Rectangle {
        anchors.centerIn: face
        width: Desktop.iconSize + 2 * Desktop.labelGap
        height: width
        radius: Theme.inner(Desktop.spacing)
        visible: mouse.containsMouse && !cell.selected && !cell.dropTarget
        color: Theme.tint(Theme.onWallpaper, 0.12)
    }
    // (the pieces only some icons show at a time are made only while they show: hundreds of
    // hidden ones cost ~100 MB)
    Loader {
        active: cell.selected || cell.dropTarget
        anchors.centerIn: face
        sourceComponent: Mark {
            width: Desktop.iconSize + 2 * Desktop.labelGap
            height: width
        }
    }

    // the picture or icon, and while several are held, how many (the drag's picture is grabbed from it)
    Item {
        id: face
        anchors.horizontalCenter: parent.horizontalCenter
        width: Desktop.iconSize
        height: Desktop.iconSize

        Image {
            id: image
            anchors.fill: parent
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            smooth: true
            mipmap: true
            sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)
            readonly property bool showsPicture: cell.picture !== "" && !cell.unreadable
            source: showsPicture ? cell.picture
                  : cell.entry ? Apps.icon(cell.entry.icon, "application-x-executable")
                  : Desktop.icon(cell.path)
            onStatusChanged: if (status === Image.Error && showsPicture) cell.unreadable = true
        }
    }

    // the name: white on the wallpaper, in the screen's names layer (it follows the icon there);
    // selected, on a card here, whole when it's the only one
    readonly property real labelY: face.height + Desktop.labelGap
    Text {
        id: label
        parent: cell.names
        visible: !cell.selected && !cell.renaming
        x: cell.x
        y: cell.y + cell.labelY
        opacity: cell.opacity
        width: cell.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        maximumLineCount: Desktop.labelLines
        elide: Text.ElideRight
        text: Desktop.label(cell.path)
        textFormat: Text.PlainText
        font: Desktop.labelFont
        color: Theme.onWallpaper
        // drawn into a texture for the shadow; native text there gets grayscale edges (the default
        // subpixel ones show colour fringes on the wallpaper)
        renderType: Text.NativeRendering
    }
    Loader {
        active: cell.selected && !cell.renaming
        y: cell.labelY
        width: parent.width
        sourceComponent: Item {
            width: parent.width
            Rectangle {
                anchors.centerIn: picked
                width: picked.contentWidth + 2 * Desktop.labelGap
                height: picked.contentHeight + Desktop.labelGap
                radius: Theme.inner(Desktop.spacing)
                color: Theme.accent
            }
            Text {
                id: picked
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                maximumLineCount: cell.whole ? 100 : Desktop.labelLines
                elide: Text.ElideRight
                text: label.text
                textFormat: Text.PlainText
                font: Desktop.labelFont
                color: Theme.accentFg
            }
        }
    }

    // the whole of a cut name
    Loader {
        id: tip
        active: mouse.containsMouse && label.truncated && !cell.whole && !mouse.pressed
        y: cell.labelY + label.height + Desktop.labelGap
        // centered under the name, kept on the screen
        x: Math.max(-cell.x, Math.min((cell.width - width) / 2, cell.window.width - cell.x - width))
        sourceComponent: Tooltip {
            maxWidth: 2 * Desktop.cellWidth
            text: Desktop.label(cell.path)
            hovered: true
        }
    }

    // renaming in place: Enter renames; Esc or a click elsewhere leaves the name as it was. The
    // field fits the name (one cell wide at least, two and a half at most), centred under the icon,
    // kept on the screen. A launcher's shown name, all of it; a file's name without its extension
    Loader {
        id: editor
        active: cell.renaming
        readonly property real wide: item ? item.width : 0
        x: Math.max(-cell.x, Math.min((cell.width - wide) / 2, cell.window.width - cell.x - wide))
        anchors.top: face.bottom
        anchors.topMargin: Desktop.labelGap
        sourceComponent: Card {
            part: "desktop"
            width: Math.min(2.5 * Desktop.cellWidth, Math.max(Desktop.cellWidth, box.fitWidth))
            height: box.height
            radius: height / 2
            Behavior on width { Spring {} }
            TextBox {
                id: box
                width: parent.width
                color: "transparent"
                applyOnLeave: false
                alignment: TextInput.AlignHCenter
                value: cell.launcher && cell.entry ? cell.entry.name : cell.file.name
                onEdited: v => Desktop.rename(cell.path, v)
                onEditingChanged: if (!editing && Desktop.renaming === cell.path) Desktop.renaming = ""
                Component.onCompleted: {
                    focusInput()
                    const dot = cell.file.isDir || cell.entry ? -1 : value.lastIndexOf(".")
                    select(0, dot > 0 ? dot : value.length)
                }
            }
        }
    }

    // the real (Wayland) drag, once a carry leaves the desktop: the selection's files and our own
    // mark (another screen's desktop takes it as a move); its picture is the held icon
    Item {
        id: dragger
        property bool copy: false
        property var paths: []
        property url picture: image.source
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: copy ? Qt.CopyAction : Qt.CopyAction | Qt.MoveAction | Qt.LinkAction
        Drag.proposedAction: copy ? Qt.CopyAction : Qt.MoveAction
        Drag.mimeData: ({ "text/uri-list": paths.map(p => Desktop.info[p]?.uri ?? "").join("\r\n") + "\r\n", [Desktop.dragKey]: "1" })
        Drag.imageSource: picture
        Drag.imageSourceSize: Qt.size(Desktop.iconSize, Desktop.iconSize)
        Drag.hotSpot: Qt.point(mouse.pressX - face.x, mouse.pressY - face.y)
        Drag.onDragStarted: Desktop.dragging = { paths, held: cell.path, dx: mouse.pressX, dy: mouse.pressY, copy }
        Drag.onDragFinished: {
            Drag.active = false
            Qt.callLater(() => Desktop.dragging = null)
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: !cell.renaming && !cell.leaving
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property real pressX
        property real pressY
        property bool wasSelected: false
        property int mods: 0
        // carrying: the selection follows the pointer (see carried); moved: this press became a
        // move, so its release isn't a click
        property bool carrying: false
        property bool moved: false
        onPressed: m => {
            cell.window.takeKeys()
            moved = false
            pressX = m.x
            pressY = m.y
            mods = m.modifiers
            wasSelected = cell.selected
            if (m.button === Qt.RightButton) {
                if (!cell.selected) Desktop.select(cell.path, "only")
                cell.window.menuAt(cell.x + m.x, cell.y + m.y, Desktop.selected)
                return
            }
            // Ctrl adds now and takes away on release (so Ctrl+drag can copy it), Shift selects a
            // range; a plain press on a selected icon keeps the rest for a drag
            if (mods & Qt.ShiftModifier) Desktop.select(cell.path, "range")
            else if (mods & Qt.ControlModifier) { if (!wasSelected) Desktop.select(cell.path, "add") }
            else if (!wasSelected) Desktop.select(cell.path, "only")
            dragger.copy = (mods & Qt.ControlModifier) !== 0
            dragger.paths = Desktop.selected
        }
        onPositionChanged: m => {
            if (!(m.buttons & Qt.LeftButton) || dragger.Drag.active) return
            // the pointer in the window (this item moves with it while carried)
            const wx = cell.x + (carrying ? Desktop.carryX : 0) + m.x
            const wy = cell.y + (carrying ? Desktop.carryY : 0) + m.y
            const dx = wx - cell.x - pressX, dy = wy - cell.y - pressY
            if (!carrying) {
                if (Math.abs(dx) + Math.abs(dy) < Qt.styleHints.startDragDistance) return
                carrying = moved = true
                Hyprland.refreshToplevels()
                Desktop.carryStart(cell.window.name, dragger.paths, cell.path, dragger.copy)
            }
            // over an app's window or past the desktop's edge: a real drag takes over (apps, the
            // other screens)
            if (cell.window.leavesDesktop(wx, wy)) {
                carrying = false
                Desktop.carryCancel()
                dragger.Drag.active = true
                return
            }
            Desktop.carryMove(dx, dy, Desktop.iconAt(cell.window.name, wx, wy))
        }
        onReleased: {
            if (!carrying) return
            carrying = false
            Desktop.carryEnd()
        }
        onClicked: m => {
            if (moved || m.button !== Qt.LeftButton || mods & Qt.ShiftModifier) return
            if (mods & Qt.ControlModifier) { if (wasSelected) Desktop.select(cell.path, "toggle") }
            else if (wasSelected) Desktop.select(cell.path, "only")
        }
        onDoubleClicked: m => { if (m.button === Qt.LeftButton) Desktop.open(Desktop.selected) }
    }

    // a folder takes what's dropped on it (not itself)
    DropArea {
        id: drop
        anchors.fill: parent
        enabled: cell.file.isDir && !cell.leaving
        keys: ["text/uri-list", Desktop.dragKey]
        onEntered: d => { if (Desktop.own(d) && Desktop.dragging.paths.includes(cell.path)) d.accepted = false }
        onDropped: d => {
            Desktop.droppedOn(cell.path, d)
            d.accept(d.proposedAction)
        }
    }
}
