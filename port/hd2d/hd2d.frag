#version 450
// SPDX-License-Identifier: GPL-3.0-only
// The HD-2D picture (port/hd2d.h): the street layer laid out with depth, the fighters standing on it with their
// shadows, the stage's light, and the panel over it all. Places are the board's pixels (384 x 224) throughout.
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 colour;

layout(set = 2, binding = 0) uniform sampler2D sky;    // the farthest screen
layout(set = 2, binding = 1) uniform sampler2D street; // the wall and floor, SIDE columns more on each side
layout(set = 2, binding = 2) uniform sampler2D actors; // one picture of the screen for each fighter, 4 x 4
layout(set = 2, binding = 3) uniform sampler2D panel;  // the health bars and names
layout(set = 2, binding = 4) uniform sampler2D cuts;   // the things cut out of the street: one layer for each depth, down

layout(set = 3, binding = 0) uniform U {
    vec4 view;        // wall line, horizon line, the wall's factor, factor's slope
    vec4 orbit;       // the camera swung: across, up (radians); the line that does not move; how far back
    vec4 sun;         // shadow: across and back for each pixel of height; night; fighters
    vec4 camera;      // camera, flat (a title screen), lights, frames
    vec4 fighter[16]; // across, ground, height, drawn across (farthest first)
    vec4 place[16];   // each one's picture (column, row), kind, the unused
    vec4 air;         // the light all over; under the sky
    vec4 band[10];     // each layer of cuts: its foot; (the farthest first)
    vec4 lamp[24];    // across the stage, down, reach across, reach down
    vec4 hue[24];     // red, green, blue, on the floor
    vec4 side[8];     // side walls: the column the foot leaves the back wall at, the one it ends at, its line, its run
                      // (a run of -1 - n: the wall runs n lines, and is drawn at the back wall's width, however near)
    vec4 lean;        // the floor joints' slant taken out; how far the eye has gone across; held from the end: the part less seen, the move over
};

const float W = 384.0, H = 224.0, SIDE = 192.0, FOCAL = 500.0, BANDS = 10.0, EDGE = SIDE; // (EDGE: the stage past the board's screen, before the black)

// The camera at rest looks level, the board's line `view.y` its horizon; swung, it goes round the middle of the floor
vec3 eye, ray;
void aim(vec2 p) {
    const float cy = cos(orbit.x), sy = sin(orbit.x), cp = cos(orbit.y), sp = sin(orbit.y);
    const mat3 turn = mat3(cy, 0.0, -sy, 0.0, 1.0, 0.0, sy, 0.0, cy) * mat3(1.0, 0.0, 0.0, 0.0, cp, -sp, 0.0, sp, cp);
    const vec3 pivot = vec3(0.0, orbit.z - view.y, FOCAL);
    // (gone across after the players, the back wall staying where it is)
    eye = pivot - turn * pivot + vec3(lean.y, 0.0, 0.0);
    ray = turn * vec3((p.x - W * 0.5 - lean.y * (view.x - view.y) / max(orbit.z - view.y, 1.0)) / FOCAL, (p.y - view.y) / FOCAL, 1.0);
}
// (where the camera at rest sees the point the ray meets at depth `z`)
vec2 atDepth(float z) {
    const vec3 hit = eye + ray * ((z - eye.z) / max(ray.z, 0.01));
    return vec2(W * 0.5 + FOCAL * hit.x / max(hit.z, 1.0), view.y + FOCAL * hit.y / max(hit.z, 1.0));
}
float depthOf(float line) {
    return FOCAL * (orbit.z - view.y) / max(line - view.y, 1.0);
}
float depthAt(float y) {
    return view.z + (max(y, view.x) - view.x) * view.w;
}
// (where the camera at rest sees the screen's column `c` standing on line `y`)
float restX(float c, float y) {
    return W * 0.5 + (c - W * 0.5) * depthAt(y);
}
float runOf(vec4 s) {
    return s.w < 0.0 ? -s.w - 1.0 : s.w;
}
// (where one end of a wall, column `c` on line `y`, is seen across: a level one's at the back wall's width)
float endX(vec4 s, float c, float y) {
    return restX(c, s.w < 0.0 ? view.x : y);
}
// (the column of a level wall that the screen's `x` shows: -1.0e6, none)
float level(float x) {
    const float c = W * 0.5 + (x - W * 0.5) / depthAt(view.x);
    for (int n = 0; n < 8; n++) {
        const vec4 s = side[n];
        if (s.w < 0.0 && c >= min(s.x, s.y) && c < max(s.x, s.y)) {
            return c;
        }
    }
    return -1.0e6;
}
// (... on the floor or a wall, whichever it meets first)
bool onSide = false, behind = false; // (the pixel is on a side wall; or past one, where there is nothing)
vec4 rope = vec4(0.0); // (the nearest rope the ray meets)
vec4 nearer = vec4(0.0); // (what stands on a plane in front of the things at the back)
vec4 ropeAt(float c, float y, bool ropes) {
    for (int n = 0; n < int(camera.w); n++) {
        if ((ropes ? band[n].x > 998.5 : band[n].x > 997.5 && band[n].x < 998.5) && c >= 0.0 && c < W + 2.0 * SIDE && y >= 0.0 && y < H) {
            return texture(cuts, vec2(c / (W + 2.0 * SIDE), (float(n) + clamp(y, 0.5, H - 0.5) / H) / BANDS));
        }
    }
    return vec4(0.0);
}
vec2 onStage() {
    const float wallDepth = depthOf(view.x);
    float near = (wallDepth - eye.z) / max(ray.z, 0.01);
    vec2 at_ = atDepth(wallDepth);
    if (ray.y > 0.0) {
        const float t = (orbit.z - view.y - eye.y) / ray.y;
        const float z = eye.z + ray.z * t;
        if (t > 0.0 && z <= wallDepth) {
            const vec3 hit = eye + ray * t;
            near = t;
            at_ = vec2(W * 0.5 + FOCAL * hit.x / max(hit.z, 1.0), view.y + FOCAL * hit.y / max(hit.z, 1.0));
        }
    }
    // the side walls, upright along their slanted feet: each upright line of one is the picture's own column
    for (int n = 0; n < 8; n++) {
        const vec4 s = side[n];
        if (s.x == s.y) {
            continue;
        }
        const bool ropes = s.z >= 1000.0;
        const float z0 = ropes ? mod(s.z, 1000.0) : abs(s.z);
        const float za = depthOf(z0), zb = depthOf(z0 + runOf(s));
        const vec3 a = vec3((endX(s, s.x, z0) - W * 0.5) * za / FOCAL, orbit.z - view.y, za);
        const vec3 b = vec3((endX(s, s.y, z0 + runOf(s)) - W * 0.5) * zb / FOCAL, orbit.z - view.y, zb);
        const vec2 along = b.xz - a.xz, across = vec2(along.y, -along.x);
        const float facing = dot(across, ray.xz);
        if (abs(facing) < 1.0e-5) {
            continue;
        }
        const float t = dot(across, a.xz - eye.xz) / facing;
        const bool front = s.z >= 1000.0; // (ropes and what stands on a plane are drawn whole, down past the foot and floor)
        if (t <= 0.0 || (t >= near && !front)) {
            continue;
        }
        const vec3 hit = eye + ray * t;
        const float u = dot(hit.xz - a.xz, along) / dot(along, along);
        const float line = view.y + FOCAL * hit.y / max(hit.z, 1.0);
        if (u < 0.0 || u > 1.0 || (hit.y > orbit.z - view.y && !front) || line < 0.0 || line >= H) {
            continue;
        }
        // the drawing laid evenly across the wall as the camera at rest sees it: its straight lines stay straight
        const float c = mix(s.x, s.y, (W * 0.5 + FOCAL * hit.x / max(hit.z, 1.0) - endX(s, s.x, z0)) / (endX(s, s.y, z0 + runOf(s)) - endX(s, s.x, z0)));
        if (ropes) { // (seen through: the floor and wall go on behind)
            const vec4 found = ropeAt(c + SIDE, line, s.z < 2000.0);
            if (found.a > 0.5) { // (under 2000 the ropes, over it what stands there)
                if (s.z < 2000.0) {
                    rope = found;
                } else {
                    nearer = found;
                }
            }
            continue;
        }
        near = t;
        onSide = true;
        at_ = vec2(W * 0.5 + (c - W * 0.5) * depthAt(line), line);
    }
    // past a side wall the back wall and floor have its slanted drawing: the floor inside it goes on there instead
    for (int n = 0; n < 8 && !onSide; n++) {
        const vec4 s = side[n];
        if (runOf(s) <= 0.0 || s.z >= 1000.0) {
            continue;
        }
        const float c = W * 0.5 + (at_.x - W * 0.5) / depthAt(at_.y);
        const float a = endX(s, s.x, abs(s.z)), u = (at_.x - a) / (endX(s, s.y, abs(s.z) + runOf(s)) - a);
        if (u > 0.0 && u <= 1.0 && at_.y < abs(s.z) + runOf(s) * u) {
            if (at_.y >= view.x && s.z > 0.0) {
                at_.x = W * 0.5 + (2.0 * s.x - c - W * 0.5) * depthAt(at_.y);
            } else {
                behind = true;
            }
        }
    }
    return at_;
}

// (the column of the screen's own that the row shows at `x`)
float unwarp(float x, float y) {
    return W * 0.5 + (x - W * 0.5) / depthAt(y);
}
vec4 streetAt(vec2 p) {
    float x = unwarp(p.x, p.y);
    float y = p.y;
    if (!onSide && p.y > view.x) {
        // The floor in perspective: spread towards the front, its rows foreshortened to match (the wall's foot and the
        // bottom line where they were), so that whatever is straight in the art is straight here, at any slant
        y = view.x + (p.y - view.x) * depthAt(H) / depthAt(p.y);
        x -= max(lean.x, 0.0) * (y - view.x); // (the joints' drawn slant taken out)
    }
    x += SIDE;
    return texture(street, vec2(clamp(x, 0.5, W + 2.0 * SIDE - 0.5) / (W + 2.0 * SIDE), clamp(y, 0.5, H - 0.5) / H));
}
vec4 figure(int n, vec2 q) {
    if (q.x < 0.0 || q.x >= W || q.y < 0.0 || q.y >= H) {
        return vec4(0.0);
    }
    return texture(actors, (vec2(place[n].xy) * vec2(W, H) + q) / vec2(W * 4.0, H * 4.0));
}
bool inFront(float a) { // (the street's pixels the game draws over the fighters: one short of solid)
    return a > 0.5 && a < 0.999;
}
// Layer `n` of the cuts, at the board's column `x` (where its own depth has it) and line `y`
vec4 cut(int n, float x, float y) {
    if (band[n].x > 500.0 || y < 0.0) { // (the ropes are no card; and nothing stands out above the picture)
        return vec4(0.0);
    }
    const float base = max(band[n].x, view.x);
    float c = level(x);
    if (c < -1.0e5) { // (else wider and taller for standing nearer)
        c = unwarp(x, base);
        if (level(restX(c, view.x)) > -1.0e5) { // (a level wall's own things: drawn above, not again here)
            return vec4(0.0);
        }
        y = base - (base - y) * depthAt(view.x) / depthAt(base);
    }
    c += SIDE;
    if (c < SIDE - EDGE || c >= SIDE + W + EDGE || y < 0.0 || y >= H) {
        return vec4(0.0);
    }
    return texture(cuts, vec2(c / (W + 2.0 * SIDE), (float(n) + clamp(y, 0.5, H - 0.5) / H) / BANDS));
}
float pool(vec2 p, vec4 l) {
    const vec2 d = (p - l.xy) / l.zw;
    return exp(-dot(d, d) * 1.5);
}
vec3 skyAt(vec2 p, float soft) {
    vec3 sum = vec3(0.0);
    for (int i = -1; i <= 1; i++) {
        for (int j = -1; j <= 1; j++) {
            const vec2 q = p + vec2(float(i), float(j)) * soft;
            sum += texture(sky, vec2(fract(q.x / W), clamp(q.y, 0.5, H - 0.5) / H)).rgb;
        }
    }
    return sum / 9.0;
}

void main() {
    const vec2 screen = at * vec2(W, H);
    // the camera stands back: the stage smaller, black past it
    const vec2 view_ = vec2(W, H) * 0.5 + (screen - vec2(W, H) * 0.5) * orbit.w * (1.0 - lean.z) + vec2(lean.w, 0.0);
    aim(view_);
    const vec2 p = onStage();
    const float column = unwarp(p.x, p.y);
    const bool inside = column >= -EDGE && column <= W + EDGE && p.y >= 0.0 && p.y <= H;
    const float wall = view.x;
    const bool night = sun.z > 0.5, flat_ = camera.y > 0.5;
    const int count = int(sun.w), lamps = int(camera.z);
    const float across = camera.x + unwarp(p.x, p.y); // the column of the stage here

    const vec4 bg = streetAt(p);
    const vec3 far = skyAt(view_ + vec2(orbit.x * 90.0, orbit.y * 60.0), 1.1);
    vec3 lit = mix(far * (night ? vec3(1.0) : vec3(1.10, 1.09, 1.07)), bg.rgb, bg.a);
    if (!flat_ && p.y > 204.0) { // (the near edge out of focus)
        vec3 soft = vec3(0.0);
        for (int i = -2; i <= 2; i++) {
            soft += streetAt(p + vec2(float(i) * 1.4, float(i & 1))).rgb;
        }
        lit = mix(lit, soft / 5.0, smoothstep(204.0, 222.0, p.y) * bg.a);
    }

    vec3 light = air.rgb;
    vec3 glow = vec3(0.0);
    for (int i = 0; i < lamps; i++) {
        const vec4 l = vec4(lamp[i].x, lamp[i].y, lamp[i].zw);
        const float side = hue[i].a > 0.5 ? smoothstep(wall - 4.0, wall + 4.0, p.y) : smoothstep(wall + 4.0, wall - 4.0, p.y);
        light += pool(vec2(across, p.y), l) * side * hue[i].rgb;
        if (l.z < 12.0) { // (a lamp itself: it glows)
            glow += pool(vec2(across, p.y), vec4(l.xy, l.zw * 2.2)) * hue[i].rgb * bg.a;
        }
    }
    // the corner where wall meets floor
    float corner = flat_ ? 1.0 : 1.0 - 0.17 * exp(-pow((p.y - wall) / (p.y < wall ? 8.0 : 4.0), 2.0));
    lit *= mix(vec3(1.0), light * corner, night ? 1.0 : bg.a);
    // the street's drop shadow on what is behind it
    if (!night && air.w > 0.5 && bg.a < 0.5) {
        const float drop = streetAt(p + vec2(-8.0, 5.0)).a;
        lit *= 1.0 - drop * vec3(0.72, 0.68, 0.52);
    }

    // the fighters' shadows on the floor, and up the wall
    float shade = 0.0;
    for (int i = 0; i < count; i++) {
        const vec4 f = fighter[i];
        const float gy = f.y;
        float h;
        if (p.y >= wall) {
            h = (gy - p.y) / sun.y;
        } else {
            h = (gy - wall) / sun.y + (wall - p.y) / 0.8;
        }
        if (h >= 0.0 && h < 150.0) {
            const float x = p.x - f.w - h * sun.x;
            shade = max(shade, figure(i, vec2(x, gy - h)).a * 0.9);
        }
        const vec2 d = (p - vec2(f.x + f.w, gy)) / vec2(22.0, 3.5);
        shade = max(shade, max(0.3, 1.0 - f.z / 130.0) * 0.6 * smoothstep(1.4, 0.4, length(d)));
    }
    const int layers = int(camera.w);
    for (int n = 0; n < layers; n++) { // ... and the cut things'
        const float gy = max(band[n].x, wall);
        const float h = p.y >= wall ? (gy - p.y) / sun.y : (gy - wall) / sun.y + (wall - p.y) / 0.8;
        // (what reaches the screen's top goes on above it, and its shadow up the back wall, upright there)
        if (band[n].x > wall + 4.0 && band[n].y < 0.5 && h >= 0.0) { // (what is flush with the wall casts none)
            const float across_ = min(h, (gy - wall) / sun.y) * sun.x;
            shade = max(shade, cut(n, p.x - across_, max(band[n].x - h, 0.5)).a * 0.75);
        }
    }
    lit *= 1.0 - shade * (night ? vec3(0.72, 0.74, 0.55) : vec3(0.78, 0.76, 0.62));
    lit = 1.0 - (1.0 - clamp(lit, 0.0, 1.0)) * (1.0 - clamp(glow, 0.0, 1.0) * 0.6);
    if (!inside || behind) {
        lit = vec3(0.0);
    }
    if (rope.a > 0.5 && inside && !inFront(bg.a)) {
        lit = rope.rgb * (sun.z > 0.5 ? vec3(0.62, 0.62, 0.84) : vec3(1.14, 1.12, 1.07));
    }
    const vec3 ground = lit;

    // the cut things, then the fighters, each the farthest first. As the game stacks them: a character is over all the
    // scenery, but for the pixels the game marks to cover them (after this)
    for (int next = 0; next < layers; next++) {
            const vec2 q = atDepth(depthOf(max(band[next].x, view.x)));
            const vec4 c = cut(next, q.x, q.y);
            if (c.a > 0.5) {
                vec3 by = night ? vec3(0.62, 0.62, 0.84) : vec3(1.14, 1.12, 1.07);
                for (int n = 0; night && n < lamps; n++) {
                    by += hue[n].a > 0.5 ? vec3(0.0) : pool(vec2(camera.x + unwarp(q.x, max(band[next].x, view.x)), q.y), lamp[n]) * hue[n].rgb * 0.8;
                }
                lit = c.rgb * by;
            }
    }
    if (nearer.a > 0.5 && inside) { // (the front planes over the things at the back)
        lit = nearer.rgb * (night ? vec3(0.62, 0.62, 0.84) : vec3(1.14, 1.12, 1.07));
    }
    for (int i = 0; i < count; i++) {
        const vec4 f = fighter[i];
        const vec2 q = atDepth(depthOf(clamp(f.y, view.x, H))); // (a card standing where they stand)
        const vec4 c = figure(i, vec2(q.x - f.w, q.y));
        if (c.a < 0.5) {
            continue;
        }
        vec3 tint = vec3(1.02);
        if (night) {
            float warm = 0.0;
            for (int n = 0; n < lamps; n++) {
                if (hue[n].a > 0.5) {
                    warm += exp(-pow((camera.x + f.x - lamp[n].x) / 105.0, 2.0));
                }
            }
            tint = vec3(0.70, 0.70, 0.92) + min(warm, 1.0) * vec3(0.42, 0.24, 0.02);
        }
        lit = c.rgb * tint;
    }

    // what the game draws over the fighters: the floor's and wall's where they lie, the cut things' where they stand
    if (inside && inFront(bg.a)) {
        lit = ground;
    }
    for (int n = 0; n < layers; n++) {
        const vec2 q = atDepth(depthOf(max(band[n].x, view.x)));
        const vec4 c = cut(n, q.x, q.y);
        if (inFront(c.a) && !(nearer.a > 0.5 && band[n].x < 170.0)) {
            lit = c.rgb * (night ? vec3(0.62, 0.62, 0.84) : vec3(1.14, 1.12, 1.07));
        }
    }

    if (inFront(nearer.a) && inside) { // (... and of what stands on the front planes)
        lit = nearer.rgb * (night ? vec3(0.62, 0.62, 0.84) : vec3(1.14, 1.12, 1.07));
    }

    // the panel, floating over the stage
    const float soft = texture(panel, (screen - vec2(2.5, 3.0)) / vec2(W, H)).a;
    lit *= 1.0 - soft * 0.6;
    const vec4 top = texture(panel, at);
    colour = vec4(mix(clamp(lit, 0.0, 1.0), top.rgb, top.a), 1.0);
}
