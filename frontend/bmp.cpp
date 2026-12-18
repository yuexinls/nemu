// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/bmp.h"
#include "frontend/paths.h"

#include <fstream>
#include <vector>

namespace emu::frontend {

namespace {
void put16(std::vector<u8>& v, u32 x) {
  v.push_back(static_cast<u8>(x));
  v.push_back(static_cast<u8>(x >> 8));
}
void put32(std::vector<u8>& v, u32 x) {
  put16(v, x & 0xFFFF);
  put16(v, x >> 16);
}
}  // namespace

bool write_bmp(const std::string& path, const u32* pixels, int width, int height) {
  if (!pixels || width <= 0 || height <= 0) return false;
  const u32 row_bytes = (static_cast<u32>(width) * 3 + 3) & ~3u;  // rows are padded to 4 bytes
  const u32 image_bytes = row_bytes * static_cast<u32>(height);

  std::vector<u8> out;
  out.reserve(54 + image_bytes);
  out.push_back('B');
  out.push_back('M');
  put32(out, 54 + image_bytes);  // file size
  put32(out, 0);                 // reserved
  put32(out, 54);                // pixel data offset
  put32(out, 40);                // BITMAPINFOHEADER size
  put32(out, static_cast<u32>(width));
  put32(out, static_cast<u32>(height));  // positive: rows are stored bottom-up
  put16(out, 1);                         // planes
  put16(out, 24);                        // bits per pixel
  put32(out, 0);                         // no compression
  put32(out, image_bytes);
  put32(out, 2835);                      // 72 dpi
  put32(out, 2835);
  put32(out, 0);
  put32(out, 0);

  for (int y = height - 1; y >= 0; --y) {
    for (int x = 0; x < width; ++x) {
      const u32 p = pixels[y * width + x];
      out.push_back(static_cast<u8>(p));        // B
      out.push_back(static_cast<u8>(p >> 8));   // G
      out.push_back(static_cast<u8>(p >> 16));  // R
    }
    for (u32 pad = static_cast<u32>(width) * 3; pad < row_bytes; ++pad) out.push_back(0);
  }

  std::ofstream f(utf8_path(path), std::ios::binary);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
  return static_cast<bool>(f);
}

}  // namespace emu::frontend
