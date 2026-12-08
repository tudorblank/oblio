// SPDX-License-Identifier: GPL-3.0-or-later
// One option, drawn from its definition (the format of services/Schema.qml: Settings' keys, the bar's
// widgets' and the shell's parts' options): a toggle, segments, a dropdown, a text box or a slider.
// value in, picked(value) out. The definition's describe/choicesFor/visibleWhen/enabledWhen/mutedWhen
// read context (Settings.opts).
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.controls

SettingRow {
    id: row

    required property var option       // var: a schema entry (maps and functions)
    property var value                  // var: a toggle's, choice's, text's or number's value
    property bool locked: false
    property QtObject context: Settings.opts
    // preview: a slider while it's dragged (show it; the value to keep comes on release)
    signal picked(var value, bool preview)

    readonly property bool active: !locked && (option.enabledWhen ? option.enabledWhen(context) : true)
    readonly property var choices: option.choicesFor ? option.choicesFor(context) : option.choices

    title: option.label
    description: option.describe ? option.describe(value, context) : option.about ?? ""
    visible: option.visibleWhen ? option.visibleWhen(context) : true

    Loader {
        sourceComponent: ({ toggle: toggleControl, choice: choiceControl, list: listControl,
                            text: textControl })[row.option.kind] ?? numberControl
    }
    Component {
        id: toggleControl
        Toggle {
            checked: row.value
            enabled: row.active
            onToggled: v => row.picked(v, false)
        }
    }
    Component {
        id: choiceControl
        Segmented {
            options: row.choices
            value: row.value
            enabled: row.active
            onPicked: v => row.picked(v, false)
        }
    }
    Component {
        id: listControl
        Dropdown {
            width: row.option.width ?? 220
            options: row.choices
            value: row.value
            enabled: row.active
            onPicked: v => row.picked(v, false)
        }
    }
    Component {
        id: textControl
        TextBox {
            width: row.option.width ?? 220
            mono: true
            value: row.value
            enabled: row.active
            onEdited: v => row.picked(v, false)
        }
    }
    Component {
        id: numberControl
        ValueSlider {
            from: row.option.from
            to: row.option.to
            step: row.option.step ?? 1
            decimals: row.option.decimals ?? 0
            unit: row.option.unit ?? ""
            muted: row.option.mutedWhen ? row.option.mutedWhen(row.context) : false
            enabled: row.active
            value: row.value
            onMoved: (v, done) => row.picked(v, !done)
        }
    }
}
