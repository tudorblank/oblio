// SPDX-License-Identifier: GPL-3.0-or-later
// Sound (PipeWire): the default speaker and microphone, and the apps playing sound. Volumes are
// 0..1. The speaker and microphone are tracked while the shell runs; the apps only while something
// lists them (hold/release). Writes go straight to PipeWire; a node that's gone is ignored.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Services.Pipewire

Singleton {
    id: root

    readonly property PwNode output: Pipewire.defaultAudioSink
    readonly property PwNode input: Pipewire.defaultAudioSource
    readonly property real volume: root.output && root.output.audio ? root.output.audio.volume : 0
    readonly property bool muted: root.output && root.output.audio ? root.output.audio.muted : false
    readonly property real inputVolume: root.input && root.input.audio ? root.input.audio.volume : 0
    readonly property bool inputMuted: root.input && root.input.audio ? root.input.audio.muted : false
    readonly property real stepSize: 0.05     // one scroll notch

    PwObjectTracker { objects: [root.output, root.input].filter(n => n) }

    // apps playing sound: PipeWire playback streams (a stream that takes sound in: isSink)
    Demand { id: listing }
    function hold(who: QtObject): void { listing.hold(who) }
    function release(who: QtObject): void { listing.release(who) }
    readonly property list<PwNode> apps: listing.active ? Pipewire.nodes.values.filter(n => n.isStream && n.isSink && n.audio) : []
    PwObjectTracker { objects: root.apps }
    function app(id: int): PwNode { return root.apps.find(n => n.id === id) ?? null }
    // an app stream's name, icon and what it plays (its properties can be empty)
    function appName(n: PwNode): string { return n ? n.properties["application.name"] || n.description || n.name : "" }
    function appIcon(n: PwNode): string {
        return n ? Apps.icon(n.properties["application.icon-name"] || n.properties["application.process.binary"] || appName(n)) : ""
    }
    function appMedia(n: PwNode): string { return n ? n.properties["media.name"] || "" : "" }

    function nodeName(n: PwNode): string { return n ? n.description || n.name : "" }
    function setVolume(n: PwNode, v: real): void {
        if (!n || !n.audio) return
        n.audio.muted = false
        n.audio.volume = Math.max(0, Math.min(1, v))
    }
    function toggleMute(n: PwNode): void { if (n && n.audio) n.audio.muted = !n.audio.muted }
    // the speaker up (+1) or down (-1) a notch, on the notches
    function step(dir: int): void { setVolume(root.output, Math.round((root.volume + dir * root.stepSize) / root.stepSize) * root.stepSize) }
}
