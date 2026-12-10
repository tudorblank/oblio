// SPDX-License-Identifier: GPL-3.0-or-later
// A line of text on the bar from outside (a window's title, a track): as long as it is, cut short
// with … past maxLength.
import QtQuick
import qs.services

Text {
    id: label

    property real maxLength: Infinity
    readonly property real fullLength: Math.ceil(metrics.advanceWidth) + 1

    width: Math.min(label.fullLength, label.maxLength)
    textFormat: Text.PlainText
    elide: Text.ElideRight
    color: Theme.text
    font.family: Theme.fontUi

    TextMetrics { id: metrics; font: label.font; text: label.text }
}
