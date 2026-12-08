// SPDX-License-Identifier: GPL-3.0-or-later
// What's playing (MPRIS): the playing player, or else the first one. Middle click plays or pauses; the
// popup has the art, where it plays from, seeking and the controls. A side bar shows the art only.
// Everything comes from services/Media.qml.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell.Widgets
import Quickshell.Services.Mpris
import qs.services
import qs.controls
import qs.bar

BarWidget {
    id: w

    readonly property MprisPlayer player: Media.player
    readonly property bool playing: Media.playing
    readonly property string title: Media.title
    readonly property string artist: Media.artist
    readonly property string art: Media.art
    readonly property bool hidden: w.player === null || (w.opt("hideIdle") && !w.playing)
    // it lingers a moment after it would hide (skipping and seeking pause the player for an
    // instant), and slides open and shut; meanwhile it shows what it showed last
    property bool shown: false
    Component.onCompleted: w.shown = !w.hidden
    onHiddenChanged: if (w.hidden) linger.restart(); else { linger.stop(); w.shown = true }
    Timer { id: linger; interval: 1500; onTriggered: w.shown = !w.hidden }
    property string keptTitle
    property string keptArtist
    property string keptArt
    Binding { target: w; property: "keptTitle"; value: w.title; when: w.player !== null; restoreMode: Binding.RestoreNone }
    Binding { target: w; property: "keptArtist"; value: w.artist; when: w.player !== null; restoreMode: Binding.RestoreNone }
    Binding { target: w; property: "keptArt"; value: w.art; when: w.player !== null; restoreMode: Binding.RestoreNone }

    reveal: w.shown ? 1 : 0
    Behavior on reveal { Anim {} }
    length: (w.vertical ? w.m.picture : row.implicitWidth) * w.reveal
    clip: true
    popup: panel
    popupWidth: 340
    onActivated: b => { if (b === Qt.MiddleButton) Media.toggle() }
    // the position moves only while the popup shows it
    onPopupOpenChanged: if (popupOpen) Media.hold(w); else Media.release(w)
    Component.onDestruction: Media.release(w)

    Row {
        id: row
        anchors.centerIn: parent
        opacity: w.reveal
        spacing: w.m.gap

        ClippingRectangle {
            visible: w.opt("art") && w.keptArt !== ""
            anchors.verticalCenter: parent.verticalCenter
            width: w.m.picture
            height: width
            radius: w.m.pictureRadius
            color: Theme.card
            Image {
                anchors.fill: parent
                source: w.keptArt
                fillMode: Image.PreserveAspectCrop
                sourceSize.width: 64
                sourceSize.height: 64
                asynchronous: true
            }
        }
        Glyph {
            visible: !(w.opt("art") && w.keptArt !== "")
            anchors.verticalCenter: parent.verticalCenter
            text: w.playing ? Icons.music : Icons.pause
            size: w.m.icon
        }
        TextMetrics { id: metrics; font: label.font; text: label.text }
        Text {
            id: label
            visible: !w.vertical
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(Math.ceil(metrics.advanceWidth) + 1, w.opt("maxLength") - x)
            textFormat: Text.PlainText
            text: w.keptArtist ? `${w.keptTitle}  ·  ${w.keptArtist}` : w.keptTitle
            elide: Text.ElideRight
            color: Theme.text
            opacity: w.playing ? 1 : 0.6
            font.family: Theme.fontUi
            font.pixelSize: w.m.text
            font.weight: Font.Medium
        }
    }

    Component {
        id: panel

        Column {
            id: card
            spacing: 12
            topPadding: 8
            bottomPadding: 8

            Row {
                x: 8
                width: parent.width - 16
                spacing: 14

                ClippingRectangle {
                    width: 84
                    height: 84
                    radius: 12
                    color: Theme.card
                    Image {
                        anchors.fill: parent
                        source: w.art
                        fillMode: Image.PreserveAspectCrop
                        sourceSize.width: 168
                        sourceSize.height: 168
                        asynchronous: true
                    }
                    Text {
                        visible: w.art === ""
                        anchors.centerIn: parent
                        text: Icons.music
                        color: Theme.subtext
                        font.family: Theme.iconFont
                        font.pixelSize: 32
                    }
                }

                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 98
                    spacing: 3
                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: w.title || "Nothing playing"
                        maximumLineCount: 2
                        wrapMode: Text.Wrap
                        elide: Text.ElideRight
                        color: Theme.text
                        font.family: Theme.fontUi
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                    }
                    Text {
                        visible: text !== ""
                        width: parent.width
                        textFormat: Text.PlainText
                        text: w.artist
                        elide: Text.ElideRight
                        color: Theme.text
                        opacity: 0.8
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.textBody
                    }
                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: Media.player ? `from ${Media.source}` : ""
                        elide: Text.ElideRight
                        color: Theme.subtext
                        font.family: Theme.fontUi
                        font.pixelSize: Theme.textCaption
                    }
                }
            }

            // seeking: drag or click on the line
            Column {
                visible: Media.length > 0
                x: 8
                width: parent.width - 16
                spacing: 4

                Item {
                    id: seek
                    width: parent.width
                    height: 16
                    property real dragFrac: -1
                    readonly property real frac: dragFrac >= 0 ? dragFrac
                        : Media.length > 0 ? Math.max(0, Math.min(1, Media.position / Media.length)) : 0

                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: 4
                        radius: 2
                        color: Theme.control
                        Rectangle {
                            width: parent.width * seek.frac
                            height: parent.height
                            radius: 2
                            color: Theme.accent
                        }
                    }
                    Rectangle {
                        visible: Media.canSeek
                        x: seek.width * seek.frac - width / 2
                        anchors.verticalCenter: parent.verticalCenter
                        width: seekArea.containsMouse || seekArea.pressed ? 14 : 10
                        height: width
                        radius: width / 2
                        color: Theme.knob
                        Behavior on width { NumberAnimation { duration: Theme.ms(100) } }
                    }
                    MouseArea {
                        id: seekArea
                        anchors.fill: parent
                        enabled: Media.canSeek
                        hoverEnabled: true
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        function at(x: real): real { return Math.max(0, Math.min(1, x / seekArea.width)) }
                        onPressed: m => seek.dragFrac = seekArea.at(m.x)
                        onPositionChanged: m => { if (seekArea.pressed) seek.dragFrac = seekArea.at(m.x) }
                        onReleased: {
                            Media.seek(seek.dragFrac * Media.length)
                            seek.dragFrac = -1
                        }
                        onCanceled: seek.dragFrac = -1
                    }
                }

                Item {
                    width: parent.width
                    height: 14
                    Text {
                        textFormat: Text.PlainText
                        text: Media.player ? Format.clock(seek.frac * Media.length) : ""
                        color: Theme.subtext
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.textCaption
                    }
                    Text {
                        anchors.right: parent.right
                        textFormat: Text.PlainText
                        text: Media.player ? Format.clock(Media.length) : ""
                        color: Theme.subtext
                        font.family: Theme.fontMono
                        font.pixelSize: Theme.textCaption
                    }
                }
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 14
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    icon: Icons.previous
                    enabled: Media.canPrevious
                    onClicked: Media.previous()
                }
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 46
                    primary: true
                    icon: w.playing ? Icons.pause : Icons.play
                    enabled: Media.canToggle
                    onClicked: Media.toggle()
                }
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    icon: Icons.next
                    enabled: Media.canNext
                    onClicked: Media.next()
                }
            }
        }
    }
}
