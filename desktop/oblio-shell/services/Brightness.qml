// SPDX-License-Identifier: GPL-3.0-or-later
// The built-in screen's brightness: oblio-core Backlight (the device chosen by its sysfs type, changes seen
// as kernel events, writes through logind, the perceptual curve). Exposes present, percent, setPercent(),
// step(); the brightness keys reach it as Hyprland global shortcuts (binds.lua), no process per key, so they
// work only while the shell runs. Fails: present is false without a usable backlight; a refused write leaves
// the value as it was (Backlight logs why). Reload: the new shell's Backlight reads the device again.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Hyprland
import Oblio.Core

Singleton {
    id: root

    readonly property bool present: Backlight.available
    readonly property int percent: Backlight.percent
    readonly property int keyStep: 5   // percent per key press or scroll notch

    // 1..100 (never off: a black screen can't be fixed with the slider)
    function setPercent(p: int): void { Backlight.setPercent(p) }
    // +n or -n percent
    function step(n: int): void { Backlight.step(n) }

    GlobalShortcut {
        name: "oblio-brightness-up"
        description: "Brighter"
        onPressed: root.step(root.keyStep)
    }
    GlobalShortcut {
        name: "oblio-brightness-down"
        description: "Darker"
        onPressed: root.step(-root.keyStep)
    }
}
