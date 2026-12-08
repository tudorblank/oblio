// SPDX-License-Identifier: GPL-3.0-or-later
// The laptop battery (UPower): charge, charging or not, time left, and the battery alerts
// (Settings > Battery): one notification when the charge drops to the low level while
// discharging, one when it reaches the high level while charging (or is full). Each fires once
// per discharge or charge: again only after the charge moved `rearm` % back past the level or the
// battery changed between charging and discharging. Shell reloads remember what was sent.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Services.UPower
import Quickshell.Services.Notifications

Singleton {
    id: root

    readonly property UPowerDevice device: UPower.displayDevice
    readonly property bool present: device !== null && device.isLaptopBattery
    readonly property int percent: present ? Math.round(device.percentage * 100) : 0
    readonly property bool charging: present && (device.state === UPowerDeviceState.Charging || device.state === UPowerDeviceState.PendingCharge)
    readonly property bool discharging: present && (device.state === UPowerDeviceState.Discharging || device.state === UPowerDeviceState.PendingDischarge)
    readonly property bool full: present && device.state === UPowerDeviceState.FullyCharged
    // seconds until full while charging, until empty while discharging; 0 when UPower doesn't know yet
    readonly property real timeLeft: !present ? 0 : charging ? device.timeToFull : discharging ? device.timeToEmpty : 0

    // what the battery is doing (the views word it: Format.batteryState)
    enum State { None, Full, Charging, Discharging, NotCharging }
    readonly property int state: !present ? Battery.None : full ? Battery.Full : charging ? Battery.Charging
        : discharging ? Battery.Discharging : Battery.NotCharging

    // the power profile (power-profiles-daemon through UPower)
    enum Profile { Saver, Balanced, Performance }
    readonly property int profile: PowerProfiles.profile === PowerProfile.PowerSaver ? Battery.Saver
        : PowerProfiles.profile === PowerProfile.Performance ? Battery.Performance : Battery.Balanced
    readonly property bool hasPerformance: PowerProfiles.hasPerformanceProfile
    function setProfile(p: int): void {
        PowerProfiles.profile = p === Battery.Saver ? PowerProfile.PowerSaver
            : p === Battery.Performance ? PowerProfile.Performance : PowerProfile.Balanced
    }

    function notify(title: string, body: string, urgency: int, icon: string): void {
        Notifications.post({ app: "Battery", summary: title, body, urgency, icon })
    }

    // the levels once settled: a slider being dragged changes the setting many times (settle)
    property int lowLevel: 0
    property int highLevel: 0
    function takeLevels(): void { root.lowLevel = Settings.opts.batteryLow; root.highLevel = Settings.opts.batteryHigh }
    Component.onCompleted: takeLevels()
    readonly property int settleMs: 1000   // a slider at rest this long is let go
    Timer {
        id: settle
        interval: root.settleMs
        onTriggered: root.takeLevels()
    }
    Connections {
        target: Settings.opts
        function onBatteryLowChanged(): void { settle.restart() }
        function onBatteryHighChanged(): void { settle.restart() }
    }

    readonly property bool low: discharging && percent <= lowLevel
    readonly property bool high: (charging || full) && percent >= highLevel
    readonly property int rearm: 3      // % past the level before the same alert can come again

    // pure: what was already sent, and the battery now -> what is sent now and remembered
    // b = { phase: "discharge" | "charge" | "", percent, full, lowLevel, highLevel, lowOn, highOn }
    // var: b and the answer are plain objects
    function decide(lowSent: bool, highSent: bool, b: var): var {
        if (b.phase !== "discharge" || b.percent >= b.lowLevel + root.rearm) lowSent = false
        if (b.phase !== "charge" || b.percent <= b.highLevel - root.rearm && !b.full) highSent = false
        let fire = ""
        if (b.lowOn && !lowSent && b.phase === "discharge" && b.percent <= b.lowLevel) { lowSent = true; fire = "low" }
        if (b.highOn && !highSent && b.phase === "charge" && (b.percent >= b.highLevel || b.full)) { highSent = true; fire = "high" }
        return { lowSent, highSent, fire }
    }

    // straight from the device: the bindings above update one by one, and a half-updated mix
    // (charging already false, full not yet true) would look like a new discharge
    readonly property var now: {
        const s = present ? device.state : -1
        const full = s === UPowerDeviceState.FullyCharged
        return {
            phase: s === UPowerDeviceState.Discharging || s === UPowerDeviceState.PendingDischarge ? "discharge"
                : s === UPowerDeviceState.Charging || s === UPowerDeviceState.PendingCharge || full ? "charge" : "",
            percent: present ? Math.round(device.percentage * 100) : 0,
            full, lowLevel, highLevel,
            lowOn: Settings.opts.batteryAlertLow, highOn: Settings.opts.batteryAlertHigh,
        }
    }
    onNowChanged: check()
    function check(): void {
        if (!sent.ready) return
        const r = decide(sent.low, sent.high, now)
        sent.low = r.lowSent
        sent.high = r.highSent
        if (r.fire === "low")
            notify("Battery low", `${percent}% left${timeLeft > 0 ? ", about " + Format.duration(timeLeft) : ""}. Plug in the charger.`,
                   NotificationUrgency.Critical, "battery-caution")
        else if (r.fire === "high")
            notify("Battery charged", `It reached ${percent}%. Unplugging now is easier on the battery.`, NotificationUrgency.Normal, "battery-full-charging")
    }

    // what was sent, across shell reloads (a fresh start alerts again if the battery is low)
    PersistentProperties {
        id: sent
        reloadableId: "batteryAlerts"
        property bool low: false
        property bool high: false
        property bool ready: false
        onLoaded: { ready = true; root.check() }
    }
}
