// Copyright (c) 2026 Nemu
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
import QtQuick.Window
import Nemu

ApplicationWindow {
    id: window

    required property Backend backend
    property bool startFullscreen: false
    property alias integerScale: view.integerScale
    readonly property bool fullscreen: visibility === Window.FullScreen

    width: 768
    height: 720 + (menuBar ? menuBar.implicitHeight : 0)
    minimumWidth: 256
    minimumHeight: 240
    visible: true
    color: "black"
    title: {
        let t = backend.hasGame ? "Nemu - " + backend.gameName : "Nemu"
        if (backend.paused) t += " [paused]"
        else if (backend.fastForward) t += " [fast-forward]"
        else if (backend.hasGame && backend.fps > 0) t += " - " + backend.fps.toFixed(1) + " fps"
        return t
    }

    Component.onCompleted: if (startFullscreen) visibility = Window.FullScreen
    onActiveChanged: backend.setWindowActive(active)

    function toggleFullscreen() {
        visibility = fullscreen ? Window.Windowed : Window.FullScreen
    }
    function toast(text) {
        toastLabel.text = text
        toastBox.opacity = 1
        toastTimer.restart()
    }
    function refocus() { view.forceActiveFocus() }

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
            MenuSeparator {}
            KeyItem { text: qsTr("Save &screenshot"); keys: "F12"; enabled: backend.hasGame; onTriggered: backend.screenshot() }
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
            CheckItem { text: qsTr("&Mute"); keys: "M"; on: backend.muted; onChosen: backend.muted = !backend.muted }
        }
        Menu {
            title: qsTr("&Help")
            onClosed: window.refocus()
            MenuItem { text: qsTr("&Controls..."); onTriggered: controlsDialog.open() }
            MenuItem { text: qsTr("&About Nemu..."); onTriggered: aboutDialog.open() }
        }
    }

    Shortcut { sequence: StandardKey.Open; onActivated: openDialog.open() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: Qt.quit() }
    Shortcut { sequence: "F12"; onActivated: backend.screenshot() }
    Shortcut { sequence: "P"; onActivated: backend.paused = !backend.paused }
    Shortcut { sequence: "R"; onActivated: backend.reset() }
    Shortcut { sequence: "F5"; onActivated: backend.saveState() }
    Shortcut { sequence: "F8"; onActivated: backend.loadState() }
    Shortcut { sequence: "1"; onActivated: backend.slot = 1 }
    Shortcut { sequence: "2"; onActivated: backend.slot = 2 }
    Shortcut { sequence: "3"; onActivated: backend.slot = 3 }
    Shortcut { sequence: "4"; onActivated: backend.slot = 4 }
    Shortcut { sequence: "M"; onActivated: backend.muted = !backend.muted }
    Shortcut { sequence: "F11"; onActivated: window.toggleFullscreen() }
    Shortcut { sequence: "Esc"; enabled: window.fullscreen; onActivated: window.visibility = Window.Windowed }

    EmulatorView {
        id: view
        objectName: "view"
        anchors.fill: parent
        backend: window.backend
        focus: true

        Label {
            anchors.centerIn: parent
            visible: !window.backend.hasGame
            horizontalAlignment: Text.AlignHCenter
            color: "#9a9a9a"
            font.pixelSize: 18
            text: qsTr("Open a game with Ctrl+O,\nor drop one on this window.")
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

    MessageDialog {
        id: errorDialog
        title: "Nemu"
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
                    qsTr("NES"), qsTr("Keyboard"), qsTr("Gamepad"),
                    qsTr("D-pad"), qsTr("Arrows or WASD"), qsTr("D-pad or left stick"),
                    qsTr("A"), "X", qsTr("East or North (B, Y on Xbox)"),
                    qsTr("B"), "Z", qsTr("South or West (A, X on Xbox)"),
                    qsTr("Start"), qsTr("Enter"), qsTr("Start"),
                    qsTr("Select"), qsTr("Right Shift"), qsTr("Back")
                ]
                Label { text: modelData; font.bold: index < 3 }
            }
        }
    }

    Dialog {
        id: aboutDialog
        title: qsTr("About Nemu")
        anchors.centerIn: parent
        modal: true
        standardButtons: Dialog.Close
        onClosed: window.refocus()
        Label {
            text: qsTr("Nemu - an accuracy-first emulator for Nintendo consoles.\n" +
                       "Licensed under the Mozilla Public License 2.0.\n\n" +
                       "Thank you for being part of Nemu! 🩷")
        }
    }
}
