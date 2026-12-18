// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Tiny assertion helpers. (The plan names Catch2/doctest; neither can be
// fetched in the offline sandbox, and these ~20 lines are enough for now.
// Swap in a real framework later without touching the test bodies much.)
#include <cstdio>

namespace test {
inline int& failures() {
  static int n = 0;
  return n;
}
}  // namespace test

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      ++test::failures();                                                    \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
    }                                                                        \
  } while (0)

#define CHECK_EQ(a, b)                                                       \
  do {                                                                       \
    const long long va_ = static_cast<long long>(a), vb_ = static_cast<long long>(b); \
    if (va_ != vb_) {                                                        \
      ++test::failures();                                                    \
      std::fprintf(stderr, "%s:%d: CHECK_EQ failed: %s == %s  (%lld vs %lld)\n", __FILE__, \
                   __LINE__, #a, #b, va_, vb_);                              \
    }                                                                        \
  } while (0)

inline int test_exit_code(const char* name) {
  if (test::failures() == 0) {
    std::printf("%s: all checks passed\n", name);
    return 0;
  }
  std::printf("%s: %d check(s) FAILED\n", name, test::failures());
  return 1;
}
