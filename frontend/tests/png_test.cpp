// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// The PNG writer, decoded by an independent inflate written here from RFC 1951
// (stored, fixed and dynamic blocks) and PNG's unfiltering: every pixel back.
#include <cstring>
#include <vector>

#include "common/patch.h"
#include "common/tests/test_util.h"
#include "frontend/png.h"

using namespace emu;
using emu::frontend::encode_png;
using emu::frontend::zlib_compress;

namespace {

struct Bits {
  const std::vector<u8>& d;
  size_t pos = 0;
  int bit = 0;
  u32 get(int n) {
    u32 v = 0;
    for (int i = 0; i < n; ++i) {
      v |= static_cast<u32>((d.at(pos) >> bit) & 1) << i;
      if (++bit == 8) bit = 0, ++pos;
    }
    return v;
  }
};

struct Huff {  // canonical code from lengths, decoded bit by bit
  std::vector<int> lens;
  int decode(Bits& b) const {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
      code |= static_cast<int>(b.get(1));
      int count = 0;
      for (int l : lens) count += l == len;
      if (code - count < first) {
        int k = code - first;
        for (size_t s = 0; s < lens.size(); ++s)
          if (lens[s] == len && k-- == 0) return static_cast<int>(s);
      }
      index += count;
      first += count;
      first <<= 1;
      code <<= 1;
    }
    return -1;
  }
};

bool inflate(const std::vector<u8>& z, std::vector<u8>& out) {
  if (z.size() < 6 || (z[0] & 15) != 8 || ((z[0] << 8) | z[1]) % 31 != 0) return false;
  Bits b{z, 2};
  static const int lb[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
  static const int le[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
  static const int db[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
  static const int de[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
  for (bool last = false; !last;) {
    last = b.get(1);
    const u32 type = b.get(2);
    if (type == 0) {
      if (b.bit) b.bit = 0, ++b.pos;
      const u32 len = z.at(b.pos) | (z.at(b.pos + 1) << 8);
      b.pos += 4;
      out.insert(out.end(), z.begin() + static_cast<long>(b.pos), z.begin() + static_cast<long>(b.pos + len));
      b.pos += len;
      continue;
    }
    Huff lit, dist;
    if (type == 1) {
      lit.lens.assign(288, 8);
      for (int i = 144; i < 256; ++i) lit.lens[static_cast<size_t>(i)] = 9;
      for (int i = 256; i < 280; ++i) lit.lens[static_cast<size_t>(i)] = 7;
      dist.lens.assign(30, 5);
    } else if (type == 2) {
      const int hlit = static_cast<int>(b.get(5)) + 257, hdist = static_cast<int>(b.get(5)) + 1, hclen = static_cast<int>(b.get(4)) + 4;
      static const int order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
      Huff cl;
      cl.lens.assign(19, 0);
      for (int i = 0; i < hclen; ++i) cl.lens[static_cast<size_t>(order[i])] = static_cast<int>(b.get(3));
      std::vector<int> all;
      while (static_cast<int>(all.size()) < hlit + hdist) {
        const int sym = cl.decode(b);
        if (sym < 16) all.push_back(sym);
        else if (sym == 16) { const int r = 3 + static_cast<int>(b.get(2)); const int v = all.back(); all.insert(all.end(), r, v); }
        else if (sym == 17) all.insert(all.end(), 3 + b.get(3), 0);
        else all.insert(all.end(), 11 + b.get(7), 0);
      }
      lit.lens.assign(all.begin(), all.begin() + hlit);
      dist.lens.assign(all.begin() + hlit, all.end());
    } else {
      return false;
    }
    for (;;) {
      const int sym = lit.decode(b);
      if (sym < 0) return false;
      if (sym < 256) { out.push_back(static_cast<u8>(sym)); continue; }
      if (sym == 256) break;
      const int len = lb[sym - 257] + static_cast<int>(b.get(le[sym - 257]));
      const int dsym = dist.decode(b);
      const int d = db[dsym] + static_cast<int>(b.get(de[dsym]));
      if (d > static_cast<int>(out.size())) return false;
      for (int i = 0; i < len; ++i) out.push_back(out[out.size() - static_cast<size_t>(d)]);
    }
  }
  if (b.bit) ++b.pos;
  u32 a = 1, s2 = 0;
  for (u8 c : out) a = (a + c) % 65521, s2 = (s2 + a) % 65521;
  const u32 want = (u32(z.at(b.pos)) << 24) | (u32(z.at(b.pos + 1)) << 16) | (u32(z.at(b.pos + 2)) << 8) | z.at(b.pos + 3);
  return want == ((s2 << 16) | a);
}

u32 be32(const std::vector<u8>& d, size_t at) {
  return (u32(d[at]) << 24) | (u32(d[at + 1]) << 16) | (u32(d[at + 2]) << 8) | d[at + 3];
}

// Decodes our PNG (one IDAT, RGB8) back into 0x00RRGGBB pixels.
bool decode_png(const std::vector<u8>& png, std::vector<u32>& px, int& w, int& h) {
  static const u8 sig[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  if (png.size() < 8 || std::memcmp(png.data(), sig, 8) != 0) return false;
  std::vector<u8> idat;
  for (size_t at = 8; at + 12 <= png.size();) {
    const u32 len = be32(png, at);
    const std::string type(png.begin() + static_cast<long>(at + 4), png.begin() + static_cast<long>(at + 8));
    if (crc32(png.data() + at + 4, len + 4) != be32(png, at + 8 + len)) return false;
    if (type == "IHDR") {
      w = static_cast<int>(be32(png, at + 8));
      h = static_cast<int>(be32(png, at + 12));
      if (png[at + 16] != 8 || png[at + 17] != 2) return false;
    }
    if (type == "IDAT") idat.insert(idat.end(), png.begin() + static_cast<long>(at + 8), png.begin() + static_cast<long>(at + 8 + len));
    at += 12 + len;
  }
  std::vector<u8> raw;
  if (!inflate(idat, raw)) return false;
  const size_t stride = static_cast<size_t>(w) * 3;
  if (raw.size() != (stride + 1) * static_cast<size_t>(h)) return false;
  std::vector<u8> prev(stride, 0), cur(stride);
  px.clear();
  for (int y = 0; y < h; ++y) {
    const u8* row = &raw[static_cast<size_t>(y) * (stride + 1)];
    for (size_t i = 0; i < stride; ++i) {
      const int a = i >= 3 ? cur[i - 3] : 0, b = prev[i], c = i >= 3 ? prev[i - 3] : 0;
      int pred = 0;
      switch (row[0]) {
        case 0: pred = 0; break;
        case 1: pred = a; break;
        case 2: pred = b; break;
        case 3: pred = (a + b) / 2; break;
        case 4: { const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c); pred = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; break; }
        default: return false;
      }
      cur[i] = static_cast<u8>(row[1 + i] + pred);
    }
    for (int x = 0; x < w; ++x)
      px.push_back((u32(cur[static_cast<size_t>(x) * 3]) << 16) | (u32(cur[static_cast<size_t>(x) * 3 + 1]) << 8) | cur[static_cast<size_t>(x) * 3 + 2]);
    prev = cur;
  }
  return true;
}

}  // namespace

int main() {
  // zlib: empty, short, long runs (matches up to 258, distances up to 32 KB), noise.
  for (size_t size : {size_t(0), size_t(1), size_t(5), size_t(300), size_t(70000)}) {
    std::vector<u8> d(size);
    unsigned s = 7;
    for (size_t i = 0; i < size; ++i) {
      s = s * 1103515245 + 12345;
      d[i] = i % 1000 < 400 ? static_cast<u8>(s >> 16) : static_cast<u8>(i % 3);
    }
    std::vector<u8> back;
    CHECK(inflate(zlib_compress(d), back) && back == d);
  }
  {
    std::vector<u8> same(100000, 0xAB);  // a long run compresses to almost nothing
    std::vector<u8> back;
    const auto z = zlib_compress(same);
    CHECK(z.size() < 1200);
    CHECK(inflate(z, back) && back == same);
  }
  // PNG: a picture with flat areas, gradients and noise, several sizes (incl. 1x1 and odd widths).
  for (auto [w, h] : {std::pair{256, 240}, {1, 1}, {7, 3}, {320, 200}}) {
    std::vector<u32> px(static_cast<size_t>(w) * static_cast<size_t>(h));
    unsigned s = 1;
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        s = s * 1103515245 + 12345;
        px[static_cast<size_t>(y * w + x)] = y < h / 3 ? (u32(x & 255) << 16 | u32(y & 255) << 8 | u32((x ^ y) & 255))
                                          : y < 2 * h / 3 ? 0x2038EC : ((s >> 16) & 1 ? 0xFFFFFF : 0);
      }
    const auto png = encode_png(px.data(), w, h);
    std::vector<u32> back;
    int bw = 0, bh = 0;
    CHECK(decode_png(png, back, bw, bh));
    CHECK(bw == w && bh == h && back == px);
    if (w == 256) CHECK(png.size() < 16000);  // vs 184 KB as BMP
  }
  CHECK(encode_png(nullptr, 1, 1).empty());
  std::vector<u32> one(1, 0);
  CHECK(encode_png(one.data(), 0, 1).empty());
  return test_exit_code("png_test");
}
