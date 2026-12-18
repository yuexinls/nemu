// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
// Every console core this build of Nukora contains. The only place that names
// them all; frontends get the list from here.
#include "common/core_registry.h"

namespace emu::frontend {

void register_cores(CoreRegistry& registry);

}  // namespace emu::frontend
