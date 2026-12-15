// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The running game's RetroAchievements: badge, title, description, points,
// unlocked or not (unlocked first). Softcore only (see Achievements).
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Nemu

Dialog {
    id: dialog

    required property Achievements achievements
    property var items: []

    function reload() { items = achievements.achievementList() }

    title: qsTr("Achievements")
    modal: true
    standardButtons: Dialog.Close
    onOpened: reload()
    Connections {
        target: dialog.achievements
        function onProgressChanged() { if (dialog.visible) dialog.reload() }
    }

    contentItem: ColumnLayout {
        spacing: 8
        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: !dialog.achievements.loggedIn ? qsTr("Sign in to RetroAchievements in File > Settings > Achievements.")
                  : dialog.achievements.gameStatus !== "" ? dialog.achievements.gameStatus
                  : qsTr("%1 of %2 unlocked (softcore)").arg(dialog.achievements.unlockedCount).arg(dialog.achievements.totalCount)
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: 380
            clip: true
            spacing: 6
            model: dialog.items
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                required property var modelData
                width: ListView.view.width
                spacing: 10
                Image {
                    Layout.preferredWidth: 48
                    Layout.preferredHeight: 48
                    source: modelData.badge
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                    opacity: modelData.unlocked ? 1 : 0.6
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label { Layout.fillWidth: true; text: modelData.title; font.bold: true; elide: Text.ElideRight }
                    Label { Layout.fillWidth: true; text: modelData.description; wrapMode: Text.WordWrap; opacity: 0.75 }
                    Label { visible: modelData.progress !== ""; text: modelData.progress; opacity: 0.6; font.pixelSize: 11 }
                }
                Label {
                    text: (modelData.unlocked ? "✓  " : "") + qsTr("%1 pts").arg(modelData.points)
                    opacity: modelData.unlocked ? 1 : 0.6
                }
            }
        }
    }
}
