// SPDX-License-Identifier: GPL-3.0-or-later
// The battery's popup: charging or discharging and until when, and the power profile.

import QtQuick
import qs.services
import qs.controls

Column {
    id: pop

    required property string glyph
    required property color tone

    spacing: 12
    topPadding: 8
    bottomPadding: 8

    Row {
        x: 8
        spacing: 12
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: pop.glyph
            color: pop.tone
            font.family: Theme.iconFont
            font.pixelSize: 30
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            Text {
                textFormat: Text.PlainText
                text: Battery.percent + "%"
                color: Theme.text
                font.family: Theme.fontMono
                font.pixelSize: 20
                font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                readonly property string estimate: Format.batteryEstimate(Battery.charging, Battery.timeLeft, false)
                text: Format.batteryState(Battery.state) + (estimate ? " · " + estimate : "")
                color: Theme.subtext
                font.family: Theme.fontUi
                font.pixelSize: Theme.textLabel
            }
        }
    }

    Column {
        x: 8
        width: parent.width - 16
        spacing: 8
        Text {
            text: "Power profile"
            color: Theme.subtext
            font.family: Theme.fontUi
            font.pixelSize: Theme.textLabel
            font.weight: Font.DemiBold
        }
        Segmented {
            options: [
                { value: Battery.Saver, label: "Saver" },
                { value: Battery.Balanced, label: "Balanced" },
                { value: Battery.Performance, label: "Performance", disabled: !Battery.hasPerformance },
            ]
            value: Battery.profile
            onPicked: v => Battery.setProfile(v)
        }
    }
}
