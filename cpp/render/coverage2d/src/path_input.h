// One path decoder and validator for both executors.
#pragma once
#include <flatbuffers/flatbuffers.h>
#include <bit>
#include <cmath>
#include <stdexcept>
#include "palladion/render/coverage2d/cpu.h"

namespace palladion::render::coverage2d {
// A soft edge brings its own shape. On a plane its path cuts that paint at the plane's borders.
inline bool whole_pixels(const scene::Draw2& d) {
  return d.geometry.kind == scene::GeometryRef::Kind::Whole || (d.edge && !(d.rest && d.rest->plane));
}

inline void check_verbs(const scene::Path32& path) {
  static constexpr uint8_t points[] = {1, 1, 2, 3, 0};  // curve::verb_points, inline
  size_t count = 0;
  uint32_t unknown = 0;
  for (uint32_t v : path.verbs) {
    unknown |= uint32_t(v > 4);
    count += points[v > 4 ? 4 : v];
  }
  if (unknown || count != path.points.size() || (!path.verbs.empty() && path.verbs.front() != uint8_t(curve::Verb::Move)))
    throw std::invalid_argument("coverage2d: invalid path");
  if (!path.widths.empty() && path.widths.size() != path.points.size())
    throw std::invalid_argument("coverage2d: a path with another number of widths than points");
}

// The rules of curve::Path::from, on the borrowed arrays.
inline void check_path(const scene::Path32& path) {
  check_verbs(path);
  constexpr uint32_t kExponent = 0x7f800000;
  uint32_t bad = 0;  // no early exit, so the loop vectorizes
  for (const auto& p : path.points)
    bad |= uint32_t((std::bit_cast<uint32_t>(p[0]) & kExponent) == kExponent) |
           uint32_t((std::bit_cast<uint32_t>(p[1]) & kExponent) == kExponent);
  if (bad) throw std::invalid_argument("coverage2d: invalid point");
}

// Generated Path32 fills are borrowed, not decoded per draw, and checked by
// the worker that builds them. PathData resources are decoded and checked
// once per distinct hash, before parallel work. A clear draw's path is never
// read: most of an animated scene can be objects not yet shown.
inline const schema::PathData* resource_data(const CpuResources& resources, const ir::Hash& hash) {
  const auto bytes = resources ? resources(hash) : std::span<const uint8_t>{};
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  return bytes.empty() || !verifier.VerifyBuffer<schema::PathData>(nullptr) ? nullptr
                                                                            : flatbuffers::GetRoot<schema::PathData>(bytes.data());
}
// How many points it holds, without decoding them.
inline size_t resource_points(const CpuResources& resources, const ir::Hash& hash) {
  const auto* p = resource_data(resources, hash);
  return p && p->points() ? p->points()->size() / 2 : 0;
}
inline scene::Path32 resource_path(const CpuResources& resources, const ir::Hash& hash) {
  const auto* p = resource_data(resources, hash);
  if (!p) throw std::invalid_argument("coverage2d: missing or invalid PathData " + hash.hex());
  scene::Path32 result;
  if (auto* verbs = p->verbs()) result.verbs.assign(verbs->begin(), verbs->end());
  if (auto* points = p->points()) {
    if (points->size() % 2) throw std::invalid_argument("coverage2d: odd coordinate count");
    result.points.reserve(points->size()/2);
    for (uint32_t i = 0; i < points->size(); i += 2) {
      float x = float(points->Get(i)), y = float(points->Get(i+1));
      if (!std::isfinite(x) || !std::isfinite(y)) throw std::invalid_argument("coverage2d: invalid point");
      result.points.push_back({x, y});
    }
  }
  if (auto* widths = p->widths()) result.widths.assign(widths->begin(), widths->end());
  check_verbs(result);
  return result;
}
}  // namespace palladion::render::coverage2d
