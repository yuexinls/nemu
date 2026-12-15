// Copyright (c) 2026 Nemu
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// Credits: the artwork Nemu uses (with the attribution its licence asks for)
// and the software it is built on. Links open in the browser.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog

    title: qsTr("Credits")
    modal: true
    standardButtons: Dialog.Close

    component Entry: Label {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        textFormat: Text.StyledText
        linkColor: palette.link
        onLinkActivated: (link) => Qt.openUrlExternally(link)
        HoverHandler { cursorShape: parent.hoveredLink !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor }
    }

    contentItem: ColumnLayout {
        spacing: 10
        Label { text: qsTr("Artwork"); font.bold: true }
        Entry {
            objectName: "controllerCredit"
            text: "Controller drawing: <i>Nes Controller SVG Vector</i> by "
                  + "<a href=\"https://www.svgrepo.com/author/Alex%20Martynov/\">Alex Martynov</a>, via "
                  + "<a href=\"https://www.svgrepo.com/\">SVG Repo</a>, licensed "
                  + "<a href=\"https://www.svgrepo.com/page/licensing/\">CC BY</a>. Recoloured to match the theme."
        }
        Label { text: qsTr("Built with"); font.bold: true; Layout.topMargin: 6 }
        Entry { text: "<a href=\"https://www.qt.io/\">Qt 6</a> (LGPL v3)" }
        Entry { text: "<a href=\"https://www.libsdl.org/\">SDL 2</a> (zlib licence): sound and gamepads" }
        Entry { text: "<a href=\"https://github.com/RetroAchievements/rcheevos\">rcheevos</a> by RetroAchievements (MIT): achievements" }
        Label { text: qsTr("Services"); font.bold: true; Layout.topMargin: 6 }
        Entry {
            text: "Game names and box art from <a href=\"https://www.libretro.com/\">libretro</a>'s "
                  + "<a href=\"https://github.com/libretro/libretro-database\">game database</a> and "
                  + "<a href=\"https://github.com/libretro-thumbnails/libretro-thumbnails\">thumbnails</a>"
        }
        Entry { text: "Achievements by <a href=\"https://retroachievements.org/\">RetroAchievements</a>" }
        Entry {
            Layout.topMargin: 6
            opacity: 0.7
            text: "Nemu is licensed under the <a href=\"https://mozilla.org/MPL/2.0/\">Mozilla Public License 2.0</a>."
        }
    }
}
