#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <stdexcept>

#include "palladion/ir/schema.h"
#include "palladion/render/clear/clear.h"
#include "palladion/render/view3d/lit.h"

namespace palladion::render::clear {
namespace {
using U = std::uint32_t;

// A mesh as it was made: what its size under any matrix follows from.
struct Shape {
  double volume = 0;              // signed; as wide as its box where that is nothing
  double area = 0;
  std::array<double, 9> leans{};  // the sum over its triangles of area * n n^T
  double box = 0;
  std::array<double, 3> low{}, high{};
};
Shape shape_of(const schema::MeshData& m) {
  Shape o;
  const auto* p = m.positions();
  const auto* t = m.indices();
  if (!p || !t || p->size() < 9) return o;
  std::array<double, 3> lo, hi;
  lo.fill(INFINITY), hi.fill(-INFINITY);
  const auto at = [&](U v) { return std::array<double, 3>{double(p->Get(3 * v)), double(p->Get(3 * v + 1)), double(p->Get(3 * v + 2))}; };
  for (U v = 0; v < p->size() / 3; ++v)
    for (const auto q = at(v); const std::size_t k : {0, 1, 2}) lo[k] = std::min(lo[k], q[k]), hi[k] = std::max(hi[k], q[k]);
  o.low = lo, o.high = hi;
  o.box = (hi[0] - lo[0]) * (hi[1] - lo[1]) * (hi[2] - lo[2]);
  const std::array<double, 3> mid{(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
  for (U k = 0; k + 2 < t->size(); k += 3) {
    std::array<std::array<double, 3>, 3> c;
    for (const U j : {0u, 1u, 2u}) {
      c[j] = at(t->Get(k + j));
      for (const std::size_t i : {0, 1, 2}) c[j][i] -= mid[i];
    }
    const std::array<double, 3> a{c[1][0] - c[0][0], c[1][1] - c[0][1], c[1][2] - c[0][2]}, b{c[2][0] - c[0][0], c[2][1] - c[0][1], c[2][2] - c[0][2]};
    const std::array<double, 3> n{(a[1] * b[2] - a[2] * b[1]) / 2, (a[2] * b[0] - a[0] * b[2]) / 2, (a[0] * b[1] - a[1] * b[0]) / 2};
    o.volume += (c[0][0] * n[0] + c[0][1] * n[1] + c[0][2] * n[2]) / 3;
    const double area = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(area > 0)) continue;
    o.area += area;
    for (std::size_t i = 0; i < 3; ++i)
      for (std::size_t j = 0; j < 3; ++j) o.leans[3 * i + j] += n[i] * n[j] / area;
  }
  return o;
}
const Shape& kept_shape(const ir::Hash& mesh, const ir::ResourceFn& resources) {
  static std::mutex m;
  static std::map<ir::Hash, Shape> kept;  // some hundred bytes each
  {
    const std::lock_guard lock(m);
    if (const auto it = kept.find(mesh); it != kept.end()) return it->second;
  }
  const auto bytes = resources(mesh);
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<schema::MeshData>(nullptr)) throw std::invalid_argument("clear solids: mesh " + mesh.hex() + " is none");
  const Shape made = shape_of(*flatbuffers::GetRoot<schema::MeshData>(bytes.data()));
  const std::lock_guard lock(m);
  return kept.emplace(mesh, made).first->second;
}

// By four times what clear_solids.slang's `slack` sets a ray's beginning off a face there, in steps of two, so that a camera that moves
// doesn't change it in every frame; and by no more than a fiftieth of what is thinner still.
rays::Casters::Drawn drawn_in(const scene::Draw3& w, const std::array<double, 3>& low, const std::array<double, 3>& high, const scene::Vec3d& origin,
                              const std::array<double, 3>& eye) {
  scene::Mat4 m = scene::seen_from(w.model.front(), origin);
  if (w.copied && !w.copied->below.empty()) {
    const scene::Mat4 a = m, b = w.copied->below.front();
    for (int k = 0; k < 4; ++k)
      for (int r = 0; r < 3; ++r) m[4 * k + r] = a[r] * b[4 * k] + a[4 + r] * b[4 * k + 1] + a[8 + r] * b[4 * k + 2] + (k == 3 ? a[12 + r] : 0);
  }
  rays::Casters::Drawn o;
  std::array<double, 3> half, wide, at{m[12], m[13], m[14]};
  for (std::size_t k = 0; k < 3; ++k) {
    o.middle[k] = float((low[k] + high[k]) / 2), half[k] = (high[k] - low[k]) / 2, wide[k] = std::hypot(m[4 * k], m[4 * k + 1], m[4 * k + 2]) * half[k];
    for (std::size_t r = 0; r < 3; ++r) at[r] += m[4 * k + r] * double(o.middle[k]);
  }
  double far = 0;
  for (std::size_t r = 0; r < 3; ++r) far = std::max({far, std::abs(at[r]), std::abs(at[r] - eye[r])});
  far += std::hypot(wide[0], wide[1], wide[2]);
  if (!(far > 0) || !std::isfinite(far)) return {};
  const double hair = 4 * (2.5e-6 * std::exp2(std::ceil(std::log2(far))) + 1e-7);
  for (std::size_t k = 0; k < 3; ++k) o.by[k] = wide[k] > 0 ? float(1 - std::min(hair / wide[k], .02)) : 1;
  return o;
}

}  // namespace

std::shared_ptr<const Solids> Solids::of(const std::shared_ptr<const scene::FrameDescription>& d, const ir::ResourceFn& resources,
                                         const std::function<std::size_t(const ir::Hash&)>& bytes) {
  if (!d->scene3 || std::ranges::none_of(d->scene3->runs, [](const auto& p) { return p.run->clear; })) return nullptr;
  auto out = std::make_shared<Solids>();
  std::vector<std::pair<bool, double>> gives;  // one with other faces at each moment flows: it gives way to all that holds it or lies in it; then the larger to the smaller
  const auto eye = view3d::surface_camera(d->view->steps.at(0), 16, 16);
  const std::array<double, 3> from{eye.origin[0], eye.origin[1], eye.origin[2]};
  std::vector<rays::Casters::Drawn> drawn(d->scene3->draw_count);
  d->scene3->each_draw([&](U i, const scene::Draw3& w) {
    if (!scene::bends(w) || !(w.material.base_color[3] > 0) || w.model.empty()) return;
    One one{.draw = i, .ior = w.clear->ior, .depth = w.clear->depth};
    const auto& m = w.model.front().turn;
    const std::array<double, 9> a{m[0], m[4], m[8], m[1], m[5], m[9], m[2], m[6], m[10]};  // rows
    // Its cofactors: what they make of a normal times an area is that of the triangle where it stands.
    const std::array<double, 9> c{a[4] * a[8] - a[5] * a[7], a[5] * a[6] - a[3] * a[8], a[3] * a[7] - a[4] * a[6],
                                  a[2] * a[7] - a[1] * a[8], a[0] * a[8] - a[2] * a[6], a[1] * a[6] - a[0] * a[7],
                                  a[1] * a[5] - a[2] * a[4], a[2] * a[3] - a[0] * a[5], a[0] * a[4] - a[1] * a[3]};
    const double det = std::abs(a[0] * c[0] + a[1] * c[1] + a[2] * c[2]);
    double box = 0;
    if (w.kind == scene::Draw3::Kind::Mesh) {
      const Shape& s = kept_shape(w.mesh, resources);
      box = s.box;
      one.drawn = drawn_in(w, s.low, s.high, d->scene3->origin, from);
      if (one.depth == 0) {
        double square = 0;  // the trace of c leans c^T
        for (std::size_t r = 0; r < 3; ++r)
          for (std::size_t j = 0; j < 3; ++j)
            for (std::size_t k = 0; k < 3; ++k) square += c[3 * r + j] * s.leans[3 * j + k] * c[3 * r + k];
        const double area = std::sqrt(std::max(square * s.area, 0.0)), volume = std::abs(s.volume) * det;
        one.depth = float(area > 0 && volume > 0 ? 4 * volume / area : 0);
      }
    }
    if (w.kind == scene::Draw3::Kind::Shape && !w.shape->slides) {
      const auto &lo = w.shape->low, &hi = w.shape->high;
      one.drawn = drawn_in(w, {lo[0], lo[1], lo[2]}, {hi[0], hi[1], hi[2]}, d->scene3->origin, from);
    }
    drawn[i] = one.drawn;
    if (w.kind == scene::Draw3::Kind::Shape) box = double(w.shape->high[0] - w.shape->low[0]) * (w.shape->high[1] - w.shape->low[1]) * (w.shape->high[2] - w.shape->low[2]);
    if (!(one.depth > 0)) one.depth = 1;
    gives.emplace_back(w.kind == scene::Draw3::Kind::Shape && w.shape->slides, box * det);
    out->throws = out->throws || w.casts_shadows, out->whole = out->whole && w.material.base_color[3] >= 1;
    out->dull = out->dull || w.material.roughness * w.material.roughness > .00201f;
    out->all.push_back(one);
  });
  if (out->all.empty()) return nullptr;
  if (out->all.size() > kMost) throw std::invalid_argument("CLEAR_UNSUPPORTED: " + std::to_string(out->all.size()) + " clear solids in one frame, and " + std::to_string(kMost) + " are the most");
  std::vector<U> order(out->all.size());
  for (U k = 0; k < order.size(); ++k) order[k] = k;
  std::ranges::stable_sort(order, [&](U x, U y) { return gives[x] > gives[y]; });
  for (U k = 0; k < order.size(); ++k) out->all[order[k]].rank = k;
  rays::Casters::Choice choice;  // not `between`: a way begins at what a view's own step shows
  choice.seen = true, choice.bytes = bytes, choice.drawn = drawn;
  std::vector<std::uint8_t> met;  // all but the sky's picture, which stands nowhere
  if (d->scene3->picture) d->scene3->each_draw([&](U, const scene::Draw3& w) { met.push_back(!scene::shows_sky(w)); }), choice.only = met;
  out->throws = out->throws && !view3d::casting_lamps(*d->scene3).empty();
  out->seen = rays::Casters::of(d, U(scene::scene3_steps(*d)), rays::kMoments, choice);
  if (!out->seen) return nullptr;  // all that there is has been scaled to a point
  return out;
}

}  // namespace palladion::render::clear
