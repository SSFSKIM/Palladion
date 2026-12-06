// Plan for one filtered layer: decimation factor F (power of two), the Gaussian applied at the
// decimated resolution, and its kernel. exact = true forces F = 1 (the PDL-FORMAT.md Gaussian).
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "strips.h"
namespace s1 {
struct FilterPlan { int factor = 1; float sigma_g = 0; int radius = 0; int w = 0, h = 0, lw = 0, lh = 0; };
inline float decimated_var(int F) { return F > 1 ? (float(F) * F - 1) / 12.f + float(F) * F / 6.f : 0.f; }
inline FilterPlan plan_filter(const Target& T, bool exact, float min_sigma_g = 2.5f) {
  FilterPlan p;
  float s2 = T.sigma_px * T.sigma_px;
  p.factor = 1;
  if (!exact) for (int F = 2; F <= 64; F *= 2) {
    float v = s2 - decimated_var(F);
    if (v <= 0 || std::sqrt(v) / F < min_sigma_g) break;
    p.factor = F;
  }
  p.sigma_g = std::sqrt(std::max(s2 - decimated_var(p.factor), 1e-4f)) / p.factor;
  p.radius = int(std::ceil(3 * p.sigma_g));
  p.w = T.x1 - T.x0; p.h = T.y1 - T.y0;
  p.lw = (p.w + p.factor - 1) / p.factor; p.lh = (p.h + p.factor - 1) / p.factor;
  return p;
}
inline void gauss_weights(float sigma, int r, std::vector<float>& out) {
  size_t b = out.size(); float sum = 0;
  for (int i = -r; i <= r; i++) { float v = std::exp(-float(i * i) / (2 * sigma * sigma)); out.push_back(v); sum += v; }
  for (size_t i = b; i < out.size(); i++) out[i] /= sum;
}
}  // namespace s1
