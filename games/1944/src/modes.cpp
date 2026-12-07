// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy
//
// 1944: the menu's "Alternative modes" and training mode (the toolkit's shmup/shmup.h): what they need of the game.
//
// A mode gets into a game the way a player does: a credit, Start, and the stage begins. The stage it begins at is put in
// as the game begins (game.cpp).
#include "loopmaster.h"
#include "shmup.h"
#include "state.h"

namespace cps2recomp {

bool InGame() {
    using namespace loopmaster;
    return Ram8(kStep) == kStepGame && !(Ram16(kOut) & kDemo);
}

bool PlayerIn(int n) {
    using namespace loopmaster;
    return InGame() && Ram16(Player(n) + kPlayerIn) != 0;
}

namespace {
    using namespace loopmaster;

    bool Playing() {
        return PlayerIn(0) || PlayerIn(1);
    }

    bool ToPlay(Machine &, const shmup::Begin &, int32_t) {
        return Playing();
    }

    // The stage's own boss is on the field (loopmaster.h): from its coming to the stage's end
    bool BossOn() {
        return Playing() && (Ram8(kEvents) & (kEventBoss | kEventMiddle)) == kEventBoss;
    }
} // namespace

// Whether the player's own choices (free play, the cheats, where a game starts, the board's continue and demo sound)
// are left out now
bool ChoicesLeftOut() {
    return shmup::AnyMode();
}
bool AttractModeOn() {
    return shmup::AttractMode();
}
bool ScoreModeOn() {
    return shmup::NoContinue();
}
// The cheats work in the board's own game and in training mode; the other modes leave them out (their scores are kept)
bool CheatsWork() {
    return !ChoicesLeftOut() || shmup::Practice();
}
// The plane is out of harm: the cheat, or a mode running the game unseen
bool InvincibleForced() {
    return (FeatureOn("invincible") && CheatsWork()) || shmup::Protected();
}

void ModesBeforeFrame(Machine &machine) {
    shmup::BeforeFrame(machine);
}
void ModesFrame(Machine &machine) {
    shmup::Frame(machine);
}
void ModesState(Archive &ar) {
    shmup::State(ar);
}

void RegisterModes() {
    shmup::Description d;
    d.stages = {"Stage 1", "Stage 2", "Stage 3", "Stage 4", "Stage 5", "Stage 6", "Stage 7", "Stage 8",
                "Stage 9", "Stage 10", "Stage 11", "Stage 12", "Stage 13", "Stage 14", "Stage 15", "Stage 16"};
    d.canStart = [](const Machine &) { return Ram8(kStep) >= kStepShow && Ram8(kTestMenu) == 0; };
    d.credit = [] { SetRam16(kCredits, 1); };
    d.credits = [] { return static_cast<int>(Ram16(kCredits)); };
    d.toPlay = ToPlay;
    d.inGame = InGame;
    d.playing = Playing;
    d.stage = [] { return static_cast<int>(Ram16(kStage)); };
    d.bossOn = BossOn;
    d.score = [](int player) {
        const uint32_t at = player == 0 ? kScore1 : kScore2;
        uint64_t value = 0;
        for (uint32_t k = 0; k < 4; k++) {
            const uint8_t b = Ram8(at + k);
            value = value * 100 + (b >> 4) * 10 + (b & 0xF);
        }
        return value;
    };
    d.setBombs = [](int player, int bombs) { SetRam16(Player(player) + kPlayerBombs, static_cast<uint16_t>(bombs)); };
    d.maxBombs = kMostBombs;
    d.bombs = [](int player) { return static_cast<int>(Ram16(Player(player) + kPlayerBombs)); };
    d.summaryWords = "When the boss comes and at a stage's end: how long the way to the boss took, and the boss, the points scored and the bombs used.";
    d.shows = {"The demonstrations only"};
    d.showsWords = "What attract mode plays: everything the board does, or only the demonstrations of play, over and over.";
    d.showPart = [] { return (Ram16(kOut) & kDemo) ? 1 : 0; };
    d.showBegun = [](const Machine &) { return Ram8(kStep) >= kStepShow; };
    d.viewLayers = kStageLayers;
    shmup::Register(d);
}

} // namespace cps2recomp
