// SPDX-License-Identifier: GPL-3.0-or-later
// The settings every edge panel has (edges/EdgePanel.qml): where it sits, when it shows and its
// shape. Used by the Bar and Dock pages with their prefix; the rows are its keys in
// services/SettingsSchema.qml. Its look is a style (Appearance).
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.settings.kit

Column {
    id: es

    required property string prefix
    readonly property var cfg: Settings.edge(es.prefix)   // var: { edge, shape, roundness }

    spacing: Theme.groupSpacing

    SettingGroup {
        title: "PLACE"
        OptionList { keys: [es.prefix + "Edge", es.prefix + "Mode"] }
    }

    SettingGroup {
        title: "SHAPE"

        Item {
            width: parent.width
            height: 104 + 28

            ShapePicker {
                anchors.centerIn: parent
                edge: es.cfg.edge
                value: es.cfg.shape
                roundness: es.cfg.roundness
                tint: Styles.look(es.prefix).tint
                onPicked: v => Settings.setEdge(es.prefix, "Shape", v)
            }
        }
        // the bar only: one surface, or its islands apart (each continuous or scattered: BarLayout)
        OptionList {
            keys: (SettingsSchema.option(es.prefix + "Islands") ? [es.prefix + "Islands"] : [])
                .concat(["Roundness", "Length", "LengthPercent", "Size"].map(k => es.prefix + k))
        }
    }
}
