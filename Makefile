# Minimal GNU make build. CMakeLists.txt is the primary build system; this
# file exists so the project can be built and verified where CMake is absent.
# POSIX ONLY (uses mkdir -p, find, /bin/sh): do not use it on Windows; use CMake.
CXX      ?= g++
CXXFLAGS ?= -std=c++20 -O2 -g -Wall -Wextra -Wpedantic -Wshadow
CPPFLAGS += -I. -MMD -MP
BUILD    := build

CORE_SRC := $(wildcard nes/core/*.cpp nes/core/mappers/*.cpp)
CORE_OBJ := $(CORE_SRC:%.cpp=$(BUILD)/%.o)
TEST_SRC := $(wildcard nes/tests/*_test.cpp common/tests/*_test.cpp)
TEST_BIN := $(patsubst %.cpp,$(BUILD)/%,$(TEST_SRC))
RUNNER   := $(BUILD)/nes/tests/nestest_runner
RUNNERS  := $(RUNNER) $(BUILD)/nes/tests/blargg_runner
ROMS     := nes/tests/roms

all: $(RUNNERS) $(TEST_BIN)

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS) -c $< -o $@

$(BUILD)/libnescore.a: $(CORE_OBJ)
	ar rcs $@ $^

$(BUILD)/nes/tests/%_runner: $(BUILD)/nes/tests/%_runner.o $(BUILD)/libnescore.a
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/%_test: $(BUILD)/%_test.o $(BUILD)/libnescore.a
	$(CXX) $(CXXFLAGS) $^ -o $@

test: all
	@set -e; for t in $(TEST_BIN); do echo "== $$t"; $$t $(ROMS)/nestest.nes; done
	@if [ -f $(ROMS)/blargg/01-basics.nes ]; then for r in 01-basics 02-implied 03-immediate 04-zero_page 05-zp_xy 06-absolute 07-abs_xy 08-ind_x 09-ind_y 10-branches 11-stack 12-jmp_jsr 13-rts 14-rti 15-brk 16-special 1-instr_timing 2-branch_timing 1-cli_latency 2-nmi_and_brk 3-nmi_and_irq 4-irq_and_dma 5-branch_delays_irq; do printf 'blargg %-20s' $$r; $(BUILD)/nes/tests/blargg_runner $(ROMS)/blargg/$$r.nes --quiet --max-seconds 60 || exit 1; done; else echo 'blargg ROMs not found, skipping'; fi
	@echo "== nestest trace comparison"
	@$(RUNNER) $(ROMS)/nestest.nes $(ROMS)/nestest.log

clean:
	rm -rf $(BUILD)

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
.PHONY: all test clean
