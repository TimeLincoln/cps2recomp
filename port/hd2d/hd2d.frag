#version 450
// SPDX-License-Identifier: GPL-3.0-only
// The stage viewer's surfaces (viewer3d.html's fragment shader: `mode` 0 to 5 are its own, keep them the same), then
// what the game's picture has over them: the shadows' black (`mode` 9) and the stage's light.
layout(location = 0) in vec3 world;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec4 colour;
layout(set = 2, binding = 0) uniform sampler2D art_;
layout(set = 3, binding = 0) uniform Draw {
    vec4 kind;  // mode, over, cut's two ends
    vec4 piece; // origin, width, top, tall
    vec4 room;  // wall, horizon, deep, ref
    vec4 slant; // shear, shearFrom, shearTo, shearAt
    vec4 eased; // shearTill, shearEase's two, tint
    vec4 fence;
    vec4 posts; // ... and the doors' number
    vec4 doorAt[4], doorIs[4], doorFloor[4], doorBend[4], carpet[4];
    vec4 camAt; // the camera's column; the first and last columns drawn
    vec4 shutL, shutR; // a room's end walls in the world: column and depth of each one's two ends (all 0: none)
};
layout(set = 3, binding = 1) uniform Light {
    vec4 tone;          // what all is multiplied by; night
    vec4 lamp[24], hue[24]; // where, how far; the colour, lies on the floor
    vec4 count;         // lamps, how solid black `mode` 9 is
};

void main() {
    const int mode = int(kind.x);
    const float origin = piece.x, width = piece.y, top = piece.z, tall = piece.w;
    // (nothing past the columns the game's camera can show; what is farther than the wall is cut where it stands on the picture)
    const float seen = world.z > room.z ? camAt.x + (world.x - camAt.x) * room.z / world.z : world.x;
    if (seen < camAt.y || seen > camAt.z) discard;
    if (mode == 9) {
        const vec4 t = texture(art_, vec2((uv.x - origin) / width, (uv.y - top) / tall));
        if (uv.x < origin || uv.x >= origin + width || uv.y < top || uv.y >= top + tall || t.a < 0.5) discard;
        colour = vec4(0.0, 0.0, 0.0, count.y);
        return;
    }
    if (mode == 8) { // (the panel: see-through as its pixels are)
        colour = texture(art_, uv);
        return;
    }
    for (int side = 0; side < 2; side++) { // (outside a room's end walls: black)
        const vec4 s = side == 0 ? shutL : shutR;
        if (s.y > 0.0) {
            const float at = mix(s.x, s.z, clamp((world.z - s.y) / (s.w - s.y), 0.0, 1.0));
            if (side == 0 ? world.x < at - 0.75 : world.x > at + 0.75) discard;
        }
    }
    if (world.x < kind.z || world.x > kind.w) discard; // (past the section's ends: only the far layer)
    const float wall = room.x, horizon = room.y, deep = room.z, ref = room.w;
    const float shear = slant.x, shearFrom = slant.y, shearTo = slant.z, shearAt = slant.w, shearTill = eased.x, tint = eased.w;
    vec2 p = uv;
    if (mode == 1) {        // the floor laid flat: the art's column is the world's
        const float line = horizon + world.y * deep / world.z;
        // (only the painted slant is taken out, from shearFrom to shearTo, eased so no edge shows where it starts or ends)
        const float part = clamp((world.x - shearFrom) / eased.y, 0.0, 1.0) * clamp((shearTo - world.x) / eased.z, 0.0, 1.0);
        p = vec2(world.x - shear * (min(line, shearTill) - shearAt) * part, line);
        if (shearTill < 1e8 && world.x < shearTo && p.x > shearTo) p.x = shearTo - 128.0 + mod(p.x - shearTo, 128.0);
        for (int i = 0; i < int(posts.w); i++) { // one surface meets the other at a doorway's foot
            const vec4 a = doorAt[i], f = doorFloor[i];
            const float t = doorIs[i].x, L = doorIs[i].y;
            if (line < a.w || p.x <= a.x - 228.0 || p.x >= a.z + 244.0) continue;
            const bool flip = doorIs[i].w > 0.5;
            const float side = flip ? a.z - a.y : a.y - a.x;
            const float along = clamp((line - a.w) * side / (L - a.w), 0.0, side);
            const vec3 b = doorBend[i].xyz;
            const float u = !flip ? 0.0 : line >= b.z ? a.y + (b.x - a.y) * clamp((L - line) / (L - b.z), 0.0, 1.0) : a.z - (a.z - b.y) * clamp((line - a.w) / (b.z - a.w), 0.0, 1.0);
            const float edge = camAt.x + ((flip ? u : (t < 0.0 ? a.x + a.z - a.y : a.x) + along * t) - camAt.x + doorIs[i].z) * world.z / deep;
            bool past = world.x > edge;
            if (flip && carpet[i].y > 0.0 && line >= carpet[i].y) { // (the carpet ends on the gate's threshold)
                const vec3 c = carpet[i].xyz;
                const float za = deep * (wall - horizon) / (224.0 - horizon), zb = deep * (wall - horizon) / (c.y - horizon);
                const float xa = camAt.x + (c.x - camAt.x + doorIs[i].z) * za / deep, xb = camAt.x + (c.z - camAt.x + doorIs[i].z) * zb / deep;
                past = world.x >= mix(xa, xb, (world.z - za) / (zb - za));
            }
            if (past) { if (p.x < a.z) p.x = f.z + mod(p.x - f.z, f.w); }
            else if (p.x >= a.x) p.x = f.x + mod(p.x - f.x, f.y);
            break;
        }
    } else if (mode == 2) { // perspective painted into the art: read it as the camera it was painted for sees this point
        p = vec2(ref + (world.x - ref) * deep / world.z, horizon + world.y * deep / world.z);
    } else if (mode == 3) { // the fence going on past its art: fixed to the wall with it
        const float reach = uv.x - fence.x;
        if (reach < 1.0) discard;
        const float x = fence.x + 1.0 / (posts.x + mod(1.0 / reach - posts.y, posts.z));
        p = vec2(x, fence.y + (uv.y - fence.y) * (x - fence.x) / reach);
        if (p.y >= fence.w) discard;
    } else if (mode == 4) { // the junk under the fence, on the fence's plane
        const float reach = uv.x - fence.x;
        if (reach < 1.0) discard;
        const float size = reach / posts.x;
        p = vec2(posts.y + mod(fence.z - posts.y - posts.x * (1.0 / size - 1.0), posts.z), fence.y + (uv.y - fence.y) / size);
        if (p.y < fence.y || p.y >= fence.w) discard;
    }
    if (mode == 5) {        // the painted fence, let down
        if (world.y + horizon < 0.0) discard;
        if (p.y < 0.0) p = vec2(p.x - 0.5 * p.y, 0.5);
    }
    if (p.x < origin || p.x >= origin + width || p.y < top || p.y >= top + tall) discard;
    vec4 t = texture(art_, vec2((p.x - origin) / width, (p.y - top) / tall));
    if (t.a < 0.5) discard;
    if (int(kind.y) == 1 && t.a > 0.998) discard; // (only what the game draws over the fighters)
    if (mode == 3 && p.y >= 92.0 && max(t.r, max(t.g, t.b)) > 0.15 &&
        !(t.r - t.g > 0.15 && (abs(p.x - 129.9) < 4.0 || abs(p.x - 146.4) < 6.0))) discard;
    if (mode == 4 && p.x >= 167.0 && p.y >= 112.0 && p.y < 137.0 && t.r - t.g > 0.08) t.rgb = vec3(0.063);
    if (mode == 5 && uv.y < 0.0 && t.r - t.g < 0.15) discard;

    // the light: the stage's own all over, and at night its lamps (where the art has their column and line)
    vec3 light = tone.rgb, glow = vec3(0.0);
    const float line = world.z > 1.0 ? horizon + world.y * deep / world.z : 0.0;
    for (int i = 0; i < int(count.x); i++) {
        const vec2 d = (vec2(world.x, line) - lamp[i].xy) / lamp[i].zw;
        const float side = hue[i].a > 0.5 ? smoothstep(wall - 4.0, wall + 4.0, line) : smoothstep(wall + 4.0, wall - 4.0, line);
        light += exp(-dot(d, d) * 1.5) * side * hue[i].rgb;
        if (lamp[i].z < 12.0) { // (a lamp itself: it glows)
            const vec2 g = d / 2.2;
            glow += exp(-dot(g, g) * 1.5) * hue[i].rgb;
        }
    }
    vec3 lit = mix(t.rgb, vec3(1.0, 0.9, 0.2), tint) * light;
    lit = 1.0 - (1.0 - clamp(lit, 0.0, 1.0)) * (1.0 - clamp(glow, 0.0, 1.0) * 0.6);
    colour = vec4(lit, 1.0);
}
