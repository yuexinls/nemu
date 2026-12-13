#pragma once
#include <string>

#include "common/types.h"

namespace emu::frontend {

// Writes a 24-bit uncompressed BMP (opens in any viewer, needs no libraries).
// `pixels` are 0x00RRGGBB, row-major, top row first.
bool write_bmp(const std::string& path, const u32* pixels, int width, int height);

}  // namespace emu::frontend
