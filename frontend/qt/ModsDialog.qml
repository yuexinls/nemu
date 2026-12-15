// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// A game's mods: IPS/BPS patches (translations, hacks, fixes) applied in this
// order whenever the game starts. Nemu keeps its own copy of each patch.
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Nemu

Dialog {
    id: dialog

    required property Backend backend
    required property Library library
    property string hash: ""
    property string gameTitle: ""
    property var mods: []
    readonly property bool running: hash !== "" && hash === backend.gameHash
    property bool changed: false

    function reload() { mods = hash !== "" ? library.mods(hash) : [] }

    title: qsTr("Mods for %1").arg(gameTitle)
    modal: true
    standardButtons: Dialog.Close
    onOpened: { reload(); error.text = ""; changed = false }
    Connections {
        target: dialog.library
        function onModsChanged(hash) { if (hash === dialog.hash) { dialog.reload(); dialog.changed = true } }
    }

    contentItem: ColumnLayout {
        spacing: 8
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: qsTr("Patches (.ips, .bps) are applied from top to bottom each time the game starts. A patch named after the game and lying beside it is applied first, as before.")
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 220
            clip: true
            model: dialog.mods
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                required property int index
                width: ListView.view.width
                CheckBox {
                    checked: modelData.enabled
                    onToggled: dialog.library.setModEnabled(modelData.id, checked)
                }
                Label { Layout.fillWidth: true; elide: Text.ElideMiddle; text: modelData.name }
                ToolButton { text: "↑"; enabled: index > 0; onClicked: dialog.library.moveMod(modelData.id, -1) }
                ToolButton { text: "↓"; enabled: index < dialog.mods.length - 1; onClicked: dialog.library.moveMod(modelData.id, 1) }
                ToolButton { text: "×"; onClicked: dialog.library.removeMod(modelData.id) }
            }
        }
        Label { visible: dialog.mods.length === 0; opacity: 0.6; text: qsTr("No mods for this game yet.") }
        Label { id: error; visible: text !== ""; color: "#d04040"; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        RowLayout {
            Button { text: qsTr("Add a patch..."); onClicked: patchDialog.open() }
            Item { Layout.fillWidth: true }
            Button {
                visible: dialog.running && dialog.changed
                highlighted: true
                text: qsTr("Restart the game with these mods")
                onClicked: { dialog.backend.restartGame(); dialog.changed = false; dialog.close() }
            }
        }
    }

    FileDialog {
        id: patchDialog
        title: qsTr("Add a patch")
        nameFilters: [qsTr("Patches (*.ips *.bps)"), qsTr("All files (*)")]
        onAccepted: error.text = dialog.library.addModUrl(dialog.hash, selectedFile)
    }
}
