// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#include <array>

#include "common/archive.h"
#include "common/tests/test_util.h"

using namespace emu;

namespace {
struct Pod {
  u16 a = 0;
  u8 b = 0;
  bool c = false;
};
}  // namespace

int main(int, char**) {
  std::vector<u8> buf;
  {
    Archive out(buf, Archive::Mode::Save);
    u32 x = 0xDEADBEEF;
    u64 y = 0x0123456789ABCDEFull;
    std::array<u8, 4> arr{1, 2, 3, 4};
    std::vector<u8> vec{9, 8, 7};
    Pod pod{0x1234, 0x56, true};
    out.io(x);
    out.io(y);
    out.io(arr);
    out.io(vec);
    out.io(pod);
  }
  {
    Archive in(buf, Archive::Mode::Load);
    u32 x = 0;
    u64 y = 0;
    std::array<u8, 4> arr{};
    std::vector<u8> vec;
    Pod pod;
    in.io(x);
    in.io(y);
    in.io(arr);
    in.io(vec);
    in.io(pod);
    CHECK(in.ok());
    CHECK_EQ(in.remaining(), 0);
    CHECK_EQ(x, 0xDEADBEEF);
    CHECK_EQ(y, 0x0123456789ABCDEFll);
    CHECK_EQ(arr[3], 4);
    CHECK_EQ(vec.size(), 3);
    CHECK_EQ(vec[0], 9);
    CHECK_EQ(pod.a, 0x1234);
    CHECK(pod.c);
  }
  {  // Truncated input must be detected, not read past the end.
    std::vector<u8> cut(buf.begin(), buf.begin() + 6);
    Archive in(cut, Archive::Mode::Load);
    u32 x = 0;
    u64 y = 0;
    in.io(x);
    in.io(y);
    CHECK(!in.ok());
  }
  {  // A corrupt length prefix must not allocate gigabytes.
    std::vector<u8> evil{0xFF, 0xFF, 0xFF, 0xFF, 1, 2};
    Archive in(evil, Archive::Mode::Load);
    std::vector<u8> v;
    in.io(v);
    CHECK(!in.ok());
    CHECK(v.empty());
  }
  return test_exit_code("archive_test");
}
