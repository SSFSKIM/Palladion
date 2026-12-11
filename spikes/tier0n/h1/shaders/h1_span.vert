#version 460
// H1 span pass, vertex stage: piece i becomes the quad of its pixel row from column max(j0, 0) to the
// row's right bound (inclusive), two triangles, in instance (= paint) order.
#extension GL_GOOGLE_include_directive : require
#include "h1_common.glsl"
layout(location = 0) flat out uint vPiece;
void main() {
  uint i = uint(gl_InstanceIndex), v = uint(gl_VertexIndex);
  uint w1 = pw[8u * i + 1u], w2 = pw[8u * i + 2u];
  float y0 = float(w1 & 0xFFFFu), x1 = float((w1 >> 16) + 1u);
  float x0 = float(max(int(w2 & 0xFFFFu) - 1, 0));
  // 0 (x0,y0) 1 (x1,y0) 2 (x0,y1) 3 (x1,y0) 4 (x1,y1) 5 (x0,y1)
  bool right = v == 1u || v == 3u || v == 4u;
  bool bottom = v == 2u || v == 4u || v == 5u;
  float x = right ? x1 : x0, y = bottom ? y0 + 1.0 : y0;
  gl_Position = vec4(2.0 * x / float(pc.W) - 1.0, 2.0 * y / float(pc.H) - 1.0, 0.0, 1.0);
  vPiece = i;
}
