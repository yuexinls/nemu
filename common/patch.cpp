// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "common/patch.h"

#include <array>
#include <cstring>

namespace emu {

u32 crc32(const u8* data, size_t size, u32 crc) {
  static const auto table = [] {
    std::array<u32, 256> t{};
    for (u32 i = 0; i < 256; ++i) {
      u32 c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  crc = ~crc;
  for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

bool apply_ips(std::vector<u8>& rom, const std::vector<u8>& patch, std::string& error) {
  if (patch.size() < 8 || std::memcmp(patch.data(), "PATCH", 5) != 0) {
    error = "not an IPS patch";
    return false;
  }
  std::vector<u8> out = rom;
  size_t p = 5;
  auto need = [&](size_t n) { return p + n <= patch.size(); };
  for (;;) {
    if (!need(3)) {
      error = "IPS patch is truncated";
      return false;
    }
    if (std::memcmp(&patch[p], "EOF", 3) == 0) {
      p += 3;
      if (need(3)) {  // optional: the patched file's size
        const size_t size = (size_t{patch[p]} << 16) | (size_t{patch[p + 1]} << 8) | patch[p + 2];
        out.resize(size);
      }
      break;
    }
    const size_t offset = (size_t{patch[p]} << 16) | (size_t{patch[p + 1]} << 8) | patch[p + 2];
    p += 3;
    if (!need(2)) {
      error = "IPS patch is truncated";
      return false;
    }
    size_t len = (size_t{patch[p]} << 8) | patch[p + 1];
    p += 2;
    if (len == 0) {  // run-length record: 2-byte count, 1 byte value
      if (!need(3)) {
        error = "IPS patch is truncated";
        return false;
      }
      len = (size_t{patch[p]} << 8) | patch[p + 1];
      const u8 value = patch[p + 2];
      p += 3;
      if (out.size() < offset + len) out.resize(offset + len);
      std::fill(out.begin() + static_cast<std::ptrdiff_t>(offset),
                out.begin() + static_cast<std::ptrdiff_t>(offset + len), value);
    } else {
      if (!need(len)) {
        error = "IPS patch is truncated";
        return false;
      }
      if (out.size() < offset + len) out.resize(offset + len);
      std::memcpy(&out[offset], &patch[p], len);
      p += len;
    }
  }
  rom.swap(out);
  return true;
}

namespace {

// BPS numbers: 7 bits per byte, high bit ends the number, with the "+1 per
// continuation" trick that makes every encoding unique.
bool bps_number(const std::vector<u8>& d, size_t& p, size_t end, u64& out) {
  u64 data = 0, shift = 1;
  for (;;) {
    if (p >= end || shift > (u64{1} << 56)) return false;
    const u8 x = d[p++];
    data += (x & 0x7F) * shift;
    if (x & 0x80) break;
    shift <<= 7;
    data += shift;
  }
  out = data;
  return true;
}

u32 read_le32(const std::vector<u8>& d, size_t p) {
  return u32{d[p]} | (u32{d[p + 1]} << 8) | (u32{d[p + 2]} << 16) | (u32{d[p + 3]} << 24);
}

}  // namespace

bool apply_bps(std::vector<u8>& rom, const std::vector<u8>& patch, std::string& error) {
  if (patch.size() < 4 + 12 || std::memcmp(patch.data(), "BPS1", 4) != 0) {
    error = "not a BPS patch";
    return false;
  }
  const size_t end = patch.size() - 12;  // the three CRC32s at the end
  if (crc32(patch.data(), patch.size() - 4) != read_le32(patch, patch.size() - 4)) {
    error = "BPS patch is damaged (checksum mismatch)";
    return false;
  }
  if (crc32(rom.data(), rom.size()) != read_le32(patch, patch.size() - 12)) {
    error = "BPS patch is for a different ROM (source checksum mismatch)";
    return false;
  }
  size_t p = 4;
  u64 source_size, target_size, metadata_size;
  if (!bps_number(patch, p, end, source_size) || !bps_number(patch, p, end, target_size) ||
      !bps_number(patch, p, end, metadata_size) || p + metadata_size > end) {
    error = "BPS patch header is damaged";
    return false;
  }
  if (source_size != rom.size() || target_size > (u64{1} << 30)) {
    error = "BPS patch is for a different ROM (size mismatch)";
    return false;
  }
  p += metadata_size;
  std::vector<u8> out(static_cast<size_t>(target_size));
  size_t out_pos = 0;
  s64 source_rel = 0, target_rel = 0;
  while (p < end) {
    u64 cmd;
    if (!bps_number(patch, p, end, cmd)) break;
    const size_t len = static_cast<size_t>((cmd >> 2) + 1);
    if (out_pos + len > out.size()) {
      error = "BPS patch writes past the end of the target";
      return false;
    }
    switch (cmd & 3) {
      case 0:  // SourceRead: same position in the source
        if (out_pos + len > rom.size()) {
          error = "BPS patch reads past the end of the source";
          return false;
        }
        std::memcpy(&out[out_pos], &rom[out_pos], len);
        out_pos += len;
        break;
      case 1:  // TargetRead: literal bytes from the patch
        if (p + len > end) {
          error = "BPS patch is truncated";
          return false;
        }
        std::memcpy(&out[out_pos], &patch[p], len);
        p += len;
        out_pos += len;
        break;
      case 2:
      case 3: {  // SourceCopy / TargetCopy: signed relative offset, then copy
        u64 raw;
        if (!bps_number(patch, p, end, raw)) {
          error = "BPS patch is truncated";
          return false;
        }
        const s64 delta = (raw & 1) ? -static_cast<s64>(raw >> 1) : static_cast<s64>(raw >> 1);
        if ((cmd & 3) == 2) {
          source_rel += delta;
          if (source_rel < 0 || static_cast<u64>(source_rel) + len > rom.size()) {
            error = "BPS patch reads outside the source";
            return false;
          }
          std::memcpy(&out[out_pos], &rom[static_cast<size_t>(source_rel)], len);
          source_rel += static_cast<s64>(len);
          out_pos += len;
        } else {
          target_rel += delta;
          if (target_rel < 0 || static_cast<size_t>(target_rel) >= out_pos) {
            error = "BPS patch reads outside the target";
            return false;
          }
          // Byte by byte: a TargetCopy may overlap what it writes (that is how runs repeat).
          for (size_t i = 0; i < len; ++i) out[out_pos++] = out[static_cast<size_t>(target_rel++)];
        }
        break;
      }
    }
  }
  if (out_pos != out.size()) {
    error = "BPS patch ends early";
    return false;
  }
  if (crc32(out.data(), out.size()) != read_le32(patch, patch.size() - 8)) {
    error = "BPS patch result is wrong (target checksum mismatch)";
    return false;
  }
  rom.swap(out);
  return true;
}

bool apply_patch(std::vector<u8>& rom, const std::vector<u8>& patch, std::string& error) {
  if (patch.size() >= 4 && std::memcmp(patch.data(), "BPS1", 4) == 0) return apply_bps(rom, patch, error);
  if (patch.size() >= 5 && std::memcmp(patch.data(), "PATCH", 5) == 0) return apply_ips(rom, patch, error);
  error = "unknown patch format (Nukora reads IPS and BPS)";
  return false;
}

}  // namespace emu
