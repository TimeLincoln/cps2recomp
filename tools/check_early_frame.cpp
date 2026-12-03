// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 cps2recomp contributors. Part of cps2recomp.
//
// Early frame (port/early_frame.h): which later presses a frame that a press started is run again with. No game data.
// `make check-early-frame`; `make GAME=<id> check-early` runs a game's frames again so.
#include "../machine/machine.h"
#include "../port/early_frame.h"

#include <cstdio>

using namespace cps2recomp;
static_assert(port::kEarlyButtons == (kPunch1 | kPunch2 | kPunch3 | kKick1 | kKick2 | kKick3));
static_assert(Machine::kMaxPlayers <= 4);

int main() {
    int failed = 0;
    const auto expect = [&](const char *what, unsigned before, unsigned read, unsigned held, unsigned want) {
        const unsigned got = port::EarlyAmended(static_cast<uint16_t>(before), static_cast<uint16_t>(read), static_cast<uint16_t>(held));
        printf("%s: %s (%03x)\n", got == want ? "ok" : "FAIL", what, got);
        failed += got != want;
    };
    const unsigned lp = kPunch1, mp = kPunch2, hp = kPunch3, lk = kKick1;
    expect("nothing more pressed: as it was", 0, lp, lp, lp);
    expect("a second punch", 0, lp, lp | mp, lp | mp);
    expect("the third, after the second", 0, lp | mp, lp | mp | hp, lp | mp | hp);
    expect("a direction held stays as the frame had it", kDown, kDown | lp, kRight | lp | mp, kDown | lp | mp);
    expect("a direction alone: not run again", 0, lp, lp | kDown, lp);
    expect("a frame a direction started: the button has the next", 0, kDown, kDown | lp, kDown);
    expect("the first let go again: not run again", 0, lp, mp, lp);
    expect("buttons let go together", lp | mp | hp, mp | hp, 0, 0);
    expect("another let go as one is pressed", lk, lk | lp, lp, lp);
    expect("Start and Coin: not run again", 0, lp, lp | kStart | kCoin, lp);
    const uint64_t both = port::EarlyAmendedAll(0, lp, (lp | mp) | static_cast<uint64_t>(hp) << 16);
    printf("%s: the other player's own button has the next frame\n", both == (lp | mp) ? "ok" : "FAIL");
    failed += both != (lp | mp);
    return failed ? 1 : 0;
}
