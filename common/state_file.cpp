// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/state_file.h"

#include <algorithm>
#include <cstring>

namespace emu {

namespace {

constexpr char kMagic[8] = {'N', 'U', 'K', 'O', 'S', 'T', 'A', 'T'};
constexpr char kLegacyMagic[8] = {'N', 'E', 'M', 'U', 'S', 'T', 'A', 'T'};  // (states saved under the working title, Nemu)
constexpr u32 kFormat = 1;

void put(std::vector<u8>& out, u64 v, int bytes) {
  for (int i = 0; i < bytes; ++i) out.push_back(static_cast<u8>(v >> (8 * i)));
}

struct Reader {
  const std::vector<u8>& d;
  size_t pos = 0;
  bool ok = true;
  u64 get(int bytes) {
    if (pos + static_cast<size_t>(bytes) > d.size()) {
      ok = false;
      return 0;
    }
    u64 v = 0;
    for (int i = 0; i < bytes; ++i) v |= u64{d[pos + static_cast<size_t>(i)]} << (8 * i);
    pos += static_cast<size_t>(bytes);
    return v;
  }
};

}  // namespace

std::vector<u8> write_state_file(const std::string& system_id, u64 unix_time, const VideoFrame& frame,
                                 const std::vector<u8>& payload) {
  std::vector<u8> out(kMagic, kMagic + 8);
  put(out, kFormat, 4);
  const size_t id_len = std::min<size_t>(system_id.size(), 255);
  put(out, id_len, 1);
  out.insert(out.end(), system_id.begin(), system_id.begin() + static_cast<std::ptrdiff_t>(id_len));
  put(out, unix_time, 8);

  int tw = 0, th = 0;
  if (frame.pixels && frame.width > 0 && frame.height > 0) {
    const int dw = frame.display_width > 0 ? frame.display_width : frame.width;
    const int dh = frame.display_height > 0 ? frame.display_height : frame.height;
    const double s = std::min(1.0, std::min(double(kThumbMax) / dw, double(kThumbMax) / dh));
    tw = std::max(1, int(dw * s));
    th = std::max(1, int(dh * s));
  }
  put(out, static_cast<u64>(tw), 2);
  put(out, static_cast<u64>(th), 2);
  const int pitch = frame.pitch > 0 ? frame.pitch : frame.width;
  for (int y = 0; y < th; ++y) {
    const int sy = std::min(frame.height - 1, y * frame.height / th);
    for (int x = 0; x < tw; ++x) {
      const int sx = std::min(frame.width - 1, x * frame.width / tw);
      const u32 p = frame.pixels[static_cast<size_t>(sy) * static_cast<size_t>(pitch) + static_cast<size_t>(sx)];
      out.push_back(static_cast<u8>(p >> 16));
      out.push_back(static_cast<u8>(p >> 8));
      out.push_back(static_cast<u8>(p));
    }
  }
  put(out, payload.size(), 4);
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

bool read_state_file(const std::vector<u8>& file, StateHeader& header, std::vector<u8>& payload,
                     std::string& error) {
  if (file.size() < 8 || (std::memcmp(file.data(), kMagic, 8) != 0 && std::memcmp(file.data(), kLegacyMagic, 8) != 0)) {
    error = "not a Nukora save state";
    return false;
  }
  Reader r{file};
  r.pos = 8;
  const u64 format = r.get(4);
  if (r.ok && format != kFormat) {
    error = "save state from a newer Nukora (file format " + std::to_string(format) + ")";
    return false;
  }
  const size_t id_len = static_cast<size_t>(r.get(1));
  if (!r.ok || r.pos + id_len > file.size()) {
    error = "damaged save state";
    return false;
  }
  header.system_id.assign(file.begin() + static_cast<std::ptrdiff_t>(r.pos),
                          file.begin() + static_cast<std::ptrdiff_t>(r.pos + id_len));
  r.pos += id_len;
  header.unix_time = r.get(8);
  header.thumb_w = static_cast<int>(r.get(2));
  header.thumb_h = static_cast<int>(r.get(2));
  const size_t thumb_bytes = static_cast<size_t>(header.thumb_w) * static_cast<size_t>(header.thumb_h) * 3;
  if (!r.ok || r.pos + thumb_bytes > file.size()) {
    error = "damaged save state";
    return false;
  }
  header.thumb_rgb.assign(file.begin() + static_cast<std::ptrdiff_t>(r.pos),
                          file.begin() + static_cast<std::ptrdiff_t>(r.pos + thumb_bytes));
  r.pos += thumb_bytes;
  const size_t len = static_cast<size_t>(r.get(4));
  if (!r.ok || r.pos + len != file.size()) {
    error = "damaged save state";
    return false;
  }
  payload.assign(file.begin() + static_cast<std::ptrdiff_t>(r.pos), file.end());
  return true;
}

}  // namespace emu
