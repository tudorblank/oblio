// SPDX-License-Identifier: GPL-3.0-or-later
// An edge panel's settings, by its prefix ("bar", "dock"): Settings.opts.<prefix>Edge and so on,
// each under its own name and type. The one place that puts the keys together.
import QtQuick
import qs.services

QtObject {
    id: c

    required property string prefix

    readonly property string edge: Settings.opts[c.prefix + "Edge"]
    readonly property string shape: Settings.opts[c.prefix + "Shape"]
    readonly property int roundness: Settings.opts[c.prefix + "Roundness"]
    readonly property string length: Settings.opts[c.prefix + "Length"]   // fit | fixed
    readonly property int lengthPercent: Settings.opts[c.prefix + "LengthPercent"]
    readonly property string mode: Settings.opts[c.prefix + "Mode"]
    readonly property int size: Settings.opts[c.prefix + "Size"]
}
