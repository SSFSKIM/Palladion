#include "frame.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "palladion/ir/light_colour.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/view3d/lit.h"

namespace palladion::render::clear {

const regions::FrameContext& context(const void* frame) { return regions::FrameContext::from(frame); }
const Solids& solids_of(const void* frame) {
  const auto& s = context(frame).producers.clear;
  if (!s) throw std::invalid_argument("clear solids: the frame context holds none");
  return *s;
}

Places places(const view3d::FrameData& view, const Solids& s) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  Places p;
  p.of = even(sizeof(ClearFrame) + view3d::lit_step::bytes(view));
  p.solids = even(p.of + sizeof(U) * view.source->scene3->draw_count);
  p.things = p.solids + sizeof(Solid) * s.all.size();
  p.bytes = p.things + rays::met::bytes(view);
  return p;
}

std::size_t most_pairs(const view3d::FrameData& view, const Solids& s) { return s.all.size() * view3d::casting_lamps(*view.source->scene3).size(); }
std::vector<Pair> pairs_of(const void* frame, U step, std::vector<U>* round) {
  const auto& view = *context(frame).producers.view;
  const auto& s = *view.source->scene3;
  struct Stands {
    U which, draw;
    regions::Box box;
    float share;
    std::vector<U> lamps{};
  };
  std::vector<Stands> all;
  U which = 0;
  const auto& ids = view.triangle_ids();
  for (const Solids::One& one : solids_of(frame).all) {
    if (one.draw >= ids.first.size() || !ids.first[one.draw]) continue;  // as put_frame numbers them
    const scene::Draw3& w = s.draw(one.draw);
    const U at = which++;
    const bool mesh = w.kind == scene::Draw3::Kind::Mesh;
    if (!w.casts_shadows || (!mesh && (!w.shape || w.shape->skinned()))) continue;  // how large a formula's surface is only the GPU knows
    const scene::Mat4 m = scene::seen_from(w.model[w.model.size() == 1 ? 0 : step], s.origin);
    const regions::Box own = mesh ? view.mesh(one.draw).bounds : regions::Box{{w.shape->low[0], w.shape->low[1], w.shape->low[2]}, {w.shape->high[0], w.shape->high[1], w.shape->high[2]}};
    Stands o{at, one.draw, {{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}}, w.material.base_color[3]};
    for (U corner = 0; corner < 8; ++corner)
      for (std::size_t c = 0; c < 3; ++c) {
        float x = m[12 + c];
        for (std::size_t k = 0; k < 3; ++k) x += m[4 * k + c] * (corner >> k & 1 ? own.hi : own.lo)[k];
        o.box.lo[c] = std::min(o.box.lo[c], x), o.box.hi[c] = std::max(o.box.hi[c], x);
      }
    for (const U lamp : view3d::casting_lamps(s))
      if ((s.lamps_of.empty() || (s.lamps_at(one.draw).casts >> lamp & 1)) && !std::ranges::binary_search(s.lamps[lamp].stands_in, one.draw)) o.lamps.push_back(lamp);
    all.push_back(std::move(o));
  }
  if (round) {
    round->resize(which);
    for (U k = 0; k < which; ++k) (*round)[k] = k;
  }
  std::vector<Pair> out;
  for (const Stands& a : all) {
    // The rays about a solid go by all that stands in its box too, of whose light as much is stopped: the water in a bowl.
    const auto within = [](const Stands& a, const Stands& b) {
      for (std::size_t c = 0; c < 3; ++c)
        if (!(a.box.lo[c] > b.box.lo[c] && a.box.hi[c] < b.box.hi[c])) return false;
      return a.share == b.share && a.lamps == b.lamps;
    };
    const Stands* outer = nullptr;
    for (const Stands& b : all)
      if (within(a, b) && (!outer || within(*outer, b))) outer = &b;
    if (outer) {
      if (round) (*round)[a.which] = outer->which;
      continue;
    }
    Pair p{{}, 0, a.which, 0, a.share, 0};
    for (std::size_t c = 0; c < 3; ++c) p.middle[c] = (a.box.lo[c] + a.box.hi[c]) / 2, p.radius += (a.box.hi[c] - a.box.lo[c]) * (a.box.hi[c] - a.box.lo[c]) / 4;
    p.radius = std::sqrt(p.radius);
    if (!(p.radius > 0)) continue;
    for (const U lamp : a.lamps) p.lamp = lamp, out.push_back(p);
  }
  return out;
}

void put_frame(const void* frame, ClearFrame f, U step, U light, U width, std::byte* to) {
  const auto& view = *context(frame).producers.view;
  const Solids& solids = solids_of(frame);
  const auto& d = *view.source;
  const auto& s = *d.scene3;
  const U steps = U(scene::scene3_steps(d));
  const Places at = places(view, solids);
  f.lit = sizeof f / 4, f.lamps = view.view3d.lights;
  f.lights = view3d::lit_step::reach_at(view) ? U((sizeof f + view3d::lit_step::reach_at(view)) / 4) : 0;
  f.glints = U((sizeof f + view3d::lit_step::glints_at(view)) / 4);
  for (const U lamp : view3d::casting_lamps(s)) f.casting[lamp / 32] |= 1u << lamp % 32;
  const auto& flat = view.view3d.steps.at(0).background;
  const auto behind = ir::to_light(std::array{flat[0], flat[1], flat[2]});
  std::ranges::copy(behind, f.behind);
  f.sky = !view.view3d.around.empty(), f.shaped = f.sky || view3d::has_panel(s);
  // The moment that shows the view's step, or the one next to it of a shutter of more steps than moments.
  U shown = 0;
  const auto off = [&](U k) { return std::abs(int(rays::moment_step(k, steps)) - int(step)); };
  for (U k = 1; k < rays::kMoments; ++k)
    if (off(k) < off(shown)) shown = k;
  f.moment = 1u << shown;
  f.near = d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)].near;
  view3d::lit_step::put(view, step, light, width, to + sizeof f);
  std::vector<U> of(s.draw_count);
  std::vector<Solid> bodies;
  const auto& ids = view.triangle_ids();
  std::vector<U> round;
  pairs_of(frame, step, &round);
  for (const Solids::One& one : solids.all) {
    if (one.draw >= ids.first.size() || !ids.first[one.draw]) continue;  // no triangle
    bodies.push_back({one.draw, view.index_count(one.draw) / 3, one.ior, one.depth, one.rank, {}, {}, round.at(bodies.size())});
    std::ranges::copy(one.drawn.middle, bodies.back().middle), std::ranges::copy(one.drawn.by, bodies.back().by);
    of.at(one.draw) = U(bodies.size());
  }
  s.each_draw([&](U i, const scene::Draw3& w) {
    if (!w.casts_shadows || w.domain != schema::RadiometricDomain::SceneReferred) of[i] |= 1u << 16;  // kNoShadow
    if (scene::shows_sky(w)) f.picture = i + 1;
  });
  std::memcpy(to + at.of, of.data(), of.size() * sizeof(U)), f.of = U(at.of / 4);
  std::memcpy(to + at.solids, bodies.data(), bodies.size() * sizeof(Solid)), f.solids = U(at.solids / 4), f.count = U(bodies.size());
  const std::vector<U> things = rays::met::things(frame, view, *solids.seen);
  std::memcpy(to + at.things, things.data(), things.size() * sizeof(U)), f.things = U(at.things / 4);
  std::memcpy(to, &f, sizeof f);
}

}  // namespace palladion::render::clear
