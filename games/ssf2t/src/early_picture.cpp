// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy
//
// Stage a frame sooner: an option that shows the stage's scrolling a frame sooner than the board does, with the game
// itself unchanged.
//
// The vertical blank's interrupt writes the scroll registers (the frame service, 001A6C) from values it kept at the
// vertical blank before, not from the cameras as this frame left them: the stage is drawn a frame after the frame that
// moved the camera. The sprites are not held back so: by the vertical blank both object banks hold the frame's list,
// so the board takes the newest whichever bank 8040E0 names (checked: latching the other bank changes no picture). So
// on the board the stage trails the fighters by a frame while the camera moves.
//
// On, the frame service takes the scroll values from the cameras as they are before writing them: the stage comes a
// frame sooner, with the fighters. Nothing is charged of the 68000's time and no block of translated code starts
// anywhere new (a watch: game.cfg's watches), so the game's logic, timing and slowdown are the board's; what differs in
// its memory is the kept scroll values.
//
// From ilitirit-za/ssf2t-decomp (BSD-3-Clause, its commit 9bd8af1, "Frame delay: Reduced"), whose names these are;
// its other half, handing the object bank over as the sprite pass ends, changes nothing on this board model.
#include "ssf2t.h"

#include "../../../machine/machine.h"

namespace cps2recomp {

namespace {
    using namespace ssf2t;

    // Work RAM (A5 = FF8000)
    constexpr uint32_t kLayer1CamX = 0xFF8032;   // the three layers' cameras, x then y: 8032 to 803C
    constexpr uint32_t kStar1XBase = 0xFF803E;   // the stars' places: 803E to 8044
    constexpr uint32_t kRowScrollCamY = 0xFF8046;
    constexpr uint32_t kScroll1X = 0xFF805C;     // the kept scroll values, x then y: 805C to 8066
    constexpr uint32_t kStar1X = 0xFF8068;       // the kept stars: 8068 to 806E
    constexpr uint32_t kRowScrollOffset = 0xFF8070;
    constexpr uint32_t kFlipScreen = 0xFF8095;   // the screen's flip (bit 7)
    constexpr uint32_t kSplitShift = 0xFF8FF4;   // Dee Jay's stage's split: its shift, and the kept one
    constexpr uint32_t kSplitShiftKept = 0xFF8FF6;

    bool On() {
        return FeatureOn("stage_sooner");
    }

    // The frame service's start: the values it writes to the scroll registers, from the cameras as they are
    bool FrameService(M68K &c) {
        if (!On()) {
            return false;
        }
        Machine &m = static_cast<Machine &>(c.bus);
        const auto word = [&m](uint32_t at) { return m.Read16(at); };
        const auto set = [&m](uint32_t at, uint32_t value) { m.Write16(at, static_cast<uint16_t>(value)); };
        static constexpr uint16_t kTop[3] = {0x100, 0x300, 0x700};
        for (uint32_t n = 0; n < 3; n++) {
            set(kScroll1X + n * 4, word(kLayer1CamX + n * 4) - 0x40u);
            set(kScroll1X + n * 4 + 2, kTop[n] - word(kLayer1CamX + n * 4 + 2));
        }
        set(kRowScrollOffset, 0x300u - word(kRowScrollCamY));
        set(kSplitShiftKept, word(kSplitShift));
        const bool flipped = m.Read8(kFlipScreen) & 0x80;
        for (uint32_t n = 0; n < 2; n++) {
            const uint16_t x = word(kStar1XBase + n * 4), y = word(kStar1XBase + n * 4 + 2);
            set(kStar1X + n * 4, flipped ? ((x ^ 0x1E0u) + 0x20u) : x);
            set(kStar1X + n * 4 + 2, flipped ? (y ^ 0x100u) : y);
        }
        return false;
    }
} // namespace

void RegisterEarlyPicture() {
    if (family::kEarlyFrameService == kNoPlace) {
        return;
    }
    AddWatch(family::kEarlyFrameService, "EarlyFrameService", FrameService);
    // (online and in match replays the host's for both: the kept scroll values are the game's memory)
    TheGame().features.push_back({"stage_sooner", "Game", "Stage a frame sooner (experimental)",
                                  "The board draws the stage's scrolling a frame after the fighters' moves. On, the stage "
                                  "scrolls in the same frame: a frame less lag when a move scrolls the screen. The game plays "
                                  "exactly the same. Online, the host's for both.",
                                  kFeatureOwn});
}

} // namespace cps2recomp
