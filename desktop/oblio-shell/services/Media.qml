// SPDX-License-Identifier: GPL-3.0-or-later
// What's playing (MPRIS): the player that plays, or else the first one, its track and its
// controls. MPRIS doesn't announce the position as it moves: it's read on a timer, only while
// something shows it (hold/release) and the player plays. A player that goes away just drops out.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Services.Mpris

Singleton {
    id: root

    readonly property list<MprisPlayer> players: Mpris.players.values
    readonly property MprisPlayer player: root.players.find(p => p.isPlaying) ?? root.players[0] ?? null
    readonly property bool playing: root.player !== null && root.player.isPlaying
    readonly property string title: root.player ? (root.player.trackTitle || root.player.identity || "") : ""
    readonly property string artist: root.player ? (root.player.trackArtist || "") : ""
    readonly property string art: root.player ? (root.player.trackArtUrl || "") : ""
    readonly property string source: root.player ? root.player.identity : ""   // the app it plays from

    // seconds
    readonly property real position: root.player ? root.player.position : 0
    readonly property real length: root.player && root.player.lengthSupported ? root.player.length : 0
    readonly property bool canSeek: root.player !== null && root.player.canSeek
    readonly property bool canToggle: root.player !== null && root.player.canTogglePlaying
    readonly property bool canNext: root.player !== null && root.player.canGoNext
    readonly property bool canPrevious: root.player !== null && root.player.canGoPrevious

    function toggle(): void { if (root.player) root.player.togglePlaying() }
    function next(): void { if (root.player) root.player.next() }
    function previous(): void { if (root.player) root.player.previous() }
    function seek(seconds: real): void { if (root.player && root.canSeek) root.player.position = seconds }

    Demand { id: watching }
    function hold(who: QtObject): void { watching.hold(who) }
    function release(who: QtObject): void { watching.release(who) }
    readonly property int positionPoll: 500   // ms
    Timer {
        running: watching.active && root.playing
        interval: root.positionPoll
        repeat: true
        triggeredOnStart: true
        onTriggered: if (root.player) root.player.positionChanged()
    }
}
