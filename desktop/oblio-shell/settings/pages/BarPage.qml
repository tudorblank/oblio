// SPDX-License-Identifier: GPL-3.0-or-later
// Settings > Bar: on or off, its widgets (BarLayout), then the edge panel settings (EdgeSettings).
// Its look is a style (Appearance).
import QtQuick
import qs.services
import qs.settings

Column {
    spacing: Theme.groupSpacing

    SettingGroup {
        title: "BAR"
        OptionList { keys: ["barEnabled"] }
    }

    BarLayout {
        visible: Settings.opts.barEnabled
        width: parent.width
    }

    EdgeSettings {
        visible: Settings.opts.barEnabled
        width: parent.width
        prefix: "bar"
    }
}
