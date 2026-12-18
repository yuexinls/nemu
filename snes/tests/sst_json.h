// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Just enough JSON for SingleStepTests' files (numbers, null, strings,
// arrays, objects; no escapes in strings), fast enough for gigabytes.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace sst {

class Json {
 public:
  explicit Json(const std::string& text) : p_(text.c_str()), end_(text.c_str() + text.size()) {}
  void ws() {
    while (p_ < end_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t')) ++p_;
  }
  bool peek(char c) {
    ws();
    return p_ < end_ && *p_ == c;
  }
  bool accept(char c) {
    if (!peek(c)) return false;
    ++p_;
    return true;
  }
  void expect(char c) {
    if (!accept(c)) fail(c);
  }
  std::string string() {
    expect('"');
    const char* start = p_;
    while (p_ < end_ && *p_ != '"') ++p_;
    std::string s(start, p_);
    ++p_;
    return s;
  }
  // An integer, or null (-1).
  long long number() {
    ws();
    if (std::strncmp(p_, "null", 4) == 0) {
      p_ += 4;
      return -1;
    }
    char* after = nullptr;
    const long long v = std::strtoll(p_, &after, 10);
    if (after == p_) fail('0');
    p_ = after;
    return v;
  }
  void skip_value() {
    ws();
    if (*p_ == '"') {
      string();
    } else if (accept('[')) {
      if (!accept(']')) {
        do skip_value();
        while (accept(','));
        expect(']');
      }
    } else if (accept('{')) {
      if (!accept('}')) {
        do {
          string();
          expect(':');
          skip_value();
        } while (accept(','));
        expect('}');
      }
    } else {
      number();
    }
  }
  bool done() {
    ws();
    return p_ >= end_;
  }
  [[noreturn]] void fail(char wanted) {
    std::fprintf(stderr, "JSON: expected '%c' near: %.40s\n", wanted, p_);
    std::exit(2);
  }

 private:
  const char* p_;
  const char* end_;
};

}  // namespace sst
