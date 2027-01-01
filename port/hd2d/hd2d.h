// SPDX-License-Identifier: GPL-3.0-only
// The HD-2D picture: the frame the native records make, taken apart into its layers (on the CPU, as the scene export
// does: port/scene.h) and put together on the GPU with depth, shadows and the stage's light (hd2d.frag). Only the
// window's picture: the game, its states, its screenshots and online play know nothing of it. What the scene is, the
// game's sources say (runtime/hd2d_scene.h, Game::hd2d).
#pragma once

#include "../../runtime/hd2d_scene.h"
#include "mesh.h"

#include <SDL3/SDL.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace cps2recomp {
class Machine;
}

namespace port {

class Hd2d {
public:
    static constexpr int kScale = 4, kWidth = 384 * kScale, kHeight = 288 * kScale; // (4:3)
    ~Hd2d() {
        Close();
    }
    bool Open(SDL_GPUDevice *device, std::string &error);
    void Close();
    void Buffers(); // (the layers' pixels, sized)
    SDL_GPUDevice *Device() const {
        return m_device;
    }
    // Whether there is a picture to make of the last frame shown (and its layers then taken): false outside the stages
    // that have one, or with the player's choice off
    bool Take(cps2recomp::Machine &machine);
    // The picture of what was taken last, drawn once more and written as a PNG
    bool Save(const std::string &path);
    // The stage viewer's data for the area being played: its layers from end to end as they are drawn with, written
    // into `folder` as area_<stage>_<area>.js (game art: the folder stays on this computer)
    bool Export(cps2recomp::Machine &machine, const std::string &folder);
    // Before an export, on every frame of an area with something going by (scene.passing): the fullest farthest screen
    // seen is the one its export takes
    void Watch(cps2recomp::Machine &machine);
    // After the last export, the files that go with the areas: camera.js, limits.js and doorart.js (liftart.js is
    // written with its area)
    bool Finish(const std::string &folder);
    // The frame taken, drawn (`readouts`: 384 x 224, what the port draws over the picture; may be none)
    SDL_GPUTexture *Draw(SDL_GPUCommandBuffer *commands, const uint32_t *readouts);

    // The camera the player sets by holding the mouse's button and moving it (swung across and up, within what the
    // painted stage bears); with the wheel how far back it stands (1: all the board's screen fits), and with
    // Shift and the wheel the depth (0: none, 1: as settled, to 2)
    void Drag(float dx, float dy);
    void Deepen(float steps);
    void Retreat(float steps);
    void Reset() {
        m_yaw = m_pitch = 0.0f;
        m_depth = 1.0f;
        m_back = 1.0f;
    }

private:
    struct Pixel {
        int16_t x, y; // (from the feet)
        uint32_t colour;
    };
    std::map<uint64_t, std::vector<Pixel>> m_ghosts; // (the ghosts' pictures, by their looks)
    int m_retry = 0; // (frames until a picture that did not come is tried again)
    void Picture(cps2recomp::Machine &machine, const cps2recomp::Hd2dScene &scene, const cps2recomp::Hd2dGhost &ghost);
    static constexpr int kBands = 10;
    static constexpr int kRopes = 999; // (the "foot" of the ropes' layer: hd2d.frag knows it)
    static constexpr int kFront = 998; // (... and of what stands on a plane of its own)
    static constexpr int kSide = 192, kColumns = 384 + 2 * kSide, kFighters = 16, kLamps = 24;
    struct Uniforms {
        float view[4], orbit[4], sun[4], camera[4], fighter[kFighters][4], place[kFighters][4], air[4], band[kBands][4], lamp[kLamps][4], hue[kLamps][4], side[8][4], lean[4];
    };
    SDL_GPUDevice *m_device = nullptr;
    Mesh m_mesh;
    Mesh::Shown m_shown;
    std::vector<Mesh::Figure> m_figures;
    std::vector<Mesh::Lamp> m_lampList;
    std::vector<Mesh::Change> m_changes; // (the stage's pixels the game has changed)
    std::vector<uint32_t> m_restPixels;
    SDL_GPUTexture *m_actors = nullptr, *m_panel = nullptr, *m_rest = nullptr, *m_target = nullptr;
    SDL_GPUTransferBuffer *m_upload = nullptr;
    std::vector<uint32_t> m_cutPixels, m_skyPixels, m_streetPixels, m_actorPixels, m_panelPixels, m_drawn;
    std::vector<uint32_t> m_readouts; // (the last frame's, for Save)
    Uniforms m_uniforms = {};
    bool m_exporting = false;
    std::map<int, std::string> m_limits;                        // (the areas exported: their lines of limits.js)
    std::map<int, std::pair<std::vector<uint32_t>, std::vector<uint32_t>>> m_doors; // (by column: open door, post)
    std::vector<uint32_t> m_far; // (Watch's fullest farthest screen)
    size_t m_farFull = 0;
    int m_viewCamera = 0, m_left = 0, m_right = 0, m_place = 0; // (while exporting)
    std::vector<uint32_t> m_raw;                               // (the street before anything is cut out of it)
    cps2recomp::Hd2dScene m_last;                              // (the scene taken last)
    float m_eye = 0.0f;
    float m_held = 0.0f, m_past = 0.0f; // (the columns the view is kept from seeing at its left) // (where the camera has gone over to)
    float m_back = 1.0f, m_depth = 1.0f, m_yaw = 0.0f, m_pitch = 0.0f;
    int m_area = -1, m_offset = 0, m_lastCamera = 0;
    std::vector<uint32_t> m_room; // a closed room's far screen, as it shows its left wall (empty: none yet)
    int m_roomStart = 0;          // that wall's first column on the screen
};

} // namespace port
