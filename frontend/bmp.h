// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <string>

#include "common/types.h"

namespace emu::frontend {

// Writes a 24-bit uncompressed BMP (opens in any viewer, needs no libraries).
// `pixels` are 0x00RRGGBB, row-major, top row first.
bool write_bmp(const std::string& path, const u32* pixels, int width, int height);

}  // namespace emu::frontend
