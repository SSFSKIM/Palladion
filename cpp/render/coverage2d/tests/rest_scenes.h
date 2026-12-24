// One draw over a small frame whose units are pixels, y down, for the tests of paints with pictures of their own.
#pragma once
#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d::testing {
using scene::Affine2d;
using Point = std::array<double, 2>;

constexpr int W = 160, H = 120;

struct Resources {
  std::vector<std::vector<uint8_t>> all;
  static ir::Hash name(size_t n) {
    ir::Hash h{};
    h.bytes[0] = uint8_t(n), h.bytes[1] = 1;
    return h;
  }
  ir::Hash put(flatbuffers::FlatBufferBuilder& b) {
    all.emplace_back(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    return name(all.size() - 1);
  }
  // `at(x, y, channel)`, 0 to 1, x and y in cells at their middles, rows from the top.
  ir::Hash numbers(uint32_t w, uint32_t h, uint32_t channels, auto&& at) {
    std::vector<uint16_t> v;
    for (uint32_t y = 0; y < h; ++y)
      for (uint32_t x = 0; x < w; ++x)
        for (uint32_t k = 0; k < channels; ++k) v.push_back(uint16_t(std::lround(std::clamp(double(at(x + .5, y + .5, k)), 0., 1.) * 65535)));
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, w, h, 0, b.CreateVector(v), uint8_t(channels)));
    return put(b);
  }
  ir::Hash image(uint32_t w, uint32_t h, auto&& at) {
    std::vector<uint8_t> v;
    for (uint32_t y = 0; y < h; ++y)
      for (uint32_t x = 0; x < w; ++x)
        for (uint32_t k = 0; k < 4; ++k) v.push_back(uint8_t(std::lround(std::clamp(double(at(x + .5, y + .5, k)), 0., 1.) * 255)));
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::CreateImageData(b, w, h, b.CreateVector(v)));
    return put(b);
  }
  CpuResources resources() const {
    return [this](const ir::Hash& h) { return std::span<const uint8_t>(all.at(h.bytes[0])); };
  }
};

inline scene::Draw2 bare() {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{0, 0}, {float(W), 0}, {float(W), float(H)}, {0, float(H)}}));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {0, 0, 0, 1}, d.opacity = 1;
  return d;
}
// The colours of a frame whose units are pixels, y down.
inline std::vector<std::array<double, 4>> shoot(const scene::Draw2& d, const CpuResources& resources = {}) {
  Placed placed;
  SoftStore store;
  const Paint p = paint_draw(d, {1, 0, 0, 1, 0, 0}, W, H, resources, store, placed);
  const Paints paints({}, placed.gradients, {}, nullptr, placed.pictures, placed.nets.placed, placed.forms, placed.edges);
  std::vector<std::array<double, 4>> out;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const C4 c = colour_at(p, paints, x, y);
      out.push_back({c[0] * 0x1p-24, c[1] * 0x1p-24, c[2] * 0x1p-24, c[3] * 0x1p-24});
    }
  return out;
}
inline double apart(const auto& a, const auto& b) {  // in codes of 255
  double most = 0;
  for (size_t i = 0; i < a.size(); ++i)
    for (size_t k = 0; k < 4; ++k) most = std::max(most, std::fabs(a[i][k] - b[i][k]) * 255);
  return most;
}
inline Affine2d of(const Affine2d& m, const Affine2d& n) {  // m of n
  return {m[0] * n[0] + m[2] * n[1], m[1] * n[0] + m[3] * n[1], m[0] * n[2] + m[2] * n[3], m[1] * n[2] + m[3] * n[3],
          m[0] * n[4] + m[2] * n[5] + m[4], m[1] * n[4] + m[3] * n[5] + m[5]};
}
inline Affine2d turned(double degrees, double sx, double sy, double e, double f) {
  const double t = degrees * std::numbers::pi / 180, c = std::cos(t), s = std::sin(t);
  return {c * sx, s * sx, -s * sy, c * sy, e, f};
}
inline Point at(const Affine2d& m, const Point& p) { return {m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5]}; }

// n x n squares over (-size, -size) to (size, size) at rest, their corners now at `to`.
inline std::shared_ptr<const scene::Rest> grid(uint32_t n, double size, auto&& to) {
  std::vector<scene::Vec2> rest, now;
  std::vector<uint32_t> triangles;
  for (uint32_t j = 0; j <= n; ++j)
    for (uint32_t i = 0; i <= n; ++i) {
      const Point r{size * (2. * i / n - 1), size * (2. * j / n - 1)}, p = to(r);
      rest.push_back({float(r[0]), float(r[1])}), now.push_back({float(p[0]), float(p[1])});
      const uint32_t a = j * (n + 1) + i;
      if (i < n && j < n)
        for (const uint32_t t : {a, a + 1, a + n + 1, a + 1, a + n + 2, a + n + 1}) triangles.push_back(t);
    }
  return scene::make_rest(scene::make_rest_net(std::move(rest), std::move(triangles)), std::move(now));
}

}  // namespace palladion::render::coverage2d::testing
