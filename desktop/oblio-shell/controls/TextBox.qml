// SPDX-License-Identifier: GPL-3.0-or-later
// A one-line text field: Enter or leaving it applies (a password only on Enter or submit(); with
// applyOnLeave false only Enter), Esc puts the value back. text is what's typed so far (search
// fields), editing whether it has the keyboard, fitWidth the width that shows all of it.
import QtQuick
import qs.services

Rectangle {
    id: box

    property string value
    property bool mono: false
    property bool password: false
    property string placeholder: ""
    property bool applyOnLeave: true
    property int alignment: TextInput.AlignLeft
    readonly property real fitWidth: input.contentWidth + input.anchors.leftMargin + input.anchors.rightMargin + input.cursorRectangle.width
    readonly property alias text: input.text
    readonly property bool editing: input.activeFocus
    signal edited(string value)

    function submit() { input.apply() }
    function focusInput() { input.forceActiveFocus() }
    function reset() { input.text = Qt.binding(() => box.value) }
    function select(from, to) { input.select(from, to) }

    implicitWidth: 250
    implicitHeight: Theme.controlHeight
    radius: height / 2
    color: Theme.card
    border.width: 1
    border.color: input.activeFocus ? Theme.tint(Theme.accent, 0.6) : Theme.hairline

    Text {
        visible: input.text === "" && !input.activeFocus
        anchors.fill: input
        verticalAlignment: Text.AlignVCenter
        horizontalAlignment: box.alignment
        text: box.placeholder
        color: Theme.subtext
        font: input.font
    }

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        verticalAlignment: TextInput.AlignVCenter
        horizontalAlignment: box.alignment
        clip: true
        text: box.value
        echoMode: box.password ? TextInput.Password : TextInput.Normal
        color: Theme.text
        selectionColor: Theme.accent
        selectedTextColor: Theme.accentFg
        selectByMouse: true
        font.family: box.mono ? Theme.fontMono : Theme.fontUi
        font.pixelSize: Theme.textLabel
        function apply() { if (text !== box.value) box.edited(text) }
        onAccepted: { apply(); focus = false }
        onActiveFocusChanged: if (!activeFocus && !box.password && box.applyOnLeave) apply()
        Keys.onEscapePressed: { box.reset(); focus = false }
    }
}
