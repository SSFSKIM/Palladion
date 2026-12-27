// The trial's surfaces (eval/testing/surfaces.h) with what grid.h asks of them.
#pragma once
#include <gtest/gtest.h>

#include <cmath>

#include "palladion/eval/testing/surfaces.h"
#include "palladion/render/patches/grid.h"

namespace palladion::render::patches::testing {
using eval::testing::Shape;

inline eval::Eye eye_of(const eval::testing::Look& l, double height) {
  eval::Eye e;
  double n = 0;
  for (std::size_t k = 0; k < 3; ++k) e.at[k] = l.eye[k], e.ahead[k] = l.at[k] - l.eye[k], n += e.ahead[k] * e.ahead[k];
  for (double& x : e.ahead) x /= std::sqrt(n);
  const double t = std::tan(l.fov * 3.14159265358979 / 360);
  e.pixel = 2 * t / height, e.corner = std::atan(t * std::hypot(1, 16 / 9.));
  return e;
}

struct Made {
  std::shared_ptr<const eval::Program> program;
  std::shared_ptr<const eval::Misses> misses;
  Range range;
  explicit Made(const Shape& s) {
    std::string error;
    auto p = eval::Program::compile(s.graph.graph, s.outputs, 2, error);
    if (!p) throw std::logic_error(error);
    program = std::make_shared<const eval::Program>(std::move(*p));
    const eval::Program* chain[] = {program.get()};
    auto m = eval::Misses::compile(chain, error);
    if (!m) throw std::logic_error(error);
    misses = std::make_shared<const eval::Misses>(std::move(*m));
    range.domain = {s.u0, s.u1, s.v0, s.v1}, range.bases = {s.bases_u, s.bases_v};
    range.closed = closes(*misses, at(s.time), range.domain);
  }
  eval::Misses::Instant at(double time) const {
    eval::Misses::Instant now;
    misses->at(time, {}, now);
    return now;
  }
  Grid grid(double time, const eval::Eye& eye, const Rule& rule = {}) const {
    const auto now = at(time);
    Bounds bounds(misses, now, range);
    return grid_of(*misses, now, bounds, eval::kAtRest, {&eye, 1}, rule);
  }
  Grid grid(double time, std::span<const eval::Eye> eyes) const {
    const auto now = at(time);
    Bounds bounds(misses, now, range);
    return grid_of(*misses, now, bounds, eval::kAtRest, eyes, {});
  }
  std::array<double, 3> place(std::array<float, 2> share, double time) const {
    const double uv[] = {std::lerp(range.domain[0], range.domain[1], double(share[0])), std::lerp(range.domain[2], range.domain[3], double(share[1]))};
    std::array<double, 3> p;
    program->evaluate(eval::Point{time, uv}, std::span<double>(p));
    return p;
  }
};

}  // namespace palladion::render::patches::testing
