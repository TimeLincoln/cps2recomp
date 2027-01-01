// SPDX-License-Identifier: GPL-3.0-only
#include "make.h"

#include "game.h"
#include "hd2d.h"
#include "../../machine/machine.h"

#include <cstdio>
#include <set>

namespace port {

int Hd2dExportAreas(cps2recomp::Machine &machine, const std::string &folder) {
    const cps2recomp::Game &game = cps2recomp::TheGame();
    if (!game.hd2d || !game.hd2dLoad || !game.hd2dSettle) {
        return 0;
    }
    constexpr uint32_t kBoot = 120; // (the board's own tests done, before the first area is asked for)
    Hd2d hd2d;                      // (no device: the layers are taken on the CPU)
    std::set<int> taken;
    machine.Reset();
    for (uint32_t frame = 0; frame < kBoot; frame++) {
        machine.RunFrame();
    }
    for (int index = 0;; index++) {
        // (the loading and the scenery's steps are run from here, and take none of the board's time)
        uint64_t clock = machine.cpu.cycles;
        const int place = game.hd2dLoad(machine.cpu, index);
        machine.cpu.cycles = clock;
        if (place < 0) {
            break;
        }
        for (int frame = 0;; frame++) {
            clock = machine.cpu.cycles;
            const int state = game.hd2dSettle(machine.cpu, frame);
            machine.cpu.cycles = clock;
            machine.RunFrame();
            machine.audio.clear();
            if (state == 1) {
                hd2d.Watch(machine);
            } else if (state == 2) {
                break;
            }
        }
        if (hd2d.Export(machine, folder)) {
            taken.insert(place);
            fprintf(stderr, "HD-2D: area %d_%d recorded\n", place / 16, place % 16);
        } else {
            fprintf(stderr, "HD-2D: area %d_%d NOT taken\n", place / 16, place % 16);
        }
    }
    if (!taken.empty() && !hd2d.Finish(folder)) {
        fprintf(stderr, "HD-2D: the files beside the areas are not complete\n");
    }
    return static_cast<int>(taken.size());
}

} // namespace port
