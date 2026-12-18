// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Every screenshot, newest first, any console. Click one to see it large.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Nukora

Pane {
    id: page

    required property ScreenshotModel shots
    property var selected: ({})

    padding: 0
    onVisibleChanged: if (visible) shots.refresh()

    GridView {
        id: grid
        objectName: "screenshotGrid"
        anchors.fill: parent
        anchors.margins: 12
        clip: true
        model: page.shots
        cellWidth: Math.max(180, Math.floor(width / Math.max(1, Math.floor(width / 230))))
        cellHeight: cellWidth * 240 / 256 + 46
        ScrollBar.vertical: ScrollBar {}
        delegate: ItemDelegate {
            id: tile
            required property string url
            required property string path
            required property string title
            required property string system
            required property string timeText
            width: grid.cellWidth
            height: grid.cellHeight
            padding: 6
            contentItem: ColumnLayout {
                spacing: 4
                Image {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    source: tile.url
                    sourceSize.width: 320
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
                Label { Layout.fillWidth: true; text: tile.title; elide: Text.ElideRight; font.bold: true }
                Label {
                    Layout.fillWidth: true
                    text: (tile.system !== "" ? tile.system + "  ·  " : "") + tile.timeText
                    opacity: 0.6
                    font.pixelSize: 11
                    elide: Text.ElideRight
                }
            }
            onClicked: {
                page.selected = { url: tile.url, path: tile.path, title: tile.title }
                viewer.open()
            }
        }
    }

    Label {
        anchors.centerIn: parent
        visible: page.shots.count === 0
        opacity: 0.6
        font.pixelSize: 16
        text: qsTr("No screenshots yet  ·  F12 in a game")
    }

    Popup {
        id: viewer
        objectName: "screenshotViewer"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? parent.width * 0.9 : 800
        height: parent ? parent.height * 0.9 : 600
        modal: true
        padding: 12
        contentItem: ColumnLayout {
            spacing: 8
            Image {
                Layout.fillWidth: true
                Layout.fillHeight: true
                source: page.selected.url || ""
                fillMode: Image.PreserveAspectFit
                smooth: false  // pixels stay pixels
            }
            RowLayout {
                Label { text: page.selected.title || ""; font.bold: true; Layout.fillWidth: true; elide: Text.ElideRight }
                Button {
                    text: qsTr("Copy")
                    onClicked: if (page.shots.copyImage(page.selected.path)) copied.restart()
                    ToolTip.visible: copied.running
                    ToolTip.text: qsTr("Copied")
                    Timer { id: copied; interval: 1500 }
                }
                Button { text: qsTr("Show in folder"); onClicked: Qt.openUrlExternally(page.shots.folderUrl(page.selected.path)) }
                Button { text: qsTr("Delete"); onClicked: { page.shots.remove(page.selected.path); viewer.close() } }
                Button { text: qsTr("Close"); onClicked: viewer.close() }
            }
        }
    }
}
