// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <string>
#include <vector>

#include "common/types.h"

namespace emu::frontend {

// PNG without libraries (both programs use it, and the SDL one has no Qt):
// 8-bit RGB, each row filtered the way that compresses it best, deflate with
// LZ77 matching and the fixed Huffman codes. Pixel art compresses well this
// way (a NES screenshot is typically 3-15 KB, against 180 KB as BMP).
// `pixels`: 0x00RRGGBB, row-major, top row first.
std::vector<u8> encode_png(const u32* pixels, int width, int height);
bool write_png(const std::string& path, const u32* pixels, int width, int height);

// The zlib stream alone (exposed for tests).
std::vector<u8> zlib_compress(const std::vector<u8>& data);

}  // namespace emu::frontend
