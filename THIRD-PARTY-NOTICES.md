# Third-party software in Nukora

Nukora itself is licensed under the Mozilla Public License 2.0 (`LICENSE`).
The Windows release also contains, or is built from, the software below. Each
keeps its own licence and the full texts are in the `licenses` folder.

| Software | Version | Licence | Used for |
|---|---|---|---|
| [Qt](https://www.qt.io/) | 6.12.1 | LGPL v3 (`licenses/Qt-LGPL-3.0.txt`, which builds on `licenses/Qt-GPL-3.0.txt`) | the window, menus, library and network |
| [SDL](https://www.libsdl.org/) | 2.30.9 | zlib (`licenses/SDL2-zlib.txt`) | sound and gamepads |
| [rcheevos](https://github.com/RetroAchievements/rcheevos) | 12.5.0 | MIT (`licenses/rcheevos-MIT.txt`) | RetroAchievements |
| Microsoft Visual C++ runtime | (from Visual Studio) | Microsoft's redistribution terms for Visual Studio | the C++ runtime (`msvcp140.dll`, `vcruntime140*.dll`) |

## Qt

Nukora uses Qt under the GNU Lesser General Public License version 3. Qt is
linked dynamically: basically its libraries are the `Qt6*.dll` files and the plugin and
`qml` folders beside `nukora-qt.exe`, and you may replace them with your own
build of the same Qt version. Qt's source code is available from the Qt
Project at https://download.qt.io/ (`qt/6.12/6.12.1/single/`, under
`official_releases` or, later, `archive`) and https://code.qt.io/. Nukora does
not modify Qt in any way.

Qt includes third-party components of its own (for example zlib, libpng,
FreeType, HarfBuzz, PCRE2 and SQLite), each under its own licence; the Qt
documentation lists them here: https://doc.qt.io/qt-6/licenses-used-in-qt.html

## SDL and rcheevos

Both are built into `nukora-qt.exe` (statically). Their licence texts are in
the `licenses` folder, as their licences ask.

## Artwork

The controller drawings on the Controls page are credited in the application
(Help > Credits), with the attribution their licences ask for.
