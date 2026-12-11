#version 460
// H1 span pass, fragment stage under ordered pixel interlock: the piece's mask at this column (production's
// per-sample edge test in [j0, j1], its sample range beyond) is added to the pixel's winding for the piece's
// item; when the pixel's current item changes, the previous item's coverage is composited first.
#extension GL_GOOGLE_include_directive : require
#extension GL_ARB_fragment_shader_interlock : require
#include "h1_common.glsl"
layout(pixel_interlock_ordered) in;
layout(location = 0) flat in uint vPiece;

void main() {
  uint i = vPiece;
  uint item = pw[8u * i], w2 = pw[8u * i + 2u], w3 = pw[8u * i + 3u];
  int j = int(gl_FragCoord.x), y = int(gl_FragCoord.y);
  int j1 = int(w2 >> 16) - 1;
  uint k0 = w3 & 255u, k1 = (w3 >> 8) & 255u;
  bool down = ((w3 >> 16) & 1u) != 0u, nearEdge = ((w3 >> 17) & 1u) != 0u;
  uvec2 M = rangeMask(k0, k1);
  if (j <= j1) {
    float la = uintBitsToFloat(pw[8u * i + 4u]);
    float fj = float(j);
    uvec2 bitsM = uvec2(0u);
    if (nearEdge) {
      float x0f = uintBitsToFloat(pw[8u * i + 5u]), slopef = uintBitsToFloat(pw[8u * i + 6u]);
      for (uint s = k0; s < k1; ++s) {
        precise float t = (x0f + (psy[s] - la) * slopef) - psx[s];
        if (t < fj) { if (s < 32u) bitsM.x |= 1u << s; else bitsM.y |= 1u << (s - 32u); }
      }
    } else {
      uint fi = pw[8u * i + 7u];
      double x0 = fd[2u * fi], slope = fd[2u * fi + 1u];
      for (uint s = k0; s < k1; ++s) {
        precise double e = x0 + (double(psy[s]) - double(la)) * slope;
        precise float t = float(e) - psx[s];
        if (t < fj) { if (s < 32u) bitsM.x |= 1u << s; else bitsM.y |= 1u << (s - 32u); }
      }
    }
    M &= bitsM;
  }
  uint q = uint(y) * pc.W + uint(j);
  beginInvocationInterlockARB();
  if ((M.x | M.y) != 0u) {
    uint cur = hitem[q];
    uint P = pc.P;
    uvec2 pl[16];
    if (cur != item + 1u) {
      if (cur != 0u) applyItem(q, cur - 1u, uint(j), uint(y));
      for (uint k = 0u; k < P; ++k) pl[k] = uvec2(0u);
      hitem[q] = item + 1u;
    } else {
      for (uint k = 0u; k < P; ++k) pl[k] = hpl[q * P + k];
    }
    uvec2 m = M;
    if (down) {
      for (uint k = 0u; k < P; ++k) { uvec2 t = pl[k] & m; pl[k] ^= m; m = t; }
    } else {
      for (uint k = 0u; k < P; ++k) { uvec2 t = ~pl[k] & m; pl[k] ^= m; m = t; }
    }
    for (uint k = 0u; k < P; ++k) hpl[q * P + k] = pl[k];
  }
  endInvocationInterlockARB();
}
