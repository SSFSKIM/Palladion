#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <stdexcept>
#include <unordered_map>

#include "palladion/graph/today.h"
#include "palladion/ir/glow.h"
#include "palladion/ir/light_colour.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/glow/glow.h"
#include "palladion/render/view3d/view.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::glow {
namespace {

using namespace graph;
using U = std::uint32_t;
using scene::Draw3;
using scene::Mat4;
using scene::Pose;

constexpr U kBothSides = 1, kTurns = 2;  // pieces.slang's
constexpr U kMostTriangles = 1u << 21;   // that are looked at; of more, evenly so many

/// The shutter's middle, of what is said for each of its steps, for its two ends with their middle, or once.
template <class T>
const T& halfway(const T* first, std::size_t many) { return first[many / 2]; }

// The inverse of a turn and a place, after `m`: from where `m` leads to the body's own frame.
std::array<float, 12> into(const Pose& body, const Pose& m) {
  std::array<float, 12> out;
  for (int r = 0; r < 3; ++r) {
    double at = 0;
    for (int k = 0; k < 3; ++k) {
      double v = 0;
      for (int j = 0; j < 3; ++j) v += double(body.turn[4 * r + j]) * m.turn[4 * k + j];
      out[4 * r + k] = float(v);
      at += double(body.turn[4 * r + k]) * (m.at[k] - body.at[k]);
    }
    out[4 * r + 3] = float(at);
  }
  return out;
}
std::array<float, 12> rows_of(const Mat4& m) {
  std::array<float, 12> out;
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 4; ++k) out[4 * r + k] = m[4 * k + r];
  return out;
}

struct Boxed {
  std::array<double, 3> lo, hi;
  void grow(double by) {
    for (int k = 0; k < 3; ++k) lo[k] -= by, hi[k] += by;
  }
  bool meets(const Boxed& o) const {
    for (int k = 0; k < 3; ++k)
      if (lo[k] > o.hi[k] || o.lo[k] > hi[k]) return false;
    return true;
  }
};
Boxed placed(const Pose& p, const regions::Box& b) {
  Boxed out;
  for (int r = 0; r < 3; ++r) {
    out.lo[r] = out.hi[r] = p.at[r];
    for (int k = 0; k < 3; ++k) {
      const double x = double(p.turn[4 * k + r]) * b.lo[k], y = double(p.turn[4 * k + r]) * b.hi[k];
      out.lo[r] += std::min(x, y), out.hi[r] += std::max(x, y);
    }
  }
  return out;
}

// Which draws that don't glow stand against one that does: about, by their boxes. One whose box is not known here is left out,
// and rays of the picture still meet it.
std::vector<U> against(std::vector<Boxed> of, const scene::Scene3& s, const std::vector<std::uint8_t>& marks, const MeshSizes& meshes) {
  std::vector<U> out;
  std::ranges::sort(of, {}, [](const Boxed& b) { return b.lo[0]; });
  std::vector<double> reach;  // of all up to one, the furthest
  for (const Boxed& b : of) reach.push_back(std::max(b.hi[0], reach.empty() ? b.hi[0] : reach.back()));
  s.each_draw([&](U i, const Draw3& d) {
    if (marks[i] || d.kind != Draw3::Kind::Mesh || d.copied || d.model.empty() || d.translucent || scene::has_holes(d) || !rays::Casters::blocks(d)) return;
    const Boxed box = placed(halfway(&d.model[0], d.model.size()), meshes(i).bounds);
    auto k = std::ranges::upper_bound(of, box.hi[0], {}, [](const Boxed& b) { return b.lo[0]; }) - of.begin();
    while (k-- > 0 && reach[std::size_t(k)] >= box.lo[0])
      if (of[std::size_t(k)].meets(box)) return out.push_back(i);
  });
  return out;
}

}  // namespace

Layout layout_of(const cells::Room& room) {
  Layout l;
  l.room = room, l.tree = cells::kept_of(room);
  l.bytes = l.tree.bytes;
  const auto take = [&](std::uint64_t bytes) {
    const std::uint64_t at = l.bytes;
    l.bytes += (bytes + 255) / 256 * 256;
    return at;
  };
  const std::uint64_t cells = room.cells;
  l.cells = take(cells::numbers(room) * sizeof(abi::Cell)), l.walk = take(cells::numbers(room) * sizeof(abi::Walk));
  l.pieces = take(std::uint64_t(room.items) * sizeof(abi::Piece));
  l.running = take(4 * kDirections * (cells + 1)), l.kept = take(4 * cells * kDirections * kKept);
  l.maps = take(2 * cells * kMapBytes), l.owners = take(8 * cells);
  return l;
}

std::shared_ptr<const Shining> Shining::of(std::shared_ptr<const scene::FrameDescription> d, const MeshSizes& meshes, const std::function<std::size_t(const ir::Hash&)>& bytes) {
  if (!d || !d->scene3 || !d->scene3->glow.any()) return nullptr;
  const scene::Scene3& s = *d->scene3;
  const U steps = U(scene::scene3_steps(*d));
  auto out = std::make_shared<Shining>();
  for (std::size_t k = 0; k < 3; ++k) out->anchor[k] = std::round(s.origin[k] / 1024) * 1024;

  struct Streams {
    U element = 0;
    std::uint64_t offset = 0;
  };
  std::unordered_map<U, Streams> streams;
  {
    U element = 0;
    if (std::ranges::any_of(s.runs, [](const auto& r) { return r.run->formula; }))
      for (const exprnodes::Group& g : exprnodes::groups_of(s)) {
        for (const exprnodes::Member& m : g.members)
          if (!m.value) streams.emplace(m.draw, Streams{element, m.offset});
        ++element;
      }
    if (std::ranges::any_of(s.runs, [](const auto& r) { return r.run->sampled; }))
      for (const shapes::Group& g : shapes::groups_of(s)) {
        for (const shapes::Member& m : g.members) streams.emplace(m.draw, Streams{element, m.offset});
        ++element;
      }
  }
  const auto placed_among = [](auto& all, const auto& one, const auto& same) {
    const auto at = std::ranges::find_if(all, same);
    if (at != all.end()) return std::int32_t(at - all.begin());
    all.push_back(one);
    return std::int32_t(all.size() - 1);
  };
  const auto work_of = [&](const std::shared_ptr<const eval::RowWork>& w) { return placed_among(out->works, w, [&](const auto& x) { return x->hash == w->hash; }); };

  scene::Encoder e("palladion.glow.v1");
  U bits = 8;  // so that a frame which has no room for its cells makes them larger and still keeps its bodies apart
  std::vector<const Pose*> places;
  for (const scene::Glow::Body& b : s.glow.bodies) {
    const Pose& p = halfway(b.place.data(), b.place.size());
    abi::Body to{};
    const std::array<float, 12> m = rows_of(scene::seen_from(p, out->anchor));
    std::ranges::copy(m, to.place);
    to.side = b.side, to.per_half = 2 / b.side, to.bits = b.bits, to.mask = mask_of(b.rank);
    out->bodies.push_back(to), places.push_back(&p);
    bits = std::max(bits, b.bits);
  }
  e.count(out->bodies).raw(out->bodies.data(), out->bodies.size() * sizeof(abi::Body));

  const auto gives = [](const Draw3& w) { return w.material.throws > 0 && (w.shader || w.material.emission != scene::Vec3{} || (w.copied && w.copied->own[3] != eval::kNone)); };
  out->takes = view3d::takes_of(s, gives);
  const auto of_shader = [&](const Draw3& w) -> std::int32_t {  // or -1
    if (!w.shader) return -1;
    const auto at = std::ranges::find(out->codes, w.shader->program, &Code::program);
    if (at == out->codes.end()) return out->codes.push_back({w.shader->program}), std::int32_t(out->codes.size() - 1);
    return std::int32_t(at - out->codes.begin());
  };
  std::vector<std::uint8_t> marks(s.draw_count);
  std::vector<Boxed> boxes;
  std::uint64_t all = 0, least = 0;  // triangles; and the pieces that they are if none is cut
  for (const scene::Glow::Of& of : s.glow.draws) {
    const Draw3& w = s.draw(of.draw);
    if (w.model.empty()) continue;
    Shine x;
    x.draw = of.draw, x.body = of.body;
    const Pose& at = halfway(&w.model[0], w.model.size());
    const Pose& body = *places.at(of.body);
    e.u32(U(w.kind));
    const auto surface = [&] {
      const Streams& from = streams.at(of.draw);
      x.surface = placed_among(out->surfaces, from.element, [&](U k) { return k == from.element; });
      return from.offset;
    };
    if (w.kind == Draw3::Kind::Mesh) {
      const MeshSize m = meshes(of.draw);
      x.triangles = m.triangles;
      e.hash(w.mesh);
      if (!w.copied) boxes.push_back(placed(at, m.bounds)), boxes.back().grow(out->bodies[of.body].side / 2);
    } else if (w.kind == Draw3::Kind::Kernel) {
      const scene::Kernel& k = w.kernel;
      if (!exprnodes::evaluated(w) || !exprnodes::fits_layout(k)) continue;
      const U leaves = exprnodes::leaf_steps(k), step = rays::moment_step(0, leaves, 1);
      const auto l = exprnodes::streams_layout(k.u_samples, k.v_samples, leaves);
      const std::uint64_t offset = surface();
      x.vertices = offset + l.draw_offset(step), x.indices = offset + l.index_offset(step), x.triangles = 2 * l.cells;
    } else {
      if (!shapes::posed(w)) continue;
      const auto l = shapes::layout_of(*w.shape, shapes::value_of(w));
      x.vertices = surface() + l.vertices_at(rays::moment_step(0, l.steps, 1)), x.triangles = w.shape->triangles;
      e.hash(w.shape->mesh);  // its triangles
    }
    if (w.kind != Draw3::Kind::Mesh || w.copied) {  // where it is the GPU knows: somewhere in its body's cube
      const float across = std::ldexp(out->bodies[of.body].side / 2, int(out->bodies[of.body].bits));
      boxes.push_back(placed(body, {{0, 0, 0}, {across, across, across}})), boxes.back().grow(out->bodies[of.body].side / 2);
    }
    if (!x.triangles) continue;
    x.own = into(body, at);
    if (w.copied) {
      const scene::Copied& c = *w.copied;
      const rows::Layout l = rows::layout_of(*c.places);
      if (!l.rows) continue;
      const auto step = [&](std::size_t many) { return std::min<U>(many > 1 ? rays::moment_step(0, steps, 1) : 0, U(many) - 1); };
      x.places = work_of(c.places), x.matrices = l.matrices_of(step(l.steps)), x.which = l.which_of(step(l.steps));
      x.rows = l.rows, x.child = c.child;
      x.below = rows_of(c.below.at(step(c.below.size())));
      if (c.own[3] != eval::kNone) x.looks = work_of(c.looks), x.own_light = rows::layout_of(*c.looks).kept.at(c.own[3]);
      if (c.own[4] != eval::kNone) x.fades = work_of(c.looks), x.own_fade = rows::layout_of(*c.looks).kept.at(c.own[4]);
    }
    for (std::size_t k = 0; k < w.maps.size(); ++k)
      if (w.maps[k].kind == schema::SurfaceMapKind::Emission) x.image = std::int32_t(k);
    x.light = {w.material.emission[0], w.material.emission[1], w.material.emission[2]};
    x.code = of_shader(w);
    if (x.code >= 0) x.light = {1, 1, 1}, x.image = -1, x.looks = -1;  // times what the shader says
    else if (x.image >= 0) x.flags |= kTurns, ++out->images;
    else ir::turn_to_light(x.light);
    if (w.double_sided) x.flags |= kBothSides;
    const bool imaged = !out->takes.words.empty() && out->takes.words[of.draw] >> 31;  // its image says how opaque it is, too
    x.part = w.material.throws * (w.translucent && !imaged ? w.material.base_color[3] : 1.f);
    marks[of.draw] = std::uint8_t(out->bodies[of.body].mask);
    all += std::uint64_t(x.triangles) * x.rows;
    out->shines.push_back(x);
  }
  if (out->shines.empty()) return nullptr;
  const U every = U((all + kMostTriangles - 1) / kMostTriangles);
  std::uint64_t first = 0;
  std::ranges::stable_sort(out->shines, {}, [](const Shine& x) { return U(x.code); });
  for (Shine& x : out->shines) {
    if (every > 1 && x.triangles >= 64 * every) x.every = every, x.part *= float(every);
    x.first = U(first);
    const std::uint64_t some = std::uint64_t((x.triangles + x.every - 1) / x.every) * x.rows;
    if (x.code >= 0) {
      Code& of = out->codes[std::size_t(x.code)];
      if (of.to == 0) of.from = x.first;
      of.to = U(first + some);
    }
    first += some, least += some * (x.flags & kBothSides ? 2 : 1);
  }
  if (least + 256 > 1u << 24) throw std::length_error("glow: " + std::to_string(least) + " triangles that give off light in one frame, over the 16,776,960 that are summed up");
  out->triangles = U(first);
  out->room.items = U(least + s.glow.pieces);
  out->room.cells = std::clamp(s.glow.cells, 64u, ir::kMostGlowCells), out->room.leaves = 5 * out->room.cells;
  out->room.bits = bits;
  out->key_bits = 3 * bits + U(std::bit_width(out->bodies.size()));  // one body more than there is: what is left out comes last

  e.hash(out->takes.hash);
  std::vector<std::uint8_t> only(s.draw_count);
  for (const Shine& x : out->shines) {  // what lets most light by hides nothing of itself
    const Draw3& w = s.draw(x.draw);
    only[x.draw] = rays::Casters::blocks(w) && !(w.translucent && w.material.base_color[3] < .5f);
  }
  for (const U i : against(std::move(boxes), s, marks, meshes)) only[i] = marks[i] = 1;
  rays::Casters::Choice choice;
  choice.between = true, choice.only = only, choice.marks = marks, choice.origin = out->anchor, choice.bytes = bytes;
  out->casters = rays::Casters::of(d, steps, 1, choice);
  s.each_draw([&](U i, const Draw3& w) { only[i] = rays::Casters::blocks(w), marks[i] = std::max<std::uint8_t>(marks[i], 1); });
  choice.origin.reset(), choice.kind = rays::Casters::Kind::Opaque;
  out->seen = rays::Casters::of(d, steps, 1, choice);

  e.u32(out->triangles).u32(out->key_bits).u32(out->room.items).u32(out->room.cells).u32(out->room.leaves).u32(out->room.bits);
  for (const Shine& x : out->shines) {
    e.u32(x.body).u32(x.triangles).u32(x.rows).u32(x.first).u32(x.every).f32s(x.own).f32s(x.below).f32s(x.light).f32(x.part).u32(x.flags);
    e.u32(U(x.code));
    if (x.code >= 0) {
      const Draw3& w = s.draw(x.draw);
      e.hash(w.shader->hash).raw(w.material.base_color.data(), sizeof w.material.base_color).f32(w.material.metalness).f32(w.material.roughness);
    }
    e.u32(U(x.surface)).u64(x.vertices).u64(x.indices).u32(U(x.places)).u32(U(x.looks)).u64(x.matrices).u64(x.which).u64(x.own_light).u32(x.child).u32(U(x.fades)).u64(x.own_fade);
    e.present(x.image >= 0);
    if (x.image < 0) continue;
    const scene::SurfaceMap& m = s.draw(x.draw).maps[std::size_t(x.image)];
    e.hash(m.image).raw(m.to_image.data(), sizeof m.to_image).u32(U(m.wrap_u)).u32(U(m.wrap_v)).u32(m.pixelated).u32(m.uv_set).f32(m.strength);
  }
  if (!out->codes.empty()) {
    const auto& views = d->view->steps;
    const view3d::SurfaceCamera c = view3d::surface_camera(views[views.size() / 2], 1000, 1000, 0);
    const auto cross = [](const float* a, const float* b, int k) { return double(a[(k + 1) % 3]) * b[(k + 2) % 3] - double(a[(k + 2) % 3]) * b[(k + 1) % 3]; };
    double long_ = 0, along = 0;
    for (int k = 0; k < 3; ++k) long_ += cross(c.down, c.across, k) * cross(c.down, c.across, k), along += cross(c.down, c.across, k) * c.ahead[k];
    for (int k = 0; k < 3; ++k) out->eye.at[k] = float(c.origin[k] + s.origin[k]), out->eye.ahead[k] = float(cross(c.down, c.across, k) / std::copysign(std::sqrt(long_), along));
    out->eye.tall = 1000 * std::hypot(c.across[0], c.across[1], c.across[2]), out->eye.perspective = c.perspective != 0;
    e.raw(&out->eye, sizeof out->eye).raw(out->anchor.data(), sizeof out->anchor);
  }
  out->hash = e.done();
  out->description = std::move(d);
  return out;
}

NodeRef add(GraphBuilder& b, const Shining& g) {
  const bool worn = !g.codes.empty();
  std::vector<Input> surfaces, rows, scene;
  if (!g.surfaces.empty()) {
    const std::vector<Input> all = formula_surfaces(b, *g.description->scene3);
    for (const U k : g.surfaces) surfaces.push_back(all.at(k));
  }
  for (const auto& w : g.works) rows.push_back(Input::of(b.add(rows::kKind, {Value::of(w->hash)})));
  if (g.casters) scene.push_back(Input::of(rays::add_scene(b, *g.casters)));
  std::vector<Value> of{Value::of(g.hash), Value::u32(g.key_bits)};
  if (worn) of.push_back(Value::u32(U(g.codes.size())));
  return b.add(worn ? kWornKind : kKind, std::move(of), {std::move(surfaces), std::move(rows), std::move(scene)});
}

}  // namespace palladion::render::glow
