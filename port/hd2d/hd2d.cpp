// SPDX-License-Identifier: GPL-3.0-only
#include "hd2d.h"

#include "../../machine/machine.h"
#include "../../runtime/game.h"
#include "../../runtime/spare.h"
#include "../../runtime/state.h"
#include "../png_write.h"
#include <filesystem>
#include <set>
#include <fstream>
#include <sstream>
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace port {
using cps2recomp::NativeVideo;
using cps2recomp::Video;
using cps2recomp::native_video::ObjectTile;
using cps2recomp::native_video::Raster;

namespace {
#include "shaders.inc"
    constexpr int W = 384, H = 224;

    SDL_GPUTexture *MakeTexture(SDL_GPUDevice *device, int width, int height, SDL_GPUTextureUsageFlags usage) {
        SDL_GPUTextureCreateInfo info = {};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = usage;
        info.width = static_cast<Uint32>(width);
        info.height = static_cast<Uint32>(height);
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        return SDL_CreateGPUTexture(device, &info);
    }
    // The street past the board's columns, from the stage's map (Hd2dScene::tile): the map's tile nearest where it
    // is asked, of those its 64 across hold
    struct {
        bool (*tile)(int x, int y, uint16_t &code, uint16_t &attributes) = nullptr;
        int camera = 0, ownLeft = 0;
        bool whole = false;
    } g_map;
    int g_mapTop = 0; // (the street map's line at the screen's first, of the last frame taken)
    bool MapTile(int which, int column, int row, int at, uint16_t &code, uint16_t &attributes) {
        if (which != 1 || !g_map.tile) {
            return false;
        }
        const int near = g_map.camera + at - g_map.ownLeft;
        // (exporting, the view is anywhere in the area: the tile is the one at that place, whatever the screen's memory holds)
        const int x = g_map.whole ? (near + 8) & ~15 : near + ((column * 16 - near + 512) & 1023) - 512;
        return g_map.tile(x, row * 16, code, attributes);
    }
    // The text layer without what the game builds scenery out of on it: level four's lift, its railing and floor, by their
    // palettes (the readouts use none of them)
    bool NoScenery(int which, int, int, int, uint16_t &code, uint16_t &attr) {
        const int palette = attr & 0x1F;
        if (which != 0 || !(palette == 2 || palette == 3 || palette == 4 || palette == 8 || palette == 31)) {
            return false;
        }
        code = 0x4420; // (the blank the game clears the layer with)
        attr = 0;
        return true;
    }

    // ... and only that scenery, without the readouts
    bool OnlyScenery(int which, int column, int row, int at, uint16_t &code, uint16_t &attr) {
        const int palette = attr & 0x1F;
        if (which != 0 || palette == 2 || palette == 3 || palette == 4 || palette == 8 || palette == 31) {
            return false;
        }
        code = 0x4420;
        attr = 0;
        return true;
    }

    // A door broken open: the map with the board's change laid on it; and one column of the far screen all the way across
    struct {
        bool (*under)(int x, int y, uint16_t &code, uint16_t &attributes) = nullptr; // (the stage's map)
        int number = 0, column = 0;
    } g_door;
    bool DoorTile(int x, int y, uint16_t &code, uint16_t &attributes) {
        return cps2recomp::TheGame().hd2dChange(g_door.number, x, y, code, attributes) || g_door.under(x, y, code, attributes);
    }
    bool PostTile(int which, int, int row, int, uint16_t &code, uint16_t &attributes) {
        if (which != 2) {
            return false;
        }
        cps2recomp::TheGame().hd2dFarTile(g_door.column, row * 32, code, attributes);
        return true;
    }

    // Level three's doors that break open: their columns, the line its far jamb stands on, the columns of the opening
    // (to `right` whole, from there to `end` only what is lit) and whether a post stands before them
    struct Door {
        int x0, x1, far, left, right, end;
        bool post;
        int place, change; // (the area it is broken through in; the board's scenery change that opens it)
    };
    constexpr Door kDoors[] = {{896, 1024, 160, 80, 128, 128, true, 0x20, 9}, {1632, 1760, 160, 80, 128, 128, true, 0x20, 10},
                               {2128, 2256, 176, 48, 87, 96, false, 0x22, 11}};

    // One layer of the frame by itself, `side` columns more on each side: its pixels solid, the rest clear
    void Alone(const NativeVideo::FrameData &frame, const Raster &raster, int layer, int side, std::vector<uint32_t> &drawn, uint32_t *out,
               int pitch, bool over = false, bool front = false, bool all = false) {
        NativeVideo::FrameData alone = frame;
        alone.raster = &raster;
        alone.options.side = side;
        alone.options.layerMask = 1u << layer;
        alone.options.markObjects = true;
        alone.options.markLayers = layer ? 1u << layer : 0;
        alone.options.markFront = front; // (the street's pixels that cover the fighters: their alpha one short of solid)
        alone.options.frontLevel = 0;
        alone.options.panelObject = nullptr;
        if (front) {
            alone.options.tile = MapTile;
            alone.options.tileAll = all;
        }
        const int width = W + 2 * side;
        drawn.assign(static_cast<size_t>(width) * H, 0);
        NativeVideo::DrawFrame(alone, drawn.data(), width);
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < width; x++) {
                const uint32_t p = drawn[static_cast<size_t>(y) * width + x];
                if (p & 0x80000000u) {
                    out[y * pitch + x] = front && (p & 0x40000000u) ? (p & 0x00FFFFFFu) | 0xFE000000u : p | 0xFF000000u;
                } else if (!over) {
                    out[y * pitch + x] = 0;
                }
            }
        }
    }
}

void Hd2d::Buffers() {
    m_skyPixels.assign(W * H, 0);
    m_streetPixels.assign(kColumns * H, 0);
    m_actorPixels.assign(static_cast<size_t>(W) * H * 16, 0);
    m_panelPixels.assign(W * H, 0);
    m_restPixels.assign(kColumns * H, 0);
    m_cutPixels.assign(static_cast<size_t>(kColumns) * H * kBands, 0);
}

bool Hd2d::Open(SDL_GPUDevice *device, std::string &error) {
    Close();
    m_device = device;
    constexpr SDL_GPUTextureUsageFlags kRead = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    m_actors = MakeTexture(device, W * 4, H * 4, kRead);
    m_panel = MakeTexture(device, W, H, kRead);
    m_rest = MakeTexture(device, kColumns, H, kRead);
    m_target = MakeTexture(device, kWidth, kHeight, SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    SDL_GPUTransferBufferCreateInfo upload = {};
    upload.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    upload.size = static_cast<Uint32>((W * H * 17 + kColumns * H) * 4);
    m_upload = SDL_CreateGPUTransferBuffer(device, &upload);
    if (!m_mesh.Open(device, k_hd2d_vert, sizeof(k_hd2d_vert), k_hd2d_frag, sizeof(k_hd2d_frag)) || !m_actors || !m_panel || !m_rest || !m_target ||
        !m_upload) {
        error = std::string("the HD-2D picture's GPU resources: ") + SDL_GetError();
        Close();
        return false;
    }
    Buffers();
    m_area = -1;
    return true;
}

void Hd2d::Close() {
    if (!m_device) {
        return;
    }
    m_mesh.Close();
    for (SDL_GPUTexture *texture : {m_actors, m_panel, m_rest, m_target}) {
        SDL_ReleaseGPUTexture(m_device, texture);
    }
    SDL_ReleaseGPUTransferBuffer(m_device, m_upload);
    m_actors = m_panel = m_rest = m_target = nullptr;
    m_upload = nullptr;
    m_device = nullptr;
}

void Hd2d::Drag(float dx, float dy) {
    m_yaw = std::clamp(m_yaw + dx * 0.0022f, -0.42f, 0.42f);
    m_pitch = std::clamp(m_pitch + dy * 0.0018f, -0.08f, 0.30f);
}

void Hd2d::Deepen(float steps) {
    m_depth = std::clamp(m_depth + steps * 0.1f, 0.0f, 2.0f);
}

void Hd2d::Retreat(float steps) {
    m_back = std::clamp(m_back + steps * 0.05f, 0.65f, 1.4f);
}

// A ghost's picture: it is made on a copy of the machine as it is, run a few frames, and its tiles drawn
void Hd2d::Picture(cps2recomp::Machine &machine, const cps2recomp::Hd2dScene &scene, const cps2recomp::Hd2dGhost &ghost) {
    std::vector<Pixel> &picture = m_ghosts[ghost.key];
    picture.clear();
    constexpr int kFrames = 6;
    std::vector<uint8_t> now;
    {
        cps2recomp::Archive ar(now, true);
        machine.Serialize(ar);
    }
    // (twice over: without it, then with it; what the second has and the first has not is it)
    std::vector<ObjectTile> others;
    for (const bool add : {false, true}) {
        cps2recomp::Spare spare;
        spare.state = now;
        for (int n = 0; n < kFrames; n++) {
            cps2recomp::RunSpare(machine, spare, [&](cps2recomp::Machine &) {
                scene.make(ghost.entry, n == 0, add);
            }, nullptr, [&](cps2recomp::Machine &m) {
                float x = 0, ground = 0;
                NativeVideo::FrameData frame;
                if (n != kFrames - 1 || !m.nativeVideo.LastFrame(frame)) {
                    return;
                }
                Raster only = *frame.raster;
                if (!add) {
                    only.KeepTiles([&](const ObjectTile &t) {
                        others.push_back(t);
                        return false;
                    });
                    return;
                }
                if (!scene.made(x, ground)) {
                    return;
                }
                only.KeepTiles([&](const ObjectTile &t) {
                    const float dx = static_cast<float>(t.x - Video::kFirstColumn + 8) - x, dy = static_cast<float>(t.y - Video::kFirstLine + 8) - ground;
                    return std::abs(dx) < 96 && dy > -160 && dy < 24 && std::none_of(others.begin(), others.end(), [&](const ObjectTile &o) {
                        return o.x == t.x && o.y == t.y && o.tile == t.tile && o.colour == t.colour;
                    });
                });
                std::vector<uint32_t> out(W * H, 0);
                Alone(frame, only, 0, 0, m_drawn, out.data(), W);
                for (int py = 0; py < H; py++) {
                    for (int px = 0; px < W; px++) {
                        if (out[py * W + px]) {
                            picture.push_back({static_cast<int16_t>(px - static_cast<int>(x)), static_cast<int16_t>(py - static_cast<int>(ground)),
                                               out[py * W + px]});
                        }
                    }
                }
            });
        }
    }
    if (picture.empty()) { // (tried again in a while)
        m_ghosts.erase(ghost.key);
        m_retry = 60;
    }
}

namespace {

// Where the picture past a section's end takes a column of its wall from: false, nowhere
bool Continued(const cps2recomp::Hd2dScene &scene, int stage, int y, int &column) {
    if (stage < scene.left && scene.repeat) {
        column = scene.left + ((stage - scene.left) % scene.repeat + scene.repeat) % scene.repeat;
        return y >= scene.ground;
    }
    column = 2 * (stage < scene.left ? scene.left : scene.right) - 1 - stage;
    return scene.outdoor;
}

// A cut-out drawn larger than it was taken (hd2d_scene.h), in its layer: the whole of its shape's box, about the same
// place whatever of it is in the picture
void Grow(uint32_t *layer, int width, int origin, const cps2recomp::Hd2dCut &c) {
    int left = c.shape[0], right = c.shape[0], top = c.shape[1], bottom = c.shape[1];
    for (size_t i = 0; i < c.shape.size(); i += 2) {
        left = std::min(left, c.shape[i]), right = std::max(right, c.shape[i]);
        top = std::min(top, c.shape[i + 1]), bottom = std::max(bottom, c.shape[i + 1]);
    }
    left += c.move - origin, right += c.move - origin, top = std::max(0, top), bottom = std::min(H, bottom);
    std::vector<uint32_t> was(static_cast<size_t>(width) * H, 0);
    for (int y = top; y < bottom; y++) {
        for (int x = std::max(0, left); x < std::min(width, right); x++) {
            uint32_t &p = layer[static_cast<size_t>(y) * width + x];
            was[static_cast<size_t>(y) * width + x] = p;
            p = 0;
        }
    }
    const float middle = (left + right) * 0.5f, by = c.grow;
    const int first = c.hung ? top : std::max(0, static_cast<int>(bottom - (bottom - top) * by));
    const int last = c.hung ? std::min(H, static_cast<int>(top + (bottom - top) * by)) : bottom;
    for (int y = first; y < last; y++) {
        const int line = c.hung ? top + static_cast<int>((y - top + 0.5f) / by) : bottom - static_cast<int>((bottom - y - 0.5f) / by) - 1;
        for (int x = std::max(0, static_cast<int>(middle + (left - middle) * by)); x < std::min<int>(width, middle + (right - middle) * by); x++) {
            const int across = static_cast<int>(middle + (x + 0.5f - middle) / by);
            if (line >= top && line < bottom && across >= 0 && across < width) {
                const uint32_t p = was[static_cast<size_t>(line) * width + across];
                if (p) {
                    layer[static_cast<size_t>(y) * width + x] = p;
                }
            }
        }
    }
}

// The art's small overlaps put right (hd2d_scene.h); what is over the fighters and what is not stays
void Mend(uint32_t *pixels, int width, int origin, const cps2recomp::Hd2dScene &scene) {
    for (const auto &m : scene.mends) {
        const bool whole = m[4] < 0; // (less than 0: the column's own marks too, as a post set where there was none)
        const int from = std::abs(m[4]) - origin;
        for (int y = m[2]; from >= 0 && from < width && y < m[3]; y++) {
            uint32_t *const row = pixels + static_cast<size_t>(y) * width;
            for (int x = std::max(0, m[0] - origin); x < std::min(width, m[1] - origin); x++) {
                row[x] = whole ? row[from] : (row[from] & 0x00FFFFFFu) | (row[x] & 0xFF000000u);
            }
        }
    }
}

// A receding fence carried on past the section's left end (hd2d_scene.h, bay), behind what is there
void GoOn(uint32_t *pixels, int width, int origin, const cps2recomp::Hd2dScene &scene) {
    const float wide = static_cast<float>(scene.bay[1] - scene.bay[0]);
    if (wide <= 0.0f) {
        return;
    }
    const float least = scene.edgeHeight / scene.bayHeight;
    for (int x = 0; x < width && x + origin < scene.left; x++) {
        // (how large it is drawn here, and how many of its own columns that is from the first post: the sum of 1/size)
        const auto grown = [&](float column) { return std::exp((scene.left - column) / scene.fade); };
        const float column = x + origin + 0.5f, size = least / grown(column);
        const float along = scene.bayPost - scene.bay[0] - (grown(column) - grown(scene.firstPost)) * scene.fade / least;
        const float in = along - std::floor(along / wide) * wide;
        const int from = scene.bay[0] + static_cast<int>(in) - origin;
        for (int y = 0; from >= 0 && from < width && y < scene.ground; y++) {
            const int line = scene.ground + static_cast<int>(std::floor((y - scene.ground + 0.5f) / size));
            uint32_t &p = pixels[static_cast<size_t>(y) * width + x];
            if (!p && line >= 0) {
                p = pixels[static_cast<size_t>(line) * width + from];
            }
        }
    }
}

// The floor goes on where the section has none left to draw: the columns bare of it repeat the floor beside them, a
// whole number of its own repeats away, so its joints keep their slant (beside an upright part, the floor clear of it).
// Returns the repeat
int FillFloor(uint32_t *pixels, int width, int origin, float wall, const std::vector<std::array<float, 4>> &sides) {
    const int top = std::max(0, static_cast<int>(wall));
    std::vector<uint8_t> bare(static_cast<size_t>(width), 1);
    for (int x = 0; x < width; x++) {
        for (int y = top + 8; y < H; y++) {
            const uint32_t p = pixels[static_cast<size_t>(y) * width + x];
            if (p && p != 0xFF000000u) {
                bare[x] = 0;
                break;
            }
        }
    }
    int found = 64;
    for (int a = 0; a < width; a++) {
        if (!bare[a]) {
            continue;
        }
        int b = a;
        while (b < width && bare[b]) {
            b++;
        }
        if (a == 0 && b == width) {
            break;
        }
        const bool right = a > 0; // (the floor is on the bare columns' left)
        int about = right ? a : b;
        for (bool again = true; again;) {
            again = false;
            for (const auto &s : sides) {
                if (s[2] >= 1000) { // (ropes, not a wall)
                    continue;
                }
                const int from = static_cast<int>(std::min(s[0], s[1])) - origin, to = static_cast<int>(std::max(s[0], s[1])) - origin;
                if (right && from < about && to >= about - 32) {
                    about = from, again = true;
                } else if (!right && to > about && from <= about + 32) {
                    about = to, again = true;
                }
            }
        }
        // the shift that puts the floor beside the end on itself best
        int period = 64, least = 1 << 30;
        for (int shift = 16; shift <= 256; shift += 16) {
            const int first = right ? about - shift - 128 : about;
            if (first < 0 || first + 128 + shift > width) {
                continue;
            }
            int off = 0;
            for (int x = first; x < first + 128; x++) {
                for (int y = top + 8; y < H; y++) {
                    off += pixels[static_cast<size_t>(y) * width + x] != pixels[static_cast<size_t>(y) * width + x + shift];
                }
            }
            if (off + 64 < least) { // (a longer repeat only when it is clearly better)
                least = off, period = shift;
            }
        }
        found = period;
        for (int x = a; x < b; x++) {
            const int from = right ? x - ((x - about) / period + 1) * period : x + ((about - x - 1) / period + 1) * period;
            if (from < 0 || from >= width || bare[from]) {
                continue;
            }
            for (int y = top; y < H; y++) {
                pixels[static_cast<size_t>(y) * width + x] = pixels[static_cast<size_t>(y) * width + from];
            }
        }
        a = b - 1;
    }
    return found;
}

} // namespace

bool Hd2d::Take(cps2recomp::Machine &machine) {
    static cps2recomp::Hd2dScene scene;
    scene = {};
    scene.whole = m_exporting;
    const cps2recomp::Game &game = cps2recomp::TheGame();
    NativeVideo::FrameData frame;
    if (!game.hd2d || !game.hd2d(scene)) {
        return false;
    }
    if (!m_exporting && (scene.flat || !m_mesh.Load(scene.place) || !m_mesh.Covers(scene.camera))) { // (no recording of it: the game's own picture)
        return false;
    }
    if (m_exporting) { // (the stage alone: nobody on it)
        scene.actors.clear();
        scene.ghosts.clear();
        scene.beyond.clear();
    }
    m_retry -= m_retry > 0;
    for (const cps2recomp::Hd2dGhost &ghost : scene.ghosts) {
        if (!m_retry && !m_ghosts.count(ghost.key)) {
            Picture(machine, scene, ghost);
            break; // (one a frame)
        }
    }
    if (!machine.nativeVideo.ShownFrame(frame) || frame.options.side) {
        return false;
    }
    if (scene.place != m_area) {
        m_area = scene.place;
        m_room.clear();
        m_roomStart = 0;
        m_offset = 0;
        m_lastCamera = scene.camera - 1;
    }
    // Where the street screen really is: the game's camera runs ahead of the picture while it scrolls
    const int mapX = Video::kFirstColumn - frame.options.scroll[1] + frame.layers[100].scroll[1][0];
    const int behind = ((mapX - scene.camera + 512) & 1023) - 512;
    if (scene.camera == m_lastCamera) {
        m_offset = behind;
    }
    m_lastCamera = scene.camera;
    int lag = behind - m_offset;
    if (std::abs(lag) > 32) {
        lag = 0;
        m_offset = behind;
    }
    const int camera = m_exporting ? m_viewCamera : scene.camera + lag;
    m_last = scene;
    const Raster &raster = *frame.raster;
    static std::vector<cps2recomp::native_video::Layers> lines;
    if (m_exporting) { // (the street layer scrolled to the view asked, so that the map is read where it is looked at)
        lines.assign(frame.layers, frame.layers + H);
        for (cps2recomp::native_video::Layers &line : lines) {
            line.scroll[1][0] = static_cast<uint16_t>(line.scroll[1][0] + camera - scene.camera);
            for (auto &screen : line.scroll) {
                screen[1] = static_cast<uint16_t>(screen[1] - scene.rise);
            }
        }
        frame.layers = lines.data();
    }
    g_mapTop = (frame.layers[100].scroll[1][1] + Video::kFirstLine) & 1023;
    if (scene.flat) {
        std::fill(m_skyPixels.begin(), m_skyPixels.end(), 0);
    } else {
        Alone(frame, raster, 3, 0, m_drawn, m_skyPixels.data(), W);
    }
    // the street, past the screen's edges too: black beyond the section's ends
    g_map = {scene.tile, camera, kSide + frame.options.scroll[1], m_exporting};
    std::fill(m_streetPixels.begin(), m_streetPixels.end(), 0);
    if (scene.flat) {
        // (a flat screen is the picture as the game composes it, its own layers in its own order, all with the camera)
        m_drawn.assign(static_cast<size_t>(W) * H, 0);
        NativeVideo::DrawFrame(frame, m_drawn.data(), W);
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                m_streetPixels[static_cast<size_t>(y) * kColumns + kSide + x] = m_drawn[static_cast<size_t>(y) * W + x] | 0xFF000000u;
            }
        }
    } else {
        Alone(frame, raster, 2, kSide, m_drawn, m_streetPixels.data(), kColumns, false, true);
    }
    if (!m_exporting) {
    }
    // Past the section's ends: out of doors its ground and walls go on, turned back on themselves; else black
    for (int x = 0; x < kColumns; x++) {
        const int stage = camera + x - kSide;
        if (m_exporting || (x >= kSide && x < kSide + W) || (stage >= scene.left && stage < scene.right)) {
            continue;
        }
        for (int y = 0; y < H; y++) {
            int column;
            uint32_t p = 0xFF000000u;
            if (y < scene.wall) {
                const bool found = Continued(scene, stage, y, column);
                const int at = column - camera + kSide;
                if (found && at >= 0 && at < kColumns && column >= scene.left && column < scene.right) {
                    p = m_streetPixels[static_cast<size_t>(y) * kColumns + at];
                } else if (stage < scene.left && scene.repeat) {
                    p = 0; // (above the ground: the drawn out wall's, below)
                } else if (!scene.outdoor) { // (the far layer goes on where the end lets it through: a crowd)
                    const int end = (stage < scene.left ? scene.left + 40 : scene.right - 5) - camera + kSide;
                    if (end >= 0 && end < kColumns && !m_streetPixels[static_cast<size_t>(scene.wall / 2) * kColumns + end]) {
                        p = 0;
                    }
                }
            }
            m_streetPixels[static_cast<size_t>(y) * kColumns + x] = p;
        }
    }

    if (!m_exporting) {
        GoOn(m_streetPixels.data(), kColumns, camera - kSide, scene);
    }

    // What the game has changed in its stage since the recording (a door gone as its enemies come out, a thing broken):
    // where the screen's memory and the stage's map draw the board's columns differently
    m_changes.clear();
    if (!scene.flat && !m_exporting && scene.tile) {
        static std::vector<uint32_t> live, map, over;
        // (the far screen ordered in front of the street is no sky: the train that pulls in at level two's platform)
        const uint16_t control = frame.layers[100].layerControl;
        int street = -1, far = -1;
        for (int n = 0; n < 4; n++) {
            const unsigned layer = (control >> (6 + 2 * n)) & 3u;
            street = layer == 2 ? n : street;
            far = layer == 3 ? n : far;
        }
        over.assign(static_cast<size_t>(kColumns) * H, 0);
        if (street >= 0 && far > street) {
            Alone(frame, raster, 3, kSide, m_drawn, over.data(), kColumns);
            for (size_t y = 0; y < static_cast<size_t>(H); y++) { // (and before whatever is cut out of the street)
                for (size_t x = kSide; x < static_cast<size_t>(kSide + W); x++) {
                    const uint32_t p = over[y * kColumns + x];
                    m_streetPixels[y * kColumns + x] = p >> 24 ? p | 0xFF000000u : m_streetPixels[y * kColumns + x];
                }
            }
        }
        live.assign(static_cast<size_t>(kColumns) * H, 0);
        map = live;
        Alone(frame, raster, 2, kSide, m_drawn, live.data(), kColumns);
        const bool whole = g_map.whole;
        g_map.whole = true;
        Alone(frame, raster, 2, kSide, m_drawn, map.data(), kColumns, false, true, true);
        g_map.whole = whole;
        for (int y = 0; y < H; y++) {
            for (int x = kSide; x < kSide + W; x++) {
                const size_t at = static_cast<size_t>(y) * kColumns + x;
                if (over[at] >> 24) {
                    m_changes.push_back({camera - kSide + x, y, over[at] | 0xFF000000u});
                } else if ((live[at] >> 24) && (live[at] & 0xFFFFFF) != (map[at] & 0xFFFFFF)) {
                    m_changes.push_back({camera - kSide + x, y, live[at] | 0xFF000000u});
                }
            }
        }
    }

    // The things cut out of the street: each into the layer of its depth, its place in the street filled in. The stage's
    // own (scene.cuts, traced), and what the game draws over the fighters and stands narrow: posts, signs, pillars
    static std::vector<uint32_t> before;
    static std::vector<uint8_t> taken;
    // A closed room's far screen goes on from its side walls (which turn where they meet the back of it). Scrolling on
    // its own it would slip from them as the view moves, so it stands on the back wall: the far screen from the left
    // corner to the middle, mirrored from there to the right corner
    if (!scene.flat && scene.closed) {
        const auto empty = [&](int x) {
            for (int y = H / 4; y < H * 3 / 4; y++) {
                if (m_skyPixels[static_cast<size_t>(y) * W + x]) {
                    return false;
                }
            }
            return true;
        };
        int start = 0;
        while (start < W / 2 && empty(start)) {
            start++;
        }
        if (start < W / 2 && (m_room.empty() || start >= m_roomStart)) {
            m_room = m_skyPixels;
            m_roomStart = start;
        }
        float left = 1.0e9f, right = -1.0e9f;
        for (const auto &s : scene.sides) {
            if (s[2] < 1000) {
                (s[0] < s[1] ? right : left) = s[0]; // (the inner ends: the back corners)
            }
        }
        for (int x = 0; !m_room.empty() && x < kColumns; x++) {
            const int stage = camera + x - kSide;
            const int in = std::min(stage - static_cast<int>(left), static_cast<int>(right) - 1 - stage);
            for (int y = 0; in >= 0 && m_roomStart + in < W && y < scene.wall; y++) {
                uint32_t &p = m_streetPixels[static_cast<size_t>(y) * kColumns + x];
                if (!p) {
                    p = m_room[static_cast<size_t>(y) * W + m_roomStart + in];
                }
            }
        }
    }
    Mend(m_streetPixels.data(), kColumns, camera - kSide, scene); // (in every view: what is cut out is taken from this)
    before = m_streetPixels;
    m_raw = before;
    taken.assign(static_cast<size_t>(kColumns) * H, 0);
    struct Cut {
        int x, y, fill, foot;
        bool clear = false; // (nothing fills its place: the far layer shows)
        int source = -1;    // (hidden in the art: taken from there, the street left as it is)
    };
    std::vector<Cut> gaps;
    for (const cps2recomp::Hd2dCut &c : scene.cuts) {
        const size_t points = c.shape.size() / 2;
        const int shift = c.move - camera + kSide;
        for (int y = 0; y < H; y++) {
            // (where the shape's edges cross the middle of this line)
            std::vector<float> at;
            for (size_t i = 0; i < points; i++) {
                const float x0 = static_cast<float>(c.shape[i * 2]), y0 = static_cast<float>(c.shape[i * 2 + 1]);
                const float x1 = static_cast<float>(c.shape[(i + 1) % points * 2]), y1 = static_cast<float>(c.shape[(i + 1) % points * 2 + 1]);
                const float line = static_cast<float>(y) + 0.5f;
                if ((y0 <= line) != (y1 <= line)) {
                    at.push_back(x0 + (line - y0) / (y1 - y0) * (x1 - x0));
                }
            }
            std::sort(at.begin(), at.end());
            for (size_t i = 0; i + 1 < at.size(); i += 2) {
                const int from = std::max(0, static_cast<int>(std::lround(at[i])) + shift);
                const int to = std::min(kColumns, static_cast<int>(std::lround(at[i + 1])) + shift);
                for (int x = from; x < to; x++) {
                    const size_t here = static_cast<size_t>(y) * kColumns + x;
                    const uint32_t p = before[here];
                    const int r = p & 255, g = (p >> 8) & 255, b = (p >> 16) & 255;
                    const bool its = c.key == cps2recomp::Hd2dCut::kGreen    ? g > r + 15 && g > b + 15
                                     : c.key == cps2recomp::Hd2dCut::kBlue   ? b > r + 12
                                     : c.key == cps2recomp::Hd2dCut::kYellow ? r > b + 30 && g > b + 20
                                                                             : true;
                    if (!p || !its || taken[here]) {
                        continue;
                    }
                    taken[here] = 1;
                    gaps.push_back({x, y, c.fill, c.foot, c.fill == 9999});
                }
            }
        }
    }
    {
        static std::vector<uint8_t> met;
        static std::vector<int> piece;
        met = taken;
        const auto over = [&](int i) { return (before[i] >> 24) == 0xFE; };
        for (int first = 0; first < kColumns * H; first++) {
            if (met[first] || !over(first)) {
                continue;
            }
            met[first] = 1;
            piece.assign(1, first);
            int left = kColumns, right = 0, top = H, bottom = 0;
            for (size_t n = 0; n < piece.size(); n++) {
                const int x = piece[n] % kColumns, y = piece[n] / kColumns;
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
                for (int dy = -1; dy <= 1; dy++) {
                    for (int dx = -1; dx <= 1; dx++) {
                        const int nx = x + dx, ny = y + dy, next = ny * kColumns + nx;
                        if (nx >= 0 && nx < kColumns && ny >= 0 && ny < H && !met[next] && over(next)) {
                            met[next] = 1;
                            piece.push_back(next);
                        }
                    }
                }
            }
            // Upright: what is narrow and tall, and a low railing along the front edge. The rest (floor, ropes, a
            // whole doorway) stays where it is, and covers the fighters there
            const bool post = right - left < 96 && bottom - top >= 48 && bottom >= scene.wall + 6;
            const bool railing = bottom >= H - 2 && top >= H - 48;
            bool stood = false; // (what a wall stood up along its foot holds stays on it)
            for (const auto &s : scene.sides) {
                if (s[2] >= 1000) {
                    continue;
                }
                const int from = static_cast<int>(std::min(s[0], s[1])) - camera + kSide, to = static_cast<int>(std::max(s[0], s[1])) - camera + kSide;
                stood = stood || (left >= from - 8 && right <= to + 8);
            }
            if ((!post && !railing) || stood) {
                continue;
            }
            const int foot = std::min(H, (bottom + 8) / 8 * 8);
            for (const int i : piece) {
                taken[i] = 1;
                gaps.push_back({i % kColumns, i / kColumns, 0, foot});
            }
        }
    }
    // Ropes standing along a slanted foot (hd2d_scene.h): their green, from the post's edge (the inner end, at the back wall's own width), into a layer
    // of their own, which the shader stands up
    for (const auto &s : scene.sides) {
        if (s[2] < 1000 || s[2] >= 2000) {
            continue;
        }
        const int inner = static_cast<int>(s[0]), outer = static_cast<int>(s[1]), way = outer > inner ? 1 : -1;
        for (int c = inner; c != outer + 8 * way; c += way) { // (a little past the corner: none is left lying)
            const int x = c - camera + kSide;
            for (int y = 0; x >= 0 && x < kColumns && y < H; y++) {
                const size_t here = static_cast<size_t>(y) * kColumns + x;
                const uint32_t p = before[here];
                const int r = p & 255, g = (p >> 8) & 255, b = (p >> 16) & 255;
                if (p && g > r + 15 && g > b + 15) {
                    for (int line = std::max(0, y - 1); line <= std::min(H - 1, y + 1); line++) { // (with its dull edges)
                        const size_t at = static_cast<size_t>(line) * kColumns + x;
                        if (!taken[at] && (line == y || (before[at] & 0xFFFFFF) == 0x445555)) {
                            taken[at] = 1;
                            gaps.push_back({x, line, 0, kRopes, true});
                        }
                    }
                }
            }
        }
        // Where the front ropes cross them the art has gaps: each rope carried on as it runs, 2 lines down in 3
        // columns, what is over it there staying in front
        std::vector<int> from(static_cast<size_t>(kColumns) * H, -1);
        for (int c = inner; c != outer; c += way) {
            const int x = c - camera + kSide, before_ = x - 3 * way;
            for (int y = 2; x >= 0 && x < kColumns && before_ >= 0 && before_ < kColumns && y < H; y++) {
                const size_t here = static_cast<size_t>(y) * kColumns + x, back = static_cast<size_t>(y - 2) * kColumns + before_;
                const int source = from[back] >= 0 ? from[back] : taken[back] ? static_cast<int>(back) : -1;
                if (source >= 0 && !taken[here] && before[here] && before[here] != 0xFF000000u) {
                    from[here] = source;
                    m_streetPixels[here] = (m_streetPixels[here] & 0x00FFFFFFu) | 0xFE000000u;
                    gaps.push_back({x, y, 0, kRopes, false, source});
                }
            }
        }
    }
    for (const auto &t : scene.tiles) {
        for (int y = std::max(t[4], t[2]); y < std::min(H, t[3]); y++) {
            for (int x = std::max(0, t[0] - camera + kSide); x < std::min(kColumns, t[1] - camera + kSide); x++) {
                uint32_t *const column = &m_streetPixels[x];
                column[static_cast<size_t>(y) * kColumns] = column[static_cast<size_t>(y - t[4]) * kColumns];
            }
        }
    }
    std::vector<float> feet;
    for (const Cut &cut : gaps) {
        if (std::find(feet.begin(), feet.end(), static_cast<float>(cut.foot)) == feet.end() && feet.size() < kBands) {
            feet.push_back(static_cast<float>(cut.foot));
        }
    }
    std::sort(feet.begin(), feet.end());
    std::fill(m_cutPixels.begin(), m_cutPixels.end(), 0);
    for (const Cut &cut : gaps) { // (past the layers there are: the one nearest in depth)
        size_t band = 0;
        for (size_t i = 1; i < feet.size(); i++) {
            if (std::abs(feet[i] - cut.foot) < std::abs(feet[band] - cut.foot)) {
                band = i;
            }
        }
        const size_t here = static_cast<size_t>(cut.y) * kColumns + cut.x;
        m_cutPixels[band * H * kColumns + here] = before[cut.source >= 0 ? static_cast<size_t>(cut.source) : here];
    }
    // (the export grows them once its views are together)
    for (const cps2recomp::Hd2dCut &c : scene.cuts) {
        for (size_t band = 0; !m_exporting && c.grow != 1.0f && band < feet.size(); band++) {
            if (feet[band] == static_cast<float>(c.foot)) {
                Grow(&m_cutPixels[band * H * kColumns], kColumns, camera - kSide, c);
            }
        }
    }
    // A thing the game draws on the farthest screen but that stands on the street (hd2d_scene.h, body): onto its card,
    // over what of it is painted on the street
    for (size_t band = 0; scene.body && band < feet.size(); band++) {
        if (feet[band] != static_cast<float>(scene.body)) {
            continue;
        }
        uint32_t *card = &m_cutPixels[band * H * kColumns];
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                const uint32_t p = m_skyPixels[static_cast<size_t>(y) * W + x];
                const int column = x + scene.camera - camera + kSide;
                if (p && column >= 0 && column < kColumns) {
                    card[static_cast<size_t>(y) * kColumns + column] = p;
                }
            }
        }
        std::fill(m_skyPixels.begin(), m_skyPixels.end(), 0);
    }
    for (const Cut &gap : gaps) {
        const size_t row = static_cast<size_t>(gap.y) * kColumns;
        if (gap.source >= 0) {
            continue;
        }
        if (gap.clear) {
            m_streetPixels[row + gap.x] = 0;
            continue;
        }
        int from = -1;
        // (from the section's own columns: past its ends there is no art to fill from), the other way if none
        for (int way = 1; from < 0 && gap.fill && way >= -1; way -= 2) {
            for (int x = gap.x + way * gap.fill; x >= 0 && x < kColumns; x += way * gap.fill) {
                const int stage = camera + x - kSide;
                if (!taken[row + x] && stage >= scene.left && stage < scene.right) {
                    from = x;
                    break;
                }
            }
        }
        for (int step = 1; from < 0 && step < kColumns; step++) {
            if (gap.x - step >= 0 && !taken[row + gap.x - step]) {
                from = gap.x - step;
            } else if (gap.x + step < kColumns && !taken[row + gap.x + step]) {
                from = gap.x + step;
            }
        }
        m_streetPixels[row + gap.x] = from < 0 ? 0 : before[row + from];
    }
    if (!scene.flat && !m_exporting && !scene.closed) { // (with the cut things gone; the export does it once its views are together)
        FillFloor(m_streetPixels.data(), kColumns, camera - kSide, scene.wall, scene.sides);
    }

    // The fighters: the objects' tiles, one object's after another's, each given to the fighter it is nearest
    // (with them, those the game drew no picture of for being past its screen: hd2d_scene.h, beyond)
    Raster all = raster;
    if (!scene.beyond.empty()) {
        static cps2recomp::native_video::ObjectList list;
        list = {};
        const size_t count = std::min<size_t>(scene.beyond.size(), 4 * 254);
        std::copy_n(scene.beyond.begin(), count, list.words);
        list.words[count + 3] = 0xFF00; // (the list's end)
        auto options = frame.options;
        options.signedCps1X = true;
        options.objectsTaken = nullptr;
        options.object = nullptr;
        options.hideObject = nullptr;
        Raster beyond = raster;
        beyond.Objects(list, options);
        all.Add(beyond);
    }
    const std::vector<ObjectTile> &tiles = all.Tiles();
    auto &actors = scene.actors;
    std::vector<int> owner(tiles.size(), -1);
    struct Group {
        size_t first, end;
        uint16_t colour;
        int left, top, right, bottom;
    };
    std::vector<Group> groups;
    for (size_t n = 0; n < tiles.size(); n++) {
        const int x = tiles[n].x - Video::kFirstColumn, y = tiles[n].y - Video::kFirstLine;
        Group *g = groups.empty() ? nullptr : &groups.back();
        if (g && g->colour == tiles[n].colour && x <= g->right + 3 && g->left <= x + 19 && y <= g->bottom + 3 && g->top <= y + 19) {
            g->end = n + 1;
            g->left = std::min(g->left, x);
            g->top = std::min(g->top, y);
            g->right = std::max(g->right, x + 16);
            g->bottom = std::max(g->bottom, y + 16);
        } else {
            groups.push_back({n, n + 1, tiles[n].colour, x, y, x + 16, y + 16});
        }
    }
    // Each tile's object as the game drew it, where its sprite is found: -2 where it is not
    std::vector<int> said(tiles.size(), -2);
    for (size_t n = 0; n < tiles.size(); n++) {
        for (const cps2recomp::Hd2dSprite &s : scene.drawn) {
            const unsigned dx = (tiles[n].x - s.x) & 0x1FF, dy = (tiles[n].y - s.y) & 0x1FF;
            if ((s.attr & 0x1F) * 16 != tiles[n].colour || dx >= 16u * ((s.attr >> 8 & 15) + 1) || dx % 16 || dy >= 16u * ((s.attr >> 12) + 1) || dy % 16) {
                continue;
            }
            if (!s.object) {
                said[n] = -1;
            } else {
                for (size_t i = 0; i < actors.size(); i++) {
                    if (actors[i].object == s.object) {
                        said[n] = static_cast<int>(i);
                        break;
                    }
                }
            }
            break;
        }
    }
    for (const Group &g : groups) { // ... and where it is not said, the nearest of them, group by group
        std::vector<int> votes(actors.size() + 1, 0);
        for (size_t n = g.first; n < g.end; n++) {
            const float x = static_cast<float>(tiles[n].x - Video::kFirstColumn + 8), y = static_cast<float>(tiles[n].y - Video::kFirstLine + 8);
            float best = 75.0f * 75.0f;
            size_t who = actors.size();
            for (size_t i = 0; i < actors.size(); i++) {
                const cps2recomp::Hd2dActor &a = actors[i];
                const float dx = (x - (a.x - static_cast<float>(camera))) / (a.kind != 10 ? 1.0f : 0.6f);
                const float dy = (y - (a.ground - a.height - (a.kind <= 4 ? 40.0f : 14.0f))) * 0.8f;
                if (dx * dx + dy * dy < best) {
                    best = dx * dx + dy * dy;
                    who = i;
                }
            }
            votes[who]++;
        }
        const size_t who = static_cast<size_t>(std::max_element(votes.begin(), votes.end()) - votes.begin());
        for (size_t n = g.first; n < g.end; n++) {
            owner[n] = said[n] != -2 ? said[n] : who < actors.size() ? static_cast<int>(who) : -1;
        }
    }
    // (farthest first, the sixteen at most that have something to draw)
    std::vector<int> order;
    for (size_t i = 0; i < actors.size(); i++) {
        if (std::find(owner.begin(), owner.end(), static_cast<int>(i)) != owner.end()) {
            order.push_back(static_cast<int>(i));
        }
    }
    // (the ghosts among them: each one's picture drawn in the middle of its own screen's, and put where it stands)
    const size_t real = actors.size();
    std::vector<const std::vector<Pixel> *> ghosts;
    for (const cps2recomp::Hd2dGhost &ghost : scene.ghosts) {
        const auto found = m_ghosts.find(ghost.key);
        if (found != m_ghosts.end() && !found->second.empty() && order.size() < kFighters) {
            order.push_back(static_cast<int>(actors.size()));
            actors.push_back({ghost.x, ghost.ground, 0, 1});
            ghosts.push_back(&found->second);
        }
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return actors[a].ground < actors[b].ground; });
    if (order.size() > kFighters) {
        order.erase(order.begin(), order.end() - kFighters);
    }

    Uniforms &u = m_uniforms;
    u = {};
    m_figures.clear();
    // (the parallax: how much faster each line of the floor goes than the one before; the horizon that makes it so)
    const float slope = std::max(0.0015f, 0.0143f * m_depth * scene.depth);
    const float horizon = scene.standing - 1.0f / slope;
    const float wallFactor = std::max(0.5f, (scene.wall - horizon) * slope);
    u.view[0] = scene.wall;
    u.view[1] = horizon;
    u.view[2] = wallFactor;
    u.view[3] = slope;
    u.orbit[0] = m_yaw;
    u.orbit[1] = m_pitch;
    u.orbit[2] = scene.standing;
    u.orbit[3] = (wallFactor + (H - scene.wall) * slope) * m_back; // (1: all the board's screen fits, to the front edge)
    u.sun[0] = 0.42f;
    memcpy(u.air, scene.ambient, sizeof(scene.ambient));
    u.air[3] = scene.outdoor ? 1.0f : 0.0f;
    u.sun[1] = 0.17f;
    u.sun[2] = scene.night ? 1.0f : 0.0f;
    u.sun[3] = static_cast<float>(order.size());
    u.camera[0] = static_cast<float>(camera);
    u.camera[1] = scene.flat ? 1.0f : 0.0f;
    u.camera[2] = static_cast<float>(std::min<size_t>(scene.lights.size(), kLamps));
    for (size_t k = 0; k < order.size(); k++) {
        const int i = order[k];
        const cps2recomp::Hd2dActor &a = actors[i];
        const float sx = a.x - static_cast<float>(camera);
        const float factor = wallFactor + (std::max(a.ground, scene.wall) - scene.wall) * slope;
        const bool is = static_cast<size_t>(i) >= real;
        // (one near the screen's edge or past it is drawn in the middle of its card, and put where it stands)
        const float card = is ? W / 2.0f : sx < 72 || sx > W - 72 ? sx + std::round(W / 2.0f - sx) : sx;
        m_figures.push_back({a.x, a.ground, card, static_cast<int>(k), a.kind == 0 && !is, a.under});
        u.fighter[k][0] = card;
        u.fighter[k][1] = a.ground;
        u.fighter[k][2] = a.height;
        u.fighter[k][3] = std::round((W / 2 + (sx - W / 2) * factor - card) * kScale) / kScale;
        u.place[k][0] = static_cast<float>(k % 4);
        u.place[k][1] = static_cast<float>(k / 4);
        uint32_t *slot = &m_actorPixels[static_cast<size_t>(k / 4) * H * W * 4 + static_cast<size_t>(k % 4) * W];
        if (is) {
            for (int y = 0; y < H; y++) {
                memset(slot + static_cast<size_t>(y) * W * 4, 0, W * 4);
            }
            for (const Pixel &p : *ghosts[static_cast<size_t>(i) - real]) {
                const int x = W / 2 + p.x, y = static_cast<int>(a.ground) + p.y;
                if (x >= 0 && x < W && y >= 0 && y < H) {
                    slot[static_cast<size_t>(y) * W * 4 + x] = p.colour;
                }
            }
            continue;
        }
        Raster only = all;
        size_t n = 0;
        only.KeepTiles([&](const ObjectTile &) { return owner[n++] == i; });
        only.Move(static_cast<int>(card - sx));
        Alone(frame, only, 0, 0, m_drawn, slot, W * 4);
    }
    u.camera[3] = static_cast<float>(feet.size());
    m_eye = scene.flat ? 0.0f : m_eye + (scene.eye - m_eye) * 0.08f; // (not at once: a player leaving or joining)
    u.lean[0] = scene.flat ? 0.0f : scene.shear;
    u.lean[1] = m_eye;
    // held from a section's end: that much less across, the picture so much nearer, its right edge where it was
    const float half = W * 0.5f * u.orbit[3] / wallFactor; // (the columns seen each side of the middle)
    const float over = scene.flat || !scene.stop ? 0.0f : std::max(0.0f, scene.stop - (camera + W * 0.5f - half));
    const float past = scene.flat || !scene.end ? 0.0f : std::max(0.0f, camera + W * 0.5f + half - scene.end);
    m_held += (over - m_held) * 0.08f;
    m_past += (past - m_past) * 0.08f;
    u.lean[2] = (m_held + m_past) / (2.0f * half);
    u.lean[3] = (m_held - m_past) * 0.5f * wallFactor;
    for (size_t i = 0; i < scene.sides.size() && i < 8; i++) {
        for (int n = 0; n < 4; n++) {
            u.side[i][n] = scene.sides[i][n] - (n < 2 ? static_cast<float>(camera) : 0.0f);
        }
    }
    for (size_t i = 0; i < feet.size(); i++) {
        u.band[i][0] = feet[i];
        u.band[i][1] = scene.bare ? 1.0f : 0.0f;
        u.band[i][2] = u.band[i][3] = 0.0f;
    }
    for (size_t i = 0; i < scene.lights.size() && i < kLamps; i++) {
        const cps2recomp::Hd2dLight &l = scene.lights[i];
        const float lamp[4] = {l.x, l.y, l.rx, l.ry}, hue[4] = {l.r, l.g, l.b, l.floor ? 1.0f : 0.0f};
        memcpy(u.lamp[i], lamp, sizeof(lamp));
        memcpy(u.hue[i], hue, sizeof(hue));
    }
    // The objects that are no fighter's (what hangs over the stage, what breaks, the arrow that says go): the stage's,
    // laid over the street where the game has them, so they move with the camera and stay under the readouts
    if (!scene.flat && !m_exporting) {
        Raster rest = all;
        size_t n = 0;
        rest.KeepTiles([&](const ObjectTile &) { return owner[n++] < 0; });
        std::fill(m_restPixels.begin(), m_restPixels.end(), 0);
        Alone(frame, rest, 0, kSide, m_drawn, m_restPixels.data(), kColumns, true);
    }
    m_lampList.clear();
    for (const cps2recomp::Hd2dLight &l : scene.lights) {
        m_lampList.push_back({{l.x, l.y, l.rx, l.ry}, {l.r, l.g, l.b, l.floor ? 1.0f : 0.0f}});
    }
    m_shown = {camera, m_yaw, m_back, scene.night, {scene.ambient[0], scene.ambient[1], scene.ambient[2]}, &m_figures, &m_lampList,
               m_actors, m_rest, m_panel, kColumns, kSide, &m_changes};
    // The panel: its screen (the game's text layer: every readout is on it)
    if (scene.flat) { // (nothing lies over it)
        std::fill(m_panelPixels.begin(), m_panelPixels.end(), 0);
        return true;
    }
    Alone(frame, raster, 1, 0, m_drawn, m_panelPixels.data(), W);
    // Where the game orders that layer behind the fighters it is not all readouts: what stands below them is in the 3D art
    const uint16_t control = frame.layers[100].layerControl;
    int text = -1, objects = -1;
    for (int n = 0; n < 4; n++) {
        const unsigned layer = (control >> (6 + 2 * n)) & 3u;
        text = layer == 1 ? n : text;
        objects = layer == 0 ? n : objects;
    }
    if (text >= 0 && objects > text) {
        constexpr int kReadouts = 56; // (the health bars' rows; the lift's posts begin here)
        static std::vector<uint32_t> bare;
        bare.assign(static_cast<size_t>(W) * H, 0);
        NativeVideo::FrameData without = frame;
        without.options.tile = NoScenery;
        without.options.tileAll = true;
        Alone(without, raster, 1, 0, m_drawn, bare.data(), W);
        std::copy(bare.begin() + static_cast<size_t>(kReadouts) * W, bare.end(), m_panelPixels.begin() + static_cast<size_t>(kReadouts) * W);
    }
    return true;
}

SDL_GPUTexture *Hd2d::Draw(SDL_GPUCommandBuffer *commands, const uint32_t *readouts) {
    auto *to = static_cast<uint32_t *>(SDL_MapGPUTransferBuffer(m_device, m_upload, true));
    if (!to) {
        return nullptr;
    }
    // (the readouts over the panel: colours already times their alpha. Kept: a screenshot is drawn again with them)
    if (readouts && readouts != m_readouts.data()) {
        m_readouts.assign(readouts, readouts + W * H);
    }
    std::vector<uint32_t> panel = m_panelPixels;
    for (int i = 0; readouts && i < W * H; i++) {
        const uint32_t over = readouts[i], a = over >> 24;
        if (a) {
            uint32_t out = 0;
            for (int shift = 0; shift < 24; shift += 8) {
                const uint32_t c = std::min<uint32_t>(255, ((over >> shift) & 255) + ((panel[i] >> shift) & 255) * (255 - a) / 255);
                out |= c << shift;
            }
            panel[i] = out | std::max(a, panel[i] >> 24) << 24;
        }
    }
    const struct {
        const uint32_t *pixels;
        SDL_GPUTexture *texture;
        int width, height;
    } images[] = {{m_actorPixels.data(), m_actors, W * 4, H * 4}, {panel.data(), m_panel, W, H}, {m_restPixels.data(), m_rest, kColumns, H}};
    Uint32 offset = 0;
    for (const auto &image : images) {
        memcpy(to + offset / 4, image.pixels, static_cast<size_t>(image.width) * image.height * 4);
        offset += static_cast<Uint32>(image.width * image.height * 4);
    }
    SDL_UnmapGPUTransferBuffer(m_device, m_upload);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
    offset = 0;
    for (const auto &image : images) {
        SDL_GPUTextureTransferInfo from = {m_upload, offset, static_cast<Uint32>(image.width), static_cast<Uint32>(image.height)};
        SDL_GPUTextureRegion region = {};
        region.texture = image.texture;
        region.w = static_cast<Uint32>(image.width);
        region.h = static_cast<Uint32>(image.height);
        region.d = 1;
        SDL_UploadToGPUTexture(copy, &from, &region, true);
        offset += static_cast<Uint32>(image.width * image.height * 4);
    }
    SDL_EndGPUCopyPass(copy);
    m_mesh.Draw(commands, m_target, kWidth, kHeight, m_shown);
    return m_target;
}


bool Hd2d::Save(const std::string &path) {
    SDL_GPUCommandBuffer *c = SDL_AcquireGPUCommandBuffer(Device());
    if (!c) {
        return false;
    }
    SDL_GPUTexture *t = Draw(c, m_readouts.empty() ? nullptr : m_readouts.data());
    SDL_GPUTransferBufferCreateInfo info = {};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = kWidth * kHeight * 4;
    SDL_GPUTransferBuffer *down = SDL_CreateGPUTransferBuffer(Device(), &info);
    if (!t || !down) {
        SDL_SubmitGPUCommandBuffer(c);
        SDL_ReleaseGPUTransferBuffer(Device(), down);
        return false;
    }
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(c);
    SDL_GPUTextureRegion from = {};
    from.texture = t;
    from.w = kWidth;
    from.h = kHeight;
    from.d = 1;
    const SDL_GPUTextureTransferInfo to = {down, 0, kWidth, kHeight};
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(c);
    bool written = false;
    if (fence && SDL_WaitForGPUFences(Device(), true, &fence, 1)) {
        if (void *at = SDL_MapGPUTransferBuffer(Device(), down, false)) {
            std::vector<uint32_t> pixels(kWidth * kHeight);
            SDL_memcpy(pixels.data(), at, info.size);
            SDL_UnmapGPUTransferBuffer(Device(), down);
            for (auto &v : pixels) {
                v |= 0xFF000000u;
            }
            written = WritePng(path.c_str(), pixels.data(), kWidth, kHeight);
        }
    }
    SDL_ReleaseGPUFence(Device(), fence);
    SDL_ReleaseGPUTransferBuffer(Device(), down);
    return written;
}

namespace {

// A picture as a data: address, with its alpha (the viewer's layers are see-through where nothing is)
std::string PngAddress(const std::vector<uint32_t> &pixels, int w, int h) {
    std::vector<uint8_t> raw(static_cast<size_t>(w * 4 + 1) * h);
    for (int y = 0; y < h; y++) {
        uint8_t *row = raw.data() + static_cast<size_t>(y) * (w * 4 + 1);
        row[0] = 0;
        SDL_memcpy(row + 1, pixels.data() + static_cast<size_t>(y) * w, static_cast<size_t>(w) * 4);
    }
    uLongf size = compressBound(raw.size());
    std::vector<uint8_t> z(size), png = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    compress2(z.data(), &size, raw.data(), raw.size(), 6);
    const auto put = [&](uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            png.push_back(static_cast<uint8_t>(v >> shift));
        }
    };
    const auto chunk = [&](const char *type, const uint8_t *data, size_t n) {
        put(static_cast<uint32_t>(n));
        const size_t from = png.size();
        png.insert(png.end(), type, type + 4);
        png.insert(png.end(), data, data + n);
        put(static_cast<uint32_t>(crc32(0, png.data() + from, static_cast<uInt>(n + 4))));
    };
    uint8_t head[13] = {0, 0, 0, 0, 0, 0, 0, 0, 8, 6, 0, 0, 0};
    for (int i = 0; i < 4; i++) {
        head[i] = static_cast<uint8_t>(w >> (24 - 8 * i));
        head[4 + i] = static_cast<uint8_t>(h >> (24 - 8 * i));
    }
    chunk("IHDR", head, 13);
    chunk("IDAT", z.data(), size);
    chunk("IEND", head, 0);
    static const char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out = "data:image/png;base64,";
    for (size_t i = 0; i < png.size(); i += 3) {
        const uint32_t v = png[i] << 16 | (i + 1 < png.size() ? png[i + 1] << 8 : 0) | (i + 2 < png.size() ? png[i + 2] : 0);
        out += kDigits[v >> 18];
        out += kDigits[v >> 12 & 63];
        out += i + 1 < png.size() ? kDigits[v >> 6 & 63] : '=';
        out += i + 2 < png.size() ? kDigits[v & 63] : '=';
    }
    return out;
}

} // namespace

void Hd2d::Watch(cps2recomp::Machine &machine) {
    Buffers();
    m_exporting = true;
    cps2recomp::Hd2dScene scene;
    if (cps2recomp::TheGame().hd2d(scene) && scene.passing) {
        m_viewCamera = scene.camera;
        if (Take(machine)) {
            const size_t full = static_cast<size_t>(std::count_if(m_skyPixels.begin(), m_skyPixels.end(), [](uint32_t p) { return p >> 24; }));
            if (full > m_farFull) {
                m_farFull = full;
                m_far = m_skyPixels;
            }
        }
    }
    m_exporting = false;
    m_area = -1;
}

bool Hd2d::Finish(const std::string &folder) {
    const cps2recomp::Game &game = cps2recomp::TheGame();
    std::ofstream camera(std::filesystem::u8path(folder + "/camera.js"), std::ios::binary);
    std::ofstream limits(std::filesystem::u8path(folder + "/limits.js"), std::ios::binary);
    std::ofstream doors(std::filesystem::u8path(folder + "/doorart.js"), std::ios::binary);
    camera << "const CAMERA = {";
    limits << "const LIMITS = {";
    const char *comma = "";
    for (const auto &[place, line] : m_limits) {
        int from = 0, to = 0;
        game.hd2dCamera(place, from, to);
        const std::string name = std::to_string(place / 16) + "_" + std::to_string(place % 16);
        camera << comma << (*comma ? " " : "") << "'" << name << "': [" << from << ", " << to << "]";
        limits << comma << "\"" << name << "\":" << line;
        comma = ",";
    }
    camera << "};\n";
    limits << "};\n";
    doors << "const DOORART = {";
    comma = "";
    for (const Door &door : kDoors) {
        const auto found = m_doors.find(door.x0);
        if (found == m_doors.end()) {
            continue;
        }
        std::vector<uint32_t> open = found->second.first, view(open.size(), 0);
        const int n = door.x1 - door.x0;
        // (the opening is a hole: what the game paints inside it goes on the wall behind, not on the door)
        for (int x = door.left; x < door.end; x++) {
            for (int y = 80; y < x / 2 + door.far - 8; y++) {
                const size_t i = static_cast<size_t>(y) * n + x;
                if (x >= door.right && y < 176 && (open[i] & 255) <= 150) {
                    continue;
                }
                view[i] = open[i];
                open[i] &= 0x00FFFFFF;
            }
        }
        doors << comma << "\"" << door.x0 << "\":{\"open\":\"" << PngAddress(open, n, H) << "\",\"view\":\""
              << PngAddress(view, n, H) << "\"";
        if (door.post) {
            doors << ",\"post\":\"" << PngAddress(found->second.second, 32, H) << "\"";
        }
        doors << "}";
        comma = ",";
    }
    doors << "};\n";
    return camera && limits && doors && m_doors.size() == std::size(kDoors);
}

bool Hd2d::Export(cps2recomp::Machine &machine, const std::string &folder) {
    Buffers(); // (with no device opened too)
    m_exporting = true;
    m_viewCamera = 0;
    bool ok = Take(machine) && !m_last.flat;
    if (ok) {
        const int origin = m_last.left - kSide, width = std::max(W, m_last.right + kSide - origin), place = m_last.place;
        std::vector<uint32_t> street(static_cast<size_t>(width) * H, 0), raw = street, sky;
        std::map<float, std::vector<uint32_t>> cuts; // (by the line each layer's things stand on)
        std::map<std::pair<float, float>, cps2recomp::Hd2dLight> lamps;
        std::set<std::array<float, 4>> walls;
        cps2recomp::Hd2dScene at;
        Uniforms u = {};
        // (the map is asked only for the columns beside the board's own, which come from the screen's memory: each view is
        // taken from the side to its left)
        for (int from = 0; ok; from += kSide) {
            from = std::min(from, width - kSide);
            m_viewCamera = origin + from + kSide;
            if (!(ok = Take(machine))) {
                break;
            }
            at = m_last;
            u = m_uniforms;
            if (sky.empty()) {
                sky = m_far.empty() ? m_skyPixels : m_far;
            }
            walls.insert(at.sides.begin(), at.sides.end());
            for (const cps2recomp::Hd2dLight &l : at.lights) {
                lamps[{l.x, l.y}] = l;
            }
            for (int y = 0; y < H; y++) {
                const size_t row = static_cast<size_t>(y) * kColumns, to = static_cast<size_t>(y) * width + from;
                std::copy_n(&m_streetPixels[row], kSide, &street[to]);
                std::copy_n(&m_raw[row], kSide, &raw[to]);
            }
            for (int n = 0; n < static_cast<int>(u.camera[3]); n++) {
                std::vector<uint32_t> &layer = cuts[u.band[n][0]];
                layer.resize(static_cast<size_t>(width) * H, 0);
                for (int y = 0; y < H; y++) {
                    std::copy_n(&m_cutPixels[static_cast<size_t>(n * H + y) * kColumns], kSide, &layer[static_cast<size_t>(y) * width + from]);
                }
            }
            if (from == width - kSide) {
                break;
            }
        }
        if (ok) {
            const std::vector<std::array<float, 4>> sides(walls.begin(), walls.end());
            // past the ends, out of doors: the wall turned back on itself (the floor after, repeating)
            for (std::vector<uint32_t> *strip : {&street, &raw}) {
                for (int x = 0; x < width; x++) {
                    const int stage = origin + x;
                    if (stage >= at.left && stage < at.right) {
                        continue;
                    }
                    for (int y = 0; y < H; y++) {
                        int column;
                        uint32_t p = 0xFF000000u;
                        if (y < at.wall) {
                            const bool found = Continued(at, stage, y, column);
                            if (found && column >= at.left && column < at.right && column - origin < width) {
                                p = (*strip)[static_cast<size_t>(y) * width + column - origin];
                            } else if (stage < at.left && at.repeat) {
                                p = 0;
                            } else if (!at.outdoor) {
                                const int end = (stage < at.left ? at.left + 40 : at.right - 5) - origin;
                                if (end >= 0 && end < width && !(*strip)[static_cast<size_t>(at.wall / 2) * width + end]) {
                                    p = 0;
                                }
                            }
                        }
                        (*strip)[static_cast<size_t>(y) * width + x] = p;
                    }
                }
            }
            for (const cps2recomp::Hd2dCut &c : at.cuts) {
                const auto layer = cuts.find(static_cast<float>(c.foot));
                if (c.grow != 1.0f && layer != cuts.end()) {
                    Grow(layer->second.data(), width, origin, c);
                }
            }
            Mend(street.data(), width, origin, at);
            Mend(raw.data(), width, origin, at);
            GoOn(street.data(), width, origin, at);
            GoOn(raw.data(), width, origin, at);
            const int period = at.closed ? 64 : FillFloor(street.data(), width, origin, at.wall, sides);
            if (!at.closed) {
                FillFloor(raw.data(), width, origin, at.wall, sides);
            }
            SDL_CreateDirectory(folder.c_str());
            const std::string name = std::to_string(place / 16) + "_" + std::to_string(place % 16);
            std::ofstream out(std::filesystem::u8path(folder + "/area_" + name + ".js"), std::ios::binary);
            out << "AREAS.push({name:\"" << name << "\",stage:" << place / 16 << ",area:" << place % 16 << ",origin:" << origin
                << ",stop:" << at.stop << ",end:" << at.end << ",bare:" << (at.bare ? 1 : 0) << ",period:" << period << ",width:" << width << ",left:" << at.left << ",right:" << at.right;
            const auto list = [&](const char *key, const float *v, int n) {
                out << "," << key << ":[";
                for (int i = 0; i < n; i++) {
                    out << (i ? "," : "") << v[i];
                }
                out << "]";
            };
            list("view", u.view, 4);
            list("orbit", u.orbit, 4);
            list("sun", u.sun, 4);
            list("air", u.air, 4);
            out << ",sides:[";
            bool none = true;
            for (const auto &w : walls) {
                out << (none ? "" : ",") << "[" << w[0] << "," << w[1] << "," << w[2] << "," << w[3] << "]";
                none = false;
            }
            out << "],lamps:[";
            bool first = true;
            for (const auto &[key, l] : lamps) {
                out << (first ? "" : ",") << "[" << l.x << "," << l.y << "," << l.rx << "," << l.ry << "," << l.r << "," << l.g << "," << l.b
                    << "," << (l.floor ? 1 : 0) << "]";
                first = false;
            }
            // the floor's collision shapes (bits 10-15 of each map tile's attributes), by column and row of tiles, for the
            // rows the screen shows: `top` is the map line of the screen's first
            const int top = g_mapTop;
            out << "],shapes:{top:" << top << ",t:[";
            for (int x = 0; at.tile && x < width; x += 16) {
                out << (x ? "," : "") << "[";
                for (int row = 0; row <= H / 16; row++) {
                    uint16_t code = 0, attributes = 0;
                    at.tile(origin + x, ((top & ~15) + row * 16) & 1023, code, attributes);
                    out << (row ? "," : "") << (attributes >> 10);
                }
                out << "]";
            }
            out << "]},sky:\"" << PngAddress(sky, W, H) << "\",raw:\"" << PngAddress(raw, width, H) << "\",street:\""
                << PngAddress(street, width, H) << "\",cuts:[";
            first = true;
            for (const auto &[foot, layer] : cuts) {
                out << (first ? "" : ",") << "{foot:" << foot << ",png:\"" << PngAddress(layer, width, H) << "\"}";
                first = false;
            }
            out << "]});\n";
            ok = static_cast<bool>(out);
            // limits.js: the floor's shapes column by column, and in each the lines that can be stood on
            const cps2recomp::Game &game = cps2recomp::TheGame();
            std::ostringstream limits, far, near;
            limits << "{\"origin\":" << origin << ",\"width\":" << width << ",\"top\":" << top << ",\"t\":[";
            std::vector<int> column(H / 16 + 1);
            std::vector<uint8_t> free(H);
            for (int x = 0; x < width; x++) {
                if (!(x & 15)) {
                    limits << (x ? "," : "") << "[";
                    for (int row = 0; row <= H / 16; row++) {
                        uint16_t code = 0, attributes = 0;
                        at.tile(origin + x, ((top & ~15) + row * 16) & 1023, code, attributes);
                        column[row] = attributes >> 10;
                        limits << (row ? "," : "") << column[row];
                    }
                    limits << "]";
                }
                for (int line = 0; line < H; line++) {
                    const int m = (top + line) & 1023;
                    free[line] = game.hd2dFree(column[((m - (top & ~15)) & 1023) >> 4], origin + x, ~m & 15);
                }
                int back = H - 1, front = H - 1;
                while (back >= 0 && !free[back]) {
                    back--;
                }
                front = back; // (the lowest line stood on; the farthest reachable from it without a gap)
                while (back > 0 && free[back - 1]) {
                    back--;
                }
                far << (x ? "," : "") << back;
                near << (x ? "," : "") << front;
            }
            limits << "],\"far\":[" << far.str() << "],\"near\":[" << near.str() << "]}";
            m_limits[place] = limits.str();
            for (const Door &door : kDoors) {
                static NativeVideo::FrameData frame;
                if (door.place != place || !machine.nativeVideo.ShownFrame(frame)) {
                    continue;
                }
                const int n = door.x1 - door.x0, camera = door.x0 - 64;
                auto &[open, post] = m_doors[door.x0];
                std::vector<uint32_t> screen(static_cast<size_t>(W) * H, 0);
                std::vector<cps2recomp::native_video::Layers> lines(frame.layers, frame.layers + H);
                for (cps2recomp::native_video::Layers &line : lines) {
                    line.scroll[1][0] = static_cast<uint16_t>(line.scroll[1][0] + camera - at.camera);
                }
                frame.layers = lines.data();
                g_door = {at.tile, door.change, door.x1 + 256}; // (the last: the post's column on the far screen)
                g_map = {DoorTile, camera, frame.options.scroll[1], true};
                Alone(frame, *frame.raster, 2, 0, m_drawn, screen.data(), W, false, true, true);
                open.assign(static_cast<size_t>(n) * H, 0);
                for (int y = 0; y < H; y++) {
                    for (int x = 0; x < n; x++) {
                        const uint32_t p = screen[static_cast<size_t>(y) * W + 64 + x];
                        open[static_cast<size_t>(y) * n + x] = p >> 24 ? p | 0xFF000000u : 0;
                    }
                }
                if (door.post) {
                    frame.options.tile = PostTile;
                    frame.options.tileAll = true;
                    Alone(frame, *frame.raster, 3, 0, m_drawn, screen.data(), W);
                    // (the column's tiles fall where the far screen's fine scroll puts them)
                    const int phase = (lines[0].scroll[2][0] + Video::kFirstColumn - frame.options.scroll[2]) & 31;
                    post.assign(static_cast<size_t>(32) * H, 0);
                    for (int y = 0; y < H; y++) {
                        std::copy_n(&screen[static_cast<size_t>(y) * W + ((32 - phase) & 31)], 32, &post[static_cast<size_t>(y) * 32]);
                    }
                }
            }
            if (place == 0x31) { // liftart.js: level four's lift, built of the text layer
                static NativeVideo::FrameData frame;
                std::vector<uint32_t> lift(static_cast<size_t>(W) * H, 0);
                if (machine.nativeVideo.ShownFrame(frame)) {
                    frame.options.tile = OnlyScenery;
                    frame.options.tileAll = true;
                    Alone(frame, *frame.raster, 1, 0, m_drawn, lift.data(), W);
                }
                // (between the posts, over the back rail, is only the hand that says go on: it is no part of the lift)
                for (int y = 0; y < 100; y++) {
                    std::fill(&lift[static_cast<size_t>(y) * W + 44], &lift[static_cast<size_t>(y) * W + 340], 0u);
                }
                // (the tops of the two tall posts and their rails are objects, in the picture's top corners)
                std::vector<uint32_t> tops(lift.size(), 0);
                if (machine.nativeVideo.ShownFrame(frame)) {
                    Alone(frame, *frame.raster, 0, 0, m_drawn, tops.data(), W);
                }
                for (int y = 0; y < 64; y++) {
                    for (int x = 0; x < W; x += x == 43 ? 297 : 1) {
                        const size_t i = static_cast<size_t>(y) * W + x;
                        lift[i] = tops[i] >> 24 ? tops[i] : lift[i];
                    }
                }
                std::ofstream art(std::filesystem::u8path(folder + "/liftart.js"), std::ios::binary);
                art << "const LIFTART = '" << PngAddress(lift, W, H) << "';\n";
                ok = ok && static_cast<bool>(art);
            }
            fprintf(stderr, "stage viewer: area %s, %d columns, %zu layers\n", name.c_str(), width, cuts.size());
        }
    }
    m_exporting = false;
    m_area = -1;
    if (ok) {
        m_far.clear();
        m_farFull = 0;
    }
    return ok;
}

} // namespace port
