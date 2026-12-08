// SPDX-License-Identifier: GPL-3.0-or-later
// Right-click menu of a dock icon: the app's windows, new window, pin to dock, quit.
// Clicking anywhere else closes it.

pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Hyprland
import qs.services
import qs.dock
import qs.controls
import qs.surfaces

Popover {
    id: menu

    required property Dock dock
    property DockItem item: null                 // the DockItem it opened from
    readonly property var app: menu.item ? menu.item.app : null   // var: { id, pinned, windows }
    readonly property DesktopEntry entry: menu.item ? menu.item.entry : null

    cardWidth: 260
    padding: 6

    function show(item: DockItem): void {
        menu.item = item
        menu.open(menu.dock.screen, menu.dock.screenRect(item), menu.dock.edge, item)
    }

    Column {
        id: list
        width: parent.width

        Text {
            font.family: Theme.fontUi
            width: parent.width
            leftPadding: 12
            topPadding: 6
            bottomPadding: 6
            textFormat: Text.PlainText
            text: menu.entry ? menu.entry.name : (menu.app ? menu.app.id : "")
            elide: Text.ElideRight
            color: Theme.subtext
            font.pixelSize: Theme.textLabel
            font.weight: Font.DemiBold
        }

        // one row per window; minimized ones are dimmed
        Repeater {
            model: menu.app ? menu.app.windows : []

            MenuEntry {
                id: window
                popover: menu
                inset: menu.padding
                // typed: it turns null (and re-evaluates) when the window closes before its row goes
                required property HyprlandToplevel modelData
                text: window.modelData?.title || menu.app.id
                dim: window.modelData !== null && Windows.isMinimized(window.modelData)
                onClicked: Windows.focus(window.modelData)
            }
        }

        Divider { visible: menu.app && menu.app.windows.length > 0 }

        MenuEntry {
            popover: menu
            inset: menu.padding
            visible: menu.entry !== null
            text: "New window"
            onClicked: Apps.launch(menu.entry)
        }

        MenuEntry {
            popover: menu
            inset: menu.padding
            text: menu.app && menu.app.pinned ? "Unpin from dock" : "Pin to dock"
            onClicked: DockApps.togglePin(menu.app.id)
        }

        MenuEntry {
            popover: menu
            inset: menu.padding
            visible: menu.app && menu.app.windows.length > 0
            text: menu.app && menu.app.windows.length > 1 ? "Quit (close " + menu.app.windows.length + " windows)" : "Quit"
            danger: true
            onClicked: Windows.close(menu.app.windows)
        }
    }
}
