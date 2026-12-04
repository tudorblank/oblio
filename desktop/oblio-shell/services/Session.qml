// SPDX-License-Identifier: GPL-3.0-or-later
// Ending or pausing the session: sleep, restart and shut down through systemd (logind decides
// whether it's allowed), log out through Hyprland (hyprshutdown first when it's installed: it
// closes apps gracefully). One request at a time; a request that fails or can't start emits
// failed(action, code) and logs it. Nothing survives a reload: a request already sent stands.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io
import Quickshell.Hyprland

Singleton {
    id: root

    enum Action { Suspend, Logout, Reboot, Poweroff }
    signal failed(int action, int code)
    readonly property bool busy: job.running

    // the commands, as argument lists (a test copy replaces them)
    readonly property var commands: ({
        [Session.Suspend]: ["systemctl", "suspend"],
        [Session.Reboot]: ["systemctl", "reboot"],
        [Session.Poweroff]: ["systemctl", "poweroff"],
        [Session.Logout]: ["hyprshutdown"],
    })
    // Hyprland's own exit, when hyprshutdown isn't there or fails
    // TODO(2.2): through Hypr.dispatch once services/Hypr.qml lands
    function exitHyprland(): void { Hyprland.dispatch("hl.dsp.exit()") }

    function suspend(): void { run(Session.Suspend) }
    function logout(): void { run(Session.Logout) }
    function reboot(): void { run(Session.Reboot) }
    function poweroff(): void { run(Session.Poweroff) }

    function run(action: int): void {
        if (job.running) return
        job.action = action
        job.started = false
        job.reported = false
        job.command = root.commands[action]
        job.running = true
    }

    Process {
        id: job
        property int action: -1
        property bool started: false
        property bool reported: false
        onStarted: job.started = true
        onRunningChanged: if (!running && !job.started) job.done(-1)   // couldn't start (not installed)
        onExited: code => { if (code !== 0) job.done(code) }
        function done(code: int): void {
            if (job.reported) return
            job.reported = true
            if (job.action === Session.Logout) return root.exitHyprland()
            console.warn(`session: ${job.command.join(" ")} failed (${code})`)
            root.failed(job.action, code)
        }
    }
}
