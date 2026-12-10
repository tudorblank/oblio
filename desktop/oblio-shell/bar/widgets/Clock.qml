// SPDX-License-Identifier: GPL-3.0-or-later
// Date and time in a Qt date format and a language of its own; the popup is a month calendar (ClockPopup).
pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import qs.services
import qs.bar
import qs.bar.popups

BarWidget {
    id: w

    readonly property var locale: Qt.locale(w.opt("language"))   // var: a Locale (no property type for it)
    readonly property string format: w.opt("format") || "HH:mm"
    readonly property string formatted: clock.date.toLocaleString(locale, format)
    // a side bar stacks the parts: "Tue 24 Nov 15:13" -> Tue / 24 / Nov / 15 / 13
    readonly property string shown: vertical ? formatted.split(/[\s:]+/).filter(p => p).join("\n") : formatted

    length: vertical ? label.implicitHeight : label.implicitWidth
    popup: calendar
    popupWidth: 292

    SystemClock {
        id: clock
        precision: /s/.test(w.format.replace(/'[^']*'/g, "")) ? SystemClock.Seconds : SystemClock.Minutes
    }

    Text {
        id: label
        anchors.centerIn: parent
        textFormat: Text.PlainText
        text: w.shown
        horizontalAlignment: Text.AlignHCenter
        lineHeight: 0.95
        color: Theme.text
        font.family: Theme.fontUi
        // a share of the bar's thickness (option size, %): never bigger than the bar
        font.pixelSize: w.m.textAt(w.opt("size"), w.vertical)
        font.weight: Font.Medium
        font.features: { "tnum": 1 }
    }

    Component {
        id: calendar
        ClockPopup {
            now: clock.date
            names: w.locale
        }
    }
}
