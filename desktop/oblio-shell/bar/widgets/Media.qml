// SPDX-License-Identifier: GPL-3.0-or-later
// What's playing (MPRIS): the playing player, or else the first one. Middle click plays or pauses;
// the popup (MediaPopup) has the controls. A side bar shows the art only.
// Everything comes from services/Media.qml.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell.Widgets
import Quickshell.Services.Mpris
import qs.services
import qs.controls
import qs.bar
import qs.bar.parts
import qs.bar.popups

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
    clip: w.reveal < 1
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
        BarLabel {
            visible: !w.vertical
            anchors.verticalCenter: parent.verticalCenter
            maxLength: w.opt("maxLength") - x
            text: w.keptArtist ? `${w.keptTitle}  ·  ${w.keptArtist}` : w.keptTitle
            opacity: w.playing ? 1 : 0.6
            font.pixelSize: w.m.text
            font.weight: Font.Medium
        }
    }

    Component {
        id: panel
        MediaPopup {}
    }
}
