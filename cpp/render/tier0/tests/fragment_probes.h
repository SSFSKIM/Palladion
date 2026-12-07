// Scenes that drive a complex pixel's fragment decisions (resolve.h) into the cases where the GPU
// and the mirror once parted: every pixel of each frame holds vertical stripes an eighth of a pixel
// wide (8 of the 64 samples each), so every 4 x 4 tile is complex and every pixel's colour comes
// from its fragments, which the GPU must reproduce bit for bit.
#pragma once
#include <cmath>

#include "scene.h"

namespace tier0_test {

// Pixel (px, py)'s stripes k0 .. k1 - 1 (of 8).
inline Path stripes(int px, int py, int k0, int k1) {
  float x0 = float(px) + float(k0) / 8.f, x1 = float(px) + float(k1) / 8.f;
  return polygon({{x0, float(py)}, {x1, float(py)}, {x1, float(py + 1)}, {x0, float(py + 1)}});
}

// Overflow with a tie: five opaque stripes fill the six fragments (with the transparent rest),
// two of them (x, y, 0) and (y, x, 0), equally near black; a black stripe then merges into the
// first of the two (the lowest index among equals), and repainting that colour's own stripe
// leaves the merge visible.
inline Scene tie_probe(int w, int h, uint64_t seed) {
  Scene s(w, h);
  Rng rng{seed};
  for (int py = 0; py < h; ++py)
    for (int px = 0; px < w; ++px) {
      float x = rng.range(0.05, 0.6), y = rng.range(0.05, 0.6);
      s.add(stripes(px, py, 0, 1), {x, y, 0, 1});
      s.add(stripes(px, py, 1, 2), {y, x, 0, 1});
      s.add(stripes(px, py, 2, 3), {1, 1, 1, 1});
      s.add(stripes(px, py, 3, 4), {1, 1, 0.9f, 1});
      s.add(stripes(px, py, 4, 5), {0.9f, 1, 1, 1});
      s.add(stripes(px, py, 5, 6), {0, 0, 0, 1});  // the overflow
      s.add(stripes(px, py, 0, 1), {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), 1});  // the repaint
    }
  return s;
}

// Exact-colour reuse after a translucent blend: an opaque paint whose colour is exactly the blend
// of a translucent stripe over an opaque one (in fixed point, fixed.h) joins that fragment, so
// the two opaque stripes after it fit in the six fragments with no merge.
inline Scene reuse_probe(int w, int h, uint64_t seed) {
  Scene s(w, h);
  Rng rng{seed};
  for (int py = 0; py < h; ++py)
    for (int px = 0; px < w; ++px) {
      const auto p = s.add(stripes(px, py, 0, 4), {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), 1}).color;
      const auto t = s.add(stripes(px, py, 2, 6), {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), rng.range(0.1, 0.9)}).color;
      std::array<float, 4> r{};
      uint32_t pf[4], tf[4], v[4];
      for (size_t k = 0; k < 4; ++k) pf[k] = to_fixed(p[k]), tf[k] = to_fixed(t[k]);
      blend_fixed(v, pf, tf);  // the mirror's blend of t over p (fixed.h)
      for (size_t k = 0; k < 4; ++k) r[k] = float(v[k]) / float(kFixedOne);  // exact: to_fixed gives v again
      s.add(stripes(px, py, 6, 7), r);  // alpha 1: opaque
      s.add(stripes(px, py, 0, 1), {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), 1});
      s.add(stripes(px, py, 4, 5), {rng.range(0, 1), rng.range(0, 1), rng.range(0, 1), 1});
    }
  return s;
}

// Black as +0 and as -0 in one pixel: one colour, so one fragment (strips.cpp canonicalises the
// zero), and the stripes after them fit with no merge (two fragments for black would leave the
// last stripe to merge). `zero` is the second black's zero.
inline Scene zero_probe(int w, int h, float zero) {
  Scene s(w, h);
  for (int py = 0; py < h; ++py)
    for (int px = 0; px < w; ++px) {
      s.add(stripes(px, py, 0, 1), {0, 0, 0, 1});
      s.add(stripes(px, py, 1, 2), {0.2f, 0.4f, 0.6f, 1});
      s.add(stripes(px, py, 2, 3), {0.6f, 0.4f, 0.2f, 1});
      s.add(stripes(px, py, 3, 4), {zero, zero, zero, 1});
      s.add(stripes(px, py, 4, 5), {0.1f, 0.9f, 0.5f, 1});
      s.add(stripes(px, py, 5, 6), {0.9f, 0.1f, 0.5f, 1});
    }
  return s;
}

}  // namespace tier0_test

namespace tier0_test {

// n identical white rectangles at alpha a over [2.5, 29.5] x [2.5, 21.5] of a 32 x 24 frame: pixel
// (3, 3) is fully covered in a complex 4 x 4 tile (the rectangles' corner is in it), pixel (16, 12)
// in a simple one. Source-over gives each 1 - (1 - a)^n in alpha and in every colour channel.
inline Scene translucent_stack(float a, int n) {
  Scene s(32, 24);
  for (int i = 0; i < n; ++i) s.add(polygon({{2.5f, 2.5f}, {29.5f, 2.5f}, {29.5f, 21.5f}, {2.5f, 21.5f}}), {1, 1, 1, a});
  return s;
}

}  // namespace tier0_test
