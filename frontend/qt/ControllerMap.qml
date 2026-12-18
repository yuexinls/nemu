// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// A controller with each button's binding in a box joined to it: click a box
// and press a key or a gamepad button; × clears. `system` picks the
// controller ("nes" or "snes"), `pad` gamepad bindings over keyboard ones.
//
// The drawings (art/, credited in the Credits dialog): "Nes controller.svg" by
// Fant0men (CC BY-SA 3.0) and "SNES controller.svg" by DhulKarnain (CC0),
// both from Wikimedia Commons, shown as they are.
import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import Nukora

Control {
    id: map

    required property Backend backend
    property bool pad: false
    property string system: "nes"

    // Roles (Role in common/console.h).
    readonly property int roleUp: 1
    readonly property int roleDown: 2
    readonly property int roleLeft: 3
    readonly property int roleRight: 4
    readonly property int roleA: 5
    readonly property int roleB: 6
    readonly property int roleX: 7
    readonly property int roleY: 8
    readonly property int roleL: 9
    readonly property int roleR: 10
    readonly property int roleStart: 15
    readonly property int roleSelect: 16

    // Each controller: its drawing's viewBox, and per button where it is in the
    // drawing (x, y: its centre; w, h, round: the highlight) and where its box
    // goes: above ("top"), below ("bottom") or left of the drawing ("left"), at
    // `at` (the box's centre across that side, in this item's pixels).
    readonly property var layouts: ({
        nes: {
            source: "art/nes-controller.svg", vx: -0.004, vy: 270.034, vw: 612.002, vh: 251.924,
            buttons: [
                { role: roleUp, name: qsTr("Up"), x: 101.5, y: 383, w: 31, h: 33, round: false, side: "top", at: 160 },
                { role: roleSelect, name: qsTr("Select"), x: 240.4, y: 450, w: 50, h: 22, round: true, side: "top", at: 278 },
                { role: roleB, name: qsTr("B"), x: 430.1, y: 448.6, w: 60, h: 60, round: true, side: "top", at: 440 },
                { role: roleLeft, name: qsTr("Left"), x: 66, y: 419, w: 33, h: 31, round: false, side: "left", at: 0 },
                { role: roleDown, name: qsTr("Down"), x: 101.5, y: 455, w: 31, h: 33, round: false, side: "bottom", at: 160 },
                { role: roleRight, name: qsTr("Right"), x: 137, y: 419, w: 33, h: 31, round: false, side: "bottom", at: 230 },
                { role: roleStart, name: qsTr("Start"), x: 324.4, y: 450, w: 50, h: 22, round: true, side: "bottom", at: 350 },
                { role: roleA, name: qsTr("A"), x: 508.8, y: 448.6, w: 60, h: 60, round: true, side: "bottom", at: 506 }
            ]
        },
        snes: {
            source: "art/snes-controller.svg", vx: 80, vy: 105, vw: 840, vh: 375,
            buttons: [
                { role: roleL, name: qsTr("L"), x: 300, y: 121, w: 150, h: 18, round: true, side: "top", at: 210 },
                { role: roleSelect, name: qsTr("Select"), x: 438.6, y: 330, w: 62, h: 62, round: true, side: "top", at: 296 },
                { role: roleR, name: qsTr("R"), x: 700, y: 121, w: 150, h: 18, round: true, side: "top", at: 400 },
                { role: roleX, name: qsTr("X"), x: 740.6, y: 227.5, w: 62, h: 62, round: true, side: "top", at: 483 },
                { role: roleUp, name: qsTr("Up"), x: 247.3, y: 252, w: 46, h: 50, round: false, side: "left", at: 0 },
                { role: roleLeft, name: qsTr("Left"), x: 199, y: 300, w: 50, h: 46, round: false, side: "left", at: 0 },
                { role: roleDown, name: qsTr("Down"), x: 247.3, y: 348, w: 46, h: 50, round: false, side: "bottom", at: 177 },
                { role: roleRight, name: qsTr("Right"), x: 296, y: 300, w: 50, h: 46, round: false, side: "bottom", at: 240 },
                { role: roleStart, name: qsTr("Start"), x: 533.7, y: 330, w: 62, h: 62, round: true, side: "bottom", at: 350 },
                { role: roleY, name: qsTr("Y"), x: 673.6, y: 295, w: 62, h: 62, round: true, side: "bottom", at: 416 },
                { role: roleB, name: qsTr("B"), x: 744, y: 371, w: 62, h: 62, round: true, side: "bottom", at: 482 },
                { role: roleA, name: qsTr("A"), x: 821.6, y: 303, w: 62, h: 62, round: true, side: "bottom", at: 548 }
            ]
        }
    })
    readonly property var layout: layouts[system] || layouts.nes

    // Where the drawing goes: room for a column of boxes on the left and a row above and below.
    readonly property real boxW: 62
    readonly property real boxH: 30
    readonly property real gap: 40
    readonly property real drawX: 74
    readonly property real drawY: boxH + gap
    readonly property real drawW: 520
    readonly property real scale: drawW / layout.vw
    function px(x) { return drawX + (x - layout.vx) * scale }
    function py(y) { return drawY + (y - layout.vy) * scale }

    readonly property color ink: palette.windowText
    readonly property color accent: palette.highlight
    function shade(a) { return Qt.rgba(ink.r, ink.g, ink.b, a) }
    function lit(role) { return backend.captureRole === role && backend.capturePad === pad }

    padding: 0
    implicitWidth: drawX + drawW + 6
    implicitHeight: drawY + drawing.height + gap + boxH

    Image {
        id: drawing
        objectName: "controllerDrawing"
        x: map.drawX
        y: map.drawY
        width: map.drawW
        height: map.layout.vh * map.scale
        source: map.layout.source
        sourceSize: Qt.size(width * Screen.devicePixelRatio, height * Screen.devicePixelRatio)  // (sharp at any scale)
        smooth: true
        asynchronous: false
    }

    Repeater {
        model: map.layout.buttons
        delegate: Item {
            id: b
            required property var modelData
            readonly property real ax: map.px(modelData.x)
            readonly property real ay: map.py(modelData.y)
            readonly property bool capturing: map.lit(modelData.role)
            // The box's centre.
            readonly property real bx: modelData.side === "left" ? map.boxW / 2 + 4 : modelData.at
            readonly property real by: modelData.side === "top" ? map.boxH / 2
                                      : modelData.side === "bottom" ? map.drawY + drawing.height + map.gap + map.boxH / 2
                                      : ay

            // The button, ringed while it waits for a key.
            Rectangle {
                x: b.ax - width / 2
                y: b.ay - height / 2
                width: b.modelData.w * map.scale + 6
                height: b.modelData.h * map.scale + 6
                radius: b.modelData.round ? Math.min(width, height) / 2 : 4
                visible: b.capturing
                color: Qt.rgba(map.accent.r, map.accent.g, map.accent.b, 0.35)
                border.color: map.accent
                border.width: 3
            }

            // The leader: from the box straight across, then along to the button.
            Shape {
                ShapePath {
                    strokeColor: b.capturing ? map.accent : map.shade(0.45)
                    strokeWidth: 1.5
                    fillColor: "transparent"
                    PathPolyline {
                        path: b.modelData.side === "left"
                              ? [Qt.point(map.boxW + 4, b.ay), Qt.point(b.ax, b.ay)]
                              : [Qt.point(b.bx, b.modelData.side === "top" ? map.boxH : b.by - map.boxH / 2),
                                 Qt.point(b.bx, b.ay), Qt.point(b.ax, b.ay)]
                    }
                }
            }

            Callout {
                x: b.bx - width / 2
                y: b.by - height / 2
                role: b.modelData.role
                name: b.modelData.name
            }
        }
    }

    // A binding box.
    component Callout: Item {
        id: c
        property int role
        property string name
        readonly property bool capturing: map.lit(role)
        readonly property string bound: {
            map.backend.bindingsRevision  // (re-read after every change)
            return map.pad ? map.backend.buttonsShortText(role) : map.backend.keysText(role)
        }
        width: map.boxW
        height: map.boxH
        Button {
            id: box
            anchors.fill: parent
            highlighted: c.capturing
            padding: 2
            contentItem: Label {
                text: c.capturing ? "…" : (c.bound === "" ? "—" : c.bound)
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                font.pixelSize: 12
                color: box.highlighted ? box.palette.highlightedText : box.palette.buttonText
            }
            ToolTip.visible: hovered
            ToolTip.delay: 400
            ToolTip.text: c.name + (c.bound !== "" ? ": " + (map.pad ? map.backend.buttonsText(c.role) : c.bound) : "")
            onClicked: c.capturing ? map.backend.cancelCapture() : map.backend.startCapture(c.role, map.pad)
        }
        ToolButton {
            visible: c.bound !== "" && !c.capturing
            x: parent.width - 11; y: -9
            width: 18; height: 18
            padding: 0
            text: "×"
            font.pixelSize: 11
            focusPolicy: Qt.NoFocus
            onClicked: map.backend.clearBinding(c.role, map.pad)
        }
    }
}
