// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 cps2recomp contributors. Part of cps2recomp.
//
// Early frame (port/early_frame.h) on made-up presses: a direction starts the frame at once, buttons pressed a few
// milliseconds apart are read by the same frame, and no frame starts before it may. No game data. `make check-early-frame`.
#include "../machine/machine.h"
#include "../port/early_frame.h"

#include <cstdio>
#include <vector>

namespace {

using cps2recomp::Machine;
static_assert(port::EarlyFrame::kDirections == (cps2recomp::kRight | cps2recomp::kLeft | cps2recomp::kDown | cps2recomp::kUp));
static_assert(Machine::kMaxPlayers <= 4);

constexpr uint64_t kMs = 1000000;
constexpr uint64_t kBase = 1000 * kMs;
int failed = 0;

struct Change {
    double ms;     // (into the wait)
    uint64_t held; // (the controls from then on)
};

// The wait as the frontend does it, every half millisecond to the frame's due time: when the frame starts, what it reads
void Expect(const char *what, const std::vector<Change> &changes, double earliest, double wantMs, uint64_t wantHeld) {
    const double due = 16.5;
    port::EarlyFrame early;
    uint64_t held = 0;
    double at = 0;
    for (; at < due; at += 0.5) {
        for (const Change &c : changes) {
            if (c.ms <= at) held = c.held;
        }
        if (early.Starts(held, 0, kBase + static_cast<uint64_t>(at * kMs), kBase + static_cast<uint64_t>(earliest * kMs))) break;
    }
    if (at >= due) {
        for (const Change &c : changes) {
            if (c.ms <= due) held = c.held;
        }
    }
    const bool ok = at == wantMs && held == wantHeld;
    printf("%s: %s (at %.1f ms, reads %llx)\n", ok ? "ok" : "FAIL", what, at, static_cast<unsigned long long>(held));
    failed += !ok;
}

} // namespace

int main() {
    const uint64_t a = 0x10, b = 0x20, c = 0x40, down = cps2recomp::kDown;
    Expect("nothing pressed: the board's frame", {}, 0, 16.5, 0);
    Expect("a direction: at once", {{3, down}}, 0, 3, down);
    Expect("a direction before the frame may start: as soon as it may", {{3, down}}, 5, 5, down);
    Expect("one button: after the wait for others", {{3, a}}, 0, 11, a);
    Expect("three buttons over 6 ms: one frame", {{3, a}, {6, a | b}, {9, a | b | c}}, 0, 11, a | b | c);
    Expect("... the first of them before the frame may start", {{3, a}, {6, a | b}, {9, a | b | c}}, 5, 11, a | b | c);
    Expect("a button held since long before the frame may start: as soon as it may", {{1, a}}, 12, 12, a);
    Expect("a direction while buttons are waited for doesn't start it", {{3, a}, {5, a | down}, {8, a | b | down}}, 0, 11, a | b | down);
    Expect("a button late in the wait: never later than the board's frame", {{14, a}, {16, a | b}}, 0, 16.5, a | b);
    Expect("a button let go again before it is read: no frame", {{3, a}, {5, 0}}, 0, 16.5, 0);
    Expect("the other player's buttons have their own wait", {{3, a}, {9, a | a << 16}, {12, a | (a | b) << 16}}, 0, 17 - 0.5, a | (a | b) << 16);
    if (failed) {
        printf("%d failed\n", failed);
        return 1;
    }
    return 0;
}
