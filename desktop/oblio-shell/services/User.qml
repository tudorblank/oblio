// SPDX-License-Identifier: GPL-3.0-or-later
// Who is logged in: name, full name and profile picture. The picture is a copy in ~/.face (where
// login screens look for one); scripts/apply-theme passes it on to Oblio's login screen. A copy
// that fails keeps the old picture, sets `error` and says so in a notification.
pragma Singleton

import QtQuick
import Quickshell
import Quickshell.Io

Singleton {
    id: root

    readonly property string name: Quickshell.env("USER")
    property string fullName: ""
    readonly property string display: fullName || name
    readonly property string face: Paths.home + "/.face"
    // bumped on every change, so images reload the same path
    property int version: 0
    readonly property string faceUrl: Paths.toUrl(face) + "?v=" + version
    property string error: ""

    function pick(): void {
        Picker.file("Profile picture", ["Pictures (*.jpg *.jpeg *.png *.webp *.bmp)"], Paths.pictures, path => root.setFace(path))
    }
    // copied next to ~/.face, then renamed over it: never half a picture
    function setFace(path: string): void {
        if (copy.running) return
        root.error = ""
        copy.command = ["sh", "-c", 'cp -f -- "$1" "$2.new" && chmod 644 "$2.new" && mv -f -- "$2.new" "$2"', "sh", path, root.face]
        copy.running = true
    }

    Process {
        id: copy
        stderr: StdioCollector { id: copyErr }
        onExited: code => {
            if (code === 0) { root.version++; return }
            root.error = copyErr.text.trim() || `cp exited with ${code}`
            console.warn(`user: picture not copied: ${root.error}`)
            Notifications.post({ app: "Settings", icon: "dialog-warning", summary: "Couldn't change the profile picture", body: root.error, transient: true })
        }
    }

    Process {
        running: true
        command: ["getent", "passwd", root.name]
        stdout: StdioCollector { onStreamFinished: root.fullName = (text.split(":")[4] ?? "").split(",")[0].trim() }
    }
}
