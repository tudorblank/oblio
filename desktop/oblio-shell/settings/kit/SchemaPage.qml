// SPDX-License-Identifier: GPL-3.0-or-later
// A Settings page made only of Settings' keys (services/SettingsPages.qml: schema, groups of keys).
pragma ComponentBehavior: Bound

import QtQuick
import qs.services

Column {
    id: page

    required property var groups        // var: [{ title, keys }]

    spacing: Theme.groupSpacing

    Repeater {
        model: page.groups
        SettingGroup {
            id: group
            required property var modelData   // var: { title, keys }
            title: group.modelData.title
            OptionList { keys: group.modelData.keys }
        }
    }
}
