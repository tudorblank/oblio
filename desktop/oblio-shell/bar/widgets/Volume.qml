// SPDX-License-Identifier: GPL-3.0-or-later
// Speaker volume (services/Audio.qml): scroll to change, middle click to mute; the popup has the
// speaker, the microphone and every app playing sound.
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.controls
import qs.bar

BarWidget {
    id: w

    function glyph(v, m) { return Icons.volume[m || v <= 0 ? 0 : v < 0.34 ? 1 : v < 0.67 ? 2 : 3] }

    length: Audio.output ? row.length : 0
    popup: panel
    onScrolled: s => Audio.step(s)
    onActivated: b => { if (b === Qt.MiddleButton) Audio.toggleMute(Audio.output) }

    IconValue {
        id: row
        widget: w
        icon: w.glyph(Audio.volume, Audio.muted)
        value: Math.round(Audio.volume * 100) + "%"
        showValue: w.opt("value")
        color: Audio.muted ? Theme.subtext : Theme.text
    }

    Component {
        id: panel
        Column {
            id: card
            // rows keyed by node id survive new streams
            Component.onCompleted: Audio.hold(card)
            Component.onDestruction: Audio.release(card)

            PopupSlider {
                icon: w.glyph(Audio.volume, Audio.muted)
                title: "Speaker"
                detail: Audio.nodeName(Audio.output)
                value: Math.round(Audio.volume * 100)
                muted: Audio.muted
                canMute: true
                onMoved: v => Audio.setVolume(Audio.output, v / 100)
                onToggled: Audio.toggleMute(Audio.output)
            }
            PopupSlider {
                visible: Audio.input !== null
                icon: Audio.inputMuted ? Icons.micOff : Icons.mic
                title: "Microphone"
                detail: Audio.nodeName(Audio.input)
                value: Math.round(Audio.inputVolume * 100)
                muted: Audio.inputMuted
                canMute: true
                onMoved: v => Audio.setVolume(Audio.input, v / 100)
                onToggled: Audio.toggleMute(Audio.input)
            }

            Divider { space: 25 }
            SectionLabel {
                leftPadding: 8
                bottomPadding: 2
                text: Audio.apps.length ? "APPS" : "No app is playing sound"
                font.letterSpacing: Audio.apps.length ? 0.5 : 0
                font.weight: Audio.apps.length ? Font.DemiBold : Font.Normal
            }
            Repeater {
                model: ScriptModel { values: Audio.apps.map(n => n.id) }
                PopupSlider {
                    id: appRow
                    required property int modelData
                    readonly property var node: Audio.app(modelData)
                    readonly property bool off: node && node.audio ? node.audio.muted : false
                    visible: node !== null
                    icon: Icons.music
                    image: Audio.appIcon(node)
                    title: Audio.appName(node)
                    detail: Audio.appMedia(node)
                    value: node && node.audio ? Math.round(node.audio.volume * 100) : 0
                    muted: off
                    canMute: true
                    onMoved: v => Audio.setVolume(appRow.node, v / 100)
                    onToggled: Audio.toggleMute(appRow.node)
                }
            }
        }
    }
}
