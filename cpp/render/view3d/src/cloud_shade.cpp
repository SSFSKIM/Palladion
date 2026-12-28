#include "palladion/render/view3d/cloud_shade.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <string>

#include "cloud_record.h"
#include "palladion/ir/hash.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/hashes.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace clouds;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using D3 = std::array<double, 3>;
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute;

constexpr U kWide = 4096, kFinestSide = 512, kMostLevels = 7;
constexpr Bytes kMostTexels = 4u << 20;

struct ShadeRecord {  // cloud_shade.slang's Shade
  float start[4], start_x[4], start_y[4], way[4], way_x[4], way_y[4];
  U at[2], size[2], cloud;
  float side;
  U levels, pad;
};
static_assert(sizeof(ShadeRecord) == 128);
struct ShadePush {
  Bytes clouds, shades;
  U shade, level;
  float one[2];
  Bytes form, mood, noise, linear, moved, pictures;
};
static_assert(sizeof(ShadePush) == shaders::push::cloud_shade::g::size);

double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
D3 unit(const D3& a) {
  const double n = std::sqrt(dot(a, a));
  return {a[0] / n, a[1] / n, a[2] / n};
}
/// A frame's world to a cloud's cells, by rows.
struct Own {
  std::array<D3, 3> way;
  D3 at;
  D3 turned(const D3& v) const { return {dot(way[0], v), dot(way[1], v), dot(way[2], v)}; }
  D3 across(const D3& cells) const {  // what of a way in cells a metre of the world is, along each axis
    D3 out{};
    for (std::size_t j = 0; j < 3; ++j)
      for (std::size_t k = 0; k < 3; ++k) out[j] += cells[k] * way[k][j];
    return out;
  }
};
Own own_of(const scene::FrameDescription& d, const Density& a, const CloudAtlas::Grid& g, U step) {
  const auto in = air_inverse(d, a, step);
  Own out;
  for (std::size_t k = 0; k < 3; ++k) {
    for (std::size_t j = 0; j < 3; ++j) out.way[k][j] = in[k][j] / g.cell;
    out.at[k] = (in[k][3] - g.low[k]) / g.cell;
  }
  return out;
}
// How large a lamp is that has a place: a ball's radius, and of a panel that of a disc as large.
double radius_of(const scene::Lamp& l, const scene::LampValue& v) {
  if (l.kind == schema::LightKind::Ball) return v.radius;
  const auto column = [&](std::size_t c) { return std::hypot(double(v.place[4 * c]), double(v.place[4 * c + 1]), double(v.place[4 * c + 2])); };
  return std::sqrt(double(l.width) * l.height * column(0) * column(1) / std::numbers::pi);
}
D3 place_of(const scene::Scene3& s, const scene::Lamp& l, const scene::LampValue& v) {  // in the frame's world
  D3 at = scene::lamp_place(s, l.kind == schema::LightKind::Ball ? v.at.data() : v.place.data() + 12);
  for (std::size_t k = 0; k < 3; ++k) at[k] -= s.origin[k];
  return at;
}
// The lamps of a frame whose light its clouds may keep.
std::vector<U> shading_lamps(const scene::Scene3& s, U step) {
  const Chosen lit = chosen(s, step);
  const std::vector<U> casts = casting_lamps(s);
  std::vector<U> out;
  for (const auto* of : {&lit.suns, &lit.panels})
    for (const scene::Lamp* l : *of)
      if (const U k = U(l - s.lamps.data()); std::ranges::binary_search(casts, k)) out.push_back(k);
  return out;
}
// A cloud's grid in the frame's world: around its middle, half of each of its axes.
struct Stands {
  D3 middle;
  std::array<D3, 3> half;
  double round() const {  // to its farthest corner, whose axes may lean toward each other
    double most = 0;
    for (const double x : {-1., 1.})
      for (const double y : {-1., 1.}) {
        D3 to;
        for (std::size_t j = 0; j < 3; ++j) to[j] = x * half[0][j] + y * half[1][j] + half[2][j];
        most = std::max(most, dot(to, to));
      }
    return std::sqrt(most);
  }
};
Stands stands_of(const scene::Scene3& s, const Density& a, const CloudAtlas::Grid& g, U step) {
  const scene::Pose& p = pose_at(a, step);
  Stands out;
  for (std::size_t j = 0; j < 3; ++j) {
    out.middle[j] = p.at[j] - s.origin[j];
    for (std::size_t k = 0; k < 3; ++k) {
      const double half = .5 * g.cells[k] * g.cell;
      out.half[k][j] = half * p.turn[4 * k + j], out.middle[j] += (g.low[k] + half) * p.turn[4 * k + j];
    }
  }
  return out;
}
// Places near each other in the plane have numbers near each other.
U woven(U x, U y) {
  const auto apart = [](U v) {
    v &= 0xffff, v = (v | v << 8) & 0x00ff00ff, v = (v | v << 4) & 0x0f0f0f0f, v = (v | v << 2) & 0x33333333;
    return (v | v << 1) & 0x55555555;
  };
  return apart(x) | apart(y) << 1;
}
// A cloud's box as a lamp sees it, in no more than `most` texels a side: false where the lamp stands in it, or too near.
bool look_from(const scene::Scene3& s, const CloudAtlas::Grid& g, const Own& own, U lamp, U step, U most, CloudShades::Map& m) {
  const scene::Lamp& l = s.lamps[lamp];
  const scene::LampValue& v = l.value.at(step);
  const D3 cells{double(g.cells[0]), double(g.cells[1]), double(g.cells[2])}, middle{cells[0] / 2, cells[1] / 2, cells[2] / 2};
  m.far = l.kind == schema::LightKind::Directional;
  if (m.far) {
    const D3 to = own.turned({v.direction[0], v.direction[1], v.direction[2]});
    m.axes[2] = unit({-to[0], -to[1], -to[2]});
  } else {
    m.eye = own.turned(place_of(s, l, v));
    for (std::size_t k = 0; k < 3; ++k) m.eye[k] += own.at[k];
    const D3 to{middle[0] - m.eye[0], middle[1] - m.eye[1], middle[2] - m.eye[2]};
    if (!(dot(to, to) > 0)) return false;
    m.axes[2] = unit(to);
  }
  const D3& way = m.axes[2];
  if (!std::isfinite(way[0] + way[1] + way[2])) return false;
  m.axes[0] = unit(cross(way, std::abs(way[2]) < .9 ? D3{0, 0, 1} : D3{1, 0, 0})), m.axes[1] = cross(way, m.axes[0]);
  double low[2]{INFINITY, INFINITY}, high[2]{-INFINITY, -INFINITY}, near = INFINITY, beyond = -INFINITY;
  for (U k = 0; k < 8; ++k) {
    D3 q{k & 1 ? cells[0] : 0, k & 2 ? cells[1] : 0, k & 4 ? cells[2] : 0};
    if (!m.far) for (std::size_t j = 0; j < 3; ++j) q[j] -= m.eye[j];
    const double along = dot(way, q);
    near = std::min(near, along), beyond = std::max(beyond, along);
    if (!m.far && along <= 0) return false;
    for (std::size_t j = 0; j < 2; ++j) {
      const double at = dot(m.axes[j], q) / (m.far ? 1 : along);
      low[j] = std::min(low[j], at), high[j] = std::max(high[j], at);
    }
  }
  if (!m.far && near < .05 * beyond) return false;
  m.begins = near, m.through = beyond - near;
  // Texels as long as cells or longer, in steps of a quarter of an octave, and under a sun on one lattice wherever the cloud's box
  // begins: one whose balls go about keeps its shadow's edges still.
  const double least = m.far ? 1 : 2 / (near + beyond);
  m.side = std::exp2(std::ceil(4 * std::log2(std::max({least, (high[0] - low[0]) / (most - 1), (high[1] - low[1]) / (most - 1)})) - 1e-6) / 4);
  std::array<U, 2> size;
  for (std::size_t j = 0; j < 2; ++j) {
    const double from = m.far ? dot(m.axes[j], g.low) / g.cell : 0;
    m.first[j] = std::floor((low[j] + from) / m.side) * m.side - from;
    size[j] = std::max(U(std::ceil((high[j] - m.first[j]) / m.side)), 1u);
  }
  m.levels = std::clamp<U>(U(std::bit_width(std::max(size[0], size[1]))), 3, kMostLevels + 2) - 2;
  const U whole = 1u << (m.levels - 1);
  m.width = (size[0] + whole - 1) / whole * whole, m.height = (size[1] + whole - 1) / whole * whole;
  return true;
}

std::vector<CloudRecord> records_of(const scene::FrameDescription& d, const CloudAtlas& atlas, const CloudShades& all, U step) {
  std::vector<CloudRecord> out;
  for (const auto& m : all.maps) {
    const Density& a = d.scene3->densities[m.density];
    CloudRecord r = record_of(a, atlas.grids[m.grid], air_inverse(d, a, step), {}, nullptr);
    for (auto& row : r.own) row[3] = 0;  // no kernel of these asks where it stands
    out.push_back(r);
  }
  return out;
}
std::vector<ShadeRecord> lines_of(const CloudShades& all) {
  std::vector<ShadeRecord> out;
  for (const auto& m : all.maps) {
    ShadeRecord r{};
    const auto put = [](float (&to)[4], const D3& v) { for (std::size_t k = 0; k < 3; ++k) to[k] = float(v[k]); };
    const auto sum = [&](double a, double b, double c) {
      D3 v;
      for (std::size_t k = 0; k < 3; ++k) v[k] = a * m.axes[0][k] + b * m.axes[1][k] + c * m.axes[2][k];
      return v;
    };
    if (m.far) {
      put(r.start, sum(m.first[0], m.first[1], m.begins)), put(r.start_x, sum(m.side, 0, 0)), put(r.start_y, sum(0, m.side, 0));
      put(r.way, sum(0, 0, m.through));
    } else {
      D3 at = sum(m.begins * m.first[0], m.begins * m.first[1], m.begins);
      for (std::size_t k = 0; k < 3; ++k) at[k] += m.eye[k];
      put(r.start, at), put(r.start_x, sum(m.begins * m.side, 0, 0)), put(r.start_y, sum(0, m.begins * m.side, 0));
      put(r.way, sum(m.through * m.first[0], m.through * m.first[1], m.through)), put(r.way_x, sum(m.through * m.side, 0, 0)), put(r.way_y, sum(0, m.through * m.side, 0));
    }
    r.at[0] = m.x, r.at[1] = m.y, r.size[0] = m.width, r.size[1] = m.height, r.cloud = U(out.size()), r.levels = m.levels;
    r.side = float(m.side * (m.far ? 1 : m.begins + m.through / 2));
    out.push_back(r);
  }
  return out;
}
// What the pictures hang on.
ir::Hash hash_of(const scene::FrameDescription& d, const CloudAtlas& atlas, const CloudShades& all, U step) {
  const auto clouds = records_of(d, atlas, all, step);
  const auto lines = lines_of(all);
  const ir::Hash shapes = scene::cloud_shapes_hash(*d.scene3);
  std::vector<std::uint8_t> bytes(sizeof shapes + clouds.size() * sizeof(CloudRecord) + lines.size() * sizeof(ShadeRecord));
  std::memcpy(bytes.data(), &shapes, sizeof shapes), std::memcpy(bytes.data() + sizeof shapes, clouds.data(), clouds.size() * sizeof(CloudRecord));
  std::memcpy(bytes.data() + sizeof shapes + clouds.size() * sizeof(CloudRecord), lines.data(), lines.size() * sizeof(ShadeRecord));
  return ir::blake3(bytes);
}
}  // namespace

bool clouds_shade(const scene::Scene3& s) { return lights(s) && !casting_lamps(s).empty(); }

namespace {
CloudShades laid_out(const scene::FrameDescription& d, const CloudAtlas& atlas, U step) {
  const scene::Scene3& s = *d.scene3;
  CloudShades out;
  if (!clouds_shade(s)) return out;
  const std::vector<U> lamps = shading_lamps(s, step);
  const Alike kinds = alike(s, atlas, step);
  struct One {
    U density, grid, kind, lamp;  // the last by its place in `lamps`
    double large;
    std::array<double, 2> at;
    U near = 0;
  };
  std::vector<One> all;
  double low[2]{INFINITY, INFINITY}, high[2]{-INFINITY, -INFINITY};
  std::size_t nth = 0;
  for (U k = 0; k < s.densities.size(); ++k) {
    const Density& a = s.densities[k];
    if (a.kind != Density::Kind::Cloud) continue;
    const U grid = atlas.of[nth], kind = kinds.of[nth++];
    if (!a.lit || !(a.amount > 0) || !(a.shape[1] > 0)) continue;
    const Stands box = stands_of(s, a, atlas.grids[grid], step);
    if (!std::isfinite(box.middle[0] + box.middle[1] + box.middle[2])) continue;
    for (std::size_t j = 0; j < 2; ++j) low[j] = std::min(low[j], box.middle[j]), high[j] = std::max(high[j], box.middle[j]);
    for (U l = 0; l < lamps.size(); ++l)
      if (a.lamps >> lamps[l] & 1) all.push_back({k, grid, kind, l, box.round(), {box.middle[0], box.middle[1]}});
  }
  if (all.size() > kMostCloudShades) {
    std::ranges::stable_sort(all, std::greater<>(), &One::large);
    std::size_t taken = 0;  // of those that a lamp can look at at all
    for (std::size_t n = 0; n < all.size() && taken < kMostCloudShades; ++n) {
      const One one = all[n];
      const U lamp = lamps[one.lamp];
      CloudShades::Map m{};
      if (s.lamps[lamp].kind == schema::LightKind::Directional || look_from(s, atlas.grids[one.grid], own_of(d, s.densities[one.density], atlas.grids[one.grid], step), lamp, step, kFinestSide, m)) all[taken++] = one;
    }
    all.resize(taken);
    std::ranges::sort(all, {}, [](const One& one) { return std::array<U, 2>{one.density, one.lamp}; });
  }
  for (One& one : all) {
    const auto of = [&](std::size_t j) { return high[j] > low[j] ? U(65535 * (one.at[j] - low[j]) / (high[j] - low[j])) : 0; };
    one.near = woven(of(0), of(1));
  }
  // The pictures are laid out by the clouds' order in the frame, which holds when these go about, and what asks them by where they are.
  std::vector<U> order(all.size());
  std::iota(order.begin(), order.end(), 0u);
  std::ranges::sort(order, {}, [&](U n) { return std::array<U, 3>{all[n].lamp, all[n].near, n}; });
  constexpr U kNew = ~0u, kNever = ~1u;
  for (U most = kFinestSide;; most /= 2) {
    out = {};
    U right = 0, down = 0;  // of the row of pictures that is being filled
    std::vector<U> of(kinds.all.size() * lamps.size(), kNew), maps(all.size());  // what clouds that are alike have of each sun; and what each has
    for (std::size_t n = 0; n < all.size(); ++n) {
      const One& one = all[n];
      const U lamp = lamps[one.lamp];
      const bool far = s.lamps[lamp].kind == schema::LightKind::Directional;
      U& map = far ? of[std::size_t(one.kind) * lamps.size() + one.lamp] : maps[n];
      if (!far || map == kNew) {
        const auto& g = atlas.grids[one.grid];
        CloudShades::Map m{};
        m.density = far ? kinds.all[one.kind].density : one.density, m.lamp = lamp, m.grid = one.grid;
        if (!look_from(s, g, own_of(d, s.densities[m.density], g, step), lamp, step, most, m)) {
          map = maps[n] = kNever;
          continue;
        }
        const U wide = m.width + (m.levels > 1 ? m.width / 2 : 0);
        if (right + wide > kWide) out.height += down, right = down = 0;
        m.x = right, m.y = out.height, right += wide, down = std::max(down, m.height);
        map = U(out.maps.size());
        out.width = std::max(out.width, right), out.maps.push_back(m);
      }
      maps[n] = map;
    }
    for (const U n : order)
      if (maps[n] != kNever) out.casts.push_back({all[n].density, all[n].grid, maps[n]});
    out.height += down;
    if (Bytes(out.width) * out.height <= kMostTexels || most <= 32) return out;
  }
}

// Of each cast, in their order.
std::vector<CloudShadeRecord> shade_records(const scene::FrameDescription& d, const CloudAtlas& atlas, const CloudShades& all, U step) {
  const scene::Scene3& s = *d.scene3;
  std::vector<CloudShadeRecord> out;
  out.reserve(all.casts.size());
  for (const auto& one : all.casts) {
    const CloudShades::Map& m = all.maps[one.map];
    const Density& a = s.densities[one.density];
    const scene::Lamp& l = s.lamps[m.lamp];
    const scene::LampValue& v = l.value.at(step);
    const Own own = own_of(d, a, atlas.grids[one.grid], step);
    D3 from = own.at;
    if (!m.far) for (std::size_t k = 0; k < 3; ++k) from[k] -= m.eye[k];
    // How far a place lies along each of the picture's sides and along the way: those of its cells, by rows of the world.
    std::array<std::array<double, 4>, 3> rows;
    for (std::size_t j = 0; j < 3; ++j) {
      const D3 r = own.across(m.axes[j]);
      rows[j] = {r[0], r[1], r[2], dot(m.axes[j], from)};
    }
    CloudShadeRecord r{};
    for (std::size_t k = 0; k < 4; ++k) {
      const double over = m.far ? double(k == 3) : rows[2][k];
      r.across[k] = float((rows[0][k] - m.first[0] * over) / m.side), r.down[k] = float((rows[1][k] - m.first[1] * over) / m.side);
      r.over[k] = float(over), r.along[k] = float((rows[2][k] - (k == 3 ? m.begins : 0)) / m.through);
    }
    if (m.far) {
      // Of what keeps light, half a cloud's depth is behind it on the mean.
      const D3 w = own.turned({v.direction[0], v.direction[1], v.direction[2]});
      const double edge = std::tan(std::min(double(l.angular_size), 3.) / 2) * m.through / std::sqrt(dot(w, w));
      r.wide[0] = float(-edge / 2), r.wide[1] = float(edge);
    } else {
      const double radius = radius_of(l, v), middle = m.begins + m.through / 2;
      r.wide[0] = float(radius * (m.begins / middle - 1)), r.wide[1] = float(radius * m.through / middle);
    }
    r.at[0] = m.x, r.at[1] = m.y, r.size[0] = m.width, r.size[1] = m.height, r.levels = m.levels, r.lamp = m.lamp, r.much = a.shape[1];
    out.push_back(r);
  }
  return out;
}
// Those of the last few frames, the newest first.
struct Kept {
  struct One {
    ir::Hash view, scene;
    U step;
    std::shared_ptr<const CloudShades> all;
  };
  static constexpr std::size_t kMany = 32;
  std::mutex mutex;
  std::deque<One> all;
};
}  // namespace

std::shared_ptr<const CloudShades> cloud_shades(const scene::FrameDescription& d, U step, const Gases* gases) {
  static Kept kept;
  const bool named = d.view->hash != ir::Hash{} && d.scene3->hash != ir::Hash{};
  const auto find = [&] {
    const auto it = std::ranges::find_if(kept.all, [&](const Kept::One& k) { return k.step == step && k.scene == d.scene3->hash && k.view == d.view->hash; });
    return it == kept.all.end() ? nullptr : it->all;
  };
  if (named) {
    const std::lock_guard lock(kept.mutex);
    if (auto had = find()) return had;
  }
  const CloudAtlas atlas = cloud_atlas(*d.scene3, gases);
  auto made = std::make_shared<CloudShades>(laid_out(d, atlas, step));
  made->records = shade_records(d, atlas, *made, step);
  if (!named) return made;
  const std::lock_guard lock(kept.mutex);
  if (auto had = find()) return had;
  if (kept.all.size() == Kept::kMany) kept.all.pop_back();
  kept.all.push_front({d.view->hash, d.scene3->hash, step, made});
  return made;
}

std::vector<CloudShadeGroup> shade_groups(const scene::FrameDescription& d, const CloudShades& all, std::span<const U> of, U step, const Gases* gases) {
  const scene::Scene3& s = *d.scene3;
  const CloudAtlas atlas = cloud_atlas(s, gases);
  std::vector<CloudShadeGroup> out;
  for (std::size_t from = 0; from < of.size(); from += kShadeGroup) {
    const auto mine = of.subspan(from, std::min<std::size_t>(kShadeGroup, of.size() - from));
    const auto map_of = [&](U cast) -> const CloudShades::Map& { return all.maps[all.casts[cast].map]; };
    CloudShadeGroup g{};
    const U lamp = map_of(mine.front()).lamp;
    const scene::Lamp& l = s.lamps[lamp];
    g.wider = -1;
    if (l.kind == schema::LightKind::Directional && std::ranges::all_of(mine, [&](U k) { return map_of(k).lamp == lamp; })) {
      std::vector<Stands> boxes;
      for (const U k : mine) boxes.push_back(stands_of(s, s.densities[all.casts[k].density], atlas.grids[all.casts[k].grid], step));
      D3 low{INFINITY, INFINITY, INFINITY}, high{-INFINITY, -INFINITY, -INFINITY}, middle;
      for (const Stands& b : boxes)
        for (std::size_t j = 0; j < 3; ++j) low[j] = std::min(low[j], b.middle[j] - b.round()), high[j] = std::max(high[j], b.middle[j] + b.round());
      for (std::size_t j = 0; j < 3; ++j) middle[j] = .5 * (low[j] + high[j]);
      double round = 0;
      for (std::size_t n = 0; n < boxes.size(); ++n) {
        const Stands& b = boxes[n];
        const D3 to{b.middle[0] - middle[0], b.middle[1] - middle[1], b.middle[2] - middle[2]};
        const CloudShades::Map& m = map_of(mine[n]);  // the edge of its picture is soft by two texels more
        const double grown = 1 + 6. / std::max(m.width, m.height);
        round = std::max(round, std::sqrt(dot(to, to)) + grown * b.round());
      }
      const auto& way = l.value.at(step).direction;
      const double n = std::sqrt(double(way[0]) * way[0] + double(way[1]) * way[1] + double(way[2]) * way[2]);
      for (std::size_t j = 0; j < 3; ++j) g.middle[j] = float(middle[j]), g.away[j] = float(-way[j] / n);
      g.round = float(1.0001 * round), g.wider = float(std::tan(std::min(double(l.angular_size), 3.) / 2));
      if (!(n > 0)) g.wider = -1;
    }
    out.push_back(g);
  }
  return out;
}

namespace {
const FrameData& data_of(const void* frame) {
  const auto* v = regions::FrameContext::from(frame).producers.view.get();
  if (!v) throw std::invalid_argument("clouds' shade: the frame has no 3D view");
  return *v;
}
const Gases* gases_of(const void* frame) { return regions::FrameContext::from(frame).producers.gases.get(); }
Sizes sizes(const SizeContext& c) {
  Sizes s;
  const scene::FrameDescription& d = *data_of(c.frame).source;
  const Node& n = *c.nodes.front();
  const CloudAtlas atlas = cloud_atlas(*d.scene3, gases_of(c.frame));
  const auto kept = cloud_shades(d, n.params[1].u, gases_of(c.frame));
  const CloudShades& all = *kept;
  if (n.params[0].hash != hash_of(d, atlas, all, n.params[1].u)) s.error = "the clouds' shade is not the frame's";
  s.slots = {all.maps.size() * (sizeof(CloudRecord) + sizeof(ShadeRecord))};
  Bytes texels = 0;
  for (const auto& m : all.maps) texels += Bytes(m.width) * m.height;
  s.counts = {{"shaded", texels, std::nullopt}};
  return s;
}
void cpu(const CpuContext& c) {
  const scene::FrameDescription& d = *data_of(c.frame).source;
  const U step = c.nodes.front()->params[1].u;
  const CloudAtlas atlas = cloud_atlas(*d.scene3, gases_of(c.frame));
  const auto kept = cloud_shades(d, step, gases_of(c.frame));
  const CloudShades& all = *kept;
  const auto clouds = records_of(d, atlas, all, step);
  const auto lines = lines_of(all);
  std::memcpy(c.stream[0].data(), clouds.data(), clouds.size() * sizeof(CloudRecord));
  std::memcpy(c.stream[0].data() + clouds.size() * sizeof(CloudRecord), lines.data(), lines.size() * sizeof(ShadeRecord));
}
void record(RecordContext& c) {
  auto* e = c.open();
  if (!e) return;
  const auto kept = cloud_shades(*data_of(c.frame).source, c.nodes.front()->params[1].u, gases_of(c.frame));
  const CloudShades& all = *kept;
  const CloudAtlas atlas = cloud_atlas(*data_of(c.frame).source->scene3, gases_of(c.frame));
  ShadePush p{};
  p.clouds = e->address(c.uses[0][0]), p.shades = p.clouds + all.maps.size() * sizeof(CloudRecord), p.pictures = e->handle(c.uses[1][0]), p.level = c.template_index;
  if (!p.level) {
    const auto& shapes = c.uses[2];
    p.one[0] = 1.f / float(atlas.width), p.one[1] = 1.f / float(atlas.height), p.linear = data_of(c.frame).smooth();
    p.form = e->handle(shapes[0]), p.mood = e->handle(shapes.size() > 1 ? shapes[1] : c.uses[3][0]), p.moved = shapes.size() > 2 ? e->handle(shapes[2]) : 0, p.noise = e->handle(c.uses[3][0]);
  }
  for (U k = 0; k < all.maps.size(); ++k) {
    const auto& m = all.maps[k];
    if (p.level >= m.levels) continue;
    p.shade = k;
    e->dispatch(c.pipelines[p.level ? 1 : 0], &p, sizeof p, ((m.width >> p.level) + 7) / 8, ((m.height >> p.level) + 7) / 8);
  }
  e->end();
}
}  // namespace

std::optional<NodeRef> add_cloud_shades(GraphBuilder& b, const scene::FrameDescription& d, U step, const Gases* gases) {
  const CloudAtlas atlas = cloud_atlas(*d.scene3, gases);
  const auto kept = cloud_shades(d, step, gases);
  const CloudShades& all = *kept;
  if (all.maps.empty()) return {};
  const ir::Hash mine = hash_of(d, atlas, all, step);
  const auto [shapes, noise] = add_cloud_shapes(b, *d.scene3, atlas);
  // Steps that see the same share one.
  for (U k = 0; k < step; ++k)
    if (hash_of(d, atlas, *cloud_shades(d, k, gases), k) == mine) { step = k; break; }
  return b.add(has_gas(*d.scene3) ? kCloudShadeGas : kCloudShade, {Value::of(mine), Value::u32(step), Value::u32(all.width), Value::u32(all.height)}, {{shapes}, {noise}});
}

void ensure_cloud_shade_form(Registry& r) {
  if (r.form(kCloudShadeForm)) return;
  std::string error;
  Component shade;
  shade.name = "shade", shade.format = gpu::Format::RGBA16Float, shade.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  if (!r.add_form({.id = kCloudShadeForm, .components = {shade}, .rounding = ""}, &error)) throw std::logic_error("ensure_cloud_shade_form: " + error);
}

void register_cloud_shades(Registry& r) {
  ensure_cloud_shade_form(r);
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_cloud_shades: " + error); };
  NodeKind k;
  k.id = kCloudShade, k.stage = Stage::Data, k.reuse = Reuse::Shared;
  PortDecl shapes, noise;
  shapes.name = "shapes", noise.name = "noise";
  k.inputs = {shapes, noise};
  const auto param = [&](const char* name, ParamType type, bool shape = false) {
    ParamDecl p;
    p.name = name, p.type = type, p.shape = shape;
    k.params.push_back(p);
  };
  param("shade", ParamType::Hash), param("step", ParamType::U32), param("width", ParamType::U32, true), param("height", ParamType::U32, true);
  k.output = [](const TypeArgs& a) {
    Raster raster;
    raster.grid = Grid::extent(a.params[2].u, a.params[3].u);
    return ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, raster};
  };
  Implementation i;
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {kCloudShadeForm, "", {std::vector<std::string>{kCloudShapesForm, kCloudsGrownForm, kCloudsAllGasForm}, std::vector<std::string>{kCloudNoiseForm}}};
  i.exec.modules = {shaders::cloud_shade()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{shaders::cloud_shade(), "csCloudShade", "clouds.shade"}, gpu::ComputePipelineDesc{shaders::cloud_shade(), "csSmaller", "clouds.shade.smaller"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"shades", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    for (U level = 0; level < kMostLevels; ++level) {
      PassTemplate p;
      p.name = level ? "clouds' shade, smaller" : "clouds' shade", p.kind = gpu::PassKind::Compute;
      p.uses = {{SlotRef::own(0), Read, cs}, {SlotRef::output(), level ? ReadWrite : Write, cs}};
      if (!level) p.uses.push_back({SlotRef::input(0), Read, cs}), p.uses.push_back({SlotRef::input(1), Read, cs});
      p.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"shaded", Cost::Fs::fs(level ? 200 : 20'000)}}, 32};  // provisional
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  i.exec.sizes = sizes, i.exec.cpu = cpu, i.exec.record = record;
  for (const bool gas : {false, true}) {
    NodeKind kind = k;
    Implementation of = i;
    kind.id = of.kind = gas ? kCloudShadeGas : kCloudShade, of.id = gas ? "clouds.shade.gas" : "clouds.shade";
    if (gas) with_gas(of.exec);
    require(r.add_kind(std::move(kind), &error) && r.add_implementation(std::move(of), &error));
    for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) require(r.prefer(gas ? kCloudShadeGas : kCloudShade, cls, {gas ? "clouds.shade.gas" : "clouds.shade"}, &error));
  }
}

}  // namespace palladion::render::view3d
