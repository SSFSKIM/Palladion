#include "moving.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "palladion/ir/shape_block.h"

namespace palladion::reference::scene {
namespace {
/// Of length 1; none where two that point against each other leave nothing but rounding.
Vec made_unit(const Vec& n) {
  const double l = length(n);
  return l > 1e-9 ? n / l : Vec{};
}
}  // namespace

ShapeAt read_shape(std::span<const std::uint8_t> block, std::uint32_t points, std::uint32_t values, std::uint32_t value) {
  std::string why;
  const auto head = ir::shape_head(block, block.size(), why);
  if (!head) throw std::runtime_error("a sample of a mesh " + why);
  if (head->points != points) throw std::runtime_error("a sample of a mesh has " + std::to_string(head->points) + " points, and the mesh " + std::to_string(points));
  if (head->values != values) throw std::runtime_error("a sample of a mesh has " + std::to_string(head->values) + " numbers at each point, and the mesh " + std::to_string(values));
  ShapeAt out;
  const auto wide = [](const std::array<float, 3>& v) { return Vec{v[0], v[1], v[2]}; };
  for (std::uint32_t k = 0; k < points; ++k) {
    const ir::ShapePoint p = ir::shape_point(*head, block.data(), k);
    out.places.push_back(wide(p.place)), out.speeds.push_back(wide(p.speed));
    if (value < head->values) out.values.push_back(p.values[value]);
    if (head->normals == ir::NormalForm::Octahedral) {
      std::array<std::int16_t, 2> q;
      std::memcpy(&q, block.data() + head->normals_at + 4ull * k, sizeof q);
      double x = std::max(q[0] / 32767.0, -1.0), y = std::max(q[1] / 32767.0, -1.0);
      const double z = 1 - std::fabs(x) - std::fabs(y);
      if (z < 0) {  // the lower half, folded out over the corners
        const double folded = (1 - std::fabs(y)) * std::copysign(1.0, x);
        y = (1 - std::fabs(x)) * std::copysign(1.0, y), x = folded;
      }
      out.normals.push_back(unit({x, y, z}));
    }
  }
  return out;
}

Posed between(const ShapeAt& a, const ShapeAt& b, double w, double seconds, bool carried) {
  Posed out;
  const double u = 1 - w;
  for (std::size_t k = 0; k < a.places.size(); ++k)
    out.places.push_back(carried ? a.places[k] * (u * u * (1 + 2 * w)) + b.places[k] * (w * w * (3 - 2 * w)) + (a.speeds[k] * (u * u * w) - b.speeds[k] * (w * w * u)) * seconds
                                 : a.places[k] * u + b.places[k] * w);
  if (!a.normals.empty() && !b.normals.empty())
    for (std::size_t k = 0; k < a.normals.size(); ++k) out.normals.push_back(made_unit(a.normals[k] * u + b.normals[k] * w));
  if (!a.values.empty() && !b.values.empty())
    for (std::size_t k = 0; k < a.values.size(); ++k) out.values.push_back(a.values[k] * u + b.values[k] * w);
  return out;
}

Posed gone_on(const ShapeAt& a, double seconds) {
  Posed out{.places = a.places, .normals = a.normals, .values = a.values};
  for (std::size_t k = 0; k < out.places.size(); ++k) out.places[k] = a.places[k] + a.speeds[k] * seconds;
  return out;
}

std::shared_ptr<Shape> shape_of(const schema::ShapeMesh& mesh, const Posed& points) {
  auto shape = std::make_shared<Shape>();
  const auto* named = mesh.vertices();
  const std::uint32_t vertices = named && named->size() ? named->size() : mesh.points();
  const auto point = [&](std::uint32_t v) { return named && named->size() ? named->Get(v) : v; };
  for (std::uint32_t v = 0; v < vertices; ++v) {
    shape->points.push_back(points.places[point(v)]);
    if (!points.normals.empty()) shape->normals.push_back(points.normals[point(v)]);
    if (!points.values.empty()) shape->values.push_back(points.values[point(v)]);
  }
  if (const auto* uv = mesh.uvs())
    for (std::uint32_t k = 0; k + 1 < uv->size(); k += 2) shape->uvs[0].push_back({(*uv)[k], (*uv)[k + 1]});
  if (const auto* c = mesh.colors(); c && c->size()) {
    const std::uint32_t each = c->size() / vertices;
    for (std::uint32_t k = 0; k + each - 1 < c->size(); k += each) {
      shape->colors.push_back({(*c)[k], (*c)[k + 1], (*c)[k + 2]});
      if (each == 4) shape->alphas.push_back((*c)[k + 3]);
    }
  }
  for (std::uint32_t k = 0; k + 2 < mesh.indices()->size(); k += 3) shape->triangles.push_back({mesh.indices()->Get(k), mesh.indices()->Get(k + 1), mesh.indices()->Get(k + 2)});
  const auto faces_own = [&] {
    for (auto& t : shape->triangles)
      for (std::uint32_t& v : t) {
        if (dot(shape->normals[v], shape->normals[v]) > 0) continue;
        const Vec n = cross(shape->points[t[1]] - shape->points[t[0]], shape->points[t[2]] - shape->points[t[0]]);
        if (!(dot(n, n) > 0)) continue;  // no light falls on what has no area
        const auto again = [&](auto& of) { if (!of.empty()) of.push_back(auto(of[v])); };
        again(shape->points), again(shape->colors), again(shape->alphas), again(shape->values), again(shape->uvs[0]);
        shape->normals.push_back(unit(n)), v = std::uint32_t(shape->points.size() - 1);
      }
  };
  if (!points.normals.empty()) return faces_own(), shape;
  const auto* shares = mesh.shares();
  const auto group = [&](std::uint32_t v) { return shares && shares->size() ? shares->Get(v) : v; };
  std::vector<Vec> sums(vertices);
  for (const auto& t : shape->triangles) {
    const std::array<Vec, 3> p{shape->points[t[0]], shape->points[t[1]], shape->points[t[2]]};
    const Vec n = cross(p[1] - p[0], p[2] - p[0]);
    if (!(dot(n, n) > 0)) continue;  // of no area, it faces nowhere
    for (std::size_t k = 0; k < 3; ++k) {
      const Vec a = p[(k + 1) % 3] - p[k], b = p[(k + 2) % 3] - p[k];
      sums[group(t[k])] += unit(n) * std::atan2(length(cross(a, b)), dot(a, b));
    }
  }
  for (std::uint32_t v = 0; v < vertices; ++v) shape->normals.push_back(made_unit(sums[group(v)]));
  faces_own();
  return shape;
}

}  // namespace palladion::reference::scene
