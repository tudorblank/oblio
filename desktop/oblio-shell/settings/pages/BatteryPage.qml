// SPDX-License-Identifier: GPL-3.0-or-later
// Settings > Battery: the alerts (services/Battery.qml).
import QtQuick
import qs.services
import qs.settings.kit

Column {
    spacing: Theme.groupSpacing

    SettingGroup {
        title: "NOW"
        SettingRow {
            readonly property string estimate: Format.batteryEstimate(Battery.charging, Battery.timeLeft, true)
            title: Battery.present ? Battery.percent + "%  ·  " + Format.batteryState(Battery.state) : "No battery"
            description: Battery.present ? (estimate || "Working out the time left…")
                                         : "This computer has no battery to watch"
        }
    }

    SettingGroup {
        title: "ALERTS"
        enabled: Battery.present
        opacity: enabled ? 1 : Theme.disabledOpacity

        OptionList { keys: ["batteryAlertLow", "batteryLow", "batteryAlertHigh", "batteryHigh"] }
    }
}
