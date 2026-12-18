# Copyright (c) 2026 Nukora
# This Source Code Form is subject to the terms of the
# Mozilla Public License, v. 2.0.
# If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# The Qt 6 Quick shell (target nukora_qt, program "nukora-qt"). Included from the
# top-level CMakeLists.txt with -DNUKORA_BUILD_QT=ON; needs Qt 6.4 or newer and SDL2
# (sound and gamepads), which the top level has already found as nukora_sdl_io.

find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2 Sql Network Svg)  # (+ the QtQuick.Shapes QML module, part of Qt Quick)
# (Svg: the controller drawings on the Controls page are SVG images; linking it also
# makes windeployqt bring the SVG image plugin.)
qt_standard_project_setup()

# rcheevos (RetroAchievements' client library, MIT), pinned to a release. Set
# NUKORA_RCHEEVOS_DIR to a local copy of that release to build without downloading.
enable_language(C)
set(NUKORA_RCHEEVOS_DIR "" CACHE PATH "A local rcheevos v12.5.0 source tree (empty: download it)")
if(NUKORA_RCHEEVOS_DIR)
  set(rcheevos_SOURCE_DIR ${NUKORA_RCHEEVOS_DIR})
else()
  include(FetchContent)
  FetchContent_Declare(rcheevos
    GIT_REPOSITORY https://github.com/RetroAchievements/rcheevos.git
    GIT_TAG v12.5.0
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(rcheevos)  # (no CMakeLists.txt of its own: this only downloads)
endif()
file(GLOB NUKORA_RCHEEVOS_SOURCES
  ${rcheevos_SOURCE_DIR}/src/*.c ${rcheevos_SOURCE_DIR}/src/rapi/*.c
  ${rcheevos_SOURCE_DIR}/src/rcheevos/*.c ${rcheevos_SOURCE_DIR}/src/rhash/*.c)
list(FILTER NUKORA_RCHEEVOS_SOURCES EXCLUDE REGEX "rc_libretro\\.c$")  # (for libretro frontends)
add_library(rcheevos STATIC ${NUKORA_RCHEEVOS_SOURCES})
target_include_directories(rcheevos PUBLIC ${rcheevos_SOURCE_DIR}/include PRIVATE ${rcheevos_SOURCE_DIR}/src)
target_compile_definitions(rcheevos PUBLIC RC_CLIENT_SUPPORTS_HASH)
if(MSVC)
  target_compile_definitions(rcheevos PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
set_target_properties(rcheevos PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The QML module "Nukora" (Main.qml, Backend, EmulatorView) as a static library,
# shared by the program and its test.
qt_add_library(nukora_qt_ui STATIC)
qt_add_qml_module(nukora_qt_ui
  URI Nukora
  VERSION 1.0
  RESOURCE_PREFIX /qt/qml
  OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Nukora
  NO_CACHEGEN  # QML compiled at start-up (milliseconds): no generated C++ tripping our warning flags
  RESOURCES icons/nukora.png art/nes-controller.svg art/snes-controller.svg
  QML_FILES Main.qml LibraryPage.qml SettingsDialog.qml ControllerMap.qml AchievementCard.qml ScreenshotsPage.qml CreditsDialog.qml CheatsDialog.qml ModsDialog.qml AchievementsDialog.qml
  SOURCES backend.h backend.cpp emulator_view.h emulator_view.cpp qt_keys.h
          library.h library.cpp game_list_model.h game_list_model.cpp settings.h
          metadata.h metadata.cpp achievements.h achievements.cpp
          screenshots.h screenshots.cpp network.h network.cpp log_file.h log_file.cpp)
target_include_directories(nukora_qt_ui PUBLIC ${PROJECT_SOURCE_DIR})
target_link_libraries(nukora_qt_ui PUBLIC nukora_sdl_io frontend_lib nes_core Qt6::Quick Qt6::QuickControls2 Qt6::Sql Qt6::Network Qt6::Svg rcheevos)

qt_add_executable(nukora_qt main.cpp)
if(WIN32)
  # The .exe's icon (icons/nukora.ico, from tools/make_icon.py) and file details (version).
  set(NUKORA_ICON ${CMAKE_CURRENT_SOURCE_DIR}/icons/nukora.ico)
  set(NUKORA_RC_FLAGS 0)
  if(NUKORA_STAGE)
    set(NUKORA_RC_FLAGS VS_FF_PRERELEASE)
  endif()
  configure_file(nukora.rc.in ${CMAKE_CURRENT_BINARY_DIR}/nukora.rc @ONLY)
  target_sources(nukora_qt PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/nukora.rc)
endif()
set_target_properties(nukora_qt PROPERTIES OUTPUT_NAME nukora-qt WIN32_EXECUTABLE TRUE MACOSX_BUNDLE TRUE)
target_link_libraries(nukora_qt PRIVATE nukora_qt_ui nukora_qt_uiplugin)

# Headless test of the whole window (offscreen platform, software renderer).
if(NUKORA_BUILD_TESTS)
  find_package(Qt6 6.4 QUIET COMPONENTS Test)
endif()
if(NUKORA_BUILD_TESTS AND TARGET Qt6::Test)
  qt_add_executable(qt_shell_test tests/qt_shell_test.cpp)
  target_link_libraries(qt_shell_test PRIVATE nukora_qt_ui nukora_qt_uiplugin Qt6::Test)
  # qt_add_executable makes a GUI program (no console) on Windows and a bundle on
  # macOS by default; a test wants a plain console program that ctest can find.
  # Its own folder: nukora-qt's folder holds windeployqt's trimmed copy of Qt (only
  # the "windows" platform plugin), which would shadow the full Qt installation
  # that has the "offscreen" plugin this test needs.
  set_target_properties(qt_shell_test PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tests)
  qt_add_executable(library_test tests/library_test.cpp)
  target_link_libraries(library_test PRIVATE nukora_qt_ui Qt6::Test)
  set_target_properties(library_test PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tests)
  add_test(NAME library_test COMMAND library_test)
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(library_test PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
  endif()

  qt_add_executable(network_test tests/network_test.cpp)
  target_link_libraries(network_test PRIVATE nukora_qt_ui Qt6::Test)
  set_target_properties(network_test PROPERTIES WIN32_EXECUTABLE FALSE MACOSX_BUNDLE FALSE
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tests)
  add_test(NAME network_test COMMAND network_test)
  if(WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.22)
    set_tests_properties(network_test PROPERTIES
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
  endif()

  qt_add_executable(achievements_test tests/achievements_test.cpp)
  target_link_libraries(achievements_test PRIVATE nukora_qt_ui Qt6::Test)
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
get_target_property(_nukora_sdl_type ${NUKORA_SDL_TARGET} TYPE)
if(WIN32 AND _nukora_sdl_type STREQUAL "SHARED_LIBRARY" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
  add_custom_command(TARGET nukora_qt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:nukora_qt> $<TARGET_FILE_DIR:nukora_qt>
    COMMAND_EXPAND_LISTS)
endif()

# Windows: copy the Qt libraries, plugins and QML modules beside nukora-qt.exe,
# so it runs from Explorer without Qt on the PATH.
if(WIN32)
  set(NUKORA_WINDEPLOYQT "")
  if(TARGET Qt6::windeployqt)
    set(NUKORA_WINDEPLOYQT $<TARGET_FILE:Qt6::windeployqt>)
  else()
    get_target_property(_nukora_qmake Qt6::qmake IMPORTED_LOCATION)
    if(_nukora_qmake)
      get_filename_component(_nukora_qt_bin ${_nukora_qmake} DIRECTORY)
      find_program(NUKORA_WINDEPLOYQT_EXE windeployqt HINTS ${_nukora_qt_bin} NO_DEFAULT_PATH)
      if(NUKORA_WINDEPLOYQT_EXE)
        set(NUKORA_WINDEPLOYQT ${NUKORA_WINDEPLOYQT_EXE})
      endif()
    endif()
  endif()
  if(NUKORA_WINDEPLOYQT)
    add_custom_command(TARGET nukora_qt POST_BUILD
      COMMAND ${NUKORA_WINDEPLOYQT} --qmldir ${CMAKE_CURRENT_SOURCE_DIR} --no-translations
              --no-compiler-runtime $<TARGET_FILE:nukora_qt>
      COMMENT "windeployqt: copying Qt beside nukora-qt.exe"
      VERBATIM)
  else()
    message(WARNING "windeployqt not found: run nukora-qt.exe with Qt's bin folder on the PATH")
  endif()
endif()

# ---- installing (cmake --install, and the release zip: cpack) ----
# Windows: everything in one folder (the program, Qt beside it, the MSVC
# runtime, the documents), to unzip and run. Elsewhere: the usual bin/ and
# share/doc/nukora/, with the system's Qt.
if(WIN32)
  install(TARGETS nukora_qt RUNTIME DESTINATION .)
  if(NUKORA_WINDEPLOYQT)
    # Qt beside the installed program; --no-opengl-sw: Qt Quick draws with
    # Direct3D here, so the 20 MB software OpenGL fallback is not needed.
    install(CODE "
      execute_process(COMMAND \"${NUKORA_WINDEPLOYQT}\" --qmldir \"${CMAKE_CURRENT_SOURCE_DIR}\"
                              --no-translations --no-compiler-runtime --no-opengl-sw
                              \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/$<TARGET_FILE_NAME:nukora_qt>\"
                      RESULT_VARIABLE _nukora_deploy)
      if(_nukora_deploy)
        message(FATAL_ERROR \"windeployqt failed (\${_nukora_deploy})\")
      endif()")
  else()
    install(CODE "message(FATAL_ERROR \"windeployqt was not found: the installed program would not find Qt\")")
  endif()
  # The MSVC runtime (msvcp140.dll, vcruntime140*.dll) beside the program: no
  # Visual C++ Redistributable to install first.
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
  set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)  # (part of Windows 10 and 11)
  include(InstallRequiredSystemLibraries)
else()
  include(GNUInstallDirs)
  install(TARGETS nukora_qt RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
endif()
