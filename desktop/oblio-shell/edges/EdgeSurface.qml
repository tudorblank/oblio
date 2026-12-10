// SPDX-License-Identifier: GPL-3.0-or-later
// A shape on an edge panel as it's drawn: the panel itself, or one island of a split one. Its fill
// and outline (Surface) in the panel's style, and the glass behind it.
import QtQuick
import qs.services
import qs.surfaces

Item {
    id: es

    required property string part       // the shell part it's styled as; its layer is "oblio-<part>"
    required property string edge
    required property string shape      // floating | attached | full, as in Surface
    required property real radius
    property real fillet: 0             // attached: the curves into the edge, drawn past the two ends
    readonly property var look: Styles.look(es.part)   // var: { tint, fill, line, lineWidth }
    readonly property bool vertical: es.edge === "left" || es.edge === "right"

    Surface {
        anchors.fill: parent
        anchors.leftMargin: es.vertical ? 0 : -es.fillet
        anchors.rightMargin: es.vertical ? 0 : -es.fillet
        anchors.topMargin: es.vertical ? -es.fillet : 0
        anchors.bottomMargin: es.vertical ? -es.fillet : 0
        edge: es.edge
        shape: es.shape
        fill: es.look.fill
        line: es.look.line
        lineWidth: es.look.lineWidth
        radius: es.radius
        fillet: es.fillet
    }
    GlassShape {
        anchors.fill: parent
        namespace: "oblio-" + es.part
        part: es.part
        // rounded all round floating, square full, attached only away from the edge
        radius: {
            const r = es.radius
            if (es.shape !== "attached") return r
            return es.edge === "bottom" ? [r, r, 0, 0] : es.edge === "top" ? [0, 0, r, r]
                : es.edge === "left" ? [0, r, r, 0] : [r, 0, 0, r]
        }
    }
}
