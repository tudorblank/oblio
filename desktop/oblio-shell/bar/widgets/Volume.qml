// SPDX-License-Identifier: GPL-3.0-or-later
// Speaker volume (services/Audio.qml): scroll to change, middle click to mute; the rest is in its
// popup (VolumePopup).
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.bar
import qs.bar.parts
import qs.bar.popups

BarWidget {
    id: w

    function glyph(v: real, m: bool): string { return Icons.volume[m || v <= 0 ? 0 : v < 0.34 ? 1 : v < 0.67 ? 2 : 3] }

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
        VolumePopup {
            glyph: w.glyph(Audio.volume, Audio.muted)
            maxHeight: w.bar.popupMaxHeight
        }
    }
}
