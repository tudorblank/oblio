// SPDX-License-Identifier: GPL-3.0-or-later
// One notification entry (services/Notifications.qml): app icon, app and time, summary, body, its
// picture, and its actions while the app still keeps it. Clicking it runs its default action
// (without one: seen()); × is closed(). clock (a card on its own, Notifications.clocks) draws how
// long it has left as a line along its bottom, shrinking to the left.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell.Widgets
import qs.services
import qs.controls
import qs.surfaces

Card {
    id: card
    part: "menus"
    namespace: "oblio-notifications"
    // on its own (a toast) it's glass when menus are; in the bell's list it's a card on glass
    glass: !compact

    required property var entry         // var: a notification entry map (services/Notifications.qml)
    property bool compact: false        // in the list: fewer lines
    property var clock: null            // var: an entry of Notifications.clocks; null: no countdown
    property bool leaving: false        // on its way out: its buttons stay as they were
    readonly property bool hovered: hover.hovered
    // its buttons, as text: it changes only when they do, not whenever a notification comes or goes
    readonly property string actions: JSON.stringify(Notifications.actions(card.entry.key))
    property string buttons: "[]"
    onActionsChanged: if (!card.leaving) card.buttons = card.actions
    // the body's markup without pictures (they'd be fetched) and with links only to the web or mail
    function link(url: string): bool { return /^(https?:|mailto:)/i.test(url.trim()) }
    // text: var, the body may be missing
    function safe(text: var): string {
        return String(text ?? "").replace(/<img\b[^>]*>?/gi, "").replace(/<a\b([^>]*)>?/gi, (all, attrs) => {
            const m = /\bhref\s*=\s*(["']?)([^"'\s>]*)\1/i.exec(attrs)
            return m && card.link(m[2]) ? all : ""
        })
    }
    readonly property bool clickable: Notifications.live[card.entry.key]?.actions.some(a => a.identifier === "default") ?? false
    signal closed()
    signal seen()

    required width
    height: content.implicitHeight + 24
    // in the bell's list it's a card inside a popover, 8 px from its edge; on its own (a toast) it's
    // a menu, in the menus' style
    radius: compact ? Theme.inner(8) : Theme.radius
    color: compact ? Theme.card : look.fill
    border.width: compact || entry.critical ? 1 : look.lineWidth
    border.color: entry.critical ? Theme.tint(Theme.danger, 0.6) : compact ? Theme.hairline : look.line

    // "5 min ago" stays right while it's on screen
    Component.onCompleted: Notifications.need(card, true)
    Component.onDestruction: Notifications.need(card, false)

    HoverHandler { id: hover }
    MouseArea {
        anchors.fill: parent
        cursorShape: card.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (!Notifications.invoke(card.entry.key, "default")) card.seen()
    }

    Column {
        id: content
        x: 14
        y: 12
        width: parent.width - 28
        spacing: 6

        // app icon, app name, when
        Item {
            width: parent.width
            height: 18
            IconImage {
                id: appIcon
                visible: source !== ""
                anchors.verticalCenter: parent.verticalCenter
                implicitSize: 16
                source: Notifications.icon(card.entry)
            }
            Text {
                anchors.left: appIcon.visible ? appIcon.right : parent.left
                anchors.leftMargin: appIcon.visible ? 8 : 0
                anchors.right: close.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: card.entry.app + "  ·  " + Notifications.ago(card.entry)
                elide: Text.ElideRight
                color: Theme.subtext
                font.family: Theme.fontUi
                font.pixelSize: Theme.textCaption
            }
            IconButton {
                id: close
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                size: 22
                icon: Icons.close
                onClicked: card.closed()
            }
        }

        Row {
            width: parent.width
            spacing: 12

            Column {
                width: parent.width - (picture.visible ? picture.width + 12 : 0)
                spacing: 3
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: card.entry.summary
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    color: Theme.text
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.textBody
                    font.weight: Font.DemiBold
                }
                Text {
                    visible: text !== ""
                    width: parent.width
                    text: card.safe(card.entry.body)
                    textFormat: Text.StyledText
                    wrapMode: Text.Wrap
                    maximumLineCount: card.compact ? 2 : 5
                    elide: Text.ElideRight
                    color: Theme.text
                    opacity: 0.85
                    linkColor: Theme.accentText
                    font.family: Theme.fontUi
                    font.pixelSize: Theme.textLabel
                    onLinkActivated: url => { if (card.link(url)) Qt.openUrlExternally(url) }
                }
            }
            ClippingRectangle {
                id: picture
                visible: (card.entry.image ?? "") !== ""
                width: 48
                height: 48
                radius: 10
                color: Theme.card
                Image {
                    anchors.fill: parent
                    source: card.entry.image ?? ""
                    fillMode: Image.PreserveAspectCrop
                    sourceSize: Qt.size(96, 96)
                    asynchronous: true
                }
            }
        }

        // its actions
        Row {
            visible: card.buttons !== "[]"
            spacing: 6
            topPadding: 2
            Repeater {
                model: JSON.parse(card.buttons)
                Button {
                    id: action
                    required property var modelData   // var: { id, text } (Notifications.actions)
                    text: action.modelData.text
                    onClicked: Notifications.invoke(card.entry.key, action.modelData.id)
                }
            }
        }
    }

    // the time left, along the bottom inside the corners. The render thread moves it: no code runs
    // while it shrinks
    Rectangle {
        id: line
        readonly property int turn: card.clock?.turn ?? 0
        onTurnChanged: line.follow()
        onWidthChanged: line.follow()
        // from where its clock is now; it stands still while that does, and stays as it is without one
        // (the card is folding away)
        function follow(): void {
            if (!card.clock || line.width <= 0) return
            const left = Notifications.leftOf(card.clock)
            shrink.stop()
            bar.x = -run.x - line.width * (1 - left / card.clock.total)
            shrink.to = -run.x - line.width
            shrink.duration = left
            if (card.clock.since >= 0) shrink.start()
        }
        visible: !card.compact && !card.entry.critical
        x: Theme.radius / 2
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 5
        width: parent.width - Theme.radius
        height: 3
        radius: height / 2
        color: Theme.hairline
        // its round start, which the edge that cuts the bar off would square
        Rectangle {
            visible: bar.x > -run.x - line.width
            width: line.height
            height: line.height
            radius: line.radius
            color: Theme.accent
        }
        Item {
            id: run
            x: 2
            width: line.width - run.x
            height: line.height
            clip: true
            Rectangle {
                id: bar
                x: -run.x - line.width          // no time left
                width: line.width
                height: line.height
                radius: line.radius
                color: Theme.accent
            }
            XAnimator {
                id: shrink
                target: bar
            }
        }
    }
}
