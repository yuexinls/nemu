// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The running game's cheats: add a code (Game Genie letters or address:value),
// switch codes on and off, remove them. Changes apply at once; the list is
// kept per game in the library.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Nemu

Dialog {
    id: dialog

    required property Backend backend
    required property Library library
    property var cheats: []

    function reload() { cheats = backend.gameHash !== "" ? library.cheats(backend.gameHash) : [] }
    function add() {
        const problem = backend.checkCheat(code.text)
        if (problem !== "") { error.text = problem; return }
        library.addCheat(backend.gameHash, code.text, name.text)
        code.text = ""
        name.text = ""
        error.text = ""
        code.forceActiveFocus()
    }

    title: qsTr("Cheats for %1").arg(backend.gameName)
    modal: true
    standardButtons: Dialog.Close
    onOpened: { reload(); error.text = ""; code.forceActiveFocus() }
    Connections {
        target: dialog.library
        function onCheatsChanged(hash) { if (hash === dialog.backend.gameHash) dialog.reload() }
    }

    contentItem: ColumnLayout {
        spacing: 8
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            opacity: 0.7
            text: qsTr("Game Genie codes (6 or 8 letters, like SXIOPO), or address:value in hex for RAM (like 0075:09). Several codes in one entry: separate them with +.")
        }
        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: code
                objectName: "cheatCode"
                Layout.fillWidth: true
                placeholderText: qsTr("Code")
                onAccepted: dialog.add()
            }
            TextField {
                id: name
                Layout.preferredWidth: 200
                placeholderText: qsTr("What it does (optional)")
                onAccepted: dialog.add()
            }
            Button { text: qsTr("Add"); enabled: code.text.trim() !== ""; onClicked: dialog.add() }
        }
        Label { id: error; objectName: "cheatError"; visible: text !== ""; color: "#d04040"; Layout.fillWidth: true; wrapMode: Text.WordWrap }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 260
            clip: true
            model: dialog.cheats
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                width: ListView.view.width
                CheckBox {
                    checked: modelData.enabled
                    onToggled: dialog.library.setCheatEnabled(modelData.id, checked)
                }
                Label {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    text: modelData.name !== "" ? modelData.name + "   —   " + modelData.code : modelData.code
                }
                ToolButton {
                    text: "×"
                    onClicked: dialog.library.removeCheat(modelData.id)
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Remove")
                }
            }
        }
        Label {
            visible: dialog.cheats.length === 0
            opacity: 0.6
            text: qsTr("No cheats for this game yet.")
        }
    }
}
