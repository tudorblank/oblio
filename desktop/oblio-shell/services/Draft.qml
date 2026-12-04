// SPDX-License-Identifier: GPL-3.0-or-later
// Changes made in Settings that wait for Apply: `applied` is what's in effect (a binding to the
// owner's state), edit() collects changes in `draft`, `edited` is the two merged and `dirty` says
// whether any key differs (shallow: values are strings, numbers, booleans). The owner applies
// `edited` and calls discard(). Not a singleton: one per owner (Wallpaper).
import QtQuick

QtObject {
    id: root

    // var: a plain map of the owner's keys
    property var applied: ({})
    property var draft: ({})
    readonly property var edited: Object.assign({}, root.applied, root.draft)
    readonly property bool dirty: Object.keys(root.draft).some(k => root.draft[k] !== root.applied[k])

    function edit(changes: var): void { root.draft = Object.assign({}, root.draft, changes) }
    function discard(): void { root.draft = ({}) }
}
