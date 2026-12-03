// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 cps2recomp contributors. Part of cps2recomp.
//
// Early frame (the Game page's): a press starts the next frame at once, before the board's own read of the controls. Fingers
// meant together land a few milliseconds apart, so that frame has the first button alone (Zangief's lariat is three).
// The buttons that change after it but before the board would have read them belong to the same frame: it is put back
// and run again with them, and shown in place of the one before (Port::EarlyAmend). So buttons are read apart only when
// they would be on the board, and the first still shows at once.
#pragma once

#include <cstdint>

namespace port {

// The buttons a frame is run again for (machine.h: kPunch1 to kKick3). Not the directions: a direction a moment after
// another is a motion, and each has its own frame
inline constexpr uint16_t kEarlyButtons = 0x3f0;

// A player's controls for a frame run early with `read` (the frame before it with `before`), now that `held` is held: with
// the buttons that have changed since, where the frame had a button's change of its own and none of those is undone (a
// button let go again is a tap, which the next frame ends). `read` itself where there is nothing to run again for
inline constexpr uint16_t EarlyAmended(uint16_t before, uint16_t read, uint16_t held) {
    const uint16_t had = static_cast<uint16_t>((before ^ read) & kEarlyButtons);
    const uint16_t since = static_cast<uint16_t>((read ^ held) & kEarlyButtons);
    return had && since && !(had & since) ? static_cast<uint16_t>(read ^ since) : read;
}

// ... every player's, 16 bits each (frontend_sdl.cpp, controlsHeld)
inline constexpr uint64_t EarlyAmendedAll(uint64_t before, uint64_t read, uint64_t held) {
    uint64_t all = 0;
    for (int at = 0; at < 64; at += 16) {
        all |= static_cast<uint64_t>(EarlyAmended(static_cast<uint16_t>(before >> at), static_cast<uint16_t>(read >> at),
                                                  static_cast<uint16_t>(held >> at))) << at;
    }
    return all;
}

} // namespace port
