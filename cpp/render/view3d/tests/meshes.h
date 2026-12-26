// Small shapes for tests that draw or trace: their packages' resources, by hash.
#pragma once
#include <flatbuffers/flatbuffers.h>

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/blobs.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::render::view3d::raster_test {
using U = std::uint32_t;

/// The scene's meshes, by hash: a cube of 24 vertices with its faces' normals, a fan of slivers that leaves most
/// pixels it touches an edge, and hills of 28,800 triangles, several to a pixel at the test's extents.
struct Meshes {
  std::map<ir::Hash, std::vector<std::uint8_t>> bytes;
  ir::Hash cube, fan, hills;
  ir::Hash fence;  // two rows of upright bars that run away from who stands between them: at 7.9 and -7.9, from .34 to 63 deep
  // Beside them, a ring given as a formula of u, v and one leaf: its graph, its x, y and z.
  ir::Hash ring;
  std::vector<U> ring_outputs;
  ir::Hash pattern;  // an image without two texels alike
  std::shared_ptr<const ir::Blobs> blobs;  // where the points of those that change them lie
  Meshes() {
    std::vector<double> p, n;
    std::vector<U> at;
    for (int bar = 1; bar <= 185; ++bar)
      for (const double x : {-7.9, 7.9}) {
        const U first = U(p.size() / 3);
        for (const double y : {-7., 7.})
          for (const auto& [a, b] : {std::pair{-1, -1}, {1, -1}, {1, 1}, {-1, 1}})
            for (const double v : {x + .028 * a, y, -.34 * bar + .012 * b}) p.push_back(v);
        for (U k = 0; k < 4; ++k)
          for (U i : {k, (k + 1) % 4, (k + 1) % 4 + 4, k, (k + 1) % 4 + 4, k + 4}) at.push_back(first + i);
      }
    fence = add(p, {}, at);
    p.clear(), at.clear();
    for (int axis = 0; axis < 3; ++axis)
      for (const double side : {-1., 1.}) {
        const U first = U(p.size() / 3);
        for (const auto& [a, b] : {std::pair{-1., -1.}, {1., -1.}, {1., 1.}, {-1., 1.}}) {
          double v[3];
          v[axis] = side;
          v[(axis + 1) % 3] = a * side;
          v[(axis + 2) % 3] = b;
          for (int k = 0; k < 3; ++k) p.push_back(v[k]), n.push_back(k == axis ? side : 0);
        }
        for (U k : {0, 1, 2, 0, 2, 3}) at.push_back(first + k);
      }
    cube = add(p, n, at);
    p.clear(), at.clear();
    for (U k = 0; k < 40; ++k) {
      const double a = k * .157, w = .035;
      for (double x : {0., 0., 0., std::cos(a), std::sin(a), 0., std::cos(a + w), std::sin(a + w), 0.}) p.push_back(x);
      for (U i = 0; i < 3; ++i) at.push_back(3 * k + i);
    }
    fan = add(p, {}, at);
    p.clear(), at.clear();
    constexpr U side = 121;
    for (U y = 0; y < side; ++y)
      for (U x = 0; x < side; ++x) {
        const double u = x / 60. - 1, v = y / 60. - 1;
        for (double q : {u, v, .12 * std::sin(17 * u) * std::cos(13 * v) + .02 * std::sin(91 * u * v)}) p.push_back(q);
        const U i = y * side + x;
        if (x + 1 < side && y + 1 < side)
          for (U q : {i, i + 1, i + side + 1, i, i + side + 1, i + side}) at.push_back(q);
      }
    hills = add(p, {}, at);
    eval::Builder b;
    const auto u = b.param(0) * 6.283185307179586, v = b.param(1) * 6.283185307179586;
    const auto wide = 1.0 + 0.15 * eval::sin(b.time()) + 0.35 * eval::cos(v);
    ring_outputs = {(wide * eval::cos(u)).id, (wide * eval::sin(u)).id, (0.35 * eval::sin(v)).id};
    const auto graph = eval::serialize(b.graph);
    ring = ir::blake3(graph);
    bytes[ring] = graph;
    std::vector<std::uint8_t> px;
    for (U i = 0; i < 16 * 16; ++i)
      for (U c : {60 + i * 47 % 180, 60 + i * 101 % 180, 128 + i % 128, 255u}) px.push_back(std::uint8_t(c));
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateImageDataDirect(fb, 16, 16, &px));
    keep(pattern, fb);
  }
  std::span<const std::uint8_t> operator()(const ir::Hash& h) const {
    const auto at = bytes.find(h);  // a package may lack what a frame names
    return at == bytes.end() ? std::span<const std::uint8_t>{} : std::span<const std::uint8_t>(at->second);
  }

 private:
  ir::Hash add(const std::vector<double>& p, const std::vector<double>& n, const std::vector<U>& at) {
    flatbuffers::FlatBufferBuilder fb;
    fb.Finish(schema::CreateMeshDataDirect(fb, &p, n.empty() ? nullptr : &n, nullptr, &at));
    ir::Hash h;
    keep(h, fb);
    return h;
  }
  void keep(ir::Hash& h, const flatbuffers::FlatBufferBuilder& fb) {
    const std::span<const std::uint8_t> b(fb.GetBufferPointer(), fb.GetSize());
    bytes[h = ir::blake3(b)].assign(b.begin(), b.end());
  }
};

}  // namespace palladion::render::view3d::raster_test
