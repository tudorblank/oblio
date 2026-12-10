// SPDX-License-Identifier: GPL-3.0-or-later
// The bar's right-click menu.
import QtQuick
import qs.services
import qs.surfaces

Column {
    id: menu

    signal done()      // something was chosen

    MenuEntry {
        icon: Icons.settings
        text: "Settings"
        onClicked: { menu.done(); Menus.openSettings() }
    }
    MenuEntry {
        icon: Icons.bar
        text: "Bar settings"
        onClicked: { menu.done(); Menus.openSettings("bar") }
    }
}
