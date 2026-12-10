// SPDX-License-Identifier: GPL-3.0-or-later
// Opens the power menu (PowerPopup): log out, sleep, restart, shut down.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.bar
import qs.bar.parts
import qs.bar.popups

BarWidget {
    id: w

    length: row.length
    popup: panel
    popupWidth: Theme.popupWidthPower

    IconValue { id: row; widget: w; icon: Icons.power }

    Component {
        id: panel
        PowerPopup { onDone: w.bar.closePopup() }
    }
}
