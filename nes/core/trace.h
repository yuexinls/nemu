// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <string>

#include "nes/core/bus.h"
#include "nes/core/cpu.h"

namespace emu::nes {

// One line of CPU trace in Nintendulator's log format, describing the
// instruction the CPU is *about to* execute:
//
//   C000  4C F5 C5  JMP $C5F5                       A:00 X:00 Y:00 P:24 SP:FD PPU:  0, 21 CYC:7
//
// Reads memory only through Bus::peek(), so tracing never disturbs the machine.
std::string format_trace_line(const Cpu& cpu, const Bus& bus);

}  // namespace emu::nes
