#version 460
// H1 row pass, fragment stage: the item's 64-sample winding at this pixel from the row's pieces, in
// registers (P bit planes, the item's own count); its coverage composited under ordered pixel interlock.
#extension GL_GOOGLE_include_directive : require
#extension GL_ARB_fragment_shader_interlock : require
#include "h1_common.glsl"
#ifndef H1_NO_INTERLOCK
layout(pixel_interlock_ordered) in;
#endif
layout(location = 0) flat in uint vRow;

void main() {
  uint r = vRow;
  uint item = rw[8u * r], pb = rw[8u * r + 3u], pn = rw[8u * r + 4u];
  uint P = pp[12u * item + 3u] & 0xFFu, rule = pp[12u * item + 2u];
  int j = int(gl_FragCoord.x), y = int(gl_FragCoord.y);
  float fj = float(j);
  uvec2 pl[16];
  for (uint k = 0u; k < P; ++k) pl[k] = uvec2(0u);
  for (uint n = 0u; n < pn; ++n) {
    uint i = pb + n;
    uint w0 = pw[8u * i], w1 = pw[8u * i + 1u];
    int j0 = int(w0 & 0xFFFFu) - 1, j1 = int(w0 >> 16) - 1;
    if (j < j0) continue;
    uint k0 = w1 & 255u, k1 = (w1 >> 8) & 255u;
    bool down = ((w1 >> 16) & 1u) != 0u, nearEdge = ((w1 >> 17) & 1u) != 0u;
    uvec2 M = rangeMask(k0, k1);
    if (j <= j1) {
      float la = uintBitsToFloat(pw[8u * i + 2u]);
      uvec2 bitsM = uvec2(0u);
      if (nearEdge) {
        float x0f = uintBitsToFloat(pw[8u * i + 3u]), slopef = uintBitsToFloat(pw[8u * i + 4u]);
        for (uint s = k0; s < k1; ++s) {
          precise float t = (x0f + (psy[s] - la) * slopef) - psx[s];
          if (t < fj) { if (s < 32u) bitsM.x |= 1u << s; else bitsM.y |= 1u << (s - 32u); }
        }
      } else {
        uint fi = pw[8u * i + 5u];
        double x0 = fd[2u * fi], slope = fd[2u * fi + 1u];
        for (uint s = k0; s < k1; ++s) {
          precise double e = x0 + (double(psy[s]) - double(la)) * slope;
          precise float t = float(e) - psx[s];
          if (t < fj) { if (s < 32u) bitsM.x |= 1u << s; else bitsM.y |= 1u << (s - 32u); }
        }
      }
      M &= bitsM;
    }
    uvec2 m = M;
    if (down) {
      for (uint k = 0u; k < P && (m.x | m.y) != 0u; ++k) { uvec2 t = pl[k] & m; pl[k] ^= m; m = t; }
    } else {
      for (uint k = 0u; k < P && (m.x | m.y) != 0u; ++k) { uvec2 t = ~pl[k] & m; pl[k] ^= m; m = t; }
    }
  }
  uvec2 cov = pl[0];
  if (rule == 0u) for (uint k = 1u; k < P; ++k) cov |= pl[k];
  uint q = uint(y) * pc.W + uint(j);
#ifndef H1_NO_INTERLOCK
  beginInvocationInterlockARB();
#endif
  if ((cov.x | cov.y) != 0u) {
#ifdef H1_NO_COMPOSITE
    dirty[q] = cov.x ^ cov.y;  // diagnostic: coverage computed, nothing composited
#else
    applyItem(q, item, uint(j), uint(y), cov);
    dirty[q] = 1u;
#endif
  }
#ifndef H1_NO_INTERLOCK
  endInvocationInterlockARB();
#endif
}
