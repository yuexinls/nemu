// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// One-function-per-component serialization.
//
// Each component implements `void serialize(Archive&)` and calls ar.io() on
// every field. The same code path saves and loads, so the two can never drift
// apart. Data is stored in host byte order: save states are not portable
// across architectures (fine for this project; revisit if that changes).
#include <cstring>
#include <type_traits>
#include <vector>

#include "common/types.h"

namespace emu {

class Archive {
 public:
  enum class Mode { Save, Load };

  Archive(std::vector<u8>& buffer, Mode mode) : buf_(buffer), mode_(mode) {}

  bool saving() const { return mode_ == Mode::Save; }
  bool loading() const { return mode_ == Mode::Load; }
  // False once a load ran out of data or hit an invalid size.
  bool ok() const { return ok_; }
  size_t remaining() const { return buf_.size() - pos_; }

  void bytes(void* data, size_t n) {
    if (n == 0) return;  // (an empty vector's data() may be null: memcpy must not see it)
    if (saving()) {
      const u8* p = static_cast<const u8*>(data);
      buf_.insert(buf_.end(), p, p + n);
      return;
    }
    if (!ok_ || n > remaining()) {
      ok_ = false;
      std::memset(data, 0, n);
      return;
    }
    std::memcpy(data, buf_.data() + pos_, n);
    pos_ += n;
  }

  // Integers, bools, enums, std::array of those, plain structs...
  // A struct (or array of them) saved as its bytes must have no padding:
  // padding holds whatever memory held before, which would make two states
  // of the same machine differ (input recordings compare states by checksum).
  // Fill the gaps with explicit zeroed fields (see the structs' "pad" fields;
  // clang's -fdump-record-layouts shows where they are). determinism_test
  // catches a gap left open. (std::has_unique_object_representations cannot
  // check it: it also refuses every struct with a bool.)
  template <class T>
    requires std::is_trivially_copyable_v<T>
  void io(T& value) {
    bytes(&value, sizeof(T));
  }

  // Length-prefixed byte vector.
  void io(std::vector<u8>& v) {
    u32 n = static_cast<u32>(v.size());
    io(n);
    if (loading()) {
      if (!ok_ || n > remaining()) {
        ok_ = false;
        return;
      }
      v.resize(n);
    }
    bytes(v.data(), n);
  }

 private:
  std::vector<u8>& buf_;
  Mode mode_;
  size_t pos_ = 0;
  bool ok_ = true;
};

}  // namespace emu
