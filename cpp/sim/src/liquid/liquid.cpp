// A liquid's run: its name, and its steps on the card. How it is solved, and why so: docs/doperpowers/specs/2026-12-27-liquids.md.
#include "palladion/sim/liquid.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <functional>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "../cloth/card.h"
#include "../gas/shapes.h"
#include "palladion/ir/schema.h"
#include "palladion/ir/shape_block.h"
#include "palladion/shaders/pld_sim_shaders.h"
#include "palladion/sim/solver_text.h"  // written by CMake: the hash of this directory's text
#include "record.h"
#include "partner.h"
#include "start.h"

namespace palladion::sim {
namespace {

using namespace liquid;
using gas::D3;
using gas::Shapes;
using gas::Where;

// The study's numbers.
constexpr double kCfl = 3, kCflThick = 5;  // cells that the fastest goes in a step; and in what is so thick that at 1 m/s nothing in it stays apart over a cell
constexpr double kLongest = .01;    // seconds of a step
constexpr double kRipple = .4;      // of the time in which the shortest ripple there is goes a cell on; or, in a thick one, in which its tension draws it in
constexpr double kPart = .5;        // cells that the fastest goes in a part of a step, in which nothing goes through a wall
constexpr double kCalms = .05, kCalmest = .2;  // seconds in which a wave that is finer than its cells is stilled, and the most of it in a step
constexpr double kDense = .35, kDenseThick = .12;  // so full of drops it has to be to be liquid again; a thread of honey is one, however thin
constexpr double kBack = .2, kMostBack = .02;  // of what a pool lacks how much it gets in a step, and cells that its surface goes for it at most
constexpr std::uint32_t kRounds = 9;     // of the distances' solve
constexpr std::uint32_t kMostRounds = 200;
constexpr double kLeast = 5e-3, kThick = .05;  // how far drag reaches in a step, by a cell's area, from which on it is solved for; and in turns with the pressure
constexpr std::uint32_t kTurns = 3;
constexpr std::uint64_t kChunk = 8u << 20;
constexpr std::uint32_t kMostParts = 16, kMostTops = 32768, kMostTable = kMostTops * 1024;
constexpr double kBeyond = 3;  // metres beyond the box of all that it fills and goes round, where what comes there is let go; or twice as much as that box is wide
constexpr std::uint32_t kAcross = 65535;
constexpr std::uint32_t kNone = ~0u;
// Of what keeps its shape (docs/doperpowers/specs/2026-12-28-heaps.md): steps by the time in which it falls through a cell, and cells that the fastest goes in one;
// how often each brick is solved, and goes over its cells; how full it is when it begins to push; and the speed below which it lies still, by the same time.
constexpr double kHeapStep = .15, kHeapCfl = 2, kClose = .7, kLies = .02, kCrowd = 1.02;
constexpr std::uint32_t kHeapRounds = 10, kHeapSweeps = 2, kApartRounds = 3;
constexpr double kOne = 1048576;

struct Fixed : Shapes {
  Liquid l;
  Bytes constant;
  std::uint64_t at_shapes = 0, at_grids = 0;
  std::uint32_t solids = 0;
  std::uint32_t floating = 0, from = 0;  // a bit for each shape that it moves, and the first of them
  std::uint64_t at_skin = 0;
  std::uint32_t skin = 0;                // places on their skins
  std::uint64_t at_waves = 0;
  Place box{};                           // of a sea: how many cells of it along each axis; 0: there is none
};
template <class T>
std::uint64_t put(Bytes& out, const std::vector<T>& v) {
  out.resize((out.size() + 255) / 256 * 256);
  const std::uint64_t at = out.size();
  const auto* p = reinterpret_cast<const std::uint8_t*>(v.data());
  out.insert(out.end(), p, p + v.size() * sizeof(T));
  out.resize(std::max<std::uint64_t>(out.size(), at + 16));
  return at;
}
/// Places all over a shape's skin, each with its part of it, outwards: sixty-four and none of another in a group.
void skin_of(std::vector<Skin>& out, const GasShape& s, std::uint32_t whose, double cell) {
  std::vector<D3> x;
  std::vector<std::array<std::uint32_t, 3>> f;
  const double e = .7 * cell;
  const auto net = [&](std::uint32_t across, std::uint32_t up, const auto& at) {  // one that closes round z
    const std::uint32_t from = std::uint32_t(x.size());
    for (std::uint32_t j = 0; j <= up; ++j)
      for (std::uint32_t i = 0; i < across; ++i) x.push_back(at(2 * std::numbers::pi * i / across, double(j) / up));
    for (std::uint32_t j = 0; j < up; ++j)
      for (std::uint32_t i = 0; i < across; ++i) {
        const std::uint32_t a = from + j * across + i, b = from + j * across + (i + 1) % across;
        f.push_back({a, b, b + across}), f.push_back({a, b + across, a + across});
      }
  };
  const auto many = [&](double way) { return std::clamp(std::uint32_t(std::ceil(way / e)), 1u, 400u); };
  if (s.kind == GasShape::Kind::Mesh) {
    for (const auto& p : s.points) x.push_back({p[0], p[1], p[2]});
    f = s.faces;
  } else if (s.kind == GasShape::Kind::Ball) {
    const double r = s.size[0];
    net(std::max(many(2 * std::numbers::pi * r), 24u), std::max(many(std::numbers::pi * r), 12u), [&](double a, double t) { return D3{r * std::sin(std::numbers::pi * (1 - t)) * std::cos(a), r * std::sin(std::numbers::pi * (1 - t)) * std::sin(a), r * std::cos(std::numbers::pi * (1 - t))}; });
  } else if (s.kind == GasShape::Kind::Disc) {
    const double r = s.size[0], h = s.size[1];
    net(std::max(many(2 * std::numbers::pi * r), 24u), 3, [&](double a, double t) {
      const double q = t < .3 ? 0 : t < .6 ? r : t < .9 ? r : 0, z = t < .5 ? -h : h;
      return D3{q * std::cos(a), q * std::sin(a), z};
    });
  } else {
    const auto& h = s.size;
    for (std::uint32_t k = 0; k < 8; ++k) x.push_back({k & 1 ? h[0] : -h[0], k & 2 ? h[1] : -h[1], k & 4 ? h[2] : -h[2]});
    f = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
  }
  for (const auto& t : f) {
    const D3 &a = x[t[0]], &b = x[t[1]], &c = x[t[2]];
    D3 u, v;
    double longest = 0, l1 = 0, l2 = 0, l3 = 0;
    for (std::size_t k = 0; k < 3; ++k) u[k] = b[k] - a[k], v[k] = c[k] - a[k], l1 += u[k] * u[k], l2 += v[k] * v[k], l3 += (c[k] - b[k]) * (c[k] - b[k]);
    longest = std::sqrt(std::max({l1, l2, l3}));
    const D3 n{(u[1] * v[2] - u[2] * v[1]) / 2, (u[2] * v[0] - u[0] * v[2]) / 2, (u[0] * v[1] - u[1] * v[0]) / 2};
    if (n == D3{}) continue;
    const std::uint32_t m = many(longest);
    const auto one = [&](double p, double q) {
      Skin o{{}, {}, whose};
      for (std::size_t k = 0; k < 3; ++k) o.x[k] = float(a[k] + p / m * u[k] + q / m * v[k]), o.n[k] = float(n[k] / (double(m) * m));
      out.push_back(o);
    };
    for (std::uint32_t i = 0; i < m; ++i)
      for (std::uint32_t j = 0; i + j < m; ++j) {
        one(i + 1. / 3, j + 1. / 3);
        if (i + j + 2 <= m) one(i + 2. / 3, j + 2. / 3);
      }
  }
  while (out.size() % 64) out.push_back({{}, {}, whose});
  if (out.size() > (1u << 22)) throw std::runtime_error("what the liquid moves is too large for its cells of " + std::to_string(cell) + " m: make them longer");
}
Fixed fixed_of(Liquid l) {
  Fixed out;
  if (!(l.cell > 0) || !(l.step > 0) || !(l.weight > 0) || !(l.tension >= 0) || !(std::abs(l.wets) <= 1) || !(l.thick >= 0) || l.bricks < 1000 || l.particles < 1000) throw std::runtime_error("the liquid's cells, steps or weight are none");
  if (l.shapes.size() > 32) throw std::runtime_error("the liquid has " + std::to_string(l.shapes.size()) + " things that it fills or goes round, and 32 at most fit");
  if (l.fills.empty() && l.taps.empty() && !(l.sea.wide[0] > 0)) throw std::runtime_error("nothing says where the liquid is as it begins");
  if (std::ranges::any_of(l.taps, [](const LiquidTap& t) { return !(t.radius > 0) || !(t.unrest >= 0); })) throw std::runtime_error("a tap has no mouth");
  static_cast<Shapes&>(out) = gas::shapes_of(l.shapes, "that the liquid fills or goes round");
  for (const std::uint32_t b : l.bodies) {
    if (b >= l.shapes.size()) throw std::runtime_error("the liquid goes round a thing that there is not");
    out.solids |= 1u << b;
  }
  out.from = std::uint32_t(l.shapes.size() - l.floats.size());
  if (const LiquidHeap& p = l.heap; p.is) {
    if (!(p.friction >= 0) || !(p.cohesion >= 0) || !(p.pull >= 0) || !(p.cap >= 0) || !(p.hard >= 0) || !(p.brittle >= 0) || !(p.lump >= 0) || !(p.wall_friction >= 0) || !(p.clings >= 0)) throw std::runtime_error("what a heap is of has strengths that are none");
    if (l.sea.wide[0] > 0) throw std::runtime_error("a sea is of a liquid");
  }
  std::vector<Skin> skin;
  for (std::uint32_t i = 0; i < l.floats.size(); ++i) {
    if (l.floats[i] != out.from + i || !(out.solids >> l.floats[i] & 1)) throw std::runtime_error("what the liquid moves are the last things that it goes round");
    out.floating |= 1u << l.floats[i];
    if (!l.heap.is) skin_of(skin, l.shapes[l.floats[i]], i, l.cell);  // what a heap bears stands on its grains
  }
  out.skin = std::uint32_t(skin.size());
  out.at_skin = put(out.constant, skin), out.at_shapes = put(out.constant, out.shapes), out.at_grids = put(out.constant, out.flat);
  if (l.sea.wide[0] > 0) {
    const LiquidSea& s = l.sea;
    if (!(s.wide[1] > 0) || !(s.wide[2] > 0) || !(s.depth > 0) || !(s.high >= 0)) throw std::runtime_error("the part of a sea that is worked out has no size");
    if (!l.fills.empty()) throw std::runtime_error("a liquid is a part of a sea or lies in a vessel, not both");
    if (std::ranges::any_of(s.waves, [](const LiquidWave& w) { return w.lot >= 12; })) throw std::runtime_error("a sea has more than 12 lots of waves");
    if (l.step * l.thick / (l.weight * l.cell * l.cell) > kThick) throw std::runtime_error("what is as thick as this makes no sea that can be worked out yet");
    std::array<double, 3> n{};
    for (std::size_t a = 0; a < 3; ++a) n[a] = std::max(a < 2 ? std::ceil(s.wide[a] / l.cell - 1e-6) : std::ceil((s.level + s.high) / l.cell) + 2 - std::floor((s.level - std::min(s.wide[2], s.depth)) / l.cell), 24.);
    const double rim = 2, all = n[0] * n[1] * n[2] + n[0] * n[1] * rim + 2 * rim * (n[0] + n[1]) * n[2];  // its rim is filled anew before what was there is taken out
    if (!(all * 8 <= l.particles)) throw std::runtime_error("the part of the sea that is worked out has too many cells of " + std::to_string(l.cell) + " m: make them longer, or the part smaller");
    for (std::size_t a = 0; a < 3; ++a) out.box[a] = std::int32_t(n[a]);
    out.at_waves = put(out.constant, s.waves);
  }
  out.constant.resize((out.constant.size() + 15) / 16 * 16);
  out.l = std::move(l);
  return out;
}

struct GivenHead {
  double gravity;
  std::uint64_t poses, flows, seas;
};
Bytes bytes_of(const LiquidGiven& g) {
  const GivenHead head{g.gravity, g.poses.size(), g.flows.size(), g.sea.size()};
  const std::size_t poses = g.poses.size() * sizeof(GasPose), flows = g.flows.size() * sizeof(LiquidFlow);
  const std::size_t seas = g.sea.size() * sizeof(LiquidSeaAt);
  Bytes out(sizeof head + poses + flows + seas);
  std::memcpy(out.data(), &head, sizeof head);
  if (poses) std::memcpy(out.data() + sizeof head, g.poses.data(), poses);
  if (flows) std::memcpy(out.data() + sizeof head + poses, g.flows.data(), flows);
  if (seas) std::memcpy(out.data() + sizeof head + poses + flows, g.sea.data(), seas);
  return out;
}
LiquidGiven given_of(std::span<const std::uint8_t> in) {
  GivenHead head{};
  if (in.size() < sizeof head) throw std::runtime_error("a liquid's step was given nothing");
  std::memcpy(&head, in.data(), sizeof head);
  LiquidGiven g{head.gravity, std::vector<GasPose>(head.poses), std::vector<LiquidFlow>(head.flows), std::vector<LiquidSeaAt>(head.seas)};
  if (in.size() != sizeof head + head.poses * sizeof(GasPose) + head.flows * sizeof(LiquidFlow) + head.seas * sizeof(LiquidSeaAt)) throw std::runtime_error("a liquid's step was given something else");
  if (head.poses) std::memcpy(g.poses.data(), in.data() + sizeof head, head.poses * sizeof(GasPose));
  if (head.flows) std::memcpy(g.flows.data(), in.data() + sizeof head + head.poses * sizeof(GasPose), head.flows * sizeof(LiquidFlow));
  if (head.seas) std::memcpy(g.sea.data(), in.data() + in.size() - head.seas * sizeof(LiquidSeaAt), head.seas * sizeof(LiquidSeaAt));
  return g;
}

// ---- What is drawn, as files ------------------------------------------------------------------------------------------

/// The points as the renderer reads them (ir/shape_block.h): sixteen bits a number, counted from groups of 64 that lie together.
Block points_block(const std::vector<Point>& p) {
  using namespace ir;
  const std::uint64_t n = p.size(), groups = (n + kShapeGroup - 1) / kShapeGroup;
  const auto next = [](std::uint64_t at) { return (at + 255) / 256 * 256; };
  Block out;
  ShapeHead h{};
  std::memcpy(h.magic, kShapeMagic, sizeof h.magic);
  h.points = std::uint32_t(n), h.places = PlaceForm::Groups, h.speeds = SpeedForm::Groups, h.normals = NormalForm::Octahedral;
  h.groups_at = 256, h.places_at = next(h.groups_at + groups * sizeof(ShapeGroup)), h.speeds_at = next(h.places_at + 6 * n), h.normals_at = next(h.speeds_at + 4 * n);
  h.bytes = h.normals_at + 4 * n;
  out.bytes.assign(h.bytes, 0);
  out.low = {1e30f, 1e30f, 1e30f}, out.high = {-1e30f, -1e30f, -1e30f};
  for (std::uint64_t g = 0; g < groups; ++g) {
    const std::span<const Point> of(p.data() + g * kShapeGroup, std::min<std::uint64_t>(kShapeGroup, n - g * kShapeGroup));
    ShapeGroup to{};
    float wide = 0, fast = 0;
    for (std::size_t a = 0; a < 3; ++a) {
      float lo = 1e30f, hi = -1e30f, slow = 1e30f, quick = -1e30f;
      for (const Point& q : of) lo = std::min(lo, q.x[a]), hi = std::max(hi, q.x[a]), slow = std::min(slow, q.v[a]), quick = std::max(quick, q.v[a]);
      to.low[a] = lo, wide = std::max(wide, hi - lo), to.middle[a] = (slow + quick) / 2, fast = std::max(fast, (quick - slow) / 2);
    }
    to.step = wide / 65534, to.speed_step = fast / 1022;
    std::memcpy(out.bytes.data() + h.groups_at + g * sizeof to, &to, sizeof to);
    for (std::size_t i = 0; i < of.size(); ++i) {
      const std::uint64_t at = g * kShapeGroup + i;
      std::uint16_t place[3];
      std::int32_t speed[3];
      for (std::size_t a = 0; a < 3; ++a) {
        place[a] = std::uint16_t(to.step > 0 ? std::clamp(std::lround((of[i].x[a] - to.low[a]) / to.step), 0l, 65535l) : 0);
        const float x = to.low[a] + float(place[a]) * to.step;
        out.low[a] = std::min(out.low[a], x), out.high[a] = std::max(out.high[a], x);
        const float e = to.speed_step * (a == 2 ? 2 : 1);
        speed[a] = e > 0 ? std::int32_t(std::clamp(std::lround((of[i].v[a] - to.middle[a]) / e), a == 2 ? -512l : -1024l, a == 2 ? 511l : 1023l)) : 0;
        out.fastest[a] = std::max(out.fastest[a], std::abs(to.middle[a] + float(speed[a]) * e));
      }
      std::memcpy(out.bytes.data() + h.places_at + 6 * at, place, 6);
      const std::uint32_t packed = std::uint32_t(speed[0] + 1024) | std::uint32_t(speed[1] + 1024) << 11 | std::uint32_t(speed[2] + 512) << 22;
      std::memcpy(out.bytes.data() + h.speeds_at + 4 * at, &packed, 4);
      const V3& m = of[i].n;
      const float sum = std::max(std::abs(m[0]) + std::abs(m[1]) + std::abs(m[2]), 1e-20f);
      float u = m[0] / sum, v = m[1] / sum;
      if (m[2] < 0) {
        const float w = (1 - std::abs(v)) * (u < 0 ? -1.f : 1.f);
        v = (1 - std::abs(u)) * (v < 0 ? -1.f : 1.f), u = w;
      }
      const std::int16_t bits[2] = {std::int16_t(std::lround(u * 32767)), std::int16_t(std::lround(v * 32767))};
      std::memcpy(out.bytes.data() + h.normals_at + 4 * at, bits, 4);
    }
  }
  for (std::size_t a = 0; a < 3; ++a) h.low[a] = out.low[a], h.high[a] = out.high[a];
  std::memcpy(out.bytes.data(), &h, sizeof h);
  return out;
}
/// `owns`: of each point where the pattern on it lies, three floats, or none.
Bytes faces_block(std::uint32_t points, const std::vector<std::uint32_t>& faces, const std::vector<float>& owns) {
  flatbuffers::FlatBufferBuilder fbb(4 * (faces.size() + owns.size()) + 256);
  const auto indices = fbb.CreateVector(faces);
  const flatbuffers::Offset<flatbuffers::Vector<float>> own = owns.empty() ? 0 : fbb.CreateVector(owns);
  schema::ShapeMeshBuilder b(fbb);
  b.add_points(points), b.add_indices(indices), b.add_bare(true);
  if (!owns.empty()) b.add_owns(own);
  fbb.Finish(b.Finish());
  Bytes out(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  out.resize((out.size() + 3) / 4 * 4);
  return out;
}

// ---- What it moves ---------------------------------------------------------------------------------------------------

std::array<double, 9> turning(const std::array<double, 4>& q) {
  const auto [w, x, y, z] = q;
  return {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x), 2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)};
}
std::array<double, 4> after(const std::array<double, 4>& a, const std::array<double, 4>& b) {
  return {a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3], a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2], a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1], a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0]};
}
std::array<double, 4> turn_by(const D3& w) {
  const double a = std::hypot(w[0], w[1], w[2]), s = a > 1e-9 ? std::sin(a / 2) / a : .5;
  return {std::cos(a / 2), w[0] * s, w[1] * s, w[2] * s};
}
/// Where one is that goes on as fast as it goes.
LiquidAfloat gone_on(LiquidAfloat a, double s) {
  for (std::size_t k = 0; k < 3; ++k) a.at[k] += s * a.v[k];
  a.turn = after(turn_by({a.w[0] * s, a.w[1] * s, a.w[2] * s}), a.turn);
  return a;
}
/// Where it is `u` of the way between two moments, so many seconds apart; it goes there as evenly as it can.
Where between(const LiquidAfloat& a, const LiquidAfloat& b, double u, double seconds) {
  Where o;
  if (a.there == 0 || b.there == 0) return o;
  D3 v, w, at;
  auto q = after(b.turn, {a.turn[0], -a.turn[1], -a.turn[2], -a.turn[3]});
  const double side = q[0] < 0 ? -1 : 1, l = std::hypot(q[1], q[2], q[3]), way = l > 1e-12 ? 2 * std::atan2(l, std::abs(q[0])) / l * side : 2 * side;
  for (std::size_t k = 0; k < 3; ++k) v[k] = (b.at[k] - a.at[k]) / seconds, w[k] = way * q[k + 1] / seconds, at[k] = a.at[k] + u * (b.at[k] - a.at[k]);
  const auto r = turning(after(turn_by({w[0] * u * seconds, w[1] * u * seconds, w[2] * u * seconds}), a.turn));
  o.scale = 1;
  for (std::size_t i = 0; i < 3; ++i) {
    double to = at[i], own = 0;
    for (std::size_t j = 0; j < 3; ++j) o.to[4 * i + j] = r[3 * i + j], o.own[4 * i + j] = r[3 * j + i], to -= r[3 * i + j] * a.middle[j], own -= r[3 * j + i] * at[j];
    o.to[4 * i + 3] = to, o.own[4 * i + 3] = own + a.middle[i];
  }
  o.rate = {0, -w[2], w[1], v[0] + w[2] * at[1] - w[1] * at[2], w[2], 0, -w[0], v[1] + w[0] * at[2] - w[2] * at[0], -w[1], w[0], 0, v[2] + w[1] * at[0] - w[0] * at[1]};
  return o;
}

// ---- On the card ----------------------------------------------------------------------------------------------------

using Pipe = std::shared_ptr<gpu::Pipeline>;
struct Kernels {
  Pipe mark, mark_up, sum_blocks, sum_tops, slots, beside, tally, cells, place, solid, links, open;  // bricks
  Pipe to_faces, faces, own, film, full, ask, rows, project, spread, along, move, apart;                   // flow
  Pipe coarse, relax, down, bottom, apply, all, drag, alone;                                         // solve
  Pipe carry, free, mend, take, said, give, into, calm, distance;                                       // skin
  Pipe thin, sink, lone, shape, count, points, sides, drops;                                                     // mesh
  Pipe sea, sea_faces, sea_skin, sea_fill, sea_top, foam_tell, foam;                                                 // of a part of a sea
  Pipe tie, tell, wet, pull;                                                                         // what it moves
  Pipe heap_near, heap_out, heap_corners, heap_solve, heap_apart, heap_move;                          // of what keeps its shape
};
Kernels kernels_on(gpu::Device& d, bool heap) {
  using namespace shaders;
  Kernels k;
  Pipelines make(d, "liquid");
  make(k.mark, liquid_bricks(), "lqMark"), make(k.mark_up, liquid_bricks(), "lqMarkUp"), make(k.sum_blocks, liquid_bricks(), "lqSumBlocks");
  make(k.sum_tops, liquid_bricks(), "lqSumTops"), make(k.slots, liquid_bricks(), "lqSlots"), make(k.beside, liquid_bricks(), "lqBeside");
  make(k.tally, liquid_bricks(), "lqTally"), make(k.cells, liquid_bricks(), "lqCells"), make(k.place, liquid_bricks(), "lqPlace");
  make(k.solid, liquid_bricks(), "lqSolid"), make(k.links, liquid_bricks(), "lqLinks"), make(k.open, liquid_bricks(), "lqOpen");
  make(k.lone, liquid_mesh(), "lqLone"), make(k.shape, liquid_mesh(), "lqShape"), make(k.count, liquid_mesh(), "lqCount"), make(k.points, liquid_mesh(), "lqPoints");
  make(k.sides, liquid_mesh(), "lqSides"), make(k.drops, liquid_mesh(), "lqDrops"), make(k.mend, liquid_skin(), "lqMend");
  if (heap) {
    make(k.pull, liquid_float(), "lqPull");
    make(k.heap_near, liquid_heap(), "lqHeapNear"), make(k.heap_out, liquid_heap(), "lqHeapOut"), make(k.heap_corners, liquid_heap(), "lqHeapCorners");
    make(k.heap_solve, liquid_heap(), "lqHeapSolve"), make(k.heap_apart, liquid_heap(), "lqHeapApart"), make(k.heap_move, liquid_heap(), "lqHeapMove");
    make.all();
    return k;
  }
  make(k.to_faces, liquid_flow(), "lqToFaces"), make(k.faces, liquid_flow(), "lqFaces"), make(k.own, liquid_flow(), "lqOwn"), make(k.film, liquid_flow(), "lqFilm");
  make(k.full, liquid_flow(), "lqFull"), make(k.ask, liquid_flow(), "lqAsk"), make(k.rows, liquid_flow(), "lqRows"), make(k.project, liquid_flow(), "lqProject");
  make(k.spread, liquid_flow(), "lqSpread"), make(k.along, liquid_flow(), "lqAlong"), make(k.move, liquid_flow(), "lqMove"), make(k.apart, liquid_flow(), "lqApart");
  make(k.coarse, liquid_solve(), "lqCoarse"), make(k.relax, liquid_solve(), "lqRelax"), make(k.down, liquid_solve(), "lqDown");
  make(k.bottom, liquid_solve(), "lqBottom"), make(k.apply, liquid_solve(), "lqApply"), make(k.all, liquid_solve(), "lqAll");
  make(k.drag, liquid_drag(), "lqDrag"), make(k.alone, liquid_drag(), "lqAlone");
  make(k.carry, liquid_skin(), "lqCarry"), make(k.free, liquid_skin(), "lqFree"), make(k.take, liquid_skin(), "lqTake");
  make(k.said, liquid_skin(), "lqSaid"), make(k.give, liquid_skin(), "lqGive"), make(k.into, liquid_skin(), "lqInto"), make(k.calm, liquid_skin(), "lqCalm"), make(k.distance, liquid_skin(), "lqDistance");
  make(k.thin, liquid_mesh(), "lqThin"), make(k.sink, liquid_mesh(), "lqSink");
  make(k.tie, liquid_float(), "lqTie"), make(k.tell, liquid_float(), "lqTell"), make(k.wet, liquid_float(), "lqWet"), make(k.pull, liquid_float(), "lqPull");
  make(k.sea, liquid_sea(), "lqSea"), make(k.sea_faces, liquid_sea(), "lqSeaFaces"), make(k.sea_skin, liquid_sea(), "lqSeaSkin"), make(k.sea_fill, liquid_sea(), "lqSeaFill"), make(k.sea_top, liquid_sea(), "lqSeaTop"), make(k.foam_tell, liquid_sea(), "lqFoamTell"), make(k.foam, liquid_sea(), "lqFoam");
  make.all();
  return k;
}

// The record's first pointers, in its order, and how large what they point at is.
enum Array : std::uint32_t { P0, P1, Phi0, Phi1, Bricks0, Bricks1, Table0, Table1, Far0, Far1, U0, U1, Known0, Known1, Pushes, Mass, Faces, Cells, Open, Wall, Solid, Own, D, A0, A1, A2, Z, Y, R, X, S, Q, W, Work,
                             First, Tally, Key, Sums, Tops, Dots, Num, Count, SaidOf, Give, Shut, Before, Points, Sides, Whose, Floats, Pulls, Tied, Turns, Poses, SeaOf, FoamOf, Grains0, Grains1, Stress, Moment, Touch, kArrays };
constexpr std::uint32_t kDepths = 8;  // at which each column of a sea says what it does: liquid_scene.slang's
struct Room {
  std::uint32_t particles = 0, flows = 0, pool = 0, table = 0;  // the first level's slots; those of all; places of all levels
  std::uint32_t points = 1000, sides = 1000;                    // of what is drawn; sides by twos
  bool thick = false;                                           // its parts drag on each other
  bool heap = false;                                            // it keeps its shape
  std::uint32_t floats = 0;                                     // things that it moves
  std::uint32_t columns = 0;                                    // of the sea about it
  std::uint32_t top = 0;                                        // and cells of the sheet that lies over its box
  std::uint32_t ties() const { return flows * floats; }  // each brick with each of them: none is left out
};
std::uint64_t words_of(std::uint32_t a, const Room& r) {
  const std::uint64_t f = r.flows, p = r.pool, n = r.particles, t = r.table;
  switch (a) {
    case P0: case P1: return n * 16;
    case Phi0: case Phi1: case Far0: case Far1: case Solid: case Work: return f * 512;
    case Bricks0: case Bricks1: return p * 32;
    case Table0: case Table1: return t;
    case U0: case U1: case Known1: case Mass: case Faces: case Open: case Wall: return f * 192;
    case Known0: return std::max<std::uint64_t>(f * 192, r.top);  // and how high the sheet over its box stands
    case Pushes: return std::max<std::uint64_t>(f * 192, 6ull * r.top);  // and what the foam is told, which few bricks under a wide box have no room for
    case Cells: case Own: case X: case S: case Q: case W: case Tally: return f * 64;
    case D: case A0: case A1: case A2: case Z: case Y: case R: return p * 64;
    case First: return f * 64 + 1;
    case Key: return n;
    case Sums: return std::max(t, f);
    case Tops: return kMostTops + 1;
    case Dots: return 3 * (f + 1100);
    case Num: return 16;
    case Count: return 32;
    case SaidOf: return f * 8;
    case Give: case Shut: return f;
    case Before: return r.thick ? f * 384 : 1;
    case Whose: return r.floats ? f * 192 : 1;
    case Floats: return std::max(r.floats, 1u) * sizeof(Afloat) / 4;
    case Pulls: return std::max(r.floats, 1u) * 48;
    case Tied: return std::max(r.ties(), 1u);
    case Turns: return 1;  // these are the card's own
    case Points: return std::uint64_t(r.points) * 12;
    case Sides: return std::uint64_t(r.sides) * 6;
    case SeaOf: return std::max<std::uint64_t>(r.columns, 1) * 5 * kDepths;
    case Grains0: case Grains1: return r.heap ? n * sizeof(Grain) / 4 : 1;
    case Stress: return r.heap ? f * 384 : 1;
    case Moment: return r.heap ? f * 512 : 1;
    case Touch: return r.heap ? f * 64 * 48 : 1;
    case FoamOf: return std::max<std::uint64_t>(r.top, 1) * 4;
    default: return std::uint64_t(kMostParts + 1) * 32 * sizeof(gas::Pose) / 4;
  }
}

/// Where the region lies, and which slots its levels' bricks have.
struct Layout {
  Place org{};
  std::array<std::array<std::uint32_t, 3>, 12> dims{};
  std::array<std::uint32_t, 12> level{}, start{};
  std::uint32_t levels = 0, flows = 0;
  std::uint32_t table() const { return level[levels]; }
};

struct Kept {
  char magic[16];
  std::uint32_t particles, flows;
  double fastest, bias;
  Place org, low, high;
  std::array<std::uint32_t, 3> dims;
  std::uint32_t taps;  // behind it a number for each: `way_`
  std::uint32_t floats;
  double lasted;
  Place box;
  std::uint32_t filled;
};
constexpr char kMagic[16] = "pld.liquid/6";  // and behind these of each thing that it moves two LiquidAfloat: `stood_`; and last the foam

template <class T>
std::span<const std::uint8_t> raw(const std::vector<T>& v) { return {reinterpret_cast<const std::uint8_t*>(v.data()), v.size() * sizeof(T)}; }

class LiquidSolver final : public LiquidPartner, public LiquidState {
 public:
  LiquidSolver(const Fixed& f, gpu::Device& d, LiquidGiven first) : f_(f), first_(std::move(first)), d_(d), k_(kernels_on(d, f.l.heap.is)), constant_(resident(d, f.constant, "a liquid's shapes")) {}
  ~LiquidSolver() override {
    card_.reset();
    constant_->retire();
  }

  void begin() override { given_ = {}, ready_ = begun_ = fresh_ = false, half_ = turn_ = 0, n_ = gone_ = 0, fastest_ = bias_ = 0, lain_.clear(), way_.assign(f_.l.taps.size(), 0), stood_.clear(), goes_.clear(), t_ = 0, box_ = {}, filled_ = 0; }

  bool step(std::span<const std::uint8_t> bytes, const Stop&) override {
    open(bytes, {});
    while (next() > 0) press({}), flow({});
    return true;
  }

  void open(std::span<const std::uint8_t> bytes, const std::vector<LiquidAfloat>& now_) override {
    LiquidGiven now = given_of(bytes);
    // Where something doesn't go on as it went, what hangs on the walls is made anew, as after a state that was kept.
    if (now.poses.size() != given_.poses.size() || !std::ranges::equal(now.poses, given_.poses, [](const GasPose& a, const GasPose& b) { return a.at0 == b.at1 && a.rate0 == b.rate1; })) ready_ = false;
    if (sea() && now.sea.size() == 2 && begun_ && first_cell(now.sea[0].at) != box_) begun_ = ready_ = false;  // it is elsewhere at once, where nothing is known of what was
    // Nor does the sea about it go on as it went where its current changes: the card has its columns as the last step ended.
    if (sea() && now.sea.size() == 2 && given_.sea.size() == 2 && now.sea[0] != given_.sea[1]) ready_ = false;
    given_ = std::move(now);
    whole(given_);
    if (now_.size() != f_.l.floats.size()) throw std::runtime_error("a liquid was told not where each thing is that it moves");
    if (goes_.empty()) lie(now_);
    const auto near = [](const auto& a, const auto& b) { return std::ranges::equal(a, b, [](double x, double y) { return std::abs(x - y) < 1e-5; }); };
    if (!std::ranges::equal(now_, goes_, [&](const LiquidAfloat& a, const LiquidAfloat& b) { return near(a.at, b.at) && near(a.turn, b.turn) && a.there == b.there; })) lie(now_), ready_ = false;  // it is elsewhere at once
    measures_ = {}, measures_.shortest = 1e9;
    stand();
    t_ = 0;
  }
  void lie(const std::vector<LiquidAfloat>& now) override { stood_ = goes_ = now, lasted_ = f_.l.step; }
  double next() override {
    const double T = f_.l.step;
    if (!(t_ < T * (1 - 1e-9))) return 0;
    const double left = T - t_, wall = fastest_wall(t_), fast = std::max(fastest_, fastest_flow());
    double want = heap() ? std::min(kLongest, kHeapStep * std::sqrt(h() / std::max(pull(), .1))) : kLongest;
    if (f_.l.tension > 0 && !heap()) want = std::min(want, kRipple * std::max(std::sqrt(f_.l.weight * h() * h() * h() / f_.l.tension), f_.l.thick * h() / f_.l.tension));
    for (int i = 0; i < 3; ++i) want = std::min(want, cfl() * h() / std::max(fast + pull() * want + wall, .05));
    dt_ = left / std::ceil(left / want - 1e-9);
    parts_ = std::clamp(std::uint32_t(std::ceil((fast + pull() * dt_ + wall) * dt_ / (kPart * h()))), 1u, kMostParts);
    return dt_;
  }
  std::vector<LiquidPushed> press(const std::vector<LiquidAfloat>& now) override {
    std::vector<LiquidPushed> out;
    for (const LiquidAfloat& a : now) out.push_back({a.v, a.w});
    if (n_ == 0 && !sea()) return out;
    stood_ = goes_ = now, lasted_ = dt_;
    for (LiquidAfloat& a : goes_) a = gone_on(a, dt_);
    pose(t_, dt_, parts_);
    if (n_ == 0) return out;  // its rim is filled about where things are
    heap() ? hold() : push_out();
    if (now.empty()) return out;
    std::vector<Afloat> to(now.size());
    back(Floats, 0, to.size() * sizeof(Afloat), reinterpret_cast<std::uint8_t*>(to.data()));
    for (std::size_t i = 0; i < to.size(); ++i)
      for (std::size_t a = 0; a < 3; ++a) out[i].v[a] = to[i].v[a], out[i].w[a] = to[i].w[a];
    return out;
  }
  void flow(const std::vector<LiquidAfloat>& then) override {
    goes_ = then;
    if (n_ == 0 && !sea()) {
      stood_ = then;
      if (const std::vector<Particle> come = pour(t_); !come.empty()) put(come, {}), fastest_ = fastest_flow(), again(t_ + dt_);
      t_ += dt_;
      return;
    }
    if (!then.empty()) pose(t_, dt_, parts_);
    if (!heap()) go_on();
    move(t_);
    if (gone_ == n_) {  // all of it is gone
      n_ = gone_ = 0, lay_.flows = 0, lay_.start = {};
      said_.clear();
    } else if (heap()) lie_down(parts_);
    else settle();
    t_ += dt_;
    if (sea() && !(t_ < f_.l.step * (1 - 1e-9))) foam();
    measures_.fastest = std::max(measures_.fastest, fastest_), measures_.shortest = std::min(measures_.shortest, dt_);
  }

  /// As how many drops one particle is drawn that flies alone: water holds together in drops of three millimetres and less, half through; what is thick doesn't part.
  std::uint32_t drops_in() const {
    if (ropes()) return 1;
    if (heap()) return f_.l.heap.pull > 0 ? 3 : 8;  // crumbs, or grains
    const double r = .33 * h() / .003;
    return std::uint32_t(std::clamp(std::ceil(r * r * r - .01), 1., 8.));
  }

  /// The surface that is in `work`, its points and its faces. `thin`: of a part of a sea what is thin alone, with the drops.
  void meshed(std::vector<Block>& out, bool thin) {
    const std::uint32_t f = lay_.flows, how = thin ? 1 : 0;
    run(k_.shape, {}, f * 8ull);
    run(k_.count, {.a = how}, f);
    std::vector<std::array<std::uint32_t, 4>> of(f);
    back(Known0, 0, std::uint64_t(f) * 16, reinterpret_cast<std::uint8_t*>(of.data()));
    std::uint32_t points = 0, sides = 0, drops = 0;
    for (auto& b : of) points += std::exchange(b[0], points), sides += std::exchange(b[1], sides), drops += std::exchange(b[2], drops);
    // A drop is a ball of 18 points and 32 faces, and what flies with it as smaller ones 6 and 8 each.
    const std::uint32_t in = drops_in(), all = points + (18 + 6 * (in - 1)) * drops, twos = sides + (16 + 4 * (in - 1)) * drops;
    if (all > room_.points || twos > room_.sides) {
      Room r = room_;
      r.points = std::max(r.points, all * 5 / 4), r.sides = std::max(r.sides, twos * 5 / 4);
      grow(r);
    }
    send(Known0, 0, raw(of));
    run(k_.points, {}, f * 8ull);
    run(k_.sides, {.a = how}, f);
    if (drops) run(k_.drops, {.a = points, .b = 2 * sides, .c = in}, f);
    std::vector<Point> dots(std::max<std::uint32_t>(all, 3));
    std::vector<std::uint32_t> faces(std::max<std::size_t>(std::size_t(twos) * 6, 3));
    if (all) back(Points, 0, std::uint64_t(all) * sizeof(Point), reinterpret_cast<std::uint8_t*>(dots.data()));
    if (twos) back(Sides, 0, std::uint64_t(twos) * 24, reinterpret_cast<std::uint8_t*>(faces.data()));
    if (!twos) {  // nothing is there: a face without a size
      for (Point& p : dots) p = {{0, 0, 0}, {0, 0, 1}, {0, 0, 0}, {0, 0, 0}};
      faces = {0, 1, 2};
    }
    Block sides_;
    out.push_back(points_block(dots));
    std::vector<float> owns;
    if (heap())
      for (const Point& p : dots) owns.insert(owns.end(), p.from.begin(), p.from.end());
    sides_.bytes = faces_block(std::uint32_t(dots.size()), faces, owns), sides_.low = out.back().low, sides_.high = out.back().high;
    out.push_back(std::move(sides_));
  }

  // Points and faces; of a part of a sea those of what is as dark as it is, then of what is thin and seen through, and how high it stands.
  std::vector<Block> samples() override {
    stand();
    use();
    drawn();
    std::vector<Block> out;
    if (!sea()) {
      meshed(out, false);
      return out;
    }
    const std::uint32_t f = lay_.flows;
    for (std::uint32_t a = 0; a < 4; ++a) run(k_.thin, {.a = a}, f);
    std::vector<Block> thin;
    meshed(thin, true);
    run(k_.sink, {}, f * 8ull);
    Bytes top = tops();  // of what is dark: the sea's own sheet goes over into that
    meshed(out, false);
    for (Block& b : thin) out.push_back(std::move(b));
    out.emplace_back().bytes = std::move(top);
    return out;
  }

  Bytes keep() override {
    stand();
    Kept head{};
    std::memcpy(head.magic, kMagic, sizeof kMagic);
    const std::uint32_t flows = lay_.flows;
    head.particles = n_, head.flows = flows, head.fastest = fastest_, head.bias = bias_, head.org = lay_.org, head.low = low_, head.high = high_, head.dims = lay_.dims[0], head.taps = std::uint32_t(way_.size());
    const std::uint64_t ways = way_.size() * sizeof(double);
    const std::uint64_t moves = goes_.size() * sizeof(LiquidAfloat);
    head.floats = std::uint32_t(goes_.size()), head.lasted = lasted_, head.box = box_, head.filled = filled_;
    Bytes out(sizeof head + ways + 2 * moves + std::uint64_t(n_) * 64 + std::uint64_t(flows) * (128 + 2048) + over() * 8 + grains(n_));
    std::memcpy(out.data(), &head, sizeof head);
    if (ways) std::memcpy(out.data() + sizeof head, way_.data(), ways);
    std::uint8_t* at = out.data() + sizeof head + ways;
    if (moves) std::memcpy(at, stood_.data(), moves), std::memcpy(at + moves, goes_.data(), moves), at += 2 * moves;
    at = back(P0 + turn_, 0, std::uint64_t(n_) * 64, at);
    at = back(Bricks0 + half_, 0, std::uint64_t(flows) * 128, at);
    at = back(Phi0 + half_, 0, std::uint64_t(flows) * 2048, at);
    if (sea()) back(FoamOf, foam_half_ * over() * 8, over() * 8, at);
    if (heap()) back(Grains0 + turn_, 0, grains(n_), at);
    return out;
  }
  void restore(std::span<const std::uint8_t> kept) override {
    Kept head{};
    if (kept.size() < sizeof head) throw std::runtime_error("no state of this liquid");
    std::memcpy(&head, kept.data(), sizeof head);
    if (std::memcmp(head.magic, kMagic, sizeof kMagic) != 0 || head.taps != f_.l.taps.size() || (head.floats && head.floats != f_.l.floats.size()) || kept.size() != sizeof head + head.taps * sizeof(double) + 2ull * head.floats * sizeof(LiquidAfloat) + std::uint64_t(head.particles) * 64 + std::uint64_t(head.flows) * (128 + 2048) + over() * 8 + grains(head.particles)) throw std::runtime_error("no state of this liquid");
    begin();
    n_ = head.particles, fastest_ = head.fastest, bias_ = head.bias, low_ = head.low, high_ = head.high, box_ = head.box, filled_ = head.filled, begun_ = true;
    lay_ = laid(head.org, head.dims);
    lay_.flows = head.flows;
    if (!way_.empty()) std::memcpy(way_.data(), kept.data() + sizeof head, way_.size() * sizeof(double));
    const std::uint8_t* at = kept.data() + sizeof head + way_.size() * sizeof(double);
    const std::uint64_t moves = head.floats * sizeof(LiquidAfloat);
    stood_.resize(head.floats), goes_.resize(head.floats), lasted_ = head.lasted;
    if (moves) std::memcpy(stood_.data(), at, moves), std::memcpy(goes_.data(), at + moves, moves), at += 2 * moves;
    std::vector<Brick> bricks(head.flows);
    std::memcpy(bricks.data(), at + std::uint64_t(n_) * 64, bricks.size() * sizeof(Brick));
    std::vector<std::uint32_t> marks(lay_.level[1], 0);
    for (const Brick& b : bricks) {
      std::uint64_t i = 0;
      for (std::size_t a = 3; a-- > 0;) i = i * lay_.dims[0][a] + std::uint32_t(b.at[a] - lay_.org[a]);
      if (i >= marks.size()) throw std::runtime_error("no state of this liquid");
      marks[i] = 1;
    }
    make_room({n_, std::max(head.flows * 5 / 4, 2048u), std::max(head.flows * 3 / 2, 3072u), lay_.table() * 5 / 4, room_.points, room_.sides}, false);
    send(P0, 0, {at, std::uint64_t(n_) * 64});
    slots([&] { send(Table0, 0, raw(marks)); });  // again where there was too little room
    if (lay_.flows != head.flows) throw std::runtime_error("no state of this liquid");
    at += std::uint64_t(n_) * 64 + bricks.size() * sizeof(Brick);
    send(Phi0, 0, {at, std::uint64_t(head.flows) * 2048});
    foam_half_ = 0, foam_box_ = box_;
    if (sea()) send(FoamOf, 0, {at + std::uint64_t(head.flows) * 2048, over() * 8});
    if (heap()) send(Grains0, 0, {at + std::uint64_t(head.flows) * 2048, grains(n_)});
  }
  Measures measures() const override { return measures_; }

  // Of each cell of its box how high the water stands there, how much of it foam covers, and how young that is.
  Bytes tops() {
    const std::uint64_t n = std::uint64_t(f_.box[0]) * std::uint64_t(f_.box[1]);
    run(k_.sea_top, {}, by64(n));
    std::vector<float> high(n);
    back(Known0, 0, n * 4, reinterpret_cast<std::uint8_t*>(high.data()));
    std::vector<float> all(3 * n), foam(2 * n);
    back(FoamOf, foam_half_ * n * 8, n * 8, reinterpret_cast<std::uint8_t*>(foam.data()));
    for (std::size_t i = 0; i < n; ++i) all[3 * i] = high[i], all[3 * i + 1] = foam[2 * i], all[3 * i + 2] = foam[2 * i + 1];
    flatbuffers::FlatBufferBuilder fbb(12 * n + 256);
    fbb.ForceDefaults(true);
    const auto singles = fbb.CreateVector(all);
    schema::ColumnDataBuilder b(fbb);
    b.add_singles(singles);
    fbb.Finish(b.Finish());
    return Bytes(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  }

  LiquidSeen seen() override {
    LiquidSeen o;
    stand();
    const std::uint32_t f = lay_.flows;
    use();
    drawn();
    std::vector<Brick> bricks(f);
    back(Bricks0 + half_, 0, std::uint64_t(f) * sizeof(Brick), reinterpret_cast<std::uint8_t*>(bricks.data()));
    for (const Brick& b : bricks) o.bricks.push_back({b.at[0], b.at[1], b.at[2]});
    o.far.resize(std::size_t(f) * 512);
    back(Work, 0, o.far.size() * 4, reinterpret_cast<std::uint8_t*>(o.far.data()));
    std::vector<Particle> p(n_);
    back(P0 + turn_, 0, std::uint64_t(n_) * 64, reinterpret_cast<std::uint8_t*>(p.data()));
    for (const Particle& q : p) o.particles.push_back(q.x), o.speeds.push_back(q.v), o.flying += q.free;
    for (const Said& s : said_) o.litres += s.full / 4096. * std::pow(h(), 3) * 1e3;
    if (heap()) o.litres = n_ / 8. * std::pow(h(), 3) * 1e3;
    return o;
  }

 private:
  void whole(const LiquidGiven& g) const {
    if (g.poses.size() != f_.from) throw std::runtime_error("a liquid's step was given not a pose for each shape");
    if (g.flows.size() != f_.l.taps.size()) throw std::runtime_error("a liquid's step was given not a flow for each tap");
    if (g.sea.size() != (sea() ? 2u : 0u)) throw std::runtime_error("a liquid's step was given not how the sea about it goes");
  }
  // So that there is a state on the card: as it begins, or as it was kept.
  void stand() {
    if (given_.poses.empty() && given_.flows.empty() && given_.sea.empty()) given_ = first_;
    whole(given_);
    if (!begun_) start();
    if (!ready_ && n_ > 0) again();
  }
  // The surface as it is drawn, into `work`.
  void drawn() {
    if (heap()) {  // no surface is kept: what is drawn is a skin about its particles
      run(k_.links, {.a = parts_, .b = 3, .c = 8}, std::uint64_t(lay_.flows) * 8);
      clear(Phi0 + half_, std::uint64_t(lay_.flows) * 512, std::bit_cast<std::uint32_t>(float(3 * h()))), clear(Tally, lay_.flows, 1);
    }
    run(k_.lone, {}, by64(n_));
    run(k_.mend, {.b = 1}, lay_.flows);
  }
  double h() const { return f_.l.cell; }
  bool sea() const { return f_.box[0] > 0; }
  bool heap() const { return f_.l.heap.is; }
  std::uint64_t grains(std::uint64_t n) const { return heap() ? n * sizeof(Grain) : 0; }
  bool ropes() const { return !heap() && f_.l.thick > f_.l.weight * h(); }  // liquid_scene.slang's
  double cfl() const { return heap() ? kHeapCfl : ropes() ? kCflThick : kCfl; }
  double sheet() const { return .3 * h(); }
  double pull() const { return std::abs(given_.gravity); }  // whichever way
  double reach() const { return (fastest_ * 1.5 + pull() * dt_ + .1) * dt_ / h() + 2 * cfl(); }  // cells that what is there may be beyond its bounds after a step

  // ---- What the card is told -----------------------------------------------------------------------------------------
  void run(const Pipe& k, Push p, std::uint64_t n, bool turns = false) {
    if (n == 0) return;
    card_->run(k, p, {std::uint32_t(std::min<std::uint64_t>(n, kAcross)), -1, std::uint32_t((n + kAcross - 1) / kAcross)}, turns);
    work_ += n;
    if (card_->full() || work_ > 400000) flush();
  }
  static std::uint64_t by64(std::uint64_t n) { return (n + 63) / 64; }
  // From here on what is run reads the record as it is now.
  void use() {
    if (scenes_.size() == kScenes) flush();
    scenes_.push_back(scene());
    card_->of({(scenes_.size() - 1) * kStride});
  }
  void flush() {
    card_->flush();
    work_ = 0;
    if (scenes_.size() > 1) scenes_.erase(scenes_.begin(), scenes_.end() - 1);
    card_->of({0});
  }
  Bytes finish() {
    Bytes b = card_->finish();
    work_ = 0;
    if (scenes_.size() > 1) scenes_.erase(scenes_.begin(), scenes_.end() - 1);
    card_->of({0});
    return b;
  }
  Scene scene() const {
    Scene s{};
    for (std::size_t a = 0; a < 3; ++a) (half_ ? s.org1 : s.org0)[a] = lay_.org[a], (half_ ? s.org0 : s.org1)[a] = was_.org[a], s.wide[a] = was_.dims[0][a];
    for (std::size_t l = 0; l < 12; ++l) {
      s.level[l] = lay_.level[l], s.start[l] = lay_.start[l];
      for (std::size_t a = 0; a < 3; ++a) s.dims[3 * l + a] = lay_.dims[l][a];
    }
    s.half = half_, s.levels = lay_.levels, s.particles = n_, s.most = room_.particles, s.pool = room_.pool, s.flows = lay_.flows, s.was = was_.flows;
    s.shape_n = std::uint32_t(f_.shapes.size()), s.solids = f_.solids, s.steps = parts_;
    s.h = float(h()), s.dt = float(dt_), s.sheet = float(sheet()), s.ppc = 8;
    const double fast = 1.5 * fastest_ + pull() * dt_ + .1;
    s.to_int = float(kOne / fast), s.to_speed = float(fast);
    s.gravity = float(given_.gravity), s.middle = float(.5 * (low_[2] + high_[2]) * h()), s.sigma = float(f_.l.tension / f_.l.weight), s.wets = float(f_.l.wets), s.drag = float(f_.l.thick / f_.l.weight), s.dense = float(ropes() ? kDenseThick : kDense), s.cfl = float(cfl()), s.turn = turn_, s.low = least_, s.high = most_;
    s.float_n = std::uint32_t(f_.l.floats.size()), s.floating = f_.floating, s.skin_n = f_.skin;
    for (std::uint32_t k = 0; k < 32; ++k) s.which[k] = k >= f_.from && k < f_.shapes.size() ? k - f_.from : kNone;
    if (const LiquidHeap& p = f_.l.heap; p.is) {
      s.heap = 1, s.friction = float(p.friction), s.cohesion = float(p.cohesion / f_.l.weight), s.pull = float(p.pull / f_.l.weight), s.cap = p.cap > 0 ? float(p.cap / f_.l.weight) : 1e9f;
      s.hard = float(p.hard), s.brittle = float(p.brittle), s.wall_friction = float(p.wall_friction), s.clings = float(p.clings), s.close = float(kClose), s.crowd = float(kCrowd), s.lies = float(kLies * std::sqrt(pull() * h()));
    }
    if (sea()) {
      const LiquidSea& of = f_.l.sea;
      const double deep = (of.level / h() - box_[2]) * h();
      s.seas = 1, s.wave_n = std::uint32_t(of.waves.size()), s.ring = ring_, s.ring_low = ring_low_;
      const double ease = std::max(kEase * std::min(f_.box[0], f_.box[1]), 6.);  // cells
      for (std::size_t a = 0; a < 3; ++a) s.box0[a] = box_[a], s.box1[a] = box_[a] + f_.box[a];
      for (std::size_t a = 0; a < 2; ++a) {
        const std::int32_t in = std::int32_t(kRing + std::ceil(ease / 2));
        s.seen0[a] = s.box0[a] + in, s.seen1[a] = s.box1[a] - in, s.sea_org[a] = org_of(a), s.sea_wide[a] = columns(a);
        s.drift[a] = float(sea_.drift[a]), s.drift_by[a] = float(sea_.drift_by[a]);
      }
      s.stands = float(of.level), s.sea_deep = float(std::min(of.depth, 1e6)), s.reach_down = float(1.2 * deep + 4 * h());
      s.ease = float(ease * h()), s.ease_low = float(std::max(kEase * deep, 4 * h())), s.back = float(4 * std::sqrt(std::max(pull(), .1) / (ease * h())));
      for (std::size_t i = 0; i < 12; ++i) s.amount[i] = float(sea_.amount[i]), s.seconds[i] = float(sea_.seconds[i]);
    }
    return s;
  }
  void send(std::uint32_t array, std::uint64_t at, std::span<const std::uint8_t> bytes) {
    if (!bytes.empty()) card_->write(at_[array] + at, bytes);
  }
  void clear(std::uint32_t array, std::uint64_t words, std::uint32_t with = 0) {
    if (words) card_->fill(at_[array], words * 4, with);
  }
  std::uint8_t* back(std::uint32_t array, std::uint64_t at, std::uint64_t bytes, std::uint8_t* to) {
    for (std::uint64_t i = 0; i < bytes; i += kChunk) {
      const std::uint64_t n = std::min(kChunk, bytes - i);
      card_->read(at_[array] + at + i, n);
      const Bytes b = finish();
      std::memcpy(to, b.data(), n), to += n;
    }
    return to;
  }

  // Room for so much. What was there goes over through this machine's memory: it happens seldom.
  void make_room(Room r, bool keeps = true) {
    r.thick = f_.l.thick > 0, r.heap = heap(), r.floats = std::uint32_t(f_.l.floats.size()), r.columns = sea() ? columns(0) * columns(1) : 0, r.top = std::uint32_t(over());
    if (r.pool > f_.l.bricks * 2) throw std::runtime_error("the liquid is spread over more than " + std::to_string(f_.l.bricks) + " bricks of 64 cells: make its cells longer, or take less of it");
    std::vector<Bytes> old(kArrays);
    if (card_ && keeps)
      for (std::uint32_t a = 0; a < kArrays; ++a) {
        old[a].resize(words_of(a, room_) * 4);
        back(a, 0, old[a].size(), old[a].data());
      }
    card_.reset(), scenes_.clear();
    room_ = r;
    std::uint64_t all = 0;
    for (std::uint32_t a = 0; a < kArrays; ++a) at_[a] = all, all += (words_of(a, r) * 4 + 255) / 256 * 256;
    Card::Sizes s;
    s.state = all, s.record = kScenes * kStride, s.back = s.from = kChunk, s.at_once = 1024;
    card_ = std::make_unique<Card>(d_, s, constant_);
    card_->record = [this](std::span<std::byte> to, const Card::Places& p) {
      for (std::size_t i = 0; i < scenes_.size(); ++i) {
        Scene s = scenes_[i];
        std::array<std::uint64_t, kArrays> at;
        for (std::uint32_t a = 0; a < kArrays; ++a) at[a] = p.state + at_[a];
        std::memcpy(&s, at.data(), sizeof at);
        s.turns = p.turns, s.skin = p.constant + f_.at_skin, s.waves = p.constant + f_.at_waves, s.shapes = p.constant + f_.at_shapes, s.grids = p.constant + f_.at_grids, s.out = p.back;
        std::memcpy(to.data() + i * kStride, &s, sizeof s);
      }
    };
    for (std::uint32_t a = 0; a < kArrays; ++a) send(a, 0, old[a]);
    use();
  }

  // ---- What each step is given ---------------------------------------------------------------------------------------
  void pose(double t, double dt, std::uint32_t parts) {
    const std::size_t shapes = f_.shapes.size();
    std::vector<gas::Pose> poses((parts + 1) * std::max<std::size_t>(shapes, 1));
    for (std::uint32_t i = 0; i <= parts; ++i)
      for (std::size_t k = 0; k < shapes; ++k) {
        // Its ends are the bits that the step before ended with, or the next begins with.
        const double at = i == 0 ? t / f_.l.step : std::min((t + dt * i / parts) / f_.l.step, 1.);
        const Where w = k < f_.from ? gas::where(given_.poses[k], at > 1 - 1e-9 ? 1 : at, f_.l.step) : between(stood_[k - f_.from], goes_[k - f_.from], parts ? double(i) / parts : 1, lasted_);
        gas::Pose& p = poses[i * shapes + k];
        if (w.scale == 0) {
          p = {}, p.scale = 1, p.own[3] = p.own[7] = p.own[11] = 1e6f;
          continue;
        }
        for (std::size_t j = 0; j < 12; ++j) p.own[j] = float(w.own[j]), p.rate[j] = float(w.rate[j]);
        p.scale = float(w.scale), p.none = 0;
      }
    parts_ = parts, dt_ = dt;
    beyond(t);
    send(Poses, 0, raw(poses));
    use();
  }
  // A shape's eight corners in the scene.
  std::array<D3, 8> corners(std::uint32_t k, const Where& w) const {
    std::array<D3, 8> x;
    const auto& b = f_.boxes[k];
    for (std::size_t c = 0; c < 8; ++c) x[c] = gas::rows(w.to, {b[c & 1][0], b[c >> 1 & 1][1], b[c >> 2 & 1][2]});
    return x;
  }
  void beyond(double t) {
    D3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
    for (std::uint32_t k = 0; k < f_.shapes.size(); ++k) {
      const Where w = k < f_.from ? gas::where(given_.poses[k], std::min(t / f_.l.step, 1.), f_.l.step) : between(stood_[k - f_.from], goes_[k - f_.from], 0, lasted_);
      if (w.scale == 0) continue;
      for (const D3& x : corners(k, w))
        for (std::size_t a = 0; a < 3; ++a) lo[a] = std::min(lo[a], x[a]), hi[a] = std::max(hi[a], x[a]);
    }
    for (std::size_t a = 0; a < 3 && sea(); ++a) lo[a] = std::min(lo[a], box_[a] * h()), hi[a] = std::max(hi[a], (box_[a] + f_.box[a]) * h());
    for (const LiquidFlow& f : given_.flows)
      for (std::size_t a = 0; a < 3; ++a) lo[a] = std::min<double>(lo[a], f.pose.at0[4 * a + 3]), hi[a] = std::max<double>(hi[a], f.pose.at0[4 * a + 3]);
    const double wide = std::max(kBeyond, 2 * std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]}));
    for (std::size_t a = 0; a < 3; ++a) least_[a] = float(lo[a] > hi[a] ? -1e9 : lo[a] - wide), most_[a] = float(lo[a] > hi[a] ? 1e9 : hi[a] + wide);
  }
  // Of the things near the liquid the fastest place, now and a while on.
  double fastest_wall(double t) const {
    double most = 0;
    for (const std::uint32_t k : f_.l.bodies)
      for (const double s : {t, std::min(t + kLongest, f_.l.step)}) {
        const Where w = k < f_.from ? gas::where(given_.poses[k], s / f_.l.step, f_.l.step) : between(goes_[k - f_.from], gone_on(goes_[k - f_.from], kLongest), 0, kLongest);
        if (w.scale == 0) continue;
        const std::array<D3, 8> x = corners(k, w);
        D3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
        for (const D3& c : x)
          for (std::size_t a = 0; a < 3; ++a) lo[a] = std::min(lo[a], c[a]), hi[a] = std::max(hi[a], c[a]);
        bool near = true;
        for (std::size_t a = 0; a < 3; ++a) near = near && lo[a] < (high_[a] + 8) * h() && hi[a] > (low_[a] - 8) * h();
        if (!near) continue;
        // No corner is faster than it is within what the liquid's own box holds of it: a floor that turns far away is no hurry.
        for (const D3& c : x) {
          D3 y;
          for (std::size_t a = 0; a < 3; ++a) y[a] = std::clamp(c[a], (low_[a] - 8) * h(), (high_[a] + 8) * h());
          const D3 v = gas::rows(w.rate, y);
          most = std::max(most, std::hypot(v[0], v[1], v[2]));
        }
      }
    return most;
  }

  // ---- Bricks --------------------------------------------------------------------------------------------------------
  Layout laid(const Place& org, const std::array<std::uint32_t, 3>& dims) const {
    Layout y;
    y.org = org, y.dims[0] = dims;
    std::uint64_t at = 0;
    for (std::uint32_t l = 0;; ++l) {
      if (l >= kLevels) throw std::runtime_error("the liquid is spread too far for its cells of " + std::to_string(h()) + " m: make them longer");
      y.level[l] = std::uint32_t(at);
      std::uint64_t n = 1;
      for (std::size_t a = 0; a < 3; ++a) n *= y.dims[l][a];
      at += n;
      if (at > kMostTable) throw std::runtime_error("the liquid is spread too far for its cells of " + std::to_string(h()) + " m: make them longer, or put something below it that it falls onto");
      if (n == 1 && l > 0) {
        y.levels = l + 1, y.level[l + 1] = std::uint32_t(at);
        return y;
      }
      for (std::size_t a = 0; a < 3; ++a) y.dims[l + 1][a] = (y.dims[l][a] + 1) / 2;
    }
  }
  // About all that is between two cells, and so many more.
  Layout about(Place low, Place high, double more) const {
    for (std::size_t a = 0; a < 3 && sea(); ++a) low[a] = std::min(low[a], box_[a]), high[a] = std::max(high[a], box_[a] + f_.box[a]);
    Place org;
    std::array<std::uint32_t, 3> dims;
    const std::int32_t by = std::int32_t(std::ceil(more)) + 3;
    for (std::size_t a = 0; a < 3; ++a) org[a] = (low[a] - by) >> 2, dims[a] = std::uint32_t(((high[a] + by) >> 2) - org[a] + 1);
    return laid(org, dims);
  }
  // Whether the region goes a brick beyond all particles that there are.
  bool holds() const {
    if (n_ == 0 || gone_ == n_) return true;
    for (std::size_t a = 0; a < 3; ++a)
      if ((low_[a] >> 2) <= lay_.org[a] || (high_[a] >> 2) >= lay_.org[a] + std::int32_t(lay_.dims[0][a]) - 1) return false;
    return true;
  }
  void sum(std::uint32_t what, std::uint32_t n) {
    run(k_.sum_blocks, {.a = what, .b = n}, (n + 1023) / 1024);
    run(k_.sum_tops, {.a = what, .b = n}, 1);
  }
  // Of the marks on the first level's places: the others', and every brick's slot. Makes room where there is too little.
  template <class F>
  void slots(F mark) {
    for (;;) {
      if (lay_.table() > room_.table) {
        Room r = room_;
        r.table = lay_.table() * 3 / 2;
        grow(r);
      }
      use();
      mark();
      const auto places = [&](std::uint32_t l) { return lay_.level[l + 1] - lay_.level[l]; };
      for (std::uint32_t l = 1; l < lay_.levels; ++l) run(k_.mark_up, {.a = l}, by64(places(l)));
      sum(0, lay_.table());
      run(k_.slots, {.b = lay_.table()}, by64(lay_.table()));
      card_->read(at_[Count], 128);
      const Bytes b = finish();
      std::array<std::uint32_t, 32> count;
      std::memcpy(count.data(), b.data(), 128);
      told(count);
      if (!holds()) {  // something went further than was reckoned with: the region is laid about all of it
        lay_ = about(low_, high_, 2 * cfl());
        continue;
      }
      for (std::uint32_t l = 0; l < 12; ++l) lay_.start[l] = count[8 + std::min(l, lay_.levels)];
      lay_.flows = lay_.start[1];
      const std::uint32_t all = lay_.start[lay_.levels];
      if (lay_.flows <= room_.flows && all <= room_.pool) break;
      Room r = room_;
      r.flows = std::max(r.flows, lay_.flows * 3 / 2), r.pool = std::max(r.pool, all * 3 / 2);
      grow(r);
    }
    use();
    for (std::uint32_t l = 0; l < lay_.levels; ++l) run(k_.beside, {.a = l, .b = parts_}, by64(lay_.start[l + 1] - lay_.start[l]));
  }
  void slots() { slots([] {}); }
  void grow(const Room& r) {
    const Layout now = lay_;
    make_room(r);
    lay_ = now;
  }
  void mark() {
    clear(Table0 + half_, lay_.table());
    run(k_.mark, {}, by64(n_));
  }
  void told(const std::array<std::uint32_t, 32>& c) {
    if (!moved_) return;
    moved_ = false;
    if (c[7] != 0) {
      std::string where;
      std::vector<Particle> p(n_);
      back(P0 + turn_, 0, std::uint64_t(n_) * 64, reinterpret_cast<std::uint8_t*>(p.data()));
      if (const auto it = std::ranges::find_if(p, [](const Particle& q) { return q.free > 2.5f; }); it != p.end()) where = std::format(" near ({:.3f}, {:.3f}, {:.3f})", it->x[0], it->x[1], it->x[2]);
      throw std::runtime_error("the liquid is no longer one: " + std::to_string(c[7]) + " of its particles went astray" + where);
    }
    float fast;
    std::memcpy(&fast, &c[0], 4);
    fastest_ = came_ ? std::max<double>(fast, fastest_flow()) : fast;
    gone_ = c[21];
    if (gone_ + came_ < n_ && c[1] != ~0u)
      for (std::size_t a = 0; a < 3; ++a) {
        low_[a] = std::int32_t(c[1 + a] - (1u << 30)), high_[a] = std::int32_t(c[4 + a] - (1u << 30));
        if (came_) low_[a] = std::min(low_[a], came_low_[a]), high_[a] = std::max(high_[a], came_high_[a]);
      }
    else if (came_) low_ = came_low_, high_ = came_high_;
    came_ = 0;
  }
  // The particles in the order of their cells.
  void order() {
    clear(Tally, std::uint64_t(lay_.flows) * 64);
    run(k_.tally, {}, by64(n_));
    run(k_.cells, {.a = 0}, lay_.flows);
    sum(1, lay_.flows);
    run(k_.cells, {.a = 1}, lay_.flows);
    run(k_.place, {}, by64(n_));
    n_ -= std::exchange(gone_, 0), turn_ ^= 1;
    use();
  }
  // Where the walls are, at the step's part `when`.
  void walls(std::uint32_t when) {
    const std::uint32_t f = lay_.flows;
    run(k_.solid, {.a = when}, f * 8ull);
    run(k_.links, {.a = when, .b = 3, .c = 8}, std::uint64_t(f) * 8);
    for (const std::uint32_t g : {0u, 1u, 2u, 4u}) run(k_.links, {.a = when, .b = g, .c = 1}, f);
    run(k_.open, {.a = when}, std::uint64_t(f) * 3);
  }
  void into_walls(std::uint32_t when) {
    run(k_.into, {.a = when}, lay_.flows * 8ull);
    run(k_.take, {}, std::uint64_t(lay_.flows) * 8);
  }

  // ---- The solve -----------------------------------------------------------------------------------------------------
  std::uint32_t bricks_on(std::uint32_t l) const { return lay_.start[l + 1] - lay_.start[l]; }
  void all(std::uint32_t what) {
    const std::uint32_t f = lay_.flows, blocks = (f + 8191) / 8192;
    if (blocks <= 1) return run(k_.all, {.a = what, .b = f, .c = 0, .d = kNone}, 1);
    run(k_.all, {.a = what, .b = f, .c = 0, .d = room_.flows}, blocks);
    run(k_.all, {.a = what, .b = blocks, .c = room_.flows, .d = kNone}, 1);
  }
  // Rounds until the card says that little enough is left: `likely` at once, then a few more.
  template <class F>
  std::uint32_t rounds(std::uint32_t likely, std::uint32_t more, F round) {
    card_->fill(at_[Num] + 24, 4, 0);  // not done
    for (std::uint32_t done = 0, now = likely;; now = std::min(more, kMostRounds + 1 - done)) {
      for (std::uint32_t i = 0; i < now; ++i) round(done + i);
      done += now;
      card_->read(at_[Num], 64);
      const Bytes b = finish();
      std::array<float, 16> num;
      std::memcpy(num.data(), b.data(), 64);
      if (num[6] == 0 && done <= kMostRounds) continue;
      left_ = num[5] > 0 ? num[4] / num[5] : 0;
      return std::uint32_t(num[7]);
    }
  }
  // Which of a step's solves this is, 0 to kTurns - 1 or behind them the one of those that crowd; `last`: no other turn follows, that puts right what this one leaves.
  void solve(std::uint32_t turn, bool last) {
    const bool goes_on = turn > 0 && turn < kTurns;
    const std::uint32_t f = lay_.flows;
    std::uint32_t top = 0;  // the first level that one group does all of
    while (bricks_on(top) > 8) ++top;
    if (!goes_on) {  // the equations are the same in every turn
      if (top > 0)
        for (const std::uint32_t a : {D, A0, A1, A2}) card_->fill(at_[a] + std::uint64_t(f) * 256, std::uint64_t(lay_.start[top + 1] - f) * 256, 0);
      for (std::uint32_t l = 0; l < top; ++l) run(k_.coarse, {.a = l}, bricks_on(l));
    }
    rounds_ = rounds(likely_[turn], 3, [&](std::uint32_t i) {
      for (std::uint32_t l = 0; l < top; ++l) run(k_.relax, {.a = l, .b = 0, .c = l == 0 && i > 0}, bricks_on(l)), run(k_.down, {.a = l}, bricks_on(l));
      run(k_.bottom, {.a = top, .c = top == 0 && i > 0}, 1);
      for (std::uint32_t l = top; l-- > 0;) run(k_.relax, {.a = l, .b = 1}, bricks_on(l));
      const bool moves = !stood_.empty() && turn < kTurns;  // what crowds goes apart about things that stand
      if (moves) tell(0);
      run(k_.apply, {.a = turn, .b = moves}, f), all(i > 0 ? 1 : (goes_on ? 5 : 0) + (last ? 0 : 8));
    });
    likely_[turn] = std::clamp(rounds_ + 1, 3u, 30u);
    measures_.touching = std::max(measures_.touching, rounds_);
  }
  // Of what it moves, how the liquid presses on each: `what` as lqTell and lqPull have it.
  void tell(std::uint32_t what) {
    card_->run(k_.tell, Push{.a = what}, {.turns = 0}), work_ += 64;
    run(k_.pull, {.a = what}, (stood_.size() + 31) / 32);
  }
  // What it moves as the step begins, and what the liquid's weight does to that.
  void lift() {
    const std::uint32_t f = lay_.flows, n = std::uint32_t(stood_.size());
    stands_so();
    card_->fill(at_[Count] + 96, 4, 0);
    run(k_.tie, {.a = 0, .b = room_.ties()}, by64(f));
    run(k_.tie, {.a = 1, .b = room_.ties()}, 1, true);
    run(k_.wet, {}, f_.skin / 64);
    run(k_.pull, {.a = 3}, (n + 31) / 32);
    tell(1);
  }
  void stands_so() {
    const std::uint32_t n = std::uint32_t(stood_.size());
    std::vector<Afloat> to(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      const LiquidAfloat& a = stood_[i];
      const auto r = turning(a.turn);
      Afloat& o = to[i];
      const double much = f_.l.weight * h() * h() * h();
      for (std::size_t k = 0; k < 3; ++k) o.at[k] = float(a.at[k]), o.v[k] = float(a.v[k]), o.w[k] = float(a.w[k]), o.mid[k] = float(a.middle[k]);
      for (std::size_t k = 0; k < 9; ++k) o.turns[k] = float(much * a.whirl[k]), o.own[k] = float(r[k]);
      o.share = float(much * a.light), o.dv = o.dw = {}, o.rest = 0;
    }
    send(Floats, 0, raw(to));
    clear(Pulls, std::uint64_t(n) * 48);
  }
  void drag(std::uint32_t turn, bool last) {
    const std::uint32_t f = lay_.flows;
    run(k_.drag, {.a = 0}, f);
    const std::uint32_t n = rounds(dragged_[turn], 4, [&](std::uint32_t i) {
      run(k_.alone, {.b = std::uint32_t(i > 0)}, f), run(k_.drag, {.a = 1}, f), all(i > 0 ? 1 : (turn > 0 ? 6 : 4) + (last ? 0 : 8));
    });
    dragged_[turn] = std::clamp(n + 1, 3u, 60u);
  }

  // ---- A step --------------------------------------------------------------------------------------------------------
  // Each pool gets what it lacks; then the speeds that let nothing flow into or out of a cell.
  void push_out() {
    const std::uint32_t f = lay_.flows;
    pools();
    run(k_.give, {}, f * 8ull);
    into_walls(0);
    run(k_.calm, {.a = 0}, f * 8ull), run(k_.calm, {.a = 1, .b = std::bit_cast<std::uint32_t>(float(std::min(kCalmest, dt_ / kCalms)))}, f * 8ull);
    run(k_.distance, {.a = 0}, f * 8ull);
    for (std::uint32_t i = 0; i < kRounds; ++i) run(k_.distance, {.a = i % 2 == 0 ? 2u : 1u}, f * 8ull);
    run(k_.own, {.a = 0}, f);
    clear(Pushes, std::uint64_t(f) * 192), clear(Mass, std::uint64_t(f) * 192);
    run(k_.to_faces, {.a = 0}, f);
    run(k_.faces, {}, std::uint64_t(f) * 3);
    if (sea()) run(k_.sea_faces, {}, std::uint64_t(f) * 3);
    run(k_.film, {}, std::uint64_t(f) * 3);
    // A thick one's drag and the pressure are found in turns, each with what the other left: apart, a rope of honey wouldn't coil.
    const double thick = dt_ * f_.l.thick / (f_.l.weight * h() * h());
    if (!stood_.empty()) lift();
    const std::uint32_t turns = thick > kThick ? kTurns : 1;
    if (thick > kLeast) run(k_.full, {}, f), run(k_.ask, {.a = 0}, f);
    for (std::uint32_t i = 0; i < turns; ++i) {
      if (thick > kLeast) run(k_.ask, {.a = 1, .b = i}, f), drag(i, i + 1 == turns);
      run(k_.rows, {.a = 0, .b = i}, f);
      solve(i, i + 1 == turns);
      run(k_.project, {.a = 0, .b = i}, std::uint64_t(f) * 3);
      if (!stood_.empty()) tell(2);
      if (i + 1 < turns) run(k_.ask, {.a = 2}, f);
    }
  }
  // What keeps its shape: the stresses that hold at the step's end, brick by brick, and the speeds that they leave.
  void hold() {
    const std::uint32_t f = lay_.flows, moves = std::uint32_t(stood_.size());
    if (moves) stands_so(), clear(Tied, 8ull * moves);
    if (f_.solids) run(k_.heap_near, {}, by64(n_));
    clear(Pushes, std::uint64_t(f) * 192), clear(Mass, std::uint64_t(f) * 64);
    run(k_.heap_out, {}, f);
    run(k_.heap_corners, {}, f);
    for (std::uint32_t i = 0; i < kHeapRounds; ++i)
      for (std::uint32_t colour = 0; colour < 8; ++colour) {
        run(k_.heap_solve, {.a = colour, .b = i, .c = kHeapSweeps}, f);
        if (moves) run(k_.pull, {.a = 2}, (moves + 31) / 32);  // and what they push goes as they say
      }
    for (std::uint32_t i = 0; i < kApartRounds; ++i)
      for (std::uint32_t colour = 0; colour < 8; ++colour) run(k_.heap_apart, {.a = colour}, f);
    measures_.touching = kHeapRounds;
  }
  // In the order of its cells, and how far the walls are.
  void lie_down(std::uint32_t when) {
    order();
    run(k_.solid, {.a = when}, lay_.flows * 8ull);
  }
  /// What is told of particles that begin: as they lie, whole, and in lumps of which one is stronger than another.
  // What a tap gives has the pattern of the column that has come out of it so far (`lain_`), wherever each layer is by now.
  std::vector<Grain> grains_of(const std::vector<Particle>& p) const {
    std::vector<Grain> out(heap() ? p.size() : 0, Grain{{}, 1, 1, 1, 0, {}, {}});
    for (std::size_t i = 0; i < out.size(); ++i)
      for (std::size_t a = 0; a < 3; ++a) out[i].from[a] = lain_.size() == p.size() ? lain_[i][a] : p[i].x[a];
    const double lump = f_.l.heap.lump;
    const auto one = [](std::int32_t a, std::int32_t b, std::int32_t c) {
      std::uint32_t q = std::uint32_t(a) * 73856093u ^ std::uint32_t(b) * 19349663u ^ std::uint32_t(c) * 83492791u;
      q = (q ^ q >> 13) * 1274126177u;
      return double((q ^ q >> 16) & 65535) / 65535;
    };
    for (std::size_t i = 0; i < out.size(); ++i) {
      std::array<std::uint32_t, 3> x;
      std::memcpy(x.data(), p[i].x.data(), 12);
      out[i].name = (x[0] * 73856093u ^ x[1] * 19349663u ^ x[2] * 83492791u) * 1274126177u;
    }
    for (std::size_t i = 0; i < out.size() && lump > 0; ++i) {
      std::array<std::int32_t, 3> n;
      D3 f;
      for (std::size_t a = 0; a < 3; ++a) f[a] = p[i].x[a] / lump, n[a] = std::int32_t(std::floor(f[a])), f[a] -= n[a];
      double v = 0;
      for (int k = 0; k < 8; ++k) v += (k & 1 ? f[0] : 1 - f[0]) * (k & 2 ? f[1] : 1 - f[1]) * (k & 4 ? f[2] : 1 - f[2]) * one(n[0] + (k & 1), n[1] + (k >> 1 & 1), n[2] + (k >> 2));
      out[i].own = float(std::clamp((v - .3) * 3.5, .02, 1.5));
    }
    return out;
  }
  // From where the speeds are known, once it is known too where all came to that it pushed.
  void go_on() {
    const std::uint32_t f = lay_.flows;
    for (std::uint32_t i = 0; i < std::uint32_t(cfl()) + 1; ++i) run(k_.spread, {.a = i & 1}, std::uint64_t(f) * 3);  // as far beyond the liquid as it may go, and one on; an even number
    run(k_.along, {.a = 0}, std::uint64_t(f) * 3), run(k_.along, {.a = 1}, std::uint64_t(f) * 3);
  }
  void count_anew() {
    card_->fill(at_[Count], 128, 0), card_->fill(at_[Count] + 4, 12, ~0u);
    moved_ = true;
  }
  void move(double t) {
    const std::uint32_t cells = sea() ? go_along(t + dt_) : 0;
    count_anew();
    run(heap() ? k_.heap_move : k_.move, {}, by64(n_));
    fill(cells);
    add(pour(t));
    // Into the other half: bricks about where they are now.
    was_ = lay_, half_ ^= 1;
    lay_ = about(low_, high_, reach());
    slots([&] { mark(); });
  }
  // The surface follows; then what crowds goes apart, and each of the two is put right by the other.
  void settle() {
    const std::uint32_t f = lay_.flows;
    run(k_.carry, {}, f * 8ull);
    if (sea()) run(k_.sea_skin, {}, f * 8ull), ring_ = kRing;
    order();
    walls(parts_);
    into_walls(parts_);
    run(k_.own, {.a = parts_}, f);
    clear(Mass, std::uint64_t(f) * 192);
    run(k_.to_faces, {.a = 1}, f);
    run(k_.rows, {.a = 1}, f);
    solve(kTurns, false);
    run(k_.project, {.a = 1}, std::uint64_t(f) * 3);
    run(k_.apart, {}, by64(n_));
    order();
    loosen();
    if (ropes()) run(k_.lone, {.a = 1}, by64(n_));
    run(k_.mend, {.b = ropes() ? 2u : 0u}, f);
    run(k_.take, {}, std::uint64_t(f) * 8);
    loosen();
    say(parts_);
  }
  void loosen() {  // which particles are out of the surface
    clear(Tally, lay_.flows);
    run(k_.free, {}, by64(n_));
  }
  void say(std::uint32_t when) {
    const std::uint32_t f = lay_.flows;
    run(k_.own, {.a = when}, f);
    run(k_.said, {}, f);
    said_.resize(f);
    back(SaidOf, 0, std::uint64_t(f) * sizeof(Said), reinterpret_cast<std::uint8_t*>(said_.data()));
  }
  // Bricks that hang together are a pool: it is to have as much as its particles are.
  void pools() {
    const std::uint32_t f = lay_.flows;
    std::vector<std::uint32_t> top(f);
    std::iota(top.begin(), top.end(), 0u);
    const auto find = [&](std::uint32_t i) {
      while (top[i] != i) i = top[i] = top[top[i]];
      return i;
    };
    for (std::uint32_t i = 0; i < f; ++i)
      for (const std::uint32_t j : said_[i].tied)
        if (j < f) {
          const std::uint32_t a = find(i), b = find(j);
          top[std::max(a, b)] = std::min(a, b);
        }
    struct Sum {
      double full = 0, parts = 0, rim = 0;
    };
    std::vector<Sum> sums(f);
    Sum all;
    for (std::uint32_t i = 0; i < f; ++i) {
      Sum& s = sums[find(i)];
      s.full += said_[i].full / 4096., s.parts += said_[i].parts / 2048., s.rim += said_[i].rim / 4.;  // cells; and faces of cells
      all.full += said_[i].full / 4096., all.parts += said_[i].parts / 2048.;
    }
    if (bias_ == 0) bias_ = all.parts > 0 ? all.full / all.parts : 1;
    std::vector<float> give(f, 0);
    std::vector<std::uint32_t> shut(f, 0);
    for (std::uint32_t i = 0; i < f; ++i) {
      const Sum& s = sums[find(i)];
      if (s.rim > 0) give[i] = float(std::clamp((s.parts * bias_ - s.full) / s.rim * kBack, -kMostBack, kMostBack) * h());
      else shut[i] = s.full > 0;
    }
    send(Give, 0, raw(give)), send(Shut, 0, raw(shut));
  }

  // ---- An open sea about it --------------------------------------------------------------------------------------------
  // Where its box begins, and how the sea goes, so long after the step's beginning. Its ends are the bits that the step before ended with, or the next begins with.
  void sea_at(double t) {
    const double u = t / f_.l.step;
    const LiquidSeaAt &a = given_.sea[0], &b = given_.sea[1];
    const auto mix = [&](double p, double q) { return u <= 0 ? p : u > 1 - 1e-9 ? q : p + u * (q - p); };
    std::array<double, 2> at;
    for (std::size_t k = 0; k < 2; ++k) at[k] = mix(a.at[k], b.at[k]), sea_.drift[k] = mix(a.drift[k], b.drift[k]), sea_.drift_by[k] = mix(a.drift_by[k], b.drift_by[k]);
    for (std::size_t k = 0; k < 12; ++k) sea_.amount[k] = mix(a.amount[k], b.amount[k]), sea_.seconds[k] = mix(a.seconds[k], b.seconds[k]);
    box_ = first_cell(at);
    use();
    run(k_.sea, {}, by64(std::uint64_t(columns(0)) * columns(1)));
  }
  /// How many cells the sheet has that lies over its box.
  std::uint64_t over() const { return sea() ? std::uint64_t(f_.box[0]) * std::uint64_t(f_.box[1]) : 0; }
  // The foam goes on by a whole step.
  void foam() {
    const float seconds = float(f_.l.step);
    use();
    run(k_.sea_top, {.a = 1}, by64(over()));
    clear(Pushes, over() * 6);
    run(k_.foam_tell, {}, by64(n_));
    run(k_.foam, {.a = foam_half_, .b = std::uint32_t(foam_box_[0]), .c = std::uint32_t(foam_box_[1]), .d = std::bit_cast<std::uint32_t>(seconds)}, by64(over()));
    foam_half_ ^= 1, foam_box_ = box_;
  }
  Place first_cell(const std::array<double, 2>& at) const {
    const auto one = [&](std::size_t k) { return std::int32_t(std::lround(at[k] / h() - .5 * f_.box[k])); };
    return {one(0), one(1), std::int32_t(std::floor((f_.l.sea.level - std::min(f_.l.sea.wide[2], f_.l.sea.depth)) / h()))};
  }
  std::int32_t org_of(std::size_t a) const { return (box_[a] >> 1) - 4; }
  std::uint32_t columns(std::size_t a) const { return std::uint32_t(f_.box[a]) / 2 + 10; }
  // The box goes on; returned is how many cells at its rim are to be filled anew.
  std::uint32_t go_along(double t) {
    const Place was = box_;
    sea_at(t);
    ring_ = std::uint32_t(kRing + std::max(std::abs(box_[0] - was[0]), std::abs(box_[1] - was[1])));
    ring_ = std::min(ring_, std::uint32_t(std::min(f_.box[0], f_.box[1]) + 1) / 2);
    const std::uint32_t x = std::uint32_t(f_.box[0]), y = std::uint32_t(f_.box[1]), tall = std::uint32_t(f_.box[2]) - kRing, x2 = std::min(2 * ring_, x), y2 = std::min(2 * ring_, y);
    const std::uint32_t cells = x * y * kRing + (x2 * y + (x - x2) * y2) * tall;
    if (const std::uint64_t all = n_ + 8ull * cells; all > room_.particles) {
      Room r = room_;
      r.particles = std::uint32_t(all * 11 / 10);
      make_room(r);
    } else use();
    return cells;
  }
  void fill(std::uint32_t cells) {
    if (!cells) return;
    run(k_.sea_fill, {.a = n_, .b = cells, .c = filled_++}, cells / 8 + 1);
    n_ += 8 * cells;
  }
  // As it begins: all of the box is the sea's, but for what a hull keeps out.
  void start_sea() {
    half_ = turn_ = 0, n_ = 0, dt_ = kLongest, parts_ = 0;
    const std::uint32_t cells = std::uint32_t(f_.box[0]) * std::uint32_t(f_.box[1]) * std::uint32_t(f_.box[2]), flows = cells / 64 * 3 / 2 + 2048;
    make_room({cells * 8, flows, flows * 3 / 2, 4096, room_.points, room_.sides}, false);
    clear(FoamOf, over() * 4);
    foam_half_ = 0;
    ring_ = kRing, ring_low_ = 1u << 20;
    sea_at(0);
    foam_box_ = box_;
    for (std::size_t a = 0; a < 3; ++a) low_[a] = box_[a], high_[a] = box_[a] + f_.box[a];
    pose(0, kLongest, 0);
    count_anew();
    fill(cells);
    lay_ = about(low_, high_, 2 * cfl()), was_ = {};
    slots([&] { mark(); });
    low_ = box_;
    for (std::size_t a = 0; a < 3; ++a) high_[a] = box_[a] + f_.box[a];
    run(k_.sea_skin, {}, lay_.flows * 8ull);
    std::vector<Where> at;
    for (const GasPose& p : given_.poses) at.push_back(gas::where(p, 0, f_.l.step));
    for (const LiquidAfloat& a : goes_) at.push_back(between(a, a, 0, 1));
    Place lo, hi;
    for (std::size_t a = 0; a < 3; ++a) lo[a] = 2 * box_[a], hi[a] = 2 * (box_[a] + f_.box[a]);
    if (const Dry dry = dry_in(f_.l, f_, at, sheet(), lo, hi); !dry.none()) keep_out(dry);
    ring_low_ = kRing;
    begun_ = fresh_ = true;
  }
  void keep_out(const Dry& dry) {
    std::vector<Brick> bricks(lay_.flows);
    back(Bricks0 + half_, 0, bricks.size() * sizeof(Brick), reinterpret_cast<std::uint8_t*>(bricks.data()));
    std::vector<float> far(bricks.size() * 512);
    back(Phi0 + half_, 0, far.size() * 4, reinterpret_cast<std::uint8_t*>(far.data()));
    for (std::size_t b = 0; b < bricks.size(); ++b)
      for (std::int32_t i = 0; i < 512; ++i)
        if (dry.at({bricks[b].at[0] * 8 + (i & 7), bricks[b].at[1] * 8 + (i >> 3 & 7), bricks[b].at[2] * 8 + (i >> 6)})) far[b * 512 + std::size_t(i)] = float(3 * h());
    send(Phi0 + half_, 0, raw(far));
    std::vector<Particle> p(n_);
    back(P0 + turn_, 0, std::uint64_t(n_) * 64, reinterpret_cast<std::uint8_t*>(p.data()));
    for (Particle& q : p) {
      Place at;
      for (std::size_t a = 0; a < 3; ++a) at[a] = std::int32_t(std::floor(q.x[a] / (h() / 2)));
      if (q.free < 2 && dry.at(at)) q.free = 2, ++gone_;
    }
    send(P0 + turn_, 0, raw(p));
  }

  // ---- Taps ----------------------------------------------------------------------------------------------------------
  double fastest_flow() const {
    double most = 0;
    for (const LiquidFlow& f : given_.flows)
      if (f.open0 > 0 || f.open1 > 0)
        for (const bool end : {false, true}) {  // what comes out goes along with the mouth
          const Where w = gas::where(f.pose, end ? 1 : 0, f_.l.step);
          const D3 goes = w.scale == 0 ? D3{} : gas::rows(w.rate, {w.to[3], w.to[7], w.to[11]});
          const auto& v = end ? f.v1 : f.v0;
          most = std::max<double>(most, std::hypot(v[0], v[1], v[2]) + std::abs(end ? f.out1 : f.out0) + std::hypot(goes[0], goes[1], goes[2]));
        }
    return most;
  }
  // What came out in the time from t on, as long as a part of the step: layers of the stuff, half a cell apart, each as far as it has gone since it
  // left the mouth. They are drops, which are liquid where they are dense, as any that fly together.
  std::vector<Particle> pour(double t) {
    std::vector<Particle> out;
    lain_.clear();
    const double d = h() / 2, T = f_.l.step;
    for (std::size_t k = 0; k < given_.flows.size(); ++k) {
      const LiquidFlow& f = given_.flows[k];
      const LiquidTap& tap = f_.l.taps[k];
      const double at = std::min((t + dt_) / T, 1.), s = std::min((t + dt_ / 2) / T, 1.), open = std::clamp(f.open0 + (f.open1 - f.open0) * s, 0., 1.);
      const Where w = gas::where(f.pose, at, T);
      if (w.scale == 0 || !(open > 0)) continue;
      D3 v, x, y, z, mouth;  // its speed; the mouth's axes and its middle
      for (std::size_t a = 0; a < 3; ++a) v[a] = f.v0[a] + (f.v1[a] - f.v0[a]) * s, x[a] = w.to[4 * a] / w.scale, y[a] = w.to[4 * a + 1] / w.scale, z[a] = w.to[4 * a + 2] / w.scale, mouth[a] = w.to[4 * a + 3];
      const double through = std::abs(v[0] * z[0] + v[1] * z[1] + v[2] * z[2]), side = v[0] * z[0] + v[1] * z[1] + v[2] * z[2] < 0 ? -1 : 1, rim = tap.radius * w.scale, r = rim * std::sqrt(open), fast = f.out0 + (f.out1 - f.out0) * s;
      if (!(through > 0)) continue;
      const D3 goes = gas::rows(w.rate, mouth);
      const double before = way_[k], now = before + through * dt_;
      way_[k] = now;
      const std::int64_t wide = std::int64_t(r / d) + 2;
      if (double(wide) * double(wide) * (now - before) / d > double(f_.l.particles)) throw std::runtime_error("the liquid's cells of " + std::to_string(h()) + " m are too fine for so wide a tap; make them longer");
      const auto mix = [](std::uint32_t q) { return q ^= q >> 16, q *= 0x7feb352du, q ^= q >> 15, q *= 0x846ca68bu, q ^ q >> 16; };
      for (std::int64_t j = std::int64_t(std::floor(before / d)) + 1; double(j) * d <= now; ++j) {
        const std::uint32_t layer = mix(std::uint32_t(j) * 0x9e3779b9u + std::uint32_t(k));
        const double u = (layer & 1023) / 1024., q = (layer >> 10 & 1023) / 1024., along = double(j) * d / rim;
        const double wob[2]{tap.unrest * through * .25 * (std::sin(1.9 * along) + std::sin(5.3 * along + 1)), tap.unrest * through * .25 * (std::sin(2.7 * along + 4) + std::sin(6.1 * along + 2))};
        for (std::int64_t b = -wide; b <= wide; ++b)
          for (std::int64_t a = -wide; a <= wide; ++a) {
            const std::uint32_t n = mix(layer ^ mix(std::uint32_t(a + 4096) * 4099u + std::uint32_t(b + 4096) * 65537u));
            const double p = (double(a) + u + .5 * ((n & 1023) / 1024. - .5)) * d, e = (double(b) + q + .5 * ((n >> 10 & 1023) / 1024. - .5)) * d, far = std::hypot(p, e);
            if (far >= r) continue;
            const double age = std::clamp((now - (double(j) + .5 * ((n >> 20 & 1023) / 1024. - .5)) * d) / through, 0., dt_);
            Particle to{};
            for (std::size_t c = 0; c < 3; ++c) {
              const double own = v[c] + goes[c] + (p * x[c] + e * y[c]) / rim * fast + (wob[0] * x[c] + wob[1] * y[c]) * side, fall = c == 2 ? given_.gravity * age : 0;
              to.x[c] = float(mouth[c] - goes[c] * age + p * x[c] + e * y[c] + own * age - fall * age / 2), to.v[c] = float(own - fall);
            }
            if (heap()) {  // a grain is none of the drops that fly by themselves
              auto& from = lain_.emplace_back();
              for (std::size_t c = 0; c < 3; ++c) from[c] = float(mouth[c] + p * x[c] + e * y[c] - side * z[c] * double(j) * d);
            } else to.free = 1, to.c[0] = float(mix(n) >> 12) / 1048576;
            out.push_back(to);
          }
      }
    }
    return out;
  }
  void bounds(const std::vector<Particle>& p, Place& low, Place& high) const {
    for (std::size_t a = 0; a < 3; ++a) low[a] = INT32_MAX, high[a] = INT32_MIN;
    for (const Particle& q : p)
      for (std::size_t a = 0; a < 3; ++a) {
        const std::int32_t c = std::int32_t(std::floor(q.x[a] / h()));
        low[a] = std::min(low[a], c), high[a] = std::max(high[a], c);
      }
  }
  // Behind those that are there. The bricks are made about all of them after this.
  void add(const std::vector<Particle>& come) {
    if (come.empty()) return;
    const std::uint64_t all = std::uint64_t(n_) + come.size();
    if (all > f_.l.particles) throw std::runtime_error("the liquid's cells of " + std::to_string(h()) + " m are too fine for so much of it; make them longer, or shut the tap earlier");
    if (all > room_.particles) {
      Room r = room_;
      r.particles = std::uint32_t(all * 3 / 2);
      make_room(r);
    }
    send(P0 + turn_, std::uint64_t(n_) * 64, raw(come));
    if (heap()) send(Grains0 + turn_, grains(n_), raw(grains_of(come)));
    n_ = std::uint32_t(all), came_ = std::uint32_t(come.size());
    bounds(come, came_low_, came_high_);
    for (std::size_t a = 0; a < 3; ++a) low_[a] = std::min(low_[a], came_low_[a]), high_[a] = std::max(high_[a], came_high_[a]);
  }

  // ---- As it begins, or goes on ---------------------------------------------------------------------------------------
  void start() {
    if (sea()) return start_sea();
    if (f_.l.fills.empty()) {  // it is still to come
      lay_ = laid({}, {1, 1, 1}), was_ = {};
      make_room({1000, 2048, 3072, 4096, room_.points, room_.sides}, false);
      lay_.flows = 0, lay_.start = {}, begun_ = true;
      bias_ = 1;  // a first few drops say nothing of how full a pool is
      return;
    }
    std::vector<Where> at;
    for (const GasPose& p : given_.poses) at.push_back(gas::where(p, 0, f_.l.step));
    for (const LiquidAfloat& a : goes_) at.push_back(between(a, a, 0, 1));
    const Start s = start_of(f_.l, f_, at, sheet());
    std::vector<Particle> p(s.particles.size());
    for (std::size_t i = 0; i < p.size(); ++i) p[i] = {}, p[i].x = s.particles[i];
    put(p, s.far);
  }
  // These alone are there, and the surface where it is told.
  void put(const std::vector<Particle>& p, const decltype(Start::far)& told_) {
    n_ = std::uint32_t(p.size()), half_ = turn_ = 0;
    bounds(p, low_, high_);
    lay_ = about(low_, high_, 2 * cfl()), was_ = {};
    const std::uint32_t flows = std::max(n_ / 512 * 4, 2048u);
    make_room({std::max(n_, room_.particles), std::max(flows, room_.flows), std::max(flows * 3 / 2, room_.pool), std::max(lay_.table() * 3 / 2, room_.table), room_.points, room_.sides}, false);
    send(P0, 0, raw(p));
    if (heap()) send(Grains0, 0, raw(grains_of(p)));
    parts_ = 0;
    slots([&] { mark(); });
    std::vector<Brick> bricks(lay_.flows);
    back(Bricks0, 0, bricks.size() * sizeof(Brick), reinterpret_cast<std::uint8_t*>(bricks.data()));
    std::vector<float> far(bricks.size() * 512, float(3 * h()));
    for (std::size_t b = 0; b < bricks.size(); ++b)
      for (std::int32_t i = 0; i < 512; ++i)
        if (const auto d = told_.find({bricks[b].at[0] * 8 + (i & 7), bricks[b].at[1] * 8 + (i >> 3 & 7), bricks[b].at[2] * 8 + (i >> 6)}); d != told_.end()) far[b * 512 + std::size_t(i)] = d->second;
    send(Phi0, 0, raw(far));
    begun_ = fresh_ = true;
  }
  // What hangs on where things stand is made anew, as it was when the last step ended; or, for the first drops, as it is when they are there.
  void again(double t = 0) {
    if (sea()) sea_at(t);
    pose(t, dt_ > 0 ? dt_ : kLongest, 0);
    for (std::uint32_t l = 0; l < lay_.levels; ++l) run(k_.beside, {.a = l, .b = 0}, by64(bricks_on(l)));
    if (heap()) {
      lie_down(0);
      ready_ = true;
      return;
    }
    order();
    walls(0);
    if (std::exchange(fresh_, false)) into_walls(0);  // else each step has done so
    loosen();
    say(0);
    ready_ = true;
  }

  static constexpr std::size_t kScenes = 8, kStride = (sizeof(Scene) + 255) / 256 * 256;

  const Fixed& f_;
  const LiquidGiven first_;  // step 1's, in which is where things stand as it begins
  gpu::Device& d_;
  const Kernels k_;
  std::shared_ptr<gpu::ResidentRange> constant_;
  std::unique_ptr<Card> card_;
  Room room_;
  std::array<std::uint64_t, kArrays> at_{};
  std::vector<Scene> scenes_;  // of what is gathered: records without their addresses
  std::uint64_t work_ = 0;

  // The state, beside what is on the card.
  bool begun_ = false, ready_ = false, moved_ = false, fresh_ = false;  // fresh: what lies in walls isn't known yet
  std::uint32_t half_ = 0, turn_ = 0, n_ = 0, gone_ = 0;  // particles; and of those what the last move let go
  Layout lay_, was_;
  double fastest_ = 0, bias_ = 0;
  Place low_{}, high_{};  // the cells between which its particles are
  std::vector<double> way_ = std::vector<double>(f_.l.taps.size(), 0);  // metres of stuff that have come out of each tap
  std::vector<V3> lain_;  // of the particles that `pour` made last, where a heap's pattern lies: only until they are put in
  std::uint32_t came_ = 0;  // of the particles those that no move has seen yet
  Place came_low_{}, came_high_{};
  std::vector<Said> said_;

  // Of the step under way.
  LiquidGiven given_;
  std::vector<LiquidAfloat> stood_, goes_;  // what it moves, as its own last step began and as it ended,
  double lasted_ = 1;                       // so many seconds after
  double t_ = 0, dt_ = 0;
  std::uint32_t parts_ = 1, rounds_ = 0;
  std::array<std::uint32_t, kTurns + 1> likely_{10, 6, 6, 6};
  std::array<std::uint32_t, kTurns> dragged_{6, 6, 6};
  double left_ = 0;
  Measures measures_;
  static constexpr std::uint32_t kRing = 2;     // cells at the sides and at the bottom of a sea's box that are the sea's as a step ends
  static constexpr double kEase = .16;          // of the box: how wide the rim is that is drawn towards the sea
  Place box_{};                                 // of a sea: the first cell of its box,
  std::uint32_t foam_half_ = 0;                 // which half of its foam is the one that is, and where the box began then
  Place foam_box_{};
  LiquidSeaAt sea_;                             // and how the sea goes now
  std::uint32_t ring_ = kRing, ring_low_ = kRing;
  std::uint32_t filled_ = 0;                    // how often its rim has been
  V3 least_{}, most_{};  // beyond which it is let go
};

// ---- The plan -------------------------------------------------------------------------------------------------------

class LiquidPlan final : public Plan {
 public:
  LiquidPlan(Liquid l, std::function<LiquidGiven(std::uint32_t)> given) : f_(fixed_of(std::move(l))), given_(std::move(given)) {
    settle = f_.l.settle, steps = f_.l.steps, a_second = keeps = std::uint32_t(std::lround(1 / f_.l.step)), rests = false;
  }
  ir::Hash start() const override {
    Bytes all;
    const auto add = [&](const void* p, std::size_t n) { all.insert(all.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
    const std::string_view text = kLiquidText;
    add(text.data(), text.size());
    for (const auto& m : {shaders::liquid_bricks(), shaders::liquid_flow(), shaders::liquid_solve(), shaders::liquid_drag(), shaders::liquid_skin(), shaders::liquid_mesh(), shaders::liquid_float(), shaders::liquid_sea(), shaders::liquid_heap()}) {
      const ir::Hash spirv = ir::blake3(m->spirv), msl = ir::blake3({reinterpret_cast<const std::uint8_t*>(m->msl.data()), m->msl.size()});
      add(spirv.bytes.data(), 32), add(msl.bytes.data(), 32);
    }
    const Liquid& l = f_.l;
    for (const double v : {l.cell, l.tension, l.wets, l.thick, l.weight, double(l.bricks), double(l.particles), l.step, double(l.settle), double(l.shapes.size()), double(f_.solids), double(l.fills.size()), double(l.taps.size()), double(l.floats.size())}) add(&v, sizeof v);
    for (const LiquidFill& f : l.fills)
      for (const double v : {double(f.shape), double(f.vessel.size()), double(f.from[0]), double(f.from[1]), double(f.from[2]), f.litres, f.level}) add(&v, sizeof v);
    for (const LiquidFill& f : l.fills) add(f.vessel.data(), f.vessel.size() * sizeof(std::uint32_t));
    for (const LiquidTap& t : l.taps)
      for (const double v : {t.radius, t.unrest}) add(&v, sizeof v);
    for (const double v : {l.sea.level, l.sea.depth, l.sea.high, l.sea.wide[0], l.sea.wide[1], l.sea.wide[2]}) add(&v, sizeof v);
    if (const LiquidHeap& p = l.heap; p.is)
      for (const double v : {p.friction, p.cohesion, p.pull, p.cap, p.hard, p.brittle, p.lump, p.wall_friction, p.clings}) add(&v, sizeof v);
    add(f_.constant.data(), f_.constant.size());
    const Bytes first = bytes_of(given_(1));
    add(first.data(), first.size());
    return ir::blake3(all);
  }
  Bytes given(std::uint32_t n) const override { return bytes_of(given_(n)); }
  std::unique_ptr<Solver> solver(gpu::Device* card) const override {
    if (!card) throw std::runtime_error("a liquid is worked out on a card, and there is none");
    if (!f_.l.floats.empty()) throw std::runtime_error("what a liquid moves is worked out with it");
    return std::make_unique<LiquidSolver>(f_, *card, given_(1));
  }
  std::unique_ptr<LiquidPartner> partner(gpu::Device& d) const { return std::make_unique<LiquidSolver>(f_, d, given_(1)); }

 private:
  const Fixed f_;
  const std::function<LiquidGiven(std::uint32_t)> given_;
};

}  // namespace

LiquidMesh liquid_mesh(std::span<const std::uint8_t> points, std::span<const std::uint8_t> faces) {
  LiquidMesh m;
  std::string why;
  const auto head = ir::shape_head(points, points.size(), why);
  flatbuffers::Verifier verifier(faces.data(), faces.size());
  if (!head || !head->normals_at || !verifier.VerifyBuffer<schema::ShapeMesh>(nullptr)) throw std::runtime_error("no mesh of a liquid: " + why);
  const schema::ShapeMesh& mesh = *flatbuffers::GetRoot<schema::ShapeMesh>(faces.data());
  for (std::uint32_t i = 0; i < head->points; ++i) {
    const ir::ShapePoint p = ir::shape_point(*head, points.data(), i);
    std::int16_t bits[2];
    std::memcpy(bits, points.data() + head->normals_at + 4ull * i, 4);
    const float u = float(bits[0]) / 32767, v = float(bits[1]) / 32767;
    std::array<float, 3> n{u, v, 1 - std::abs(u) - std::abs(v)};
    if (n[2] < 0) n[0] = (1 - std::abs(v)) * (u < 0 ? -1.f : 1.f), n[1] = (1 - std::abs(u)) * (v < 0 ? -1.f : 1.f);
    const float l = std::hypot(n[0], n[1], n[2]);
    m.points.push_back({p.place, {n[0] / l, n[1] / l, n[2] / l}, p.speed});
  }
  for (std::uint32_t i = 0; mesh.indices() && i + 2 < mesh.indices()->size(); i += 3) m.faces.push_back({(*mesh.indices())[i], (*mesh.indices())[i + 1], (*mesh.indices())[i + 2]});
  return m;
}

std::unique_ptr<LiquidPartner> liquid_partner(const Plan& plan, gpu::Device& d) { return dynamic_cast<const LiquidPlan&>(plan).partner(d); }
std::unique_ptr<Plan> liquid_plan(Liquid liquid, std::function<LiquidGiven(std::uint32_t)> given) { return std::make_unique<LiquidPlan>(std::move(liquid), std::move(given)); }

}  // namespace palladion::sim
