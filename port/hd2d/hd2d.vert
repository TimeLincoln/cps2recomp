#version 450
// SPDX-License-Identifier: GPL-3.0-only
// The stage viewer's projection (viewer3d.html's vertex shader), framed for the game's picture.
layout(location = 0) in vec3 at;
layout(location = 1) in vec2 art;
layout(location = 0) out vec3 world;
layout(location = 1) out vec2 uv;
layout(set = 1, binding = 0) uniform View {
    vec4 cam;  // column, turn, horizon, wall depth
    vec4 eye;  // lowered, lifted (the floor made taller), 1: `at` is the picture's own place already
    vec4 view; // half the columns seen, the row in the middle, half the rows seen
};
void main() {
    world = at;
    uv = art;
    if (eye.z > 0.5) {
        gl_Position = vec4(at.xy, 0.0, 1.0);
        return;
    }
    const float x = at.x - cam.x, D = cam.w;
    const float c = cos(cam.y), s = sin(cam.y), dz = at.z - D;
    const float xr = x * c - dz * s, zr = x * s + dz * c + D; // swung about the middle of the back wall
    const float y = at.y - eye.x * (1.0 - zr / D) - eye.y * zr / D;
    const float deep = (zr - D) / (D * 40.0);
    gl_Position = vec4(xr * D / view.x, -(y * D + (cam.z - view.y) * zr) / view.z, (deep * 0.5 + 0.5) * zr, zr);
}
