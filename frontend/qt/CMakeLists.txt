# Copyright (c) 2026 Nemu
# This Source Code Form is subject to the terms of the
# Mozilla Public License, v. 2.0.
# If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# The Qt 6 Quick shell (target nemu_qt, program "nemu-qt"). Included from the
# top-level CMakeLists.txt with -DNEMU_BUILD_QT=ON; needs Qt 6.4 or newer and SDL2
# (sound and gamepads), which the top level has already found as nemu_sdl_io.

find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2 Sql Network Svg)  # (+ the QtQuick.Shapes QML module, part of Qt Quick)
# (Svg: the controller drawings on the Controls page are SVG images; linking it also
# makes windeployqt bring the SVG image plugin.)
qt_standard_project_setup()

# rcheevos (RetroAchievements' client library, MIT), pinned to a release. Set
# NEMU_RCHEEVOS_DIR to a local copy of that release to build without downloading.
enable_language(C)
set(NEMU_RCHEEVOS_DIR "" CACHE PATH "A local rcheevos v12.5.0 source tree (empty: download it)")
if(NEMU_RCHEEVOS_DIR)
  set(rcheevos_SOURCE_DIR ${NEMU_RCHEEVOS_DIR})
else()
  include(FetchContent)
  FetchContent_Declare(rcheevos
    GIT_REPOSITORY https://github.com/RetroAchievements/rcheevos.git
    GIT_TAG v12.5.0
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(rcheevos)  # (no CMakeLists.txt of its own: this only downloads)
endif()
file(GLOB NEMU_RCHEEVOS_SOURCES
  ${rcheevos_SOURCE_DIR}/src/*.c ${rcheevos_SOURCE_DIR}/src/rapi/*.c
  ${rcheevos_SOURCE_DIR}/src/rcheevos/*.c ${rcheevos_SOURCE_DIR}/src/rhash/*.c)
list(FILTER NEMU_RCHEEVOS_SOURCES EXCLUDE REGEX "rc_libretro\\.c$")  # (for libretro frontends)
add_library(rcheevos STATIC ${NEMU_RCHEEVOS_SOURCES})
target_include_directories(rcheevos PUBLIC ${rcheevos_SOURCE_DIR}/include PRIVATE ${rcheevos_SOURCE_DIR}/src)
target_compile_definitions(rcheevos PUBLIC RC_CLIENT_SUPPORTS_HASH)
if(MSVC)
  target_compile_definitions(rcheevos PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(rcheevos PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The QML module "Nemu" (Main.qml, Backend, EmulatorView) as a static library,
# shared by the program and its test.
qt_add_library(nemu_qt_ui STATIC)
qt_add_qml_module(nemu_qt_ui
  URI Nemu
  VERSION 1.0
  RESOURCE_PREFIX /qt/qml
  OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Nemu
  NO_CACHEGEN  # QML compiled at start-up (milliseconds): no generated C++ tripping our warning flags
  RESOURCES icons/nemu.png art/nes-controller.svg art/snes-controller.svg
  QML_FILES Main.qml LibraryPage.qml SettingsDialog.qml ControllerMap.qml AchievementCard.qml ScreenshotsPage.qml CreditsDialog.qml CheatsDialog.qml ModsDialog.qml AchievementsDialog.qml
  SOURCES backend.h backend.cpp emulator_view.h emulator_view.cpp qt_keys.h
          library.h library.cpp game_list_model.h game_list_model.cpp settings.h
          metadata.h metadata.cpp achievements.h achievements.cpp
          screenshots.h screenshots.cpp network.h network.cpp log_file.h log_file.cpp)
target_include_directories(nemu_qt_ui PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(nemu_qt_ui PUBLIC nemu_sdl_io frontend_lib nes_core Qt6::Quick Qt6::QuickControls2 Qt6::Sql Qt6::Network Qt6::Svg rcheevos)

qt_add_executable(nemu_qt main.cpp)
if(WIN32)
  target_sources(nemu_qt PRIVATE nemu.rc)  # the .exe's icon (icons/nemu.ico, from tools/make_icon.py)
endif()
set_target_properties(nemu_qt PROPERTIES OUTPUT_NAME nemu-qt WIN32_EXECUTABLE TRUE MACOSX_BUNDLE TRUE)
target_link_libraries(nemu_qt PRIVATE nemu_qt_ui nemu_qt_uiplugin)

# Headless test of the whole window (offscreen platform, software renderer).
if(NEMU_BUILD_TESTS)
  find_package(Qt6 6.4 QUIET COMPONENTS Test)
endif()
if(NEMU_BUILD_TESTS AND TARGET Qt6::Test)
  qt_add_executable(qt_shell_test tests/qt_shell_test.cpp)
  target_link_libraries(qt_shell_test PRIVATE nemu_qt_ui nemu_qt_uiplugin Qt6::Test)
  # qt_add_executable makes a GUI program (no console) on Windows and a bundle on
  # macOS by default; a test wants a plain console program that ctest can find.
  # Its own folder: nemu-qt's folder holds windeployqt's trimmed copy of Qt (only
  # the "windows" platform plugin), which would shadow the full Qt installation
  # that has the "offscreen" plugin this test needs.
  set_target_properties(qt_shell_test PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tests)
  qt_add_executable(library_test tests/library_test.cpp)
  target_link_libraries(library_test PRIVATE nemu_qt_ui Qt6::Test)
  set_target_properties(library_test PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tests)
  add_test(NAME library_test COMMAND library_test)
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(library_test PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
  endif()

  qt_add_executable(network_test tests/network_test.cpp)
  target_link_libraries(network_test PRIVATE nemu_qt_ui Qt6::Test)
  set_target_properties(network_test PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tests)
  add_test(NAME network_test COMMAND network_test)
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(network_test PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
  endif()

  qt_add_executable(achievements_test tests/achievements_test.cpp)
  target_link_libraries(achievements_test PRIVATE nemu_qt_ui Qt6::Test)
  set_target_properties(achievements_test PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tests)
  add_test(NAME achievements_test COMMAND achievements_test ${PROJECT_SOURCE_DIR}/nes/tests/roms/nestest.nes)
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(achievements_test PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
  endif()

  add_test(NAME qt_shell_test COMMAND qt_shell_test ${PROJECT_SOURCE_DIR}/nes/tests/roms/nestest.nes)
  set_tests_properties(qt_shell_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
  # Windows: the test is not windeployqt'ed; find Qt's DLLs in Qt's own bin folder.
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(qt_shell_test PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
  endif()
endif()

# An installed, dynamic SDL2 needs its DLL beside the executable on Windows.
get_target_property(_nemu_sdl_type ${NEMU_SDL_TARGET} TYPE)
if(WIN32 AND _nemu_sdl_type STREQUAL "SHARED_LIBRARY" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
  add_custom_command(TARGET nemu_qt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:nemu_qt> $<TARGET_FILE_DIR:nemu_qt>
    COMMAND_EXPAND_LISTS)
endif()

# Windows: copy the Qt libraries, plugins and QML modules beside nemu-qt.exe,
# so it runs from Explorer without Qt on the PATH.
if(WIN32)
  set(NEMU_WINDEPLOYQT "")
  if(TARGET Qt6::windeployqt)
    set(NEMU_WINDEPLOYQT $<TARGET_FILE:Qt6::windeployqt>)
  else()
    get_target_property(_nemu_qmake Qt6::qmake IMPORTED_LOCATION)
    if(_nemu_qmake)
      get_filename_component(_nemu_qt_bin ${_nemu_qmake} DIRECTORY)
      find_program(NEMU_WINDEPLOYQT_EXE windeployqt HINTS ${_nemu_qt_bin} NO_DEFAULT_PATH)
      if(NEMU_WINDEPLOYQT_EXE)
        set(NEMU_WINDEPLOYQT ${NEMU_WINDEPLOYQT_EXE})
      endif()
    endif()
  endif()
  if(NEMU_WINDEPLOYQT)
    add_custom_command(TARGET nemu_qt POST_BUILD
      COMMAND ${NEMU_WINDEPLOYQT} --qmldir ${CMAKE_CURRENT_SOURCE_DIR} --no-translations
              --no-compiler-runtime $<TARGET_FILE:nemu_qt>
      COMMENT "windeployqt: copying Qt beside nemu-qt.exe"
      VERBATIM)
  else()
    message(WARNING "windeployqt not found: run nemu-qt.exe with Qt's bin folder on the PATH")
  endif()
endif()
