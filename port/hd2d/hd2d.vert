#version 450
// SPDX-License-Identifier: GPL-3.0-only
layout(location = 0) out vec2 at;
void main() {
    const vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    at = vec2(p.x, p.y);
    gl_Position = vec4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
}
