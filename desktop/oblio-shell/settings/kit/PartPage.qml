// SPDX-License-Identifier: GPL-3.0-or-later
// Settings > a shell part with options (services/Parts.qml): its options, one row each.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services

Column {
    id: page

    required property string part
    readonly property var info: Parts.part(page.part)   // var: the part's registry entry

    spacing: Theme.groupSpacing

    SettingGroup {
        title: page.info ? page.info.name.toUpperCase() : ""
        Repeater {
            model: page.info?.options ?? []
            OptionRow {
                id: row
                required property var modelData
                option: row.modelData
                value: Parts.option(page.part, row.modelData.key)
                onPicked: (v, preview) => Parts.set(page.part, row.modelData.key, v, preview)
            }
        }
    }
}
