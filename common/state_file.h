// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Save-state files: a small header in front of a core's own payload, so a
// frontend (or a library view) can tell which system and game a state belongs
// to, when it was made, and show a thumbnail, without loading it.
//
//   "NUKOSTAT" (or "NEMUSTAT": states from before the rename, read too)  u32 format(1)  u8 id_len  id[id_len]  u64 unix_time
//   u16 thumb_w  u16 thumb_h  thumb_w*thumb_h * 3 bytes RGB   u32 payload_len  payload
// Little-endian throughout.
#include <string>
#include <vector>

#include "common/console.h"

namespace emu {

struct StateHeader {
  std::string system_id;
  u64 unix_time = 0;
  int thumb_w = 0, thumb_h = 0;
  std::vector<u8> thumb_rgb;  // thumb_w * thumb_h * 3
};

// The thumbnail is the frame scaled down (nearest neighbour, from its display
// size) to fit kThumbMax x kThumbMax.
constexpr int kThumbMax = 128;

std::vector<u8> write_state_file(const std::string& system_id, u64 unix_time, const VideoFrame& frame,
                                 const std::vector<u8>& payload);

// False with `error` filled if the data is not a state file, or is damaged.
bool read_state_file(const std::vector<u8>& file, StateHeader& header, std::vector<u8>& payload,
                     std::string& error);

}  // namespace emu
