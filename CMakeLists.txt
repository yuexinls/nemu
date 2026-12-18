# Copyright (c) 2026 Nukora
# This Source Code Form is subject to the terms of the
# Mozilla Public License, v. 2.0.
# If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

cmake_minimum_required(VERSION 3.16)

# The version lives in common/version.h (the Makefile build needs no CMake).
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/common/version.h _nukora_version_lines REGEX "^#define NUKORA_(VERSION|STAGE) ")
string(REGEX MATCH "NUKORA_VERSION \"([0-9]+\\.[0-9]+\\.[0-9]+)\"" _ "${_nukora_version_lines}")
set(NUKORA_VERSION ${CMAKE_MATCH_1})
string(REGEX MATCH "NUKORA_STAGE \"([a-z]*)\"" _ "${_nukora_version_lines}")
set(NUKORA_STAGE ${CMAKE_MATCH_1})
if(NOT NUKORA_VERSION)
  message(FATAL_ERROR "common/version.h: no NUKORA_VERSION \"x.y.z\" line")
endif()
if(NUKORA_STAGE)
  set(NUKORA_RELEASE ${NUKORA_VERSION}-${NUKORA_STAGE})
else()
  set(NUKORA_RELEASE ${NUKORA_VERSION})
endif()

project(nukora VERSION ${NUKORA_VERSION} LANGUAGES CXX)
message(STATUS "Nukora ${NUKORA_RELEASE}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(EMU_SANITIZE "Build with AddressSanitizer + UBSan" OFF)
option(NUKORA_BUILD_TESTS "Build the tests (off: only the libraries and programs, a quicker build)" ON)

# Build speed with Visual Studio: each project compiles its files in parallel
# (/MP; SDL's ~300 files included, as it is added below). For the projects in
# parallel too: cmake --build build --config Release --parallel
if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
  add_compile_options(/MP)
endif()

add_library(emu_warnings INTERFACE)
if(MSVC)
  target_compile_options(emu_warnings INTERFACE /W4)
else()
  target_compile_options(emu_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
  if(EMU_SANITIZE)
    target_compile_options(emu_warnings INTERFACE -fsanitize=address,undefined -fno-sanitize-recover=undefined)
    target_link_options(emu_warnings INTERFACE -fsanitize=address,undefined)
  endif()
endif()

# ---- console-agnostic pieces every core and frontend share: the Console
# interface, core registry, save-state files, patching, resampler ----
file(GLOB EMU_COMMON_SOURCES CONFIGURE_DEPENDS common/*.cpp)
add_library(emu_common STATIC ${EMU_COMMON_SOURCES})
target_include_directories(emu_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(emu_common PUBLIC emu_warnings)

# ---- NES core (no SDL, no I/O: builds and tests headless) ----
file(GLOB NES_CORE_SOURCES CONFIGURE_DEPENDS nes/core/*.cpp nes/core/mappers/*.cpp)
add_library(nes_core STATIC ${NES_CORE_SOURCES})
target_include_directories(nes_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nes_core PUBLIC emu_common emu_warnings)

# ---- SNES core (M14: the 65C816; M15: the 5A22 system, PPU registers, cartridge) ----
file(GLOB SNES_CORE_SOURCES CONFIGURE_DEPENDS snes/core/*.cpp)
add_library(snes_core STATIC ${SNES_CORE_SOURCES})
target_include_directories(snes_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(snes_core PUBLIC emu_common emu_warnings)

# ---- the test console: a made-up core that keeps the Console interface general ----
add_library(test_core STATIC testcore/testcore.cpp)
target_include_directories(test_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_core PUBLIC emu_common emu_warnings)

# ---- frontend library: App, input mapping, pacing, screenshots. No SDL in here. ----
add_library(frontend_lib STATIC frontend/app.cpp frontend/session.cpp frontend/paths.cpp frontend/keys.cpp frontend/cheats.cpp frontend/png.cpp frontend/game_title.cpp frontend/input_map.cpp frontend/bmp.cpp frontend/cores.cpp frontend/emu_thread.cpp frontend/movie.cpp)
find_package(Threads REQUIRED)
target_include_directories(frontend_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(frontend_lib PUBLIC nes_core snes_core test_core emu_common emu_warnings Threads::Threads)
if(WIN32)
  target_link_libraries(frontend_lib PUBLIC winmm)  # timeBeginPeriod: 1 ms waits in the emulation thread
endif()

# ---- tests ----
enable_testing()
if(NUKORA_BUILD_TESTS)
set(NES_ROMS ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms)

add_executable(nestest_runner nes/tests/nestest_runner.cpp)
target_link_libraries(nestest_runner PRIVATE nes_core)
add_test(NAME nestest_trace COMMAND nestest_runner ${NES_ROMS}/nestest.nes ${NES_ROMS}/nestest.log)

add_executable(screen_runner nes/tests/screen_runner.cpp)
target_link_libraries(screen_runner PRIVATE nes_core)

add_executable(blargg_runner nes/tests/blargg_runner.cpp)
target_link_libraries(blargg_runner PRIVATE nes_core)

add_executable(holymapperel_runner nes/tests/holymapperel_runner.cpp)
target_link_libraries(holymapperel_runner PRIVATE nes_core)

foreach(t nes/tests/cartridge_test nes/tests/mapper_test nes/tests/cpu_test nes/tests/ppu_test nes/tests/ppu_render_test nes/tests/apu_test
         nes/tests/controller_test common/tests/archive_test common/tests/resampler_test common/tests/patch_test common/tests/common_test testcore/tests/testcore_test
         frontend/tests/frame_pacer_test frontend/tests/input_map_test frontend/tests/bmp_test frontend/tests/app_test frontend/tests/host_test frontend/tests/emu_thread_test frontend/tests/game_title_test frontend/tests/png_test frontend/tests/cheats_test frontend/tests/paths_test)
  get_filename_component(name ${t} NAME)
  add_executable(${name} ${t}.cpp)
  target_link_libraries(${name} PRIVATE frontend_lib nes_core)
  add_test(NAME ${name} COMMAND ${name} ${NES_ROMS}/nestest.nes)
endforeach()

# ---- blargg's CPU tests (ROMs are not redistributed; drop them in the folder below) ----
set(NUKORA_BLARGG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms/blargg CACHE PATH "Folder with blargg's .nes test ROMs")
set(BLARGG_PASSING
  01-basics 02-implied 03-immediate 04-zero_page
  05-zp_xy 06-absolute 07-abs_xy 08-ind_x
  09-ind_y 10-branches 11-stack 12-jmp_jsr
  13-rts 14-rti 15-brk 16-special
  1-instr_timing 2-branch_timing 1-cli_latency 2-nmi_and_brk
  3-nmi_and_irq 4-irq_and_dma 5-branch_delays_irq)
if(EXISTS ${NUKORA_BLARGG_DIR}/01-basics.nes)
  foreach(rom ${BLARGG_PASSING})
    add_test(NAME blargg_${rom} COMMAND blargg_runner ${NUKORA_BLARGG_DIR}/${rom}.nes --quiet --max-seconds 60)
    set_tests_properties(blargg_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
else()
  message(STATUS "blargg ROMs not found in ${NUKORA_BLARGG_DIR}: skipping blargg_* tests")
endif()

# ---- blargg's PPU tests (second suite; same policy: ROMs are not redistributed) ----
set(NUKORA_BLARGG2_DIR ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms/blargg2 CACHE PATH "Folder with blargg's PPU test ROMs")
# New-format ROMs report through $6000; the 2005-era ones print PASSED/FAILED on screen.
set(BLARGG2_NEW_FORMAT
  01-vbl_basics 02-vbl_set_time 03-vbl_clear_time 04-nmi_control
  05-nmi_timing 06-suppression 07-nmi_on_timing 08-nmi_off_timing
  09-even_odd_frames 10-even_odd_timing oam_read ppu_open_bus)
set(BLARGG2_SCREEN_FORMAT
  1.frame_basics 2.vbl_timing 3.even_odd_frames 4.vbl_clear_timing
  5.nmi_suppression 6.nmi_disable 7.nmi_timing 01.basics
  02.alignment 03.corners 04.flip 05.left_clip
  06.right_edge 07.screen_bottom 08.double_height 09.timing_basics
  10.timing_order 11.edge_timing)
if(EXISTS ${NUKORA_BLARGG2_DIR}/oam_read.nes)
  foreach(rom ${BLARGG2_NEW_FORMAT})
    add_test(NAME blargg2_${rom} COMMAND blargg_runner ${NUKORA_BLARGG2_DIR}/${rom}.nes --quiet --max-seconds 60)
    set_tests_properties(blargg2_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
  foreach(rom ${BLARGG2_SCREEN_FORMAT})
    add_test(NAME blargg2_${rom} COMMAND screen_runner ${NUKORA_BLARGG2_DIR}/${rom}.nes --seconds 30)
    set_tests_properties(blargg2_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
else()
  message(STATUS "blargg2 ROMs not found in ${NUKORA_BLARGG2_DIR}: skipping blargg2_* tests")
endif()

# ---- blargg's MMC3 tests (mmc3_test; mapper 4). Two IRQ revisions exist: 5-MMC3 checks the
# newer (rev B, "normal") behaviour; 6-MMC3_alt and 6-MMC6 need the old one (--mmc3-alt).
set(NUKORA_BLARGG3_DIR ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms/blargg3 CACHE PATH "Folder with blargg's mmc3_test ROMs")
if(EXISTS ${NUKORA_BLARGG3_DIR}/1-clocking.nes)
  foreach(rom 1-clocking 2-details 3-A12_clocking 4-scanline_timing 5-MMC3)
    add_test(NAME blargg3_${rom} COMMAND blargg_runner ${NUKORA_BLARGG3_DIR}/${rom}.nes --quiet --max-seconds 60)
    set_tests_properties(blargg3_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
  foreach(rom 6-MMC3_alt 6-MMC6)
    add_test(NAME blargg3_${rom} COMMAND blargg_runner ${NUKORA_BLARGG3_DIR}/${rom}.nes --quiet --max-seconds 60 --mmc3-alt)
    set_tests_properties(blargg3_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
else()
  message(STATUS "mmc3_test ROMs not found in ${NUKORA_BLARGG3_DIR}: skipping blargg3_* tests")
endif()

# ---- the accuracy-pass ROMs (M9): blargg's and others' from the nes-test-roms collection,
# one subfolder per suite in nes/tests/roms/blargg4 (rom_singles flattened into their suite folder).
set(NUKORA_BLARGG4_DIR ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms/blargg4 CACHE PATH "Folder with the M9 test ROM suites")
# Report through $6000.
set(BLARGG4_MEMORY
  apu_reset/4015_cleared apu_reset/4017_timing apu_reset/4017_written apu_reset/irq_flag_cleared
  apu_reset/len_ctrs_enabled apu_reset/works_immediately
  apu_test/1-len_ctr apu_test/2-len_table apu_test/3-irq_flag apu_test/4-jitter apu_test/5-len_timing
  apu_test/6-irq_flag_timing apu_test/7-dmc_basics apu_test/8-dmc_rates
  cpu_dummy_writes/cpu_dummy_writes_oam cpu_dummy_writes/cpu_dummy_writes_ppumem
  cpu_exec_space/test_cpu_exec_space_apu cpu_exec_space/test_cpu_exec_space_ppuio
  cpu_reset/ram_after_reset cpu_reset/registers
  instr_misc/01-abs_x_wrap instr_misc/02-branch_wrap instr_misc/03-dummy_reads instr_misc/04-dummy_reads_apu
  oam_stress/oam_stress ppu_read_buffer/test_ppu_read_buffer
  sprdma_and_dmc_dma/sprdma_and_dmc_dma sprdma_and_dmc_dma/sprdma_and_dmc_dma_512)
# Print "Passed"/"Failed" on screen.
set(BLARGG4_SCREEN
  cpu_dummy_reads/cpu_dummy_reads
  dmc_dma_during_read4/dma_2007_write dmc_dma_during_read4/dma_4016_read dmc_dma_during_read4/read_write_2007
  read_joy3/thorough_test
  sprite_overflow_tests/1.Basics sprite_overflow_tests/2.Details sprite_overflow_tests/3.Timing
  sprite_overflow_tests/4.Obscure sprite_overflow_tests/5.Emulator)
# Print a result code or a checksum; the accepted values come from the ROMs' readme/source.
# (Not registered: dmc_tests/* play sounds to be judged by ear; read_joy3 count_errors*
# only count DMC conflicts, which real hardware has too; read_joy3 test_buttons is interactive.)
set(BLARGG4_PPU2005 palette_ram power_up_palette sprite_ram vbl_clear_time vram_access)
if(EXISTS ${NUKORA_BLARGG4_DIR}/apu_test/1-len_ctr.nes)
  foreach(rom ${BLARGG4_MEMORY})
    string(REPLACE "/" "_" name ${rom})
    add_test(NAME blargg4_${name} COMMAND blargg_runner ${NUKORA_BLARGG4_DIR}/${rom}.nes --quiet --max-seconds 60)
    set_tests_properties(blargg4_${name} PROPERTIES TIMEOUT 300)
  endforeach()
  foreach(rom ${BLARGG4_SCREEN})
    string(REPLACE "/" "_" name ${rom})
    add_test(NAME blargg4_${name} COMMAND screen_runner ${NUKORA_BLARGG4_DIR}/${rom}.nes --seconds 30)
    set_tests_properties(blargg4_${name} PROPERTIES TIMEOUT 300)
  endforeach()
  foreach(rom ${BLARGG4_PPU2005})
    add_test(NAME blargg4_ppu2005_${rom}
             COMMAND screen_runner ${NUKORA_BLARGG4_DIR}/blargg_ppu_tests_2005.09.15b/${rom}.nes --seconds 30 --expect "$01")
    set_tests_properties(blargg4_ppu2005_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
  add_test(NAME blargg4_dmc_dma_during_read4_dma_2007_read
           COMMAND screen_runner ${NUKORA_BLARGG4_DIR}/dmc_dma_during_read4/dma_2007_read.nes --seconds 30
                   --expect 159A7A8F --expect 5E3DF9C4)
  add_test(NAME blargg4_dmc_dma_during_read4_double_2007_read
           COMMAND screen_runner ${NUKORA_BLARGG4_DIR}/dmc_dma_during_read4/double_2007_read.nes --seconds 30
                   --expect 85CFD627 --expect F018C287 --expect 440EF923 --expect E52F41A5)
  set_tests_properties(blargg4_dmc_dma_during_read4_dma_2007_read blargg4_dmc_dma_during_read4_double_2007_read
                       PROPERTIES TIMEOUT 300)
else()
  message(STATUS "M9 test ROMs not found in ${NUKORA_BLARGG4_DIR}: skipping blargg4_* tests")
endif()

# ---- Damian Yerrick's Holy Mapperel: one test per ROM; the file name says what the board is ----
set(NUKORA_HOLYMAPPEREL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms/holymapperel CACHE PATH "Folder with the Holy Mapperel testroms")
file(GLOB NUKORA_HOLYMAPPEREL_ROMS CONFIGURE_DEPENDS ${NUKORA_HOLYMAPPEREL_DIR}/M*.nes)
if(NUKORA_HOLYMAPPEREL_ROMS)
  foreach(rom ${NUKORA_HOLYMAPPEREL_ROMS})
    get_filename_component(name ${rom} NAME_WLE)  # not NAME_WE: "M78.3_..." has a dot
    add_test(NAME holymapperel_${name} COMMAND holymapperel_runner ${rom} --quiet)
    set_tests_properties(holymapperel_${name} PROPERTIES TIMEOUT 300)
  endforeach()
else()
  message(STATUS "Holy Mapperel ROMs not found in ${NUKORA_HOLYMAPPEREL_DIR}: skipping holymapperel_* tests")
endif()

# ---- SNES: the 65C816 ----
add_executable(w65816_unit_test snes/tests/w65816_unit_test.cpp)
target_link_libraries(w65816_unit_test PRIVATE snes_core)
add_test(NAME w65816_unit_test COMMAND w65816_unit_test)
# Tom Harte's SingleStepTests for the 65816 (2.6 GB; not in this repository):
#   git clone --depth 1 https://github.com/SingleStepTests/65816 snes/tests/data/65816
add_executable(w65816_test snes/tests/w65816_test.cpp)
target_link_libraries(w65816_test PRIVATE snes_core)
set(NUKORA_65816_TESTS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/snes/tests/data/65816/v1 CACHE PATH
    "Folder with SingleStepTests' 65816 v1/*.json files")
if(EXISTS ${NUKORA_65816_TESTS_DIR}/00.n.json)
  add_test(NAME w65816_singlestep COMMAND w65816_test ${NUKORA_65816_TESTS_DIR})
  set_tests_properties(w65816_singlestep PROPERTIES TIMEOUT 1200)
else()
  message(STATUS "65816 SingleStepTests not found in ${NUKORA_65816_TESTS_DIR}: skipping w65816_singlestep")
endif()

# ---- SNES: the SPC700 and the S-SMP ----
# SingleStepTests' spc700 suite (81 MB; not in this repository):
#   git clone --depth 1 https://github.com/SingleStepTests/spc700 snes/tests/data/spc700
add_executable(spc700_test snes/tests/spc700_test.cpp)
target_link_libraries(spc700_test PRIVATE snes_core)
set(NUKORA_SPC700_TESTS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/snes/tests/data/spc700/v1 CACHE PATH
    "Folder with SingleStepTests' spc700 v1/*.json files")
if(EXISTS ${NUKORA_SPC700_TESTS_DIR}/00.json)
  add_test(NAME spc700_singlestep COMMAND spc700_test ${NUKORA_SPC700_TESTS_DIR})
else()
  message(STATUS "SPC700 SingleStepTests not found in ${NUKORA_SPC700_TESTS_DIR}: skipping spc700_singlestep")
endif()
add_executable(snes_apu_test snes/tests/snes_apu_test.cpp)
target_link_libraries(snes_apu_test PRIVATE snes_core)
add_test(NAME snes_apu_test COMMAND snes_apu_test)
add_executable(snes_dsp_test snes/tests/snes_dsp_test.cpp)
target_link_libraries(snes_dsp_test PRIVATE snes_core)
add_test(NAME snes_dsp_test COMMAND snes_dsp_test)
# Not a test: plays an .spc file or a ROM's sound into a WAV file.
add_executable(snes_spc_play snes/tests/snes_spc_play.cpp)
target_link_libraries(snes_spc_play PRIVATE snes_core)

# ---- SNES: the 5A22 system ----
add_executable(snes_system_test snes/tests/snes_system_test.cpp)
target_link_libraries(snes_system_test PRIVATE snes_core)
add_test(NAME snes_system_test COMMAND snes_system_test)
add_executable(snes_frame_check snes/tests/snes_frame_check.cpp)
target_link_libraries(snes_frame_check PRIVATE snes_core frontend_lib)
add_executable(snes_power_cycle_check snes/tests/snes_power_cycle_check.cpp)
target_link_libraries(snes_power_cycle_check PRIVATE snes_core frontend_lib)
add_executable(snes_console_test snes/tests/snes_console_test.cpp)
target_link_libraries(snes_console_test PRIVATE snes_core frontend_lib)
add_test(NAME snes_console_test COMMAND snes_console_test)
add_executable(snes_gsu_test snes/tests/snes_gsu_test.cpp)
target_link_libraries(snes_gsu_test PRIVATE snes_core)
add_test(NAME snes_gsu_test COMMAND snes_gsu_test)
add_executable(snes_sa1_test snes/tests/snes_sa1_test.cpp)
target_link_libraries(snes_sa1_test PRIVATE snes_core)
add_test(NAME snes_sa1_test COMMAND snes_sa1_test)
add_executable(snes_sdd1_test snes/tests/snes_sdd1_test.cpp)
target_link_libraries(snes_sdd1_test PRIVATE snes_core)
add_test(NAME snes_sdd1_test COMMAND snes_sdd1_test)
add_executable(snes_spc7110_test snes/tests/snes_spc7110_test.cpp)
target_link_libraries(snes_spc7110_test PRIVATE snes_core)
add_test(NAME snes_spc7110_test COMMAND snes_spc7110_test)
add_executable(snes_obc1_test snes/tests/snes_obc1_test.cpp)
target_link_libraries(snes_obc1_test PRIVATE snes_core)
add_test(NAME snes_obc1_test COMMAND snes_obc1_test)
add_executable(snes_cx4_test snes/tests/snes_cx4_test.cpp)
target_link_libraries(snes_cx4_test PRIVATE snes_core)
add_test(NAME snes_cx4_test COMMAND snes_cx4_test)
add_executable(snes_st01x_test snes/tests/snes_st01x_test.cpp)
target_link_libraries(snes_st01x_test PRIVATE snes_core)
# The DSP-1's firmware is the player's (not part of Nukora): put dsp1b.rom in
# snes/tests/firmware/ (or point NUKORA_SNES_FIRMWARE elsewhere) to test the uPD7725 with it.
set(NUKORA_SNES_FIRMWARE "${CMAKE_CURRENT_SOURCE_DIR}/snes/tests/firmware" CACHE PATH "Folder with dsp1b.rom (optional)")
if(EXISTS ${NUKORA_SNES_FIRMWARE}/st010.rom AND EXISTS ${NUKORA_SNES_FIRMWARE}/st011.rom)
  add_test(NAME snes_st01x_test COMMAND snes_st01x_test ${NUKORA_SNES_FIRMWARE}/st010.rom ${NUKORA_SNES_FIRMWARE}/st011.rom)
else()
  add_test(NAME snes_st01x_test COMMAND snes_st01x_test)  # (without the player's firmware: the core alone)
endif()
add_executable(snes_dsp1_test snes/tests/snes_dsp1_test.cpp)
target_link_libraries(snes_dsp1_test PRIVATE snes_core)
if(EXISTS ${NUKORA_SNES_FIRMWARE}/dsp1b.rom)
  add_test(NAME snes_dsp1_test COMMAND snes_dsp1_test ${NUKORA_SNES_FIRMWARE}/dsp1b.rom)
else()
  message(STATUS "dsp1b.rom not found in ${NUKORA_SNES_FIRMWARE}: skipping snes_dsp1_test")
endif()
add_executable(snes_ppu_test snes/tests/snes_ppu_test.cpp)
target_link_libraries(snes_ppu_test PRIVATE snes_core)
add_test(NAME snes_ppu_test COMMAND snes_ppu_test)
add_executable(snes_text_runner snes/tests/snes_text_runner.cpp)
target_link_libraries(snes_text_runner PRIVATE snes_core)
set(NUKORA_SNES_ROMS ${CMAKE_CURRENT_SOURCE_DIR}/snes/tests/roms CACHE PATH "Folder with the SNES test ROM folders")
# The user's own games, when present in snes/tests/roms/games (never part of Nukora).
set(NUKORA_TMZ "${NUKORA_SNES_ROMS}/games/Tengai Makyou Zero (Japan).sfc")
if(EXISTS "${NUKORA_TMZ}")
  # SPC7110 + RTC-4513: the check program (A), backup set-up (B), then the clock-setting screen.
  add_test(NAME snes_game_tengai_makyou_zero COMMAND snes_power_cycle_check "${NUKORA_TMZ}"
           --boot 900:0080@30-630 --boot 600:8000@200-260 --boot 2400:1000@1500-1530 --crc 419568E9)  # (its title screen)
endif()
set(NUKORA_MMX2 "${NUKORA_SNES_ROMS}/games/Mega Man X2 (USA).sfc")
if(EXISTS "${NUKORA_MMX2}" AND EXISTS "${NUKORA_SNES_FIRMWARE}/cx4.rom")
  # CX4: its boot self-test, the intro, then the title's wireframe X (the CX4's 3D) in mid-spin.
  add_test(NAME snes_game_mega_man_x2 COMMAND snes_power_cycle_check "${NUKORA_MMX2}"
           --boot 4700 --firmware "${NUKORA_SNES_FIRMWARE}/cx4.rom" --crc 6A354BD0)
endif()

# ---- determinism and input recordings (the speedrun groundwork) ----
# Each game here (whichever are present) is run three times and compared state by state.
set(NUKORA_DETERMINISM_GAMES "")
foreach(candidate "${NES_ROMS}/nestest.nes" "${NUKORA_TMZ}" "${NUKORA_MMX2}")
  if(EXISTS "${candidate}")
    list(APPEND NUKORA_DETERMINISM_GAMES "${candidate}")
  endif()
endforeach()
foreach(folder "${NUKORA_HOLYMAPPEREL_DIR}" "${NUKORA_SNES_ROMS}/peterlemon/gsu" "${NUKORA_SNES_ROMS}/peterlemon/ppu" "${NUKORA_SNES_ROMS}/undisbeliever")
  file(GLOB found "${folder}/*.nes" "${folder}/*.sfc")
  if(found)
    list(SORT found)
    list(GET found 0 first)
    list(APPEND NUKORA_DETERMINISM_GAMES "${first}")
  endif()
endforeach()
add_executable(determinism_test frontend/tests/determinism_test.cpp)
target_link_libraries(determinism_test PRIVATE frontend_lib nes_core)
add_test(NAME determinism_test COMMAND determinism_test --firmware "${NUKORA_SNES_FIRMWARE}" ${NUKORA_DETERMINISM_GAMES})
# Padding inside a struct saved whole makes states differ between runs: this
# finds it without needing a game (only where clang++ and Python are around).
find_program(NUKORA_CLANGXX clang++)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(NUKORA_CLANGXX AND Python3_Interpreter_FOUND)
  add_test(NAME state_padding_check COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_state_padding.py")
endif()
add_executable(movie_test frontend/tests/movie_test.cpp)
target_link_libraries(movie_test PRIVATE frontend_lib nes_core)
if(EXISTS "${NUKORA_TMZ}")  # (an SNES game with a clock and battery RAM, threaded)
  add_test(NAME movie_test COMMAND movie_test "${NUKORA_TMZ}" "${NUKORA_SNES_FIRMWARE}")
else()
  add_test(NAME movie_test COMMAND movie_test)
endif()
# gilyon's cputest (github.com/gilyon/snes-tests releases): cputest/cputest-basic.sfc, cputest-full.sfc
foreach(rom basic full)
  if(EXISTS ${NUKORA_SNES_ROMS}/cputest/cputest-${rom}.sfc)
    add_test(NAME snes_cputest_${rom} COMMAND snes_text_runner ${NUKORA_SNES_ROMS}/cputest/cputest-${rom}.sfc
             --pass Success --fail Failed --press-a "Press A" --frames 6000)
  else()
    message(STATUS "cputest-${rom}.sfc not found in ${NUKORA_SNES_ROMS}/cputest: skipping snes_cputest_${rom}")
  endif()
endforeach()
# gilyon's spctest (built like cputest; needs spcasm): spctest/spctest.sfc
if(EXISTS ${NUKORA_SNES_ROMS}/spctest/spctest.sfc)
  add_test(NAME snes_spctest COMMAND snes_text_runner ${NUKORA_SNES_ROMS}/spctest/spctest.sfc
           --pass Success --fail Failed --press-a "Press A" --frames 6000)
else()
  message(STATUS "spctest.sfc not found in ${NUKORA_SNES_ROMS}/spctest: skipping snes_spctest")
endif()
# blargg's SNES APU tests: blargg/spc_smp.sfc, spc_timer.sfc, spc_mem_access_times.sfc,
# spc_dsp6.sfc. They print "PASSED TESTS" when done, "Failed nn" on a failure.
foreach(rom spc_smp spc_timer spc_mem_access_times spc_dsp6)
  if(EXISTS ${NUKORA_SNES_ROMS}/blargg/${rom}.sfc)
    set(frames 2000)
    if(rom STREQUAL "spc_smp")
      set(frames 6000)
    elseif(rom STREQUAL "spc_dsp6")
      set(frames 15000)
    endif()
    add_test(NAME snes_blargg_${rom} COMMAND snes_text_runner ${NUKORA_SNES_ROMS}/blargg/${rom}.sfc
             --pass "PASSED TESTS" --fail "Failed" --frames ${frames})
    set_tests_properties(snes_blargg_${rom} PROPERTIES TIMEOUT 600)
  else()
    message(STATUS "${rom}.sfc not found in ${NUKORA_SNES_ROMS}/blargg: skipping snes_blargg_${rom}")
  endif()
endforeach()
# PeterLemon's tests (github.com/PeterLemon/SNES): CPUTest/CPU/*/CPU*.sfc and
# PeterLemon's PPU demos (his SNES repository, PPU/*), in peterlemon/ppu/: the
# picture after N frames against a CRC taken when it matched his screenshot.
set(NUKORA_PPU_FRAME_CHECKS
  "8x8BG1Map2BPP32x328PAL|120|AD98077B|" "8x8BG3Map2BPP32x328PAL|120|47A7FD2B|"
  "8x8BG4Map2BPP32x328PAL|120|47A7FD2B|" "8x8BGMap4BPP32x328PAL|120|49729057|"
  "8x8BGMapTileFlip|120|867E7D30|" "HiColor3840|120|53289328|" "HiColor575Myst|120|99E05200|"
  "HiColor64PerTileRow|120|19CBAD80|" "HiColor64PerTileRowPseudoHiRes|120|62BE1164|"
  "InterlaceMoogle|120|7FD37322|" "InterlaceRPG|120|C5A1E25E|" "Mode7HDMA|120|EF3B89E0|"
  "Perspective|120|B4566170|" "RedSpaceIndirectHDMA|120|1586257C|" "WindowHDMA|120|C308E0D6|"
  "MosaicMode5|200|9B76D992|0010" "MosaicMode3|200|29F97BB0|0010"
  "MonsterFarmJump|1100|41450687|")  # (his homebrew game: the title screen, with colour math)
set(NUKORA_PPU_FOUND 0)
foreach(check ${NUKORA_PPU_FRAME_CHECKS})
  string(REPLACE "|" ";" parts "${check}")
  list(GET parts 0 name)
  list(GET parts 1 frames)
  list(GET parts 2 crc)
  list(GET parts 3 press)
  set(rom ${NUKORA_SNES_ROMS}/peterlemon/ppu/${name}.sfc)
  if(EXISTS ${rom})
    set(args ${rom} --frames ${frames} --crc ${crc})
    if(press)
      list(APPEND args --press ${press} --hold 40)  # (R held for 40 frames: mosaic up)
    endif()
    add_test(NAME snes_ppu_${name} COMMAND snes_frame_check ${args})
    math(EXPR NUKORA_PPU_FOUND "${NUKORA_PPU_FOUND} + 1")
  endif()
endforeach()
if(NUKORA_PPU_FOUND EQUAL 0)
  message(STATUS "PeterLemon PPU demos not found in ${NUKORA_SNES_ROMS}/peterlemon/ppu: skipping snes_ppu_*")
endif()

# undisbeliever's snes-test-roms (built with bass-untech; the .sfc files from bin/, flat, in
# undisbeliever/): pictures after 180 frames. Every vmain-* variant must draw the same picture
# (with or without VMAIN's address remapping); the others were checked against the tests'
# descriptions (object-dropout: the 32-sprite / 34-sliver / X=256 rules; vram-mid-scanline:
# white = writes outside vblank ignored).
set(NUKORA_UNDISBELIEVER_CHECKS
  "object-dropout-test|A1524230" "vram-mid-scanline-test|8EAFD0B5" "inidisp_brightness_0|010994C6"
  "window-mask-logic|30D7B782" "hdma-to-cgram|06737A5D" "hdma-indirect-mapping|15323C9B"
  "vmain-1bpp-no-remapping|3DA3E06B" "vmain-1bpp-with-remapping|3DA3E06B"
  "vmain-2bpp-no-remapping|4A6131F1" "vmain-2bpp-split-with-remapping|4A6131F1" "vmain-2bpp-with-remapping|4A6131F1"
  "vmain-4bpp-no-remapping|E48C9AFC" "vmain-4bpp-no-remapping-word|E48C9AFC"
  "vmain-4bpp-with-remapping|E48C9AFC" "vmain-4bpp-with-remapping-word|E48C9AFC"
  "vmain-8bpp-no-remapping|F1FE471C" "vmain-8bpp-with-remapping|F1FE471C"
  "vmain-mode7-image-no-remapping|493D3699" "vmain-mode7-image-tilemap|493D3699"
  "vmain-mode7-image-with-8bit-remapping|493D3699" "vmain-mode7-image-with-10bit-remapping|493D3699")
set(NUKORA_UNDISBELIEVER_FOUND 0)
foreach(check ${NUKORA_UNDISBELIEVER_CHECKS})
  string(REPLACE "|" ";" parts "${check}")
  list(GET parts 0 name)
  list(GET parts 1 crc)
  if(EXISTS ${NUKORA_SNES_ROMS}/undisbeliever/${name}.sfc)
    add_test(NAME snes_ud_${name} COMMAND snes_frame_check ${NUKORA_SNES_ROMS}/undisbeliever/${name}.sfc --frames 180 --crc ${crc})
    math(EXPR NUKORA_UNDISBELIEVER_FOUND "${NUKORA_UNDISBELIEVER_FOUND} + 1")
  endif()
endforeach()
if(NUKORA_UNDISBELIEVER_FOUND EQUAL 0)
  message(STATUS "undisbeliever's test ROMs not found in ${NUKORA_SNES_ROMS}/undisbeliever: skipping snes_ud_*")
endif()

# PeterLemon's Super FX tests (his SNES repository, CHIP/GSU), flat in peterlemon/gsu/: the
# instruction tests print PASS/FAIL for each case; the graphics demos are checked by CRC (each
# picture matched his screenshot, except 256x192 PlotPixel, whose screenshot is 2 lines higher
# than its own HDMA table puts it: the 128 and 160 versions match exactly).
file(GLOB NUKORA_GSU_TESTS CONFIGURE_DEPENDS ${NUKORA_SNES_ROMS}/peterlemon/gsu/GSU[A-Z]*.sfc)
foreach(rom ${NUKORA_GSU_TESTS})
  get_filename_component(name ${rom} NAME_WE)
  if(NOT name MATCHES "BPP")
    add_test(NAME snes_gsu_${name} COMMAND snes_text_runner ${rom} --pass PASS --fail FAIL --frames 600 --run-all)
  endif()
endforeach()
set(NUKORA_GSU_FRAME_CHECKS
  "GSU2BPP256x128FillPoly|5E4B087A" "GSU2BPP256x160FillPoly|419A9B6A" "GSU2BPP256x192FillPoly|B015930F"
  "GSU2BPP256x128PlotLine|B9FA35E8" "GSU2BPP256x160PlotLine|592C37C6" "GSU2BPP256x192PlotLine|766DEC6A"
  "GSU2BPP256x128PlotPixel|3EF46F5B" "GSU2BPP256x160PlotPixel|2125FC4B" "GSU2BPP256x192PlotPixel|D0AAF42E"
  "GSU4BPP256x128FillPoly|5E4B087A" "GSU4BPP256x160FillPoly|419A9B6A" "GSU4BPP256x192FillPoly|B015930F"
  "GSU4BPP256x128PlotLine|B9FA35E8" "GSU4BPP256x160PlotLine|592C37C6" "GSU4BPP256x192PlotLine|766DEC6A"
  "GSU4BPP256x128PlotPixel|3EF46F5B" "GSU4BPP256x160PlotPixel|2125FC4B" "GSU4BPP256x192PlotPixel|D0AAF42E"
  "GSU8BPP256x128FillPoly|5E4B087A" "GSU8BPP256x160FillPoly|419A9B6A" "GSU8BPP256x192FillPoly|B015930F"
  "GSU8BPP256x128PlotLine|B9FA35E8" "GSU8BPP256x160PlotLine|592C37C6" "GSU8BPP256x192PlotLine|766DEC6A"
  "GSU8BPP256x128PlotPixel|3EF46F5B" "GSU8BPP256x160PlotPixel|2125FC4B" "GSU8BPP256x192PlotPixel|D0AAF42E")
foreach(check ${NUKORA_GSU_FRAME_CHECKS})
  string(REPLACE "|" ";" parts "${check}")
  list(GET parts 0 name)
  list(GET parts 1 crc)
  if(EXISTS ${NUKORA_SNES_ROMS}/peterlemon/gsu/${name}.sfc)
    add_test(NAME snes_gsu_${name} COMMAND snes_frame_check ${NUKORA_SNES_ROMS}/peterlemon/gsu/${name}.sfc --frames 300 --crc ${crc})
  endif()
endforeach()

# CPUTest/SPC700/*/SPC700*.sfc, flat in peterlemon/ (the SPC700 ones take ~1800 frames)
file(GLOB NUKORA_PETERLEMON_ROMS CONFIGURE_DEPENDS ${NUKORA_SNES_ROMS}/peterlemon/CPU*.sfc ${NUKORA_SNES_ROMS}/peterlemon/SPC700*.sfc)
if(NUKORA_PETERLEMON_ROMS)
  foreach(rom ${NUKORA_PETERLEMON_ROMS})
    get_filename_component(name ${rom} NAME_WE)
    set(frames 900)
    if(name MATCHES "^SPC700")
      set(frames 2400)
    endif()
    add_test(NAME snes_peterlemon_${name} COMMAND snes_text_runner ${rom} --pass PASS --fail FAIL --frames ${frames} --run-all)
  endforeach()
else()
  message(STATUS "PeterLemon CPU tests not found in ${NUKORA_SNES_ROMS}/peterlemon: skipping snes_peterlemon_*")
endif()
endif()  # NUKORA_BUILD_TESTS

# ---- the desktop programs (opt-in) ---------------------------------------------
#   cmake -B build -DNUKORA_BUILD_FRONTEND=ON            # SDL program; uses an installed SDL2 (e.g. vcpkg), else downloads SDL2
#   cmake -B build -DNUKORA_BUILD_FRONTEND=ON -DNUKORA_FETCH_SDL=OFF   # installed SDL2 only (no download)
#   cmake -B build -DNUKORA_BUILD_QT=ON -DCMAKE_PREFIX_PATH=C:/Qt/6.12.1/msvc2022_64   # Qt shell (also uses SDL2)
option(NUKORA_BUILD_FRONTEND "Build the SDL2 desktop frontend (target: nukora)" OFF)
option(NUKORA_BUILD_QT "Build the Qt 6 Quick shell (target: nukora_qt; needs Qt 6.4+ and SDL2)" OFF)
option(NUKORA_FETCH_SDL "If SDL2 is not installed, download and build it" ON)
if(NUKORA_BUILD_FRONTEND OR NUKORA_BUILD_QT)
  find_package(SDL2 CONFIG QUIET)
  if(NOT SDL2_FOUND AND NUKORA_FETCH_SDL)
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)   # build SDL statically: no SDL2.dll to ship
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
      set(NUKORA_SDL_TS DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    endif()
    FetchContent_Declare(SDL2
      URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.9/SDL2-2.30.9.zip
      ${NUKORA_SDL_TS})
    FetchContent_MakeAvailable(SDL2)
  endif()

  set(NUKORA_SDL_TARGET "")
  foreach(candidate SDL2::SDL2-static SDL2-static SDL2::SDL2 SDL2)
    if(NOT NUKORA_SDL_TARGET AND TARGET ${candidate})
      set(NUKORA_SDL_TARGET ${candidate})
    endif()
  endforeach()
  if(NOT NUKORA_SDL_TARGET)
    message(FATAL_ERROR "SDL2 was not found. Install it (e.g. vcpkg install sdl2) or use -DNUKORA_FETCH_SDL=ON, "
                        "or configure with -DNUKORA_BUILD_FRONTEND=OFF -DNUKORA_BUILD_QT=OFF.")
  endif()
  message(STATUS "Nukora frontend: using SDL2 target ${NUKORA_SDL_TARGET}")

  # SDL sound and gamepads, without a window: shared by the SDL program and the Qt shell.
  add_library(nukora_sdl_io STATIC frontend/sdl/sdl_audio.cpp frontend/sdl/sdl_gamepads.cpp)
  target_link_libraries(nukora_sdl_io PUBLIC frontend_lib ${NUKORA_SDL_TARGET})

  if(NUKORA_BUILD_TESTS)
    add_executable(sdl_io_test frontend/tests/sdl_io_test.cpp)
    target_link_libraries(sdl_io_test PRIVATE nukora_sdl_io)
    add_test(NAME sdl_io_test COMMAND sdl_io_test)
  endif()

  if(NUKORA_BUILD_FRONTEND)
    add_executable(nukora frontend/sdl/main.cpp frontend/sdl/sdl_platform.cpp)
    target_link_libraries(nukora PRIVATE nukora_sdl_io frontend_lib nes_core ${NUKORA_SDL_TARGET})
    # An installed, dynamic SDL2 needs its DLL beside the executable on Windows.
    get_target_property(NUKORA_SDL_TYPE ${NUKORA_SDL_TARGET} TYPE)
    if(WIN32 AND NUKORA_SDL_TYPE STREQUAL "SHARED_LIBRARY" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
      add_custom_command(TARGET nukora POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:nukora> $<TARGET_FILE_DIR:nukora>
        COMMAND_EXPAND_LISTS)
    endif()
  endif()

  if(NUKORA_BUILD_QT)
    add_subdirectory(frontend/qt)
  endif()
endif()

# ---- the release package -------------------------------------------------------
#   cmake --build build --config Release
#   cmake --install build --config Release --prefix out    (a folder to run from)
#   cd build && cpack -C Release                           (Nukora-<version>-windows-x64.zip)
# The application (Qt) is what is released; the SDL program and the tests stay
# for development. Licences: LICENSE (Nukora's) and licenses/ (what is bundled),
# described in THIRD-PARTY-NOTICES.md.
if(NUKORA_BUILD_QT)
  if(WIN32)
    set(NUKORA_DOC_DIR .)
  else()
    include(GNUInstallDirs)
    set(NUKORA_DOC_DIR ${CMAKE_INSTALL_DOCDIR})
  endif()
  install(FILES README.md THIRD-PARTY-NOTICES.md DESTINATION ${NUKORA_DOC_DIR})
  install(FILES LICENSE DESTINATION ${NUKORA_DOC_DIR} RENAME LICENSE.txt)
  install(DIRECTORY docs/licenses/ DESTINATION ${NUKORA_DOC_DIR}/licenses)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/docs/release-notes/v${NUKORA_RELEASE}.md)
    install(FILES docs/release-notes/v${NUKORA_RELEASE}.md DESTINATION ${NUKORA_DOC_DIR} RENAME RELEASE-NOTES.md)
  endif()

  set(CPACK_PACKAGE_NAME Nukora)
  set(CPACK_PACKAGE_VENDOR Nukora)
  set(CPACK_PACKAGE_VERSION ${NUKORA_RELEASE})
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Nukora, an accuracy-first Nintendo console emulator")
  set(CPACK_RESOURCE_FILE_LICENSE ${CMAKE_CURRENT_SOURCE_DIR}/LICENSE)
  if(WIN32)
    set(CPACK_GENERATOR ZIP)
    set(CPACK_SYSTEM_NAME windows-x64)
  else()
    set(CPACK_GENERATOR TGZ)
    string(TOLOWER ${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR} CPACK_SYSTEM_NAME)
  endif()
  set(CPACK_PACKAGE_FILE_NAME Nukora-${NUKORA_RELEASE}-${CPACK_SYSTEM_NAME})
  set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)  # (unzips into a Nukora-<version>-... folder)
  set(CPACK_STRIP_FILES OFF)
  include(CPack)
endif()
