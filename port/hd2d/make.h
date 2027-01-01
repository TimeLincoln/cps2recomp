// SPDX-License-Identifier: GPL-3.0-only
// The HD-2D picture's stage files, made by the game itself from the player's own set: what they are made from is game
// art, so they are made on the player's computer and never shipped.
#pragma once

#include "machine.h"

#include <string>

namespace port {

// Loads the game's areas one after another on `machine` (switched on anew: the caller's state is its own to keep) and writes
// each one's layers into `folder` as area_<stage>_<area>.js (Hd2d::Export). Returns the areas written.
int Hd2dExportAreas(cps2recomp::Machine &machine, const std::string &folder);

} // namespace port
