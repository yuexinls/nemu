// Copyright (c) 2026 Nukora
// This Source Code Form is subject to the terms of the
// Mozilla Public License, v. 2.0.
// If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

#pragma once
#include <QString>

namespace emu::frontend {

// Everything Qt and Nukora log (qInfo/qWarning: RetroAchievements' own log, slow
// frames, interface stalls) also goes to <data>/nukora.log, the previous run's
// kept as nukora.old.log, for when something goes wrong on a player's machine.
// Thread-safe; each line timestamped. Returns the log's path.
QString install_log_file(const QString& data_dir);

}  // namespace emu::frontend
