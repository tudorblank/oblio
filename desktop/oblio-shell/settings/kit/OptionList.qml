// SPDX-License-Identifier: GPL-3.0-or-later
// Rows for Settings' own keys (services/SettingsSchema.qml): one OptionRow per key, read from
// Settings.opts, written through Settings.set. A Repeater, so its rows sit in their SettingGroup with
// the group's other rows. overrides: per key, fields that replace the definition's (choices from a
// page, about), and shown: the value to show instead of the stored one.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services

Repeater {
    id: list

    required property list<string> keys
    property var overrides: ({})   // var: key -> fields that replace the schema's

    model: list.keys

    OptionRow {
        id: row
        required property string modelData
        readonly property var extra: list.overrides[row.modelData] ?? null
        option: row.extra ? Object.assign({}, SettingsSchema.option(row.modelData), row.extra) : SettingsSchema.option(row.modelData)
        value: row.extra?.shown ?? Settings.opts[row.modelData]
        onPicked: (v, preview) => Settings.set(row.modelData, v, preview)
    }
}
