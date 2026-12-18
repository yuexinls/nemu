// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The Qt shell's window: menus, the game picture, drag and drop, status
// toasts. Keyboard shortcuts are window-wide; the game keys go to the
// EmulatorView, which keeps the focus. (Only Qt 6.4-era QML is used here.)
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import Nukora

ApplicationWindow {
    id: window

    required property Backend backend
    // Optional (the tests run without): the game library and saved settings.
    property Library library: null
    property GameListModel games: null
    property Settings settings: null
    property Metadata metadata: null
    property Achievements achievements: null
    property ScreenshotModel screenshots: null
    property string libraryError: ""
    property bool startFullscreen: false
    property alias integerScale: view.integerScale
    readonly property bool fullscreen: visibility === Window.FullScreen
    property bool showTimer: false  // the run's timer, top right (always shown while recording or replaying)
    onShowTimerChanged: if (settings) settings.setValue("view/timer", showTimer)

    width: 768
    height: 720 + (menuBar ? menuBar.implicitHeight : 0)
    minimumWidth: 256
    minimumHeight: 240
    visible: true
    color: "black"
    title: {
        let t = backend.hasGame ? "Nukora - " + backend.gameName : (games ? "Nukora - Library" : "Nukora")
        if (backend.paused) t += " [paused]"
        else if (backend.fastForward) t += " [fast-forward]"
        else if (backend.hasGame && backend.fps > 0) t += " - " + backend.fps.toFixed(1) + " fps"
        return t
    }

    Component.onCompleted: {
        if (settings) {
            width = settings.intValue("window/width", width)
            height = settings.intValue("window/height", height)
            view.integerScale = settings.boolValue("view/integerScale", view.integerScale)
            view.tvShape = settings.boolValue("view/tvShape", false)
            view.smoothPixels = settings.boolValue("view/smooth", false)
            window.showTimer = settings.boolValue("view/timer", false)
            if (games) {
                games.sortKey = settings.intValue("library/sort", 0)
                games.favoritesOnly = settings.boolValue("library/favoritesOnly", false)
                games.showHidden = settings.boolValue("library/showHidden", false)
            }
        }
        if (startFullscreen) visibility = Window.FullScreen
        else if (settings && settings.boolValue("window/maximized", false)) visibility = Window.Maximized
        if (libraryError !== "") { errorDialog.text = libraryError; errorDialog.open() }
        // (Not a Connections handler: Connections has an "enabled" of its own.)
        if (metadata) metadata.enabledChanged.connect(() => {
            if (settings) settings.setValue("library/downloadArt", metadata.enabled)
        })
        refocus()
    }
    onClosing: {
        if (!settings) return
        settings.setValue("window/maximized", visibility === Window.Maximized)
        if (visibility === Window.Windowed) {
            settings.setValue("window/width", width)
            settings.setValue("window/height", height)
        }
        settings.sync()
    }
    onActiveChanged: backend.setWindowActive(active)

    function toggleFullscreen() {
        visibility = fullscreen ? Window.Windowed : Window.FullScreen
    }
    function toast(text) {
        toastLabel.text = text
        toastBox.opacity = 1
        toastTimer.restart()
    }
    function openAchievements(hash, title) {
        achievementsDialog.hash = hash
        achievementsDialog.gameTitle = title
        achievementsDialog.open()
    }
    function openMods(hash, title) {
        modsDialog.hash = hash
        modsDialog.gameTitle = title
        modsDialog.open()
    }
    function refocus() {
        if (backend.hasGame || !libraryLoader.visible || !libraryPage.visible) view.forceActiveFocus()
        else libraryPage.focusList()
    }

    // A menu entry that shows its shortcut on the right. The shortcuts
    // themselves are the Shortcut objects below, so they work while the menus
    // are closed (and in fullscreen, where the menu bar is hidden).
    component KeyItem: MenuItem {
        id: item
        property string keys
        contentItem: Item {
            readonly property real indent: item.checkable && item.indicator ? item.indicator.width + item.spacing : 0
            implicitWidth: indent + label.implicitWidth + 32 + keyLabel.implicitWidth
            implicitHeight: label.implicitHeight
            Label {
                id: label
                x: parent.indent
                anchors.verticalCenter: parent.verticalCenter
                // "&Open" -> "Open": & marks the Alt-key letter, which the standard
                // items hide; "&&" is a literal &.
                text: item.text.replace(/&&/g, "\u0001").replace(/&/g, "").replace(/\u0001/g, "&")
                color: item.highlighted ? item.palette.highlightedText : item.palette.windowText
                opacity: item.enabled ? 1 : 0.5
            }
            Label {
                id: keyLabel
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                text: item.keys
                color: label.color
                opacity: item.enabled ? 0.6 : 0.3
            }
        }
    }
    // A checkable entry that follows `on` again after each click (a click
    // would otherwise break the `checked` binding).
    component CheckItem: KeyItem {
        id: check
        property bool on
        signal chosen()
        checkable: true
        checked: on
        onTriggered: { chosen(); checked = Qt.binding(() => check.on) }
    }

    menuBar: MenuBar {
        visible: !window.fullscreen
        Menu {
            title: qsTr("&File")
            onClosed: window.refocus()
            KeyItem { text: qsTr("&Open..."); keys: "Ctrl+O"; onTriggered: openDialog.open() }
            KeyItem { text: qsTr("Back to the &library"); keys: "Ctrl+L"; enabled: backend.hasGame && window.games !== null; onTriggered: backend.closeGame() }
            MenuSeparator {}
            KeyItem { text: qsTr("&Add a game folder..."); enabled: window.library !== null; onTriggered: folderDialog.open() }
            KeyItem { text: qsTr("Game &folders..."); enabled: window.library !== null; onTriggered: foldersDialog.open() }
            KeyItem { text: qsTr("&Rescan the library"); enabled: window.library !== null && !window.library.scanning; onTriggered: window.library.rescan() }
            MenuSeparator {}
            KeyItem { text: qsTr("Save &screenshot"); keys: "F12"; enabled: backend.hasGame; onTriggered: backend.screenshot() }
            KeyItem { text: qsTr("Se&ttings..."); keys: "Ctrl+,"; onTriggered: settingsDialog.open() }
            MenuSeparator {}
            KeyItem { text: qsTr("&Quit"); keys: "Ctrl+Q"; onTriggered: Qt.quit() }
        }
        Menu {
            title: qsTr("&Emulation")
            onClosed: window.refocus()
            KeyItem { text: backend.paused ? qsTr("&Resume") : qsTr("&Pause"); keys: "P"; enabled: backend.hasGame; onTriggered: backend.paused = !backend.paused }
            KeyItem { text: qsTr("R&eset"); keys: "R"; enabled: backend.hasGame; onTriggered: backend.reset() }
            KeyItem { text: qsTr("Fast-forward (hold)"); keys: "Tab"; enabled: false }
            MenuSeparator {}
            KeyItem { text: qsTr("&Save state"); keys: "F5"; enabled: backend.hasGame; onTriggered: backend.saveState() }
            KeyItem { text: qsTr("&Load state"); keys: "F8"; enabled: backend.hasGame; onTriggered: backend.loadState() }
            MenuSeparator {}
            KeyItem { text: qsTr("Start a recordin&g"); enabled: backend.hasGame && backend.movieMode === 0; onTriggered: backend.recordMovie() }
            KeyItem { text: qsTr("Play a recor&ding..."); enabled: backend.hasGame && backend.movieMode === 0; onTriggered: movieDialog.open() }
            KeyItem {
                text: backend.movieMode === 2 ? qsTr("S&top the replay") : qsTr("S&top the recording")
                enabled: backend.movieMode !== 0
                onTriggered: backend.stopMovie()
            }
            MenuSeparator {}
            KeyItem { text: qsTr("&Cheats..."); enabled: backend.hasGame && window.library !== null; onTriggered: cheatsDialog.open() }
            KeyItem { text: qsTr("&Mods..."); enabled: backend.hasGame && window.library !== null; onTriggered: window.openMods(backend.gameHash, backend.gameName) }
            KeyItem { text: qsTr("Ac&hievements..."); enabled: window.achievements !== null; onTriggered: achievementsDialog.open() }
            Menu {
                title: qsTr("State s&lot")
                CheckItem { text: qsTr("Slot 1"); keys: "1"; on: backend.slot === 1; onChosen: backend.slot = 1 }
                CheckItem { text: qsTr("Slot 2"); keys: "2"; on: backend.slot === 2; onChosen: backend.slot = 2 }
                CheckItem { text: qsTr("Slot 3"); keys: "3"; on: backend.slot === 3; onChosen: backend.slot = 3 }
                CheckItem { text: qsTr("Slot 4"); keys: "4"; on: backend.slot === 4; onChosen: backend.slot = 4 }
            }
        }
        Menu {
            title: qsTr("&View")
            onClosed: window.refocus()
            KeyItem { text: qsTr("&Fullscreen"); keys: "F11"; onTriggered: window.toggleFullscreen() }
            CheckItem { text: qsTr("&Integer scaling"); on: view.integerScale; onChosen: view.integerScale = !view.integerScale }
            CheckItem { text: qsTr("&TV pixel shape"); on: view.tvShape; onChosen: view.tvShape = !view.tvShape }
            CheckItem { text: qsTr("&Mute"); keys: "M"; on: backend.muted; onChosen: backend.muted = !backend.muted }
            CheckItem { text: qsTr("Show the &timer"); on: window.showTimer; onChosen: window.showTimer = !window.showTimer }
        }
        Menu {
            title: qsTr("&Help")
            onClosed: window.refocus()
            MenuItem { text: qsTr("&Controls..."); onTriggered: controlsDialog.open() }
            MenuItem { text: qsTr("C&redits..."); onTriggered: creditsDialog.open() }
            MenuItem { text: qsTr("&About Nukora..."); onTriggered: aboutDialog.open() }
        }
    }

    Shortcut { sequence: StandardKey.Open; onActivated: openDialog.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsDialog.open() }
    Shortcut { sequence: "Ctrl+L"; enabled: backend.hasGame && window.games !== null; onActivated: backend.closeGame() }
    Shortcut { sequence: StandardKey.Find; enabled: libraryLoader.visible; onActivated: libraryPage.focusSearchTab() }
    // The game's keys only while a game runs (in the library, 1-4 or R mean nothing).
    Shortcut { sequence: "F12"; enabled: backend.hasGame; onActivated: backend.screenshot() }
    Shortcut { sequence: "P"; enabled: backend.hasGame; onActivated: backend.paused = !backend.paused }
    Shortcut { sequence: "R"; enabled: backend.hasGame; onActivated: backend.reset() }
    Shortcut { sequence: "F5"; enabled: backend.hasGame; onActivated: backend.saveState() }
    Shortcut { sequence: "F8"; enabled: backend.hasGame; onActivated: backend.loadState() }
    Shortcut { sequence: "1"; enabled: backend.hasGame; onActivated: backend.slot = 1 }
    Shortcut { sequence: "2"; enabled: backend.hasGame; onActivated: backend.slot = 2 }
    Shortcut { sequence: "3"; enabled: backend.hasGame; onActivated: backend.slot = 3 }
    Shortcut { sequence: "4"; enabled: backend.hasGame; onActivated: backend.slot = 4 }
    Shortcut { sequence: "M"; enabled: backend.hasGame; onActivated: backend.muted = !backend.muted }
    Shortcut { sequence: "F11"; onActivated: window.toggleFullscreen() }
    Shortcut { sequence: "Esc"; enabled: window.fullscreen; onActivated: window.visibility = Window.Windowed }

    EmulatorView {
        id: view
        objectName: "view"
        anchors.fill: parent
        backend: window.backend
        focus: true
        visible: window.backend.hasGame || window.games === null

        // The run's timer, and what a recording is doing.
        Rectangle {
            objectName: "runTimer"
            anchors.top: parent.top
            anchors.right: parent.right
            anchors.margins: 8
            visible: window.backend.hasGame && (window.showTimer || window.backend.movieMode !== 0)
            width: timerRow.implicitWidth + 16
            height: timerRow.implicitHeight + 8
            radius: 4
            color: "#a0000000"
            Row {
                id: timerRow
                anchors.centerIn: parent
                spacing: 8
                Label {
                    visible: window.backend.movieMode !== 0
                    color: window.backend.movieMode === 1 ? "#ff5050" : "#60c0ff"
                    font.bold: true
                    text: window.backend.movieMode === 1 ? qsTr("\u25CF REC")
                                                         : qsTr("\u25B6 REPLAY")
                }
                Label {
                    color: "white"
                    font.family: Qt.platform.os === "windows" ? "Consolas" : "monospace"
                    font.pixelSize: 16
                    text: window.backend.runTime + (window.backend.movieMode === 2 ? " / " + window.backend.movieLength : "")
                }
            }
        }

        Label {
            anchors.centerIn: parent
            visible: !window.backend.hasGame
            horizontalAlignment: Text.AlignHCenter
            color: "#9a9a9a"
            font.pixelSize: 18
            text: qsTr("Open a game with Ctrl+O,\nor drop one on this window.")
        }
    }

    Loader {
        id: libraryLoader
        anchors.fill: parent
        active: window.games !== null && window.library !== null
        visible: active && !window.backend.hasGame
        sourceComponent: ColumnLayout {  // Library | Screenshots
            property alias page: libPage
            spacing: 0
            TabBar {
                id: pages
                objectName: "pageTabs"
                Layout.fillWidth: true
                visible: window.screenshots !== null
                TabButton { text: qsTr("Library") }
                TabButton { text: qsTr("Screenshots") }
            }
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: pages.currentIndex
                LibraryPage {
                    id: libPage
                    games: window.games
                    library: window.library
                    metadata: window.metadata
                    onPlay: (path) => window.backend.openFile(path)
                    onAddFolderRequested: folderDialog.open()
                    onManageFoldersRequested: foldersDialog.open()
                    onModsRequested: (hash, title) => window.openMods(hash, title)
                    onAchievementsRequested: (hash, title) => window.openAchievements(hash, title)
                    function focusSearchTab() { pages.currentIndex = 0; focusSearch() }
                }
                Loader {
                    active: window.screenshots !== null
                    sourceComponent: ScreenshotsPage { shots: window.screenshots }
                }
            }
        }
    }
    // The library page's functions, or harmless stand-ins without a library.
    readonly property var libraryPage: libraryLoader.item ? libraryLoader.item.page
        : ({ visible: false, focusList: function() {}, focusSearch: function() {}, focusSearchTab: function() {} })

    Connections {
        target: window.backend
        function onGameChanged() { window.refocus() }
        function onMutedChanged() { if (window.settings) window.settings.setValue("audio/mute", window.backend.muted) }
        function onSlotChanged() { if (window.settings) window.settings.setValue("states/slot", window.backend.slot) }
        function onVolumeChanged() { if (window.settings) window.settings.setValue("audio/volume", window.backend.volume) }
        function onNoSpriteLimitChanged() { if (window.settings) window.settings.setValue("video/noSpriteLimit", window.backend.noSpriteLimit) }
        function onBindingsChanged() { if (window.settings) window.settings.setValue("input/bindings", window.backend.bindingsText()) }
    }
    Connections {
        target: view
        function onIntegerScaleChanged() { if (window.settings) window.settings.setValue("view/integerScale", view.integerScale) }
        function onTvShapeChanged() { if (window.settings) window.settings.setValue("view/tvShape", view.tvShape) }
        function onSmoothPixelsChanged() { if (window.settings) window.settings.setValue("view/smooth", view.smoothPixels) }
    }
    Connections {
        target: window.games
        ignoreUnknownSignals: true
        function onViewChanged() {
            if (!window.settings) return
            window.settings.setValue("library/sort", window.games.sortKey)
            window.settings.setValue("library/favoritesOnly", window.games.favoritesOnly)
            window.settings.setValue("library/showHidden", window.games.showHidden)
        }
    }

    DropArea {
        anchors.fill: parent
        onEntered: (drag) => { if (drag.hasUrls) drag.accept(Qt.CopyAction) }
        onDropped: (drop) => {
            if (drop.hasUrls && drop.urls.length > 0) {
                drop.accept(Qt.CopyAction)
                backend.openUrl(drop.urls[0])
                window.requestActivate()
                window.refocus()
            }
        }
    }

    Rectangle {
        id: toastBox
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 16
        width: toastLabel.implicitWidth + 24
        height: toastLabel.implicitHeight + 12
        radius: 6
        color: "#d0202020"
        opacity: 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: 200 } }
        Label { id: toastLabel; anchors.centerIn: parent; color: "white" }
        Timer { id: toastTimer; interval: 2000; onTriggered: toastBox.opacity = 0 }
    }

    Connections {
        target: window.backend
        function onMessage(text) { window.toast(text) }
        function onError(text) { errorDialog.text = text; errorDialog.open() }
    }

    FileDialog {
        id: openDialog
        title: qsTr("Open a game")
        nameFilters: backend.nameFilters
        onAccepted: { backend.openUrl(selectedFile); window.refocus() }
        onRejected: window.refocus()
    }

    FileDialog {
        id: movieDialog
        title: qsTr("Play a recording")
        nameFilters: [qsTr("Nukora recordings (*.nkr)"), qsTr("All files (*)")]
        currentFolder: backend.recordingsFolder
        onAccepted: { backend.playMovie(selectedFile); window.refocus() }
        onRejected: window.refocus()
    }

    SettingsDialog {
        id: settingsDialog
        objectName: "settingsDialog"
        backend: window.backend
        view: view
        metadata: window.metadata
        achievements: window.achievements
        anchors.centerIn: parent
        width: Math.min(window.width - 40, 640)
        height: Math.min(window.height - 40, 600)
        onClosed: window.refocus()
    }

    Loader {  // (needs a library)
        id: cheatsLoader
        active: window.library !== null
        sourceComponent: CheatsDialog {
            objectName: "cheatsDialog"
            backend: window.backend
            library: window.library
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(window.width - 40, 620)
            height: Math.min(window.height - 40, 520)
            onClosed: window.refocus()
        }
    }
    readonly property var cheatsDialog: cheatsLoader.item ? cheatsLoader.item : ({ open: function() {} })
    Loader {
        id: modsLoader
        active: window.library !== null
        sourceComponent: ModsDialog {
            backend: window.backend
            library: window.library
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(window.width - 40, 620)
            height: Math.min(window.height - 40, 480)
            onClosed: window.refocus()
        }
    }
    readonly property var modsDialog: modsLoader.item ? modsLoader.item : ({ open: function() {} })

    Loader {
        id: achievementsLoader
        active: window.achievements !== null
        sourceComponent: AchievementsDialog {
            objectName: "achievementsDialog"
            achievements: window.achievements
            library: window.library
            backend: window.backend
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(window.width - 40, 620)
            height: Math.min(window.height - 40, 560)
            onClosed: window.refocus()
        }
    }
    readonly property var achievementsDialog: achievementsLoader.item ? achievementsLoader.item
        : ({ open: function() {}, hash: "", gameTitle: "" })
    Connections {
        target: window.achievements
        ignoreUnknownSignals: true
        function onMessage(text) { window.toast(text) }
        function onUnlocked(title, description, points, badge) {
            achievementCard.show(title, description, points, window.library ? window.library.localBadge(badge) : badge)
        }
    }
    AchievementCard {
        id: achievementCard
        objectName: "achievementCardHost"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: 16
        width: Math.min(360, window.width - 32)
        z: 10
    }

    FolderDialog {
        id: folderDialog
        title: qsTr("Add a folder with games")
        onAccepted: { if (window.library) window.library.addFolderUrl(selectedFolder); window.refocus() }
        onRejected: window.refocus()
    }

    Dialog {
        id: foldersDialog
        title: qsTr("Game folders")
        anchors.centerIn: parent
        modal: true
        width: Math.min(window.width - 40, 560)
        standardButtons: Dialog.Close
        onClosed: window.refocus()
        ColumnLayout {
            anchors.fill: parent
            spacing: 8
            Repeater {
                model: window.library ? window.library.folders : []
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: window.library.displayPath(parent.modelData)
                        elide: Text.ElideMiddle
                    }
                    Button { text: qsTr("Remove"); onClicked: window.library.removeFolder(parent.modelData) }
                }
            }
            Label {
                visible: !window.library || window.library.folders.length === 0
                opacity: 0.6
                text: qsTr("No folders yet")
            }
            Button { text: qsTr("Add a folder..."); onClicked: folderDialog.open() }
        }
    }

    MessageDialog {
        id: errorDialog
        title: "Nukora"
        buttons: MessageDialog.Ok
        onAccepted: window.refocus()
    }

    Dialog {
        id: controlsDialog
        title: qsTr("Controls")
        anchors.centerIn: parent
        modal: true
        standardButtons: Dialog.Close
        onClosed: window.refocus()
        Grid {
            columns: 3
            columnSpacing: 24
            rowSpacing: 6
            Repeater {
                model: [
                    qsTr("Button"), qsTr("Keyboard"), qsTr("Gamepad"),
                    qsTr("D-pad"), qsTr("Arrows or WASD"), qsTr("D-pad or left stick"),
                    qsTr("A"), "X", qsTr("East (B on Xbox)"),
                    qsTr("B"), "Z", qsTr("South (A on Xbox)"),
                    qsTr("X (SNES; NES: A)"), "V", qsTr("North (Y on Xbox)"),
                    qsTr("Y (SNES; NES: B)"), "C", qsTr("West (X on Xbox)"),
                    qsTr("L, R (SNES)"), "Q, E", qsTr("Shoulder buttons"),
                    qsTr("Start"), qsTr("Enter"), qsTr("Start"),
                    qsTr("Select"), qsTr("Right Shift"), qsTr("Back")
                ]
                Label { text: modelData; font.bold: index < 3 }
            }
        }
    }

    CreditsDialog {
        id: creditsDialog
        objectName: "creditsDialog"
        anchors.centerIn: parent
        width: Math.min(window.width - 40, 560)
        onClosed: window.refocus()
    }

    Dialog {
        id: aboutDialog
        title: qsTr("About Nukora")
        anchors.centerIn: parent
        modal: true
        standardButtons: Dialog.Close
        onClosed: window.refocus()
        Label {
            text: qsTr("Nukora - an accuracy-first emulator for Nintendo consoles.\n" +
                       "Licensed under the Mozilla Public License 2.0.\n\n" +
                       "Thank you for being part of Nukora! 🩷")
        }
    }
}
