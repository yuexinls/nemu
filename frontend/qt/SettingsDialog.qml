// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Settings: Video (scaling, pixel shape, smoothing), Audio (volume, mute),
// Controls (keyboard and gamepad per button, by capture). Every change
// applies at once; Main.qml saves them.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Nemu

Dialog {
    id: dialog

    required property Backend backend
    required property EmulatorView view
    property Metadata metadata: null
    property Achievements achievements: null

    title: qsTr("Settings")
    modal: true
    standardButtons: Dialog.Close
    padding: 16
    onClosed: backend.cancelCapture()

    contentItem: ColumnLayout {
        spacing: 12
        TabBar {
            id: tabs
            objectName: "settingsTabs"
            Layout.fillWidth: true
            TabButton { text: qsTr("Video") }
            TabButton { text: qsTr("Audio") }
            TabButton { text: qsTr("Controls") }
            TabButton { text: qsTr("Library") }
            TabButton { text: qsTr("Achievements") }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex

            ColumnLayout {  // Video
                spacing: 6
                CheckBox {
                    text: qsTr("Scale by whole pixels (sharpest; may leave borders)")
                    checked: dialog.view.integerScale
                    onToggled: dialog.view.integerScale = checked
                }
                CheckBox {
                    text: qsTr("TV pixel shape (the NES drew slightly wide pixels, 8:7)")
                    checked: dialog.view.tvShape
                    onToggled: dialog.view.tvShape = checked
                }
                CheckBox {
                    text: qsTr("Smooth pixels (softer when not scaling by whole pixels)")
                    checked: dialog.view.smoothPixels
                    onToggled: dialog.view.smoothPixels = checked
                }
                Item { Layout.fillHeight: true }
            }

            ColumnLayout {  // Audio
                spacing: 6
                RowLayout {
                    Label { text: qsTr("Volume") }
                    Slider {
                        id: volume
                        objectName: "volumeSlider"
                        Layout.preferredWidth: 260
                        from: 0
                        to: 100
                        stepSize: 5
                        value: dialog.backend.volume
                        onMoved: dialog.backend.volume = value
                    }
                    Label { text: Math.round(volume.value) + " %"; Layout.preferredWidth: 50 }
                }
                CheckBox {
                    text: qsTr("Mute (M)")
                    checked: dialog.backend.muted
                    onToggled: dialog.backend.muted = checked
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    opacity: 0.65
                    text: qsTr("The NES mixes its music and sound effects in one signal, so there is one volume.")
                }
                Item { Layout.fillHeight: true }
            }

            ColumnLayout {  // Controls
                spacing: 6
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    text: qsTr("Click a cell, then press a key or a gamepad button to add it (Esc cancels; × clears). Nemu's own keys (Tab, P, R, M, 1-4, F5, F8, F11, F12) cannot be used. The NES uses Up, Down, Left, Right, A, B, Start and Select. Gamepads also accept their triggers as L2 and R2.")
                }
                ListView {
                    id: roles
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 360
                    clip: true
                    model: dialog.backend.bindableRoles()
                    ScrollBar.vertical: ScrollBar {}
                    header: RowLayout {
                        width: roles.width
                        Label { text: qsTr("Button"); font.bold: true; Layout.preferredWidth: 80 }
                        Label { text: qsTr("Keyboard"); font.bold: true; Layout.fillWidth: true }
                        Label { text: qsTr("Gamepad"); font.bold: true; Layout.fillWidth: true }
                    }
                    delegate: RowLayout {
                        id: roleRow
                        required property var modelData
                        readonly property int role: modelData.role
                        width: roles.width
                        Label { text: roleRow.modelData.label; Layout.preferredWidth: 80 }
                        component Cell: RowLayout {
                            id: cell
                            property bool pad
                            Layout.fillWidth: true
                            Layout.preferredWidth: 1
                            spacing: 2
                            Button {
                                Layout.fillWidth: true
                                readonly property bool capturing: dialog.backend.captureRole === roleRow.role && dialog.backend.capturePad === cell.pad
                                highlighted: capturing
                                text: {
                                    dialog.backend.bindingsRevision  // (re-read after every change)
                                    if (capturing) return cell.pad ? qsTr("Press a gamepad button...") : qsTr("Press a key...")
                                    const t = cell.pad ? dialog.backend.buttonsText(roleRow.role) : dialog.backend.keysText(roleRow.role)
                                    return t === "" ? "—" : t
                                }
                                onClicked: capturing ? dialog.backend.cancelCapture() : dialog.backend.startCapture(roleRow.role, cell.pad)
                            }
                            ToolButton {
                                text: "×"
                                focusPolicy: Qt.NoFocus
                                onClicked: dialog.backend.clearBinding(roleRow.role, cell.pad)
                                ToolTip.visible: hovered
                                ToolTip.delay: 600
                                ToolTip.text: qsTr("Clear")
                            }
                        }
                        Cell { pad: false }
                        Cell { pad: true }
                    }
                }
                Button {
                    text: qsTr("Restore the default controls")
                    onClicked: dialog.backend.resetBindings()
                }
            }

            ColumnLayout {  // Library
                spacing: 6
                CheckBox {
                    enabled: dialog.metadata !== null
                    text: qsTr("Download game names and box art from libretro")
                    checked: dialog.metadata !== null && dialog.metadata.enabled
                    onToggled: dialog.metadata.enabled = checked
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    opacity: 0.65
                    text: qsTr("Nemu recognizes your games with libretro's game database (downloaded once per console) and fetches their box art from libretro's thumbnails. Only the names of games are sent.")
                }
                Item { Layout.fillHeight: true }
            }

            ColumnLayout {  // Achievements
                spacing: 8
                readonly property var ach: dialog.achievements
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    opacity: 0.7
                    text: qsTr("RetroAchievements (retroachievements.org) adds achievements to many games. Nemu unlocks them in softcore mode: hardcore needs RetroAchievements to approve Nemu first. Your password goes to RetroAchievements only; Nemu keeps the sign-in token it gets back.")
                }
                Label {
                    visible: parent.ach === null
                    text: qsTr("Not available in this build.")
                }
                ColumnLayout {
                    visible: parent.ach !== null && !parent.ach.loggedIn
                    spacing: 6
                    TextField { id: raUser; objectName: "raUser"; Layout.preferredWidth: 280; placeholderText: qsTr("User name") }
                    TextField {
                        id: raPassword
                        objectName: "raPassword"
                        Layout.preferredWidth: 280
                        placeholderText: qsTr("Password")
                        echoMode: TextInput.Password
                        onAccepted: signIn.clicked()
                    }
                    RowLayout {
                        Button {
                            id: signIn
                            text: qsTr("Sign in")
                            enabled: dialog.achievements !== null && !dialog.achievements.busy
                            onClicked: { raError.text = ""; dialog.achievements.login(raUser.text, raPassword.text) }
                        }
                        BusyIndicator { running: dialog.achievements !== null && dialog.achievements.busy; implicitWidth: 28; implicitHeight: 28 }
                    }
                    Label { id: raError; objectName: "raError"; visible: text !== ""; color: "#d04040"; Layout.fillWidth: true; wrapMode: Text.WordWrap }
                    Connections {
                        target: dialog.achievements
                        ignoreUnknownSignals: true
                        function onLoginFailed(why) { raError.text = why }
                        function onUserChanged() { raPassword.text = "" }
                    }
                }
                ColumnLayout {
                    visible: parent.ach !== null && parent.ach.loggedIn
                    Label {
                        text: parent.parent.ach ? qsTr("Signed in as %1 (%2 softcore points)").arg(parent.parent.ach.userName).arg(parent.parent.ach.score) : ""
                    }
                    Button { text: qsTr("Sign out"); onClicked: dialog.achievements.logout() }
                }
                Item { Layout.fillHeight: true }
            }
        }
    }
}
