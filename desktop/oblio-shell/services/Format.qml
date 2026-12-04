// SPDX-License-Identifier: GPL-3.0-or-later
// How times read in the shell: durations (battery, media) and how long ago something happened
// (notifications). Pure functions; whole minutes are rounded before splitting (7170 s is 2 h 0 min).
pragma Singleton

import QtQuick
import Quickshell

Singleton {
    // "2 h 5 min", "45 min"
    function duration(seconds: real): string {
        const t = Math.round(seconds / 60), h = Math.floor(t / 60), m = t % 60
        return h > 0 ? `${h} h ${m} min` : `${m} min`
    }
    // "1:05" (hours:minutes), short, for the bar
    function short(seconds: real): string {
        const t = Math.round(seconds / 60)
        return `${Math.floor(t / 60)}:${String(t % 60).padStart(2, "0")}`
    }
    // "3:07" or "1:02:03": a position in a track
    function clock(seconds: real): string {
        const s = Math.max(0, Math.floor(seconds))
        const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sec = String(s % 60).padStart(2, "0")
        return h > 0 ? `${h}:${String(m).padStart(2, "0")}:${sec}` : `${m}:${sec}`
    }
    // "now", "5 min ago", "14:20" today, "Yesterday 14:20", "3 Dec 14:20", "3 Dec 2025" (times in ms)
    function ago(time: real, now: real): string {
        const s = (now - time) / 1000
        if (s < 60) return "now"
        if (s < 3600) return `${Math.floor(s / 60)} min ago`
        const d = new Date(time), today = new Date(now)
        const day = x => new Date(x.getFullYear(), x.getMonth(), x.getDate()).getTime()
        const days = Math.round((day(today) - day(d)) / 86400000)
        if (days === 0) return Qt.formatTime(d, "HH:mm")
        if (days === 1) return "Yesterday " + Qt.formatTime(d, "HH:mm")
        if (d.getFullYear() === today.getFullYear()) return Qt.formatDateTime(d, "d MMM HH:mm")
        return Qt.formatDate(d, "d MMM yyyy")
    }
}
