// SPDX-License-Identifier: GPL-3.0-or-later
// The clock's popup: a month calendar.
pragma ComponentBehavior: Bound

import QtQuick
import qs.services
import qs.controls

Column {
    id: cal

    required property date now
    required property var names            // var: a Locale; the days' and months' names are in its language
    property int shift: 0                  // months away from this one

    // plain values, so a clock that counts seconds only moves the calendar at midnight
    readonly property int year: cal.now.getFullYear()
    readonly property int thisMonth: cal.now.getMonth()
    readonly property string today: cal.now.toDateString()
    readonly property date month: new Date(cal.year, cal.thisMonth + cal.shift, 1)
    // the week starts as the system's formats say
    readonly property int firstDay: Qt.locale().firstDayOfWeek % 7      // 0 = Sunday
    readonly property int lead: (cal.month.getDay() - cal.firstDay + 7) % 7
    spacing: 6
    topPadding: 4
    bottomPadding: 4

    Item {
        width: parent.width
        height: 32

        Text {
            anchors.left: parent.left
            anchors.leftMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: cal.month.toLocaleDateString(cal.names, "MMMM yyyy")
            color: Theme.text
            font.family: Theme.fontUi
            font.pixelSize: Theme.textTitle
            font.weight: Font.DemiBold
        }

        Row {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            IconButton { size: 28; icon: Icons.chevronLeft; onClicked: cal.shift-- }
            IconButton { size: 28; icon: Icons.dot; onClicked: cal.shift = 0 }
            IconButton { size: 28; icon: Icons.chevronRight; onClicked: cal.shift++ }
        }
    }

    Grid {
        columns: 7
        anchors.horizontalCenter: parent.horizontalCenter

        Repeater {
            model: 7
            Text {
                id: dayName
                required property int index
                width: 38
                height: 24
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                text: cal.names.dayName((cal.firstDay + dayName.index) % 7, Locale.ShortFormat).slice(0, 2)
                color: Theme.subtext
                font.family: Theme.fontUi
                font.pixelSize: Theme.textCaption
                font.weight: Font.DemiBold
            }
        }

        Repeater {
            model: 42
            Item {
                id: cell
                required property int index
                readonly property date day: new Date(cal.month.getFullYear(), cal.month.getMonth(), 1 - cal.lead + cell.index)
                readonly property bool inMonth: cell.day.getMonth() === cal.month.getMonth()
                readonly property bool isToday: cell.day.toDateString() === cal.today
                width: 38
                height: 32
                Rectangle {
                    anchors.centerIn: parent
                    width: 30
                    height: 30
                    radius: 15
                    color: cell.isToday ? Theme.accent : "transparent"
                }
                Text {
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: cell.day.getDate()
                    color: cell.isToday ? Theme.accentFg : Theme.text
                    opacity: cell.inMonth ? 1 : 0.35
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.textLabel
                    font.weight: cell.isToday ? Font.Bold : Font.Normal
                }
            }
        }
    }
}
