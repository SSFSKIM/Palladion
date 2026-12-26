// What a surface's place, its look and a step come to, as places.slang puts them together, in the form in which a card has it.
#pragma once
#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {

inline DrawRecord placed(const abi::Place& place, const abi::Look& look, const StepUniforms& step) {
  DrawRecord r{};
  const auto& t = place.turn;
  float at[3];
  for (int a = 0; a < 3; ++a) at[a] = (place.high[a] - step.originHigh[a]) + (place.low[a] - step.originLow[a]);
  for (int c = 0; c < 4; ++c) {
    const float* v = c < 3 ? t + 3 * c : at;
    std::copy_n(v, 3, r.model + 4 * c), r.model[4 * c + 3] = c == 3;
    for (int a = 0; a < 4; ++a) r.mvp[4 * c + a] = float(double(step.toClip[a]) * v[0] + double(step.toClip[4 + a]) * v[1] + double(step.toClip[8 + a]) * v[2] + (c == 3 ? step.toClip[12 + a] : 0));
  }
  double cross[3][3], det = 0;
  for (int c = 0; c < 3; ++c)
    for (int a = 0; a < 3; ++a) {
      const float *x = t + 3 * ((c + 1) % 3), *y = t + 3 * ((c + 2) % 3);
      cross[c][a] = double(x[(a + 1) % 3]) * y[(a + 2) % 3] - double(x[(a + 2) % 3]) * y[(a + 1) % 3];
    }
  for (int a = 0; a < 3; ++a) det += t[a] * cross[0][a];
  for (int c = 0; c < 3; ++c)
    for (int a = 0; a < 3; ++a) r.normal[4 * c + a] = float(cross[c][a] / det);  // the shader's is this times a positive number
  std::memcpy(r.base, look.base, sizeof r.base), std::memcpy(r.emission, look.emission, sizeof r.emission);
  std::memcpy(r.params, look.params, sizeof r.params), std::memcpy(r.meta, look.meta, sizeof r.meta);
  for (int a = 0; a < 3; ++a) r.emission[a] *= step.exposure;
  r.meta[1] |= (place.word & abi::kMirrors) != step.mirrored;
  return r;
}

// Of any draw at an entry of PreparedView::steps. Of a run that is kept, throws.
inline DrawRecord record_of(const PreparedView& p, std::uint32_t step, std::uint32_t draw) {
  if (draw >= p.list->meshes.size()) return p.card(step, draw);
  const std::size_t run = std::ranges::upper_bound(p.list->runs, draw) - p.list->runs.begin() - 1;
  const PreparedView::Run& at = p.runs.at(run);
  if (at.places == PreparedView::Run::kKept || at.looks == PreparedView::Run::kKept) throw std::invalid_argument("kept");
  const std::uint32_t in = draw - p.list->runs[run];
  return placed(p.places_at(step)[at.places + in], p.looks.at(at.looks + in), p.steps.at(step));
}

}  // namespace palladion::render::view3d
