// Private affine witness: same display square, five path coordinate systems.
// Both arms use the unmodified Slug curves, pixel map, depth and shading.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d::plane_trial {

constexpr float radius = 11.f / 64;
struct Basis { float a, b, c, d; };
constexpr Basis bases[] = {{1,0,0,1}, {2,0,0,1}, {1,0,0,2}, {1,1,-1,1}, {1,0,32,1}};
constexpr scene::Vec2 corners[] = {{-1,-1}, {1,-1}, {1,1}, {-1,1}};

inline float centre(int index) { return .5f + 4 * (index - 2); }

inline std::shared_ptr<const scene::FrameDescription> squares(unsigned width, unsigned height) {
  constexpr scene::Mat4 identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  scene::View v;
  v.frame_size = {float(width), float(height)};
  auto camera = identity;
  camera[14] = -5;
  v.steps.push_back({camera, schema::Projection::Orthographic, 0, float(height), 1, 9});
  scene::DescriptionBuilder builder;
  builder.view(v);
  std::vector<scene::Draw2> ink;
  for (Basis m : bases) {
    const float k = radius / (m.a * m.d - m.b * m.c);
    scene::Draw2 draw;
    draw.transform = {m.d * k, -m.b * k, -m.c * k, m.a * k, centre(int(ink.size())), -.5f};
    draw.color = {1, 1, 1, 1};
    draw.opacity = 1;
    draw.entity = std::uint32_t(42 + ink.size());
    std::vector<scene::Vec2> path;
    for (auto [x, y] : corners)
      path.push_back({m.a * x + m.c * y, m.b * x + m.d * y});
    draw.geometry = scene::GeometryRef::generated(scene::make_path32({0,1,1,1,4}, std::move(path)));
    ink.push_back(std::move(draw));
  }
  builder.card({identity}, schema::RadiometricDomain::DisplayReferred, std::move(ink), 42);
  builder.overlay_step({});
  return builder.finish();
}

// Only the raster enclosures change. A display card never shades with
// the interpolated world position or the handedness of its local frame.
// This trial declines perspective, animated or clipped planes rather
// than implicitly switching a result back to the old support.
inline std::optional<std::vector<CardGlyph>> plane_boxes(const PreparedView& p, unsigned width, unsigned height) {
  if (p.steps3d != 1 || p.glyphs.empty() || !width || !height || width > 4096 || height > 4096)
    return std::nullopt;
  // Shapes can share an outline. Each new curve run starts at its
  // Slug offset, not necessarily after the previous glyph's curves.
  std::vector<std::size_t> starts;
  for (const auto& g : p.glyphs) starts.push_back(std::size_t(g.loc[0]) * 8);
  starts.push_back(p.curves.size());
  std::sort(starts.begin(), starts.end());
  auto glyphs = p.glyphs;
  for (auto& g : glyphs) {
    const auto& draw = p.records.at(g.meta[0]);
    const auto& m = draw.mvp;
    if (!(draw.meta[0] & kFlagDisplay) || m[3] || m[7] || m[15] != 1 ||
        m[2] || m[6] || !(m[14] > 0 && m[14] < 1)) return std::nullopt;

    // The control hull bounds the curves. Form this box *after* the
    // path transform; padding in path axes can cost unbounded area
    // under a shear even when the screen outline is unchanged.
    double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
    const std::size_t begin = std::size_t(g.loc[0]) * 8;
    if (begin >= p.curves.size() || p.curves.size() % 8) return std::nullopt;
    const auto end = *std::upper_bound(starts.begin(), starts.end(), begin);
    for (std::size_t i = begin; i < end; i += 8) {
      for (std::size_t j = i; j < i + 6; j += 2) {
        const double u = p.curves[j], v = p.curves[j+1];
        const double x = g.xf[0]*u + g.xf[2]*v + g.xfe[0];
        const double y = g.xf[1]*u + g.xf[3]*v + g.xfe[1];
        if (!std::isfinite(x) || !std::isfinite(y)) return std::nullopt;
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
      }
    }

    // A sample is at most 1/2 + 3/8 pixel in either coordinate from
    // any ink in its pixel. Expand by one screen pixel (1/8 slack)
    // using the two row norms of the inverse plane-to-pixel map.
    const double a = .5*width*m[0], b = .5*height*m[1];
    const double c = .5*width*m[4], d = .5*height*m[5];
    const double det = std::abs(a*d - b*c);
    if (!(det > 0)) return std::nullopt;
    const double dx = (std::abs(d) + std::abs(c)) / det;
    const double dy = (std::abs(b) + std::abs(a)) / det;
    // Bound the experiment, not general nearly singular geometry.
    const double ex = std::abs(a)*dx + std::abs(c)*dy;
    const double ey = std::abs(b)*dx + std::abs(d)*dy;
    if (!(ex <= 4 && ey <= 4 && x0 < x1 && y0 < y1)) return std::nullopt;
    for (double x : {x0-dx, x1+dx}) for (double y : {y0-dy, y1+dy}) {
      const double sx = std::abs(a*x) + std::abs(c*y) + .5*width*std::abs(m[12]);
      const double sy = std::abs(b*x) + std::abs(d*y) + .5*height*std::abs(m[13]);
      if (!(sx < .5*width && sy < .5*height)) return std::nullopt;
    }
    g.box[0] = float(x0-dx); g.box[1] = float(y0-dy);
    g.box[2] = float(x1+dx); g.box[3] = float(y1+dy);
    g.xf[0] = g.xf[3] = 1;
    g.xf[1] = g.xf[2] = g.xfe[0] = g.xfe[1] = 0;
  }
  return glyphs;
}
}  // namespace palladion::render::view3d::plane_trial
