// SPDX-License-Identifier: GPL-3.0-only
// The HD-2D stage as the stage viewer draws it: the viewer's own draw calls, recorded at every camera column by
// bake.js into stage-viewer/baked (game art: kept on this computer), played back here with the game's fighters stood
// among them.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace port {

class Mesh {
public:
    struct Figure {
        float x, ground, card; // the stage's column and the screen's line they stand on; the column of their picture there
        int slot;              // which of the atlas's 4 x 4 pictures
        bool player;
        bool under; // (drawn before whoever lies or stands over it, however near its own line is)
    };
    struct Lamp {
        float at[4], hue[4];
    };
    struct Change {
        int x, y; // the stage's column and the art's row
        uint32_t rgba;
    };
    struct Shown {
        int camera = 0;       // the stage's column at the board's left edge
        float turn = 0, back = 1;
        bool night = false;
        float air[3] = {1, 1, 1};
        const std::vector<Figure> *figures = nullptr;
        const std::vector<Lamp> *lamps = nullptr;
        SDL_GPUTexture *actors = nullptr, *rest = nullptr, *panel = nullptr;
        int restColumns = 0, restSide = 0;
        const std::vector<Change> *changes = nullptr;
    };
    bool Open(SDL_GPUDevice *device, const unsigned char *vert, size_t vertSize, const unsigned char *frag, size_t fragSize);
    void Close();
    // The recording of the area (stage * 16 + area), read on its first asking: whether there is one
    bool Load(int place);
    // Whether the recording has the screen's middle: the camera's column, of the art loaded
    bool Covers(int camera) const { return camera + 192.0f >= m_meta[14] && camera + 192.0f <= m_meta[15]; }
    void Draw(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, int width, int height, const Shown &shown);

private:
    struct Vertex {
        float x, y, z, u, v;
    };
    struct Command {
        uint32_t texture, open, first, count, uniforms, flags;
        float foot;
        int16_t left, right;
    };
    struct Block {
        float v[30][4];
    };
    struct Door {
        float x0, mid, x1, far, near;
        bool opened = false;
    };
    SDL_GPUGraphicsPipeline *Pipeline(uint32_t flags);
    void Free();
    SDL_GPUDevice *m_device = nullptr;
    SDL_GPUShader *m_vert = nullptr, *m_frag = nullptr;
    SDL_GPUSampler *m_sampler = nullptr;
    SDL_GPUTexture *m_depth = nullptr;
    SDL_GPUTextureFormat m_depthFormat = SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT;
    SDL_GPUBuffer *m_stage = nullptr, *m_moving = nullptr;
    SDL_GPUTransferBuffer *m_movingUpload = nullptr;
    std::map<uint32_t, SDL_GPUGraphicsPipeline *> m_pipelines;
    int m_place = -1, m_width = 0, m_height = 0;
    bool m_loaded = false;
    float m_meta[18] = {};
    // The recording's copies of the area's art, for what the game changes in it
    struct Art {
        uint32_t texture;
        std::vector<uint32_t> pixels, shown;
        int width, height;
    };
    std::vector<Art> m_art;
    uint64_t m_changed = 0; // (the changes last laid over it)
    void Lay(SDL_GPUCommandBuffer *commands, const std::vector<Change> &changes, int left);
    std::vector<SDL_GPUTexture *> m_textures;
    std::vector<Block> m_blocks;
    std::vector<Command> m_commands;
    std::vector<std::vector<uint32_t>> m_lists;
    std::vector<uint32_t> m_positions;
    std::vector<Door> m_doors;
};

} // namespace port
