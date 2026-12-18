// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

// IPS and BPS soft-patching, and the CRC32 they rely on.
#include <string>
#include <vector>

#include "common/patch.h"
#include "common/tests/test_util.h"

using namespace emu;

namespace {

std::vector<u8> bytes(const std::string& s) { return std::vector<u8>(s.begin(), s.end()); }

// --- a small BPS writer, so the tests can make real patches ---
void bps_num(std::vector<u8>& out, u64 v) {
  for (;;) {
    const u8 x = v & 0x7F;
    v >>= 7;
    if (v == 0) {
      out.push_back(static_cast<u8>(0x80 | x));
      return;
    }
    out.push_back(x);
    --v;
  }
}
void le32(std::vector<u8>& out, u32 v) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<u8>(v >> (8 * i)));
}
struct Bps {
  std::vector<u8> body;
  void source_read(size_t len) { bps_num(body, ((len - 1) << 2) | 0); }
  void target_read(const std::vector<u8>& data) {
    bps_num(body, ((data.size() - 1) << 2) | 1);
    body.insert(body.end(), data.begin(), data.end());
  }
  void copy(int kind, size_t len, s64 delta) {  // kind 2 = source copy, 3 = target copy
    bps_num(body, ((len - 1) << 2) | static_cast<u64>(kind));
    bps_num(body, (static_cast<u64>(delta < 0 ? -delta : delta) << 1) | (delta < 0 ? 1 : 0));
  }
  std::vector<u8> finish(const std::vector<u8>& source, const std::vector<u8>& target, const std::string& meta = "") {
    std::vector<u8> p = bytes("BPS1");
    bps_num(p, source.size());
    bps_num(p, target.size());
    bps_num(p, meta.size());
    p.insert(p.end(), meta.begin(), meta.end());
    p.insert(p.end(), body.begin(), body.end());
    le32(p, crc32(source.data(), source.size()));
    le32(p, crc32(target.data(), target.size()));
    le32(p, crc32(p.data(), p.size()));
    return p;
  }
};

}  // namespace

int main(int, char**) {
  // --- CRC32: the standard check value, and chaining ---
  {
    const auto d = bytes("123456789");
    CHECK_EQ(crc32(d.data(), d.size()), 0xCBF43926u);
    CHECK_EQ(crc32(d.data() + 4, 5, crc32(d.data(), 4)), 0xCBF43926u);
    CHECK_EQ(crc32(nullptr, 0), 0u);
  }

  // --- IPS ---
  {
    std::vector<u8> rom = bytes("ABCDEFGHIJ");
    std::string err;
    // record: offset 2, "xy"; RLE record: offset 6, 3 x 'z'; EOF
    std::vector<u8> ips = bytes("PATCH");
    ips.insert(ips.end(), {0, 0, 2, 0, 2, 'x', 'y'});
    ips.insert(ips.end(), {0, 0, 6, 0, 0, 0, 3, 'z'});
    ips.insert(ips.end(), {'E', 'O', 'F'});
    CHECK(apply_ips(rom, ips, err));
    CHECK(rom == bytes("ABxyEFzzzJ"));
  }
  {
    std::vector<u8> rom = bytes("ABCD");
    std::string err;
    std::vector<u8> ips = bytes("PATCH");
    ips.insert(ips.end(), {0, 0, 6, 0, 1, '!'});  // past the end: the file grows (gap of zeros)
    ips.insert(ips.end(), {'E', 'O', 'F'});
    CHECK(apply_ips(rom, ips, err));
    CHECK_EQ(rom.size(), 7u);
    CHECK_EQ(rom[4], 0);
    CHECK_EQ(rom[6], '!');
    std::vector<u8> trunc = bytes("PATCH");
    trunc.insert(trunc.end(), {'E', 'O', 'F', 0, 0, 2});  // EOF + truncation size
    CHECK(apply_ips(rom, trunc, err));
    CHECK(rom == bytes("AB"));
  }
  {
    std::vector<u8> rom = bytes("ABCD");
    std::string err;
    std::vector<u8> bad = bytes("PATCH");
    bad.insert(bad.end(), {0, 0, 1, 0, 5, 'x'});  // promises 5 bytes, has 1
    CHECK(!apply_ips(rom, bad, err));
    CHECK(rom == bytes("ABCD"));  // untouched on failure
    CHECK(!err.empty());
    CHECK(!apply_ips(rom, bytes("PATCX"), err));
  }

  // --- BPS: every command kind, checksums ---
  {
    const std::vector<u8> source = bytes("Hello, world! Hello!");
    std::vector<u8> target = bytes("Hello, Nukora! ");
    // "Hello, " from the source, "Nukora! " literally, then "Hello!" copied from
    // source offset 14, then "lo!lo!" by a target copy overlapping itself.
    Bps b;
    b.source_read(7);
    b.target_read(bytes("Nukora! "));
    b.copy(2, 6, 14);                            // source copy: rel 0 -> 14
    target.insert(target.end(), source.begin() + 14, source.end());
    b.copy(3, 6, static_cast<s64>(target.size()) - 3);  // target copy from 3 back, 6 bytes (overlapping)
    for (int i = 0; i < 6; ++i) target.push_back(target[target.size() - 3]);
    const auto patch = b.finish(source, target, "made by the test");
    std::vector<u8> rom = source;
    std::string err;
    CHECK(apply_bps(rom, patch, err));
    CHECK(rom == target);
    if (rom != target) std::fprintf(stderr, "  bps: %s\n", err.c_str());

    std::vector<u8> other = bytes("Hello, world! Hellp!");  // a different ROM: refused, unchanged
    CHECK(!apply_bps(other, patch, err));
    CHECK(other == bytes("Hello, world! Hellp!"));
    CHECK(err.find("different ROM") != std::string::npos);  // caught by the source checksum, up front
    auto damaged = patch;
    damaged[8] ^= 1;  // flips a body byte: the patch's own checksum catches it
    rom = source;
    CHECK(!apply_bps(rom, damaged, err));
    CHECK(rom == source);
    CHECK(apply_patch(rom, patch, err));  // dispatch by signature
    CHECK(rom == target);
    CHECK(!apply_patch(rom, bytes("UPS1xxxxxxxxxxxxxxxx"), err));
  }
  {
    // A ROM big enough that sizes need multi-byte BPS numbers; a SourceRead in
    // the middle of the file; a SourceCopy that moves backwards (negative offset).
    std::vector<u8> source(1000);
    for (size_t i = 0; i < source.size(); ++i) source[i] = static_cast<u8>(i * 7 + 3);
    std::vector<u8> target = source;
    for (size_t i = 300; i < 310; ++i) target[i] = 0xAA;           // changed bytes
    for (size_t i = 0; i < 50; ++i) target[600 + i] = source[100 + i];  // a block copied from earlier
    Bps b;
    b.source_read(300);                                    // 0..299 as they are
    b.target_read(std::vector<u8>(10, 0xAA));              // 300..309
    b.source_read(290);                                    // 310..599: a SourceRead at a non-zero position
    b.copy(2, 50, 100);                                    // source copy: rel 0 -> 100
    b.copy(2, 350, 650 - 150);                             // forward again: rel 150 -> 650
    std::vector<u8> t2 = target;
    // and the backwards one: 10 bytes from source 640 (rel 1000 -> 640: delta -360), as the last bytes
    t2.resize(1010);
    for (size_t i = 0; i < 10; ++i) t2[1000 + i] = source[640 + i];
    b.copy(2, 10, -360);
    const auto patch = b.finish(source, t2);
    std::vector<u8> rom = source;
    std::string err;
    CHECK(apply_bps(rom, patch, err));
    CHECK(rom == t2);
    if (rom != t2) std::fprintf(stderr, "  bps (large): %s\n", err.c_str());
  }
  return test_exit_code("patch_test");
}
