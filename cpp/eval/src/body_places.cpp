#include "palladion/eval/body_places.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include "palladion/eval/depth.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

using Point3 = BodyDepth::Point;

/// The same numbers from 0 to 1 at every build.
struct Random {
  std::uint32_t state = 0x9e3779b9u;
  double unit() {
    state = state * 747796405u + 2891336453u;
    const std::uint32_t w = ((state >> ((state >> 28) + 4)) ^ state) * 277803737u;
    return double((w >> 22 ^ w) >> 8) * 0x1p-24;
  }
};

/// The triangles of a surface as they are drawn, where they lie in the body at rest; those with a corner that is no number left out.
/// Of a formula's grid no more than `cells`, any of them; false, and none, where all are asked for and are more than `most`.
bool triangles_of(const ir::Container& package, const SceneEvaluator::Impl& e, const EvaluatedScene& now, std::uint32_t node, std::size_t cells, std::size_t most, Random& random,
                  std::vector<BodyDepth::Triangle>& out) {
  const NodePrep& p = e.nodes[node];
  const auto& size = now.nodes[node][schema::PropertyId::RestSize];
  const RestPlace rest = at_rest_of(p.at_rest, size[0], size[1], size[2]);
  std::vector<Point3> points;
  const auto add = [&](double x, double y, double z) {
    Point3& o = points.emplace_back();
    for (std::size_t r = 0; r < 3; ++r) o[r] = rest[4 * r] * x + rest[4 * r + 1] * y + rest[4 * r + 2] * z + rest[4 * r + 3];
  };
  const double det = rest[0] * (rest[5] * rest[10] - rest[6] * rest[9]) - rest[1] * (rest[4] * rest[10] - rest[6] * rest[8]) + rest[2] * (rest[4] * rest[9] - rest[5] * rest[8]);
  bool turned = det < 0;
  const auto triangle = [&](std::size_t a, std::size_t b, std::size_t c) {
    if (turned) std::swap(b, c);
    const BodyDepth::Triangle t{points[a], points[b], points[c]};
    if (std::ranges::all_of(t, [](const Point3& q) { return std::isfinite(q[0] + q[1] + q[2]); })) out.push_back(t);
  };
  if (p.surface) {
    const KernelInfo& k = p.kernel;
    const std::uint32_t nu = k.u_samples, nv = k.v_samples;
    if (nu < 2 || nv < 2) return true;
    const auto [time, reads] = e.taken_by(node, now);
    const auto corner = [&, time = time, reads = reads](std::uint32_t x, std::uint32_t y) {
      const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / (nu - 1), k.domain[2] + (k.domain[3] - k.domain[2]) * y / (nv - 1)};
      Dual at[3];
      p.surface->evaluate(Point{FrameGrid::seconds(time), uv, reads}, std::span<Dual>(at, 3));
      add(at[0].v, at[1].v, at[2].v);
    };
    turned ^= (k.domain[1] < k.domain[0]) != (k.domain[3] < k.domain[2]);
    const std::size_t all = std::size_t(nu - 1) * (nv - 1);
    if (cells < all) {
      for (std::size_t c = 0; c < cells; ++c) {
        const auto x = std::uint32_t(random.unit() * (nu - 1)), y = std::uint32_t(random.unit() * (nv - 1));
        const std::size_t a = points.size();
        corner(x, y), corner(x + 1, y), corner(x, y + 1), corner(x + 1, y + 1);
        triangle(a, a + 1, a + 3), triangle(a, a + 3, a + 2);
      }
      return true;
    }
    if (2 * all > most) return false;
    for (std::uint32_t y = 0; y < nv; ++y)
      for (std::uint32_t x = 0; x < nu; ++x) corner(x, y);
    for (std::uint32_t y = 0; y + 1 < nv; ++y)
      for (std::uint32_t x = 0; x + 1 < nu; ++x) {
        const std::size_t a = std::size_t(y) * nu + x, b = a + nu + 1;
        triangle(a, a + 1, b), triangle(a, b, a + nu);
      }
    return true;
  }
  const auto* s = package.package()->composition()->nodes()->Get(node)->kind_as_Surface();
  const auto* source = s ? s->source_as_MeshResource() : nullptr;
  if (!source) return true;
  const auto* mesh = flatbuffers::GetRoot<schema::MeshData>(package.resource(source->data()->index()).data());
  if (!mesh->positions() || !mesh->indices()) return true;
  if (mesh->indices()->size() / 3 > most) return false;
  for (std::uint32_t k = 0; k + 2 < mesh->positions()->size(); k += 3) add(mesh->positions()->Get(k), mesh->positions()->Get(k + 1), mesh->positions()->Get(k + 2));
  for (std::uint32_t k = 0; k + 2 < mesh->indices()->size(); k += 3) {
    const std::size_t a = mesh->indices()->Get(k), b = mesh->indices()->Get(k + 1), c = mesh->indices()->Get(k + 2);
    if (std::max({a, b, c}) < points.size()) triangle(a, b, c);
  }
  return true;
}

/// The Surface nodes that bound a body together, `first` the first.
std::vector<std::uint32_t> bounding(const SceneEvaluator::Impl& e, std::uint32_t first) {
  std::vector<std::uint32_t> out{first};
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
    if (e.nodes[i].body_with == first) out.push_back(i);
  return out;
}

}  // namespace

std::vector<BodyPlace> body_places(const ir::Container& package, const SceneEvaluator& scene, const EvaluatedScene& now, std::uint32_t first, bool inside,
                                   std::size_t count, std::size_t most) {
  const SceneEvaluator::Impl& e = impl_of(scene);
  Random random;
  const auto unit = [&] { return random.unit(); };
  std::vector<BodyDepth::Triangle> all;
  std::vector<BodyPlace> out;
  if (inside) {
    for (const std::uint32_t i : bounding(e, first))
      if (!triangles_of(package, e, now, i, SIZE_MAX, most, random, all) || all.size() > most) return out;
  } else {
    triangles_of(package, e, now, first, count, SIZE_MAX, random, all);
  }
  if (all.empty()) return out;
  std::vector<double> until;  // the area of the triangles up to each
  double area = 0;
  for (const auto& [a, b, c] : all) {
    Point3 u, v;
    for (std::size_t k = 0; k < 3; ++k) u[k] = b[k] - a[k], v[k] = c[k] - a[k];
    until.push_back(area += std::hypot(u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]));
  }
  if (!(area > 0)) return out;  // nothing of it is drawn, or none that was looked at
  const auto on_skin = [&] {
    const auto& [a, b, c] = all[std::min<std::size_t>(std::size_t(std::ranges::upper_bound(until, unit() * area) - until.begin()), all.size() - 1)];
    const double x = std::sqrt(unit()), y = unit();
    Point3 o;
    for (std::size_t k = 0; k < 3; ++k) o[k] = a[k] * (1 - x) + b[k] * (x * (1 - y)) + c[k] * (x * y);
    return o;
  };
  const auto take = [&](const Point3& p, double depth) { out.push_back({{float(p[0]), float(p[1]), float(p[2])}, float(depth)}); };
  if (inside) {
    // Between two places of the skin much lies within; next to one of them, near the skin.
    const BodyDepth body(all);
    static constexpr double kWay[] = {0.5, 0.002, 0.3, 0.05};
    for (std::size_t k = 0; out.size() < count && k < 8 * count; ++k) {
      const Point3 a = on_skin(), b = on_skin();
      Point3 at;
      for (std::size_t c = 0; c < 3; ++c) at[c] = a[c] + (b[c] - a[c]) * kWay[k % 4];
      if (const double depth = body.at(at); depth > 0) take(at, depth);
    }
    return out;
  }
  while (out.size() < count) take(on_skin(), 0);
  return out;
}

bool body_varies(const SceneEvaluator& scene, std::uint32_t first) {
  constexpr std::size_t kSize = std::size_t(schema::PropertyId::RestSize);
  const SceneEvaluator::Impl& e = impl_of(scene);
  return std::ranges::any_of(bounding(e, first), [&](std::uint32_t i) { return e.nodes[i].surface_varies || e.nodes[i].track[kSize] >= 0 || e.nodes[i].base[kSize].program; });
}

}  // namespace palladion::eval
