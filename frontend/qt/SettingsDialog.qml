// Copyright (c) 2026 Nukora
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
import Nukora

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
                    text: qsTr("Whole-pixel scaling")
                    checked: dialog.view.integerScale
                    onToggled: dialog.view.integerScale = checked
                }
                CheckBox {
                    text: qsTr("TV pixel shape (8:7)")
                    checked: dialog.view.tvShape
                    onToggled: dialog.view.tvShape = checked
                }
                CheckBox {
                    text: qsTr("Smooth pixels")
                    checked: dialog.view.smoothPixels
                    onToggled: dialog.view.smoothPixels = checked
                }
                CheckBox {
                    objectName: "noSpriteLimit"
                    text: qsTr("No sprite limit (NES: less flicker)")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("Draws every sprite instead of the hardware's 8 per line. Only the picture changes: games run exactly the same.")
                    checked: dialog.backend.noSpriteLimit
                    onToggled: dialog.backend.noSpriteLimit = checked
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
                    text: qsTr("Mute")
                    checked: dialog.backend.muted
                    onToggled: dialog.backend.muted = checked
                }
                Item { Layout.fillHeight: true }
            }

            ColumnLayout {  // Controls
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    TabBar {
                        id: device
                        objectName: "deviceTabs"
                        TabButton { text: qsTr("Keyboard"); width: implicitWidth + 20 }
                        TabButton { text: qsTr("Gamepad"); width: implicitWidth + 20 }
                        onCurrentIndexChanged: dialog.backend.cancelCapture()
                    }
                    Item { Layout.fillWidth: true }
                    ComboBox {
                        id: controller
                        objectName: "controllerChoice"
                        visible: !allButtons.checked
                        model: [qsTr("NES controller"), qsTr("SNES controller")]
                        // (The controller of the game being played, at first.)
                        currentIndex: dialog.backend.systemId === "snes" ? 1 : 0
                        onActivated: dialog.backend.cancelCapture()
                    }
                    ToolButton { id: allButtons; objectName: "allButtons"; text: qsTr("All buttons"); checkable: true }
                }
                ControllerMap {
                    objectName: "controllerMap"
                    visible: !allButtons.checked
                    Layout.alignment: Qt.AlignHCenter
                    backend: dialog.backend
                    pad: device.currentIndex === 1
                    system: controller.currentIndex === 1 ? "snes" : "nes"
                }
                ListView {
                    id: roles
                    visible: allButtons.checked
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredHeight: 336
                    clip: true
                    model: dialog.backend.bindableRoles()
                    ScrollBar.vertical: ScrollBar {}
                    delegate: RowLayout {
                        id: roleRow
                        required property var modelData
                        readonly property int role: modelData.role
                        readonly property bool pad: device.currentIndex === 1
                        readonly property bool capturing: dialog.backend.captureRole === role && dialog.backend.capturePad === pad
                        width: roles.width
                        Label { text: roleRow.modelData.label; Layout.preferredWidth: 80 }
                        Button {
                            Layout.fillWidth: true
                            highlighted: roleRow.capturing
                            text: {
                                dialog.backend.bindingsRevision
                                if (roleRow.capturing) return "\u2026"
                                const t = roleRow.pad ? dialog.backend.buttonsText(roleRow.role) : dialog.backend.keysText(roleRow.role)
                                return t === "" ? "\u2014" : t
                            }
                            onClicked: roleRow.capturing ? dialog.backend.cancelCapture() : dialog.backend.startCapture(roleRow.role, roleRow.pad)
                        }
                        ToolButton {
                            text: "\u00d7"
                            focusPolicy: Qt.NoFocus
                            onClicked: dialog.backend.clearBinding(roleRow.role, roleRow.pad)
                        }
                    }
                }
                Label {  // what to do now (only while waiting)
                    Layout.alignment: Qt.AlignHCenter
                    opacity: dialog.backend.captureRole >= 0 ? 0.75 : 0
                    text: dialog.backend.capturePad ? qsTr("Press a gamepad button  \u00b7  Esc cancels")
                                                    : qsTr("Press a key  \u00b7  Esc cancels")
                }
                Button {
                    text: qsTr("Restore defaults")
                    onClicked: dialog.backend.resetBindings()
                }
            }

            ColumnLayout {  // Library
                spacing: 6
                CheckBox {
                    enabled: dialog.metadata !== null
                    text: qsTr("Download names and box art")
                    ToolTip.visible: hovered
                    ToolTip.delay: 600
                    ToolTip.text: qsTr("From libretro's game database and thumbnails")
                    checked: dialog.metadata !== null && dialog.metadata.enabled
                    onToggled: dialog.metadata.enabled = checked
                }
                Item { Layout.fillHeight: true }
            }

            ColumnLayout {  // Achievements
                spacing: 8
                readonly property var ach: dialog.achievements
                Label { text: "RetroAchievements"; font.bold: true }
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
                        text: parent.parent.ach ? qsTr("%1  \u00b7  %2 points").arg(parent.parent.ach.userName).arg(parent.parent.ach.score) : ""
                    }
                    Label { text: qsTr("Softcore"); opacity: 0.55; font.pixelSize: 11 }
                    Button { text: qsTr("Sign out"); onClicked: dialog.achievements.logout() }
                }
                Item { Layout.fillHeight: true }
            }
        }
    }
}
