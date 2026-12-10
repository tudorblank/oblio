// SPDX-License-Identifier: GPL-3.0-or-later
// A bar's sizes: BarWidgets.metrics() (the one place with the ratios) for its thickness, typed. One
// per bar; everything on it reads it as bar.m (widgets: m).
import QtQuick
import qs.services

QtObject {
    id: m

    required property real thickness
    readonly property var all: BarWidgets.metrics(m.thickness)   // var: the metrics map

    readonly property int icon: m.all.icon
    readonly property int text: m.all.text
    readonly property int smallText: m.all.smallText
    readonly property int picture: m.all.picture
    readonly property int pictureRadius: m.all.pictureRadius
    readonly property int cell: m.all.cell
    readonly property int dot: m.all.dot
    readonly property int pill: m.all.pill
    readonly property int gap: m.all.gap
    readonly property int pad: m.all.pad
    readonly property int padIsland: m.all.padIsland
    readonly property int inset: m.all.inset

    // text as a share of the thickness (%); on a side bar as much smaller as smallText is
    readonly property int smallestText: 8
    function textAt(percent: real, vertical: bool): int {
        return Math.max(m.smallestText, Math.round(m.thickness * percent / 100 * (vertical ? m.smallText / m.text : 1)))
    }
}
