// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The NES controller with each button's binding in a box joined to it: click
// a box and press a key or a gamepad button; × clears. `pad` chooses gamepad
// bindings over keyboard ones.
//
// The drawing: "Nes Controller SVG Vector" by Alex Martynov (SVG Repo), CC BY,
// https://www.svgrepo.com/author/Alex%20Martynov/ - its paths as in
// art/nes-controller.svg, recoloured to the theme (see the Credits dialog).
import QtQuick
import QtQuick.Controls
import QtQuick.Shapes
import Nemu

Control {
    id: map

    required property Backend backend
    property bool pad: false
    // Roles (Role in common/console.h).
    readonly property int roleUp: 1
    readonly property int roleDown: 2
    readonly property int roleLeft: 3
    readonly property int roleRight: 4
    readonly property int roleA: 5
    readonly property int roleB: 6
    readonly property int roleStart: 15
    readonly property int roleSelect: 16

    readonly property color ink: palette.windowText
    readonly property color accent: palette.highlight
    readonly property color drawing: shade(0.85)
    function shade(a) { return Qt.rgba(ink.r, ink.g, ink.b, a) }
    function lit(role) { return backend.captureRole === role && backend.capturePad === pad }

    padding: 0
    implicitWidth: 600
    implicitHeight: 352

    // Highlights under the drawing: the button waiting for a key.
    component Lit: Rectangle { property int role; color: map.accent; visible: map.lit(role); opacity: 0.8 }
    Lit { role: map.roleUp; x: 153.2; y: 176.9; width: 26.0; height: 26.0 }
    Lit { role: map.roleDown; x: 153.2; y: 228.9; width: 26.0; height: 26.1 }
    Lit { role: map.roleLeft; x: 127.2; y: 202.9; width: 26.0; height: 26.0 }
    Lit { role: map.roleRight; x: 179.2; y: 202.9; width: 26.0; height: 26.0 }
    Lit { role: map.roleSelect; x: 242.4; y: 228.9; width: 33.4; height: 11.2; radius: height / 2 }
    Lit { role: map.roleStart; x: 294.4; y: 228.9; width: 33.5; height: 11.2; radius: height / 2 }
    Lit { role: map.roleB; x: 368.8; y: 217.8; width: 33.5; height: width; radius: width / 2 }
    Lit { role: map.roleA; x: 424.5; y: 217.8; width: 33.5; height: width; radius: width / 2 }

    Shape {
        objectName: "controllerDrawing"
        x: 62.1
        y: -36.80000000000001
        // (The paths are the SVG's, scaled by 420/113 so the curves stay smooth.)
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M27.88 159.82C27.88 152.64 33.7 146.81 40.88 146.81H434.87C442.05 146.81 447.88 152.64 447.88 159.82V315.93C447.88 323.11 442.05 328.94 434.87 328.94H40.88C33.7 328.94 27.88 323.11 27.88 315.93V159.82ZM40.88 150.53C35.75 150.53 31.59 154.69 31.59 159.82V315.93C31.59 321.06 35.75 325.22 40.88 325.22H434.87C440 325.22 444.16 321.06 444.16 315.93V159.82C444.16 154.69 440 150.53 434.87 150.53H40.88Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M39.03 182.12C39.03 176.99 43.19 172.83 48.32 172.83H427.43C432.57 172.83 436.73 176.99 436.73 182.12V308.5C436.73 313.63 432.57 317.79 427.43 317.79H48.32C43.19 317.79 39.03 313.63 39.03 308.5V182.12ZM48.32 176.55C45.24 176.55 42.74 179.04 42.74 182.12V308.5C42.74 311.57 45.24 314.07 48.32 314.07H427.43C430.51 314.07 433.01 311.57 433.01 308.5V182.12C433.01 179.04 430.51 176.55 427.43 176.55H48.32Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M115.22 217.43L92.92 217.43C91.89 217.43 91.06 218.27 91.06 219.29V237.88C91.06 238.9 90.23 239.73 89.2 239.73H70.62C69.59 239.73 68.76 240.57 68.76 241.59L68.76 263.89C68.76 264.92 69.59 265.75 70.62 265.75L89.2 265.75C90.23 265.75 91.06 266.58 91.06 267.61V286.19C91.06 287.23 91.89 288.05 92.91 288.05H115.23C116.25 288.05 117.08 287.23 117.08 286.19V267.61C117.08 266.58 117.91 265.75 118.94 265.75H137.52C138.55 265.75 139.38 264.92 139.38 263.89V241.59C139.38 240.57 138.55 239.73 137.52 239.73L118.94 239.73C117.91 239.73 117.08 238.9 117.08 237.88V219.29C117.08 218.27 116.25 217.43 115.22 217.43ZM92.92 213.72L115.22 213.72C118.3 213.72 120.8 216.21 120.8 219.29V236.02L137.52 236.02C140.6 236.02 143.1 238.51 143.1 241.59V263.89C143.1 266.97 140.6 269.47 137.52 269.47H120.8V286.19C120.8 289.27 118.32 291.77 115.23 291.77H92.91C89.83 291.77 87.35 289.27 87.35 286.19V269.47L70.62 269.47C67.54 269.47 65.04 266.97 65.04 263.89L65.04 241.59C65.04 238.51 67.54 236.02 70.62 236.02H87.35V219.29C87.35 216.21 89.84 213.72 92.92 213.72Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M165.4 256.46C165.4 253.38 167.89 250.88 170.97 250.88H275.04C278.12 250.88 280.62 253.38 280.62 256.46V286.19C280.62 289.27 278.12 291.77 275.04 291.77H170.97C167.89 291.77 165.4 289.27 165.4 286.19V256.46ZM170.97 254.6C169.95 254.6 169.12 255.43 169.12 256.46V286.19C169.12 287.22 169.95 288.05 170.97 288.05H275.04C276.07 288.05 276.9 287.22 276.9 286.19V256.46C276.9 255.43 276.07 254.6 275.04 254.6H170.97Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M299.2 252.74C299.2 249.66 301.7 247.17 304.78 247.17H341.95C345.03 247.17 347.52 249.66 347.52 252.74V289.91C347.52 292.99 345.03 295.49 341.95 295.49H304.78C301.7 295.49 299.2 292.99 299.2 289.91V252.74ZM304.78 250.88C303.75 250.88 302.92 251.72 302.92 252.74V289.91C302.92 290.94 303.75 291.77 304.78 291.77H341.95C342.97 291.77 343.81 290.94 343.81 289.91V252.74C343.81 251.72 342.97 250.88 341.95 250.88H304.78Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M354.96 252.74C354.96 249.66 357.45 247.17 360.53 247.17H397.7C400.78 247.17 403.27 249.66 403.27 252.74V289.91C403.27 292.99 400.78 295.49 397.7 295.49H360.53C357.45 295.49 354.96 292.99 354.96 289.91V252.74ZM360.53 250.88C359.5 250.88 358.67 251.72 358.67 252.74V289.91C358.67 290.94 359.5 291.77 360.53 291.77H397.7C398.72 291.77 399.56 290.94 399.56 289.91V252.74C399.56 251.72 398.72 250.88 397.7 250.88H360.53Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M165.4 204.42C165.4 201.35 167.89 198.85 170.97 198.85H275.04C278.12 198.85 280.62 201.35 280.62 204.42V215.58C280.62 218.65 278.12 221.15 275.04 221.15H170.97C167.89 221.15 165.4 218.65 165.4 215.58V204.42ZM170.97 202.57C169.95 202.57 169.12 203.4 169.12 204.42V215.58C169.12 216.6 169.95 217.43 170.97 217.43H275.04C276.07 217.43 276.9 216.6 276.9 215.58V204.42C276.9 203.4 276.07 202.57 275.04 202.57H170.97Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M165.4 230.44C165.4 227.36 167.89 224.87 170.97 224.87H275.04C278.12 224.87 280.62 227.36 280.62 230.44V241.59C280.62 244.67 278.12 247.17 275.04 247.17H170.97C167.89 247.17 165.4 244.67 165.4 241.59V230.44ZM170.97 228.58C169.95 228.58 169.12 229.42 169.12 230.44V241.59C169.12 242.62 169.95 243.45 170.97 243.45H275.04C276.07 243.45 276.9 242.62 276.9 241.59V230.44C276.9 229.42 276.07 228.58 275.04 228.58H170.97Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M180.27 271.33C180.27 268.25 182.76 265.75 185.84 265.75H208.14C211.22 265.75 213.72 268.25 213.72 271.33C213.72 274.41 211.22 276.9 208.14 276.9H185.84C182.76 276.9 180.27 274.41 180.27 271.33ZM185.84 269.47C184.81 269.47 183.98 270.3 183.98 271.33C183.98 272.35 184.81 273.19 185.84 273.19H208.14C209.17 273.19 210 272.35 210 271.33C210 270.3 209.17 269.47 208.14 269.47H185.84Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M232.3 271.33C232.3 268.25 234.8 265.75 237.88 265.75H260.18C263.26 265.75 265.75 268.25 265.75 271.33C265.75 274.41 263.26 276.9 260.18 276.9H237.88C234.8 276.9 232.3 274.41 232.3 271.33ZM237.88 269.47C236.85 269.47 236.02 270.3 236.02 271.33C236.02 272.35 236.85 273.19 237.88 273.19H260.18C261.2 273.19 262.04 272.35 262.04 271.33C262.04 270.3 261.2 269.47 260.18 269.47H237.88Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M165.4 308.5C165.4 305.42 167.89 302.92 170.97 302.92H275.04C278.12 302.92 280.62 305.42 280.62 308.5V315.93C280.62 316.96 279.79 317.79 278.76 317.79H167.26C166.23 317.79 165.4 316.96 165.4 315.93V308.5ZM170.97 306.64C169.95 306.64 169.12 307.47 169.12 308.5V314.07H276.9V308.5C276.9 307.47 276.07 306.64 275.04 306.64H170.97Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M280.62 189.56C280.62 192.64 278.12 195.13 275.04 195.13L170.97 195.13C167.89 195.13 165.4 192.64 165.4 189.56L165.4 174.69C165.4 173.66 166.23 172.83 167.26 172.83L278.76 172.83C279.79 172.83 280.62 173.66 280.62 174.69L280.62 189.56ZM275.04 191.42C276.07 191.42 276.9 190.58 276.9 189.56L276.9 176.55L169.12 176.55L169.12 189.56C169.12 190.58 169.95 191.42 170.97 191.42L275.04 191.42Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M323.36 258.32C316.18 258.32 310.35 264.14 310.35 271.33C310.35 278.51 316.18 284.34 323.36 284.34C330.55 284.34 336.37 278.51 336.37 271.33C336.37 264.14 330.55 258.32 323.36 258.32ZM306.64 271.33C306.64 262.09 314.13 254.6 323.36 254.6C332.6 254.6 340.09 262.09 340.09 271.33C340.09 280.56 332.6 288.05 323.36 288.05C314.13 288.05 306.64 280.56 306.64 271.33Z" } }
        ShapePath { strokeWidth: -1; fillColor: map.drawing; fillRule: ShapePath.OddEvenFill; PathSvg { path: "M379.12 258.32C371.93 258.32 366.11 264.14 366.11 271.33C366.11 278.51 371.93 284.34 379.12 284.34C386.3 284.34 392.12 278.51 392.12 271.33C392.12 264.14 386.3 258.32 379.12 258.32ZM362.39 271.33C362.39 262.09 369.88 254.6 379.12 254.6C388.35 254.6 395.84 262.09 395.84 271.33C395.84 280.56 388.35 288.05 379.12 288.05C369.88 288.05 362.39 280.56 362.39 271.33Z" } }
    }

    // Leader lines from the boxes to the buttons.
    component VLine: Rectangle { width: 1.5; color: map.shade(0.35) }
    component HLine: Rectangle { height: 1.5; color: map.shade(0.35) }
    VLine { x: 166.2; y: 64; height: 112.9 }            // Up
    VLine { x: 166.2; y: 255.0; height: 57.0 }    // Down
    HLine { x: 66; y: 215.9; width: 61.2 }             // Left
    HLine { x: 205.2; y: 215.9; width: 30.8 }     // Right
    VLine { x: 236; y: 215.9; height: 96.1 }
    VLine { x: 259.1; y: 64; height: 164.9 }          // Select
    VLine { x: 311.2; y: 240.1; height: 71.9 }  // Start
    VLine { x: 385.5; y: 64; height: 153.8 }          // B
    VLine { x: 441.2; y: 251.2; height: 60.8 } // A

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
        width: 62
        height: 30
        Button {
            id: box
            anchors.fill: parent
            highlighted: c.capturing
            padding: 2
            contentItem: Label {
                text: c.capturing ? "\u2026" : (c.bound === "" ? "\u2014" : c.bound)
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
            text: "\u00d7"
            font.pixelSize: 11
            focusPolicy: Qt.NoFocus
            onClicked: map.backend.clearBinding(c.role, map.pad)
        }
    }
    Callout { x: 135.2; y: 34; role: map.roleUp; name: qsTr("Up") }
    Callout { x: 135.2; y: 312; role: map.roleDown; name: qsTr("Down") }
    Callout { x: 4; y: 200.9; role: map.roleLeft; name: qsTr("Left") }
    Callout { x: 205; y: 312; role: map.roleRight; name: qsTr("Right") }
    Callout { x: 228.1; y: 34; role: map.roleSelect; name: qsTr("Select") }
    Callout { x: 280.2; y: 312; role: map.roleStart; name: qsTr("Start") }
    Callout { x: 354.5; y: 34; role: map.roleB; name: qsTr("B") }
    Callout { x: 410.2; y: 312; role: map.roleA; name: qsTr("A") }
}
