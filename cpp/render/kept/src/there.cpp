#include "palladion/render/kept/there.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <numeric>
#include <stdexcept>
#include <utility>

#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::kept {
namespace {

using U = std::uint32_t;
using D3 = std::array<double, 3>;
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
D3 of(const float (&v)[3]) { return {v[0], v[1], v[2]}; }
constexpr std::size_t even(std::size_t words) { return (words + 3) / 4 * 4; }  // what is read in fours begins at one

const scene::Pose& pose_at(const scene::Draw3& d, U step) { return d.model.at(d.model.size() == 1 ? 0 : std::min<std::size_t>(step, d.model.size() - 1)); }

// What a thing is there of what it is here. One whose points are worked out anew at each instant (a formula over time, a mesh whose
// points are data, a skin) has the same triangles with other corners: a point of it is where they have it.
enum class Is { Another, Reshaped, Same };
Is what_is(const scene::Draw3& a, U step, const scene::Draw3& b) {
  if (a.kind != b.kind || bool(a.copied) != bool(b.copied)) return Is::Another;
  const auto at_step = [&](std::size_t steps) { return std::min<std::size_t>(step, steps - 1); };
  switch (a.kind) {
    case scene::Draw3::Kind::Mesh: return a.mesh == b.mesh ? Is::Same : Is::Another;
    case scene::Draw3::Kind::Kernel: {
      const auto &x = a.kernel, &y = b.kernel;
      if (x.kernel != y.kernel || x.outputs != y.outputs || x.u_samples != y.u_samples || x.v_samples != y.v_samples || x.leaf_count != y.leaf_count || x.texture_count != y.texture_count) return Is::Another;
      const std::size_t n = x.leaf_count, m = x.texture_count, steps = x.steps();
      if (!steps || x.params.size() < n * steps || x.textures.size() < m * steps || y.params.size() < n || y.textures.size() < m) return Is::Another;
      const auto textures = std::span(x.textures).subspan(m * at_step(steps), m);
      const bool same = x.domain == y.domain && std::equal(y.params.begin(), y.params.begin() + std::ptrdiff_t(n), x.params.begin() + std::ptrdiff_t(n * at_step(steps))) &&
                        std::ranges::equal(textures, std::span(y.textures).first(m), {}, scene::texture_hash, scene::texture_hash);
      return same ? Is::Same : Is::Reshaped;
    }
    case scene::Draw3::Kind::Shape: {
      const auto &x = *a.shape, &y = *b.shape;
      if (x.mesh != y.mesh || x.skinned() != y.skinned() || x.triangles != y.triangles) return Is::Another;
      if (x.skinned()) return Is::Reshaped;
      const auto &p = x.at.at(at_step(x.at.size())), &q = y.at.at(0);
      return x.samples.at(p.from) == y.samples.at(q.from) && x.samples.at(p.to) == y.samples.at(q.to) && p.share == q.share ? Is::Same : Is::Reshaped;
    }
  }
  return Is::Another;
}
// Whether the draw's copies have other places there: other rows, or others of their parts.
bool copies_elsewhere(const scene::Draw3& w, U step, const scene::Draw3& there) {
  if (!w.copied) return false;
  const auto& below = w.copied->below;
  return w.copied->places->hash != there.copied->places->hash || w.copied->places->steps > 1 || !(below.at(below.size() == 1 ? 0 : step) == there.copied->below.at(0));
}

// From where a thing's points are in one picture's space to where they are in another's. False: it has no volume to go back from.
bool carry(const scene::Pose& a, const scene::Vec3d& oa, const scene::Pose& b, const scene::Vec3d& ob, float (&m)[3][4]) {
  const auto column = [](const scene::Pose& p, int k) { return D3{p.turn[std::size_t(4 * k)], p.turn[std::size_t(4 * k + 1)], p.turn[std::size_t(4 * k + 2)]}; };
  const D3 from[3]{column(a, 0), column(a, 1), column(a, 2)}, to[3]{column(b, 0), column(b, 1), column(b, 2)};
  const D3 x = cross(from[1], from[2]), y = cross(from[2], from[0]), z = cross(from[0], from[1]);
  const double whole = dot(from[0], x);
  if (!(std::abs(whole) > 0) || !std::isfinite(1 / whole)) return false;
  const D3 less{oa[0] - a.at[0], oa[1] - a.at[1], oa[2] - a.at[2]};
  for (std::size_t r = 0; r < 3; ++r) {
    double at = b.at[r] - ob[r];
    for (std::size_t k = 0; k < 3; ++k) {
      const double v = (to[0][r] * x[k] + to[1][r] * y[k] + to[2][r] * z[k]) / whole;
      m[r][k] = float(v), at += v * less[k];
    }
    m[r][3] = float(at);
  }
  return true;
}

KeyPlace place_of(const view3d::SurfaceCamera& camera) {
  KeyPlace out{};
  out.camera = camera;
  // A point is origin + ahead d + across x + down y, the last two times d in perspective: the inverse of the three.
  const D3 a = of(out.camera.across), b = of(out.camera.down), c = of(out.camera.ahead);
  const D3 x = cross(b, c), y = cross(c, a), z = cross(a, b);
  const double whole = dot(a, x);
  if (!(std::abs(whole) > 0)) throw std::invalid_argument("light from keys: a key's camera has no extent");
  for (std::size_t k = 0; k < 3; ++k) out.x[k] = float(x[k] / whole), out.y[k] = float(y[k] / whole), out.ahead[k] = float(z[k] / whole);
  return out;
}

}  // namespace

std::vector<U> draws_there(const scene::Scene3& from, const scene::Scene3& there) {
  std::vector<U> out(from.draw_count, kNotThere);
  const auto entities = [](const scene::Scene3& s) {
    std::vector<U> of;
    of.reserve(s.draw_count);
    s.each_draw([&](U, const scene::Draw3& d) { of.push_back(d.entity); });
    return of;
  };
  if (entities(from) == entities(there)) {  // as nearly always
    std::iota(out.begin(), out.end(), 0u);
    return out;
  }
  std::map<std::pair<U, U>, U> all;
  std::map<U, U> had;
  there.each_draw([&](U i, const scene::Draw3& d) { all.emplace(std::pair{d.entity, had[d.entity]++}, i); });
  had.clear();
  from.each_draw([&](U i, const scene::Draw3& d) {
    if (const auto it = all.find({d.entity, had[d.entity]++}); it != all.end()) out[i] = it->second;
  });
  return out;
}

// By which of Carried's ways a draw is found there: 0: it isn't, 1: by a matrix.
static U way_there(const scene::Draw3& w, U step, const scene::Draw3& there) {
  const Is is = what_is(w, step, there);
  if (is == Is::Reshaped) return w.copied ? 0 : 3;  // copies of what changes its shape: by none
  return is == Is::Another ? 0 : copies_elsewhere(w, step, there) ? 2 : 1;
}

Places places_there(const scene::FrameDescription& d, U step, std::span<const Seen> keys) {
  Places out;
  const scene::Scene3& s = *d.scene3;
  out.carried.reserve(keys.size() * s.draw_count);
  for (U k = 0; k < keys.size(); ++k) {
    const scene::Scene3& there = *keys[k].seen->scene3;
    const std::vector<U> draw = draws_there(s, there);
    s.each_draw([&](U i, const scene::Draw3& w) {
      Carried& carried = out.carried.emplace_back();
      if (draw[i] == kNotThere) return;
      const scene::Draw3& other = there.draw(draw[i]);
      const U way = way_there(w, step, other);
      if (way == 1) carried.there = carry(pose_at(w, step), s.origin, other.model.at(0), there.origin, carried.row);
      if (way < 2) return;
      carried.there = way, carried.number = U(out.elsewhere.size());
      Elsewhere& c = out.elsewhere.emplace_back();
      c.key = k, c.draw = i, c.other = draw[i];
      const auto put = [](const scene::Mat4& m, float (&to)[3][4]) {
        for (std::size_t row = 0; row < 3; ++row)
          for (std::size_t at = 0; at < 4; ++at) to[row][at] = float(m[4 * at + row]);
      };
      const scene::Mat4 space = seen_from(other.model.at(0), there.origin);
      if (way == 3) return void((put(seen_from(pose_at(w, step), s.origin), c.reshaped.here), put(space, c.reshaped.there)));
      put(space, c.copied.space), put(other.copied->below.at(0), c.copied.below);
      c.copied.child = other.copied->child, c.copied.rows = rows::layout_of(*other.copied->places).rows;
      c.rows = other.copied->places;
    });
  }
  return out;
}

struct FrameData::Found {
  std::mutex mutex;
  struct Entry {
    ir::Hash of;
    U step;
    std::shared_ptr<const Places> places;
  };
  std::vector<Entry> all;
};
std::shared_ptr<FrameData::Found> FrameData::begin() { return std::make_shared<Found>(); }
std::shared_ptr<const Places> FrameData::places(const scene::FrameDescription& d, U step) const {
  const std::lock_guard lock(found_->mutex);
  for (const auto& e : found_->all)
    if (e.of == d.digest && e.step == step) return e.places;
  return found_->all.emplace_back(d.digest, step, std::make_shared<const Places>(places_there(d, step, keys))).places;
}

std::vector<U> reshaped_in(std::span<const Elsewhere> all) {
  std::vector<U> out;
  for (const Elsewhere& c : all)
    if (!c.rows && (out.empty() || out.back() != c.key)) out.push_back(c.key);
  return out;
}
std::vector<std::shared_ptr<const eval::RowWork>> works_there(std::span<const Elsewhere> all) {
  std::vector<std::shared_ptr<const eval::RowWork>> out;
  for (const Elsewhere& c : all)
    if (c.rows && std::ranges::none_of(out, [&](const auto& w) { return w->hash == c.rows->hash; })) out.push_back(c.rows);
  return out;
}

std::vector<std::vector<U>> nodes_of(const scene::Scene3& s) {
  if (view3d::many_lamps(s)) return {};
  auto nodes = view3d::share_nodes(s);
  if (nodes.size() > view3d::kMostNodes) nodes.clear();
  return nodes;
}

std::size_t finder_bytes(const view3d::FrameData& view, std::size_t keys) {
  return sizeof(Finder) + 4 * even(view3d::chunk_draws(view).size()) + keys * view.source->scene3->draw_count * sizeof(Carried);
}

void put_finder(const view3d::FrameData& view, U step, const view3d::SurfaceCamera& camera, const FrameData& from, std::byte* to) {
  const std::span<const Seen> keys = from.keys;
  if (keys.size() > kMostKeys) throw std::invalid_argument("light from keys: more keys than one frame reads");
  const scene::Scene3& s = *view.source->scene3;
  const std::vector<U> chunks = view3d::chunk_draws(view);
  Finder f{};
  f.camera = camera, f.draws = s.draw_count, f.keys = U(keys.size());
  f.chunks = sizeof(Finder) / 4, f.carried = f.chunks + U(even(chunks.size()));
  std::memset(f.part, 0xff, sizeof f.part);
  const auto nodes = nodes_of(s);
  for (std::size_t k = 0; k < keys.size(); ++k) {
    const scene::Scene3& there = *keys[k].seen->scene3;
    f.key[k] = place_of(view3d::surface_camera(keys[k].seen->view->steps.at(0), keys[k].width, keys[k].height));
    const auto theirs = nodes_of(there);
    f.stride[k] = stride_of(U(theirs.size()));
    // A lamp is known by its node, as a thing is.
    auto* part = reinterpret_cast<std::uint8_t*>(f.part[k]);
    for (std::size_t n = 0; n < nodes.size(); ++n)
      for (std::size_t j = 0; j < nodes[n].size(); ++j)
        for (std::size_t m = 0; m < theirs.size(); ++m)
          for (std::size_t i = 0; i < theirs[m].size(); ++i)
            if (there.lamps[theirs[m][i]].entity == s.lamps[nodes[n][j]].entity && there.lamps[theirs[m][i]].kind == s.lamps[nodes[n][j]].kind)
              part[n * view3d::kNodeLamps + j] = std::uint8_t(m * view3d::kNodeLamps + i);
  }
  const std::vector<Carried>& carried = from.places(*view.source, step)->carried;
  std::memcpy(to, &f, sizeof f);
  std::memset(to + 4 * f.chunks, 0, 4 * even(chunks.size()));
  std::memcpy(to + 4 * f.chunks, chunks.data(), 4 * chunks.size());
  std::memcpy(to + 4 * f.carried, carried.data(), carried.size() * sizeof(Carried));
}

}  // namespace palladion::render::kept
