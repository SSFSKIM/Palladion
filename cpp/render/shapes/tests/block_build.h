// A block of a mesh whose points are data over time (ir/shape_block.h), as a test writes one, and what a node of engine.shapes
// makes of it, worked out plainly on the processor.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/blobs.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/shape_block.h"
#include "palladion/scene/description.h"

namespace palladion::render::shapes::testing {

using P3 = std::array<double, 3>;

struct Sample {
  std::vector<P3> places, speeds, normals;     // the last two: one a point, or none
  std::vector<double> values;                  // `each` a point
  std::uint32_t each = 0;
  ir::PlaceForm place_form = ir::PlaceForm::Groups;
  ir::SpeedForm speed_form = ir::SpeedForm::Groups;  // None is taken where there are no speeds
  ir::ValueForm value_form = ir::ValueForm::Bytes;
  double fast = 0;                             // of a test's film: along x
};

inline std::uint32_t octahedral(P3 n) {
  const double all = std::fabs(n[0]) + std::fabs(n[1]) + std::fabs(n[2]);
  double x = n[0] / all, y = n[1] / all;
  if (n[2] < 0) {
    const double a = (1 - std::fabs(y)) * (x < 0 ? -1 : 1), b = (1 - std::fabs(x)) * (y < 0 ? -1 : 1);
    x = a, y = b;
  }
  const auto word = [](double v) { return std::uint32_t(std::uint16_t(std::int16_t(std::lround(v * 32767)))); };
  return word(x) | word(y) << 16;
}

inline std::vector<std::uint8_t> block(const Sample& s) {
  const std::uint32_t n = std::uint32_t(s.places.size()), groups = (n + ir::kShapeGroup - 1) / ir::kShapeGroup;
  ir::ShapeHead h{};
  std::memcpy(h.magic, ir::kShapeMagic, sizeof h.magic);
  h.points = n, h.values = s.each, h.places = s.place_form, h.speeds = s.speeds.empty() ? ir::SpeedForm::None : s.speed_form;
  h.normals = s.normals.empty() ? ir::NormalForm::None : ir::NormalForm::Octahedral, h.value_form = s.each ? s.value_form : ir::ValueForm::None;
  std::vector<std::uint8_t> out(sizeof h);
  const auto stream = [&](const auto& all) {
    out.resize((out.size() + 255) / 256 * 256);
    const std::uint64_t at = out.size();
    const auto* from = reinterpret_cast<const std::uint8_t*>(all.data());
    out.insert(out.end(), from, from + all.size() * sizeof all[0]);
    return at;
  };
  const auto ends = [](const std::vector<P3>& all, std::uint32_t from, std::uint32_t to, int a) {
    double lo = all[from][a], hi = lo;
    for (std::uint32_t i = from; i < to; ++i) lo = std::min(lo, all[i][a]), hi = std::max(hi, all[i][a]);
    return std::pair{lo, hi};
  };
  std::vector<ir::ShapeGroup> heads(groups);
  for (std::uint32_t g = 0; g < groups; ++g) {
    const std::uint32_t from = g * ir::kShapeGroup, to = std::min(n, from + ir::kShapeGroup);
    for (int a = 0; a < 3; ++a) {
      const auto [lo, hi] = ends(s.places, from, to, a);
      heads[g].low[a] = std::nextafter(float(lo), -INFINITY);
      heads[g].step = std::max(heads[g].step, float((hi - heads[g].low[a]) / 65534));
      if (s.speeds.empty()) continue;
      const auto [slow, fast] = ends(s.speeds, from, to, a);
      heads[g].middle[a] = float((slow + fast) / 2);
      heads[g].speed_step = std::max(heads[g].speed_step, float((fast - slow) / 2 / 1020));
    }
  }
  if (h.places == ir::PlaceForm::Groups || h.speeds == ir::SpeedForm::Groups) h.groups_at = stream(heads);
  const auto floats = [&](const std::vector<P3>& all) {
    std::vector<float> f;
    for (const P3& p : all)
      for (const double x : p) f.push_back(float(x));
    return stream(f);
  };
  if (h.places == ir::PlaceForm::Groups) {
    std::vector<std::uint16_t> w;
    for (std::uint32_t i = 0; i < n; ++i)
      for (int a = 0; a < 3; ++a) {
        const auto& g = heads[i / ir::kShapeGroup];
        w.push_back(std::uint16_t(g.step > 0 ? std::lround((s.places[i][a] - g.low[a]) / g.step) : 0));
      }
    h.places_at = stream(w);
  } else {
    h.places_at = floats(s.places);
  }
  if (h.speeds == ir::SpeedForm::Groups) {
    std::vector<std::uint32_t> w;
    for (std::uint32_t i = 0; i < n; ++i) {
      const auto& g = heads[i / ir::kShapeGroup];
      const auto of = [&](int a, double by) { return g.speed_step > 0 ? std::lround((s.speeds[i][a] - g.middle[a]) / g.speed_step / by) : 0; };
      w.push_back(std::uint32_t(of(0, 1) + 1024) | std::uint32_t(of(1, 1) + 1024) << 11 | std::uint32_t(std::min(of(2, 2) + 512, 1023l)) << 22);
    }
    h.speeds_at = stream(w);
  } else if (h.speeds == ir::SpeedForm::Floats) {
    h.speeds_at = floats(s.speeds);
  }
  if (!s.normals.empty()) {
    std::vector<std::uint32_t> w;
    for (const P3& p : s.normals) w.push_back(octahedral(p));
    h.normals_at = stream(w);
  }
  if (s.each) {
    for (std::uint32_t k = 0; k < s.each; ++k) {
      h.value_low[k] = INFINITY, h.value_high[k] = -INFINITY;
      for (std::uint32_t i = k; i < s.values.size(); i += s.each) h.value_low[k] = std::min(h.value_low[k], float(s.values[i])), h.value_high[k] = std::max(h.value_high[k], float(s.values[i]));
    }
    const double most = s.value_form == ir::ValueForm::Bytes ? 255 : 65535;
    std::vector<std::uint8_t> bytes;
    for (std::uint32_t i = 0; i < s.values.size(); ++i) {
      const float lo = h.value_low[i % s.each], hi = h.value_high[i % s.each];
      const auto v = std::uint32_t(hi > lo ? std::lround((s.values[i] - lo) / (hi - lo) * most) : 0);
      bytes.push_back(std::uint8_t(v));
      if (s.value_form == ir::ValueForm::Words) bytes.push_back(std::uint8_t(v >> 8));
    }
    h.values_at = stream(bytes);
  }
  for (int a = 0; a < 3; ++a) {
    const auto [lo, hi] = ends(s.places, 0, n, a);
    h.low[a] = float(lo), h.high[a] = float(hi);
  }
  out.resize((out.size() + 3) / 4 * 4);
  h.bytes = out.size();
  std::memcpy(out.data(), &h, sizeof h);
  return out;
}

/// Blocks by a name of the test's own, which stands for their SHA-256.
struct Blobs final : ir::Blobs {
  std::map<ir::Hash, std::vector<std::uint8_t>> all;
  ir::Hash add(std::vector<std::uint8_t> bytes) {
    const ir::Hash name = ir::blake3(bytes);
    all.emplace(name, std::move(bytes));
    return name;
  }
  Held open(const ir::Hash& id, bool) const override {
    const auto it = all.find(id);
    if (it == all.end()) throw std::runtime_error("no blob " + id.hex());
    return {it->second, nullptr};
  }
};

/// A ShapeMesh. Of `vertices` and `shares` what the record says where they are empty.
struct Mesh {
  std::uint32_t points = 0;
  std::vector<std::uint32_t> indices, vertices, shares;
  std::vector<float> uvs, colors, owns;
  bool bare = false;
  std::uint32_t vertex_count() const { return vertices.empty() ? points : std::uint32_t(vertices.size()); }
  std::uint32_t point(std::uint32_t vertex) const { return vertices.empty() ? vertex : vertices[vertex]; }
  std::uint32_t share(std::uint32_t vertex) const { return shares.empty() ? vertex : shares[vertex]; }
  std::vector<std::uint8_t> bytes() const {
    schema::ShapeMeshT m;
    m.points = points, m.indices = indices, m.vertices = vertices, m.shares = shares, m.uvs = uvs, m.colors = colors, m.owns = owns, m.bare = bare;
    flatbuffers::FlatBufferBuilder b;
    b.Finish(schema::ShapeMesh::Pack(b, &m));
    return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
  }
};

/// What a vertex should be at a moment.
struct Vertex {
  P3 place{}, normal{};
  double value = 0;
};
/// `normals`: those that the samples bring, at the same moment, or none.
inline std::vector<Vertex> posed(const Mesh& m, const scene::Shape& s, const scene::Shape::At& at, const Blobs& blobs, std::uint32_t value = 0xFFFFFFFFu,
                                 const std::vector<P3>* normals = nullptr) {
  const auto& from = blobs.all.at(s.samples[at.from]);
  const auto& to = blobs.all.at(s.samples[at.to]);
  std::string why;
  const auto a = *ir::shape_head(from, from.size(), why), b = *ir::shape_head(to, to.size(), why);
  const double w = at.share, h = s.step;
  std::vector<Vertex> out(m.vertex_count());
  for (std::uint32_t v = 0; v < out.size(); ++v) {
    const auto x = ir::shape_point(a, from.data(), m.point(v)), y = ir::shape_point(b, to.data(), m.point(v));
    for (int k = 0; k < 3; ++k) {
      const double p = x.place[k], q = y.place[k];
      out[v].place[k] = s.carried ? (2 * w * w * w - 3 * w * w + 1) * p + (w * w * w - 2 * w * w + w) * h * x.speed[k] + (3 * w * w - 2 * w * w * w) * q + (w * w * w - w * w) * h * y.speed[k]
                                  : p + (q - p) * w;
    }
    if (value != 0xFFFFFFFFu) out[v].value = x.values[value] + (double(y.values[value]) - x.values[value]) * w;
  }
  if (normals) {
    for (std::uint32_t v = 0; v < out.size(); ++v) out[v].normal = (*normals)[m.point(v)];
    return out;
  }
  std::map<std::uint32_t, P3> sums;
  const auto minus = [](const P3& p, const P3& q) { return P3{p[0] - q[0], p[1] - q[1], p[2] - q[2]}; };
  const auto length = [](const P3& p) { return std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]); };
  for (std::size_t c = 0; c < m.indices.size(); ++c) {
    const std::size_t t = c / 3 * 3, i = c - t;
    const P3& o = out[m.indices[c]].place;
    const P3 x = minus(out[m.indices[t + (i + 1) % 3]].place, o), y = minus(out[m.indices[t + (i + 2) % 3]].place, o);
    const P3 n{x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
    const double area = length(n), angle = std::atan2(area, x[0] * y[0] + x[1] * y[1] + x[2] * y[2]);
    P3& sum = sums[m.share(m.indices[c])];
    for (int k = 0; k < 3; ++k) sum[k] += area > 0 ? n[k] / area * angle : 0;
  }
  for (std::uint32_t v = 0; v < out.size(); ++v) {
    const P3 n = sums[m.share(v)];
    const double size = length(n);
    out[v].normal = size > 0 ? P3{n[0] / size, n[1] / size, n[2] / size} : P3{0, 0, 1};
  }
  return out;
}

/// A grid of (across + 1) x (down + 1) points over (0, 0) to (1, 1), its triangles facing +Z.
inline Mesh grid(std::uint32_t across, std::uint32_t down) {
  Mesh m;
  m.points = (across + 1) * (down + 1);
  for (std::uint32_t y = 0; y < down; ++y)
    for (std::uint32_t x = 0; x < across; ++x) {
      const std::uint32_t a = y * (across + 1) + x, b = a + 1, c = a + across + 1, d = c + 1;
      m.indices.insert(m.indices.end(), {a, b, d, a, d, c});
    }
  return m;
}

}  // namespace palladion::render::shapes::testing
