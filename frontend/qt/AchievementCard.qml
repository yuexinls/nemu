// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// An earned achievement: its badge, title, description and points slide in
// at the top right for a few seconds; several in a row wait their turn.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: card

    property var queue: []
    property var current: ({})

    function show(title, description, points, badge) {
        queue.push({ title: title, description: description, points: points, badge: badge })
        if (!timer.running && box.opacity === 0) next()
    }
    function next() {
        if (queue.length === 0) return
        current = queue.shift()
        box.opacity = 1
        box.x = 0
        timer.restart()
    }

    implicitWidth: 360
    implicitHeight: box.height

    Timer {
        id: timer
        interval: 5000
        onTriggered: { box.opacity = 0; box.x = 40; gap.restart() }
    }
    Timer { id: gap; interval: 450; onTriggered: card.next() }

    Rectangle {
        id: box
        objectName: "achievementCard"
        width: card.width
        height: row.implicitHeight + 20
        x: 40
        opacity: 0
        visible: opacity > 0
        radius: 8
        color: "#e81c1e26"
        border.color: "#d8b450"
        border.width: 1
        Behavior on opacity { NumberAnimation { duration: 300 } }
        Behavior on x { NumberAnimation { duration: 300; easing.type: Easing.OutCubic } }

        RowLayout {
            id: row
            anchors.fill: parent
            anchors.margins: 10
            spacing: 12
            Item {
                Layout.preferredWidth: 64
                Layout.preferredHeight: 64
                Image {
                    id: badge
                    anchors.fill: parent
                    source: card.current.badge || ""
                    asynchronous: true
                    fillMode: Image.PreserveAspectFit
                }
                Label {  // no badge (offline): a star
                    anchors.centerIn: parent
                    visible: badge.status !== Image.Ready
                    text: "★"
                    color: "#d8b450"
                    font.pixelSize: 40
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: qsTr("Achievement unlocked"); color: "#d8b450"; font.pixelSize: 11 }
                Label {
                    Layout.fillWidth: true
                    text: card.current.title || ""
                    color: "white"
                    font.bold: true
                    font.pixelSize: 15
                    elide: Text.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    text: card.current.description || ""
                    color: "#d0d0d0"
                    wrapMode: Text.WordWrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
                Label { text: qsTr("%1 points").arg(card.current.points || 0); color: "#a0a0a0"; font.pixelSize: 11 }
            }
        }
    }
}
