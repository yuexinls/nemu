// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The game library: a toolbar (search, sort, favorites, hidden games, rescan,
// folders) over a list of games with their snapshot, title, tags, system,
// time played and last played. Enter or a double-click plays; right-click
// for more. Shown in the main window whenever no game is running.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Nukora

Pane {  // (a Pane, not an Item: the style's page background, not the game's black)
    id: page
    padding: 0

    required property GameListModel games
    required property Library library
    property Metadata metadata: null
    signal play(string path)
    signal addFolderRequested()
    signal manageFoldersRequested()
    signal modsRequested(string hash, string title)
    signal achievementsRequested(string hash, string title)

    function focusList() { list.forceActiveFocus() }
    function focusSearch() { search.forceActiveFocus(); search.selectAll() }
    function playCurrent() {
        if (list.currentIndex >= 0 && list.currentIndex < list.count)
            page.play(games.get(list.currentIndex).path)
    }
    // The game a context menu is about (a snapshot of its roles).
    property var menuGame: ({})

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        ToolBar {
            Layout.fillWidth: true
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 8

                TextField {
                    id: search
                    objectName: "search"
                    Layout.preferredWidth: 240
                    placeholderText: qsTr("Search (Ctrl+F)")
                    text: page.games.search
                    onTextEdited: page.games.search = text
                    Keys.onDownPressed: page.focusList()
                    Keys.onReturnPressed: { page.focusList(); page.playCurrent() }
                    Keys.onEscapePressed: { text = ""; page.games.search = ""; page.focusList() }
                }
                ComboBox {
                    Layout.preferredWidth: 150
                    model: [qsTr("Name"), qsTr("Last played"), qsTr("Time played"), qsTr("Recently added")]
                    currentIndex: page.games.sortKey
                    onActivated: (index) => { page.games.sortKey = index; page.focusList() }
                }
                ToolButton {
                    text: qsTr("★ Favorites")
                    checkable: true
                    checked: page.games.favoritesOnly
                    onToggled: page.games.favoritesOnly = checked
                }
                ToolButton {
                    visible: page.games.hiddenCount > 0 || page.games.showHidden
                    text: qsTr("Hidden (%1)").arg(page.games.hiddenCount)
                    checkable: true
                    checked: page.games.showHidden
                    onToggled: page.games.showHidden = checked
                }
                Item { Layout.fillWidth: true }
                BusyIndicator {
                    running: page.library.scanning || (page.metadata !== null && page.metadata.busy)
                    visible: running
                    implicitWidth: 28
                    implicitHeight: 28
                }
                Label {
                    opacity: 0.7
                    text: page.games.count === page.games.total
                          ? (page.games.total === 1 ? qsTr("1 game") : qsTr("%1 games").arg(page.games.total))
                          : qsTr("%1 of %2").arg(page.games.count).arg(page.games.total)
                }
                ToolButton {
                    text: qsTr("Rescan")
                    enabled: !page.library.scanning && page.library.folders.length > 0
                    onClicked: page.library.rescan()
                }
                ToolButton {
                    text: qsTr("Folders...")
                    onClicked: page.manageFoldersRequested()
                }
            }
        }

        ListView {
            id: list
            objectName: "gameList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            focus: true
            model: page.games
            keyNavigationEnabled: true
            highlightMoveDuration: 0
            currentIndex: count > 0 ? 0 : -1
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            Keys.onReturnPressed: page.playCurrent()
            Keys.onEnterPressed: page.playCurrent()
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_Home) { currentIndex = 0; event.accepted = true }
                else if (event.key === Qt.Key_End) { currentIndex = count - 1; event.accepted = true }
            }

            delegate: ItemDelegate {
                id: row
                required property int index
                required property string hash
                required property string title
                required property var tags
                required property string systemName
                required property string path
                required property string playedText
                required property string lastPlayedText
                required property bool favorite
                required property bool hidden
                required property string snapshot
                required property string boxart
                required property int achTotal
                required property int achUnlocked
                required property var achBadges
                readonly property string picture: boxart !== "" ? boxart : snapshot

                width: ListView.view.width
                height: 108
                highlighted: ListView.isCurrentItem
                onClicked: { list.currentIndex = index; list.forceActiveFocus() }
                onDoubleClicked: page.play(path)
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: {
                        list.currentIndex = row.index
                        page.menuGame = page.games.get(row.index)
                        gameMenu.popup()
                    }
                }

                contentItem: RowLayout {
                    spacing: 14
                    Rectangle {  // box art, else the snapshot, else the system's name
                        Layout.preferredWidth: 102
                        Layout.preferredHeight: 96
                        color: "#202020"
                        radius: 3
                        clip: true
                        Image {
                            anchors.fill: parent
                            source: row.picture
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            asynchronous: true
                            visible: status === Image.Ready
                        }
                        Label {
                            anchors.centerIn: parent
                            width: parent.width - 8
                            visible: row.picture === ""
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: row.systemName
                            color: "#8a8a8a"
                            font.pixelSize: 11
                        }
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 5
                        Label {
                            Layout.fillWidth: true
                            text: row.title
                            elide: Text.ElideRight
                            font.pixelSize: 17
                            font.bold: true
                            opacity: row.hidden ? 0.5 : 1
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 4
                            visible: row.tags.length > 0
                            Repeater {
                                model: row.tags
                                delegate: Rectangle {
                                    required property string modelData
                                    radius: 3
                                    color: "#33808080"
                                    implicitWidth: tagText.implicitWidth + 10
                                    implicitHeight: tagText.implicitHeight + 4
                                    Label {
                                        id: tagText
                                        anchors.centerIn: parent
                                        text: parent.modelData
                                        font.pixelSize: 11
                                    }
                                }
                            }
                        }
                        Label {
                            text: row.systemName + (row.hidden ? qsTr("  ·  hidden") : "")
                            opacity: 0.65
                            font.pixelSize: 12
                        }
                        Row {  // the latest achievements earned, then how many more
                            objectName: "achievementBadges"
                            visible: row.achTotal > 0
                            spacing: 4
                            Repeater {
                                model: row.achBadges
                                delegate: Image {
                                    required property string modelData
                                    width: 22
                                    height: 22
                                    source: modelData
                                    asynchronous: true
                                    fillMode: Image.PreserveAspectFit
                                }
                            }
                            Label {
                                anchors.verticalCenter: parent.verticalCenter
                                readonly property int more: row.achUnlocked - row.achBadges.length
                                visible: more > 0 || row.achUnlocked === 0
                                text: row.achUnlocked === 0 ? qsTr("0 of %1 achievements").arg(row.achTotal) : "+" + more
                                opacity: 0.65
                                font.pixelSize: 12
                            }
                            HoverHandler { id: badgesHover }
                            ToolTip.visible: badgesHover.hovered
                            ToolTip.delay: 400
                            ToolTip.text: qsTr("%1 of %2 achievements").arg(row.achUnlocked).arg(row.achTotal)
                        }
                    }
                    ColumnLayout {
                        Layout.preferredWidth: 190
                        spacing: 4
                        Label { text: qsTr("Played: %1").arg(row.playedText); font.pixelSize: 12 }
                        Label { text: qsTr("Last played: %1").arg(row.lastPlayedText); font.pixelSize: 12; opacity: 0.75 }
                    }
                    ToolButton {
                        text: row.favorite ? "★" : "☆"
                        font.pixelSize: 20
                        focusPolicy: Qt.NoFocus
                        onClicked: page.library.setFavorite(row.hash, !row.favorite)
                        ToolTip.visible: hovered
                        ToolTip.delay: 600
                        ToolTip.text: row.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
                    }
                }
            }
        }
    }

    // Nothing to show yet: point at the one thing to do.
    ColumnLayout {
        anchors.centerIn: parent
        visible: page.games.total === 0
        spacing: 14
        Label {
            Layout.alignment: Qt.AlignHCenter
            horizontalAlignment: Text.AlignHCenter
            font.pixelSize: 18
            text: page.library.scanning ? qsTr("Looking for games...")
                  : page.library.folders.length === 0 ? qsTr("Add a folder with your games,\nor drop a game on this window.")
                  : qsTr("No games found in your folders.")
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            visible: !page.library.scanning
            text: qsTr("Add a folder...")
            highlighted: true
            onClicked: page.addFolderRequested()
        }
    }
    Label {
        anchors.centerIn: parent
        visible: page.games.total > 0 && page.games.count === 0
        opacity: 0.7
        font.pixelSize: 16
        text: qsTr("No games match.")
    }

    Menu {
        id: gameMenu
        onClosed: page.focusList()
        MenuItem { text: qsTr("Play"); onTriggered: page.play(page.menuGame.path) }
        MenuItem {
            text: page.menuGame.favorite ? qsTr("Remove from favorites") : qsTr("Add to favorites")
            onTriggered: page.library.setFavorite(page.menuGame.hash, !page.menuGame.favorite)
        }
        MenuItem {
            text: page.menuGame.hidden ? qsTr("Show in the library") : qsTr("Hide from the library")
            onTriggered: page.library.setHidden(page.menuGame.hash, !page.menuGame.hidden)
        }
        MenuItem {
            text: qsTr("Achievements...")
            enabled: (page.menuGame.achTotal || 0) > 0
            onTriggered: page.achievementsRequested(page.menuGame.hash, page.menuGame.title)
        }
        MenuItem {
            text: qsTr("Mods...")
            onTriggered: page.modsRequested(page.menuGame.hash, page.menuGame.title)
        }
        MenuSeparator {}
        MenuItem {
            text: qsTr("Show in folder")
            onTriggered: Qt.openUrlExternally(page.library.folderUrl(page.menuGame.path))
        }
    }
}
