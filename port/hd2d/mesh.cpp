// SPDX-License-Identifier: GPL-3.0-only
#include "mesh.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace port {
namespace {
    // The viewer's own framing (3d.html): this many columns and rows each side of its middle, on its 1600 x 1200 canvas
    constexpr float kHalfView = 240.0f, kHalfRows = 180.0f;
    constexpr float kRowMiddle = 112.0f;
    constexpr float kScreen = 4.0f / 3.0f; // the shape the picture is shown in
    constexpr float kBig = 1.2f;         // the viewer's "size at front" (the back as much smaller)
    constexpr float kSunAcross = 0.42f, kSunDown = 0.17f;
    constexpr int kBoard = 384, kRows = 224;
    constexpr uint32_t kLessEqual = 1, kWrite = 2, kColour = 4, kUnmarked = 8, kMark = 16, kBias = 32, kScissor = 64;
    constexpr uint32_t kDepth = 128, kBlend = 256, kShadow = 512; // (the game's own draws')
    constexpr int kMovingVertices = 4096;

    struct Reader {
        const uint8_t *at, *end;
        bool ok = true;
        const uint8_t *Take(size_t n) {
            if (!ok || static_cast<size_t>(end - at) < n) {
                ok = false;
                return nullptr;
            }
            const uint8_t *p = at;
            at += n;
            return p;
        }
        uint32_t Word() {
            const uint8_t *p = Take(4);
            uint32_t v = 0;
            if (p) {
                memcpy(&v, p, 4);
            }
            return v;
        }
        bool Into(void *to, size_t n) {
            const uint8_t *p = Take(n);
            if (p && n) {
                memcpy(to, p, n);
            }
            return p != nullptr;
        }
    };

    bool Upload(SDL_GPUDevice *device, SDL_GPUTexture *texture, SDL_GPUBuffer *buffer, const void *data, Uint32 size, int width, int height) {
        SDL_GPUTransferBufferCreateInfo info = {};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = size;
        SDL_GPUTransferBuffer *from = SDL_CreateGPUTransferBuffer(device, &info);
        void *to = from ? SDL_MapGPUTransferBuffer(device, from, false) : nullptr;
        SDL_GPUCommandBuffer *commands = to ? SDL_AcquireGPUCommandBuffer(device) : nullptr;
        if (commands) {
            memcpy(to, data, size);
            SDL_UnmapGPUTransferBuffer(device, from);
            SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
            if (texture) {
                const SDL_GPUTextureTransferInfo source = {from, 0, static_cast<Uint32>(width), static_cast<Uint32>(height)};
                SDL_GPUTextureRegion region = {};
                region.texture = texture;
                region.w = static_cast<Uint32>(width);
                region.h = static_cast<Uint32>(height);
                region.d = 1;
                SDL_UploadToGPUTexture(copy, &source, &region, false);
            } else {
                const SDL_GPUTransferBufferLocation source = {from, 0};
                const SDL_GPUBufferRegion region = {buffer, 0, size};
                SDL_UploadToGPUBuffer(copy, &source, &region, false);
            }
            SDL_EndGPUCopyPass(copy);
            SDL_SubmitGPUCommandBuffer(commands);
        }
        SDL_ReleaseGPUTransferBuffer(device, from);
        return commands != nullptr;
    }
} // namespace

bool Mesh::Open(SDL_GPUDevice *device, const unsigned char *vert, size_t vertSize, const unsigned char *frag, size_t fragSize) {
    Close();
    m_device = device;
    SDL_GPUShaderCreateInfo info = {};
    info.entrypoint = "main";
    info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    info.code = vert;
    info.code_size = vertSize;
    info.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    info.num_uniform_buffers = 1;
    m_vert = SDL_CreateGPUShader(device, &info);
    info.code = frag;
    info.code_size = fragSize;
    info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    info.num_uniform_buffers = 2;
    info.num_samplers = 1;
    m_frag = SDL_CreateGPUShader(device, &info);
    SDL_GPUSamplerCreateInfo sampler = {};
    sampler.min_filter = sampler.mag_filter = SDL_GPU_FILTER_NEAREST;
    sampler.address_mode_u = sampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    m_sampler = SDL_CreateGPUSampler(device, &sampler);
    if (!SDL_GPUTextureSupportsFormat(device, m_depthFormat, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
        m_depthFormat = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
    }
    SDL_GPUBufferCreateInfo buffer = {};
    buffer.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    buffer.size = kMovingVertices * sizeof(Vertex);
    m_moving = SDL_CreateGPUBuffer(device, &buffer);
    SDL_GPUTransferBufferCreateInfo upload = {};
    upload.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    upload.size = buffer.size;
    m_movingUpload = SDL_CreateGPUTransferBuffer(device, &upload);
    return m_vert && m_frag && m_sampler && m_moving && m_movingUpload;
}

void Mesh::Free() {
    for (SDL_GPUTexture *t : m_textures) {
        SDL_ReleaseGPUTexture(m_device, t);
    }
    m_textures.clear();
    SDL_ReleaseGPUBuffer(m_device, m_stage);
    m_stage = nullptr;
    m_loaded = false;
}

void Mesh::Close() {
    if (!m_device) {
        return;
    }
    Free();
    for (auto &[flags, pipeline] : m_pipelines) {
        SDL_ReleaseGPUGraphicsPipeline(m_device, pipeline);
    }
    m_pipelines.clear();
    SDL_ReleaseGPUShader(m_device, m_vert);
    SDL_ReleaseGPUShader(m_device, m_frag);
    SDL_ReleaseGPUSampler(m_device, m_sampler);
    SDL_ReleaseGPUTexture(m_device, m_depth);
    SDL_ReleaseGPUBuffer(m_device, m_moving);
    SDL_ReleaseGPUTransferBuffer(m_device, m_movingUpload);
    m_vert = m_frag = nullptr;
    m_sampler = nullptr;
    m_depth = nullptr;
    m_moving = nullptr;
    m_movingUpload = nullptr;
    m_device = nullptr;
    m_place = -1;
    m_width = m_height = 0;
}

bool Mesh::Load(int place) {
    if (place == m_place) {
        return m_loaded;
    }
    Free();
    m_place = place;
    m_art.clear();
    const std::string path = "stage-viewer/baked/" + std::to_string(place / 16) + "_" + std::to_string(place % 16) + ".hd2m";
    std::ifstream file(path, std::ios::binary);
    const std::vector<uint8_t> packed{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    uint32_t head[3] = {};
    if (packed.size() > sizeof(head)) {
        memcpy(head, packed.data(), sizeof(head));
    }
    if (head[0] != 0x4d324448 || head[1] != 2 || head[2] > (1u << 30)) {
        fprintf(stderr, "HD-2D: no recording of this area (%s: node port/hd2d/bake.js stage-viewer stage-viewer/baked)\n", path.c_str());
        return false;
    }
    std::vector<uint8_t> raw(head[2]);
    uLongf size = raw.size();
    if (uncompress(raw.data(), &size, packed.data() + sizeof(head), static_cast<uLong>(packed.size() - sizeof(head))) != Z_OK || size != raw.size()) {
        return false;
    }
    Reader in = {raw.data(), raw.data() + raw.size()};
    in.Into(m_meta, sizeof(m_meta));
    for (uint32_t n = in.Word(); in.ok && n; n--) {
        const uint32_t w = in.Word(), h = in.Word();
        const uint8_t *pixels = w && h && w <= 16384 && h <= 4096 ? in.Take(static_cast<size_t>(w) * h * 4) : nullptr;
        if (!pixels) {
            return false;
        }
        SDL_GPUTextureCreateInfo info = {};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = w;
        info.height = h;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        SDL_GPUTexture *texture = SDL_CreateGPUTexture(m_device, &info);
        if (!texture || !Upload(m_device, texture, nullptr, pixels, w * h * 4, static_cast<int>(w), static_cast<int>(h))) {
            return false;
        }
        m_textures.push_back(texture);
        m_art.push_back({static_cast<uint32_t>(m_textures.size() - 1), std::vector<uint32_t>(static_cast<size_t>(w) * h), {}, static_cast<int>(w), static_cast<int>(h)});
        memcpy(m_art.back().pixels.data(), pixels, static_cast<size_t>(w) * h * 4);
    }
    const uint32_t floats = in.Word();
    const uint8_t *vertices = floats && floats < (1u << 26) ? in.Take(static_cast<size_t>(floats) * 4) : nullptr;
    if (!vertices) {
        return false;
    }
    SDL_GPUBufferCreateInfo buffer = {};
    buffer.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    buffer.size = floats * 4;
    m_stage = SDL_CreateGPUBuffer(m_device, &buffer);
    if (!m_stage || !Upload(m_device, nullptr, m_stage, vertices, floats * 4, 0, 0)) {
        return false;
    }
    const uint32_t blocks = in.Word();
    m_blocks.assign(in.ok && blocks < (1u << 20) ? blocks : 0, {});
    for (Block &b : m_blocks) {
        in.Into(b.v, sizeof(b.v)); // (27 is written again each frame)
    }
    const uint32_t commands = in.Word();
    m_commands.assign(in.ok && commands < (1u << 22) ? commands : 0, {});
    in.Into(m_commands.data(), m_commands.size() * sizeof(Command));
    static_assert(sizeof(Command) == 32);
    for (Command &c : m_commands) {
        c.first /= 5;
        if (c.texture >= m_textures.size() || c.open >= m_textures.size() || c.uniforms >= m_blocks.size() || (c.first + c.count) * 5 > floats) {
            return false;
        }
    }
    const uint32_t lists = in.Word();
    m_lists.assign(in.ok && lists < (1u << 20) ? lists : 0, {});
    for (std::vector<uint32_t> &list : m_lists) {
        const uint32_t n = in.Word();
        list.assign(in.ok && n < 4096 ? n : 0, 0);
        in.Into(list.data(), list.size() * 4);
        if (std::any_of(list.begin(), list.end(), [&](uint32_t i) { return i >= m_commands.size(); })) {
            return false;
        }
    }
    const uint32_t positions = in.Word();
    m_positions.assign(in.ok && positions < (1u << 20) ? positions : 0, 0);
    in.Into(m_positions.data(), m_positions.size() * 4);
    const uint32_t doors = in.Word();
    m_doors.assign(in.ok && doors < 16 ? doors : 0, {});
    for (Door &d : m_doors) {
        in.Into(&d.x0, 5 * sizeof(float));
    }
    m_loaded = in.ok && !m_positions.empty() && std::all_of(m_positions.begin(), m_positions.end(), [&](uint32_t i) { return i < m_lists.size(); });
    // the art's textures: those drawn as the area's own columns, one texel each
    std::vector<bool> art(m_textures.size(), false);
    for (const Command &c : m_commands) {
        if (!m_loaded) {
            break;
        }
        const float *piece = m_blocks[c.uniforms].v[1];
        if (piece[0] == m_meta[16] && piece[1] == m_meta[17] && piece[2] == 0 && m_art[c.texture].width == static_cast<int>(m_meta[17]) &&
            m_art[c.texture].height == kRows) {
            art[c.texture] = art[c.open] = true;
        }
    }
    std::vector<Art> held;
    for (size_t i = 0; i < m_art.size(); i++) {
        if (i < art.size() && art[i]) {
            m_art[i].shown = m_art[i].pixels;
            held.push_back(std::move(m_art[i]));
        }
    }
    m_art = std::move(held);
    m_changed = 0;
    return m_loaded;
}

// The game's changes laid over the area's art: the columns of the board's screen (from `left`) made anew, each pixel where
// the art has one; columns the screen has left stay as they were last seen
void Mesh::Lay(SDL_GPUCommandBuffer *commands, const std::vector<Change> &changes, int left) {
    uint64_t sum = 1469598103934665603u;
    for (const Change &c : changes) {
        sum = (sum ^ (static_cast<uint64_t>(c.x) << 40 ^ static_cast<uint64_t>(c.y) << 32 ^ c.rgba)) * 1099511628211u;
    }
    if (sum == m_changed) {
        return;
    }
    m_changed = sum;
    const int origin = static_cast<int>(m_meta[16]);
    for (Art &a : m_art) {
        std::vector<uint32_t> now = a.shown;
        const size_t width = static_cast<size_t>(a.width);
        const int from = std::clamp(left - origin, 0, a.width), to = std::clamp(left + kBoard - origin, 0, a.width);
        for (size_t y = 0; y < static_cast<size_t>(a.height); y++) {
            std::copy_n(a.pixels.data() + y * width + from, to - from, now.data() + y * width + from);
        }
        for (const Change &c : changes) {
            const int x = c.x - origin;
            if (x >= 0 && x < a.width && c.y >= 0 && c.y < a.height && (now[c.y * width + x] >> 24)) {
                now[c.y * width + x] = c.rgba;
            }
        }
        if (now == a.shown) {
            continue;
        }
        a.shown = std::move(now);
        const Uint32 size = static_cast<Uint32>(a.shown.size() * 4);
        SDL_GPUTransferBufferCreateInfo info = {};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = size;
        SDL_GPUTransferBuffer *up = SDL_CreateGPUTransferBuffer(m_device, &info);
        void *mapped = up ? SDL_MapGPUTransferBuffer(m_device, up, false) : nullptr;
        if (!mapped) {
            SDL_ReleaseGPUTransferBuffer(m_device, up);
            continue;
        }
        memcpy(mapped, a.shown.data(), size);
        SDL_UnmapGPUTransferBuffer(m_device, up);
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
        const SDL_GPUTextureTransferInfo source = {up, 0, static_cast<Uint32>(a.width), static_cast<Uint32>(a.height)};
        SDL_GPUTextureRegion region = {};
        region.texture = m_textures[a.texture];
        region.w = static_cast<Uint32>(a.width);
        region.h = static_cast<Uint32>(a.height);
        region.d = 1;
        SDL_UploadToGPUTexture(copy, &source, &region, false);
        SDL_EndGPUCopyPass(copy);
        SDL_ReleaseGPUTransferBuffer(m_device, up);
    }
}

SDL_GPUGraphicsPipeline *Mesh::Pipeline(uint32_t flags) {
    const auto found = m_pipelines.find(flags);
    if (found != m_pipelines.end()) {
        return found->second;
    }
    SDL_GPUColorTargetDescription target = {};
    target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    target.blend_state.enable_color_write_mask = true;
    target.blend_state.color_write_mask = flags & kColour ? 0xF : 0;
    if (flags & kBlend) {
        target.blend_state.enable_blend = true;
        target.blend_state.src_color_blendfactor = target.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        target.blend_state.dst_color_blendfactor = target.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        target.blend_state.color_blend_op = target.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    const SDL_GPUVertexBufferDescription buffer = {0, sizeof(Vertex), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    const SDL_GPUVertexAttribute attributes[] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0}, {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 12}};
    SDL_GPUGraphicsPipelineCreateInfo info = {};
    info.vertex_shader = m_vert;
    info.fragment_shader = m_frag;
    info.vertex_input_state = {&buffer, 1, attributes, 2};
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.target_info.color_target_descriptions = &target;
    info.target_info.num_color_targets = 1;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = m_depthFormat;
    info.rasterizer_state.enable_depth_clip = true;
    if (flags & kBias) { // (a wall a hair behind what lies on the same surface)
        info.rasterizer_state.enable_depth_bias = true;
        info.rasterizer_state.depth_bias_constant_factor = 2000.0f;
        info.rasterizer_state.depth_bias_slope_factor = 1.0f;
    }
    SDL_GPUDepthStencilState &ds = info.depth_stencil_state;
    ds.enable_depth_test = true;
    ds.enable_depth_write = (flags & kWrite) != 0;
    ds.compare_op = flags & kLessEqual ? SDL_GPU_COMPAREOP_LESS_OR_EQUAL : SDL_GPU_COMPAREOP_ALWAYS;
    // Bit 0 of the stencil: a pixel the game draws over the fighters. Bit 1: in a shadow already
    ds.enable_stencil_test = true;
    SDL_GPUStencilOpState op = {SDL_GPU_STENCILOP_KEEP, SDL_GPU_STENCILOP_REPLACE, SDL_GPU_STENCILOP_KEEP, SDL_GPU_COMPAREOP_ALWAYS};
    ds.compare_mask = ds.write_mask = 0xFF;
    if (flags & kUnmarked) {
        op.compare_op = SDL_GPU_COMPAREOP_EQUAL;
        op.pass_op = SDL_GPU_STENCILOP_KEEP;
        ds.compare_mask = 1;
    }
    if (flags & kShadow) {
        op.compare_op = SDL_GPU_COMPAREOP_EQUAL;
        op.pass_op = SDL_GPU_STENCILOP_INVERT;
        ds.compare_mask = 3;
        ds.write_mask = 2;
    }
    if (flags & kDepth) { // (the game's own: the stencil left alone)
        op.pass_op = SDL_GPU_STENCILOP_KEEP;
    }
    ds.front_stencil_state = ds.back_stencil_state = op;
    SDL_GPUGraphicsPipeline *made = SDL_CreateGPUGraphicsPipeline(m_device, &info);
    if (!made) {
        fprintf(stderr, "HD-2D: %s\n", SDL_GetError());
    }
    return m_pipelines[flags] = made;
}

void Mesh::Draw(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, int width, int height, const Shown &shown) {
    if (!m_loaded) {
        return;
    }
    if (width != m_width || height != m_height) {
        SDL_ReleaseGPUTexture(m_device, m_depth);
        SDL_GPUTextureCreateInfo info = {};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = m_depthFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        info.width = static_cast<Uint32>(width);
        info.height = static_cast<Uint32>(height);
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_depth = SDL_CreateGPUTexture(m_device, &info);
        m_width = width;
        m_height = height;
    }
    if (shown.changes) {
        Lay(commands, *shown.changes, shown.camera);
    }
    const float wall = m_meta[0], horizon = m_meta[1], deep = m_meta[2], lowered = m_meta[4], lifted = m_meta[5], foot = m_meta[6];
    const float back = m_meta[7], front = m_meta[8];
    const int lo = static_cast<int>(m_meta[9]), hi = static_cast<int>(m_meta[10]);
    const float leftEnd = m_meta[14], rightEnd = m_meta[15]; // (nothing is drawn past these columns)
    // ...nor past the two edges of the board's screen: black beside the back of the picture
    const float seenLeft = std::max(leftEnd, static_cast<float>(shown.camera));
    const float seenRight = std::min(rightEnd, static_cast<float>(shown.camera + kBoard));
    const float floorY = wall - horizon;
    // the camera: the picture is centred on the board's screen, which fills its width at the front of the floor
    const int centre = std::clamp(shown.camera + kBoard / 2, lo, hi);
    const std::vector<uint32_t> &list = m_lists[m_positions[static_cast<size_t>(centre - lo)]];
    const float camera = static_cast<float>(centre), turn = std::clamp(shown.turn, -0.2f, 0.2f);
    const float halfW = kHalfView * std::clamp(shown.back, 0.6f, 1.6f), halfH = halfW * kHalfRows / kHalfView;
    const float rowMiddle = kRowMiddle + kHalfRows - halfH; // (the mouse pulls back, the bottom of the view held)
    // the stage is the viewer's picture, its pixels square
    const int band = static_cast<int>(std::lround(static_cast<float>(height) * (2.0f * kHalfRows) / (2.0f * kHalfView) * kScreen)), above = (height - band) / 2;
    const float view[3][4] = {{camera, turn, horizon, deep}, {lowered, lifted, 0, 0}, {halfW, rowMiddle, halfH, 0}};
    const float flatView[3][4] = {{camera, turn, horizon, deep}, {0, 0, 1, 0}, {halfW, rowMiddle, halfH, 0}};
    const auto depthOf = [&](float line) { return deep * floorY / std::max(line - horizon, 8.0f); };

    // The game's own pieces: the shadows, the figures, what hangs over the stage, the panel
    std::vector<Vertex> moving;
    const auto quad = [&](const Vertex &a, const Vertex &b, const Vertex &c, const Vertex &d) {
        for (const Vertex &v : {a, b, c, a, c, d}) {
            moving.push_back(v);
        }
    };
    struct Part {
        float ground;
        int slot;
        size_t shadow, shadowCount, body;
    };
    std::vector<Part> parts;
    for (const Figure &f : *shown.figures) {
        if (moving.size() + 6 * 64 > kMovingVertices - 64) {
            break;
        }
        const float line = std::max(f.ground, horizon + 8.0f);
        const float t = std::clamp((line - back) / std::max(1.0f, front - back), 0.0f, 1.0f);
        const float size = 1.0f + (kBig - 1.0f) * (2.0f * t - 1.0f), z = depthOf(line), k = z / deep * size;
        // (its turn among the figures and pieces: what the game draws under the others goes before any of them over it)
        float turnAt = line;
        for (const Figure &o : *shown.figures) {
            const float other = std::max(o.ground, horizon + 8.0f);
            if (f.under && !o.under && std::fabs(o.x - f.x) < 96.0f && other <= line && other > line - 40.0f) {
                turnAt = std::min(turnAt, other - 0.5f);
            }
        }
        Part part = {turnAt, f.slot, moving.size(), 0, 0};
        // its shadow: the picture laid from its feet, back and across over the floor, then up the wall
        // (one standing farther than the wall's line, on a walkway behind it, has floor behind them and no wall)
        const float stop = line < wall ? horizon + 8.0f : wall;
        const float toWall = std::max(0.0f, (line - stop) / kSunDown);
        const auto cast = [&](float column, float h) {
            const float dx = column - f.card, tall = h * size;
            if (tall <= toWall) {
                const float at = line - tall * kSunDown;
                return Vertex{f.x + (dx + h * kSunAcross) * k, floorY, depthOf(std::max(at, stop)), column, f.ground - h};
            }
            return Vertex{f.x + (dx * size + toWall / std::max(size, 0.1f) * kSunAcross), floorY - (tall - toWall) * 0.8f, depthOf(stop), column, f.ground - h};
        };
        for (float h = 0.0f; h < f.ground; h += 8.0f) {
            const float to = std::min(f.ground, h + 8.0f);
            quad(cast(0, to), cast(kBoard, to), cast(kBoard, h), cast(0, h));
        }
        part.shadowCount = moving.size() - part.shadow;
        part.body = moving.size();
        const float c = std::cos(turn), s = std::sin(turn);
        const auto at = [&](float u, float v) {
            const float dx = (u - f.card) * k;
            return Vertex{f.x + dx * c, floorY + (v - f.ground) * k, z - dx * s, u, v};
        };
        quad(at(0, 0), at(kBoard, 0), at(kBoard, kRows), at(0, kRows));
        parts.push_back(part);
    }
    std::stable_sort(parts.begin(), parts.end(), [](const Part &a, const Part &b) { return a.ground < b.ground; });
    const size_t rest = moving.size();
    {
        const float left = static_cast<float>(shown.camera - shown.restSide), right = left + static_cast<float>(shown.restColumns), columns = static_cast<float>(shown.restColumns);
        quad({left, -horizon, deep, 0, 0}, {right, -horizon, deep, columns, 0}, {right, kRows - horizon, deep, columns, kRows}, {left, kRows - horizon, deep, 0, kRows});
    }
    const size_t panelShadow = moving.size();
    for (int pass = 0; pass < 2; pass++) {
        const float x = pass ? 0.0f : 2.0f * 2.5f / kBoard, y = pass ? 0.0f : -2.0f * 3.0f / kRows;
        const float w = (4.0f / 3.0f) / kScreen; // (the readouts keep the board's screen's shape, in the middle)
        quad({-w + x * w, 1 + y, 0, 0, 0}, {w + x * w, 1 + y, 0, 1, 0}, {w + x * w, -1 + y, 0, 1, 1}, {-w + x * w, -1 + y, 0, 0, 1});
    }
    if (void *to = SDL_MapGPUTransferBuffer(m_device, m_movingUpload, true)) {
        memcpy(to, moving.data(), moving.size() * sizeof(Vertex));
        SDL_UnmapGPUTransferBuffer(m_device, m_movingUpload);
        SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
        const SDL_GPUTransferBufferLocation from = {m_movingUpload, 0};
        const SDL_GPUBufferRegion region = {m_moving, 0, static_cast<Uint32>(moving.size() * sizeof(Vertex))};
        SDL_UploadToGPUBuffer(copy, &from, &region, true);
        SDL_EndGPUCopyPass(copy);
    }

    // the light: the stage's all over and its lamps; the figures' own
    struct Light {
        float tone[4], lamp[24][4], hue[24][4], count[4];
    };
    static Light stage, figure, plain;
    stage = figure = plain = {};
    for (int i = 0; i < 3; i++) {
        stage.tone[i] = shown.air[i];
        plain.tone[i] = 1.0f;
    }
    figure.tone[0] = figure.tone[1] = shown.night ? 0.70f : 1.02f;
    figure.tone[2] = shown.night ? 0.92f : 1.02f;
    size_t lamps = shown.night ? std::min<size_t>(shown.lamps->size(), 24) : 0;
    for (size_t i = 0; i < lamps; i++) {
        memcpy(stage.lamp[i], (*shown.lamps)[i].at, sizeof(stage.lamp[i]));
        memcpy(stage.hue[i], (*shown.lamps)[i].hue, sizeof(stage.hue[i]));
    }
    stage.count[0] = static_cast<float>(lamps);

    SDL_GPUColorTargetInfo colour = {};
    colour.texture = target;
    colour.load_op = SDL_GPU_LOADOP_CLEAR;
    colour.clear_color = {0, 0, 0, 1};
    colour.store_op = SDL_GPU_STOREOP_STORE;
    colour.cycle = true;
    SDL_GPUDepthStencilTargetInfo ds = {};
    ds.texture = m_depth;
    ds.clear_depth = 1.0f;
    ds.load_op = SDL_GPU_LOADOP_CLEAR;
    ds.store_op = SDL_GPU_STOREOP_DONT_CARE;
    ds.stencil_load_op = SDL_GPU_LOADOP_CLEAR;
    ds.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    ds.cycle = true;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &colour, 1, &ds);

    const SDL_GPUViewport stageBand = {0, static_cast<float>(above), static_cast<float>(width), static_cast<float>(band), 0, 1};
    SDL_SetGPUViewport(pass, &stageBand);

    // the stage's part of the picture: nothing below the art's foot
    const auto pixel = [&](float column) { return (column / halfW + 1.0f) * 0.5f * static_cast<float>(width); }; // (from the camera)
    const int x0 = 0, x1 = width;
    const int y1 = std::clamp(static_cast<int>(std::lround(((foot - rowMiddle) / halfH + 1.0f) * 0.5f * static_cast<float>(band))), 0, band);
    const auto scissor = [&](int a, int b, int h) {
        const SDL_Rect r = {a, above, std::max(0, b - a), h};
        SDL_SetGPUScissor(pass, &r);
    };
    const auto draw = [&](uint32_t flags, SDL_GPUBuffer *buffer, SDL_GPUTexture *texture, const Block &block, const Light &light,
                          uint32_t from, uint32_t count, bool flat = false) {
        SDL_GPUGraphicsPipeline *pipeline = Pipeline(flags);
        if (!pipeline || !count) {
            return;
        }
        SDL_BindGPUGraphicsPipeline(pass, pipeline);
        SDL_SetGPUStencilReference(pass, flags & kMark ? 1 : 0);
        const SDL_GPUBufferBinding binding = {buffer, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
        const SDL_GPUTextureSamplerBinding sampled = {texture, m_sampler};
        SDL_BindGPUFragmentSamplers(pass, 0, &sampled, 1);
        SDL_PushGPUVertexUniformData(commands, 0, flat ? flatView : view, sizeof(view));
        SDL_PushGPUFragmentUniformData(commands, 0, &block, sizeof(block));
        SDL_PushGPUFragmentUniformData(commands, 1, &light, sizeof(light));
        SDL_DrawGPUPrimitives(pass, count, 1, from, 0);
    };
    const auto own = [&](int mode, float origin, float across, float top, float down) {
        Block b = {};
        const float kind[4] = {static_cast<float>(mode), 0, -1e9f, 1e9f}, piece[4] = {origin, across, top, down}, room[4] = {wall, horizon, deep, camera};
        memcpy(b.v[0], kind, sizeof(kind));
        memcpy(b.v[1], piece, sizeof(piece));
        memcpy(b.v[2], room, sizeof(room));
        b.v[27][0] = camera;
        b.v[27][1] = seenLeft;
        b.v[27][2] = seenRight;
        return b;
    };
    const auto atlas = [&](int mode, int slot) {
        return own(mode, static_cast<float>(-(slot % 4) * kBoard), 4 * kBoard, static_cast<float>(-(slot / 4) * kRows), 4 * kRows);
    };

    // A door breaks open as a player reaches its foot
    for (Door &d : m_doors) {
        for (const Figure &f : *shown.figures) {
            const float along = std::clamp((f.ground - d.far) / std::max(1.0f, d.near - d.far), 0.0f, 1.0f);
            d.opened = d.opened || (f.player && f.x >= d.x0 + along * (d.mid - d.x0) - 24 && f.x < d.x1 + 48);
        }
    }

    bool shadowed = false;
    size_t next = 0;
    const auto shadows = [&]() {
        if (shadowed) {
            return;
        }
        shadowed = true;
        stage.count[1] = 0.65f;
        for (const Part &p : parts) {
            Light light = stage;
            light.count[1] = 0.65f;
            scissor(x0, x1, y1);
            draw(kColour | kShadow | kBlend, m_moving, shown.actors, atlas(9, p.slot), light, static_cast<uint32_t>(p.shadow), static_cast<uint32_t>(p.shadowCount));
        }
    };
    const auto figures = [&](float before) {
        for (; next < parts.size() && parts[next].ground < before; next++) {
            scissor(x0, x1, y1);
            draw(kWrite | kColour | kUnmarked | kDepth, m_moving, shown.actors, atlas(0, parts[next].slot), figure, static_cast<uint32_t>(parts[next].body), 6);
        }
    };
    for (uint32_t i : list) {
        const Command &c = m_commands[i];
        if (c.foot >= 0) { // (a standing piece: the figures farther than it first)
            shadows();
            figures(c.foot);
        }
        Block block = m_blocks[c.uniforms];
        block.v[27][0] = camera;
        block.v[27][1] = seenLeft;
        block.v[27][2] = seenRight;
        uint32_t texture = c.texture;
        if (c.open != c.texture) {
            for (const Door &d : m_doors) {
                if (d.opened && d.x0 == block.v[1][0]) {
                    texture = c.open;
                }
            }
        }
        if (c.flags & kScissor) { // (a room's wall stops at its side walls' ends: the viewer's pixels)
            const int a = std::max(x0, static_cast<int>(std::lround(pixel((c.left - 800) * kHalfView / 800.0f))));
            const int b = std::min(x1, static_cast<int>(std::lround(pixel((c.right - 800) * kHalfView / 800.0f))));
            scissor(a, b, y1);
        } else {
            scissor(x0, x1, y1);
        }
        draw(c.flags & (kLessEqual | kWrite | kColour | kUnmarked | kMark | kBias), m_stage, m_textures[texture], block, stage, c.first, c.count);
    }
    shadows();
    figures(1e9f);
    scissor(x0, x1, y1);
    draw(kColour | kDepth, m_moving, shown.rest, own(0, 0, static_cast<float>(shown.restColumns), 0, kRows), stage, static_cast<uint32_t>(rest), 6);
    const SDL_GPUViewport whole = {0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    SDL_SetGPUViewport(pass, &whole);
    const SDL_Rect all = {0, 0, width, height};
    SDL_SetGPUScissor(pass, &all);
    Block panel = own(9, 0, 1, 0, 1);
    Block text = own(8, 0, 1, 0, 1);
    for (Block *b : {&panel, &text}) { // (the readouts' places are the picture's, not the stage's: never cut)
        b->v[27][1] = -1e9f;
        b->v[27][2] = 1e9f;
    }
    Light half = plain;
    half.count[1] = 0.6f;
    draw(kColour | kBlend | kDepth, m_moving, shown.panel, panel, half, static_cast<uint32_t>(panelShadow), 6, true);
    draw(kColour | kBlend | kDepth, m_moving, shown.panel, text, plain, static_cast<uint32_t>(panelShadow + 6), 6, true);
    SDL_EndGPURenderPass(pass);
}

} // namespace port
