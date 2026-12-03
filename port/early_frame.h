// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 cps2recomp contributors. Part of cps2recomp.
//
// Early frame (the Game page's; frontend_sdl.cpp, the wait for the board's next frame): when a change of the controls
// starts the next frame before it is due. A direction does at once. A button waits kTogether for the others pressed
// with it: fingers meant together land a few milliseconds apart, and a frame started by the first of them would
// read it alone, the others a frame later (Zangief's lariat, three buttons in one frame, hardly ever came out). On the
// board they are apart only when its read falls between them. The frame is never later than the board's own for it.
#pragma once

#include <array>
#include <cstdint>

namespace port {

class EarlyFrame {
public:
    // How long the first button of a press waits for the others
    static constexpr uint64_t kTogether = 8000000;
    // The directions' bits of a player's controls (machine.h: kRight, kLeft, kDown, kUp)
    static constexpr uint16_t kDirections = 0xf;

    // Looked at all through the wait for one frame (a new EarlyFrame each): the controls held now and as the frame before
    // read them, 16 bits a player; `earliest`, the time before which no frame starts. True: start the frame now
    bool Starts(uint64_t held, uint64_t read, uint64_t now, uint64_t earliest) {
        bool waiting = false;
        for (int player = 0; player < 4; player++) {
            const uint16_t changed = static_cast<uint16_t>((held ^ read) >> (16 * player));
            if (!(changed & ~kDirections)) {
                since[player] = 0;
                continue;
            }
            if (!since[player]) {
                since[player] = now;
            }
            waiting = waiting || now - since[player] < kTogether;
        }
        return held != read && !waiting && now >= earliest;
    }

private:
    std::array<uint64_t, 4> since{}; // (when each player's first button changed; 0: none has)
};

} // namespace port
