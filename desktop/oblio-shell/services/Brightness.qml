// SPDX-License-Identifier: GPL-3.0-or-later
// The built-in screen's backlight (the first /sys/class/backlight device), on the brightness
// keys' curve (brightnessctl -e4). sysfs doesn't announce changes, so it reads it once a second
// while something shows it (hold/release). Writes are throttled: a slider drag doesn't start a
// process per step. A failed write leaves the value as it was (read back after each write).
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    Demand { id: shown }
    function hold(who: QtObject): void { shown.hold(who) }
    function release(who: QtObject): void { shown.release(who) }

    property string device: ""
    readonly property bool present: device !== "" && max > 0
    readonly property real raw: parseInt(now.text()) || 0
    readonly property real max: parseInt(top.text()) || 0
    // brightnessctl -e4: percent = (raw / max)^(1/4)
    readonly property real exponent: 4
    readonly property int percent: max > 0 ? Math.round(Math.pow(raw / max, 1 / exponent) * 100) : 0

    readonly property int poll: 1000        // ms between reads while shown
    readonly property int throttleMs: 60    // at most one write per this
    readonly property int settleMs: 120     // read back this long after a write

    // 1..100 (never off: a black screen can't be fixed with the slider)
    function setPercent(p: real): void { write(Math.max(1, Math.min(100, Math.round(p))) + "%") }
    // +n or -n percent
    function step(n: int): void { write(Math.abs(n) + "%" + (n > 0 ? "+" : "-")) }

    function write(arg: string): void {
        pendingArg = arg
        if (!throttle.running) throttle.start()
    }
    property string pendingArg: ""

    Process {
        running: true
        command: ["sh", "-c", "ls /sys/class/backlight | head -n1"]
        stdout: StdioCollector { onStreamFinished: root.device = text.trim() }
    }
    FileView { id: now; path: root.device ? `/sys/class/backlight/${root.device}/brightness` : ""; blockLoading: true }
    FileView { id: top; path: root.device ? `/sys/class/backlight/${root.device}/max_brightness` : ""; blockLoading: true }
    Timer { running: root.device !== "" && shown.active; interval: root.poll; repeat: true; onTriggered: now.reload() }

    Timer {
        id: throttle
        interval: root.throttleMs
        onTriggered: {
            Quickshell.execDetached(["brightnessctl", "-e" + root.exponent, "-n2", "-d", root.device, "set", root.pendingArg])
            reread.restart()
        }
    }
    Timer { id: reread; interval: root.settleMs; onTriggered: now.reload() }
}
