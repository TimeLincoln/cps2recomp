// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy
//
// Cadillacs and Dinosaurs' Japanese release (dinoj) as one of the games made from its program, whose sources it builds
// (games/dino/src; places.h there): where the places those sources name are in this game. Its work RAM is the World
// release's, variable for variable, so only places in the ROM are listed.
#pragma once

#include <array>
#include <cstdint>

namespace cps2recomp::dino::family {

struct Place {
    uint32_t dino, here;
};
inline constexpr Place kPlaceList[] = {
    // places: begin (tools/places.py; a line ending "by hand" is kept)
    {0x00163E, 0x00163E}, // a place the code names so (3/3)
    {0x00A9F2, 0x00A9F2}, // an instruction, 24 on alike
    {0x011652, 0x011584}, // the same entry of a jump table, 24 on alike
    {0x018AAE, 0x018A30}, // the same bytes, once only
    {0x018B36, 0x018AB8}, // the same bytes, once only
    {0x01927A, 0x0191FC}, // an instruction, 5 on alike
    {0x0192B8, 0x01923A}, // an instruction, 24 on alike
    {0x02075E, 0x0206E0}, // an instruction, 19 on alike
    {0x02091C, 0x02089E}, // an instruction, 5 on alike
    {0x02099A, 0x02091C}, // an instruction, 24 on alike
    {0x02126E, 0x0211F0}, // an instruction, 6 on alike
    {0x021B2A, 0x021AAC}, // a place the code names so (1/1)
    {0x0233E2, 0x023364}, // an instruction, 5 on alike
    {0x023620, 0x0235A2}, // an instruction, 5 on alike
    {0x098330, 0x000000}, // none: one title by hand
    {0x0983D8, 0x097CD4}, // an instruction, 5 on alike
    {0x0988C0, 0x099760}, // the story's words (the show's loop, 0976B4, calls it after the demonstration) by hand
    {0x099E88, 0x09921A}, // an instruction, 10 on alike
    {0x09A3CE, 0x09779C}, // the title, called first in the show's loop (0976BC, 097734) by hand
    {0x09A7E6, 0x09A0C8}, // the four characters, called after the story (0976F8) by hand
    {0x09BF50, 0x09AB60}, // an instruction, 7 on alike
    {0x11D220, 0x11D220}, // a place the code names so (6/6)
    // places: end
};
inline constexpr auto kPlaces = std::to_array(kPlaceList);

// The count at FF8035 (src/dino.h, kShow) as the board's start is over: the title is drawn: it stays 40 through the title, and goes on from 00
inline constexpr uint8_t kShowTitle = 0x40;

} // namespace cps2recomp::dino::family
