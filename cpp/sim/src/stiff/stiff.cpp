// Stiff bodies' run: its name, and its steps on the card. How they are solved, and why so: the study's page (stiff.h).
#include "palladion/sim/stiff.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <thread>
#include <utility>

#include "../cloth/card.h"
#include "../together/partner.h"
#include "palladion/shaders/pld_sim_shaders.h"
#include "palladion/sim/solver_text.h"
#include "record.h"
#include "solid.h"

namespace palladion::sim {
namespace {

using namespace stiff;

constexpr double kPeriod = 1. / 600;      // seconds: how often it is asked who comes near whom
constexpr std::uint32_t kSmall = 10;      // small steps of a period at least
constexpr std::uint32_t kFinest = 6;      // how often they are halved at most
constexpr std::uint32_t kFiner = 3;       // how often a period is halved at most: from the second halving of the small steps on, with them. What needs short steps is fast, and is looked for all the less far round it
constexpr std::uint32_t kEasy = 12;       // periods that went easily, after which they are tried twice as long
constexpr float kAllow = 1;               // the fastest swing times the small step's length, squared
constexpr std::uint32_t kAnyPairs = 1u << 23, kAnyHits = 1u << 23;
constexpr double kFastest = 2000;         // metres a second
constexpr std::uint32_t kNumbers = 13;    // of a body in a sample
constexpr std::uint32_t kMostBodies = 65535, kMostParts = 65536;
constexpr double kFarthest = 1e6;         // metres: what is further off touches nothing

using Q4 = std::array<double, 4>;  // w x y z
using V = std::array<double, 3>;
Q4 times(const Q4& a, const Q4& b) {
  return {a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3], a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2], a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1], a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0]};
}
Q4 back(const Q4& a) { return {a[0], -a[1], -a[2], -a[3]}; }
Q4 whole(const Q4& a) {
  const double l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2] + a[3] * a[3]);
  return l > 0 && std::isfinite(l) ? Q4{a[0] / l, a[1] / l, a[2] / l, a[3] / l} : Q4{1, 0, 0, 0};
}
V turned(const Q4& q, const V& v) {
  const Q4 r = times(times(q, {0, v[0], v[1], v[2]}), back(q));
  return {r[1], r[2], r[3]};
}
V cross(const V& a, const V& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
/// What takes a space whose axes are these rows to the one that they are told in.
Q4 turn_of(const std::array<std::array<double, 3>, 3>& r) {
  // of its transpose, whose columns the rows are
  const double t = r[0][0] + r[1][1] + r[2][2];
  if (t > 0) return whole({t + 1, r[1][2] - r[2][1], r[2][0] - r[0][2], r[0][1] - r[1][0]});
  const std::size_t i = r[0][0] >= r[1][1] && r[0][0] >= r[2][2] ? 0 : r[1][1] >= r[2][2] ? 1 : 2, j = (i + 1) % 3, k = (i + 2) % 3;
  Q4 q{};
  q[1 + i] = 1 + r[i][i] - r[j][j] - r[k][k], q[1 + j] = r[i][j] + r[j][i], q[1 + k] = r[i][k] + r[k][i], q[0] = r[j][k] - r[k][j];
  return whole(q);
}

std::uint32_t periods_in(double seconds) { return std::max(1u, std::uint32_t(std::ceil(seconds / kPeriod - 1e-6))); }

// ---- What holds for the whole run -----------------------------------------------------------------------------------

struct Fixed {
  Stiff stiff;
  std::vector<Solid> solids;       // of each shape
  std::vector<Q4> axes;            // of each shape, what takes its main axes to its own space
  std::vector<Motion> start;       // of each body
  Bytes constant;
  struct {
    std::uint64_t body, shapes, parts, grids, joints, ties, names;
  } at{};
  std::uint32_t ties = 0, names = 0;  // how many of them, and how long the table of who is joined is
  std::uint32_t periods = 1;       // of a step
  std::uint32_t tries = 0;
  const Solid& solid(std::uint32_t body) const { return solids[stiff.bodies[body].shape]; }
  V middle(std::uint32_t body) const {
    const V& m = solid(body).middle;
    const double by = stiff.bodies[body].size;
    return {m[0] * by, m[1] * by, m[2] * by};
  }
  double reach(std::uint32_t body) const { return double(solid(body).reach) * stiff.bodies[body].size; }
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

struct State {  // of a body, by its main axes
  V x, v, w;    // w along the run's axes
  Q4 q;
};
State state_of(const Fixed& f, std::uint32_t body, const StiffPose& p, const StiffSpeed& s) {
  const std::uint32_t shape = f.stiff.bodies[body].shape;
  const Q4 turn = whole({p.turn[0], p.turn[1], p.turn[2], p.turn[3]});
  const V arm = turned(turn, f.middle(body)), spin{s.spin[0], s.spin[1], s.spin[2]}, c = cross(spin, arm);
  return {{p.place[0] + arm[0], p.place[1] + arm[1], p.place[2] + arm[2]}, {s.speed[0] + c[0], s.speed[1] + c[1], s.speed[2] + c[2]}, spin, times(turn, f.axes[shape])};
}
/// Whether nobody who touches it would notice.
bool alike(const StiffPose& a, const StiffPose& b) {
  const double way = std::hypot(double(a.place[0]) - b.place[0], double(a.place[1]) - b.place[1], double(a.place[2]) - b.place[2]);
  double along = 0;
  for (std::size_t k = 0; k < 4; ++k) along += double(a.turn[k]) * b.turn[k];
  return way < 1e-4 && std::abs(along) > 1 - 1e-7;
}
V3 f3(const V& v) { return {float(v[0]), float(v[1]), float(v[2])}; }
std::array<float, 4> f4(const Q4& v) { return {float(v[0]), float(v[1]), float(v[2]), float(v[3])}; }

/// Whether what may fall on a sheet lies behind it, by what lies nearest.
bool behind(const Stiff& s, std::uint32_t shape) {
  if (s.shapes[shape].points.empty() || s.shapes[shape].faces.empty()) return false;
  for (const auto& f : s.shapes[shape].faces)
    for (const std::uint32_t v : f)
      if (v >= s.shapes[shape].points.size()) throw std::runtime_error("one of its faces names a point that there is not");
  const Side side(s.shapes[shape]);
  double all = 0;
  for (const StiffBody& b : s.bodies) {
    if (b.shape != shape) continue;
    const Q4 turn = whole({b.start.turn[0], b.start.turn[1], b.start.turn[2], b.start.turn[3]});
    for (const StiffBody& o : s.bodies) {
      if (!(o.mass > 0)) continue;
      const V d{(double(o.start.place[0]) - b.start.place[0]) / b.size, (double(o.start.place[1]) - b.start.place[1]) / b.size, (double(o.start.place[2]) - b.start.place[2]) / b.size};
      all += side(turned(back(turn), d)) / (std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-6);
    }
  }
  return all < 0;
}

/// A place of a body's shape's own space, from its middle along its main axes, as large as it is.
V own_place(const Fixed& f, std::uint32_t body, const std::array<float, 3>& p) {
  const StiffBody& b = f.stiff.bodies[body];
  const V m = f.middle(body);
  return turned(back(f.axes[b.shape]), {double(p[0]) * b.size - m[0], double(p[1]) * b.size - m[1], double(p[2]) * b.size - m[2]});
}
std::uint32_t name_of(std::uint32_t a, std::uint32_t b) {  // stiff_scene.slang's nameOf
  std::uint32_t h = 0x9E3779B9u;
  for (const std::uint32_t k : {a, b}) h ^= k, h ^= h >> 16, h *= 0x7FEB352Du, h ^= h >> 15, h *= 0x846CA68Bu, h ^= h >> 16;
  return h;
}
/// The joints, as their kernels have them. A tie is as stiff as a touch, but no body's together make it swing faster than kTied: so
/// the small steps are never shorter for them.
void joints_of(Fixed& f, const std::vector<Body>& bodies, std::vector<Joint>& joints, std::vector<Tie>& ties, std::vector<std::uint32_t>& names) {
  constexpr double kBase = 3000. * 3000, kTied = 2.5 * kBase;  // stiff_scene.slang's
  const std::vector<StiffJoint>& all = f.stiff.joints;
  if (all.size() > 1u << 20) throw std::runtime_error("there are " + std::to_string(all.size()) + " joints, and " + std::to_string(1u << 20) + " are the most");
  std::vector<double> swing(bodies.size(), 0);
  for (std::size_t i = 0; i < all.size(); ++i) {
    const StiffJoint& q = all[i];
    const std::string who = "joint " + std::to_string(i);
    const bool two = q.b != StiffJoint::kNoBody;
    if (q.a >= bodies.size() || (two && q.b >= bodies.size()) || q.a == q.b) throw std::runtime_error(who + " holds a body that there is not, or one to itself");
    if (!(q.slack >= 0) || !(q.most >= 0) || !(q.slows >= 0) || !(q.eases >= 0 && q.eases < 1) || !std::isfinite(q.slack + q.most + q.slows) || !(q.stiff > 0 && q.stiff <= 1)) throw std::runtime_error(who + " has a slack, a strength, a stiffness or a loss that is less than nothing, or eases wholly");
    const Body &a = bodies[q.a], &b = bodies[two ? q.b : q.a];
    const double ima = a.im, imb = two ? b.im : 0;
    Joint r{};
    r.a = q.a, r.b = q.b, r.from = std::uint32_t(ties.size()), r.n = std::uint32_t(q.ties.size()), r.most = q.most, r.slack = q.slack, r.slows = q.slows, r.eases = q.eases, r.low = std::min(q.a, q.b), r.high = std::max(q.a, q.b), r.meets = q.meets;
    r.way = f3(turned(back(f.axes[f.stiff.bodies[q.a].shape]), {q.way[0], q.way[1], q.way[2]}));
    joints.push_back(r);
    const auto yields = [](const Body& body, const V& at) {  // at most, whichever way it is pushed there
      if (!(body.im > 0)) return 0.;
      // The largest of the values that go with at x d, d of length 1, along the main axes: one of the three is 0, as a push along `at` turns nothing.
      const double x = at[0], y = at[1], z = at[2], i = body.ii[0], j = body.ii[1], k = body.ii[2];
      const double xx = j * z * z + k * y * y, yy = i * z * z + k * x * x, zz = i * y * y + j * x * x, xy = -k * x * y, xz = -j * x * z, yz = -i * y * z;
      const double sum = xx + yy + zz, pairs = xx * yy - xy * xy + xx * zz - xz * xz + yy * zz - yz * yz;
      return body.im + (sum + std::sqrt(std::max(sum * sum - 4 * pairs, 0.))) / 2;
    };
    for (const StiffTie& t : q.ties) {
      const V pa = own_place(f, q.a, t.a), pb = two ? own_place(f, q.b, t.b) : V{t.b[0], t.b[1], t.b[2]};
      for (const double x : {pa[0], pa[1], pa[2], pb[0], pb[1], pb[2]})
        if (!(std::abs(x) <= kFarthest)) throw std::runtime_error(who + " holds its bodies at a place that is no number");
      Tie g{};
      g.a = f3(pa), g.b = f3(pb);
      const double K = ima + imb > 0 ? q.stiff * kBase / (ima + imb) / double(q.ties.size()) : 0, ya = K * yields(a, pa), yb = two ? K * yields(b, pb) : 0;
      g.K = float(K), g.Sa = float(ya), g.Sb = float(yb);
      swing[q.a] += ya;
      if (two) swing[q.b] += yb;
      ties.push_back(g);
    }
  }
  for (const Joint& q : joints) {
    const double by = std::min({1., kTied / std::max(swing[q.a], 1e-30), q.b == StiffJoint::kNoBody ? 1. : kTied / std::max(swing[q.b], 1e-30)});
    for (std::uint32_t k = q.from; k < q.from + q.n; ++k) ties[k].K *= float(by), ties[k].Sa *= float(by), ties[k].Sb *= float(by);
  }
  names.assign(joints.empty() ? 0 : std::bit_ceil(2 * joints.size() + 2), 0);
  for (std::uint32_t i = 0; i < joints.size(); ++i) {
    std::uint32_t h = name_of(joints[i].low, joints[i].high) & std::uint32_t(names.size() - 1);
    while (names[h] && (joints[names[h] - 1].low != joints[i].low || joints[names[h] - 1].high != joints[i].high)) h = (h + 1) & std::uint32_t(names.size() - 1);
    joints[i].next = names[h], names[h] = i + 1;
  }
}

std::vector<StiffOverlap> overlaps_of(const Fixed& f, const std::vector<std::uint32_t>& whole);
/// Who hangs together, by joints that are no glue, and reaches into another of the same where they begin, touches that one never: a rope
/// begins inside of the ball that it carries, as a thigh does in a hip. Joints with no ties say so.
void hang_together(Fixed& f) {
  std::vector<std::uint32_t> whole(f.stiff.bodies.size());
  std::iota(whole.begin(), whole.end(), 0u);
  const auto top = [&](std::uint32_t i) {
    while (whole[i] != i) i = whole[i] = whole[whole[i]];
    return i;
  };
  bool any = false;
  for (const StiffJoint& q : f.stiff.joints)
    if (q.a < whole.size() && q.b < whole.size() && f.stiff.bodies[q.a].mass > 0 && f.stiff.bodies[q.b].mass > 0 && q.way == V3{}) whole[top(q.a)] = top(q.b), any = true;
  if (!any) return;
  std::vector<std::uint32_t> many(whole.size(), 0);
  for (std::uint32_t i = 0; i < whole.size(); ++i) ++many[whole[i] = top(i)];
  for (std::uint32_t& i : whole)
    if (many[i] == 1) i = ~0u;
  std::set<std::pair<std::uint32_t, std::uint32_t>> said;  // whether they touch is said already
  for (const StiffJoint& q : f.stiff.joints) said.insert(std::minmax(q.a, q.b));
  for (const StiffOverlap& o : overlaps_of(f, whole)) {
    if (said.contains({o.a, o.b})) continue;
    StiffJoint q;
    q.a = o.a, q.b = o.b;
    f.stiff.joints.push_back(std::move(q));
  }
}

Fixed fixed_of(Stiff s) {
  Fixed out;
  if (s.bodies.empty() || s.shapes.empty()) throw std::runtime_error("there is no body");
  if (s.bodies.size() > kMostBodies) throw std::runtime_error("there are " + std::to_string(s.bodies.size()) + " bodies, and " + std::to_string(kMostBodies) + " are the most");
  if (!(s.step > 0) || !(s.step <= 1)) throw std::runtime_error("a step of a run of stiff bodies is no time");
  std::vector<Shape> shapes;
  std::vector<Part> parts;
  std::vector<float> grids;
  std::vector<Solid> solids(s.shapes.size());
  std::vector<std::string> wrong(solids.size());
  {
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
      for (std::size_t i; (i = next.fetch_add(1)) < solids.size();) {
        try {
          solids[i] = solid_of(s.shapes[i], s.shapes[i].open && behind(s, std::uint32_t(i)));
        } catch (const std::exception& e) {
          wrong[i] = e.what();
        }
      }
    };
    std::vector<std::thread> beside;
    for (std::size_t n = std::min<std::size_t>({std::max(1u, std::thread::hardware_concurrency()), 16, solids.size()}); n > 1; --n) beside.emplace_back(work);
    work();
    for (std::thread& t : beside) t.join();
  }
  for (std::size_t i = 0; i < s.shapes.size(); ++i) {
    if (!wrong[i].empty()) throw std::runtime_error("shape " + std::to_string(i) + ": " + wrong[i]);
    Solid q = std::move(solids[i]);
    if (q.parts.empty()) throw std::runtime_error("shape " + std::to_string(i) + ": it has no place on its skin that could touch anything: it is thinner than a fiftieth of a hundredth of its size everywhere");
    if (q.parts.size() > kMostParts) throw std::runtime_error("shape " + std::to_string(i) + ": its skin has " + std::to_string(q.parts.size()) + " edges and corners that could touch something, and " + std::to_string(kMostParts) + " are the most: give it a mesh with fewer points");
    Shape r{};
    r.kind = std::uint32_t(q.kind), r.by = 1, r.size = q.size, r.soft = q.soft, r.reach = q.reach, r.from = q.low, r.till = q.high;
    r.parts = std::uint32_t(parts.size()), r.part_n = std::uint32_t(q.parts.size());
    parts.insert(parts.end(), q.parts.begin(), q.parts.end());
    if (q.kind == StiffShape::Kind::Mesh) {
      r.cell = q.far.cell, r.low = q.far.low;
      std::copy(q.far.across.begin(), q.far.across.end(), r.across);
      r.coarse = std::uint32_t(grids.size()), grids.insert(grids.end(), q.far.coarse.begin(), q.far.coarse.end());
      r.table = std::uint32_t(grids.size());
      for (const std::uint32_t t : q.far.table) grids.push_back(std::bit_cast<float>(t));
      r.fine = std::uint32_t(grids.size()), grids.insert(grids.end(), q.far.fine.begin(), q.far.fine.end());
    }
    shapes.push_back(r);
    out.axes.push_back(turn_of(q.axes));
    out.solids.push_back(std::move(q));
  }
  out.stiff = std::move(s);
  std::vector<Body> bodies;
  bool rests = false;
  for (std::uint32_t i = 0; i < out.stiff.bodies.size(); ++i) {
    const StiffBody& b = out.stiff.bodies[i];
    if (b.shape >= shapes.size()) throw std::runtime_error("body " + std::to_string(i) + " has a shape that there is not");
    if (!(b.size > 0) || !std::isfinite(b.size)) throw std::runtime_error("body " + std::to_string(i) + " has no size");
    if (!(b.mass >= 0) || !std::isfinite(b.mass) || !(b.friction >= 0) || !(b.bounce >= 0) || !(b.roll >= 0)) throw std::runtime_error("body " + std::to_string(i) + " has a mass, a friction, a bounce or a roll that is less than nothing");
    const Solid& q = out.solids[b.shape];
    if (b.mass > 0 && !(q.volume > 0)) throw std::runtime_error("body " + std::to_string(i) + " has no inside, and so no weight");
    Body r{};
    r.shape = b.shape, r.mu = b.friction, r.bounce = b.bounce, r.roll = b.roll, r.size = b.size, r.m = float(b.mass);
    if (b.mass > 0) {
      r.im = float(1 / b.mass);
      for (std::size_t k = 0; k < 3; ++k) {
        const double turns = q.inertia[k] / q.volume * b.mass * b.size * b.size;
        r.i[k] = float(turns), r.ii[k] = float(1 / turns);
      }
    }
    bodies.push_back(r);
    const State at = state_of(out, i, b.start, b.going);
    Motion m;
    m.X = f3(at.x), m.Q = f4(at.q);
    if (b.mass > 0) m.v = f3(at.v), m.w = f3(turned(back(at.q), at.w));
    const auto small = [](const auto& v, double most) { return std::ranges::all_of(v, [&](float x) { return std::abs(x) <= most; }); };
    if (!small(b.start.place, kFarthest) || !small(b.start.turn, 1e10) || !small(m.X, kFarthest) || !small(m.v, 1e10) || !small(m.w, 1e10)) throw std::runtime_error("body " + std::to_string(i) + " begins nowhere, or further off than " + std::to_string(int(kFarthest / 1000)) + " km, or goes at no speed there is");
    const auto counts = [](float v) { return std::isnormal(v) && v > 0; };
    if (b.mass > 0 && !(counts(r.m) && counts(r.im) && std::ranges::all_of(r.i, counts) && std::ranges::all_of(r.ii, counts))) throw std::runtime_error("body " + std::to_string(i) + " weighs so much or so little for its size that it can't be told in numbers");
    rests = rests || (b.mass > 0 && b.going == StiffSpeed{});
    out.start.push_back(m);
  }
  out.tries = rests && out.stiff.steps ? out.stiff.tries : 0;
  out.periods = periods_in(out.stiff.step);
  if (grids.empty()) grids.push_back(0);
  std::vector<Joint> joints;
  std::vector<Tie> ties;
  std::vector<std::uint32_t> names;
  hang_together(out);
  joints_of(out, bodies, joints, ties, names);
  out.ties = std::uint32_t(ties.size()), out.names = std::uint32_t(names.size());
  out.at.body = put(out.constant, bodies), out.at.shapes = put(out.constant, shapes), out.at.parts = put(out.constant, parts), out.at.grids = put(out.constant, grids);
  out.at.joints = put(out.constant, joints), out.at.ties = put(out.constant, ties), out.at.names = put(out.constant, names);
  out.constant.resize((out.constant.size() + 15) / 16 * 16);
  return out;
}

// ---- What a step is given, as bytes ---------------------------------------------------------------------------------

static_assert(sizeof(StiffLed) == 4 * 34);
struct GivenHead {
  std::array<float, 3> gravity{};
  std::uint32_t led = 0;
};
Bytes bytes_of(const StiffGiven& g) {
  const GivenHead head{g.gravity, std::uint32_t(g.led.size())};
  Bytes out(sizeof head + g.led.size() * sizeof(StiffLed));
  std::memcpy(out.data(), &head, sizeof head);
  if (!g.led.empty()) std::memcpy(out.data() + sizeof head, g.led.data(), g.led.size() * sizeof(StiffLed));
  return out;
}
StiffGiven given_of(std::span<const std::uint8_t> in) {
  GivenHead head;
  if (in.size() < sizeof head) throw std::runtime_error("a step of stiff bodies was given nothing");
  std::memcpy(&head, in.data(), sizeof head);
  if (in.size() != sizeof head + std::uint64_t(head.led) * sizeof(StiffLed)) throw std::runtime_error("a step of stiff bodies was given something else");
  StiffGiven g{head.gravity, std::vector<StiffLed>(head.led)};
  if (head.led) std::memcpy(g.led.data(), in.data() + sizeof head, head.led * sizeof(StiffLed));
  return g;
}

// ---- On the card ----------------------------------------------------------------------------------------------------

struct Kernels {
  std::shared_ptr<gpu::Pipeline> begin, widen, pairs, args, find, remember, recall, touch, move, end, back, stay, hold, hold_begin, hold_back, hold_stay;
};
Kernels kernels_on(gpu::Device& d) {
  using namespace shaders;
  Kernels k;
  Pipelines make(d, "stiff bodies");
  make(k.begin, stiff_move(), "stiffBegin"), make(k.widen, stiff_move(), "stiffWiden");
  make(k.pairs, stiff_touch(), "stiffPairs"), make(k.args, stiff_touch(), "stiffArgs"), make(k.find, stiff_touch(), "stiffFind");
  make(k.remember, stiff_touch(), "stiffRemember"), make(k.recall, stiff_touch(), "stiffRecall"), make(k.touch, stiff_touch(), "stiffTouch");
  make(k.move, stiff_move(), "stiffMove"), make(k.end, stiff_move(), "stiffEnd"), make(k.back, stiff_move(), "stiffBack"), make(k.stay, stiff_move(), "stiffStay");
  make(k.hold, stiff_hold(), "stiffHold"), make(k.hold_begin, stiff_hold(), "stiffHoldBegin"), make(k.hold_back, stiff_hold(), "stiffHoldBack");
  make(k.hold_stay, stiff_hold(), "stiffHoldStay");
  make.all();
  return k;
}

struct Course {
  std::uint32_t level = 0, good = 0;  // how often the small steps are halved; easy periods since they were
  std::uint32_t awake = 1;            // bodies that don't rest
  std::uint32_t moved = 0;            // whether something was led anywhere in the last step: where it stops, it is told once more
  std::array<float, 3> gravity{};     // as the last step had it: another wakes what rests
};
struct Stood {  // of a body, how the last step had it, and of one that is led where that left it
  std::uint32_t how = 0;
  StiffPose at;
  bool operator==(const Stood&) const = default;
};
static_assert(sizeof(Stood) == 32);
struct Kept {
  char magic[16];
  std::uint32_t bodies, touches, at, told, joints, ties;  // told: 1 where the last sample lies behind the rest: whether the next is the same hangs on it
  Course course;
};
constexpr char kMagic[16] = "pld.stiff/7";

// Where the counts are (stiff_scene.slang).
constexpr std::size_t kPairs = 1, kHits = 2, kHard = 3, kStray = 4, kOver = 5, kDone = 6, kNow = 7, kSwing = 8, kAwake = 9, kFast = 10, kTable = 11, kWrong = 12, kDeep = 13, kNear = 14, kBent = 16, kCounts = 20;

class StiffSolver final : public StiffPartner {
 public:
  /// `straight`: metres that a cloth in the same run lets a body leave its straight way in a period; 0: there is none. `grow`: how that run gets new room.
  StiffSolver(const Fixed& f, gpu::Device& d, double straight = 0, std::function<void()> grow = {}) : straight_(straight), grow_(std::move(grow)), f_(f), d_(d), k_(kernels_on(d)), n_(std::uint32_t(f.start.size())), groups_((n_ + 63) / 64), h_(f.stiff.step), whole_(f.periods), joints_(std::uint32_t(f.stiff.joints.size())), holds_(joints_ + 4 * f.ties) {
    if (!grow_) constant_ = resident(d, f.constant, "the bodies' shapes");
    periods_ = whole_, subs_ = kSmall;
    most_pairs_ = std::max(1024u, 16 * n_), most_hits_ = f.stiff.room ? std::clamp(f.stiff.room, 8u, kAnyHits) : std::max(16384u, 192 * n_);
    if (!grow_) make_room();
  }
  ~StiffSolver() override {
    own_.reset();
    if (constant_) constant_->retire();
  }

  void begin() override {
    course_ = {}, at_ = 0, told_.clear(), stood_.resize(n_);
    for (std::uint32_t i = 0; i < n_; ++i) stood_[i] = {0, f_.stiff.bodies[i].start};
    bring(f_.start, {}, std::vector<std::uint32_t>(holds_, 0));
  }

  void lay(const Of& of, bool kept) override {
    const std::uint64_t n = n_;
    if (kept) {
      o_.bodies = of(sizeof(Motion) * n), o_.count = of(4 * kCounts), o_.hits0 = of(sizeof(Touch) * std::uint64_t(most_hits_)), o_.hits1 = of(sizeof(Touch) * std::uint64_t(most_hits_)), o_.holds = of(4ull * std::max(holds_, 1u));
      return;
    }
    table_ = std::bit_ceil(2 * most_hits_);
    o_.placed = of(sizeof(Motion) * n), o_.before = of(sizeof(Motion) * n), o_.poses = of(sizeof(Pose) * n), o_.sums = of(56 * n), o_.stirred = of(4 * n), o_.near = of(4 * n), o_.among = of(4 * n), o_.strayed = of(4 * n);
    o_.pairs = of(8ull * most_pairs_), o_.table = of(4ull * table_), o_.held = of(4ull * std::max(holds_, 1u));
  }
  Card::Sizes sizes() const override {
    Card::Sizes s;
    s.record = sizeof(Scene) + (4ull * n_ + 15) / 16 * 16 + sizeof(Led) * n_;
    s.back = std::max<std::uint64_t>({sizeof(Motion) * n_, kPiece, 4ull * holds_, 256}), s.from = std::max<std::uint64_t>({sizeof(Motion) * n_, kPiece, 4ull * holds_});
    s.at_once = std::clamp(12'000'000u / most_hits_, 24u, 240u);
    return s;
  }
  void sit(Card* card) override { card_ = card, turn_ = turn0_ = 0; }
  const Bytes& constant() const override { return f_.constant; }

  void take(std::span<const std::uint8_t> given) override {
    given_ = given_of(given);
    read_given();
    before_ = course_, turn0_ = turn_;
    wake_ = wake_ || given_.gravity != course_.gravity;
    course_.gravity = given_.gravity;
    measures_ = {}, swing_ = 0, hard_ = false;
    if (straight_ > 0) card_->fill(o_.strayed, 4ull * n_, 0);
  }
  void undo(bool all) override {
    turn_ = turn0_;
    if (all) course_ = before_;
    ready();
  }
  void cut(std::uint32_t periods, std::uint32_t subs) override {
    if (measures_.again > 400) throw std::runtime_error("a step of the bodies did not come to an end");
    periods_ = periods, subs_ = subs, first_ = 0;
    card_->flush();  // the record that is written with what follows has this step's numbers
    card_->fill(o_.count + 4 * kHard, 12, ~0u), card_->fill(o_.count + 4 * kDone, 4, 0), card_->fill(o_.count + 4 * kSwing, 12, 0), card_->fill(o_.count + 4 * kWrong, 12, 0), card_->fill(o_.count + 4 * kBent, 4, 0);
  }
  Verdict told(bool anew) override {
    const std::array<std::uint32_t, kCounts> count = counts();
    if (count[kTable]) throw std::runtime_error("the table of the bodies' touches was too small");
    // A step that was too long is taken back, whatever came of it.
    if (count[kWrong] && !anew && (count[kHard] == ~0u || course_.level >= kFinest)) throw std::runtime_error("the bodies blew up: " + std::to_string(count[kWrong]) + " of them are no numbers");
    done_ = count[kDone];
    measures_.touching = count[kNear], measures_.fastest = std::bit_cast<float>(count[kFast]), course_.awake = count[kAwake];
    measures_.shortest = h_ / periods_ / subs_;
    over_pairs_ = count[kOver] != ~0u && count[kPairs] > most_pairs_ ? count[kPairs] : 0, over_hits_ = count[kOver] != ~0u && count[kHits] > most_hits_ ? count[kHits] : 0;
    swing_ = std::max(swing_, std::bit_cast<float>(count[kSwing]));
    Verdict v;
    v.longer = count[kOver] != ~0u, v.shorter = count[kBent] != 0;
    v.finer = count[kHard] != ~0u && count[kHard] <= count[kStray] && course_.level < kFinest, v.again = count[kHard] != ~0u || count[kStray] != ~0u;
    if (!v.good()) ++measures_.again;
    return v;
  }
  void lengthen() override {
    if (over_pairs_ > kAnyPairs || over_hits_ > kAnyHits) throw std::runtime_error("the bodies nearly touch in " + std::to_string(over_hits_ / 1000) + " thousand places, which is more than a card can go over at once");
    if (over_pairs_) most_pairs_ = std::min(over_pairs_ + over_pairs_ / 2, kAnyPairs);
    if (over_hits_) most_hits_ = std::min(over_hits_ + over_hits_ / 2, kAnyHits);
  }
  void halved() override { ++course_.level, course_.good = 0, hard_ = true; }
  std::uint32_t small() const override { return whole_ * (kSmall << course_.level); }
  void went() override {
    if (measures_.fastest > kFastest) throw std::runtime_error("the bodies blew up: one goes " + std::to_string(int(measures_.fastest)) + " m/s");
    if (!hard_ && swing_ * 4 < .7f * kAllow && course_.level && (course_.good += whole_) >= kEasy) --course_.level, course_.good = 0;
    course_.moved = led_on_, stood_ = next_;
    if (++at_ == f_.tries) stay();
  }
  void stand(std::span<const std::uint8_t> given) override {
    take(given), course_ = before_;
    cut(whole_, kSmall);
    Push p;
    p.a[0] = float(h_), p.a[2] = 1;
    push(k_.begin, p, {groups_});
  }

  /// One period, as though all went well with those before it: after one that doesn't, the card does nothing of the rest.
  void open(std::uint32_t j) override {
    Push p = of_period(j);
    p.at = (j - first_) * subs_ + 1, p.last = j == 0;
    push(k_.begin, p, {groups_});
    if (holds_) push(k_.hold_begin, p, in_rows(holds_));
    p.last = 0, p.which = 1;
    push(k_.pairs, p, {n_}), push(k_.widen, p, {groups_});
    p.which = 2;
    push(k_.args, p, {1}, true);
    card_->fill(o_.table, 4ull * table_, 0);
    turn_ ^= 1;
    push(k_.remember, p, {1, 1});
    p.which = 0;
    push(k_.pairs, p, {n_});
    push(k_.args, p, {1}, true);
    push(k_.find, p, {1, 0});
    p.which = 1;
    push(k_.args, p, {1}, true);
    push(k_.recall, p, {1, 1});
  }
  void touch(std::uint32_t j, std::uint32_t i) override {
    push(k_.touch, of_step(j, i), {1, 1});
    if (joints_) push(k_.hold, of_step(j, i), in_rows(joints_));
  }
  void move(std::uint32_t j, std::uint32_t i) override { push(k_.move, of_step(j, i), {groups_}); }
  void close(std::uint32_t j) override {
    Push p = of_step(j, subs_ - 1);
    ++p.at, p.last = j + 1 == periods_;
    push(k_.end, p, {groups_});
  }
  bool leave(const Stop& stop) override { return std::exchange(sent_, false) && stop && stop(); }

  bool step(std::span<const std::uint8_t> given, const Stop& stop) override {
    const bool moved = course_.moved, trying = at_ < f_.tries;
    take(given);
    if (course_.awake || (!trying && (wake_ || moves_ || moved))) {
      card_->save();
      const auto undone = [&] {
        turn_ = turn0_;
        card_->load(), ready();
      };
      for (std::uint32_t done = 0, all = whole_ << kFiner; done < all;) {  // in the shortest periods there are
        const std::uint32_t finer = std::min(course_.level - std::min(course_.level, 1u), kFiner), each = 1u << (kFiner - finer);
        cut(whole_ << finer, kSmall << (course_.level - finer));
        first_ = done / each;
        const std::uint32_t from = turn_;
        if (!periods(stop)) {
          card_->finish();
          undone(), course_ = before_;
          card_->finish();
          return false;
        }
        const Verdict v = told(false);
        done += done_ * each, turn_ = from ^ (done_ & 1);
        if (v.longer) {  // a list that ran over is made longer, and the step begun again
          undone(), course_ = before_;
          const Bytes state = keep();
          lengthen(), make_room(), restore(state);
          return step(given, stop);
        }
        if (done == all) break;
        if (v.finer) halved();
        card_->run(k_.back, Push{}, {groups_});
        if (holds_) card_->run(k_.hold_back, Push{}, in_rows(holds_));
        ready();
      }
    }
    went();
    return true;
  }

  std::vector<Block> samples() override {
    const std::vector<Motion> now = motions();
    std::vector<float> all;
    all.reserve(kNumbers * now.size());
    for (std::uint32_t i = 0; i < n_; ++i) {
      const Motion& m = now[i];
      const double dd = double(m.d[0]) * m.d[0] + double(m.d[1]) * m.d[1] + double(m.d[2]) * m.d[2];
      const Q4 q = whole(times({m.Q[0], m.Q[1], m.Q[2], m.Q[3]}, {std::sqrt(std::max(1 - dd, 0.)), m.d[0], m.d[1], m.d[2]}));
      const std::uint32_t shape = f_.stiff.bodies[i].shape;
      const Q4 turn = times(q, back(f_.axes[shape]));
      const V arm = turned(turn, f_.middle(i)), spin = turned(q, {m.w[0], m.w[1], m.w[2]}), c = cross(spin, arm);
      for (std::size_t k = 0; k < 3; ++k) all.push_back(float(double(m.X[k]) + m.u[k] - arm[k]));
      for (const std::size_t k : {1, 2, 3, 0}) all.push_back(float(turn[k]));
      for (std::size_t k = 0; k < 3; ++k) all.push_back(float(m.v[k] - c[k]));
      for (const double v : spin) all.push_back(float(v));
    }
    Block out;
    if (all == told_) {
      out.same = true;
      return {out};
    }
    out.bytes.resize(4 * all.size());
    std::memcpy(out.bytes.data(), all.data(), out.bytes.size());
    out.low.fill(1e30f), out.high.fill(-1e30f);
    for (std::uint32_t i = 0; i < n_; ++i)
      for (std::size_t k = 0; k < 3; ++k) {
        const float reach = float(f_.reach(i)), at = now[i].X[k] + now[i].u[k];
        out.low[k] = std::min(out.low[k], at - reach), out.high[k] = std::max(out.high[k], at + reach);
        out.fastest[k] = std::max(out.fastest[k], std::abs(now[i].v[k]) + reach * std::sqrt(now[i].w[0] * now[i].w[0] + now[i].w[1] * now[i].w[1] + now[i].w[2] * now[i].w[2]));
      }
    told_ = std::move(all);
    return {out};
  }

  Bytes keep() override {
    const std::vector<Motion> now = motions();
    const std::uint32_t many = std::min(counts()[kNow], most_hits_);
    std::vector<Touch> touches(many);
    for (std::uint64_t from = 0, end = sizeof(Touch) * std::uint64_t(many); from < end; from += kPiece) {
      const std::uint64_t piece = std::min(kPiece, end - from);
      card_->read((turn_ ? o_.hits1 : o_.hits0) + from, piece);
      const Bytes back = card_->finish();
      std::memcpy(reinterpret_cast<std::uint8_t*>(touches.data()) + from, back.data(), piece);
    }
    std::vector<std::uint32_t> holds(holds_);
    if (holds_) {
      card_->read(o_.holds, 4ull * holds_);
      const Bytes back = card_->finish();
      std::memcpy(holds.data(), back.data(), 4ull * holds_);
    }
    std::erase_if(touches, [](const Touch& t) { return t.held < 0; });  // it would be found again as it was
    std::ranges::sort(touches, [](const Touch& a, const Touch& b) { return std::tie(a.a, a.b, a.part) < std::tie(b.a, b.b, b.part); });
    Kept head{};
    std::memcpy(head.magic, kMagic, sizeof kMagic);
    head.bodies = n_, head.touches = std::uint32_t(touches.size()), head.at = at_, head.told = !told_.empty(), head.course = course_, head.joints = joints_, head.ties = f_.ties;
    const std::size_t each = sizeof(Motion) * n_, stood = sizeof(Stood) * n_, hits = sizeof(Touch) * touches.size(), tied = 4ull * holds_;
    Bytes out(sizeof head + each + stood + hits + tied + 4 * told_.size());
    std::memcpy(out.data(), &head, sizeof head), std::memcpy(out.data() + sizeof head, now.data(), each), std::memcpy(out.data() + sizeof head + each, stood_.data(), stood);
    if (!touches.empty()) std::memcpy(out.data() + sizeof head + each + stood, touches.data(), hits);
    if (holds_) std::memcpy(out.data() + sizeof head + each + stood + hits, holds.data(), tied);
    if (!told_.empty()) std::memcpy(out.data() + sizeof head + each + stood + hits + tied, told_.data(), 4 * told_.size());
    return out;
  }

  bool longer_for(std::span<const std::uint8_t> kept) override {
    Kept head{};
    if (kept.size() < sizeof head) return false;
    std::memcpy(&head, kept.data(), sizeof head);
    if (head.touches <= most_hits_ || head.touches > kAnyHits) return false;
    most_hits_ = std::min(head.touches + head.touches / 2, kAnyHits);
    return true;
  }
  void restore(std::span<const std::uint8_t> kept) override {
    Kept head{};
    if (kept.size() < sizeof head) throw std::runtime_error("no state of these bodies");
    std::memcpy(&head, kept.data(), sizeof head);
    if (std::memcmp(head.magic, kMagic, sizeof kMagic) != 0 || head.bodies != n_ || head.touches > kAnyHits || head.course.level > kFinest || head.told > 1 || head.joints != joints_ || head.ties != f_.ties || kept.size() != sizeof head + (sizeof(Motion) + sizeof(Stood)) * n_ + sizeof(Touch) * std::uint64_t(head.touches) + 4ull * holds_ + 4ull * kNumbers * n_ * head.told)
      throw std::runtime_error("no state of these bodies");
    std::vector<Motion> now(n_);
    std::vector<Touch> touches(head.touches);
    std::memcpy(now.data(), kept.data() + sizeof head, sizeof(Motion) * n_);
    stood_.resize(n_), std::memcpy(stood_.data(), kept.data() + sizeof head + sizeof(Motion) * n_, sizeof(Stood) * n_);
    if (head.touches) std::memcpy(touches.data(), kept.data() + sizeof head + (sizeof(Motion) + sizeof(Stood)) * n_, sizeof(Touch) * touches.size());
    std::vector<std::uint32_t> holds(holds_);
    if (holds_) std::memcpy(holds.data(), kept.data() + sizeof head + (sizeof(Motion) + sizeof(Stood)) * n_ + sizeof(Touch) * touches.size(), 4ull * holds_);
    if (longer_for(kept)) make_room();
    course_ = head.course, at_ = head.at, told_.resize(std::size_t(kNumbers) * n_ * head.told);
    if (head.told) std::memcpy(told_.data(), kept.data() + kept.size() - 4 * told_.size(), 4 * told_.size());
    bring(now, touches, holds);
  }

  Measures measures() const override { return measures_; }

  void lasts(double seconds) override {
    if (seconds == h_) return;
    h_ = seconds, whole_ = periods_in(seconds);
    card_->flush();  // what is gathered reads the record with its own length
  }
  std::vector<StiffNow> now() override {
    const std::vector<Motion> m = motions();
    std::vector<StiffNow> out(n_);
    for (std::uint32_t i = 0; i < n_; ++i) {
      const StiffBody& b = f_.stiff.bodies[i];
      const double dd = double(m[i].d[0]) * m[i].d[0] + double(m[i].d[1]) * m[i].d[1] + double(m[i].d[2]) * m[i].d[2];
      const Q4 q = whole(times({m[i].Q[0], m[i].Q[1], m[i].Q[2], m[i].Q[3]}, {std::sqrt(std::max(1 - dd, 0.)), m[i].d[0], m[i].d[1], m[i].d[2]}));
      StiffNow& o = out[i];
      const double half = m[i].step / 2;  // a speed is half a small step behind
      V w;
      for (std::size_t k = 0; k < 3; ++k) o.at[k] = double(m[i].X[k]) + m[i].u[k], o.v[k] = m[i].v[k] + half * m[i].gain[k], w[k] = m[i].w[k] + half * m[i].twirl[k];
      o.w = turned(q, w), o.turn = times(q, back(f_.axes[b.shape]));
      const auto& weights = reinterpret_cast<const Body*>(f_.constant.data() + f_.at.body)[i];
      o.light = weights.im;
      // Rows of its main axes in the run's space.
      const V x = turned(q, {1, 0, 0}), y = turned(q, {0, 1, 0}), z = turned(q, {0, 0, 1});
      for (std::size_t k = 0; k < 3; ++k)
        for (std::size_t j = 0; j < 3; ++j) o.whirl[3 * k + j] = x[k] * x[j] * weights.ii[0] + y[k] * y[j] * weights.ii[1] + z[k] * z[j] * weights.ii[2];
      o.middle = f_.middle(i);
    }
    return out;
  }

 private:
  static constexpr std::uint64_t kPiece = sizeof(Touch) << 17;  // bytes at a time, of the touches that go to and fro with a state

  template <class T>
  static std::span<const std::uint8_t> raw(const std::vector<T>& v) { return {reinterpret_cast<const std::uint8_t*>(v.data()), v.size() * sizeof(T)}; }

  void make_room() {
    if (grow_) return grow_();
    own_.reset();
    std::uint64_t at = 0;
    const Of of = [&](std::uint64_t bytes) {
      const std::uint64_t here = at;
      at = (at + bytes + 255) / 256 * 256;
      return here;
    };
    lay(of, true);
    const std::uint64_t kept = at;
    lay(of, false);
    Card::Sizes s = sizes();
    s.state = at, s.kept = kept;
    try {
      own_ = std::make_unique<Card>(d_, s, constant_);
    } catch (const std::runtime_error& e) {
      throw std::runtime_error(std::to_string(n_) + " bodies with " + std::to_string(most_hits_ / 1000) + " thousand places where they nearly touch take " + std::to_string((at + kept) >> 20) + " MB of the card, which it has not free (" + e.what() + ")");
    }
    own_->record = [this](std::span<std::byte> to, const Card::Places& p) { write_record(to, p); };
    sit(own_.get());
  }

  void bring(const std::vector<Motion>& bodies, const std::vector<Touch>& touches, const std::vector<std::uint32_t>& holds) {
    turn_ = 0;
    card_->fill(o_.count, 4 * kCounts, 0), card_->fill(o_.count + 4 * kHard, 12, ~0u), card_->fill(o_.strayed, 4ull * n_, 0);
    card_->write(o_.placed, raw(f_.start)), card_->write(o_.bodies, raw(bodies));
    if (holds_) card_->write(o_.holds, raw(holds));
    if (!touches.empty()) card_->write(o_.hits0, raw(touches)), card_->fill(o_.count + 4 * kNow, 4, std::uint32_t(touches.size()));
    ready();
    card_->finish();
  }
  // The arguments by which the touches that there are will be read.
  void ready() {
    card_->fill(o_.count + 4 * kHard, 12, ~0u);
    Push p;
    p.which = 1;
    push(k_.args, p, {1}, true);
  }
  // Everything back to where it was put, what stayed there at rest.
  void stay() {
    card_->fill(o_.stirred, 4ull * n_, 0);
    if (joints_) push(k_.hold_stay, {}, in_rows(joints_));
    push(k_.stay, {}, {groups_});
    if (holds_) card_->fill(o_.holds, 4ull * holds_, 0);
    card_->fill(o_.count + 4 * kNow, 4, 0);
    ready();
    course_ = {0, 0, 1, 0, course_.gravity}, told_.clear();
    card_->finish();
  }

  void read_given() {
    roles_.assign(n_, 0), led_.clear(), led_on_ = wake_ = false, next_ = stood_;
    for (Stood& s : next_) s.how = 0;
    for (const StiffLed& l : given_.led) {
      if (l.body >= n_) throw std::runtime_error("a step of stiff bodies names a body that there is not");
      if (roles_[l.body]) throw std::runtime_error("a step of stiff bodies says twice how body " + std::to_string(l.body) + " is led");
      for (const auto& v : {l.at0.place, l.at1.place, l.going0.speed, l.going0.spin, l.going1.speed, l.going1.spin, l.push, l.twist})
        for (const float x : v)
          if (!std::isfinite(x)) throw std::runtime_error("a step of stiff bodies leads body " + std::to_string(l.body) + " nowhere, or pushes it by no number");
      Led r;
      r.how = std::uint32_t(l.how), r.push = l.push, r.twist = l.twist;
      if (l.how == StiffLed::How::Led || l.how == StiffLed::How::Thrown) {
        const bool led = l.how == StiffLed::How::Led;
        const State a = state_of(f_, l.body, l.at0, l.going0), b = led ? state_of(f_, l.body, l.at1, l.going1) : a;
        const double side = a.q[0] * b.q[0] + a.q[1] * b.q[1] + a.q[2] * b.q[2] + a.q[3] * b.q[3] < 0 ? -1 : 1;
        const auto rate = [](const State& s, double k) {
          const Q4 q = times({0, s.w[0], s.w[1], s.w[2]}, s.q);
          return std::array<float, 4>{float(k * q[0] / 2), float(k * q[1] / 2), float(k * q[2] / 2), float(k * q[3] / 2)};
        };
        r.x0 = f3(a.x), r.v0 = f3(a.v), r.x1 = f3(b.x), r.v1 = f3(b.v), r.q0 = f4(a.q), r.r0 = rate(a, 1), r.q1 = f4({side * b.q[0], side * b.q[1], side * b.q[2], side * b.q[3]}), r.r1 = rate(b, side);
      }
      // What is led stands still where nothing of it changes: then the others may rest on it.
      led_on_ = led_on_ || (l.how == StiffLed::How::Led ? !(l.at0 == l.at1 && l.going0 == StiffSpeed{} && l.going1 == StiffSpeed{}) : l.push != V3{} || l.twist != V3{});
      led_.push_back(r), roles_[l.body] = std::uint32_t(led_.size());
    }
    // Who is let go or comes in this step doesn't rest yet. And what stood on or leaned against one that is gone, or that is elsewhere
    // at once, does no longer: nothing touches there that could tell it.
    moves_ = led_on_;
    for (const StiffLed& l : given_.led) {
      Stood& s = next_[l.body];
      s.how = std::uint32_t(l.how);
      wake_ = wake_ || (l.how == StiffLed::How::Away ? stood_[l.body].how != s.how : l.how == StiffLed::How::Led && !alike(l.at0, s.at));
      if (l.how == StiffLed::How::Led) s.at = l.at1;
    }
    for (std::uint32_t i = 0; i < n_ && !moves_; ++i) moves_ = next_[i].how != stood_[i].how;
  }

  void write_record(std::span<std::byte> to, const Card::Places& p) const override {
    Scene s{};
    const auto state = [&](std::uint64_t at) { return p.state + at; };
    s.bodies = state(o_.bodies), s.hits0 = state(o_.hits0), s.hits1 = state(o_.hits1), s.count = state(o_.count), s.before = state(o_.before), s.poses = state(o_.poses), s.sums = state(o_.sums);
    s.stirred = state(o_.stirred), s.near = state(o_.near), s.among = state(o_.among), s.strayed = state(o_.strayed), s.pairs = state(o_.pairs), s.table = state(o_.table), s.placed = state(o_.placed), s.holds = state(o_.holds), s.held = state(o_.held);
    s.body = p.constant + f_.at.body, s.shapes = p.constant + f_.at.shapes, s.parts = p.constant + f_.at.parts, s.grids = p.constant + f_.at.grids, s.joints = p.constant + f_.at.joints, s.ties = p.constant + f_.at.ties, s.names = p.constant + f_.at.names;
    s.jointN = joints_, s.tieN = f_.ties, s.namesN = f_.names, s.holdN = holds_;
    s.roles = p.record + sizeof(Scene), s.led = s.roles + (4ull * n_ + 15) / 16 * 16, s.turns = p.turns;
    s.bodyN = n_, s.tableN = table_, s.maxPairs = most_pairs_, s.maxHits = most_hits_;
    s.gravity = given_.gravity, s.T = float(h_ / periods_), s.dt = float(h_ / periods_ / subs_), s.straight = at_ < f_.tries ? 0 : float(straight_), s.allow = kAllow, s.most = course_.level >= kFinest, s.wake = wake_, s.trying = at_ < f_.tries;
    std::memcpy(to.data(), &s, sizeof s);
    if (roles_.size() == n_) std::memcpy(to.data() + sizeof s, roles_.data(), 4ull * n_);
    else std::memset(to.data() + sizeof s, 0, 4ull * n_);
    if (!led_.empty()) std::memcpy(to.data() + sizeof s + (4ull * n_ + 15) / 16 * 16, led_.data(), led_.size() * sizeof(Led));
  }

  /// The groups that go over so many, as stiff_scene.slang's inRows counts them: some cards take no more than kAcross along one axis.
  static Card::Groups in_rows(std::uint32_t many) {
    constexpr std::uint32_t kAcross = 65535;
    const std::uint32_t groups = many / 64 + (many % 64 != 0);
    return {.x = std::min(groups, kAcross), .y = groups / kAcross + (groups % kAcross != 0)};
  }
  void push(const std::shared_ptr<gpu::Pipeline>& kernel, Push p, Card::Groups groups, bool turns = false) {
    p.turn = turn_;
    card_->run(kernel, p, groups, turns);
    if (card_->full()) card_->flush(), sent_ = true;
  }
  std::array<std::uint32_t, kCounts> counts() {
    card_->read(o_.count, 4 * kCounts);
    const Bytes back = card_->finish();
    std::array<std::uint32_t, kCounts> out{};
    std::memcpy(out.data(), back.data(), std::min(back.size(), sizeof out));
    return out;
  }
  std::vector<Motion> motions() {
    card_->read(o_.bodies, sizeof(Motion) * n_);
    const Bytes back = card_->finish();
    std::vector<Motion> out(n_);
    std::memcpy(out.data(), back.data(), sizeof(Motion) * n_);
    return out;
  }

  Push of_period(std::uint32_t j) const {
    Push p;
    p.a[0] = float(h_), p.a[1] = float(double(j) / periods_), p.a[2] = float(double(j + 1) / periods_);
    return p;
  }
  Push of_step(std::uint32_t j, std::uint32_t i) const {
    Push p = of_period(j);
    p.which = i, p.at = (j - first_) * subs_ + i + 1, p.last = j + 1 == periods_ && i + 1 == subs_;
    return p;
  }
  // The step's periods from `first_` on.
  bool periods(const Stop& stop) {
    for (std::uint32_t j = first_; j < periods_; ++j) {
      if (stop && stop()) return false;
      open(j);
      for (std::uint32_t i = 0; i < subs_; ++i) {
        touch(j, i), move(j, i);
        if (leave(stop)) return false;
      }
      close(j);
    }
    return true;
  }

  const double straight_;
  const std::function<void()> grow_;
  const Fixed& f_;
  gpu::Device& d_;
  const Kernels k_;
  const std::uint32_t n_, groups_;
  double h_;  // seconds of a step
  std::uint32_t whole_;  // and its periods at least
  const std::uint32_t joints_, holds_;  // and of what these keep: a number for each, one for each tie, and three
  std::shared_ptr<gpu::ResidentRange> constant_;
  std::unique_ptr<Card> own_;  // where nobody else is on it
  Card* card_ = nullptr;
  struct {
    std::uint64_t bodies, hits0, hits1, count, before, poses, sums, stirred, near, among, strayed, pairs, table, placed, holds, held;
  } o_{};
  std::uint32_t most_pairs_ = 0, most_hits_ = 0, table_ = 0;
  Course course_, before_;
  std::uint32_t turn_ = 0, at_ = 0, turn0_ = 0;  // 0: as the step began
  std::uint32_t periods_ = 1, subs_ = 1, first_ = 0, done_ = 0;  // of the step, in how many; from which on it is worked out now, and how many of them went well
  std::uint32_t over_pairs_ = 0, over_hits_ = 0;  // how long a list should have been that ran over; 0: it didn't
  float swing_ = 0;    // the fastest of the step
  bool hard_ = false;  // whether its small steps were too long at first
  bool wake_ = false, moves_ = false, led_on_ = false, sent_ = false;
  StiffGiven given_;
  std::vector<std::uint32_t> roles_;
  std::vector<Led> led_;
  std::vector<Stood> stood_, next_;
  std::vector<float> told_;  // the last sample that this solver gave
  Measures measures_;
};

// ---- The plan -------------------------------------------------------------------------------------------------------

class StiffPlan final : public Plan {
 public:
  StiffPlan(Stiff stiff, std::function<StiffGiven(std::uint32_t)> given) : f_(fixed_of(std::move(stiff))), given_(std::move(given)) {
    settle = f_.tries, steps = f_.stiff.steps, a_second = std::uint32_t(std::lround(1 / f_.stiff.step));
  }
  ir::Hash start() const override {
    Bytes all;
    const auto add = [&](const void* p, std::size_t n) { all.insert(all.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
    const auto number = [&](double v) { add(&v, sizeof v); };
    const std::string_view text = kStiffText;
    add(text.data(), text.size());
    for (const auto& m : {shaders::stiff_touch(), shaders::stiff_move(), shaders::stiff_hold()}) {
      const ir::Hash spirv = ir::blake3(m->spirv), msl = ir::blake3({reinterpret_cast<const std::uint8_t*>(m->msl.data()), m->msl.size()});
      add(spirv.bytes.data(), 32), add(msl.bytes.data(), 32);
    }
    number(f_.stiff.step), number(f_.tries), number(double(f_.stiff.shapes.size())), number(double(f_.stiff.bodies.size()));
    for (const StiffShape& s : f_.stiff.shapes) {
      number(double(s.kind)), number(s.open), number(s.back), number(s.cells), number(double(s.points.size())), number(double(s.faces.size()));
      add(s.size.data(), 12), add(s.points.data(), s.points.size() * 12), add(s.faces.data(), s.faces.size() * 12);
    }
    for (const StiffBody& b : f_.stiff.bodies) {
      number(b.shape), number(b.size), number(b.mass), number(b.friction), number(b.bounce), number(b.roll);
      add(&b.start, sizeof b.start), add(&b.going, sizeof b.going);
    }
    number(double(f_.stiff.joints.size()));
    for (const StiffJoint& q : f_.stiff.joints) {
      number(q.a), number(q.b), number(q.slack), number(q.most), number(q.slows), number(q.eases), number(q.meets), number(q.stiff), number(double(q.ties.size()));
      add(q.way.data(), 12), add(q.ties.data(), q.ties.size() * sizeof(StiffTie));
    }
    return ir::blake3(all);
  }
  Bytes given(std::uint32_t n) const override {
    return n > settle ? bytes_of(given_(n - settle)) : standing(true);
  }
  /// `tried`: what stays where it was put while nothing goes on: what the scene leads stands still, and what is on its way isn't there.
  /// Else all are there and none moves.
  Bytes standing(bool tried) const {
    StiffGiven g = steps ? given_(1) : StiffGiven{};
    std::erase_if(g.led, [&](const StiffLed& l) { return l.how == StiffLed::How::Loose; });
    std::vector<char> named(f_.stiff.bodies.size(), 0);
    for (StiffLed& l : g.led) {
      if (l.body < named.size()) named[l.body] = 1;
      l.at1 = l.at0, l.going0 = l.going1 = {};
      if (!tried && l.how == StiffLed::How::Thrown) l.how = StiffLed::How::Led;
    }
    for (std::uint32_t i = 0; tried && i < f_.stiff.bodies.size(); ++i) {
      if (named[i] || !(f_.stiff.bodies[i].mass > 0) || f_.stiff.bodies[i].going == StiffSpeed{}) continue;
      StiffLed l;
      l.body = i, l.how = StiffLed::How::Away;
      g.led.push_back(l);
    }
    return bytes_of(g);
  }
  std::unique_ptr<Solver> solver(gpu::Device* card) const override {
    if (!card) throw std::runtime_error("stiff bodies are worked out on a card, and there is none");
    return std::make_unique<StiffSolver>(f_, *card);
  }
  std::unique_ptr<StiffPartner> partner(gpu::Device& d, double straight, std::function<void()> grow) const { return std::make_unique<StiffSolver>(f_, d, straight, std::move(grow)); }

  const Fixed& fixed() const { return f_; }

 private:
  const Fixed f_;
  const std::function<StiffGiven(std::uint32_t)> given_;
};

// ---- What reaches into what where they begin ------------------------------------------------------------------------

/// Of what is told by its numbers.
double far_from(StiffShape::Kind kind, const std::array<float, 3>& size, const V& x) {
  if (kind == StiffShape::Kind::Ball) return std::hypot(x[0], x[1], x[2]) - size[0];
  if (kind == StiffShape::Kind::Rod) return std::hypot(x[0], x[1], std::max(std::abs(x[2]) - size[1], 0.)) - size[0];
  const V q = kind == StiffShape::Kind::Can ? V{std::hypot(x[0], x[1]) - size[0], -1e9, std::abs(x[2]) - size[1]} : V{std::abs(x[0]) - size[0], std::abs(x[1]) - size[1], std::abs(x[2]) - size[2]};
  const double out = std::hypot(std::max(q[0], 0.), std::max(q[1], 0.), std::max(q[2], 0.));
  return out > 0 ? out : std::max({q[0], q[1], q[2]});
}
/// How far a place is from a shape's skin, by its main axes: stiff_scene.slang's farFrom, as well as it is told near the skin and inside.
double far_from(const Solid& s, const V& x) {
  if (s.kind != StiffShape::Kind::Mesh) return far_from(s.kind, s.size, x);
  std::uint32_t piece[3], at[3], wide[3];
  double f[3];
  for (std::size_t k = 0; k < 3; ++k) {
    const double q = (x[k] - s.far.low[k]) / s.far.cell;
    if (!(q > 0) || !(q < 8. * s.far.across[k])) return 1e30;  // beside it
    piece[k] = std::min(std::uint32_t(q) / 8, s.far.across[k] - 1), f[k] = q - 8. * piece[k];
  }
  const std::uint32_t fine = s.far.table[piece[0] + s.far.across[0] * (piece[1] + std::size_t(s.far.across[1]) * piece[2])];
  for (std::size_t k = 0; k < 3; ++k) {
    if (fine != ~0u) at[k] = std::min(std::uint32_t(f[k]), 7u), f[k] -= at[k], wide[k] = 9;
    else at[k] = piece[k], f[k] /= 8, wide[k] = s.far.across[k] + 1;
  }
  const float* const v = fine != ~0u ? s.far.fine.data() + 729 * std::size_t(fine) : s.far.coarse.data();
  double sum = 0;
  for (std::uint32_t c = 0; c < 8; ++c)
    sum += v[at[0] + (c & 1) + std::size_t(wide[0]) * (at[1] + (c >> 1 & 1) + std::size_t(wide[1]) * (at[2] + (c >> 2 & 1)))] * (c & 1 ? f[0] : 1 - f[0]) * (c & 2 ? f[1] : 1 - f[1]) * (c & 4 ? f[2] : 1 - f[2]);
  return sum;
}
/// `whole`: of each body, whose it is, where only those of the same are looked at, and none of ~0. Empty: all.
std::vector<StiffOverlap> overlaps_of(const Fixed& f, const std::vector<std::uint32_t>& whole) {
  const std::size_t n = f.start.size();
  std::vector<std::uint32_t> order(n);
  std::iota(order.begin(), order.end(), 0u);
  const auto reach = [&](std::uint32_t i) { return f.reach(i); };
  const auto low = [&](std::uint32_t i) { return f.start[i].X[0] - reach(i); };
  std::ranges::sort(order, {}, low);
  std::set<std::pair<std::uint32_t, std::uint32_t>> joined;
  for (const StiffJoint& q : f.stiff.joints)
    if (!q.meets) joined.insert(std::minmax(q.a, q.b));
  std::vector<StiffOverlap> out;
  const auto deep_in = [&](std::uint32_t a, std::uint32_t b) {  // a's parts in b
    const Motion &m = f.start[a], &o = f.start[b];
    const Solid &s = f.solid(a), &t = f.solid(b);
    const double large = f.stiff.bodies[a].size, wide = f.stiff.bodies[b].size;
    double deep = 0;
    for (const Part& p : s.parts)
      for (int k = 0; k <= 4; ++k) {
        const double w = k / 4.;
        V x;
        for (std::size_t j = 0; j < 3; ++j) x[j] = p.bend > 0 ? p.c[j] + p.u[j] * std::cos(p.bend * w) + p.v[j] * std::sin(p.bend * w) : p.c[j] + p.u[j] * w, x[j] *= large;
        x = turned({m.Q[0], m.Q[1], m.Q[2], m.Q[3]}, x);
        for (std::size_t j = 0; j < 3; ++j) x[j] += double(m.X[j]) - o.X[j];
        x = turned(back(Q4{o.Q[0], o.Q[1], o.Q[2], o.Q[3]}), x);
        deep = std::max(deep, p.r * large - wide * far_from(t, {x[0] / wide, x[1] / wide, x[2] / wide}));
      }
    return deep;
  };
  std::vector<std::uint32_t> open;  // those whose reach goes on
  for (const std::uint32_t i : order) {
    std::erase_if(open, [&](std::uint32_t j) { return f.start[j].X[0] + reach(j) < low(i); });
    for (const std::uint32_t j : open) {
      if (!(f.stiff.bodies[i].mass > 0) && !(f.stiff.bodies[j].mass > 0)) continue;
      if (!whole.empty() && (whole[i] == ~0u || whole[i] != whole[j])) continue;
      if (joined.contains(std::minmax(i, j))) continue;
      if (std::hypot(double(f.start[i].X[1]) - f.start[j].X[1], double(f.start[i].X[2]) - f.start[j].X[2]) > reach(i) + reach(j)) continue;
      const double deep = std::max(deep_in(i, j), deep_in(j, i));
      if (deep > .01 * std::min(reach(i), reach(j))) out.push_back({std::min(i, j), std::max(i, j), deep});
    }
    open.push_back(i);
  }
  std::ranges::sort(out, [](const StiffOverlap& a, const StiffOverlap& b) { return std::pair(a.a, a.b) < std::pair(b.a, b.b); });
  return out;
}

}  // namespace

std::unique_ptr<Plan> stiff_plan(Stiff stiff, std::function<StiffGiven(std::uint32_t)> given, std::vector<StiffOverlap>* overlaps) {
  auto plan = std::make_unique<StiffPlan>(std::move(stiff), std::move(given));
  if (overlaps) *overlaps = overlaps_of(plan->fixed(), {});
  return plan;
}
std::unique_ptr<StiffPartner> stiff_partner(const Plan& plan, gpu::Device& d, double straight, std::function<void()> grow) { return dynamic_cast<const StiffPlan&>(plan).partner(d, straight, std::move(grow)); }
Bytes stiff_bytes(const StiffGiven& given) { return bytes_of(given); }
StiffGiven stiff_told(std::span<const std::uint8_t> bytes) { return given_of(bytes); }
Bytes stiff_standing(const Plan& plan) { return dynamic_cast<const StiffPlan&>(plan).standing(false); }
std::vector<std::array<float, 3>> stiff_places(const Plan& plan, std::uint32_t body, std::vector<std::array<float, 3>> places) {
  const Fixed& f = dynamic_cast<const StiffPlan&>(plan).fixed();
  for (auto& p : places) p = f3(own_place(f, body, p));
  return places;
}
void stiff_glue(Stiff& s, const std::vector<StiffGlue>& glue) {
  std::vector<std::uint32_t> of(s.bodies.size());  // of each body, one that the glue holds it together with: at last the same for all of a whole
  std::iota(of.begin(), of.end(), 0u);
  const auto whole = [&](std::uint32_t i) {
    while (of[i] != i) i = of[i] = of[of[i]];
    return i;
  };
  for (const StiffGlue& g : glue) {
    const StiffJoint& q = s.joints.at(g.joint);
    if (q.a >= of.size() || q.b >= of.size()) throw std::runtime_error("joint " + std::to_string(g.joint) + " is glue and holds no two bodies");
    of[whole(q.a)] = whole(q.b);
  }
  std::vector<double> mass(of.size(), 0), area(of.size(), 0), many(of.size(), 0), faces(of.size(), 0);
  for (std::uint32_t i = 0; i < of.size(); ++i) mass[whole(i)] += s.bodies[i].mass, many[whole(i)] += 1;
  for (const StiffGlue& g : glue) area[whole(s.joints[g.joint].a)] += g.area, faces[whole(s.joints[g.joint].a)] += 1;
  // A piece that hits something hard is stopped in the time of a touch's swing, and so the breaks round it are pulled at by the pieces beside it: as hard
  // however many there are behind those, for a knock goes on from piece to piece.
  constexpr double kHit = .8;  // by trying: twenty-seven blocks in a cube that comes down on a corner
  for (const StiffGlue& g : glue) {
    StiffJoint& q = s.joints[g.joint];
    const std::uint32_t i = whole(q.a);
    const double force = kHit * g.speed * 3000 * mass[i] / many[i], each = 2 * area[i] / many[i];
    q.most = each > 0 ? float(std::max(force * g.area / each, 1e-20)) : 0;
    q.stiff = each > 0 ? float(std::clamp(g.area * faces[i] / area[i], 1e-3, 1.)) : 1;
  }
}
StiffWeight stiff_weight(const StiffShape& shape) {
  const Solid s = solid_of(shape, false, true);
  if (!(s.volume > 0)) throw std::runtime_error("it has no inside");
  return {s.volume, s.middle};
}
std::function<double(const std::array<double, 3>&)> stiff_far(const StiffShape& shape) {
  if (shape.kind != StiffShape::Kind::Mesh) return [kind = shape.kind, size = shape.size](const V& x) { return far_from(kind, size, x); };
  struct Kept {
    StiffShape shape;
    gas::SkinFar far{shape.points, shape.faces, shape.open};
  };
  return [its = std::make_shared<Kept>(shape)](const V& x) { return its->far(x); };
}

}  // namespace palladion::sim
