// SPDX-License-Identifier: GPL-3.0-or-later
//@ pragma IconTheme WhiteSur
// a fixed id keeps the state folder (settings.json) the same wherever this folder lives
//@ pragma ShellId oblio
// Oblio's shell: desktop/setup copies this folder to ~/.config/oblio-shell, Hyprland runs
// `qs -p ~/.config/oblio-shell`
pragma ComponentBehavior: Bound

import QtQml
import Quickshell
import qs.services
import qs.bar
import qs.dock
import qs.settings
import qs.notifications
import qs.wallpaper
import qs.search
import qs.desktop

ShellRoot {
    // Started with the shell, in this order, not when a view first uses them (a singleton starts
    // on its first use):
    //   SystemTheme    applies the theme to GTK, icons, fonts and the terminal
    //   Menus          leaves the menu keybind mode (binds.lua) if the shell restarted with a menu open
    //   Notifications  the notification server runs from the start, not when the bell first shows
    //   Battery        battery alerts work without the battery widget on the bar
    //   Brightness     the brightness keys work without the brightness widget on the bar
    //   HyprConfig     Hyprland gets the settings as soon as the shell starts
    readonly property list<QtObject> started: [SystemTheme, Menus, Notifications, Battery, Brightness, HyprConfig]

    Variants {
        model: Quickshell.screens

        WallpaperWindow {
            required property ShellScreen modelData
            screen: modelData
        }
    }

    // the Desktop folder's files
    Variants {
        model: Parts.option("desktop", "enabled") ? Quickshell.screens : []

        DesktopWindow {
            required property ShellScreen modelData
            screen: modelData
        }
    }

    Variants {
        model: Settings.opts.barEnabled ? Quickshell.screens : []

        Bar {
            required property ShellScreen modelData
            screen: modelData
        }
    }

    Variants {
        model: Quickshell.screens

        Dock {
            required property ShellScreen modelData
            screen: modelData
        }
    }

    SettingsPanel {}

    // SUPER+R: apps by name
    Search {}

    // the desktop's right-click menus and questions
    DesktopMenu {}

    // new notifications, as cards (the server is services/Notifications.qml)
    Toasts {}
}
