// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Soft-patching: applying a ROM hack or translation patch to a game image in
// memory at load time, so the original file is never modified.
//   IPS: offset/length records, optional RLE records, "EOF", optional truncation size.
//   BPS: beat patch format; source/target/patch CRC32s are checked.
#include <string>
#include <vector>

#include "common/types.h"

namespace emu {

u32 crc32(const u8* data, size_t size, u32 crc = 0);

// Both return false with `error` filled if the patch is malformed or (BPS)
// does not belong to this ROM; `rom` is then left unchanged.
bool apply_ips(std::vector<u8>& rom, const std::vector<u8>& patch, std::string& error);
bool apply_bps(std::vector<u8>& rom, const std::vector<u8>& patch, std::string& error);

// Dispatches on the patch's signature ("PATCH" or "BPS1").
bool apply_patch(std::vector<u8>& rom, const std::vector<u8>& patch, std::string& error);

}  // namespace emu
