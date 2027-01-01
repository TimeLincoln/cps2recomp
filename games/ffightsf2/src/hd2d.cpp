// SPDX-License-Identifier: GPL-3.0-only
// The HD-2D picture's scenes (port/hd2d.h): for each stage's area that has one, where its floor meets the wall, whether
// it is night, and its lights (marked from the stage's own picture); and each frame who stands where.

#include "machine.h"
#include "ffight.h"
#include "game.h"
#include "lift.h"
#include "m68k.h"
#include "ultra.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace cps2recomp {
namespace ffight {
namespace {
    // Each area's look: under the sky by day, a lit room, a dim place with lamps, or the night
    enum Look { kDay, kRoom, kTunnel, kWorks, kRing, kNight, kPark };
    struct LookOf {
        float light[3];
        bool night, outdoor;
    };
    constexpr LookOf kLooks[] = {{{1.20f, 1.17f, 1.10f}, false, true},  {{1.08f, 1.07f, 1.05f}, false, false},
                                 {{0.74f, 0.82f, 0.80f}, false, false}, {{0.84f, 0.78f, 0.76f}, false, false},
                                 {{0.72f, 0.66f, 0.66f}, false, false}, {{0.46f, 0.47f, 0.70f}, true, true},
                                 {{0.68f, 0.72f, 0.90f}, false, false}};
    struct Area {
        int stage, area;
        float wall; // where the floor meets what stands behind it
        Look look;
    };
    constexpr Area kAreas[] = {
        {0, 0, 172, kDay},    {0, 1, 176, kRoom},  {0, 2, 172, kDay},                         // Slum
        {1, 0, 167, kRoom},   {1, 1, 166, kRoom},  {1, 2, 160, kTunnel}, {1, 3, 156, kRing},  // Subway
        {2, 0, 160, kNight},                                                                  // West Side
        {3, 0, 126, kWorks},                                                                  // Industrial Area
        {4, 0, 170, kPark},                                                                   // Bay Area
        {5, 0, 168, kDay},    {5, 1, 168, kRoom},                                             // Up Town
    };

    // The walls that come towards the camera, at the ends of rooms and sections, drawn slanted into the floor: stood up
    // along their feet. The column and line the foot leaves the back wall at, the column it goes to and how far down.
    struct Side {
        int stage, first, last; // (the areas)
        int inner, outer, foot, run;
    };
    constexpr Side kSides[] = {
        {0, 1, 1, 1696, 1616, -176, 45},  {0, 1, 1, 2144, 2224, -176, 45},  // Slum: the room (less than 0: nothing past it)
        {0, 2, 2, 1696, 1616, 176, 45},   {0, 2, 2, 2144, 2224, 176, 45},   // ... and from the street after it
        // (a line over 1000: ropes standing on that line less 1000, seen through everywhere else)
        {1, 3, 3, 5265, 5372, 1156, 14}, {1, 3, 3, 4727, 4600, 1156, 16}, // Subway: the ring's side ropes, to the corners where they meet the front ones
        {1, 3, 3, 4548, 4690, 2170, 0}, // (over 2000: not ropes) the fence, pillar and platform beside it, at the size and place the fighters have
        {1, 0, 0, 0, 150, 2167, 0},                                         // Subway: the turnstile, at the fighters' size
        {1, 0, 3, 3614, 3680, 160, 44},                                     // Subway: the train's cab
        {1, 2, 2, 4540, 4612, 2160, 0},                                     // Subway: the tunnel's end fence, its pillar
        {2, 0, 2, 896, 1024, 160, 64},    {2, 0, 2, 1632, 1760, 160, 64},   // West Side: the doors between the rooms
        {2, 0, 2, 2128, 2256, 160, 64},
        {3, 0, 1, 1971, 2048, 126, 38},   {3, 0, 1, 3184, 3264, 166, 41},   // Industrial Area: the vault's corridor
        {4, 0, 0, 4200, 8900, 2216, 0},                                     // Bay Area: the rest rooms' front, the near lamps
        {5, 0, 0, 80, 1190, 2224, 0},                                       // Uptown: the signposts
        {5, 2, 2, 10180, 13100, 2224, 0},                                   // Up Town: the colonnade's near columns
        {5, 0, 0, 1408, 1328, 176, 48},                                     // Up Town: the way in,
        {5, 1, 2, 5220, 5136, 172, 84},   {5, 1, 2, 9756, 9840, 172, 84},   // the mansion's doors
        {5, 1, 2, 10068, 9984, 172, 84},  {5, 1, 2, 13184, 13248, 170, 38},
        {7, 0, 0, 961, 1024, 169, 32},                                      // (a bonus round)
    };

    // Lamps: the first one's place across the stage, how many and how far apart, down the screen, reach and colour
    struct Lamps {
        int stage, area, first, count, apart, y, rx, ry;
        float r, g, b;
        bool floor;
    };
    constexpr Lamps kLamps[] = {
        // West Side: each front's light on the wall and paving, the lamp over its door and the table's; the bar's neon
        {2, 0, 400, 3, 176, 74, 74, 62, 0.85f, 0.60f, 0.29f, false},  {2, 0, 400, 3, 176, 180, 70, 30, 1.25f, 0.88f, 0.43f, true},
        {2, 0, 400, 3, 176, 57, 8, 7, 0.75f, 0.65f, 0.41f, false},    {2, 0, 400, 3, 176, 112, 7, 6, 0.75f, 0.65f, 0.41f, false},
        {2, 0, 942, 1, 0, 154, 20, 26, 0.55f, 0.40f, 0.45f, false},
        // the subway's tunnel: the tubes on the wall
        {1, 2, 3896, 5, 128, 24, 42, 50, 0.40f, 0.62f, 0.52f, false}, {1, 2, 3896, 5, 128, 24, 11, 7, 0.45f, 0.60f, 0.55f, false},
        {1, 2, 3896, 5, 128, 184, 56, 26, 0.24f, 0.36f, 0.30f, true},
        // the park: its tall lamps, and their light on the paving
        {4, 0, 588, 1, 0, 32, 24, 26, 0.22f, 0.62f, 0.46f, false},    {4, 0, 588, 1, 0, 188, 80, 30, 0.34f, 0.50f, 0.36f, true},
        {4, 0, 1098, 1, 0, 32, 24, 26, 0.22f, 0.62f, 0.46f, false},    {4, 0, 1098, 1, 0, 188, 80, 30, 0.34f, 0.50f, 0.36f, true},
        {4, 0, 1355, 1, 0, 32, 24, 26, 0.22f, 0.62f, 0.46f, false},    {4, 0, 1355, 1, 0, 188, 80, 30, 0.34f, 0.50f, 0.36f, true},
        {4, 0, 5448, 1, 0, 32, 24, 26, 0.22f, 0.62f, 0.46f, false},    {4, 0, 5448, 1, 0, 188, 80, 30, 0.34f, 0.50f, 0.36f, true},
        {4, 0, 5960, 1, 0, 32, 24, 26, 0.22f, 0.62f, 0.46f, false},    {4, 0, 5960, 1, 0, 188, 80, 30, 0.34f, 0.50f, 0.36f, true},
        {4, 0, 6473, 1, 0, 32, 24, 26, 0.22f, 0.62f, 0.46f, false},    {4, 0, 6473, 1, 0, 188, 80, 30, 0.34f, 0.50f, 0.36f, true},
        {4, 0, 6984, 1, 0, 32, 24, 26, 0.22f, 0.62f, 0.46f, false},    {4, 0, 6984, 1, 0, 188, 80, 30, 0.34f, 0.50f, 0.36f, true},
        // the works: its orange lamps
        {3, 0, 274, 1, 0, 30, 10, 9, 0.80f, 0.45f, 0.20f, false},     {3, 0, 299, 1, 0, 22, 10, 9, 0.80f, 0.45f, 0.20f, false},
        {3, 0, 400, 1, 0, 31, 10, 9, 0.80f, 0.45f, 0.20f, false},     {3, 0, 464, 1, 0, 31, 10, 9, 0.80f, 0.45f, 0.20f, false},
        {3, 0, 530, 1, 0, 31, 10, 9, 0.80f, 0.45f, 0.20f, false},     {3, 0, 594, 1, 0, 30, 10, 9, 0.80f, 0.45f, 0.20f, false},
        {3, 0, 784, 1, 0, 30, 10, 9, 0.80f, 0.45f, 0.20f, false},     {3, 0, 809, 1, 0, 22, 10, 9, 0.80f, 0.45f, 0.20f, false},
        {3, 0, 280, 5, 130, 90, 60, 60, 0.34f, 0.17f, 0.07f, false},
        // the ring: the spotlights over it, and their light on the canvas
        {1, 3, 4962, 3, 32, 24, 11, 9, 0.80f, 0.50f, 0.30f, false},   {1, 3, 4994, 1, 0, 188, 120, 40, 0.55f, 0.46f, 0.36f, true},
    };

    // What stands out from each stage's wall, traced from the stage's picture (places only: none of its art)
    void Cuts(Hd2dScene &scene, int stage, int area) {
        using C = Hd2dCut;
        auto put = [&](const C &cut) {
            int left = 1 << 20, right = -(1 << 20);
            for (size_t i = 0; i < cut.shape.size(); i += 2) {
                left = cut.shape[i] < left ? cut.shape[i] : left;
                right = cut.shape[i] > right ? cut.shape[i] : right;
            }
            if (scene.whole || (right + cut.move >= scene.camera - 192 && left + cut.move < scene.camera + 576)) {
                scene.cuts.push_back(cut);
            }
        };
        auto box = [&](int foot, int left, int right, int top, int bottom) { // (a part that stands clear)
            put({foot, 0, C::kAll, {left, top, right, top, right, bottom, left, bottom}});
        };
        if (stage == 2) { // the car park's cars, upright: the rows' feet on lines 172 and 192 (shapes relative to a left edge)
            auto car = [&](int foot, int left, std::initializer_list<int> shape) {
                C cut = {foot, 0, C::kAll, {}};
                for (auto i = shape.begin(); i != shape.end(); i += 2) {
                    cut.shape.push_back(static_cast<int16_t>(left + i[0]));
                    cut.shape.push_back(static_cast<int16_t>(i[1]));
                }
                put(cut);
            };
            for (const int left : {2480, 2624, 3024, 3168}) { // the saloons in front
                car(192, left, {0, 152, 21, 148, 34, 132, 62, 129, 88, 131, 109, 138, 127, 154, 169, 173, 169, 180, 152, 186,
                                112, 193, 77, 194, 64, 191, 27, 180, 9, 170, 0, 160});
            }
            for (const int left : {2440, 2739, 2984}) { // the small cars behind
                car(172, left, {0, 159, 2, 154, 14, 147, 16, 141, 31, 124, 41, 119, 56, 117, 77, 118, 92, 124, 101, 130,
                                105, 144, 101, 172, 2, 170});
            }
            for (const int left : {2595, 3137}) { // ... and the others behind
                car(172, left, {0, 147, 9, 137, 24, 120, 44, 118, 74, 119, 89, 130, 92, 172, 0, 172});
            }
        }
        if (stage == 4) { // Bay Area: the rest rooms' front, its roof and two posts, upright at the front (kSides)
            put({998, 9999, C::kAll, {4223, 16, 4960, 16, 5025, 40, 5025, 62, 4960, 48, 4223, 48}});
            put({998, 24, C::kAll, {4224, 48, 4241, 48, 4241, 224, 4224, 224}});
            put({998, 20, C::kAll, {4944, 48, 4961, 48, 4961, 224, 4944, 224}});
        }
        if (stage == 5 && area == 0) { // Up Town: the elevator
            put({180, 96, C::kAll, {1760, 26, 1856, 26, 1856, 184, 1760, 184}});
        }
        if (stage == 5 && area == 2) { // the colonnade's near columns, upright at the front (kSides)
            for (int x = 10192; x <= 13008; x += 256) {
                if (x == 12496 || x == 13008) { // (no column there: the hall)
                    continue;
                }
                put({998, -64, C::kAll, {x, 0, x + 48, 0, x + 48, 224, x, 224}});
            }
        }
        if (stage == 6) { // the car to break: its wheels and underside, painted on the street, on one card with its body
            put({208, 96, C::kAll, {98, 158, 130, 158, 130, 196, 98, 196}});
            put({208, 96, C::kAll, {142, 166, 178, 166, 178, 184, 282, 184, 282, 209, 142, 209}});
        }
        if (stage == 1 && area == 1) { // the cars' open end doors, upright on the line their front edges stand on
            for (int x : {1952, 2720}) {
                for (int door : {x, x + 64}) {
                    put({170, -64, C::kAll, {door, 40, door + 32, 40, door + 32, 152, door + 5, 171, door, 171}});
                }
            }
        }
        if (stage == 1 && area == 2) { // the pillar the tunnel ends at, in front
            put({998, 72, C::kAll, {4576, 0, 4608, 0, 4608, 224, 4576, 224}});
            // the wood fence beside it, upright as it is drawn
            put({998, -72, C::kAll, {4544, 96, 4576, 114, 4576, 181, 4544, 155}});
        }
        if (stage == 1 && area <= 1) { // the platform's pillars
            for (int x = 177; x <= 1201; x += 256) {
                box(170, x - 3, x + 35, 0, 170);
            }
        } else if (stage == 0 && area == 2) { // the subway's sign post
            box(211, 3117, 3136, 92, 213);
        } else if (stage == 4 && area == 0) { // the park's lamps
            for (int x : {588, 1098, 1355, 5448, 5960, 6473, 6984, 7496, 8008, 8520}) {
                if (x < 5000) {
                    box(174, x - 20, x + 21, 4, 58);
                    box(174, x - 11, x + 12, 58, 173);
                } else { // (from the park's far side on the near ones, drawn over all: at the board's size, on the front plane)
                    put({998, 40, C::kAll, {x - 20, 0, x + 21, 0, x + 21, 58, x + 9, 58, x + 9, 224, x - 9, 224, x - 9, 58, x - 20, 58}});
                }
            }
        } else if (stage == 5 && area == 0) { // the signposts
            for (int x = 120; x <= 1144; x += 256) { // (near ones: at the board's size, on the front plane)
                put({998, 32, C::kAll, {x - 8, 0, x + 8, 0, x + 8, 224, x - 8, 224}});
                put({998, 80, C::kAll, {x - 31, 32, x + 32, 32, x + 32, 48, x - 31, 48}});
                put({998, 80, C::kAll, {x - 15, 16, x + 27, 16, x + 27, 32, x - 15, 32}});
            }
        }
        if (stage == 0 && area == 0) {
            // the pole, its sign, the drums behind it
            put({175, -32, C::kAll, {225, 0, 240, 0, 240, 171, 237, 174, 229, 175, 225, 171}});
            put({175, -48, C::kAll, {236, 56, 240, 49, 252, 47, 262, 49, 265, 57, 270, 72, 270, 87, 262, 91, 250, 93, 243, 81, 240, 74}});
            put({172, 32, C::kAll, {249, 125, 252, 123, 269, 123, 272, 127, 272, 158, 268, 161, 252, 161, 248, 157}});
            for (int again : {0, 400}) { // (the doorways' rails, the bins and the crates, twice)
                put({172, 0, C::kBlue, {528, 113, 544, 113, 544, 173, 528, 173}, again});
                put({172, 0, C::kBlue, {606, 113, 618, 113, 618, 173, 606, 173}, again});
                put({177, -32, C::kAll, {656, 132, 660, 129, 668, 130, 675, 131, 690, 131, 696, 129, 712, 131, 720, 135,
                                         719, 171, 708, 173, 696, 172, 690, 176, 666, 177, 657, 172}, again});
                put({173, 0, C::kAll, {720, 134, 724, 128, 783, 128, 784, 142, 789, 142, 789, 133, 809, 132, 810, 143, 812, 143,
                                       816, 139, 823, 129, 824, 101, 847, 101, 847, 168, 828, 172, 806, 172, 800, 168, 778, 170,
                                       755, 173, 748, 167, 720, 168}, again});
            }
            // the bins before the broken gate
            put({208, 0, C::kAll, {1312, 164, 1318, 160, 1346, 162, 1356, 160, 1372, 161, 1376, 164, 1376, 201, 1370, 205, 1356, 206, 1340, 208, 1316, 208, 1312, 204}, 0, 1.09f});
            // the stairwell beside the gate, where no one walks: it lies flat as the pavement does, and only its railings and
            // posts stand: the side one (its end post, its bars), the far one (the pipe on the wall above it stays), the corner post
            put({188, 0, C::kYellow, {1266, 56, 1277, 56, 1277, 190, 1266, 190}});
            put({195, 0, C::kYellow, {1277, 56, 1296, 56, 1296, 198, 1277, 198}});
            put({190, 0, C::kYellow, {1306, 56, 1340, 56, 1340, 125, 1392, 125, 1392, 196, 1306, 196}});
            put({202, 0, C::kYellow, {1296, 56, 1306, 56, 1306, 202, 1296, 202}});
        } else if (stage == 0 && area == 2) {
            // the cans before the gate at its start
            put({208, 0, C::kAll, {2320, 164, 2325, 161, 2336, 160, 2340, 163, 2378, 160, 2384, 164, 2384, 204, 2372, 208, 2344, 208, 2320, 204}, 0, 1.09f});
            put({188, 0, C::kYellow, {2419, 56, 2430, 56, 2430, 190, 2419, 190}}); // (the stairwell, as at section 1's end)
            put({195, 0, C::kYellow, {2399, 56, 2419, 56, 2419, 198, 2399, 198}});
            put({190, 0, C::kYellow, {2389, 56, 2352, 56, 2352, 125, 2304, 125, 2304, 196, 2389, 196}});
            put({202, 0, C::kYellow, {2389, 56, 2399, 56, 2399, 202, 2389, 202}});
            // the stairwell to the subway: its near wall, and what stands behind it
            put({207, -128, C::kAll, {3136, 160, 3152, 160, 3152, 144, 3216, 144, 3216, 96, 3248, 96, 3248, 207, 3136, 207}});
        } else if (stage == 1 && area == 3) {
            // the pillar at the ring's left end, and the stool in its far right corner: upright, flush with the back
            put({998, 72, C::kAll, {4580, 0, 4612, 0, 4612, 224, 4580, 224}}); // (filled from 72 columns on)
            // the lights over the ring, at about their size on the board
            put({156, 0, C::kAll, {4932, 0, 5060, 0, 5060, 48, 4932, 48}, 0, 1.6f, true});
            // the tunnel's wood fence beside it, upright as it
            put({998, 72, C::kAll, {4548, 98, 4558, 104, 4580, 116, 4580, 206, 4548, 168}});
            // the platform that is leapt into the ring from: on its own plane nearer the front (kSides), where he stands
            put({998, 9999, C::kAll, {4612, 0, 4690, 0, 4690, 111, 4612, 111}});
            put({156, 0, C::kAll, {5220, 147, 5224, 145, 5248, 145, 5252, 148, 5252, 155, 5248, 157, 5224, 157, 5220, 153}});
            for (int leg : {5222, 5232, 5237, 5247}) {
                box(156, leg, leg + 3, 157, 176);
            }
            box(156, 5224, 5248, 168, 171);
            box(156, 5224, 5248, 173, 176);
        } else if (stage == 1 && area == 0) {
            // the turnstile at the platform's start: upright on a plane of its own (kSides), its foot off the screen
            put({998, 128, C::kAll, {0, 167, 48, 167, 48, 148, 144, 148, 146, 156, 146, 170, 130, 170, 126, 173, 126, 188,
                                     117, 193, 96, 193, 96, 201, 84, 210, 66, 210, 66, 224, 0, 224}}); // (all three, whole)
        } else if (stage == 2 && area == 0) {
            // the signpost: pole, arrow, street names (above the windows filled from the wall further on; beside them
            // from the wall before it)
            put({222, 64, C::kAll, {304, 0, 320, 0, 320, 48, 304, 48}});
            put({222, -32, C::kAll, {304, 48, 320, 48, 320, 224, 304, 224}});
            put({222, 64, C::kAll, {272, 32, 352, 32, 352, 48, 272, 48}});
            put({222, 64, C::kGreen, {296, 16, 304, 16, 304, 32, 296, 32}});
            put({222, 64, C::kGreen, {320, 16, 336, 16, 336, 32, 320, 32}});
            // the two bins
            put({224, 0, C::kAll, {128, 201, 130, 197, 137, 194, 146, 193, 155, 195, 160, 199, 160, 224, 128, 224}});
            put({212, 0, C::kAll, {160, 182, 164, 178, 172, 176, 183, 177, 190, 180, 192, 185, 191, 209, 186, 213, 170, 213, 161, 209, 160, 200}});
            // the bar's sign on its stand
            put({193, 0, C::kAll, {928, 133, 957, 133, 957, 177, 943, 177, 943, 186, 950, 190, 948, 194, 933, 194, 931, 190, 939, 187, 939, 176, 928, 169}});
        }
    }

    // The street's map as the game reads it (its column drawer, 62b38): the stage's blocks of 256 x 256 (16 x 16 tiles
    // at 90000), laid out in a grid its layer keeps (FF840C: +14 the grid's shape, +16 where it is). `x`: across the
    // stage; `y`: the layer's own line
    uint32_t BlockIn(int type, uint32_t layout, int x, int y) {
        int at;
        switch (type / 2) { // (62d50's table)
        case 0: at = (x & 0xF00) >> 8; break;
        case 1: at = ((y & 0x100) >> 4) + ((x & 0xF00) >> 8); break;
        case 2: at = ((y & 0xF00) >> 4) + ((x & 0xF00) >> 8); break;
        case 3: at = (x & 0x1F00) >> 8; break;
        case 4: at = ((y & 0x300) >> 3) + ((x & 0x1F00) >> 8); break;
        case 5: at = ((y & 0x700) >> 5) + ((x & 0x700) >> 8); break;
        case 6: at = (x & 0x3F00) >> 8; break;
        case 7: at = ((y & 0x700) >> 3) + ((x & 0x1F00) >> 8); break;
        case 8: at = ((y & 0xF00) >> 2) + ((x & 0x3F00) >> 8); break;
        default: at = ((y & 0x300) >> 1) + ((x & 0x7F00) >> 8); break;
        }
        return *Program(layout + static_cast<uint32_t>(at));
    }
    uint32_t BlockOf(int x, int y) {
        return BlockIn(Ram16(0xFF8420), Ram32(0xFF8422), x, y);
    }
    bool Tile(int x, int y, uint16_t &code, uint16_t &attributes) {
        if (x < 0) {
            return false;
        }
        // (the line: of the 1024 the map holds, the one in the column the game draws from here)
        const int from = static_cast<uint16_t>(~(static_cast<int16_t>(Ram16(kCameraY)) + 0x180));
        y = from + ((y - from) & 1023);
        const uint8_t *p = Program(0x90000 + BlockOf(x, y) * 0x400 + ((y >> 4) & 15) * 64 + ((x >> 4) & 15) * 4);
        code = static_cast<uint16_t>(((p[0] << 8) | p[1]) + 0x3000);
        attributes = static_cast<uint16_t>((p[2] << 8) | p[3]);
        return true;
    }

    // Between the sections the map holds filler: one tile all the way down
    bool Filler(int x) {
        const int from = static_cast<uint16_t>(~(static_cast<int16_t>(Ram16(kCameraY)) + 0x180));
        uint16_t first = 0, firstAttributes = 0;
        for (int y = from + 64; y < from + 256; y += 16) {
            uint16_t code, attributes;
            if (!Tile(x, y & 1023, code, attributes)) {
                return true;
            }
            if (y == from + 64) {
                first = code, firstAttributes = attributes;
            } else if (code != first || attributes != firstAttributes) {
                return false;
            }
        }
        return true;
    }

    // The script's enemies yet to come (5ffe's reader: its place at FFB1C8, what it waits on at FFB1CC; lines of 14
    // bytes: the camera it waits for, x, y, the kind of thing, which, how)
    uint32_t Line16(uint32_t at) {
        const uint8_t *p = Program(at);
        return static_cast<uint32_t>((p[0] << 8) | p[1]);
    }
    constexpr uint32_t kGhost = kEnemies; // (the slot it is made in, on the spare)
    void Make(uint32_t entry, bool first, bool add) {
        constexpr struct { uint32_t first, slots; } kPools[] = {{kEnemies, kEnemySlots}, {kWeapons, kWeaponSlots},
                                                               {kBosses, kBossSlots},    {kContainers, kContainerSlots},
                                                               {kItems, kItemSlots}};
        for (const auto &pool : kPools) {
            for (uint32_t n = 0; n < pool.slots; n++) {
                const uint32_t at = pool.first + n * kPlayerSize;
                if (first || at != kGhost) {
                    SetRam8(at + kActive, 0);
                }
            }
        }
        SetRam32(0xFFB1C8, 0x1E4); // (the script at an end: a word of FFFF)
        // (the players stay, or the game is over: stood at the far left, clear of the one being made)
        for (uint32_t n = 0; n < 2; n++) {
            SetRam16(kPlayer + n * kPlayerSize + kX, static_cast<uint16_t>(Ram16(kCameraX) + 48));
        }
        if (!first || !add) {
            return;
        }
        for (uint32_t i = 0; i < kPlayerSize; i++) {
            SetRam8(kGhost + i, 0);
        }
        // (as 61ba makes it)
        SetRam8(kGhost + kActive, 1);
        SetRam16(kGhost + kX, static_cast<uint16_t>(Ram16(kCameraX) + 300));
        SetRam16(kGhost + kY, static_cast<uint16_t>(Line16(entry + 4) & 0x7FFF));
        SetRam8(kGhost + 0x13, *Program(entry + 7));
        SetRam16(kGhost + 0x14, static_cast<uint16_t>(Line16(entry + 8)));
        SetRam8(kGhost + 0x36, *Program(entry + 10));
        SetRam8(kGhost + 0x62, *Program(entry + 11));
        const uint8_t how = *Program(entry + 12);
        SetRam8(kGhost + 0x60, how & 0x80 ? Ram8(0xFF80A9) : how);
    }
    bool Made(float &x, float &ground) {
        x = static_cast<float>(static_cast<int16_t>(Ram16(kGhost + kX)) - static_cast<int16_t>(Ram16(kCameraX)));
        ground = static_cast<float>(240 - static_cast<int16_t>(Ram16(kGhost + kZ)) + static_cast<int16_t>(Ram16(kCameraY)));
        return Ram8(kGhost + kActive) != 0 && Ram16(kGhost + 2) != 0; // (not yet run: a game held still)
    }
    void Ghosts(Hd2dScene &scene) {
        if ((Ram16(0x914000 + 32 + 2) & 0xF000) != 0xF000) { // (player 1's row)
            return; // (fading: a picture made now would stay dim)
        }
        uint32_t line = Ram32(0xFFB1C8);
        uint32_t waits = Ram16(0xFFB1CC);
        const int down = static_cast<int16_t>(Ram16(kCameraY));
        for (int n = 0; n < 64 && line >= 0x400 && line + 14 < ProgramSize(); n++) {
            const uint32_t when = Line16(line);
            if (when & 0x8000) {
                if (when != 0x8000) {
                    break;
                }
                waits = Line16(line + 2);
                line += 4;
                continue;
            }
            // (enemies the screen coming on waits for, placed past its edge: they stand there to be seen; one who
            // drops in or breaks through a door stays unseen)
            const int x = static_cast<int>(Line16(line + 2) & 0x7FFF);
            const int camera = static_cast<int16_t>(Ram16(kCameraX));
            if (waits == 2 && *Program(line + 6) == 2 && camera < static_cast<int>(when) && x >= camera + 400 && x >= static_cast<int>(when) + 360 && x >= scene.left && x < scene.right &&
                !*Program(line + 13)) {
                Hd2dGhost ghost;
                ghost.x = static_cast<float>(x);
                ghost.ground = static_cast<float>(240 - static_cast<int>(Line16(line + 4) & 0x7FFF) + down);
                ghost.entry = line;
                ghost.key = static_cast<uint64_t>(scene.place) << 40 | static_cast<uint64_t>(*Program(line + 7)) << 32 |
                            static_cast<uint64_t>(Line16(line + 8)) << 16 | static_cast<uint64_t>(*Program(line + 10)) << 8 |
                            *Program(line + 12);
                scene.ghosts.push_back(ghost);
            }
            line += 14;
        }
        scene.make = Make;
        scene.made = Made;
    }

    // The game draws an object only near its own screen (00322A: -48 to 432 across it). This picture shows more, so
    // after the frame's list (016638) its own routine for one object's picture (0168CC) is run for each one further
    // out, into a place that is put back after; the entries are kept for the picture. Nothing the game reads is left
    // changed: not the on-screen flag, the counts of sprites, or the registers
    std::vector<uint16_t> g_beyond;
    std::vector<std::pair<uint32_t, uint32_t>> g_starts; // (this pass: each object drawn, and where its sprites begin)
    std::vector<uint32_t> g_under; // (and those of them it draws after all the others)
    std::vector<Hd2dSprite> g_drawn[3];                  // (the last three passes' sprites, each with its object)
    int g_next = 0;
    // The listed sprites from `from` to `to`, `object`'s. What the game has in no place of its own (the scenery's set
    // of thirty, and the two by themselves) is nobody's: it stays where it is listed
    void Record(uint32_t object, uint32_t from, uint32_t to) {
        constexpr uint32_t kScenery = 0xFF9B28, kScenerySlots = 30, kAlone = 0xFFB1E8, kOther = 0xFFB228;
        if ((object >= kScenery && object < kScenery + kScenerySlots * kPlayerSize) || object == kAlone || object == kOther) {
            object = 0;
        }
        for (uint32_t at = from; at + 8 <= to && g_drawn[g_next].size() < 600; at += 8) {
            g_drawn[g_next].push_back({Ram16(at), Ram16(at + 2), Ram16(at + 6), object});
        }
    }
    bool Beyond(M68K &c) {
        static bool inside = false;
        if (inside) {
            return false;
        }
        inside = true;
        g_starts.clear();
        g_under.clear();
        Call(c, 0x016638);
        g_beyond.clear();
        g_drawn[g_next].clear();
        for (size_t i = 0; i < g_starts.size(); i++) { // (each object's sprites: from its start to the next one's)
            Record(g_starts[i].first, g_starts[i].second, i + 1 < g_starts.size() ? g_starts[i + 1].second : c.a[6]);
        }
        const uint16_t step = Ram16(kStep);
        if (FeatureOn("stage_tour") && step == 6) {
            // (every enemy and boss down to the last point: one hit and it is gone)
            constexpr struct { uint32_t first, slots; } kFoes[] = {{kEnemies, kEnemySlots}, {kBosses, kBossSlots}};
            for (const auto &pool : kFoes) {
                for (uint32_t n = 0; n < pool.slots; n++) {
                    const uint32_t o = pool.first + n * kPlayerSize;
                    if (Ram8(o + kActive) && static_cast<int16_t>(Ram16(o + 0x18)) > 0) {
                        SetRam16(o + 0x18, 0);
                    }
                }
            }
        }
        if (FeatureOn("hd2d") && (step == 6 || step == 0xE)) {
            constexpr struct { uint32_t first, slots; } kPools[] = {{kEnemies, kEnemySlots}, {kWeapons, kWeaponSlots},
                                                                   {kBosses, kBossSlots},    {kContainers, kContainerSlots},
                                                                   {kItems, kItemSlots}};
            constexpr uint32_t kScratch = 0x916800, kRoom = 0x400, kCounts = 0xFF8090;
            uint32_t d[8], a[8], kept[kRoom / 4];
            memcpy(d, c.d, sizeof(d));
            memcpy(a, c.a, sizeof(a));
            for (uint32_t i = 0; i < kRoom / 4; i++) {
                kept[i] = Ram32(kScratch + 4 * i);
            }
            const uint32_t counts = Ram32(kCounts);
            // (nor the time: the processor's count is put back, so the frame runs as it would have)
            const uint64_t cycles = c.cycles, budget = c.budget;
            c.budget = ~0ull;
            const int camera = static_cast<int16_t>(Ram16(kCameraX));
            for (const auto &pool : kPools) {
                for (uint32_t n = 0; n < pool.slots; n++) {
                    const uint32_t o = pool.first + n * kPlayerSize;
                    const int x = static_cast<int16_t>(Ram16(o + kX)) - camera;
                    if (!Ram8(o + kActive) || Ram8(o + 1) || (x >= -48 && x <= 432) || x < -272 || x > 656 || !Ram32(o + 0x24) ||
                        (Ram8(o + 0x40) & 0x80)) {
                        continue;
                    }
                    SetRam32(kCounts, 0x01000100); // (sprites left to give, as the frame starts with)
                    SetRam8(o + 1, 1);
                    c.a[0] = o;
                    c.a[6] = kScratch;
                    Call(c, 0x0168CC);
                    SetRam8(o + 1, 0);
                    Record(o, kScratch, std::min<uint32_t>(c.a[6], kScratch + kRoom));
                    for (uint32_t at = kScratch; at < c.a[6] && at < kScratch + kRoom && g_beyond.size() < 4 * 200; at += 2) {
                        g_beyond.push_back(Ram16(at));
                    }
                }
            }
            SetRam32(kCounts, counts);
            c.cycles = cycles;
            c.budget = budget;
            for (uint32_t i = 0; i < kRoom / 4; i++) {
                SetRam32(kScratch + 4 * i, kept[i]);
            }
            memcpy(c.d, d, sizeof(d));
            memcpy(c.a, a, sizeof(a));
        }
        g_next = (g_next + 1) % 3;
        inside = false;
        Return(c);
        return true;
    }

    void NextArea() { // (the game's own step to the next area)
        SetRam16(kStep, 8);
        SetRam16(kStep + 2, 0);
        SetRam16(kStep + 4, 0);
    }

    // The camera's stops (stage_view_start_data at 625f2, scroll2_area_limits_set_data at 6262c)
    void CameraStops(int place, int &from, int &to) {
        const auto word = [](uint32_t at) { return (Program(at)[0] << 8) | Program(at)[1]; };
        const int stage = place / 16, area = place % 16;
        from = word(0x62872 + word(0x62872 + 2 * stage) + 8 * area);
        int limit = word(0x6278e + word(0x6278e + 2 * stage) + 8 * area + 2);
        if (place == 0x02) { // (a stage routine raises it later on, at 3ece4: level 1's boss)
            limit = 0xB30;
        }
        to = std::max(limit, from) + 384;
    }

    // Whether map_collide lets a point be stood on: the shape's own routine (from its table at 7fa8), stepped through for
    // the few instructions they are made of, x in d3 and y in d4; the ways out answer 0 or less for free floor
    bool FreeFloor(int shape, int x, int y) {
        const auto word = [](uint32_t at) { return static_cast<uint16_t>((Program(at)[0] << 8) | Program(at)[1]); };
        uint32_t pc = 0x7FA8 + static_cast<int16_t>(word(0x7FA8 + 2 * shape));
        uint16_t d[8] = {};
        d[3] = static_cast<uint16_t>(x & 15), d[4] = static_cast<uint16_t>(y & 15);
        uint32_t a0 = 0;
        bool negative = false, zero = false;
        for (int steps = 0; steps < 100; steps++) {
            if (pc >= 0x7C0E && pc <= 0x7C24) {
                return pc == 0x7C0E || pc == 0x7C10 || pc == 0x7C24;
            }
            const uint16_t op = word(pc);
            pc += 2;
            const int r = op & 7, t = (op >> 9) & 7;
            const auto next = [&] {
                const uint16_t v = word(pc);
                pc += 2;
                return v;
            };
            const auto flags = [&](uint16_t v) { negative = v >> 15, zero = !v; };
            if ((op & 0xF1F8) == 0x3000) {
                flags(d[t] = d[r]);
            } else if ((op & 0xF1FF) == 0x303C) {
                flags(d[t] = next());
            } else if ((op & 0xFFF8) == 0x0240) {
                flags(d[r] &= next());
            } else if ((op & 0xFFF8) == 0x0440) {
                flags(d[r] -= next());
            } else if ((op & 0xFFF8) == 0x4640) {
                flags(d[r] = static_cast<uint16_t>(~d[r]));
            } else if ((op & 0xFFF8) == 0x4440) {
                flags(d[r] = static_cast<uint16_t>(-d[r]));
            } else if ((op & 0xFFF8) == 0x4240) {
                flags(d[r] = 0);
            } else if ((op & 0xF1F8) == 0x9040) {
                flags(d[t] -= d[r]);
            } else if ((op & 0xF1F8) == 0x5140) {
                flags(d[r] -= t ? t : 8);
            } else if ((op & 0xF1F8) == 0x5040) {
                flags(d[r] += t ? t : 8);
            } else if (op == 0x41FA) {
                a0 = pc + static_cast<int16_t>(word(pc));
                pc += 2;
            } else if ((op & 0xF1F8) == 0x1030) { // move.b (a0,dn.w),dm
                const uint16_t ext = next();
                const uint8_t v = *Program(a0 + static_cast<int16_t>(d[(ext >> 12) & 7]) + (ext & 0xFF));
                d[t] = static_cast<uint16_t>((d[t] & 0xFF00) | v);
                negative = v >> 7, zero = !v;
            } else if ((op & 0xF000) == 0x6000) {
                const int condition = (op >> 8) & 15;
                const uint32_t base = pc;
                int by = static_cast<int8_t>(op & 0xFF);
                if (!by) {
                    by = static_cast<int16_t>(next());
                }
                if (condition == 0 || (condition == 6 && !zero) || (condition == 7 && zero) ||
                    (condition == 10 && !negative) || (condition == 11 && negative)) {
                    pc = base + by;
                }
            } else {
                break;
            }
        }
        return false;
    }

    // The board's scenery changes (handler_type_01): each a block of tiles (its columns and rows at 1abbc, its tile and
    // attribute words column by column from 1aad0) laid where its handler stands (x, y and number, the board's test lists
    // at 63456, one a stage; level three's doors are 9, 10 and 11 of its third)
    bool ChangeTile(int number, int x, int line, uint16_t &code, uint16_t &attributes) {
        const auto word = [](uint32_t at) { return (Program(at)[0] << 8) | Program(at)[1]; };
        uint32_t at = 0x63456 + word(0x63456 + 2 * 2);
        for (int n = 0; n < 6 && word(at + 4) != number; n++) {
            at += 6;
        }
        if (word(at + 4) != number) {
            return false;
        }
        const int columns = word(0x1ABBC + 4 * number), rows = word(0x1ABBC + 4 * number + 2);
        const int column = (x >> 4) - (word(at) >> 4), row = ((line & 0x3FF) >> 4) - ((~word(at + 2) & 0x3FF) >> 4);
        if (column < 0 || column >= columns || row < 0 || row >= rows) {
            return false;
        }
        const uint32_t tile = 0x1AAD0 + word(0x1AAD0 + 2 * number) + 4 * (column * rows + row);
        code = static_cast<uint16_t>(word(tile) + 0x3000);
        attributes = static_cast<uint16_t>(word(tile + 2));
        return true;
    }

    // The farthest screen's map, as the game reads it (scroll3_map_addr, 62d1e): blocks of 8 x 8 tiles at 80000, in its
    // layer's own grid (FF848C: +14 the shape, +16 where)
    void FarTile(int x, int line, uint16_t &code, uint16_t &attributes) {
        const int from = static_cast<uint16_t>(~(static_cast<int16_t>(Ram16(0xFF8496)) + 0x180));
        const int y = from + ((line - from) & 2047);
        const uint8_t *p = Program(0x80000 + BlockIn(Ram16(0xFF84A0), Ram32(0xFF84A2), x, y) * 0x100 + (y & 0xE0) +
                                   ((x & 0xE0) >> 3));
        code = static_cast<uint16_t>(((p[0] << 8) | p[1]) + 0x980);
        attributes = static_cast<uint16_t>((p[2] << 8) | p[3]);
    }

    // The export's areas, each set up by the game's own loading routines and nothing played: its tasks are left where
    // they are, and only its scenery is run
    constexpr int kStageAreas[] = {3, 4, 3, 2, 1, 3, 1, 1}; // (each stage's)
    constexpr uint32_t kIdle = 0x0009CE;                // (a branch to itself, in the game's program)
    int g_loaded = 0, g_down = 0;                       // (the place loaded, and the camera's line it began at)

    void Run(M68K &c, uint32_t routine) {
        c.a[5] = 0xFF8000;
        Call(c, routine);
        c.pc = kIdle;
    }

    // The index-th area loaded: its place (stage * 16 + area), or -1 past the last
    int Load(M68K &c, int index) {
        int stage = 0;
        for (; stage < static_cast<int>(std::size(kStageAreas)) && index >= kStageAreas[stage]; stage++) {
            index -= kStageAreas[stage];
        }
        if (stage == static_cast<int>(std::size(kStageAreas))) {
            return -1;
        }
        g_loaded = stage * 16 + index;
        c.SetSR(0x2000);
        c.a[7] = 0xFF0F00;
        SetRam8(0xFF80BE, static_cast<uint8_t>(stage));
        SetRam8(0xFF80BF, static_cast<uint8_t>(index));
        SetRam16(kStep, 6);
        SetRam8(0xFF1010, 1);
        // (the screen reset, the stage's colours, its layers at the area's start, its objects cleared, its layers' order)
        for (const uint32_t routine : {0x0092F6u, 0x064504u, 0x06256Cu, 0x0095E0u, 0x002260u, 0x061D56u, 0x061D56u}) {
            Run(c, routine);
        }
        SetRam8(0xFF808C, 0); // (a fade was started, and its task will never run: scenery waits for none to be going)
        g_down = Ram16(kCameraY);
        return g_loaded;
    }

    // A frame of the loaded area's scenery, the frame-th: 0 to go on, 1 when the far screen shows what goes by (level
    // two's train), 2 when the area is ready to be taken
    int Settle(M68K &c, int frame) {
        constexpr int kTrain = 8, kSeen = 16, kReady = 239, kMost = 480; // (239: the lamp of level one's middle area lit as in the pictures)
        if (g_loaded == 0x13 && frame == kTrain) {
            c.a[0] = 0x914CA0; // (the crowd's colours once the camera is past 4800, on the way into the ring)
            c.a[1] = 0x01A6F8;
            Run(c, 0x004796);
            // (the far screen as far along as in the pictures, started over there)
            SetRam16(0xFF8492, 1021);
            SetRam8(0xFF848E, 0);
        }
        if (g_loaded == 0x10 && (frame == kTrain || frame == kSeen + 1)) { // (the far screen started over at the train, then back)
            static uint16_t back = 0;
            back = frame == kTrain ? Ram16(0xFF8492) : back;
            SetRam16(0xFF8492, frame == kTrain ? 4542 : back); // (4542: the cars as far in as in the pictures)
            SetRam8(0xFF848E, 0);
        }
        Run(c, 0x005676); // (the game's step without its enemies, bosses and items: the scenery's own)
        if (g_loaded == 0x10 && frame >= kSeen) { // (the layers' order as the train leaves it: the platform's far end not in front)
            SetRam16(0xFF806E, 0x138E);
        }
        if (g_loaded == 0x13) { // (the car's pictures were taken as the screen scrolled: their main screen 4 behind the map)
            SetRam16(0xFF802A, static_cast<uint16_t>(Ram16(kCameraX) - 4));
        }
        if (g_loaded == 0x31) { // (the lift on its way: as far as it has come in the pictures the hand marks are drawn on)
            SetRam16(0xFF802C, 29); // (the main screen's and the far screen's lines, as the step leaves them for the board)
            SetRam16(0xFF8496, 7);
        }
        if (g_loaded == 0x10 && frame == kSeen) {
            return 1;
        }
        return frame >= kReady && (Ram16(kCameraY) == g_down || frame >= kMost) ? 2 : 0; // (at rest: nothing shaking it)
    }

    bool Tour(std::string &place, bool next) {
        const uint16_t step = Ram16(kStep);
        if (!FeatureOn("stage_tour") || !Ram8(0xFF1010) || (step != 6 && step != 0xE)) {
            return false;
        }
        place = "stage " + std::to_string(Ram8(0xFF80BE)) + " area " + std::to_string(Ram8(0xFF80BF)) + " camera " +
                std::to_string(Ram16(0xFF8412)) + (step == 0xE ? " (bonus)" : "");
        if (next && step == 6) {
            NextArea();
        }
        return true;
    }

    bool Scene(Hd2dScene &scene) {
        for (const auto &frame : g_drawn) {
            scene.drawn.insert(scene.drawn.end(), frame.begin(), frame.end());
        }
        const uint16_t step = Ram16(kStep);
        if (!FeatureOn("hd2d")) {
            return false;
        }
        // Whatever is no game being played (the warning, the story, the title before and after a coin, the ranking): no
        // game task (slot 10 of the tasks at FF1000; the step and the in-game byte stay as a demonstration left them)
        if (!Ram8(0xFF1010)) {
            scene.flat = true;
            scene.place = -2;
            scene.wall = scene.standing = 224;
            scene.depth = 0;
            scene.outdoor = false;
            for (float &light : scene.ambient) {
                light = 1.0f;
            }
            scene.right = 384;
            return true;
        }
        // (nobody left playing: the game's continue scene, a picture of its own over the stage's screens)
        // (the Raging Demon's screen is the game's own: it takes the whole picture, stage and all)
        if ((step != 6 && step != 0xE) || Ram8(0xFFD3A8) || UltraScreenTaken()) {
            return false;
        }
        const int stage = Ram8(kStage), part = Ram8(kArea);
        Area area = {stage, part, 172, kDay}; // (an area with no look of its own yet, a bonus round)
        for (const Area &a : kAreas) {
            if (a.stage == stage && a.area == part) {
                area = a;
            }
        }
        const LookOf &look = kLooks[area.look];
        const int down = static_cast<int16_t>(Ram16(kCameraY));
        scene.camera = static_cast<int16_t>(Ram16(kCameraX));
        scene.place = stage * 16 + part;
        scene.wall = area.wall;
        scene.standing = area.wall + (look.night ? 35.0f : 14.0f);
        scene.night = look.night;
        for (const Side &w : kSides) {
            if (w.stage == stage && part >= w.first && part <= w.last &&
                (scene.whole || (w.inner > scene.camera - 400 && w.inner < scene.camera + 784))) {
                scene.sides.push_back({static_cast<float>(w.inner), static_cast<float>(w.outer), static_cast<float>(w.foot), static_cast<float>(w.run)});
            }
        }
        // (the pavement of level one, and the same at level six's start: its joints drawn slanted 2 a line, all alike)
        scene.shear = (stage == 0 && part != 1) || (stage == 5 && part == 0) ? 2.0f : 0.0f;
        if (stage == 5 && part) { // (the mansion's parts, each between its own doors: not the grid between them)
            scene.stop = part == 1 ? 5136 : 9984;
            scene.end = part == 1 ? 9840 : 13248;
        }
        if (stage == 1 && part == 0) { // (the tiled column stops above the turnstiles: its tiles on down behind them)
            scene.tiles = {{48, 128, 148, 170, 16}};
        }
        if ((stage == 1 || stage == 3) && part == 0) { // (nor left of the stage's start: nothing is there)
            scene.stop = 1;
        }
        // (level two's first two areas: the hand marks were drawn on pictures a passing train had shaken this far)
        scene.rise = stage == 1 && part == 0 ? 3 : stage == 1 && part == 1 ? 1 : 0;
        scene.passing = stage == 1 && part == 0; // (the train at the platform)
        if (stage == 6) {
            scene.body = 208; // (its body is on the farthest screen)
            scene.end = 392;  // (no further than the board's own screen on the right: past it the map is nothing)
            scene.bare = true;
        }
        if (stage == 3 && part == 0) { // (the works: the art has its fence's shadow)
            scene.bare = true;
        }
        if (stage == 2) { // (the West Side: one long street shared by its parts, the cage at its far end; each keeps to its own)
            scene.stop = part == 1 ? 3840 : part == 2 ? 1792 : 0;
            if (part == 1) { // (the cage stands alone, narrower than the view: black round it)
                scene.stop = 0;
            }
            scene.end = part == 0 ? 2256 : part == 2 ? 3840 : 0; // (part 0 ends in the second room, where Andore Jr. takes you to the cage)
        }
        if (stage == 0 && part) { // (the room's doorways: the near wall's plaster over their edges)
            scene.mends = {{1646, 1650, 68, 188, 1650}, {2190, 2194, 68, 188, 2189}};
        }
        if (stage == 7) { // (the red fence's left end: the post off its right end, its cap with it)
            scene.mends = {{0, 1, 96, 214, -76}, {1, 2, 96, 214, -77}, {2, 3, 96, 214, -78}, {3, 4, 96, 214, -79}};
        }
        scene.outdoor = look.outdoor;
        for (int i = 0; i < 3; i++) {
            scene.ambient[i] = look.light[i];
        }
        // (a higher wall leaves more floor: the same spread from its back to its front)
        scene.depth = look.night ? 0.43f : 52.0f / (224.0f - area.wall);
        constexpr uint32_t kThrown = 0xFFE000; // (ultra.cpp's: what each player has thrown)
        constexpr struct { uint32_t first, slots; } kPools[] = {{kPlayer, 2},           {kEnemies, kEnemySlots}, {kWeapons, kWeaponSlots},
                                                               {kBosses, kBossSlots},  {kContainers, kContainerSlots},
                                                               {kItems, kItemSlots},   {kThrown, 2}};
        for (const auto &pool : kPools) {
            for (uint32_t n = 0; n < pool.slots; n++) {
                const uint32_t o = pool.first + n * kPlayerSize;
                if (!Ram8(o + kActive)) {
                    continue;
                }
                const int y = static_cast<int16_t>(Ram16(o + kY)), x = static_cast<int16_t>(Ram16(o + kX));
                int z = static_cast<int16_t>(Ram16(o + kZ));
                // Where the game's depth is not where the stage in depth has them (the picture stays on its screen line)
                if (stage == 0 && part == 2) {
                    if (Ram8(o + kClass) == 0 && Ram8(o + 2) == 8 && x < 2416) {
                        z = 51; // (walking up out of the stairwell, the game's depth a placeholder: the depth arrived at)
                    } else if (Ram8(o + kClass) == 4 && z == 40 && x >= 3136 && y >= 48) {
                        z = 32; // (the boss sitting on the subway's front wall: with that wall, in front of it)
                    }
                }
                // Level two's ring: the game walks a player in on high and lets the depth down as they jump
                if (stage == 1 && part == 3 && Ram8(o + kClass) == 0 && Ram8(o + 2) == 8 && z >= 0x80) {
                    z -= Ram8(o + 0x91) ? 0x58 : 0x68; // (player_intro_s1_a3)
                }
                scene.actors.push_back({static_cast<float>(x), static_cast<float>(240 - z + down),
                                        static_cast<float>(y > z ? y - z : 0), Ram8(o + kClass), o,
                                        // (and a weapon or a pickup on the floor, under whoever lies or stands over it)
                                        ((pool.first == kWeapons || pool.first == kItems) && y <= z) ||
                                            std::find(g_under.begin(), g_under.end(), o) != g_under.end()});
            }
        }
        // the camera goes over after the players standing (both: the middle of them)
        float across = 0.0f;
        int playing = 0;
        for (uint32_t n = 0; n < 2; n++) {
            const uint32_t o = kPlayer + n * kPlayerSize;
            if (step == 6 && Ram8(o + kActive)) {
                across += static_cast<float>(static_cast<int16_t>(Ram16(o + kX)) - scene.camera - 192);
                playing++;
            }
        }
        scene.eye = playing ? std::clamp(across / static_cast<float>(playing), -192.0f, 192.0f) * 0.25f : 0.0f;
        for (const Lamps &l : kLamps) {
            for (int i = 0; l.stage == stage && l.area == part && i < l.count; i++) {
                const int x = l.first + i * l.apart;
                if (scene.whole || (x >= scene.camera - 200 && x <= scene.camera + 580)) {
                    scene.lights.push_back({static_cast<float>(x), static_cast<float>(l.y), static_cast<float>(l.rx),
                                            static_cast<float>(l.ry), l.r, l.g, l.b, l.floor});
                }
            }
        }
        // The street drawn past the screen from the stage's map, as far as the section goes either way
        scene.tile = Tile;
        const int kPast = scene.whole ? 0x2000 : 192;
        scene.left = scene.camera & ~15;
        while (scene.left > 0 && scene.left > scene.camera - kPast && !Filler(scene.left - 16)) {
            scene.left -= 16;
        }
        while (scene.whole && scene.left < scene.camera + 368 && Filler(scene.left)) { // (the view at the map's start: blank there)
            scene.left += 16;
        }
        scene.right = (scene.camera + 384) & ~15;
        while (scene.right < scene.camera + 384 + kPast && !Filler(scene.right)) {
            scene.right += 16;
        }
        // (the blank tile flipped about is blank still: the columns made of the one found beyond an end are past it too)
        const int from = static_cast<uint16_t>(~(static_cast<int16_t>(Ram16(kCameraY)) + 0x180));
        const auto blank = [&](int x, int end) {
            uint16_t want, code, attributes;
            if (!Tile(end, (from + 64) & 1023, want, attributes) || !Filler(end)) {
                return false;
            }
            for (int y = from + 64; y < from + 256; y += 16) {
                if (!Tile(x, y & 1023, code, attributes) || code != want) {
                    return false;
                }
            }
            return true;
        };
        while (scene.right - 16 > scene.camera + 384 && blank(scene.right - 16, scene.right)) {
            scene.right -= 16;
        }
        while (scene.left + 16 < scene.camera && blank(scene.left, scene.left - 16)) {
            scene.left += 16;
        }
        if (stage == 0 && part == 0 && scene.left < 96) { // (the slum's art begins there, past blank tiles of two kinds)
            scene.left = 96;
            // (the barbed fence drawn out to the edge, up to its pole; the rubble at its foot carries on as it is)
            scene.repeat = 96, scene.ground = 112;
            // (the barbed fence goes on into the distance: the bay round its third post from the end, cut off where the view ends)
            scene.bay[0] = 104, scene.bay[1] = 114, scene.bayPost = 108.0f, scene.bayHeight = 54.0f;
            scene.edgeHeight = 41.0f, scene.firstPost = 91.0f, scene.fade = 240.0f;
        }
        // In the ring, once every player has leapt in from the platform, the view keeps to the board's own left edge: the
        // tunnel they came by is not seen again
        static bool landed = false;
        bool all = false, any = false;
        for (uint32_t n = 0; stage == 1 && part == 3 && n < 2; n++) {
            const uint32_t player = kPlayer + n * kPlayerSize;
            if (Ram16(player) >> 8) {
                all = !any ? static_cast<int16_t>(Ram16(player + kX)) >= 4740 : all && static_cast<int16_t>(Ram16(player + kX)) >= 4740;
                any = true;
            }
        }
        landed = stage == 1 && part == 3 && (landed || (any && all));
        if (stage == 1 && part == 3 && (landed || scene.whole)) {
            scene.stop = 4608;
        }
        if (stage == 1 && part == 2) { // (the tunnel ends at the ring's blue pillar)
            scene.end = 4608;
        }
        if (stage == 1 && part == 3) { // (nor further right than the board ever goes: its camera stops at 4894)
            scene.end = 5278;
        }
        if (stage == 2 && part == 1) { // (the cage: its own columns, the rest black)
            scene.left = std::max(scene.left, 3840);
            scene.outdoor = false;
        }
        if (stage == 0 && part == 1) { // (the room ends at its walls)
            scene.closed = true;
            scene.left = std::max(scene.left, 1616);
            scene.right = std::min(scene.right, 2224);
        }
        if (stage == 0 && part == 2) { // (past the subway's stairs the map is blank)
            scene.right = std::min(scene.right, 3248);
        }
        // Each section keeps to its own columns, the stage viewer's (the first shown, and the end): the view is held at
        // them, and nothing past them is drawn. Not while the game walks on from one to the next, its camera outside
        // them. (The cage, the ring and the last stage have their own rules above)
        constexpr struct { int stage, area, first, last; } kShown[] = {
            {0, 0, 96, 1392},   {0, 1, 1616, 2224}, {0, 2, 2304, 3248}, {1, 0, 0, 1280},    {1, 1, 1280, 3680},
            {1, 2, 3840, 4608}, {2, 0, 0, 2256},    {2, 2, 1792, 3840}, {3, 0, 0, 3264},    {3, 1, 3328, 3712},
            {4, 0, 0, 9216},    {5, 0, 0, 1920},    {5, 1, 5136, 9840}, {5, 2, 9984, 13248}, {7, 0, 0, 1024},
        };
        for (const auto &w : kShown) {
            // (an export takes the layers to their ends: the bake holds its view by these columns itself, camera.js)
            if (w.stage != stage || w.area != part || scene.whole) {
                continue;
            }
            if (scene.camera >= w.first - 16) {
                scene.stop = std::max({scene.stop, w.first, 1});
                scene.left = std::max(scene.left, w.first);
            }
            if (scene.camera + 384 <= w.last + 16) {
                scene.end = scene.end ? std::min(scene.end, w.last) : w.last;
                scene.right = std::min(scene.right, w.last);
            }
        }
        scene.beyond = g_beyond;
        if (step == 6) {
            Ghosts(scene);
        }
        Cuts(scene, stage, part);
        return true;
    }
} // namespace

// (`list`: where the game's loop is in the draw list it takes the object from, A3; the last list's lies from FFD296 to FFD2D0)
void Hd2dDrawing(uint32_t object, uint32_t to, uint32_t list) {
    if ((list & 0xFFFF) >= 0xD296 && (list & 0xFFFF) < 0xD2D2) {
        g_under.push_back(object);
    }
    if (g_starts.size() < 200) {
        g_starts.emplace_back(object, to);
    }
}

} // namespace ffight

namespace ffight::family {
void RegisterHd2d(Game &g) {
    g.features.push_back({"hd2d", "Display", "HD-2D picture",
                          "The stages with depth, shadows and light. Drag with the mouse's button held to swing the camera; the wheel moves it back and forth, Shift and the wheel sets the depth, a middle click puts them back."});
    g.hd2d = ffight::Scene;
    g.hd2dSettle = ffight::Settle;
            g.hd2dCamera = ffight::CameraStops;
            g.hd2dFree = ffight::FreeFloor;
            g.hd2dChange = ffight::ChangeTile;
            g.hd2dLoad = ffight::Load;
            g.hd2dFarTile = ffight::FarTile;
    g.features.push_back({"stage_tour", "Display", "Stage tour",
                          "Walk the stages to look them over: every enemy drops in one hit, F8 writes a note with a picture, F10 goes to the next area."});
    g.tour = ffight::Tour;
    AddHook(0x016638, "Hd2dBeyond", ffight::Beyond);
}
} // namespace ffight::family

} // namespace cps2recomp
