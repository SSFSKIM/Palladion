#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/groups.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/shapes/field.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::rays {

using namespace graph;

namespace {

using Vec = std::array<float, 3>;
Vec cross(const Vec& a, const Vec& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// Whether the matrix is finite and has a volume no thinner than instance_transform would leave it, told without a
// division: nearly every caster's is, in frames of a hundred thousand of them. False decides nothing.
bool plainly_solid(const scene::Mat4& m) {
  const Vec a{m[0], m[1], m[2]}, b{m[4], m[5], m[6]}, c{m[8], m[9], m[10]};
  const float volume = dot(cross(a, b), c), longest = std::max({dot(a, a), dot(b, b), dot(c, c)});
  const float moved = (m[12] + m[13] + m[14]) * 0.f;  // not a number where one is without end
  return volume * volume > 1e-12f * longest * longest * longest && moved == 0;
}

void rows_of(const scene::Mat4& m, float (&out)[12]) {
  for (int r = 0; r < 3; ++r)
    for (int k = 0; k < 4; ++k) out[4 * r + k] = m[4 * k + r];
}

// The matrix as an instance takes it, which has to have an inverse. One that flattens a thing still casts: it keeps a
// millionth of a thickness. One that leaves a line or a point does not: false.
bool instance_transform(const scene::Mat4& m, float (&out)[12]) {
  if (plainly_solid(m)) return rows_of(m, out), true;
  std::array<Vec, 3> c;
  float most = 0, sum = 0;
  for (int k = 0; k < 4; ++k)
    for (int r = 0; r < 3; ++r) {
      const float x = m[4 * k + r];
      sum += x * 0.f;  // not a number, of one that is none or without end
      if (k < 3) c[k][r] = x, most = std::max(most, std::abs(x));
    }
  if (sum != 0 || !(most > 0)) return false;
  std::array<Vec, 3> u = c;  // of a largest component of about 1, so that no product below leaves a float's range
  const float less = 1 / most;
  if (!std::isfinite(less)) return false;  // smaller than anything a frame shows
  for (Vec& v : u)
    for (float& x : v) x *= less;
  constexpr float kThin = 1e-6f;
  if (const float volume = dot(cross(u[0], u[1]), u[2]); std::abs(volume) < kThin) {
    int flat = 0;  // the column that the other two are widest apart without
    float widest = -1;
    Vec normal{};
    for (int k = 0; k < 3; ++k) {
      const Vec n = cross(u[(k + 1) % 3], u[(k + 2) % 3]);
      if (const float w = dot(n, n); w > widest) widest = w, normal = n, flat = k;
    }
    if (!(widest > kThin * kThin * kThin * kThin)) return false;
    const float step = std::copysign(most * kThin / std::sqrt(widest), volume);  // away from none at all
    for (int r = 0; r < 3; ++r) c[flat][r] += normal[r] * step;
  }
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 3; ++k) out[4 * r + k] = c[k][r];
    out[4 * r + 3] = m[12 + r];
  }
  return true;
}

// Whether a ray that meets it ends there, so that the device alone can cross it.
bool solid(const scene::Draw3& d) { return !d.translucent && !scene::has_holes(d); }

struct HashOfHash {
  std::size_t operator()(const ir::Hash& h) const {
    std::size_t out;
    std::memcpy(&out, h.bytes.data(), sizeof out);
    return out;
  }
};

// Where a formula surface's streams are, or a posed mesh's points: in which of the nodes that make the frame's, and where in its product.
struct Streams {
  std::uint32_t node = 0;
  std::uint64_t offset = 0;
  bool alone = true;  // in that node
};

// How often in the shutter a draw changes its shape, and whether it has a triangle: of one that is no plain mesh.
std::uint32_t shape_steps(const scene::Draw3& d) {
  return d.kind == scene::Draw3::Kind::Shape ? shapes::steps_of(*d.shape) : d.kind == scene::Draw3::Kind::Kernel ? leaf_steps(d.kernel) : 1;
}
bool has_triangles(const scene::Draw3& d) {
  return d.kind == scene::Draw3::Kind::Shape ? shapes::posed(d) : d.kernel.u_samples >= 2 && d.kernel.v_samples >= 2;
}

// Of each opaque mesh that blocks, the next that has the same transform through the shutter, or none; and whether one
// before it has. And of each formula surface the next of the same node that can be in one structure with it.
struct Alike {
  static constexpr std::uint32_t kNone = ~0u;
  std::vector<std::uint32_t> next;
  std::vector<std::uint8_t> follows;
};
template <class F>
Alike alike(std::span<const scene::Draw3* const> draws, const std::unordered_map<std::uint32_t, Streams>& streams,
            const std::function<std::size_t(const ir::Hash&)>& bytes, F&& takes) {
  // Whether a group ends with this mesh: a chance as large as its part of a whole group, thrown by its own hash.
  const auto ends = [&](const ir::Hash& mesh, std::size_t size) {
    std::uint32_t thrown;
    std::memcpy(&thrown, mesh.bytes.data() + 8, 4);
    return double(thrown) < 4294967296.0 * double(size) / double(kTogether);
  };
  struct Seen {
    std::uint64_t hash = 0, sort = 0;
    std::uint32_t last = Alike::kNone;
    bool full = false;  // what comes next begins another group
  };
  Alike out{std::vector(draws.size(), Alike::kNone), std::vector<std::uint8_t>(draws.size())};
  std::vector<Seen> table(std::bit_ceil(2 * draws.size() + 2));
  for (std::uint32_t i = 0; i < draws.size(); ++i) {
    const scene::Draw3& draw = *draws[i];
    const bool mesh = draw.kind == scene::Draw3::Kind::Mesh;
    if ((mesh && !solid(draw)) || draw.copied || draw.model.empty() || !takes(i)) continue;
    const std::size_t size = mesh && bytes ? bytes(draw.mesh) : 0;
    if (size > kTogether / 4) continue;
    std::uint64_t sort = 0;  // of a surface: which can lie together
    if (!mesh) {
      if (!has_triangles(draw)) continue;
      const Streams& at = streams.at(i);
      if (at.alone) continue;
      sort = (std::uint64_t(at.node) + 1) << 32 | std::uint64_t(std::max(1u, shape_steps(draw))) << 1 | (solid(draw) ? 0u : 1u);
    }
    std::uint64_t words[sizeof(scene::Pose) / 8], hash = draw.model.size() ^ sort << 8;
    std::memcpy(words, draw.model.data(), sizeof words);
    for (const std::uint64_t w : words) hash = std::rotl((hash ^ w) * 0x9E3779B97F4A7C15ull, 29);
    for (std::size_t at = hash >> 7;; ++at) {
      Seen& s = table[at & (table.size() - 1)];
      if (s.last != Alike::kNone) {
        if (s.hash != hash) continue;
        if (s.sort != sort) continue;
        const auto& other = draws[s.last]->model;
        if (other.size() != draw.model.size() || std::memcmp(other.data(), draw.model.data(), other.size() * sizeof(scene::Pose)) != 0) continue;
        if (!s.full && (solid(draw) || s.last + 1 == i)) out.next[s.last] = i, out.follows[i] = 1;
      }
      s = {hash, sort, i, mesh && ends(draw.mesh, size)};
      break;
    }
  }
  return out;
}

// One that a flat grid's structure is worth keeping for.
bool large(std::span<const Sheet> s) { return s.size() == 1 && (s[0].patches ? 256ull * s[0].patches : std::uint64_t(s[0].u - 1) * (s[0].v - 1)) >= kSheetFrom; }
// Or so large that it is a node by itself, its shape at rest too.
bool large(std::span<const Posed> p) { return p.size() == 1 && p[0].corners / 3 >= shapes::kRestFrom; }
bool large(const Casters::Part& p) { return large(p.sheets) || large(p.posed); }

ParamDecl param(const char* name, ParamType type, bool shape = false) {
  ParamDecl p;
  p.name = name;
  p.type = type;
  p.shape = shape;
  return p;
}

}  // namespace

std::vector<std::uint32_t> moment_steps(std::uint32_t steps, std::uint32_t moments) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t m = 0; m < kMoments; ++m)
    if (const std::uint32_t s = moment_step(m, steps, moments); out.empty() || out.back() != s) out.push_back(s);
  return out;
}

Places::Places(const scene::Draw3& d, bool middle, std::uint32_t moments) : draw_(d), moments_(moments) {
  if (d.model.size() == (middle ? 3 : 2) && shape_steps(d) < 2) way_.emplace(d.model.front(), d.model.back());
}
std::uint32_t Places::number(std::uint32_t moment) const {
  if (way_) return moment * moments_ / kMoments;
  return draw_.model.size() == 1 ? 0 : moment_step(moment, std::uint32_t(draw_.model.size()), moments_);
}
scene::Pose Places::at(std::uint32_t moment) const {
  const std::uint32_t n = number(moment);
  return way_ ? way_->pose((2 * n + 1) * 8 / moments_) : draw_.model.at(n);
}

bool Casters::blocks(const scene::Draw3& d) {
  if (d.translucent && d.material.base_color[3] < kFaint && std::ranges::none_of(d.marks, [&](const scene::DrawMark& m) { return scene::stops_light(d, m); })) return false;
  return d.domain == schema::RadiometricDomain::SceneReferred && d.casts_shadows;
}

std::shared_ptr<const Casters> Casters::of(std::shared_ptr<const scene::FrameDescription> d, std::uint32_t steps,
                                           std::uint32_t moments, const Choice& choice) {
  if (!d || !d->scene3) throw std::invalid_argument("rays: a frame without a 3D section");
  if (!steps || (moments != 1 && moments != 2 && moments != 4 && moments != kMoments))
    throw std::invalid_argument("rays: a shutter of no steps, or moments that are not 1, 2, 4 or 8");
  std::vector<const scene::Draw3*> draws;
  draws.reserve(d->scene3->draw_count);
  d->scene3->each_draw([&](std::uint32_t, const scene::Draw3& draw) { draws.push_back(&draw); });
  const scene::Vec3d& origin = d->scene3->origin;
  if (!choice.only.empty() && choice.only.size() != draws.size()) throw std::invalid_argument("rays: a choice of other draws than the frame's");
  if (draws.size() > (1u << 24)) throw std::length_error("rays: more draws than an instance's 24 bits name");
  auto out = std::make_shared<Casters>();
  out->moments = moments;
  std::array<std::unordered_map<ir::Hash, std::uint32_t, HashOfHash>, 2> meshes;  // of what is opaque or not: a mesh's structure
  const auto asked = [&](const scene::Draw3& w) { return choice.seen || blocks(w); };
  const auto takes = [&](std::uint32_t i) {
    return asked(*draws[i]) && (choice.only.empty() || choice.only[i]) &&
           (choice.kind == Kind::Both || solid(*draws[i]) == (choice.kind == Kind::Opaque));
  };
  std::unordered_map<std::uint32_t, Streams> streams;
  if (std::ranges::any_of(draws, [](const scene::Draw3* draw) { return exprnodes::evaluated(*draw); })) {
    std::uint32_t node = 0;
    for (const exprnodes::Group& g : exprnodes::groups_of(*d->scene3)) {
      for (const exprnodes::Member& m : g.members) streams.emplace(m.draw, Streams{node, m.offset, g.members.size() == 1});
      ++node;
    }
  }
  if (std::ranges::any_of(draws, [](const scene::Draw3* draw) { return shapes::posed(*draw); })) {
    std::uint32_t node = 0;
    for (const auto& [draw, at] : streams) node = std::max(node, at.node + 1);  // after the formulas'
    for (const shapes::Group& g : shapes::groups_of(*d->scene3)) {
      for (const shapes::Member& m : g.members) streams.emplace(m.draw, Streams{node, m.offset, g.members.size() == 1});
      ++node;
    }
  }
  shapes::RestNames at_rest;
  // What a lamp stands in is a structure by itself, so that a ray of that lamp's can tell that it met it.
  std::vector<std::uint8_t> apart(draws.size());
  for (const scene::Lamp& l : d->scene3->lamps)
    for (const std::uint32_t i : l.stands_in) apart.at(i) = 1;
  const Alike same = alike(draws, streams, choice.bytes, [&](std::uint32_t i) { return takes(i) && !apart[i]; });
  const std::vector<shapes::FormWords> table = shapes::copy_words(*d);
  const bool coarser = scene::has_coarser(*d);
  std::unordered_map<ir::Hash, std::uint32_t, HashOfHash> rungs;  // of a mesh, the structure of its first coarser list
  const auto fields = shapes::fields(*d->scene3);
  std::size_t moving = 0;
  for (const scene::Draw3* draw : draws) moving += asked(*draw) && draw->model.size() > 1;
  out->placed.reserve(draws.size() + moving * (moment_steps(steps, moments).size() - 1));
  for (std::uint32_t i = 0; i < draws.size(); ++i) {
    const scene::Draw3& draw = *draws[i];
    // A description of many draws lies all over memory.
    if (i + 8 < draws.size()) {
      if (const scene::Draw3& soon = *draws[i + 4]; !soon.model.empty())
        for (std::size_t k = 0; k < soon.model.size(); ++k) __builtin_prefetch(&soon.model[k]);
      for (std::size_t at = 0; at < sizeof draw; at += 64) __builtin_prefetch(reinterpret_cast<const char*>(draws[i + 8]) + at);
    }
    if (!takes(i) || draw.model.empty() || same.follows[i]) continue;
    const bool mesh = draw.kind == scene::Draw3::Kind::Mesh, opaque = solid(draw);
    if (!mesh && !has_triangles(draw)) continue;
    const bool field = fields[i];
    const std::uint32_t of_leaves = std::max(field ? draw.copied->places->steps : 1u, shape_steps(draw));
    std::vector<std::uint32_t> at;  // a surface's steps, in the order of its structures
    std::uint32_t first = ~0u;      // its first structure, named once an instance is
    const auto name = [&] {
      if (first != ~0u) return;
      Part part{.draw = i, .meshes = draw.mesh, .mesh = mesh, .opaque = opaque};
      if (draw.kind == scene::Draw3::Kind::Shape) {
        scene::Encoder e("palladion.rays.posed.v1");
        part.evaluated = streams.at(i).node;
        for (std::uint32_t k = i; k != Alike::kNone; k = same.next[k]) {
          const Posed& p = part.posed.emplace_back(shapes::layout_of(*draws[k]), streams.at(k).offset, draws[k]->shape->mesh, 3 * draws[k]->shape->triangles, scene::forms_of(*draws[k]->shape));
          if (k != i) part.more.push_back(k);
          if (p.forms > 1) e.u32(p.forms);
          e.hash(p.faces).u32(p.layout.steps).u32(p.layout.vertices).u32(p.layout.valued | p.layout.rested << 1).u64(p.offset).u32(p.corners);
          if (shapes::rests(*draws[k]->shape)) part.rests.push_back(at_rest.of(*draws[k]->shape));
        }
        if (part.rests.size() < part.posed.size()) part.rests.clear();
        for (const ir::Hash& r : part.rests) e.hash(r);
        part.meshes = e.done();
      } else if (!mesh) {
        scene::Encoder e("palladion.rays.sheets.v1");
        part.evaluated = streams.at(i).node;
        for (std::uint32_t k = i; k != Alike::kNone; k = same.next[k]) {
          const scene::Kernel& of = draws[k]->kernel;
          const Sheet& s = part.sheets.emplace_back(of.u_samples, of.v_samples, of.patches ? of.patches->count : 0, of.patches ? of.patches->edges : 0, streams.at(k).offset, of.folds);
          if (k != i) part.more.push_back(k);
          e.u32(s.u).u32(s.v).u64(s.offset);
          if (s.patches) e.u32(s.patches).u32(s.edges);
          if (s.folds) e.u32(~0u).u32(s.folds);
        }
        part.meshes = e.done();
      } else if (same.next[i] != Alike::kNone) {
        scene::Encoder e("palladion.rays.meshes.v1");
        e.hash(draw.mesh);
        for (std::uint32_t k = same.next[i]; k != Alike::kNone; k = same.next[k]) part.more.push_back(k), e.hash(draws[k]->mesh);
        part.meshes = e.done();
      }
      if (field) {
        const auto& c = *draw.copied;
        auto f = std::make_shared<Field>();
        f->mesh = mesh ? draw.mesh : draw.shape->mesh;
        f->rigid = mesh, f->rows = c.places, f->row_steps = c.places->steps;
        f->count = f->table_rows = rows::layout_of(*c.places).rows, f->child = c.child;
        if (const auto* selected = shapes::selection(c)) f->count = std::uint32_t(selected->rows.size()), f->selected = selected->hash;
        f->vertices = mesh ? c.vertices : draw.shape->vertices, f->triangles = mesh ? c.triangles : draw.shape->triangles;
        rows_of(c.below.front(), f->below);
        if (!mesh) f->posed = part.posed.front();
        if (const auto* forms = shapes::words_of(table, i)) f->forms = std::uint32_t(forms->first);
        f->layout = scene::Encoder("palladion.rays.field.layout.v1").hash(f->mesh).u32(mesh).u32(f->row_steps).u32(f->count).u32(f->child)
                        .u32(f->vertices).u32(f->triangles).raw(f->below, sizeof f->below).u32(f->table_rows).hash(f->selected).done();
        f->hash = scene::Encoder("palladion.rays.field.v1").hash(f->layout).hash(part.meshes).u32(f->forms).done();
        part.field = std::move(f);
        first = std::uint32_t(out->structures.size());
      } else if (mesh) {
        const auto [it, fresh] = meshes[opaque].emplace(part.meshes, std::uint32_t(out->structures.size()));
        first = it->second;
        if (!fresh) return;
      } else {
        first = std::uint32_t(out->structures.size());
      }
      const std::uint64_t count = field ? at.size() : mesh ? 1 : at.size() * std::uint64_t(part.posed.empty() ? 1 : part.posed[0].forms);
      if (out->structures.size() + count > (1u << 24)) throw std::length_error("rays: more structures than an instance's 24 bits name");
      for (std::uint32_t k = 0; k < count; ++k) out->structures.push_back({std::uint32_t(out->parts.size()), k});
      part.structures = std::uint32_t(count);
      out->parts.push_back(std::move(part));
    };
    if (!mesh || field) at = moment_steps(of_leaves, moments);
    if (draw.copied && !field) {
      const scene::Copied& c = *draw.copied;
      const rows::Layout l = rows::layout_of(*c.places);
      if (!l.rows) continue;
      if (draw.kind == scene::Draw3::Kind::Kernel) throw std::invalid_argument("rays: a surface given as a formula is not met as copies yet (entity " + std::to_string(draw.entity) + ")");
      name();
      const shapes::FormWords* const forms = shapes::words_of(table, i);
      out->formed = out->formed || forms;
      std::uint32_t first_rung = 0;
      if (coarser && scene::coarsens(draw)) {
        const auto [it, fresh] = rungs.emplace(draw.mesh, std::uint32_t(out->structures.size()));
        first_rung = it->second;
        for (std::uint32_t k = 1; fresh && k <= shapes::kRungs; ++k) {
          scene::Encoder e("palladion.rays.rung.v1");
          e.hash(draw.mesh).u32(k);
          out->structures.push_back({std::uint32_t(out->parts.size()), 0});
          out->parts.push_back({.draw = i, .meshes = e.done(), .mesh = true, .opaque = true, .rung = std::uint8_t(k)});
        }
      }
      const std::uint32_t work = std::uint32_t(std::ranges::find(out->works, c.places->hash, [](const auto& w) { return w->hash; }) - out->works.begin());
      if (work == out->works.size()) out->works.push_back(c.places);
      const auto step = [&](std::uint32_t m, std::size_t of) { return std::min<std::uint32_t>(of > 1 ? moment_step(m, steps, moments) : 0, std::uint32_t(of) - 1); };
      // Of a frame of two moments, where a copy is follows from where it is at both: with all that it stands in, as that of a thing alone.
      // What changes its shape stands at the nearer one, in the shape that it has there (Places), where the light on it is asked for.
      const bool between = choice.between && of_leaves < 2 && std::max({std::size_t(l.steps), draw.model.size(), c.below.size()}) == 2;
      const auto part = [&](std::uint32_t m) { return m * moments / kMoments; };
      const auto shows = [&](std::uint32_t m) {
        return between ? std::array{part(m), 0u, 0u, 0u} : std::array{step(m, l.steps), step(m, draw.model.size()), step(m, c.below.size()), moment_step(m, of_leaves, moments)};
      };
      for (std::uint32_t m = 0; m < kMoments;) {
        const auto now = shows(m);
        std::uint32_t mask = 0;
        for (; m < kMoments && shows(m) == now; ++m) mask |= 1u << m;
        CopiesOf p{};
        if (l.matrices_of(l.steps - 1) + l.rows * rows::kMatrixWords > ~0u || l.which_of(l.steps - 1) + l.rows > ~0u) throw std::length_error("rays: a table of too many rows");
        const auto put = [&](const std::array<std::uint32_t, 3>& at, float (&space)[12], std::uint32_t& matrices, std::uint32_t& which, float (&below)[12]) {
          rows_of(seen_from(draw.model.at(at[1]), origin), space), rows_of(c.below.at(at[2]), below);
          matrices = std::uint32_t(l.matrices_of(at[0])), which = std::uint32_t(l.which_of(at[0]));
        };
        p.alone = !between;
        if (between) {
          const auto all = [&](std::uint32_t step) {
            return std::array{std::min<std::uint32_t>(step, l.steps - 1), std::min<std::uint32_t>(step, std::uint32_t(draw.model.size()) - 1), std::min<std::uint32_t>(step, std::uint32_t(c.below.size()) - 1)};
          };
          const double at = (2 * now[0] + 1) * 8. / moments;  // sixteenths of the shutter, of which the two steps are the 4th and the 12th
          const std::uint32_t nearer = at >= 8;
          put(all(nearer), p.space, p.matrices, p.which, p.below), put(all(1 - nearer), p.other_space, p.other, p.other_which, p.other_below);
          p.gone = float((at - 4) / 8);
        } else {
          put({now[0], now[1], now[2]}, p.space, p.matrices, p.which, p.below);
        }
        p.rows = l.rows, p.child = c.child, p.work = work;
        p.index = i | mask << 24, p.forms = forms ? std::uint32_t(forms->first) : 0, p.apart = forms && forms->forms ? std::uint32_t(at.size()) : 0, p.coarser = first_rung;
        p.what = (first + (mesh ? 0 : std::uint32_t(std::ranges::find(at, now[3]) - at.begin()))) | gpu::instanceFlags(gpu::Instance::Opacity::AsBuilt) << 24;
        out->copies.push_back(p);
      }
      continue;
    }
    std::optional<Places> places;
    if (choice.between && !field) places.emplace(draw, d->scene3->middle, moments);
    const std::size_t from = out->placed.size();
    for (std::uint32_t m = 0; m < kMoments;) {
      const auto shows = [&](std::uint32_t at_moment) {
        const std::uint32_t place = places ? places->number(at_moment) : draw.model.size() == 1 ? 0 : moment_step(at_moment, steps, moments);
        return std::pair{place, moment_step(at_moment, of_leaves, moments)};
      };
      const auto now = shows(m);
      const std::uint32_t moment = m;
      std::uint32_t mask = 0;
      for (; m < kMoments && shows(m) == now; ++m) mask |= 1u << m;
      Placed p;
      if (!instance_transform(seen_from(places ? places->at(moment) : draw.model.at(now.first), origin), p.transform)) continue;
      name();
      std::uint32_t ordinal = 0;
      if (of_leaves > 1) ordinal = std::uint32_t(std::ranges::find(at, now.second) - at.begin());
      p.index = i | mask << 24;
      p.what = (first + ordinal) | gpu::instanceFlags(gpu::Instance::Opacity::AsBuilt) << 24;
      // At rest from one step to the next, it is one instance.
      if (Placed* last = out->placed.size() > from ? &out->placed.back() : nullptr;
          last && last->what == p.what && std::memcmp(last->transform, p.transform, sizeof p.transform) == 0)
        last->index |= p.index;
      else out->placed.push_back(p);
    }
  }
  if (out->placed.empty() && out->copies.empty()) return nullptr;
  std::uint64_t instances = out->placed.size();
  // A row shows one child, so what one child's copies leave out another's fill: the k-th meshes of all children that stand by
  // the same rows for the same moments share a place for each row, and are written together (csCopies).
  {
    std::map<std::array<std::uint32_t, 4>, std::uint32_t> had;  // of a child, how many of its meshes came before
    std::map<std::array<std::uint32_t, 4>, std::vector<std::uint32_t>> sets;
    for (std::uint32_t k = 0; k < out->copies.size(); ++k) {
      const CopiesOf& c = out->copies[k];
      const std::uint32_t rank = had[{c.work, c.which, c.index >> 24, c.child}]++;
      sets[{c.work, c.which, c.index >> 24, rank}].push_back(k);
    }
    std::vector<CopiesOf> sorted;
    sorted.reserve(out->copies.size());
    for (const auto& [of, members] : sets) {
      for (const std::uint32_t k : members) sorted.push_back(out->copies[k]), sorted.back().first = std::uint32_t(instances);
      instances += sorted.back().rows;
    }
    out->copies = std::move(sorted);
  }
  if (instances > (1u << 24)) throw std::length_error("rays: " + std::to_string(instances) + " things and copies of things in one frame, over the 16,777,216 that rays can meet");
  out->instances = std::uint32_t(instances);
  if (out->structures.size() > (1u << 24)) throw std::length_error("rays: more structures than an instance's 24 bits name");
  // Small ones, by who evaluates them, their steps, whether they are opaque and whether they rest.
  std::map<std::array<std::uint32_t, 4>, std::uint32_t> together;
  for (std::uint32_t i = 0; i < out->parts.size(); ++i) {
    Part& p = out->parts[i];
    std::uint32_t node = std::uint32_t(out->nodes.size());
    if (!p.mesh && !p.field && !large(p)) node = together.emplace(std::array{p.evaluated, std::max(1u, shape_steps(*draws[p.draw])), std::uint32_t(p.opaque), std::uint32_t(!p.rests.empty())}, node).first->second;
    if (node == out->nodes.size()) out->nodes.emplace_back();
    Node& n = out->nodes[node];
    p.node = node, p.before = n.structures;
    n.parts.push_back(i), n.structures += p.structures;
  }
  for (Node& n : out->nodes) {
    n.hash = out->parts[n.parts[0]].meshes;
    if (const auto& f = out->parts[n.parts[0]].field) {
      n.hash = f->hash;
      continue;
    }
    if (!out->parts[n.parts[0]].rests.empty()) {
      std::map<std::vector<ir::Hash>, std::uint32_t> sets;
      std::map<ir::Hash, std::uint32_t> points;
      scene::Encoder e("palladion.rays.rest.v1");
      for (const std::uint32_t k : n.parts) {
        const Part& p = out->parts[k];
        const auto [set, fresh] = sets.try_emplace(p.rests, std::uint32_t(n.rest.sets.size()));
        n.rest.of.push_back(set->second);
        if (!fresh) continue;
        std::vector<Posed>& of = n.rest.sets.emplace_back(p.posed);
        e.u32(std::uint32_t(of.size()));
        for (std::size_t i = 0; i < of.size(); ++i) {
          const auto [at, first] = points.try_emplace(p.rests[i], std::uint32_t(n.rest.points.size()));
          if (first) n.rest.points.push_back(p.rests[i]);
          of[i].layout = {1, of[i].layout.vertices, false}, of[i].offset = at->second;
          e.hash(p.rests[i]).hash(of[i].faces).u32(of[i].layout.vertices).u32(of[i].corners);
        }
      }
      n.rest.hash = e.done();
    }
    if (n.parts.size() == 1) continue;
    scene::Encoder e("palladion.rays.sets.v1");
    for (const std::uint32_t p : n.parts) e.hash(out->parts[p].meshes);
    n.hash = e.done();
  }
  // Which structure of which part each place in `structures` is, and then every instance.
  scene::Encoder e("palladion.rays.placed.v1");
  e.u64(out->structures.size());
  for (const Casters::Structure& s : out->structures) e.u32(s.part).u32(s.ordinal);
  e.u64(out->placed.size()).raw(out->placed.data(), out->placed.size() * sizeof(Placed));
  for (const auto& w : out->works) e.hash(w->hash);
  for (const CopiesOf& c : out->copies) e.raw(&c, sizeof c);
  out->key = e.done();
  out->next = same.next;
  out->description = std::move(d);
  return out;
}

void register_kinds(Registry& r) {
  const auto add = [&](NodeKind k) {
    k.stage = Stage::Data;
    k.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
    k.reuse = Reuse::Shared;
    std::string error;
    if (!r.add_kind(std::move(k), &error)) throw std::logic_error("rays: " + error);
  };
  PortDecl data;
  data.domain = Domain::Data;
  data.structure = Structure::Records;
  NodeKind mesh;
  mesh.id = kMeshRays;
  mesh.params = {param("meshes", ParamType::Hash), param("opaque", ParamType::Bool), param("count", ParamType::U32, true)};
  add(std::move(mesh));
  NodeKind surface;
  surface.id = kSurfaceRays;
  data.name = "surface";
  surface.inputs = {data, data};
  surface.inputs[1].name = "sheet", surface.inputs[1].list = true;  // or none
  surface.params = {param("sheets", ParamType::Hash), param("leaf_steps", ParamType::U32, true), param("moments", ParamType::U32, true),
                    param("opaque", ParamType::Bool), param("count", ParamType::U32, true)};
  add(std::move(surface));
  NodeKind sheet;
  sheet.id = kSheetRays;
  // Of so many points each way; or v = 0, and u says how many patches.
  sheet.params = {param("u", ParamType::U32), param("v", ParamType::U32), param("opaque", ParamType::Bool)};
  add(std::move(sheet));
  NodeKind posed;
  posed.id = kPosedRays;
  data.name = "points", data.list = false;
  posed.inputs = {data, data};
  posed.inputs[1].name = "rest", posed.inputs[1].list = true;  // or none, where they don't rest
  posed.params = {param("parts", ParamType::Hash), param("steps", ParamType::U32, true), param("moments", ParamType::U32, true), param("opaque", ParamType::Bool)};
  add(std::move(posed));
  NodeKind rest;
  rest.id = kRestRays;
  rest.inputs = {data};
  rest.inputs[0].list = true;
  rest.params = {param("sets", ParamType::Hash), param("opaque", ParamType::Bool)};
  add(std::move(rest));
  NodeKind layout;
  layout.id = kFieldLayout;
  layout.inputs = {data};
  layout.inputs[0].name = "rows";
  layout.params = {param("layout", ParamType::Hash)};
  add(std::move(layout));
  NodeKind field;
  field.id = kFieldRays;
  field.inputs = {data, data, data, data};
  field.inputs[0].name = "layout";
  for (auto k : {1, 2, 3}) field.inputs[k].list = true;
  field.inputs[1].name = "points", field.inputs[2].name = "forms", field.inputs[3].name = "rest";
  field.params = {param("field", ParamType::Hash), param("opaque", ParamType::Bool), param("moments", ParamType::U32, true)};
  add(std::move(field));
  NodeKind scene;
  scene.id = kSceneRays;
  data.name = "parts";
  data.list = true;
  scene.inputs = {data, data, data};
  scene.inputs[1].name = "rows", scene.inputs[2].name = "forms";  // the last: one or none
  scene.params = {param("placed", ParamType::Hash), param("instances", ParamType::U32)};
  add(std::move(scene));
}

NodeRef add_layout(GraphBuilder& b, const Field& f) {
  return b.add(kFieldLayout, {Value::of(f.layout)}, {{Input::of(rows::add(b, *f.rows))}});
}

NodeRef add_scene(GraphBuilder& b, const Casters& c) {
  std::vector<Input> evaluated;
  if (std::ranges::any_of(c.parts, [](const Casters::Part& p) { return !p.mesh; })) evaluated = formula_surfaces(b, *c.description->scene3);
  std::vector<Input> parts;
  parts.reserve(c.nodes.size());
  for (const Casters::Node& n : c.nodes) {
    const Casters::Part& p = c.parts[n.parts[0]];
    if (const auto& f = p.field) {
      const std::vector<Input> layout{Input::of(add_layout(b, *f))};
      const auto build = [&](const ir::Hash& hash, std::uint32_t moments, std::vector<Input> points, std::vector<Input> forms, std::vector<Input> rest) {
        return Input::of(b.add(kFieldRays, {Value::of(hash), Value::boolean(p.opaque), Value::u32(moments)},
                               {layout, std::move(points), std::move(forms), std::move(rest)}));
      };
      std::vector<Input> points, now, forms;
      if (!f->rigid) {
        points.push_back(Input::of(b.add(shapes::kKind, {Value::of(p.rests.front())})));
        now.push_back(evaluated.at(p.evaluated));
        if (f->posed.forms > 1) forms = copy_words(b, *c.description);
      }
      const Input rest = build(f->layout, 1, std::move(points), {}, {});
      parts.push_back(f->changes() ? build(f->hash, c.moments, std::move(now), std::move(forms), {rest}) : rest);
    } else if (!p.posed.empty()) {
      std::vector<Input> rest, points;
      for (const ir::Hash& at : n.rest.points) points.push_back(Input::of(b.add(shapes::kKind, {Value::of(at)})));
      if (!points.empty()) rest.push_back(Input::of(b.add(kRestRays, {Value::of(n.rest.hash), Value::boolean(p.opaque)}, {std::move(points)})));
      parts.push_back(Input::of(b.add(kPosedRays, {Value::of(n.hash), Value::u32(p.posed[0].layout.steps), Value::u32(c.moments), Value::boolean(p.opaque)},
                                      {{evaluated.at(p.evaluated)}, std::move(rest)})));
    } else if (p.mesh) {
      // Only one mesh that stays is made compact: it costs the first frame that has it another round.
      const bool fleeting = c.description->scene3->draw(p.draw).fleeting;
      parts.push_back(Input::of(b.add(kMeshRays, {Value::of(n.hash), Value::boolean(p.opaque), Value::u32(fleeting ? 0 : std::uint32_t(p.more.size()) + 1)})));
    } else {
      std::uint32_t count = 0;
      for (const std::uint32_t k : n.parts) count += std::uint32_t(c.parts[k].sheets.size());
      std::vector<Input> sheet;
      if (large(p.sheets)) {
        const Sheet& s = p.sheets[0];
        sheet.push_back(Input::of(b.add(kSheetRays, {Value::u32(s.patches ? s.room() : s.u), Value::u32(s.patches ? 0 : s.v), Value::boolean(p.opaque)})));
      }
      parts.push_back(Input::of(b.add(kSurfaceRays,
                                      {Value::of(n.hash), Value::u32(std::max(1u, leaf_steps(c.description->scene3->draw(p.draw).kernel))), Value::u32(c.moments), Value::boolean(p.opaque),
                                       Value::u32(count)},
                                      {{evaluated.at(p.evaluated)}, std::move(sheet)})));
    }
  }
  std::vector<Input> rows;
  for (const auto& w : c.works) rows.push_back(Input::of(rows::add(b, *w)));
  return b.add(kSceneRays, {Value::of(c.key), Value::u32(c.instances)}, {std::move(parts), std::move(rows), c.formed ? copy_words(b, *c.description) : std::vector<Input>{}});
}

Scenes Scenes::of(const std::shared_ptr<const scene::FrameDescription>& d, std::uint32_t steps, Casters::Choice choice) {
  Scenes out;
  choice.kind = Casters::Kind::Opaque, out.opaque = Casters::of(d, steps, kMoments, choice);
  choice.kind = Casters::Kind::Translucent, out.translucent = Casters::of(d, steps, kMoments, choice);
  return out;
}

std::vector<std::shared_ptr<const Casters>> Scenes::all() const {
  std::vector<std::shared_ptr<const Casters>> out;
  for (const auto& c : {opaque, translucent})
    if (c) out.push_back(c);
  return out;
}

FrameData::FrameData(std::vector<std::shared_ptr<const Casters>> s, std::shared_ptr<const loop::ResidentSet> set,
                     const std::function<Mesh(std::uint32_t)>& mesh)
    : scenes(std::move(s)), residents(std::move(set)) {
  for (const auto& c : scenes) {
    if (!c) throw std::invalid_argument("rays: a frame's data without its casters");
    for (const Casters::Node& n : c->nodes) {
      const Casters::Part& of = c->parts[n.parts[0]];
      if (of.field) fields_.emplace(of.field->layout, of.field.get()), fields_.emplace(of.field->hash, of.field.get());
      if (!of.sheets.empty())
        if (const auto [it, fresh] = sheets_.try_emplace(n.hash); fresh)
          for (const std::uint32_t p : n.parts) it->second.push_back(c->parts[p].sheets);
      if (!of.posed.empty())
        if (const auto [it, fresh] = posed_.try_emplace(n.hash); fresh)
          for (const std::uint32_t p : n.parts) it->second.push_back(c->parts[p].posed);
      if (!n.rest.sets.empty()) rests_.emplace(n.hash, &n.rest), rests_.emplace(n.rest.hash, &n.rest);
    }
    for (const Casters::Part& p : c->parts) {
      if (!p.mesh) continue;
      auto& of = meshes_[p.meshes];
      for (std::uint32_t k = std::uint32_t(of.size()); k <= p.more.size(); ++k) of.push_back(mesh(p.draw_of(k)));
      if (p.rung) {
        const shapes::Rung& r = of[0].rungs[p.rung - 1u];
        if (r.count) of[0].first = r.first, of[0].index_count = r.count;
        else of[0].index_count = 3;  // no copy is drawn so, but it has a place among the structures
      }
    }
  }
  for (std::uint32_t p = 0; !posed_.empty() && residents && p < residents->size(); ++p)
    if (residents->key(p).layout == shapes::kFacesLayout) faces_.emplace(residents->key(p).content, p);
  constexpr float kFar = 1e30f;
  for (regions::Box* box : {&translucent_, &moving_}) box->lo.fill(kFar), box->hi.fill(-kFar);
  for (const auto& c : scenes) {
    const auto opaque = [&](std::uint32_t what) { return c->parts[c->structures[what & 0xffffff].part].opaque; };
    const auto moves = [](std::uint32_t index) { return index >> 24 != 0xff; };  // it is there at some moments alone
    for (const CopiesOf& at : c->copies) {  // where they are is the GPU's to know
      if (!opaque(at.what)) translucent_.lo.fill(-kFar), translucent_.hi.fill(kFar);
      if (moves(at.index)) moving_.lo.fill(-kFar), moving_.hi.fill(kFar);
    }
    for (const Placed& at : c->placed) {
      const Casters::Part& p = c->parts[c->structures[at.what & 0xffffff].part];
      if (p.opaque && !moves(at.index)) continue;
      regions::Box local;
      if (p.mesh && !p.field) {
        const std::vector<Mesh>& of = meshes_.at(p.meshes);
        local = of[0].bounds;
        for (const Mesh& m : of)
          for (int r = 0; r < 3; ++r) local.lo[r] = std::min(local.lo[r], m.bounds.lo[r]), local.hi[r] = std::max(local.hi[r], m.bounds.hi[r]);
      } else {
        local.lo.fill(-kFar), local.hi.fill(kFar);
      }
      for (int r = 0; r < 3; ++r) {
        const float* m = at.transform + 4 * r;
        double lo = m[3], hi = m[3];
        for (int k = 0; k < 3; ++k) {
          const double a = double(m[k]) * local.lo[k], b = double(m[k]) * local.hi[k];
          lo += std::min(a, b), hi += std::max(a, b);
        }
        // What a ray's floats and the device's own are out by, and never without a thickness.
        const double more = 1e-4 * std::max({std::abs(lo), std::abs(hi), hi - lo}) + 1e-6;
        const float low = float(std::max(lo - more, -double(kFar))), high = float(std::min(hi + more, double(kFar)));
        if (!p.opaque) translucent_.lo[r] = std::min(translucent_.lo[r], low), translucent_.hi[r] = std::max(translucent_.hi[r], high);
        if (moves(at.index)) moving_.lo[r] = std::min(moving_.lo[r], low), moving_.hi[r] = std::max(moving_.hi[r], high);
      }
    }
  }
}

const Field& FrameData::field(const ir::Hash& h) const { return *fields_.at(h); }

const Casters& FrameData::casters(const ir::Hash& key) const {
  for (const auto& c : scenes)
    if (c->key == key) return *c;
  throw std::invalid_argument("rays: the frame's casters are not the node's");
}

std::span<const FrameData::Mesh> FrameData::meshes(const ir::Hash& h) const {
  const auto it = meshes_.find(h);
  if (it == meshes_.end()) throw std::invalid_argument("rays: mesh " + h.hex() + " is none of the frame's casters");
  return it->second;
}
std::span<const std::vector<Sheet>> FrameData::sheets(const ir::Hash& h) const {
  const auto it = sheets_.find(h);
  if (it == sheets_.end()) throw std::invalid_argument("rays: the frame's formula surfaces are not the node's");
  return it->second;
}

std::span<const std::vector<Posed>> FrameData::posed(const ir::Hash& h) const {
  const auto it = posed_.find(h);
  if (it == posed_.end()) throw std::invalid_argument("rays: the frame's posed meshes are not the node's");
  return it->second;
}
const Casters::Rest& FrameData::rest(const ir::Hash& h) const {
  const auto it = rests_.find(h);
  if (it == rests_.end()) throw std::invalid_argument("rays: the frame's posed meshes at rest are not the node's");
  return *it->second;
}
std::uint32_t FrameData::faces(const ir::Hash& mesh) const {
  const auto it = faces_.find(mesh);
  if (it == faces_.end()) throw std::invalid_argument("rays: the triangles of mesh " + mesh.hex() + " are none of the frame's");
  return it->second;
}

}  // namespace palladion::render::rays
