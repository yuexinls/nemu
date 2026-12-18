// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once

// The one place the version is written. CMakeLists.txt reads these two lines
// (the project's VERSION, the .exe's file details, the release package's name),
// and the release workflow checks a tag against them (v0.5.0-alpha).
#define NUKORA_VERSION "0.5.0"  // x.y.z (sent to RetroAchievements, which wants exactly that)
#define NUKORA_STAGE "alpha"    // "alpha", "beta", or "" for a final release

namespace emu {
// The release number (shown in the logs, sent to RetroAchievements, written into input recordings).
inline constexpr const char* kNukoraVersion = NUKORA_VERSION;
// What players see: "0.5.0-alpha" (Help > Credits, the window's file details).
inline constexpr const char* kNukoraRelease = sizeof(NUKORA_STAGE) > 1 ? NUKORA_VERSION "-" NUKORA_STAGE : NUKORA_VERSION;
}  // namespace emu
