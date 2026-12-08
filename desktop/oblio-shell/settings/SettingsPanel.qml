// SPDX-License-Identifier: GPL-3.0-or-later
// Oblio's settings (SUPER+I, or `qs -p ~/.config/oblio-shell ipc call settings toggle`).
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.controls
import qs.surfaces
import qs.settings.pages
import qs.settings.kit

Scope {
    id: root

    property alias shown: overlay.shown
    property int page: 0
    // a page opens at its top
    onPageChanged: flick.contentY = 0

    // the pages (services/SettingsPages.qml); a hand-made one by its page name (var: plain page
    // entries, a name -> Component map)
    readonly property var pages: SettingsPages.list
    readonly property var current: root.pages[root.page] ?? root.pages[0]
    readonly property var components: ({ display: displayPage, bar: barPage, dock: dockPage, appearance: lookPage,
                                         wallpaper: wallpaperPage, battery: batteryPage })

    function open(): void {
        Displays.refresh()
        overlay.open(null)
    }
    function close(): void { root.shown = false }
    // a page by its id ("bar"; a title from older callers works too), or where it was
    function openPage(id: string): void {
        const i = SettingsPages.find(id)
        if (i >= 0) root.page = i
        root.open()
    }
    Connections {
        target: Menus
        function onRequested(part: string, action: string, arg: string): void {
            if (part !== "settings") return
            // (the settings IPC, services/Settings.qml, sends these too)
            if (action === "toggle") root.shown ? root.close() : root.open()
            else if (action === "close") root.close()
            else root.openPage(arg)
        }
    }

    // closing the panel doesn't keep a change nobody confirmed (a display change goes back)
    onShownChanged: if (!root.shown) {
        for (const p of root.pages) {
            if (!p.draft) continue
            if (p.draft.revert) p.draft.revert()
            p.draft.discard()
        }
    }

    // edges and corners resize: hx/hy say which side moves (-1 left/top, 1 right/bottom)
    component Grip: MouseArea {
        id: grip
        property int hx
        property int hy
        property point start
        property rect from
        readonly property int t: 8
        x: grip.hx < 0 ? -grip.t / 2 : grip.hx > 0 ? card.width - grip.t / 2 : grip.t
        y: grip.hy < 0 ? -grip.t / 2 : grip.hy > 0 ? card.height - grip.t / 2 : grip.t
        width: grip.hx === 0 ? card.width - 2 * grip.t : grip.t
        height: grip.hy === 0 ? card.height - 2 * grip.t : grip.t
        z: 10
        preventStealing: true
        cursorShape: grip.hx === 0 ? Qt.SizeVerCursor : grip.hy === 0 ? Qt.SizeHorCursor
                   : grip.hx === grip.hy ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
        onPressed: m => {
            grip.start = grip.mapToItem(overlay.window.contentItem, m.x, m.y)
            grip.from = Qt.rect(card.x, card.y, card.width, card.height)
        }
        onPositionChanged: m => {
            const p = grip.mapToItem(overlay.window.contentItem, m.x, m.y)
            const hx = grip.hx, hy = grip.hy, from = grip.from
            const dx = p.x - grip.start.x, dy = p.y - grip.start.y
            if (hx > 0) card.width = Math.max(card.minWidth, Math.min(from.width + dx, overlay.window.width - from.x - 8))
            if (hy > 0) card.height = Math.max(card.minHeight, Math.min(from.height + dy, overlay.window.height - from.y - 8))
            if (hx < 0) {
                const w = Math.max(card.minWidth, Math.min(from.width - dx, from.x + from.width - 8))
                card.x = from.x + from.width - w
                card.width = w
            }
            if (hy < 0) {
                const h = Math.max(card.minHeight, Math.min(from.height - dy, from.y + from.height - 8))
                card.y = from.y + from.height - h
                card.height = h
            }
        }
    }

    Overlay {
        id: overlay
        part: "settings"
        dim: 0.3
        fading: card
        // steps aside while a file picker (a normal window) is open
        hidden: Picker.picking

        Card {
            id: card
            part: "settings"
            // dragged by its top strip, resized from any edge; keeps its place while the shell runs
            readonly property int minWidth: 640
            readonly property int minHeight: 480
            property bool placed: false
            function fit(): void {
                const win = overlay.window
                // a hidden window's size is meaningless
                if (!win.visible || win.width < card.minWidth || win.height < card.minHeight) return
                card.width = Math.max(Math.min(card.width, win.width - 16), Math.min(card.minWidth, win.width - 16))
                card.height = Math.max(Math.min(card.height, win.height - 16), Math.min(card.minHeight, win.height - 16))
                if (!card.placed) { card.x = (win.width - card.width) / 2; card.y = (win.height - card.height) / 2; card.placed = true }
                card.x = Math.max(8, Math.min(card.x, win.width - card.width - 8))
                card.y = Math.max(8, Math.min(card.y, win.height - card.height - 8))
            }
            width: 880
            height: 600
            opacity: root.shown ? 1 : 0
            scale: root.shown ? 1 : 0.97
            focus: true

            Behavior on opacity { NumberAnimation { duration: Theme.ms(180); easing.type: Easing.OutCubic } }
            Behavior on scale { NumberAnimation { duration: Theme.ms(220); easing.type: Easing.OutCubic } }

            Keys.onEscapePressed: root.shown = false
            onVisibleChanged: if (card.visible) { card.fit(); card.forceActiveFocus() }
            Connections {
                target: overlay.window
                function onWidthChanged(): void { card.fit() }
                function onHeightChanged(): void { card.fit() }
            }

            // clicks on the card don't fall through to the dim layer
            MouseArea { anchors.fill: parent }

            // the top strip moves the panel
            Item {
                width: parent.width
                height: 64
                DragHandler {
                    id: mover
                    target: card
                    cursorShape: mover.active ? Qt.ClosedHandCursor : Qt.ArrowCursor
                    xAxis.minimum: 8
                    xAxis.maximum: overlay.window.width - card.width - 8
                    yAxis.minimum: 8
                    yAxis.maximum: overlay.window.height - card.height - 8
                }
            }

            // sidebar: who's logged in, then the pages, scrolling when the panel is too short for them
            Item {
                id: sidebar
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.margins: 14
                width: 200

                // who's logged in; hovering the picture offers to change it
                Column {
                    id: profile
                    width: parent.width
                    topPadding: 10
                    bottomPadding: 14
                    spacing: 10

                    Item {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 68
                        height: 68

                        Avatar {
                            size: 68
                            source: User.faceUrl
                            initial: User.display
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: width / 2
                            color: "#8c000000"
                            opacity: faceArea.containsMouse ? 1 : 0
                            Behavior on opacity { NumberAnimation { duration: Theme.ms(140) } }

                            Column {
                                anchors.centerIn: parent
                                spacing: 1
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: Icons.edit
                                    color: "white"
                                    font.family: Theme.iconFont
                                    font.pixelSize: 18
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: "Edit"
                                    color: "white"
                                    font.family: Theme.fontUi
                                    font.pixelSize: Theme.textCaption
                                    font.weight: Font.DemiBold
                                }
                            }
                        }

                        // a soft ring
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: -3
                            radius: width / 2
                            color: "transparent"
                            border.width: 2
                            border.color: faceArea.containsMouse ? Theme.accent : Theme.hairline
                            Behavior on border.color { ColorAnimation { duration: Theme.ms(140) } }
                        }

                        MouseArea {
                            id: faceArea
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: User.pick()
                        }
                    }

                    Column {
                        width: parent.width
                        spacing: 1
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            text: User.display
                            color: Theme.text
                            font.family: Theme.fontUi
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            width: parent.width
                            horizontalAlignment: Text.AlignHCenter
                            visible: User.display !== User.name
                            text: User.name
                            color: Theme.subtext
                            font.family: Theme.fontUi
                            font.pixelSize: Theme.textLabel
                        }
                    }
                }

                Flickable {
                    anchors.top: profile.bottom
                    anchors.bottom: parent.bottom
                    width: parent.width
                    clip: true
                    contentHeight: pageList.height
                    interactive: contentHeight > height
                    boundsBehavior: Flickable.StopAtBounds

                    Column {
                        id: pageList
                        width: parent.width
                        spacing: 4

                        Repeater {
                            model: root.pages

                            Rectangle {
                                id: pageRow
                                required property var modelData   // var: a page entry
                                required property int index
                                readonly property bool selected: root.page === pageRow.index
                                width: sidebar.width
                                height: 40
                                radius: 12
                                color: pageRow.selected ? Theme.tint(Theme.accent, 0.16) : area.containsMouse ? Theme.hover : "transparent"

                                Behavior on color { ColorAnimation { duration: Theme.ms(140) } }

                                Text {
                                    id: icon
                                    anchors.left: parent.left
                                    anchors.leftMargin: 14
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 20
                                    horizontalAlignment: Text.AlignHCenter
                                    text: pageRow.modelData.icon
                                    color: parent.selected ? Theme.accent : Theme.subtext
                                    font.family: Theme.iconFont
                                    font.pixelSize: 15
                                }

                                Text {
                                    font.family: Theme.fontUi
                                    anchors.left: icon.right
                                    anchors.leftMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: pageRow.modelData.title
                                    color: parent.selected ? Theme.accent : Theme.text
                                    font.pixelSize: Theme.textTitle
                                    font.weight: parent.selected ? Font.DemiBold : Font.Normal
                                }

                                MouseArea {
                                    id: area
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.page = pageRow.index
                                }
                            }
                        }
                    }
                }
            }

            Rectangle {
                id: divider
                anchors.left: sidebar.right
                anchors.leftMargin: 14
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.topMargin: 20
                anchors.bottomMargin: 20
                width: 1
                color: Theme.hairline
            }

            // page
            Item {
                anchors.left: divider.right
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom

                Column {
                    id: header
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Theme.pagePadding
                    anchors.topMargin: 24
                    spacing: 4

                    Text {
                        font.family: Theme.fontUi
                        text: root.current.title
                        color: Theme.text
                        font.pixelSize: Theme.textHeading
                        font.weight: Font.DemiBold
                    }

                    Text {
                        font.family: Theme.fontUi
                        text: root.current.subtitle
                        color: Theme.subtext
                        font.pixelSize: Theme.textBody
                    }
                }

                Text {
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 22
                    text: Icons.close
                    color: closeArea.containsMouse ? Theme.text : Theme.subtext
                    font.family: Theme.iconFont
                    font.pixelSize: 16

                    MouseArea {
                        id: closeArea
                        anchors.fill: parent
                        anchors.margins: -8
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.shown = false
                    }
                }

                Flickable {
                    id: flick
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: header.bottom
                    anchors.bottom: parent.bottom
                    anchors.topMargin: 20
                    clip: true
                    contentHeight: loader.height + Theme.pagePadding
                    // the page scrolls clear of a banner
                    bottomMargin: askBanner.visible || keepBanner.visible ? askBanner.room : 0
                    boundsBehavior: Flickable.StopAtBounds

                    Loader {
                        id: loader
                        x: Theme.pagePadding
                        width: parent.width - 2 * Theme.pagePadding
                        sourceComponent: root.current.schema ? schemaPage : root.current.part ? partPage : root.components[root.current.page]
                    }
                }

                // scroll bar, when the page is taller than the panel: drag its handle (or click the
                // track) like in a browser. The handle fades in while the page moves or the pointer is
                // on the bar's strip, out a second after; the strip itself always takes the pointer
                Item {
                    id: scrollBar
                    readonly property real range: flick.contentHeight + flick.bottomMargin - flick.height
                    readonly property bool busy: barArea.containsMouse || barArea.pressed || flick.moving
                    property bool shown: false
                    visible: scrollBar.range > 0
                    anchors.right: flick.right
                    anchors.rightMargin: 4
                    y: flick.y + 4
                    width: 14
                    height: flick.height - 8
                    function show(): void { scrollBar.shown = true; hideTimer.restart() }
                    onBusyChanged: scrollBar.show()
                    Connections {
                        target: flick
                        function onContentYChanged(): void { scrollBar.show() }
                    }
                    Timer {
                        id: hideTimer
                        interval: 1000
                        onTriggered: if (scrollBar.busy) hideTimer.restart(); else scrollBar.shown = false
                    }

                    Rectangle {
                        id: handle
                        readonly property real travel: scrollBar.height - handle.height
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        width: barArea.containsMouse || barArea.pressed ? 6 : 4
                        height: Math.max(28, flick.height / Math.max(flick.contentHeight + flick.bottomMargin, 1) * scrollBar.height)
                        y: scrollBar.range > 0 ? flick.contentY / scrollBar.range * handle.travel : 0
                        radius: width / 2
                        color: Theme.tint(Theme.text, barArea.pressed ? 0.5 : barArea.containsMouse ? 0.38 : 0.25)
                        opacity: scrollBar.shown ? 1 : 0
                        Behavior on opacity { Anim {} }
                        Behavior on width { Anim { duration: Theme.motionQuick } }
                    }
                    MouseArea {
                        id: barArea
                        anchors.fill: parent
                        hoverEnabled: true
                        preventStealing: true
                        property real grab: 0
                        function scrollTo(y: real): void {
                            const f = Math.max(0, Math.min(1, (y - barArea.grab) / Math.max(1, handle.travel)))
                            flick.contentY = f * scrollBar.range
                        }
                        onPressed: m => {
                            // on the handle: keep where it was grabbed; on the track: centre it there
                            barArea.grab = m.y >= handle.y && m.y <= handle.y + handle.height ? m.y - handle.y : handle.height / 2
                            barArea.scrollTo(m.y)
                        }
                        onPositionChanged: m => { if (barArea.pressed) barArea.scrollTo(m.y) }
                    }
                }
            }

            Grip { hx: -1; hy: 0 }
            Grip { hx: 1; hy: 0 }
            Grip { hx: 0; hy: -1 }
            Grip { hx: 0; hy: 1 }
            Grip { hx: -1; hy: -1 }
            Grip { hx: 1; hy: -1 }
            Grip { hx: -1; hy: 1 }
            Grip { hx: 1; hy: 1 }

            // a page's edits not applied yet (the page may be scrolled away from them)
            DraftBanner {
                id: askBanner
                readonly property var draft: root.current.draft ?? null   // var: the page's draft owner (Displays, Wallpaper)
                visible: askBanner.draft !== null && askBanner.draft.dirty && !askBanner.draft.confirming
                text: root.current.draftText ?? ""
                accent: root.current.draftAccent ?? false
                Button { text: "Cancel"; onClicked: askBanner.draft.discard() }
                Button { text: "Apply"; primary: true; onClicked: askBanner.draft.applyEdits() }
            }
            // after an applied change, on any page: keep it, or it goes back by itself
            DraftBanner {
                id: keepBanner
                readonly property var page: root.pages.find(p => p.draft && p.draft.confirming) ?? null   // var: a page entry
                readonly property int secondsLeft: keepBanner.page ? keepBanner.page.draft.secondsLeft : 0
                visible: keepBanner.page !== null
                text: keepBanner.page ? keepBanner.page.keepText : ""
                note: keepBanner.page ? `Going back in ${Math.max(0, keepBanner.secondsLeft)} s` : ""
                accent: true
                Button { text: "Go back"; onClicked: keepBanner.page.draft.revert() }
                Button { text: "Keep"; primary: true; enabled: keepBanner.secondsLeft > 0; onClicked: keepBanner.page.draft.keep() }
            }
        }
    }

    Component { id: displayPage; DisplayPage {} }

    Component { id: barPage; BarPage {} }

    Component { id: dockPage; DockPage {} }


    Component { id: lookPage; AppearancePage {} }

    Component { id: batteryPage; BatteryPage {} }

    Component { id: wallpaperPage; WallpaperPage {} }
    // a part's page, built from its options (services/Parts.qml)
    Component { id: partPage; PartPage { part: root.current.part ?? "" } }
    // a page of Settings keys (settings/kit/SchemaPage.qml)
    Component { id: schemaPage; SchemaPage { groups: root.current.schema } }
}
