// SPDX-License-Identifier: GPL-3.0-or-later
// Battery charge (services/Battery.qml): the charging glyph while it charges, the time left if
// asked; the rest is in its popup (BatteryPopup).
// Hidden without a battery.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.bar
import qs.bar.parts
import qs.bar.popups

BarWidget {
    id: w

    readonly property string glyph: Battery.charging ? Icons.charging : Icons.battery[Math.round(Battery.percent / 10)]
    readonly property color tone: Battery.low ? Theme.danger : Theme.text

    length: Battery.present ? row.length : 0
    popup: panel

    IconValue {
        id: row
        widget: w
        icon: w.glyph
        value: [w.opt("value") ? Battery.percent + "%" : "",
                w.opt("time") && Battery.timeLeft > 0 ? Format.short(Battery.timeLeft) : ""].filter(s => s).join("  ")
        color: w.tone
    }

    Component {
        id: panel
        BatteryPopup {
            glyph: w.glyph
            tone: w.tone
        }
    }
}
