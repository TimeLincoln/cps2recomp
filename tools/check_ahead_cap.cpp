// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 cps2recomp contributors. Part of cps2recomp.
//
// Run-ahead's cap at the game's own lag (port/auto_ahead.h, AheadFrames): the frames run are the choice's (or Auto's
// level) but never more than the lag the input lag search found (Port::Lag::game), a fixed choice runs as chosen and
// Auto at most 1 until the lag is known. No game data. `make check-auto-ahead`.
#include "../port/auto_ahead.h"

#include <cstdio>
#include <cstdlib>

namespace {

int failed = 0;

void Expect(int got, int want, const char *what, int choice, int level, int lag) {
    const bool ok = got == want;
    printf("%s: %s (choice %d, level %d, lag %d: %d frames)\n", ok ? "ok" : "FAIL", what, choice, level, lag, got);
    failed += !ok;
}

} // namespace

int main() {
    using port::AheadFrames;
    const int off = 0, autoAhead = port::kRunAheadAuto, one = 2, two = 3, three = 4;
    // Off runs none, whatever the lag and level
    for (int lag = 0; lag <= 5; lag++) {
        Expect(AheadFrames(off, 3, lag), 0, "Off runs none", off, 3, lag);
    }
    // A fixed choice runs as chosen until the lag is known, then never more than the lag
    Expect(AheadFrames(three, 0, 0), 3, "3 frames, lag not known: 3", three, 0, 0);
    Expect(AheadFrames(two, 0, 0), 2, "2 frames, lag not known: 2", two, 0, 0);
    Expect(AheadFrames(three, 0, 2), 2, "3 frames on a game that answers in 2 runs 2", three, 0, 2);
    Expect(AheadFrames(three, 0, 1), 1, "3 frames, lag 1: 1", three, 0, 1);
    Expect(AheadFrames(one, 0, 3), 1, "1 frame, lag 3: 1", one, 0, 3);
    Expect(AheadFrames(three, 0, 4), 3, "3 frames, lag 4: 3", three, 0, 4);
    // Auto's level, at most 1 until the lag is known, then at most the lag
    Expect(AheadFrames(autoAhead, 0, 0), 0, "Auto at level 0 runs none", autoAhead, 0, 0);
    Expect(AheadFrames(autoAhead, 1, 0), 1, "Auto at level 1, lag not known: 1", autoAhead, 1, 0);
    Expect(AheadFrames(autoAhead, 3, 0), 1, "Auto at level 3, lag not known: 1 at most", autoAhead, 3, 0);
    Expect(AheadFrames(autoAhead, 3, 2), 2, "Auto at level 3, lag 2: 2", autoAhead, 3, 2);
    Expect(AheadFrames(autoAhead, 1, 3), 1, "Auto at level 1, lag 3: 1 (the level, under the lag)", autoAhead, 1, 3);
    Expect(AheadFrames(autoAhead, 3, 3), 3, "Auto at level 3, lag 3: 3", autoAhead, 3, 3);
    Expect(AheadFrames(autoAhead, 3, 5), 3, "Auto at level 3, lag 5: 3", autoAhead, 3, 5);
    // The most Auto may go to
    for (int lag = 0; lag <= 6; lag++) {
        const int want = lag == 0 ? 1 : lag < 3 ? lag : 3;
        Expect(port::AutoCap(lag), want, "Auto's cap", autoAhead, 0, lag);
    }
    // What the setting's choices mean in frames
    Expect(port::RunAheadFrames(off), 0, "Off is 0 frames", off, 0, 0);
    Expect(port::RunAheadFrames(one), 1, "1 frame", one, 0, 0);
    Expect(port::RunAheadFrames(two), 2, "2 frames", two, 0, 0);
    Expect(port::RunAheadFrames(three), 3, "3 frames", three, 0, 0);
    printf(failed ? "check-ahead-cap: %d FAILED\n" : "check-ahead-cap: all ok\n", failed);
    return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
