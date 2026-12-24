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
  /// A cubic from the point last written to `to`, by its two control points; a point where nothing is
  /// open or a control point is not finite.
  void cubic(const double (&c1)[2], const double (&c2)[2], const double (&to)[2]) {
    if (!open || !std::isfinite(c1[0] + c1[1] + c2[0] + c2[1] + to[0] + to[1])) return point(to[0], to[1]);
    out.verbs.push_back(std::uint8_t(schema::PathVerb::CubicTo));
    out.points.insert(out.points.end(), {c1[0], c1[1], c2[0], c2[1], to[0], to[1]});
  }
  void lift() { open = false; }
};

}  // namespace palladion::eval
