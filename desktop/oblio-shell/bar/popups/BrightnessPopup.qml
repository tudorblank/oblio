// SPDX-License-Identifier: GPL-3.0-or-later
// The brightness slider.

import QtQuick
import qs.services

PopupSlider {
    id: pop

    required property string glyph

    icon: pop.glyph
    title: "Brightness"
    detail: "Built-in screen"
    value: Brightness.percent
    onMoved: v => Brightness.setPercent(Math.round(v))
}
