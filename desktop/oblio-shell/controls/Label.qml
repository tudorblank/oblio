// SPDX-License-Identifier: GPL-3.0-or-later
// The shell's own text in the UI font, sized by role from Theme's type scale; `subtle` for the
// quieter colour. Plain text: safe for names that come from outside too.
import QtQuick
import qs.services

Text {
    id: label

    enum Role { Caption, Small, Body, Title, Large, Heading }
    property int role: Label.Body
    property bool subtle: false

    textFormat: Text.PlainText
    color: label.subtle ? Theme.subtext : Theme.text
    font.family: Theme.fontUi
    font.pixelSize: label.role === Label.Caption ? Theme.textCaption : label.role === Label.Small ? Theme.textLabel
        : label.role === Label.Title ? Theme.textTitle : label.role === Label.Large ? Theme.textLarge
        : label.role === Label.Heading ? Theme.textHeading : Theme.textBody
}
