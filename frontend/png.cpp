// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/png.h"

#include <array>
#include <cstdlib>
#include <fstream>

#include "common/patch.h"  // crc32
#include "frontend/paths.h"

namespace emu::frontend {

namespace {

class BitWriter {
 public:
  explicit BitWriter(std::vector<u8>& out) : out_(out) {}
  void bits(u32 value, int count) {  // LSB first, as deflate packs everything but Huffman codes
    acc_ |= static_cast<u64>(value) << n_;
    n_ += count;
    while (n_ >= 8) {
      out_.push_back(static_cast<u8>(acc_));
      acc_ >>= 8;
      n_ -= 8;
    }
  }
  void code(u32 code, int length) {  // Huffman codes go MSB first
    u32 r = 0;
    for (int i = 0; i < length; ++i) r |= ((code >> i) & 1u) << (length - 1 - i);
    bits(r, length);
  }
  void flush() {
    if (n_ > 0) out_.push_back(static_cast<u8>(acc_));
    acc_ = 0;
    n_ = 0;
  }

 private:
  std::vector<u8>& out_;
  u64 acc_ = 0;
  int n_ = 0;
};

// The fixed literal/length code (RFC 1951 3.2.6).
void literal(BitWriter& w, int sym) {
  if (sym <= 143) w.code(0x30 + static_cast<u32>(sym), 8);
  else if (sym <= 255) w.code(0x190 + static_cast<u32>(sym - 144), 9);
  else if (sym <= 279) w.code(static_cast<u32>(sym - 256), 7);
  else w.code(0xC0 + static_cast<u32>(sym - 280), 8);
}

constexpr std::array<int, 29> kLenBase = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                          31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<int, 29> kLenExtra = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                           2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<int, 30> kDistBase = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                           193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<int, 30> kDistExtra = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                            6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

void match(BitWriter& w, int length, int distance) {
  int li = 28;
  while (kLenBase[static_cast<size_t>(li)] > length) --li;
  literal(w, 257 + li);
  w.bits(static_cast<u32>(length - kLenBase[static_cast<size_t>(li)]), kLenExtra[static_cast<size_t>(li)]);
  int di = 29;
  while (kDistBase[static_cast<size_t>(di)] > distance) --di;
  w.code(static_cast<u32>(di), 5);
  w.bits(static_cast<u32>(distance - kDistBase[static_cast<size_t>(di)]), kDistExtra[static_cast<size_t>(di)]);
}

void put32(std::vector<u8>& out, u32 v) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<u8>(v >> s));
}

void chunk(std::vector<u8>& png, const char type[4], const std::vector<u8>& data) {
  put32(png, static_cast<u32>(data.size()));
  const size_t start = png.size();
  png.insert(png.end(), type, type + 4);
  png.insert(png.end(), data.begin(), data.end());
  put32(png, crc32(png.data() + start, png.size() - start));
}

int paeth(int a, int b, int c) {
  const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
  return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

}  // namespace

std::vector<u8> zlib_compress(const std::vector<u8>& data) {
  std::vector<u8> out = {0x78, 0x01};  // deflate, 32 KB window; (0x7801 % 31 == 0)
  BitWriter w(out);
  w.bits(1, 1);  // the last block
  w.bits(1, 2);  // fixed Huffman codes
  constexpr int kWindow = 32768, kMaxChain = 48, kHashBits = 15;
  std::vector<int> head(1 << kHashBits, -1), prev(data.size(), -1);
  auto hash = [&](size_t i) {
    return ((static_cast<u32>(data[i]) << 10) ^ (static_cast<u32>(data[i + 1]) << 5) ^ data[i + 2]) &
           ((1u << kHashBits) - 1);
  };
  auto insert = [&](size_t i) {
    if (i + 2 >= data.size()) return;
    const u32 h = hash(i);
    prev[i] = head[h];
    head[h] = static_cast<int>(i);
  };
  size_t i = 0;
  while (i < data.size()) {
    int best_len = 0, best_dist = 0;
    if (i + 2 < data.size()) {
      int cand = head[hash(i)];
      for (int chain = 0; cand >= 0 && chain < kMaxChain; ++chain, cand = prev[static_cast<size_t>(cand)]) {
        const int dist = static_cast<int>(i) - cand;
        if (dist > kWindow) break;
        const size_t max = std::min<size_t>(258, data.size() - i);
        size_t len = 0;
        while (len < max && data[static_cast<size_t>(cand) + len] == data[i + len]) ++len;
        if (static_cast<int>(len) > best_len) {
          best_len = static_cast<int>(len);
          best_dist = dist;
          if (len == max) break;
        }
      }
    }
    if (best_len >= 3) {
      match(w, best_len, best_dist);
      for (int k = 0; k < best_len; ++k) insert(i + static_cast<size_t>(k));
      i += static_cast<size_t>(best_len);
    } else {
      literal(w, data[i]);
      insert(i);
      ++i;
    }
  }
  literal(w, 256);  // end of block
  w.flush();
  u32 a = 1, b = 0;  // Adler-32
  for (u8 c : data) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  put32(out, (b << 16) | a);
  return out;
}

std::vector<u8> encode_png(const u32* pixels, int width, int height) {
  if (!pixels || width <= 0 || height <= 0) return {};
  const size_t stride = static_cast<size_t>(width) * 3;
  std::vector<u8> raw, cur(stride), up(stride, 0), cand(stride);
  raw.reserve((stride + 1) * static_cast<size_t>(height));
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const u32 p = pixels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
      cur[static_cast<size_t>(x) * 3] = static_cast<u8>(p >> 16);
      cur[static_cast<size_t>(x) * 3 + 1] = static_cast<u8>(p >> 8);
      cur[static_cast<size_t>(x) * 3 + 2] = static_cast<u8>(p);
    }
    // Each filter, keeping the one with the smallest sum of |byte| (the usual heuristic).
    int best_filter = 0;
    long best_score = -1;
    std::vector<u8> best;
    for (int f = 0; f <= 4; ++f) {
      long score = 0;
      for (size_t i = 0; i < stride; ++i) {
        const int a = i >= 3 ? cur[i - 3] : 0, b = up[i], c = i >= 3 ? up[i - 3] : 0;
        const int pred = f == 0 ? 0 : f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : paeth(a, b, c);
        cand[i] = static_cast<u8>(cur[i] - pred);
        score += cand[i] < 128 ? cand[i] : 256 - cand[i];
      }
      if (best_score < 0 || score < best_score) {
        best_score = score;
        best_filter = f;
        best = cand;
      }
    }
    raw.push_back(static_cast<u8>(best_filter));
    raw.insert(raw.end(), best.begin(), best.end());
    up = cur;
  }
  std::vector<u8> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<u8> ihdr;
  put32(ihdr, static_cast<u32>(width));
  put32(ihdr, static_cast<u32>(height));
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});  // 8-bit, RGB, deflate, adaptive filters, no interlace
  chunk(png, "IHDR", ihdr);
  chunk(png, "IDAT", zlib_compress(raw));
  chunk(png, "IEND", {});
  return png;
}

bool write_png(const std::string& path, const u32* pixels, int width, int height) {
  const std::vector<u8> png = encode_png(pixels, width, height);
  if (png.empty()) return false;
  std::ofstream f(utf8_path(path), std::ios::binary);
  f.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  return static_cast<bool>(f);
}

}  // namespace emu::frontend
