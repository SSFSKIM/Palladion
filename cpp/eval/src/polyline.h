// The polyline a sampled curve is written as (plot.cpp's sample_curve, scene.cpp's
// SampledCurve), shared by both.
#pragma once
#include <cmath>
#include <cstdint>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Appends a polyline point, starting a new run after a point that is not finite.
struct PolylineWriter {
  EvaluatedPath& out;
  bool open = false;
  void point(double x, double y) {
    if (!std::isfinite(x) || !std::isfinite(y)) {
      open = false;
      return;
    }
    out.verbs.push_back(std::uint8_t(open ? schema::PathVerb::LineTo : schema::PathVerb::MoveTo));
    out.points.push_back(x);
    out.points.push_back(y);
    open = true;
  }
  void lift() { open = false; }
};

}  // namespace palladion::eval
