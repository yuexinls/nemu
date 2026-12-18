// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include "frontend/movie.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace emu::frontend {

namespace {

constexpr char kMagic[8] = {'N', 'U', 'K', 'O', 'M', 'O', 'V', 'I'};

void put16(std::vector<u8>& o, u16 v) {
  o.push_back(u8(v));
  o.push_back(u8(v >> 8));
}
void put32(std::vector<u8>& o, u32 v) {
  for (int i = 0; i < 4; ++i) o.push_back(u8(v >> (8 * i)));
}
void put64(std::vector<u8>& o, u64 v) {
  for (int i = 0; i < 8; ++i) o.push_back(u8(v >> (8 * i)));
}

struct Reader {
  const std::vector<u8>& d;
  size_t at = 0;
  bool ok = true;
  bool need(size_t n) {
    if (!ok || at + n > d.size()) ok = false;
    return ok;
  }
  u16 get16() {
    if (!need(2)) return 0;
    const u16 v = u16(d[at] | d[at + 1] << 8);
    at += 2;
    return v;
  }
  u32 get32() {
    if (!need(4)) return 0;
    u32 v = 0;
    for (int i = 0; i < 4; ++i) v |= u32(d[at + size_t(i)]) << (8 * i);
    at += 4;
    return v;
  }
  u64 get64() {
    if (!need(8)) return 0;
    u64 v = 0;
    for (int i = 0; i < 8; ++i) v |= u64(d[at + size_t(i)]) << (8 * i);
    at += 8;
    return v;
  }
};

std::string join(const std::vector<int>& v) {
  std::string s;
  for (size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + std::to_string(v[i]);
  return s;
}

std::vector<int> split_ints(const std::string& s) {
  std::vector<int> v;
  std::stringstream in(s);
  for (std::string part; std::getline(in, part, ',');)
    if (!part.empty()) v.push_back(std::stoi(part));
  return v;
}

}  // namespace

size_t Movie::stride() const {
  size_t n = 1;
  for (int c : input_counts) n += size_t(c);
  return n;
}

std::string Movie::format_time(u64 frames, double frame_rate) {
  if (frame_rate <= 0) return "0:00.000";
  const u64 ms = u64(std::llround(double(frames) * 1000.0 / frame_rate));
  const u64 h = ms / 3'600'000, m = ms / 60'000 % 60, s = ms / 1000 % 60, f = ms % 1000;
  char buf[48];
  if (h) std::snprintf(buf, sizeof buf, "%llu:%02llu:%02llu.%03llu", (unsigned long long)h, (unsigned long long)m,
                       (unsigned long long)s, (unsigned long long)f);
  else std::snprintf(buf, sizeof buf, "%llu:%02llu.%03llu", (unsigned long long)m, (unsigned long long)s,
                     (unsigned long long)f);
  return buf;
}

std::vector<u8> Movie::serialize() const {
  std::vector<u8> o(kMagic, kMagic + 8);
  put16(o, kVersion);
  std::ostringstream h;
  h << "system=" << system_id << "\n";
  h << "game=" << game_name << "\n";
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08X", image_crc);
  h << "image_crc32=" << crc << "\n";
  h << "image_size=" << image_size << "\n";
  h << "clock_time=" << clock_time << "\n";
  for (const auto& [id, v] : core_options) h << "option." << id << "=" << v << "\n";
  h << "devices=" << join(devices) << "\n";
  h << "inputs=" << join(input_counts) << "\n";
  h << "author=" << author << "\n";
  h << "program=" << program << "\n";
  h << "created=" << created << "\n";
  char rate[32];
  std::snprintf(rate, sizeof rate, "%.6f", frame_rate);
  h << "frame_rate=" << rate << "\n";
  const std::string text = h.str();
  put32(o, u32(text.size()));
  o.insert(o.end(), text.begin(), text.end());
  put32(o, u32(checkpoints.size()));
  for (const auto& [f, c] : checkpoints) {
    put64(o, f);
    put32(o, c);
  }
  const size_t s = stride();
  const u64 n = frame_count();
  put64(o, n);
  for (u64 i = 0; i < n;) {  // runs of identical frames
    u64 j = i + 1;
    while (j < n && j - i < 0xFFFFFFFFu &&
           std::memcmp(&frames[size_t(j) * s], &frames[size_t(i) * s], s * sizeof(s16)) == 0)
      ++j;
    put32(o, u32(j - i));
    for (size_t k = 0; k < s; ++k) put16(o, u16(frames[size_t(i) * s + k]));
    i = j;
  }
  return o;
}

bool Movie::parse(const std::vector<u8>& file, std::string& error) {
  *this = Movie{};
  if (file.size() < 10 || std::memcmp(file.data(), kMagic, 8) != 0) {
    error = "not a Nukora input recording";
    return false;
  }
  Reader r{file, 8};
  const u16 version = r.get16();
  if (version != kVersion) {
    error = "made by a newer Nukora (recording version " + std::to_string(version) + ")";
    return false;
  }
  const u32 text_len = r.get32();
  if (!r.need(text_len)) {
    error = "the recording is damaged";
    return false;
  }
  std::istringstream text(std::string(reinterpret_cast<const char*>(&file[r.at]), text_len));
  r.at += text_len;
  try {
    for (std::string line; std::getline(text, line);) {
      const size_t eq = line.find('=');
      if (eq == std::string::npos) continue;
      const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
      if (k == "system") system_id = v;
      else if (k == "game") game_name = v;
      else if (k == "image_crc32") image_crc = u32(std::stoul(v, nullptr, 16));
      else if (k == "image_size") image_size = std::stoull(v);
      else if (k == "clock_time") clock_time = std::stoll(v);
      else if (k.rfind("option.", 0) == 0) core_options.emplace_back(k.substr(7), std::stoi(v));
      else if (k == "devices") devices = split_ints(v);
      else if (k == "inputs") input_counts = split_ints(v);
      else if (k == "author") author = v;
      else if (k == "program") program = v;
      else if (k == "created") created = std::stoull(v);
      else if (k == "frame_rate") frame_rate = std::stod(v);
    }
  } catch (...) {
    error = "the recording's header is damaged";
    return false;
  }
  for (int c : input_counts)
    if (c < 0 || c > 64) {
      error = "the recording's header is damaged";
      return false;
    }
  const u32 nchk = r.get32();
  for (u32 i = 0; i < nchk && r.ok; ++i) {
    const u64 f = r.get64();
    checkpoints.emplace_back(f, r.get32());
  }
  const u64 n = r.get64();
  const size_t s = stride();
  if (!r.ok || n > (u64(1) << 32)) {
    error = "the recording is damaged";
    return false;
  }
  frames.reserve(size_t(n) * s);
  for (u64 have = 0; have < n;) {
    const u32 run = r.get32();
    if (!r.ok || run == 0 || have + run > n || !r.need(s * 2)) {
      error = "the recording is damaged";
      return false;
    }
    std::vector<s16> one(s);
    for (size_t k = 0; k < s; ++k) one[k] = s16(r.get16());
    for (u32 i = 0; i < run; ++i) frames.insert(frames.end(), one.begin(), one.end());
    have += run;
  }
  return true;
}

}  // namespace emu::frontend
