cmake_minimum_required(VERSION 3.16)
project(nemu LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(EMU_SANITIZE "Build with AddressSanitizer + UBSan" OFF)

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

# ---- NES core (no SDL, no I/O: builds and tests headless) ----
file(GLOB NES_CORE_SOURCES CONFIGURE_DEPENDS nes/core/*.cpp nes/core/mappers/*.cpp)
add_library(nes_core STATIC ${NES_CORE_SOURCES})
target_include_directories(nes_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(nes_core PUBLIC emu_warnings)

# ---- tests ----
enable_testing()
set(NES_ROMS ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms)

add_executable(nestest_runner nes/tests/nestest_runner.cpp)
target_link_libraries(nestest_runner PRIVATE nes_core)
add_test(NAME nestest_trace COMMAND nestest_runner ${NES_ROMS}/nestest.nes ${NES_ROMS}/nestest.log)

add_executable(screen_runner nes/tests/screen_runner.cpp)
target_link_libraries(screen_runner PRIVATE nes_core)

add_executable(blargg_runner nes/tests/blargg_runner.cpp)
target_link_libraries(blargg_runner PRIVATE nes_core)

foreach(t nes/tests/cartridge_test nes/tests/cpu_test nes/tests/ppu_test nes/tests/ppu_render_test nes/tests/apu_test common/tests/archive_test)
  get_filename_component(name ${t} NAME)
  add_executable(${name} ${t}.cpp)
  target_link_libraries(${name} PRIVATE nes_core)
  add_test(NAME ${name} COMMAND ${name} ${NES_ROMS}/nestest.nes)
endforeach()

# ---- blargg's CPU tests (ROMs are not redistributed; drop them in the folder below) ----
set(NEMU_BLARGG_DIR ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms/blargg CACHE PATH "Folder with blargg's .nes test ROMs")
set(BLARGG_PASSING
  01-basics 02-implied 03-immediate 04-zero_page
  05-zp_xy 06-absolute 07-abs_xy 08-ind_x
  09-ind_y 10-branches 11-stack 12-jmp_jsr
  13-rts 14-rti 15-brk 16-special
  1-instr_timing 2-branch_timing 1-cli_latency 2-nmi_and_brk
  3-nmi_and_irq 4-irq_and_dma 5-branch_delays_irq)
if(EXISTS ${NEMU_BLARGG_DIR}/01-basics.nes)
  foreach(rom ${BLARGG_PASSING})
    add_test(NAME blargg_${rom} COMMAND blargg_runner ${NEMU_BLARGG_DIR}/${rom}.nes --quiet --max-seconds 60)
    set_tests_properties(blargg_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
else()
  message(STATUS "blargg ROMs not found in ${NEMU_BLARGG_DIR}: skipping blargg_* tests")
endif()

# ---- blargg's PPU tests (second suite; same policy: ROMs are not redistributed) ----
set(NEMU_BLARGG2_DIR ${CMAKE_CURRENT_SOURCE_DIR}/nes/tests/roms/blargg2 CACHE PATH "Folder with blargg's PPU test ROMs")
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
if(EXISTS ${NEMU_BLARGG2_DIR}/oam_read.nes)
  foreach(rom ${BLARGG2_NEW_FORMAT})
    add_test(NAME blargg2_${rom} COMMAND blargg_runner ${NEMU_BLARGG2_DIR}/${rom}.nes --quiet --max-seconds 60)
    set_tests_properties(blargg2_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
  foreach(rom ${BLARGG2_SCREEN_FORMAT})
    add_test(NAME blargg2_${rom} COMMAND screen_runner ${NEMU_BLARGG2_DIR}/${rom}.nes --seconds 30)
    set_tests_properties(blargg2_${rom} PROPERTIES TIMEOUT 300)
  endforeach()
else()
  message(STATUS "blargg2 ROMs not found in ${NEMU_BLARGG2_DIR}: skipping blargg2_* tests")
endif()
