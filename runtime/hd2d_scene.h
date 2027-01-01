// SPDX-License-Identifier: GPL-3.0-only
// What a game's sources say of the scene for the HD-2D picture (port/hd2d.h): where the fighters stand, where the
// camera is, and the stage's look. Places across are the camera's own (the screen's left edge is at `camera`).
#pragma once

#include <cstdint>
#include <array>
#include <vector>

namespace cps2recomp {

struct Hd2dActor {
    float x = 0;      // across the stage, as the camera counts
    float ground = 0; // the line of the screen they stand on (their shadow's)
    float height = 0; // how far above it they are
    int kind = 0;     // the object's class (0 a player, 2 an enemy, 4 a boss, ...)
    uint32_t object = 0; // the game's own for it (Hd2dSprite::object)
    bool under = false;  // the game draws it after all the others: what lies on the floor, under whoever is on it
};

// A sprite the game listed, and which of its objects it drew it for
struct Hd2dSprite {
    uint16_t x = 0, y = 0, attr = 0; // as listed (attr: the colours, and how many tiles across and down)
    uint32_t object = 0;             // 0: none that stands anywhere (what hangs over the stage, its pieces)
};

struct Hd2dLight {
    float x = 0, y = 0;     // across the stage, and down the screen
    float rx = 0, ry = 0;   // how far it reaches
    float r = 0, g = 0, b = 0;
    bool floor = false;     // lies on the floor (else on the wall)
};

// A thing painted into the street that stands out from the wall (a post, a can, a rail), traced by hand: a shape over
// the stage's picture, cut out and stood up where its foot is, as a layer of its own
struct Hd2dCut {
    enum Key { kAll, kGreen, kBlue, kYellow }; // which of the shape's pixels are the thing's
    int foot = 0;                              // the line of the screen it stands on
    int fill = 0;   // the gap it leaves: filled from so many columns on (again, while that is cut too), or 0: along its row
    Key key = kAll;
    std::vector<int> shape; // across the stage, down the screen, by turns
    int move = 0;           // the shape so many columns on (a stretch of the stage that comes again)
    float grow = 1.0f;      // drawn so much larger, about its foot's middle (to match another of the same)
    bool hung = false;      // (grown about its top instead: what hangs there)
};

// One the stage's script has yet to bring in, shown standing where it will: a picture only, the game knows nothing
// of it. `key`: the same for all who look alike; `entry`: the script's line for it
struct Hd2dGhost {
    float x = 0, ground = 0; // across the stage, as the camera counts; its feet, on the screen
    uint64_t key = 0;
    uint32_t entry = 0;
};

struct Hd2dScene {
    int camera = 0;
    int place = 0;             // which stage and area: the street kept is dropped when it changes
    float wall = 172;          // the line where the floor meets what stands behind it
    float standing = 186;      // the line that moves as the camera does
    float depth = 1;           // the parallax: 0 none, 1 as settled
    bool night = false;
    bool flat = false;                                    // no floor (a title screen): the picture whole, for the camera alone
    bool outdoor = true;                                  // under the sky (the street's drop shadow falls on what is behind)
    float ambient[3] = {1.20f, 1.17f, 1.10f};             // the light all over
    std::vector<Hd2dActor> actors;
    bool whole = false; // (asked before the scene is: the area from end to end, for the stage viewer)
    bool passing = false; // (something goes by on the farthest screen: an export keeps the fullest it saw of it)
    int rise = 0;       // (lines an export takes the area's picture above where the board rests it: hand marks drawn so)
    // Side walls drawn slanting down the floor, stood up along their foot: the columns of the stage where each foot
    // leaves the back wall and where it ends, `sideFoot` the line it leaves at and `sideRun` how far down it goes
    std::vector<std::array<float, 4>> sides;
    float shear = 0; // the slant of the floor's drawn joints, taken out before the floor is spread (columns a line)
    float eye = 0;   // how far across the camera goes over after the players, from the screen's middle
    // Past `left`: below line `ground`, `repeat` columns from the end are repeated
    int repeat = 0, ground = 0;
    // A receding fence goes on past `left`: the art's columns [bay[0], bay[1]), one post in them at `bayPost`, again and
    // again at their own proportions, as tall (from line `ground`) as `bayHeight` in the art. At `left` it stands
    // `edgeHeight` tall and shrinks away by e each `fade` columns; the first of its posts is at `firstPost`
    int bay[2] = {0, 0};
    float bayPost = 0.0f, bayHeight = 0.0f, edgeHeight = 0.0f, firstPost = 0.0f, fade = 0.0f;
    // Places where the art has one thing over the edge of another that the depth shows as a ledge: the columns
    // [0, 1) between the lines [2, 3) take the column [4] of their line
    std::vector<std::array<int, 5>> mends;
    // What the art leaves off behind a thing cut out: columns [0, 1) of lines [2, 3) repeat what is `4` lines above
    std::vector<std::array<int, 5>> tiles;
    int stop = 0, end = 0; // (... and no further right than `end`)
    int body = 0; // (a foot line: the farthest screen holds a thing standing on the street there, not a sky)
    bool bare = false;     // (the art draws the cut things' shadows itself: none projected)
    // the view comes no further left than this column of the stage (0: no such place)
    bool closed = false; // (walled in at both ends: no floor past them)
    std::vector<Hd2dSprite> drawn; // (the last few frames': the picture runs behind the game)
    std::vector<Hd2dLight> lights;
    std::vector<Hd2dCut> cuts;
    // The street past the screen's edges, from the stage's own map: the tile at stage column `x` and the layer's line
    // `y`, and where the section's art begins and ends (black beyond)
    bool (*tile)(int x, int y, uint16_t &code, uint16_t &attributes) = nullptr;
    int left = 0, right = 0;
    // The pictures of those past the screen's edges, which the game gives none: entries of its list (x, y, tile,
    // attributes), x signed
    std::vector<uint16_t> beyond;
    // The ghosts, and how their pictures are got: `make` writes one, alone, into the machine (a spare's: the game
    // then runs a few frames of it), and `made` says where it stands on the screen then
    std::vector<Hd2dGhost> ghosts;
    // (each of those frames, all else cleared away; `add` false: the same without it, to tell its tiles from the rest)
    void (*make)(uint32_t entry, bool first, bool add) = nullptr;
    bool (*made)(float &x, float &ground) = nullptr;
};

} // namespace cps2recomp
