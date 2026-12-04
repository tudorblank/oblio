// SPDX-License-Identifier: GPL-3.0-or-later
// Settings > Dock: the edge panel settings (EdgeSettings), then what only the dock has.
import QtQuick
import qs.settings

Column {
    spacing: 22

    EdgeSettings {
        width: parent.width
        prefix: "dock"
    }

    SettingGroup {
        title: "ICONS"
        OptionList { keys: ["dockAlign", "dockMagnify", "dockMutedMinimized", "dockDivider"] }
    }
}
