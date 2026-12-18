# Copyright (c) 2026 Nukora
# This Source Code Form is subject to the terms of the
# Mozilla Public License, v. 2.0.
# If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

# Minimal GNU make build. CMakeLists.txt is the primary build system; this
# file exists so the project can be built and verified where CMake is absent.
# POSIX ONLY (uses mkdir -p, find, /bin/sh): do not use it on Windows; use CMake.
CXX      ?= g++
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra -Wpedantic -Wshadow
CPPFLAGS += -I. -MMD -MP
BUILD    := build

CORE_SRC := $(wildcard common/*.cpp nes/core/*.cpp nes/core/mappers/*.cpp testcore/*.cpp)
CORE_OBJ := $(CORE_SRC:%.cpp=$(BUILD)/%.o)
FE_SRC   := $(wildcard frontend/*.cpp)
FE_OBJ   := $(FE_SRC:%.cpp=$(BUILD)/%.o)
TEST_SRC := $(wildcard nes/tests/*_test.cpp common/tests/*_test.cpp frontend/tests/*_test.cpp testcore/tests/*_test.cpp)
TEST_SRC := $(filter-out frontend/tests/sdl_io_test.cpp,$(TEST_SRC))  # needs SDL: CMake only
TEST_BIN := $(patsubst %.cpp,$(BUILD)/%,$(TEST_SRC))
RUNNER   := $(BUILD)/nes/tests/nestest_runner
RUNNERS  := $(RUNNER) $(BUILD)/nes/tests/blargg_runner $(BUILD)/nes/tests/screen_runner $(BUILD)/nes/tests/holymapperel_runner
ROMS     := nes/tests/roms

all: $(RUNNERS) $(TEST_BIN)

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c $< -o $@

$(BUILD)/libnescore.a: $(CORE_OBJ)
	ar rcs $@ $^

$(BUILD)/nes/tests/%_runner: $(BUILD)/nes/tests/%_runner.o $(BUILD)/libnescore.a
	$(CXX) $(CXXFLAGS) $^ -o $@ -pthread

$(BUILD)/libfrontend.a: $(FE_OBJ)
	ar rcs $@ $^

$(BUILD)/%_test: $(BUILD)/%_test.o $(BUILD)/libfrontend.a $(BUILD)/libnescore.a
	$(CXX) $(CXXFLAGS) $^ -o $@ -pthread

test: all
	@set -e; for t in $(TEST_BIN); do echo "== $$t"; $$t $(ROMS)/nestest.nes; done
	@if [ -f $(ROMS)/blargg/01-basics.nes ]; then for r in 01-basics 02-implied 03-immediate 04-zero_page 05-zp_xy 06-absolute 07-abs_xy 08-ind_x 09-ind_y 10-branches 11-stack 12-jmp_jsr 13-rts 14-rti 15-brk 16-special 1-instr_timing 2-branch_timing 1-cli_latency 2-nmi_and_brk 3-nmi_and_irq 4-irq_and_dma 5-branch_delays_irq; do printf 'blargg %-20s' $$r; $(BUILD)/nes/tests/blargg_runner $(ROMS)/blargg/$$r.nes --quiet --max-seconds 60 || exit 1; done; else echo 'blargg ROMs not found, skipping'; fi
	@if [ -f $(ROMS)/blargg2/oam_read.nes ]; then \
	  for r in 01-vbl_basics 02-vbl_set_time 03-vbl_clear_time 04-nmi_control 05-nmi_timing 06-suppression 07-nmi_on_timing 08-nmi_off_timing 09-even_odd_frames 10-even_odd_timing oam_read ppu_open_bus; do printf 'blargg2 %-20s' $$r; $(BUILD)/nes/tests/blargg_runner $(ROMS)/blargg2/$$r.nes --quiet --max-seconds 60 || exit 1; done; \
	  for r in 1.frame_basics 2.vbl_timing 3.even_odd_frames 4.vbl_clear_timing 5.nmi_suppression 6.nmi_disable 7.nmi_timing 01.basics 02.alignment 03.corners 04.flip 05.left_clip 06.right_edge 07.screen_bottom 08.double_height 09.timing_basics 10.timing_order 11.edge_timing; do printf 'screen  %-20s' $$r; $(BUILD)/nes/tests/screen_runner $(ROMS)/blargg2/$$r.nes --seconds 30 > /dev/null && echo PASS || { echo FAIL; exit 1; }; done; \
	else echo 'blargg2 ROMs not found, skipping'; fi
	@if [ -f $(ROMS)/blargg3/1-clocking.nes ]; then \
	  for r in 1-clocking 2-details 3-A12_clocking 4-scanline_timing 5-MMC3; do printf 'mmc3    %-20s' $$r; $(BUILD)/nes/tests/blargg_runner $(ROMS)/blargg3/$$r.nes --quiet --max-seconds 60 || exit 1; done; \
	  for r in 6-MMC3_alt 6-MMC6; do printf 'mmc3alt %-20s' $$r; $(BUILD)/nes/tests/blargg_runner $(ROMS)/blargg3/$$r.nes --quiet --max-seconds 60 --mmc3-alt || exit 1; done; \
	else echo 'mmc3_test ROMs not found, skipping'; fi
	@if [ -f $(ROMS)/blargg4/apu_test/1-len_ctr.nes ]; then \
	  B=$(ROMS)/blargg4; \
	  for r in apu_reset/4015_cleared apu_reset/4017_timing apu_reset/4017_written apu_reset/irq_flag_cleared apu_reset/len_ctrs_enabled apu_reset/works_immediately apu_test/1-len_ctr apu_test/2-len_table apu_test/3-irq_flag apu_test/4-jitter apu_test/5-len_timing apu_test/6-irq_flag_timing apu_test/7-dmc_basics apu_test/8-dmc_rates cpu_dummy_writes/cpu_dummy_writes_oam cpu_dummy_writes/cpu_dummy_writes_ppumem cpu_exec_space/test_cpu_exec_space_apu cpu_exec_space/test_cpu_exec_space_ppuio cpu_reset/ram_after_reset cpu_reset/registers instr_misc/01-abs_x_wrap instr_misc/02-branch_wrap instr_misc/03-dummy_reads instr_misc/04-dummy_reads_apu oam_stress/oam_stress ppu_read_buffer/test_ppu_read_buffer sprdma_and_dmc_dma/sprdma_and_dmc_dma sprdma_and_dmc_dma/sprdma_and_dmc_dma_512; do printf 'm9 %-40s' $$r; $(BUILD)/nes/tests/blargg_runner $$B/$$r.nes --quiet --max-seconds 60 || exit 1; done; \
	  for r in cpu_dummy_reads/cpu_dummy_reads dmc_dma_during_read4/dma_2007_write dmc_dma_during_read4/dma_4016_read dmc_dma_during_read4/read_write_2007 read_joy3/thorough_test sprite_overflow_tests/1.Basics sprite_overflow_tests/2.Details sprite_overflow_tests/3.Timing sprite_overflow_tests/4.Obscure sprite_overflow_tests/5.Emulator; do printf 'm9 %-40s' $$r; $(BUILD)/nes/tests/screen_runner $$B/$$r.nes --seconds 30 > /dev/null && echo PASS || { echo FAIL; exit 1; }; done; \
	  for r in palette_ram power_up_palette sprite_ram vbl_clear_time vram_access; do printf 'm9 %-40s' ppu2005/$$r; $(BUILD)/nes/tests/screen_runner $$B/blargg_ppu_tests_2005.09.15b/$$r.nes --seconds 30 --expect '$$01' > /dev/null && echo PASS || { echo FAIL; exit 1; }; done; \
	  printf 'm9 %-40s' dma_2007_read; $(BUILD)/nes/tests/screen_runner $$B/dmc_dma_during_read4/dma_2007_read.nes --seconds 30 --expect 159A7A8F --expect 5E3DF9C4 > /dev/null && echo PASS || { echo FAIL; exit 1; }; \
	  printf 'm9 %-40s' double_2007_read; $(BUILD)/nes/tests/screen_runner $$B/dmc_dma_during_read4/double_2007_read.nes --seconds 30 --expect 85CFD627 --expect F018C287 --expect 440EF923 --expect E52F41A5 > /dev/null && echo PASS || { echo FAIL; exit 1; }; \
	else echo 'M9 test ROMs not found, skipping'; fi
	@if ls $(ROMS)/holymapperel/M*.nes > /dev/null 2>&1; then \
	  for r in $(ROMS)/holymapperel/M*.nes; do $(BUILD)/nes/tests/holymapperel_runner $$r --quiet || exit 1; done; \
	else echo 'Holy Mapperel ROMs not found, skipping'; fi
	@echo "== nestest trace comparison"
	@$(RUNNER) $(ROMS)/nestest.nes $(ROMS)/nestest.log

# Type-checks the SDL glue against tools/mock_sdl/SDL.h (a hand-written stand-in, NOT the
# real SDL; see the header). Does not link or run anything.
sdl-syntax-check:
	for f in frontend/sdl/*.cpp; do $(CXX) -std=c++20 -fsyntax-only -Wall -Wextra -Wpedantic -Wshadow -I. -Itools/mock_sdl $$f || exit 1; done
	@echo "SDL glue type-checks against the mock header"

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
.PHONY: all test clean sdl-syntax-check
