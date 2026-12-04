// SPDX-License-Identifier: GPL-3.0-or-later
// Paths and file URLs, the one place they're built: the user's folders (XDG, read by Qt from
// user-dirs.dirs, no process), path <-> file:// URL with proper encoding, how a path reads (~),
// and whether a file is a picture the shell can draw. Pure functions; nothing to fail or reload.
pragma Singleton

import QtQuick
import QtCore
import Quickshell

Singleton {
    id: root

    readonly property string home: Quickshell.env("HOME")
    readonly property string pictures: folder(StandardPaths.PicturesLocation)
    // "" when user-dirs.dirs points the Desktop at home itself (no Desktop folder)
    function desktop(): string {
        const p = folder(StandardPaths.DesktopLocation)
        return p !== home ? p : ""
    }
    // read again on every call: user-dirs.dirs can change while the shell runs
    function folder(location: int): string {
        return fromUrl(String(StandardPaths.writableLocation(location))).replace(/\/+$/, "")
    }

    // a path as a file:// URL, every part encoded (#, ?, % and spaces survive)
    function toUrl(path: string): string {
        return path ? "file://" + path.split("/").map(encodeURIComponent).join("/") : ""
    }
    // a local file:// URL's path; "" for any other URL (a host, another scheme) or a malformed one
    function fromUrl(url: string): string {
        if (!url.startsWith("file:///")) return ""
        try { return decodeURIComponent(url.slice(7).replace(/[?#].*$/, "")) } catch (e) { return "" }
    }
    // how a path reads: ~ for home
    function pretty(path: string): string { return path.startsWith(home + "/") ? "~" + path.slice(home.length) : path }
    function name(path: string): string { return path.split("/").pop() }

    // pictures Qt draws by itself (no plugin needed), by content type when it's known, else by extension
    readonly property list<string> imageTypes: ["image/jpeg", "image/png", "image/webp", "image/bmp", "image/tiff"]
    readonly property list<string> imageExtensions: ["jpg", "jpeg", "png", "webp", "bmp", "tif", "tiff"]
    function isImage(path: string, type: string): bool {
        if (type) return imageTypes.includes(type)
        return imageExtensions.includes(path.split(".").pop().toLowerCase())
    }
}
