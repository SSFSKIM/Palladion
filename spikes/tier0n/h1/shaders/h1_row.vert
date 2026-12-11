#version 460
// H1 row pass, vertex stage: (item, pixel row) record r becomes the quad of that row from column x0 to x1
// (inclusive), two triangles, in instance (= paint) order.
#extension GL_GOOGLE_include_directive : require
#include "h1_common.glsl"
layout(location = 0) flat out uint vRow;
void main() {
  uint r = uint(gl_InstanceIndex), v = uint(gl_VertexIndex);
  uint w1 = rw[8u * r + 1u], w2 = rw[8u * r + 2u];
  float y0 = float(w1), x0 = float(w2 & 0xFFFFu), x1 = float((w2 >> 16) + 1u);
  bool right = v == 1u || v == 3u || v == 4u;
  bool bottom = v == 2u || v == 4u || v == 5u;
  float x = right ? x1 : x0, y = bottom ? y0 + 1.0 : y0;
  gl_Position = vec4(2.0 * x / float(pc.W) - 1.0, 2.0 * y / float(pc.H) - 1.0, 0.0, 1.0);
  vRow = r;
}
