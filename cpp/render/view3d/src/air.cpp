#include "palladion/render/view3d/air.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "palladion/ir/light_colour.h"
#include "palladion/ir/look.h"
#include "palladion/ir/output_transform.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/moments.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;
using V3 = std::array<double, 3>;
using scene::Density;

V3 operator+(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 operator-(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 operator*(double s, const V3& a) { return {s * a[0], s * a[1], s * a[2]}; }
double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

// Three columns and a place.
struct Map {
  V3 x, y, z, at;
  V3 turn(const V3& v) const { return v[0] * x + v[1] * y + v[2] * z; }
};
// Of what has no thickness the inverse is no number: such a shape is nowhere.
bool inverse(const Map& m, Map& out) {
  const double det = dot(m.x, cross(m.y, m.z));
  const double size = std::sqrt(dot(m.x, m.x) * dot(m.y, m.y) * dot(m.z, m.z));
  if (!(std::fabs(det) > 1e-12 * size)) return false;
  const V3 r[3] = {1 / det * cross(m.y, m.z), 1 / det * cross(m.z, m.x), 1 / det * cross(m.x, m.y)};
  out = {{r[0][0], r[1][0], r[2][0]}, {r[0][1], r[1][1], r[2][1]}, {r[0][2], r[1][2], r[2][2]}, {}};
  out.at = -1.0 * out.turn(m.at);
  return true;
}

// The lines of sight of a camera: at a distance s along the view and a place q of the picture, -1 to 1 and up, the eye at
// eye + (s ahead + s (q.x across + q.y up)) in perspective, and eye + s ahead + q.x across + q.y up else. The lens shows that
// place of the picture at q + moved.
struct Sight {
  V3 eye, across, up, ahead;
  bool perspective;
  double moved[2];
};
// `world`: from the view's to the world.
Sight sight(const scene::CameraStep& c, const Map& world, const AirPicture& p) {
  const double unit = std::sqrt(dot(world.z, world.z));
  const bool perspective = c.projection == schema::Projection::Perspective;
  const double half = perspective ? std::tan(double(c.vertical_fov) / 2) / unit : double(c.ortho_height) / 2;
  const double wide = double(p.width) / (p.height - 2 * p.margin), high = double(p.height) / (p.height - 2 * p.margin);  // over the frame's height
  return {world.at, half * wide * world.x, half * high * world.y, -1 / unit * world.z, perspective,
          {2 * c.shift[0] / wide, 2 * c.shift[1] / high}};
}
Sight sight(const scene::CameraStep& c, const AirPicture& p) {
  const auto& v = c.view_from_world;
  Map world;
  const auto column = [&](int k) { return V3{v[std::size_t(4 * k)], v[std::size_t(4 * k + 1)], v[std::size_t(4 * k + 2)]}; };
  if (!inverse({column(0), column(1), column(2), column(3)}, world)) throw std::invalid_argument("view.steps: the camera has no place");
  return sight(c, world, p);
}

template <class T>
const T& at_step(const std::vector<T>& all, U k) {
  return all.size() == 1 ? all.front() : all.at(k);
}
Map placed(const scene::Pose& p, const scene::Vec3d& origin) {
  const auto column = [&](std::size_t k) { return V3{p.turn[4 * k], p.turn[4 * k + 1], p.turn[4 * k + 2]}; };
  return {column(0), column(1), column(2), {p.at[0] - origin[0], p.at[1] - origin[1], p.at[2] - origin[2]}};
}
Map placed(const Density& d, const scene::Vec3d& origin, U step) { return placed(at_step(d.pose, step), origin); }

// Its sum through the middle, across what has a length.
double through_middle(const Density& d) {
  const double a = d.shape[0], half = 27. / 64, w = 1 / (1 + a * a);  // `half`: what is left halfway along
  if (d.kind == Density::Kind::Ball) return 16. / 15;
  if (d.kind == Density::Kind::Cone) return 16. / 15 / ((1 + a) / 2) * half;
  if (d.kind == Density::Kind::Shaft) return (2 - a) * half;
  return 2 / a * std::atan(1 / a) - 2 * w * (1 + w * (2. / 3 + w * 8 / 15));
}

// The part of the picture where it may show, by the places of Sight.
struct Box {
  double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
  void whole() { lo[0] = lo[1] = -INFINITY, hi[0] = hi[1] = INFINITY; }
};
void ball_bounds(const Map& m, const Sight& e, Box& box) {
  // In the coordinates of the view: the middle, and each axis' length along the three, as |rows| of the ball's map.
  const V3 view[3] = {1 / dot(e.across, e.across) * e.across, 1 / dot(e.up, e.up) * e.up, 1 / dot(e.ahead, e.ahead) * e.ahead};
  const auto row = [&](int k) { return V3{dot(view[k], m.x), dot(view[k], m.y), dot(view[k], m.z)}; };
  const V3 middle = m.at - e.eye, deep = row(2);
  const double s = dot(view[2], middle), reach = std::sqrt(dot(deep, deep));
  if (s + reach <= 0) return;  // behind the eye
  if (e.perspective && s <= reach * (1 + 1e-6)) return box.whole();
  for (int k = 0; k < 2; ++k) {
    const V3 r = row(k);
    const double c = dot(view[k], middle);
    double lo, hi;
    if (e.perspective) {  // where a plane through the eye touches it: |r - u deep| = |c - u s|
      const double a = s * s - reach * reach, b = c * s - dot(r, deep), q = c * c - dot(r, r);
      const double root = std::sqrt(std::max(b * b - a * q, 0.));
      lo = (b - root) / a, hi = (b + root) / a;
    } else {
      const double w = std::sqrt(dot(r, r));
      lo = c - w, hi = c + w;
    }
    box.lo[k] = std::min(box.lo[k], lo), box.hi[k] = std::max(box.hi[k], hi);
  }
}

constexpr double kBefore = 1e-6;  // what is nearer to the eye's plane isn't before it
// Of what lies within these corners. `near`, `far`: how far along the view.
void corner_bounds(const std::array<V3, 8>& corners, const Map& m, const Sight& e, Box& box, double* near = nullptr, double* far = nullptr) {
  const V3 view[3] = {1 / dot(e.across, e.across) * e.across, 1 / dot(e.up, e.up) * e.up, 1 / dot(e.ahead, e.ahead) * e.ahead};
  V3 seen[8];
  int before = 0;
  for (int k = 0; k < 8; ++k) {
    const V3 p = m.turn(corners[std::size_t(k)]) + m.at - e.eye;
    seen[k] = {dot(view[0], p), dot(view[1], p), dot(view[2], p)};
    before += seen[k][2] > kBefore;
    if (near) *near = std::min(*near, seen[k][2]), *far = std::max(*far, seen[k][2]);
  }
  if (!before) return;
  const auto put = [&](const V3& p) {
    for (int c = 0; c < 2; ++c) {
      const double v = e.perspective ? p[std::size_t(c)] / p[2] : p[std::size_t(c)];
      box.lo[c] = std::min(box.lo[c], v), box.hi[c] = std::max(box.hi[c], v);
    }
  };
  for (const V3& p : seen)
    if (!e.perspective || p[2] > kBefore) put(p);
  if (!e.perspective || before == 8) return;
  for (int k = 0; k < 8; ++k)  // where an edge goes past the eye: it is far out to that side there, and to no other
    for (int j = k | 1; j < 8; ++j)
      if (std::has_single_bit(unsigned(j ^ k)) && (seen[k][2] > kBefore) != (seen[j][2] > kBefore)) {
        V3 p = seen[k] + (kBefore - seen[k][2]) / (seen[j][2] - seen[k][2]) * (seen[j] - seen[k]);
        p[2] = kBefore, put(p);
      }
}
std::array<V3, 8> corners_of(const scene::Cloud::Box& b) {
  std::array<V3, 8> out;
  for (int k = 0; k < 8; ++k) out[std::size_t(k)] = {k & 1 ? b.high[0] : b.low[0], k & 2 ? b.high[1] : b.low[1], k & 4 ? b.high[2] : b.low[2]};
  return out;
}
// A Cone's or a Shaft's, which lie round it, and those of the box of what a shader draws.
std::array<V3, 8> corners_of(const Density& a) {
  std::array<V3, 8> out;
  for (int k = 0; k < 8; ++k) {
    const double z = k >> 2, r = a.kind == Density::Kind::Cone && z == 0 ? a.shape[0] : 1;
    out[std::size_t(k)] = a.boxed ? V3{k & 1 ? a.high[0] : a.low[0], k & 2 ? a.high[1] : a.low[1], k & 4 ? a.high[2] : a.low[2]} : V3{k & 1 ? r : -r, k & 2 ? r : -r, z};
  }
  return out;
}
void bounds(const Density& a, const Map& m, const Sight& e, Box& box) {
  if (Map in; !inverse(m, in)) return;
  if (a.one_way() || a.kind == Density::Kind::Shader) corner_bounds(corners_of(a), m, e, box);
  else ball_bounds(m, e, box);
}

// A pixel asks along one line of sight, and shows what its whole square sees. So everything is drawn as wide as its own width and
// a pixel's come to together, by their variances, and as much fainter: its picture holds as much light as before. And what is
// thinner than a pixel can show, a far lamp, a thin beam, would come and go as it moves: it is drawn no thinner than `kWidth`.
constexpr double kWidth = 1.6, kCore = .55;  // px: the half width of what falls to nothing, and of a Halo's core
double seen(double half, double pixel = 8. / 12) { return std::max(std::sqrt(half * half + pixel), kWidth); }  // (1 - x^2)^2.5 has an eighth of its square
struct Resolved {
  Density a;
  double gain, start = 1;  // AirLayer's
};
// A point of light as the ball that it is drawn as (package.fbs). Its strength is the light that comes to the eye, so in a longer
// lens, where the ball covers less of the sky, it is as much brighter.
constexpr double kPoint = 5. / 1080, kNominal = .2, kMostPeak = 1e4;
Density pointed(const Density& given, Map& m, const Sight& e, const AirPicture& p) {
  Density d = given;
  d.kind = Density::Kind::Ball;
  const auto length = [](const V3& v) { return std::sqrt(dot(v, v)); };
  const double high = length(e.up) * (p.height - 2 * p.margin) / p.height, ahead = length(e.ahead);  // half of the frame's height, one unit ahead
  const double peak = given.amount * (e.perspective ? kNominal * kNominal * ahead * ahead / (high * high) : 1);
  const double half = kPoint * std::cbrt(length(m.x) * length(m.y) * length(m.z)) * std::max(1., std::sqrt(peak / kMostPeak)) * high * (e.perspective ? std::max(dot(e.ahead, m.at - e.eye) / (ahead * ahead), 0.) : 1);
  d.amount = float(std::min(peak, kMostPeak));
  m.x = {half, 0, 0}, m.y = {0, half, 0}, m.z = {0, 0, half};
  return d;
}
Resolved resolved(const Density& of, Map& m, const Sight& e, const AirPicture& p) {
  const Density given = of.kind == Density::Kind::Point ? pointed(of, m, e, p) : of;
  Resolved r{given, given.kind == Density::Kind::Haze ? given.amount : given.amount / through_middle(given)};
  if (given.kind == Density::Kind::Haze) return r;
  Density& d = r.a;
  if (d.kind == Density::Kind::Shaft) d.shape[1] = d.shape[0];  // the softness along y, by itself from here on
  const auto length = [](const V3& v) { return std::sqrt(dot(v, v)); };
  const auto px = [&](const V3& place) {  // a pixel's width there, in the scene's units
    return 2 * length(e.across) / p.width * (e.perspective ? std::max(dot(e.ahead, place - e.eye) / dot(e.ahead, e.ahead), 0.) : 1);
  };
  if (d.kind == Density::Kind::Ball || d.kind == Density::Kind::Halo) {
    // Its outline is an ellipse, which is widened along either of its axes by itself.
    const double one = px(m.at);
    if (!(one > 0)) return r;
    const V3 x = 1 / length(e.across) * e.across, y = 1 / length(e.up) * e.up;
    const auto row = [&](const V3& v) { return V3{dot(v, m.x), dot(v, m.y), dot(v, m.z)}; };
    const V3 i = row(x), j = row(y);
    const double turn = .5 * std::atan2(2 * dot(i, j), dot(i, i) - dot(j, j));
    double least = INFINITY;
    for (const V3& n : {std::cos(turn) * x + std::sin(turn) * y, std::cos(turn) * y - std::sin(turn) * x}) {
      const double half = length(row(n)) / one, wide = seen(half);
      if (!(half > 0)) return r;
      for (V3* c : {&m.x, &m.y, &m.z}) *c = *c + (wide / half - 1) * dot(n, *c) * n;
      r.gain *= half / wide, least = std::min(least, wide);
    }
    if (d.kind == Density::Kind::Halo) d.shape[0] = float(std::max(std::hypot(d.shape[0], std::sqrt(1. / 6) / least), kCore / least));
    return r;
  }
  const double start = px(m.at), end = px(m.at + m.z), x = length(m.x), y = length(m.y), most = std::max(start, end);
  if (!(x > 0 && y > 0 && most > 0)) return r;
  r.start = std::clamp(kWidth * start / std::max(length(m.z), 1e-30), 1e-6, 1.);
  double k[2];
  if (d.kind == Density::Kind::Cone) {  // its light falls as it widens
    const double at = std::max(end, 1e-3 * most);
    k[0] = seen(x / at) * at / x, k[1] = seen(y / at) * at / y;
    const double least = std::min(k[0] * x, k[1] * y);
    if (start > 0) d.shape[0] = float(seen(d.shape[0] * std::min(x, y) / start) * start / least);
  } else {
    for (std::size_t c = 0; c < 2; ++c) {  // the middle of a soft side stays where it is
      const double half = (c ? y : x) / most, a = d.shape[c], soft = seen(a * half, 20. / 12), wide = std::max(half + .5 * (soft - a * half), soft);
      k[c] = wide / half, d.shape[c] = float(soft / wide);
      r.gain *= (2 - a) / (2 - d.shape[c]);
    }
  }
  m.x = k[0] * m.x, m.y = k[1] * m.y;
  r.gain /= std::sqrt(k[0] * k[1]);
  return r;
}

// What a kernel walks through.
bool is_walked(const Density& d) { return d.kind == Density::Kind::Cloud || d.kind == Density::Kind::Shader; }
std::vector<const Density*> in_order(const scene::Scene3& s) {  // those that cover first
  std::vector<const Density*> out;
  for (const bool covers : {true, false})
    for (const Density& d : s.densities)
      if (d.covers == covers && !is_walked(d)) out.push_back(&d);
  return out;
}
// The bodies, and then the rest.
std::uint64_t layers_of(const scene::Scene3& s) {
  return body_count(s) + std::uint64_t(std::ranges::count_if(s.densities, [](const Density& d) { return !is_walked(d); }));
}
constexpr U tiles(U px) { return (px + abi::kAirTile - 1) / abi::kAirTile; }
std::uint64_t bit_words(const scene::Scene3& s, const AirPicture& p) {
  return (layers_of(s) + 31) / 32 * tiles(p.width) * tiles(p.height);
}
// The tiles where a layer may show, half open; none: x0 == x1.
struct Tiles {
  U x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
Tiles tiles_of(const Box& b, const Sight& e, const AirPicture& p) {
  if (!(b.lo[0] <= b.hi[0])) return {};
  // Half a pixel more on each side, for the float arithmetic of whoever asks.
  const auto range = [](double lo, double hi, U px) {
    const double a = std::clamp((lo * .5 + .5) * px - .5, 0., double(px)), z = std::clamp((hi * .5 + .5) * px + .5, 0., double(px));
    return std::pair{U(a) / abi::kAirTile, a < z ? std::min(U(std::ceil(z)) / abi::kAirTile + 1, tiles(px)) : 0};
  };
  const auto [x0, x1] = range(b.lo[0] + e.moved[0], b.hi[0] + e.moved[0], p.width);
  const auto [y0, y1] = range(-b.hi[1] - e.moved[1], -b.lo[1] - e.moved[1], p.height);
  return x0 < x1 && y0 < y1 ? Tiles{x0, y0, x1, y1} : Tiles{};
}
// Where a density may show, over the picture's half width and height, whether that is in the picture or beside it.
Box box_of(const Density& a, const Map& m, const Sight& e, const AirPicture& p) {
  Box box;
  if (a.kind == Density::Kind::Haze) box.whole();
  else bounds(a, m, e, box);
  if (a.one_way())  // half of where it begins lies before it
    for (int c = 0; c < 2; ++c) {
      const double more = kWidth / (c ? p.height : p.width);
      box.lo[c] -= more, box.hi[c] += more;
    }
  return box;
}
Tiles tiles_of(const Density& a, const Map& m, const Sight& e, const AirPicture& p) { return tiles_of(box_of(a, m, e, p), e, p); }

// ---- One walk for several steps of the shutter ----
// A step's lines of sight are other ones than those of the walk that it reads, and the thing may stand elsewhere. A place of the
// picture q and a distance s are taken together as h = (s q, s), or (q, s) where the lines are parallel. Then the same place of the
// thing is in the walk's picture at rows (h, 1).
Map relative(const Density& d, const scene::Vec3d& origin, U from, U to) {
  const Map a = placed(d, origin, from), b = placed(d, origin, to);
  Map in;
  if (d.pose.size() == 1 || !inverse(a, in)) return {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {}};
  return {b.turn(in.x), b.turn(in.y), b.turn(in.z), b.turn(in.at) + b.at};
}
struct Across {
  double row[3][4];
  Across(const Sight& from, const Sight& to, const Map& moved, double wide) {
    const V3 view[3] = {1 / (wide * dot(to.across, to.across)) * to.across, 1 / (wide * dot(to.up, to.up)) * to.up, 1 / dot(to.ahead, to.ahead) * to.ahead};
    const V3 column[4] = {moved.turn(from.across), moved.turn(from.up), moved.turn(from.ahead), moved.turn(from.eye) + moved.at - to.eye};
    for (int j = 0; j < 3; ++j)
      for (int k = 0; k < 4; ++k) row[j][k] = dot(view[j], column[k]);
  }
  V3 at(double x, double y, double s, bool perspective) const {
    const double w = perspective ? s : 1, h[4] = {x * w, y * w, s, 1};
    V3 o{};
    for (std::size_t j = 0; j < 3; ++j)
      for (int k = 0; k < 4; ++k) o[j] += row[j][k] * h[k];
    if (perspective) o[0] /= o[2], o[1] /= o[2];
    return o;
  }
};
// Where the lens shows it.
V3 seen_at(const V3& place, const Sight& e) {
  const V3 p = place - e.eye;
  const double s = dot(e.ahead, p) / dot(e.ahead, e.ahead), w = e.perspective ? s : 1;
  return {dot(e.across, p) / dot(e.across, e.across) / w + e.moved[0], dot(e.up, p) / dot(e.up, e.up) / w + e.moved[1], s};
}
// Places in a body that say how it goes through the picture: in the space of each of its densities. And its size, in the view's
// world.
struct Marks {
  const Density* of;
  std::array<V3, 8> at;
};
std::pair<std::vector<Marks>, double> marks_of(const scene::FrameDescription& d, std::span<const Density* const> of, const Sight& e, U step) {
  std::vector<Marks> out;
  double size = 0;
  for (const Density* c : of) {
    const Map m = placed(*c, d.scene3->origin, step);
    const auto length = [](const V3& v) { return std::sqrt(dot(v, v)); };
    Marks k{c, {}};
    if (c->shader && !c->boxed) {  // everywhere: in units of its own, nearby and far away
      Map in;
      if (!inverse(m, in)) continue;
      const double unit = std::max({length(m.x), length(m.y), length(m.z)});
      for (int i = 0; i < 8; ++i) {
        const double s = (i & 4 ? 1000 : 4) * unit / length(e.ahead), w = e.perspective ? s : 1;
        const V3 there = e.eye + s * e.ahead + (((i & 1 ? .9 : -.9) - e.moved[0]) * w) * e.across + (((i & 2 ? .9 : -.9) - e.moved[1]) * w) * e.up;
        k.at[std::size_t(i)] = in.turn(there) + in.at;
      }
      out.push_back(k), size = std::max(size, 4 * unit);
      continue;
    }
    V3 lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
    if (c->shader) lo = {c->low[0], c->low[1], c->low[2]}, hi = {c->high[0], c->high[1], c->high[2]};
    else
      for (const auto& b : c->cloud->balls) {
        const auto [wide, high] = c->cloud->reach(b);
        for (std::size_t j = 0; j < 3; ++j) lo[j] = std::min(lo[j], b.at[j] - (j == 2 ? high : wide)), hi[j] = std::max(hi[j], b.at[j] + (j == 2 ? high : wide));
      }
    for (std::size_t i = 0; i < 8; ++i) k.at[i] = {i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], i & 4 ? hi[2] : lo[2]};
    out.push_back(k), size = std::max(size, length((hi[0] - lo[0]) * m.x + (hi[1] - lo[1]) * m.y + (hi[2] - lo[2]) * m.z));
  }
  return {std::move(out), size};
}
// How far away the middle of what lies before the eye is.
double middle_of(std::span<const Marks> marks, const scene::FrameDescription& d, const Sight& e, U step) {
  double sum = 0, n = 0;
  for (const Marks& k : marks) {
    const Map m = placed(*k.of, d.scene3->origin, step);
    for (const V3& c : k.at)
      if (const double s = seen_at(m.turn(c) + m.at, e)[2]; s > 0) sum += k.of->shader && !k.of->boxed ? std::min(s, 4 * std::sqrt(dot(m.x, m.x))) : s, ++n;
  }
  return n ? sum / n : 1;
}
constexpr double kMostWide = 1.25, kMisplaced = .4, kMostMisplaced = .06, kPixel = 2. / 540;  // of a picture 2 high
constexpr double kInside = .05, kEverywhere = .25, kGone = .1;  // of a body's size
constexpr double kAlong = .97;               // the cosine of 14 degrees
constexpr double kBeside = .5;               // of a body's size, from an eye in it
constexpr double kHides = .03;               // of a picture 2 high
constexpr U kMostSlabs = 8, kManySteps = 8;  // of so many each reads a slab by one texel and not by four
struct Served {
  U step;
  double wide = 1;
  U slabs = 1;
};
// The slabs that a step at such a place reads a walk by: from and to which distance, and the middle of one of them. They are as thick
// as each other in 1 / s, by which what lies there goes through the picture. A body that the eye is in has its first from a
// twentieth of its size on: what is nearer stands before everything, wide and soft.
// Of a thing without a size, which is of four of its units here, it is one of them: its slabs would else be spent on what is at
// hand, and the most of it lies far off. What is nearer goes by the first slab's place, and is misplaced by less than the eye goes meanwhile.
struct Slabs {
  double near = INFINITY, far = 0;
  bool deep = true;
  double least = kInside;
  void met(double s, double size) { near = std::min(near, std::max(s, least * size)), far = std::max(far, s); }
  double of(double s) const { return deep ? 1 / s : s; }
  double at(double share) const { const double u = of(near) + share * (of(far) - of(near)); return deep ? 1 / u : u; }
};
// Whether these steps may read the walk of the one in their middle, and how much wider than the picture that has to see, for what
// comes into it before or after. What the camera or the thing turns by is mapped rightly at every distance; what goes sideways,
// where most of it is seen, and the rest is misplaced by its parallax along that way: a corner by no more than two fifths of its way
// through the picture and 3% of the picture's height, or a pixel. Against a walk for each step a soft cloud is then off by 1 to 3
// codes of 255 at the most (air_gpu_test). Where one place for all of it would miss by more, as of a thing that the camera goes
// round, it is read by up to eight slabs, each by its own middle's place, and nothing misses by more within a slab. What is asked are the
// corners, and for a body that goes past the picture's edges the places in it along nine lines of sight. The slabs' places lie no
// farther apart than 1.5% of its height, or a dense part would hide from the walk what a step sees beside it; and the two views' lines run by
// each other at less than 14 degrees, as a walk along one line tells how much there is along the other by the cosine.
// The walk sees as much wider as is asked of it at the picture's edges. Of a body that the eye is in, what lies within half its size
// of the eye may be asked for from farther out than it saw: then what it saw last goes on to the edge. There it is thin, wide and
// soft, and the shutter smears it by as much as is missing.
double least_of(std::span<const Density* const> of) {
  return std::ranges::any_of(of, [](const Density* c) { return c->shader && !c->boxed; }) ? kEverywhere : kInside;
}
// Whether the light that these clouds are lit by is, at the step `to`, what it comes to over all of these: a walk has the light of
// its own step. So a sun that sets, or a lamp that is turned up, is seen as at the middle of the time, which is the mean of it but for
// a fraction of a percent; and a flash that falls into one step of eight is not left out, nor held for the others.
constexpr double kUneven = .01;  // of all the light there is
bool lit_evenly(const scene::Scene3& s, std::span<const Density* const> of, U first, U last, U to) {
  std::uint64_t lamps = 0;
  bool lit = false;
  for (const Density* c : of)
    if (c->lit) lamps |= c->lamps, lit = true;
  if (!lit) return true;
  const auto& pose = of.front()->pose;
  const auto& stands = (pose.size() == 1 ? pose.front() : pose.at(to)).at;
  // What light there is at a step, of each kind, and how far to the side it stands for the first of them.
  const auto at = [&](U k) {
    std::vector<V3> out;
    const auto take = [&](const auto& v, double by = 1) { out.push_back({v[0] * by, v[1] * by, v[2] * by}); };
    take(s.sky.at(k).overhead), take(s.sky.at(k).horizon), take(s.sky.at(k).ground), take(s.fill.at(k).color);
    for (std::size_t n = 0; n < s.lamps.size(); ++n) {
      if (!(lamps >> n & 1)) continue;
      const auto& l = s.lamps[n];
      const auto& v = l.value.at(k);
      const double much = double(v.strength) * std::max({v.color[0], v.color[1], v.color[2]});
      V3 way{v.direction[0], v.direction[1], v.direction[2]};
      double by = 1;
      if (l.kind != schema::LightKind::Directional) {
        const auto place = scene::lamp_place(s, l.kind == schema::LightKind::Ball ? v.at.data() : v.place.data() + 12);
        const V3 off{place[0] - stands[0], place[1] - stands[1], place[2] - stands[2]};
        const double r = std::max(std::sqrt(dot(off, off)), 1e-3);
        const double size = l.kind == schema::LightKind::Ball ? v.radius : std::hypot(l.width, l.height);
        way = 1 / r * off, by = 1 / (r * r + size * size);
      }
      take(v.color, v.strength * by), take(way, much * by);
    }
    return out;
  };
  const auto middle = at(to);
  std::vector<V3> mean(middle.size());
  double most = 0;
  for (U k = first; k <= last; ++k) {
    const auto now = at(k);
    double all = 0;
    for (std::size_t n = 0; n < now.size(); ++n) {
      mean[n] = mean[n] + 1. / (last - first + 1) * now[n];
      if (n < 4 || n % 2 == 0) all += std::max({now[n][0], now[n][1], now[n][2]});  // from the fifth on, each other one is a way
    }
    most = std::max(most, all);
  }
  for (std::size_t n = 0; n < mean.size(); ++n)
    for (std::size_t j = 0; j < 3; ++j)
      if (std::fabs(mean[n][j] - middle[n][j]) > kUneven * most) return false;
  return true;
}
// From where to where before the eye of a step these may lie. What a shader draws round the eye may be as near as one of its own units, however wide its box:
// its author measures by them.
Slabs reaches(const scene::FrameDescription& d, std::span<const Density* const> of, std::span<const Marks> marks, double size, const Sight& e, U step) {
  Slabs all{.deep = e.perspective, .least = least_of(of)};
  bool inside = false;
  for (const Marks& one : marks) {
    const Map m = placed(*one.of, d.scene3->origin, step);
    if (one.of->shader) all.least = std::min(all.least, std::sqrt(std::max({dot(m.x, m.x), dot(m.y, m.y), dot(m.z, m.z)})) / size);
    for (const V3& c : one.at) {
      const double s = seen_at(m.turn(c) + m.at, e)[2];
      if (s > 1e-3 * size) all.met(s, size);
      else inside = true;
    }
    inside = inside || (one.of->shader && !one.of->boxed);
  }
  if (inside) all.met(0, size);
  return all;
}
// Of a formula that doesn't say where along a ray its light lies no walk knows how far that goes in the picture. It is somewhere between the nearest and the
// farthest place where it may be, and read as if it stood where the two are as far off as each other in the picture: halfway in 1/s. So it is off by no more than
// they are, and one walk stands for as many steps as keep that below a pixel: all that a camera only turns in, or whose box is far away.
constexpr double kNowhere = 2. / 1080;  // of a picture 2 high
bool says_nothing(std::span<const Density* const> of) {
  return std::ranges::any_of(of, [](const Density* a) { return a->shader && a->shader->without_place; });
}
std::optional<Served> served_by_one(const scene::FrameDescription& d, std::span<const Density* const> of, U first, U last) {
  // A change of coordinates can carry a walk to another view, not to another shader input. Half the shutter has one walk all the
  // same, by its middle's inputs, a fourth of the shutter off at the most: a volume that time drives would be walked at every step.
  for (const Density* a : of)
    if (a->shader && a->shader->moments() > 1 && 2 * (last - first + 1) > scene::scene3_steps(d))
      for (U k = first + 1; k <= last; ++k)
        if (a->shader->values_at(k) != a->shader->values_at(first)) return {};
  // Whatever the picture's size, since the graph asks before that is known.
  const AirPicture p{U(std::lround(4096. * d.view->frame_size[0] / d.view->frame_size[1])), 4096};
  const U to = (first + last + 1) / 2;
  if (!lit_evenly(*d.scene3, of, first, last, to)) return {};
  const Sight b = sight(at_step(d.view->steps, to), p);
  const auto [marks, size] = marks_of(d, of, b, to);
  if (marks.empty()) return Served{to};
  const double tall = std::sqrt(dot(b.across, b.across) / dot(b.up, b.up));
  double wide = 1;
  U slabs = 1;
  const auto apart = [&](const V3& v, const V3& y) { return std::max(tall * std::fabs(v[0] - y[0]), std::fabs(v[1] - y[1])); };
  for (U k = first; k <= last; ++k) {
    if (k == to) continue;
    const Sight a = sight(at_step(d.view->steps, k), p);
    if (a.perspective != b.perspective) return {};
    const Map there = relative(*marks.front().of, d.scene3->origin, k, to);
    const Across lines(a, b, there, 1);
    const auto shown = [&](double x, double y, double s) {  // from where the lens of the one shows it to where that of the other does
      const V3 q = lines.at(x - a.moved[0], y - a.moved[1], s, a.perspective);
      return V3{q[0] + b.moved[0], q[1] + b.moved[1], q[2]};
    };
    if (says_nothing(of)) {
      for (const Marks& one : marks)
        for (const U at : {k, to})
          if (Map in; !inverse(placed(*one.of, d.scene3->origin, at), in)) return {};  // flat at one of them, and nothing there
      const Slabs all = reaches(d, of, marks, size, a, k);
      for (int i = 0; i < 9; ++i) {
        const double x = i % 3 - 1, y = i / 3 - 1;
        const V3 q = shown(x, y, all.at(.5));
        if (!(q[2] > 0)) return {};
        for (const double s : {all.near, all.far})
          if (const V3 other = shown(x, y, s); !(other[2] > 0 && apart(q, other) < kNowhere)) return {};
        wide = std::max({wide, std::fabs(q[0]), std::fabs(q[1])});
      }
      continue;
    }
    const double s = middle_of(marks, d, a, k);
    const V3 stands = there.turn(a.eye) + there.at, looks = there.turn(a.ahead);
    double along = 1;
    const auto meets = [&](const V3& p, double far) {  // how the two lines of sight to a place run
      if (a.perspective && far < .5 * size) return;
      const V3 one = a.perspective ? p - stands : looks, other = a.perspective ? p - b.eye : b.ahead;
      along = std::min(along, dot(one, other) / std::sqrt(dot(one, one) * dot(other, other)));
    };
    const V3 eye{lines.row[0][3], lines.row[1][3], lines.row[2][3]};  // where the eye of the one is for the other
    const double gone = std::sqrt(eye[0] * eye[0] * dot(b.across, b.across) + eye[1] * eye[1] * dot(b.up, b.up) + eye[2] * eye[2] * dot(b.ahead, b.ahead));
    bool inside = false;
    double off = 0, moved = 0;
    Box box;
    Slabs all{.deep = a.perspective, .least = least_of(of)};
    struct Corner {
      V3 from, to;
    };
    std::vector<Corner> corners;
    std::vector<bool> past(marks.size());  // which go past the picture's edges
    for (std::size_t nth = 0; nth < marks.size(); ++nth) {
      const Marks& one = marks[nth];
      const Map from = placed(*one.of, d.scene3->origin, k), into = placed(*one.of, d.scene3->origin, to);
      if (Map in; !inverse(from, in) || !inverse(into, in)) return {};  // flat at one of them, and nothing there
      for (const V3& c : one.at) {
        const V3 x = seen_at(from.turn(c) + from.at, a), y = seen_at(into.turn(c) + into.at, b);
        if (!(x[2] > 1e-3 * size && y[2] > 1e-3 * size)) {
          inside = past[nth] = true;
          continue;
        }
        const V3 z = shown(x[0], x[1], s);
        all.met(x[2], size), meets(into.turn(c) + into.at, x[2]);
        const bool beside = std::min(std::fabs(x[0]), std::fabs(y[0])) > 1.5 || std::min(std::fabs(x[1]), std::fabs(y[1])) > 1.5;
        if (std::max(std::fabs(x[0]), std::fabs(x[1])) > .9) past[nth] = true;
        if (!beside) off = std::max(off, apart(z, y)), moved = std::max(moved, apart(x, y)), corners.push_back({x, y});
        for (int j = 0; j < 2; ++j) box.lo[j] = std::min(box.lo[j], x[std::size_t(j)]), box.hi[j] = std::max(box.hi[j], x[std::size_t(j)]);
      }
      inside = inside || (one.of->shader && !one.of->boxed);
    }
    if (inside) box.whole(), all.met(0, size);
    if (inside && a.perspective && gone > kGone * size) return {};
    for (std::size_t nth = 0; nth < marks.size(); ++nth) {
      const Marks& one = marks[nth];
      if (!past[nth] || (one.of->shader && !one.of->boxed)) continue;  // what is whole in the picture its corners speak for
      const Map from = placed(*one.of, d.scene3->origin, k), into = placed(*one.of, d.scene3->origin, to);
      Map in;
      inverse(from, in);
      for (int i = 0; i < 9 * 5; ++i) {
        const double x = .9 * (i % 3 - 1), y = .9 * (i / 3 % 3 - 1), far = all.at(i / 9 / 4.), w = a.perspective ? far : 1;
        const V3 p = in.turn(a.eye + far * a.ahead + ((x - a.moved[0]) * w) * a.across + ((y - a.moved[1]) * w) * a.up) + in.at;
        bool has = true;
        for (std::size_t j = 0; j < 3; ++j) has = has && p[j] >= one.at[0][j] && p[j] <= one.at[7][j];
        if (!has) continue;
        const V3 at{x, y, far}, seen = seen_at(into.turn(p) + into.at, b);
        off = std::max(off, apart(shown(x, y, s), seen)), moved = std::max(moved, apart(at, seen)), corners.push_back({at, seen});
        meets(into.turn(p) + into.at, far);
      }
    }
    if (along < kAlong) return {};
    const double most = std::max(kPixel, std::min(kMisplaced * moved, kMostMisplaced));
    U by = 1;
    if (off > most || (inside && a.perspective && gone > .02 * size)) {
      for (off = INFINITY, by = 2; by <= kMostSlabs && off > most; by += off > most) {
        off = 0;
        const double half = .5 / by * (all.of(all.far) - all.of(all.near));
        for (const Corner& c : corners)
          for (const double side : {-half, half}) {
            const double u = std::clamp(all.of(c.from[2]) + side, std::min(all.of(all.near), all.of(all.far)), std::max(all.of(all.near), all.of(all.far)));
            off = std::max(off, apart(shown(c.from[0], c.from[1], all.of(u)), c.to));
          }
      }
      if (off > most) return {};
      for (const Corner& c : corners)
        if (!inside && apart(shown(c.from[0], c.from[1], all.at(.5 / by)), shown(c.from[0], c.from[1], all.at(1 - .5 / by))) > kHides) return {};
    }
    slabs = std::max(slabs, by);
    for (const double at : by > 1 ? std::vector<double>{all.at(.5 / by), all.at(1 - .5 / by)} : std::vector<double>{s})
      for (int i = 0; i < 4; ++i) {
        const V3 q = shown(std::clamp(i & 1 ? box.hi[0] : box.lo[0], -1., 1.), std::clamp(i & 2 ? box.hi[1] : box.lo[1], -1., 1.), at);
        if (!(q[2] > 0)) return {};
        const double asks = std::max(std::fabs(q[0]), std::fabs(q[1]));
        wide = std::max(wide, inside && at < kBeside * size ? std::min(asks, kMostWide / 1.01) : asks);
      }
  }
  wide = wide < 1 + kPixel ? 1 : 1.01 * wide;
  return wide <= kMostWide ? std::optional(Served{to, wide, slabs}) : std::nullopt;
}
// Whose walk each step reads: of all steps at once, or of the half, the quarter that it is in.
std::vector<Served> served(const scene::FrameDescription& d, std::span<const Density* const> of) {
  std::vector<Served> out;
  const auto part = [&](const auto& self, U first, U last) -> void {
    std::optional<Served> one = first == last ? Served{first} : served_by_one(d, of, first, last);
    if (one) return out.resize(out.size() + last - first + 1, *one);
    const U half = (first + last + 1) / 2;
    self(self, first, half - 1), self(self, half, last);
  };
  part(part, 0, U(scene::scene3_steps(d)) - 1);
  return out;
}
Sight widened(Sight e, double wide) { return e.across = wide * e.across, e.up = wide * e.up, e.moved[0] /= wide, e.moved[1] /= wide, e; }

// Where a body of these may show, of clouds of one kind of light or of one that a shader draws.
BodyArea area_of(const scene::FrameDescription& d, const AirPicture& p, U read, std::span<const Density* const> of, std::span<const Served> steps) {
  const Served by = steps[read];
  const U step = by.step;
  const Sight e = widened(sight(at_step(d.view->steps, step), p), by.wide);
  const V3 ahead = 1 / dot(e.ahead, e.ahead) * e.ahead;
  BodyArea a;
  a.step = step, a.wide = by.wide;
  a.domain = of.front()->domain, a.divide = 4;
  const auto place = [&](const Density* one) { return U(one - d.scene3->densities.data()); };
  if (of.front()->shader) a.shader = place(of.front());
  else a.shown = of.front()->shape[1], std::ranges::transform(of, std::back_inserter(a.clouds), place);
  for (const Density* c : of) a.divide = std::min(a.divide, std::clamp(U(c->shape[0]), 1u, 4u));
  a.width = (p.width + a.divide - 1) / a.divide, a.height = (p.height + a.divide - 1) / a.divide;
  a.across = (a.width + kBodySide - 1) / kBodySide, a.tiles = a.across * ((a.height + kBodySide - 1) / kBodySide);
  const U columns = tiles(p.width), rows = tiles(p.height);
  a.shows.resize(std::size_t(columns) * rows);
  double near = INFINITY, far = 0;
  bool everywhere = false;
  std::vector<bool> mine(a.drawn() ? 0 : a.shows.size());  // of one cloud
  Tiles its;
  const auto shows = [&](Box box, const Sight& e) {
    if (!(box.lo[0] <= box.hi[0])) return;
    for (int k = 0; k < 2; ++k) {  // a texel's light is mixed into the pixels round it
      const double more = 3. * a.divide / (k ? p.height : p.width);
      box.lo[k] -= more, box.hi[k] += more;
    }
    const Tiles t = tiles_of(box, e, p);
    for (U y = t.y0; y < t.y1; ++y) {
      std::fill_n(a.shows.begin() + std::ptrdiff_t(y * columns + t.x0), t.x1 - t.x0, true);
      if (!mine.empty()) std::fill_n(mine.begin() + std::ptrdiff_t(y * columns + t.x0), t.x1 - t.x0, true);
    }
    if (t.x0 < t.x1) its = its.x0 < its.x1 ? Tiles{std::min(its.x0, t.x0), std::min(its.y0, t.y0), std::max(its.x1, t.x1), std::max(its.y1, t.y1)} : t;
  };
  // A tile of the body's covers `divide` halves of the air's.
  const U down = a.tiles / a.across;
  const auto px = [&](U tile) { return tile * kBodySide * a.divide; };
  const auto asks = [&](const std::vector<bool>& of, U x, U y) {
    for (U j = px(y) / abi::kAirTile; j <= std::min((px(y + 1) - 1) / abi::kAirTile, rows - 1); ++j)
      for (U i = px(x) / abi::kAirTile; i <= std::min((px(x + 1) - 1) / abi::kAirTile, columns - 1); ++i)
        if (of[std::size_t(j) * columns + i]) return true;
    return false;
  };
  std::vector<std::array<U, 2>> met;  // a tile of the body's and a cloud that may show there
  for (const Density* const& one : of) {
    const Density& c = *one;
    const Map m = placed(c, d.scene3->origin, step);
    if (c.shader) {
      Box box;
      if (Map in; !inverse(m, in)) continue;
      if (c.boxed) corner_bounds(corners_of(c), m, e, box, &near, &far);
      else box.whole(), everywhere = true, near = 1e-3, far = 1e9;  // the distances' logarithms have steps of 0.04% then
      shows(box, e);
      continue;
    }
    if (!c.cloud->boxes.empty()) {
      for (const auto& of : c.cloud->boxes) {
        Box box;
        double from = INFINITY, to = -INFINITY;
        corner_bounds(corners_of(of), m, e, box, &from, &to);
        if (!(box.lo[0] <= box.hi[0])) continue;
        near = std::min(near, from), far = std::max(far, to);
        shows(box, e);
      }
    } else {
      for (const auto& ball : c.cloud->balls) {
        const auto [wide, high] = c.cloud->reach(ball);
        const Map b{wide * m.x, wide * m.y, high * m.z, m.turn({ball.at[0], ball.at[1], ball.at[2]}) + m.at};
        const double s = dot(ahead, b.at - e.eye), reach = std::hypot(dot(ahead, b.x), dot(ahead, b.y), dot(ahead, b.z));
        Box box;
        ball_bounds(b, e, box);
        if (!(box.lo[0] <= box.hi[0])) continue;
        near = std::min(near, s - reach), far = std::max(far, s + reach);
        shows(box, e);
      }
    }
    if (!(its.x0 < its.x1)) continue;
    const U k = U(&one - of.data()), wide = kBodySide * a.divide;
    for (U y = its.y0 * abi::kAirTile / wide; y <= std::min((its.y1 * abi::kAirTile - 1) / wide, down - 1); ++y)
      for (U x = its.x0 * abi::kAirTile / wide; x <= std::min((its.x1 * abi::kAirTile - 1) / wide, a.across - 1); ++x)
        if (asks(mine, x, y)) met.push_back({y * a.across + x, k});
    for (U y = its.y0; y < its.y1; ++y) std::fill_n(mine.begin() + std::ptrdiff_t(y * columns + its.x0), its.x1 - its.x0, false);
    its = {};
  }
  a.far = float(far > 0 ? far * (1 + 1e-6) : 1), a.near = float(everywhere ? near : std::max(near < INFINITY ? near : 0, 1e-5 * double(a.far)));
  std::vector<bool> walked(a.tiles);
  for (U y = 0; y < down; ++y)
    for (U x = 0; x < a.across; ++x)
      if (asks(a.shows, x, y)) walked[std::size_t(y) * a.across + x] = true, a.list.push_back(y * a.across + x);
  if (a.nothing = a.list.empty(); a.nothing) a.list.push_back(0);  // a pass has to write something
  a.walked = U(a.list.size());
  if (!a.drawn()) {  // the clouds of each of these, the nearest first, as they came
    std::vector<U> many(a.tiles), at(a.tiles);
    for (const auto& [tile, k] : met) ++many[tile];
    a.of_tile.reserve(a.walked + 1), a.of_tile.push_back(0);
    for (const U tile : a.list) at[tile] = a.of_tile.back(), a.of_tile.push_back(at[tile] + many[tile]);
    a.met.resize(a.of_tile.back());
    std::ranges::fill(many, 0);
    for (const auto& [tile, k] : met) a.met[at[tile] + many[tile]++] = k;
  }
  a.shared = step && steps[step - 1].step == step;  // the middle of several has one of them before it
  const bool shared = p.margin || a.shared;         // and a walk that is kept for other frames sees more than its own picture
  if (a.nothing) walked[0] = true;
  for (U y = 0; y < down && (!a.nothing || p.margin); ++y)
    for (U x = 0; x < a.across; ++x) {
      if (walked[std::size_t(y) * a.across + x]) continue;
      bool beside = shared;  // another step, another frame may ask for any of them
      for (U j = y ? y - 1 : 0; j <= std::min(y + 1, down - 1); ++j)
        for (U i = x ? x - 1 : 0; i <= std::min(x + 1, a.across - 1); ++i) beside = beside || walked[std::size_t(j) * a.across + i];
      if (beside) a.list.push_back(y * a.across + x);
    }
  // Of one that is outside what the walk sees nothing is written: a step that has its edge within the texels round it shows none of it.
  if (a.nothing || (step == read && by.wide == 1)) return a;
  // Where the step itself has it, and how its lines of sight lie in the walk's picture.
  const Sight own = sight(at_step(d.view->steps, read), p);
  const auto [marks, size] = marks_of(d, of, own, read);
  if (marks.empty()) return a;
  a.shows.assign(a.shows.size(), false);
  for (const Density* c : of) {
    const Map m = placed(*c, d.scene3->origin, read);
    Box box;
    if (c->shader) {
      if (Map in; !inverse(m, in)) continue;
      if (c->boxed) corner_bounds(corners_of(*c), m, own, box);
      else box.whole();
      shows(box, own);
      continue;
    }
    for (const auto& of : c->cloud->boxes) {
      Box one;
      corner_bounds(corners_of(of), m, own, one);
      shows(one, own);
    }
    for (const auto& ball : c->cloud->boxes.empty() ? c->cloud->balls : std::vector<scene::Cloud::Ball>{}) {
      const auto [wide, high] = c->cloud->reach(ball);
      Box one;
      ball_bounds({wide * m.x, wide * m.y, high * m.z, m.turn({ball.at[0], ball.at[1], ball.at[2]}) + m.at}, own, one);
      shows(one, own);
    }
  }
  const Across way(own, e, relative(*marks.front().of, d.scene3->origin, read, step), 1);
  a.middle = middle_of(marks, d, own, read);
  const Slabs all = reaches(d, of, marks, size, own, read);
  a.slabs = by.slabs, a.from = all.near, a.to = all.far;
  if (says_nothing(of)) a.slabs = 0, a.middle = all.at(.5);
  for (std::size_t j = 0; j < 3; ++j)
    for (std::size_t k = 0; k < 4; ++k) a.way[j][k] = way.row[j][k];
  // A reader takes its own lens' shift away from the place that this gives (AirHead::first), and the walk's texels lie by the walk's.
  for (std::size_t j = 0; j < 2; ++j) {
    const double more = e.moved[j] - own.moved[j];
    if (own.perspective)
      for (std::size_t k = 0; k < 4; ++k) a.way[j][k] += more * way.row[2][k];
    else
      a.way[j][3] += more;
  }
  return a;
}
}  // namespace

AirSight air_sight(const scene::FrameDescription& d, const AirPicture& p, U step) {
  const Sight e = sight(at_step(d.view->steps, step), p);
  return {e.eye, e.across, e.up, e.ahead, {e.moved[0], e.moved[1]}, e.perspective};
}
AirSight walk_sight(const scene::FrameDescription& d, const AirPicture& p, const BodyArea& a) {
  const Sight e = widened(sight(at_step(d.view->steps, a.step), p), a.wide);
  return {e.eye, e.across, e.up, e.ahead, {e.moved[0], e.moved[1]}, e.perspective};
}
std::array<std::array<double, 4>, 3> air_inverse(const scene::FrameDescription& d, const Density& a, U step) {
  std::array<std::array<double, 4>, 3> out{};
  if (Map in; inverse(placed(a, d.scene3->origin, step), in))
    for (std::size_t k = 0; k < 3; ++k) out[k] = {in.x[k], in.y[k], in.z[k], in.at[k]};
  return out;
}

namespace {
/// The frame's bodies: its clouds that are light in the scene, those that are shown as they are, each by how much of them shows, then each that a shader draws.
std::vector<std::vector<const Density*>> bodies_of(const scene::Scene3& s, const scene::FrameDescription* seen = nullptr) {
  std::vector<std::vector<const Density*>> out;
  for (const auto domain : {schema::RadiometricDomain::SceneReferred, schema::RadiometricDomain::DisplayReferred}) {
    const std::size_t first = out.size();  // those that show as much as another are walked with it, so that they lie in each other
    for (const Density& d : s.densities) {
      if (d.kind != Density::Kind::Cloud || d.domain != domain) continue;
      const auto with = std::find_if(out.begin() + std::ptrdiff_t(first), out.end(), [&](const auto& x) { return x[0]->shape[1] == d.shape[1]; });
      if (with == out.end()) out.push_back({&d});
      else with->push_back(&d);
    }
  }
  if (seen) {  // the nearest first, at the opening
    const V3 eye = sight(seen->view->steps.front(), {1, 1, 0}).eye;
    for (auto& of : out) {
      std::vector<std::pair<double, const Density*>> far;
      for (const Density* a : of) {
        const V3 to = placed(*a, s.origin, 0).at - eye;
        far.push_back({dot(to, to), a});
      }
      std::ranges::stable_sort(far, {}, [](const auto& x) { return x.first; });
      std::ranges::transform(far, of.begin(), [](const auto& x) { return x.second; });
    }
  }
  for (const Density& d : s.densities)
    if (d.kind == Density::Kind::Shader) out.push_back({&d});
  return out;
}
}  // namespace
float BodyArea::octaves() const { return float(std::log2(double(far) / near) / 65535); }
U BodyArea::reads() const { return std::bit_cast<U>(float(shared ? -wide : wide)); }
U body_count(const scene::Scene3& s) { return U(bodies_of(s).size()); }

namespace {
// What was worked out of the bodies of the last few frames.
struct Kept {
  struct Frame {
    std::array<ir::Hash, 3> of;                   // the view's and the scene's, and that of the moments its clouds are read from
    std::vector<std::vector<U>> bodies;           // of the scene's densities
    std::vector<std::vector<Served>> steps;       // of each of these
    std::map<std::array<U, 4>, std::shared_ptr<const std::vector<BodyArea>>> areas;  // by the picture and the step
  };
  static constexpr std::size_t kFrames = 12;  // these moments among them
  std::mutex mutex;
  std::deque<Frame> frames;  // the one asked for last stands first
};
Kept& kept() {
  static Kept all;
  return all;
}
std::vector<const Density*> among(const scene::Scene3& s, const std::vector<U>& of) {
  std::vector<const Density*> out;
  for (const U k : of) out.push_back(&s.densities[k]);
  return out;
}
Kept::Frame bodies_and_steps(const scene::FrameDescription& d) {
  Kept::Frame out{{d.view->hash, d.scene3->hash, d.walked ? d.walked->hash : ir::Hash{}}, {}, {}, {}};
  for (const auto& of : bodies_of(*d.scene3, &d)) {
    out.steps.push_back(served(d, of));
    std::ranges::transform(of, std::back_inserter(out.bodies.emplace_back()), [&](const Density* a) { return U(a - d.scene3->densities.data()); });
  }
  return out;
}
// `use` is told of the frame, under the lock.
template <class F>
auto with_frame(const scene::FrameDescription& d, F&& use) {
  if (d.scene3->hash == ir::Hash{} || d.view->hash == ir::Hash{}) {  // nobody says which it is
    Kept::Frame alone = bodies_and_steps(d);
    return use(alone);
  }
  Kept& all = kept();
  const std::array of{d.view->hash, d.scene3->hash, d.walked ? d.walked->hash : ir::Hash{}};
  const auto find = [&] { return std::ranges::find_if(all.frames, [&](const auto& f) { return f.of == of; }); };
  {
    const std::lock_guard lock(all.mutex);
    if (const auto it = find(); it != all.frames.end()) return use(*it);
  }
  Kept::Frame made = bodies_and_steps(d);
  const std::lock_guard lock(all.mutex);
  if (const auto it = find(); it != all.frames.end()) return use(*it);
  if (all.frames.size() == Kept::kFrames) all.frames.pop_back();
  all.frames.push_front(std::move(made));
  return use(all.frames.front());
}
}  // namespace
U walk_of(const scene::FrameDescription& d, U body, U step) {
  return with_frame(d, [&](const Kept::Frame& f) { return f.steps.at(body).at(std::min<std::size_t>(step, f.steps[body].size() - 1)).step; });
}
bool one_walk(const scene::FrameDescription& d) {
  return !d.scene3 || with_frame(d, [](const Kept::Frame& f) {
    return std::ranges::all_of(f.steps, [](const auto& of) { return std::ranges::all_of(of, [&](const Served& k) { return k.step == of.front().step; }); });
  });
}
std::shared_ptr<const std::vector<BodyArea>> body_areas(const scene::FrameDescription& d, const AirPicture& p, U step) {
  if (!d.scene3) return nullptr;
  const std::array<U, 4> which{p.width, p.height, p.margin, step};
  std::vector<std::vector<U>> bodies;
  std::vector<std::vector<Served>> steps;
  if (auto had = with_frame(d, [&](const Kept::Frame& f) {
        const auto it = f.areas.find(which);
        if (it != f.areas.end()) return it->second;
        bodies = f.bodies, steps = f.steps;
        return std::shared_ptr<const std::vector<BodyArea>>();
      }))
    return had;
  auto out = std::make_shared<std::vector<BodyArea>>();
  for (std::size_t k = 0; k < bodies.size(); ++k) {
    steps[k].resize(std::max<std::size_t>(steps[k].size(), step + 1), {step});
    out->push_back(area_of(d, p, step, among(*d.scene3, bodies[k]), steps[k]));
  }
  with_frame(d, [&](Kept::Frame& f) { f.areas.insert_or_assign(which, out); });
  return out;
}

WalkedWay walked_way(const scene::FrameDescription& d, const AirPicture& p, U body, const BodyArea& area, const scene::FrameDescription& at, const AirPicture& picture) {
  const auto first = [&](const scene::FrameDescription& of) {  // of the body's densities, as the scene has them
    const std::vector<U> all = with_frame(of, [&](const Kept::Frame& f) { return f.bodies.at(body); });
    return *std::ranges::min_element(all);
  };
  const Map now = placed(d.scene3->densities[first(d)], d.scene3->origin, area.step), then = placed(at.scene3->densities[first(at)], at.scene3->origin, 0);
  const auto way = [](const Map& from, const Map& to) {
    Map in;
    if (!inverse(from, in)) throw std::invalid_argument("view3d: a cloud that is flat is read from another moment");
    return Map{to.turn(in.x), to.turn(in.y), to.turn(in.z), to.turn(in.at) + to.at};
  };
  const Sight a = widened(sight(at_step(d.view->steps, area.step), p), area.wide), b = sight(at_step(at.view->steps, 0), picture);
  WalkedWay out;
  const Across to(a, b, way(now, then), 1), back(b, a, way(then, now), 1);
  std::memcpy(out.to, to.row, sizeof out.to), std::memcpy(out.back, back.row, sizeof out.back);
  return out;
}

U air_look(const scene::FrameDescription& d, const schema::PresetSettingsT& s) {
  if (!d.scene3->develops()) return 0;
  const auto look = ir::shown_by(s.view_transform, d.scene3->air_look);
  const float much = std::clamp(d.scene3->air_exposure, 0x1p-24F, 65504.F);
  return (look == "Khronos PBR Neutral" ? 1 : look == "AgX" ? 2 : 3) + (s.output_transform == ir::name(ir::OutputTransform::Pq) ? 3 : 0) +
         (much == 1 ? 0 : U(std::bit_cast<std::uint16_t>(_Float16(much))) << 16);
}

std::uint64_t air_bytes(const scene::FrameDescription& d, const AirPicture& p) {
  const auto n = d.scene3 ? layers_of(*d.scene3) : 0;
  if (!asks_air(d)) return 0;
  return (sizeof(abi::AirHead) + n * (sizeof(abi::AirLayer) + sizeof(abi::AirRow)) + bit_words(*d.scene3, p) * sizeof(U) + 15) & ~std::uint64_t(15);
}

namespace {
// The air as one instant's camera sees it, but for the tiles.
struct Instant {
  scene::CameraStep lens;
  Sight eye;
  U step;  // whose walks it reads
};
std::uint64_t row_bytes(std::uint64_t layers) { return sizeof(abi::AirHead) + layers * (sizeof(abi::AirLayer) + sizeof(abi::AirRow)); }
// Its head, layers and rows, `table` words before the tiles'. `products`: AirHead::bodies. `place`: where the k-th of `order` stands then, which is left as it is drawn, with
// the density as it is drawn.
template <class Place>
void put_instant(const scene::FrameDescription& d, const AirPicture& p, const Instant& at, std::span<const Density* const> order, const std::vector<BodyArea>& bodies, U own, U look, U products, U table, std::byte* out,
                 Place&& place) {
  const U n = U(bodies.size() + order.size());
  const Sight& e = at.eye;
  const auto depth = raster_depth(at.lens);
  const double half = std::tan(double(at.lens.vertical_fov) / 2);
  abi::AirHead head{n, U(bodies.size() + std::size_t(std::ranges::count_if(order, &Density::covers))), tiles(p.width), tiles(p.height),
                    {float(2. / p.width), float(-2. / p.height)}, {float(-1 - e.moved[0]), float(1 - e.moved[1])}, {depth[0], depth[1]}, {0, 0},
                    e.perspective, own, look, products, table, 0, 0, 0};
  if (e.perspective) head.half[0] = float(half * p.width / (p.height - 2 * p.margin)), head.half[1] = float(half * p.height / (p.height - 2 * p.margin));
  if (e.perspective && at.lens.aperture > 0 && at.lens.focus > 0)
    head.kr = float((p.height - 2 * p.margin) / 2. / half * double(at.lens.aperture) / 2), head.focus = 1 / at.lens.focus;
  std::memcpy(out, &head, sizeof head), out += sizeof head;
  std::byte* rows = out + n * sizeof(abi::AirLayer);
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));  // prepare.cpp's
  const auto put_layer = [&](const abi::AirLayer& l, const abi::AirRow& r) {
    std::memcpy(out, &l, sizeof l), out += sizeof l;
    std::memcpy(rows, &r, sizeof r), rows += sizeof r;
  };
  const U steps = U(scene::scene3_steps(d));
  const auto way_of = [&](const BodyArea& a) {  // air.slang, BodyWay
    abi::AirRow r{};
    // From -1 to 1 over a view with a margin is farther than over the picture that was walked.
    const double more[] = {p.width / (p.width - 2. * p.margin), p.height / (p.height - 2. * p.margin), 1, 1};
    const auto put = [&](float (&to)[3], float& with, std::size_t k) {
      double row[4];
      for (std::size_t i = 0; i < 4; ++i) row[i] = a.way[k][i] * more[i] / more[k];
      std::copy_n(row, 3, to), with = float(row[3]);
    };
    put(r.p, r.at, 0), put(r.px, r.inv, 1), put(r.py, r.pad0, 2);
    r.d[0] = float(a.middle), r.d[1] = float(a.from), r.d[2] = float(a.to), r.pad1 = float(a.slabs + 16 * (steps >= kManySteps ? at.step + 1 : 0));
    return r;
  };
  for (U i = 0; i < bodies.size(); ++i) {  // air.slang, airBody
    const BodyArea& a = bodies[i];
    const auto word = [](U v) { return std::bit_cast<float>(v); };
    put_layer({{a.near, a.octaves(), a.far}, 5u | (a.covers ? 1u << 8 : 0u) | (a.domain == schema::RadiometricDomain::DisplayReferred ? 1u << 9 : 0u) | p.margin << 16,
               1.f / float(a.divide), word(i | a.walked << 12), word(a.across | a.tiles << 12), word((a.width - 1) | (a.height - 1) << 16)}, way_of(a));
  }
  for (std::size_t i = 0; i < order.size(); ++i) {
    Map m = place(i);
    const auto [a, gain, start] = resolved(*order[i], m, e, p);
    abi::AirLayer l{};
    const bool shown = a.domain == schema::RadiometricDomain::DisplayReferred;
    for (std::size_t c = 0; c < 3; ++c) l.colour[c] = float(a.color[c] * (shown ? 1. : exposure));
    if (!shown) ir::turn_to_light(l.colour);
    l.kind = U(a.kind) | (a.covers ? 1u << 8 : 0u) | (shown ? 1u << 9 : 0u);
    l.gain = float(gain), l.a = a.shape[0], l.b = a.shape[1], l.start = float(start);
    abi::AirRow r{};
    const auto put = [](float (&to)[3], const V3& v) { std::ranges::transform(v, to, [](double x) { return float(x); }); };
    if (a.kind == Density::Kind::Haze) {
      r.at = 1, r.inv = e.perspective ? 1.f : 0.f;
      const double long_ = std::sqrt(dot(m.z, m.z));
      if (const double h = a.shape[0]; h > 0 && long_ > 0) {
        const V3 up = 1 / (long_ * h) * m.z;
        put(r.p, {0, 0, dot(up, e.eye + e.ahead - m.at)}), put(r.d, {0, 0, dot(up, e.ahead)});
        put(r.px, {0, 0, dot(up, e.across)}), put(r.py, {0, 0, dot(up, e.up)});
      }
    } else if (Map in; inverse(m, in)) {
      // Stated at its own distance, where rounding matters least; of what lies behind the eye or at it, a little before it.
      const V3 eye = in.turn(e.eye) + in.at, ahead = in.turn(e.ahead), x = in.turn(e.across), y = in.turn(e.up);
      const double own = std::max(-dot(eye - V3{0, 0, a.one_way() ? .5 : 0.}, ahead) / dot(ahead, ahead), .25 / std::sqrt(dot(ahead, ahead)));
      const double wide = e.perspective ? own : 1;
      r.at = float(own), r.inv = e.perspective ? float(1 / own) : 0;
      put(r.p, eye + double(r.at) * ahead), put(r.d, ahead), put(r.px, wide * x), put(r.py, wide * y);
    } else {
      r.p[0] = 2, r.p[2] = 2;  // beside it, whatever the line of sight
    }
    put_layer(l, r);
  }
}
void mark(std::vector<U>& bits, U words, U across, U layer, const Tiles& t) {
  for (U y = t.y0; y < t.y1; ++y)
    for (U x = t.x0; x < t.x1; ++x) bits[std::size_t(words) * (y * across + x) + layer / 32] |= 1u << (layer % 32);
}
// The walks that a view reads are those of the picture. One that sees more than that (its margin) has beyond the picture's edge what their last places say.
std::shared_ptr<const std::vector<BodyArea>> walks_of(const scene::FrameDescription& d, const AirPicture& p, U step) { return body_areas(d, {p.width - 2 * p.margin, p.height - 2 * p.margin}, step); }
// Of each of the view's tiles whether it shows some of that.
std::vector<bool> shown_in(const BodyArea& a, const AirPicture& p) {
  if (!p.margin) return a.shows;
  const U across = tiles(p.width - 2 * p.margin), down = tiles(p.height - 2 * p.margin);
  const auto inner = [&](U tile, U all) { return std::min((std::max(tile * abi::kAirTile, p.margin) - p.margin) / abi::kAirTile, all - 1); };
  std::vector<bool> out;
  out.reserve(std::size_t(tiles(p.width)) * tiles(p.height));
  for (U y = 0; y < tiles(p.height); ++y)
    for (U x = 0; x < tiles(p.width); ++x) out.push_back(a.shows[std::size_t(inner(y, down)) * across + inner(x, across)]);
  return out;
}
void mark(std::vector<U>& bits, U words, const std::vector<BodyArea>& bodies, const AirPicture& p) {
  for (U i = 0; i < bodies.size(); ++i) {
    const auto shows = shown_in(bodies[i], p);
    for (std::size_t t = 0; t < shows.size(); ++t)
      if (shows[t]) bits[words * t + i / 32] |= 1u << (i % 32);
  }
}
}  // namespace

void put_air(const scene::FrameDescription& d, const AirPicture& p, U step, U own, U look, U table, std::span<std::byte> to) {
  if (!asks_air(d)) return;
  const scene::Scene3& s = *d.scene3;
  if (to.size() < air_bytes(d, p)) throw std::invalid_argument("view3d: no room for the air");
  const auto order = in_order(s);
  const auto areas = walks_of(d, p, step);
  const U n = U(areas->size() + order.size()), across = tiles(p.width), words = (n + 31) / 32;
  const scene::CameraStep& camera = at_step(d.view->steps, step);
  const Instant at{camera, sight(camera, p), step};
  std::vector<U> bits(std::size_t(words) * across * tiles(p.height));
  mark(bits, words, *areas, p);
  put_instant(d, p, at, order, *areas, own, look, table, U(row_bytes(n) / sizeof(U)), to.data(), [&](std::size_t i) {
    const Map m = placed(*order[i], s.origin, step);
    Map drawn = m;
    const Density a = resolved(*order[i], drawn, at.eye, p).a;
    mark(bits, words, across, U(areas->size() + i), tiles_of(a, drawn, at.eye, p));
    return m;
  });
  std::memcpy(to.data() + row_bytes(n), bits.data(), bits.size() * sizeof(U));
}

namespace {
// The frame at any time of its shutter, 0 to 1. Step s of n stands at (s + 1/2) / n; two and three (scene::with_middle) are those of scene/moments.h.
struct Meanwhile {
  const scene::FrameDescription& d;
  const AirPicture& p;
  U steps;
  std::optional<scene::EyeBetween> eye;
  std::vector<std::optional<scene::Between>> between;
  Meanwhile(const scene::FrameDescription& of, const AirPicture& picture, std::span<const Density* const> order) : d(of), p(picture), steps(U(scene::scene3_steps(of))) {
    if (steps != 2 && steps != 3) return;
    eye.emplace(d.view->steps);
    for (const Density* a : order) between.push_back(a->pose.size() > 1 ? std::optional<scene::Between>(std::in_place, a->pose.front(), a->pose.back()) : std::nullopt);
  }
  U step(double t) const { return std::min(U(t * steps), steps - 1); }
  // The two steps between which it is, or beside which, and how far on from the first.
  std::pair<U, double> after(double t) const {
    const double at = t * steps - .5;
    const U first = U(std::clamp(std::floor(at), 0., std::max(double(steps) - 2, 0.)));
    return {first, at - first};
  }
  Instant at(double t) const {
    Instant out;
    out.step = step(t);
    if (eye) {
      const auto w = eye->world_from_view(16 * t);
      out.lens = eye->lens(16 * t);
      out.eye = sight(out.lens, Map{{w[0], w[1], w[2]}, {w[4], w[5], w[6]}, {w[8], w[9], w[10]}, {w[12], w[13], w[14]}}, p);
      return out;
    }
    if (d.view->steps.size() == 1) return {d.view->steps[0], sight(d.view->steps[0], p), out.step};
    const auto [first, on] = after(t);
    const Sight a = sight(d.view->steps[first], p), b = sight(d.view->steps[first + 1], p);
    const auto mix = [on = on](const V3& x, const V3& y) { return x + on * (y - x); };
    out.lens = d.view->steps[out.step];
    out.eye = {mix(a.eye, b.eye), mix(a.across, b.across), mix(a.up, b.up), mix(a.ahead, b.ahead), a.perspective, {std::lerp(a.moved[0], b.moved[0], on), std::lerp(a.moved[1], b.moved[1], on)}};
    return out;
  }
  Map place(const Density& a, std::size_t k, double t) const {
    if (a.pose.size() == 1) return placed(a.pose[0], d.scene3->origin);
    if (!between.empty()) return placed(between[k]->pose(16 * t), d.scene3->origin);
    const auto [first, on] = after(t);
    const Map m = placed(a.pose[first], d.scene3->origin), n = placed(a.pose[first + 1], d.scene3->origin);
    const auto mix = [on = on](const V3& x, const V3& y) { return x + on * (y - x); };
    return {mix(m.x, n.x), mix(m.y, n.y), mix(m.z, n.z), mix(m.at, n.at)};
  }
};
// Of a thing as it is drawn: where its middle, its ends and its sides are in the picture, px, those before the eye; and within how many px it changes there
// (AirNeed).
struct Shape {
  std::array<std::optional<std::array<double, 2>>, 7> at;
  double soft = INFINITY;
};
Shape shape_of(const Density& a, const Map& m, const Sight& e, const AirPicture& p) {
  Shape out;
  const V3 view[3] = {1 / dot(e.across, e.across) * e.across, 1 / dot(e.up, e.up) * e.up, 1 / dot(e.ahead, e.ahead) * e.ahead};
  const auto length = [](const V3& v) { return std::sqrt(dot(v, v)); };
  const auto seen = [&](const V3& place) -> std::optional<std::array<double, 2>> {
    const V3 v = m.turn(place) + m.at - e.eye;
    const double s = dot(view[2], v), w = e.perspective ? s : 1;
    if (!(s > 1e-3 * std::sqrt(dot(v, v)))) return std::nullopt;
    return std::array{(dot(view[0], v) / w + e.moved[0]) * .5 * p.width, (dot(view[1], v) / w + e.moved[1]) * .5 * p.height};
  };
  const auto px = [&](const V3& place) {  // of the picture in one of the world's units there
    const double s = e.perspective ? dot(view[2], m.turn(place) + m.at - e.eye) : 1;
    return s > 0 ? .5 * p.width / (length(e.across) * s) : 0.;
  };
  const bool one_way = a.one_way();
  const std::array<V3, 7> places = one_way ? std::array<V3, 7>{V3{0, 0, 0}, {0, 0, 1}, {1, 0, 1}, {0, 1, 1}, {-1, 0, 1}, {0, -1, 1}, {0, 0, .5}}
                                           : std::array<V3, 7>{V3{0, 0, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
  for (std::size_t k = 0; k < places.size(); ++k) out.at[k] = seen(places[k]);
  const double thin = std::min({length(m.x), length(m.y), one_way ? INFINITY : length(m.z)});
  // A ball's light rises steeply at its rim: n instants that lie h of its radius apart leave up to a sixth of its light times h^1.5 there as rims
  // of their own, two and a half codes of white at this.
  if (a.kind == Density::Kind::Ball) out.soft = .16 * thin * px({});
  if (a.kind == Density::Kind::Halo) out.soft = a.shape[0] * thin * px({});
  if (a.kind == Density::Kind::Cone) out.soft = .5 * std::min(a.shape[0] * px({}), px({0, 0, 1})) * thin;
  if (a.kind == Density::Kind::Shaft) out.soft = std::min(a.shape[0] * length(m.x), a.shape[1] * length(m.y)) * std::min(px({}), px({0, 0, 1}));
  return out;
}
double most_moved(const Shape& a, const Shape& b) {
  double way = 0;
  for (std::size_t k = 0; k < a.at.size(); ++k)
    if (a.at[k] && b.at[k]) way = std::max(way, std::hypot((*b.at[k])[0] - (*a.at[k])[0], (*b.at[k])[1] - (*a.at[k])[1]));
  return way;
}
constexpr U kParts = 8;  // of the shutter, over each of which the tiles take the box of what is at both its ends
}  // namespace

AirShutter::AirShutter(const scene::FrameDescription& frame, const AirPicture& p) : frame_(&frame), picture_(p) {
  if (!frame.scene3 || frame.scene3->densities.empty()) return;
  const auto order = in_order(*frame.scene3);
  const Meanwhile all(frame, p, order);
  layers_ = U(layers_of(*frame.scene3));
  const U walked = layers_ - U(order.size());
  needs_.resize(layers_);
  const bool camera = frame.view->steps.size() > 1;
  for (U i = 0; i < walked; ++i) needs_[i] = {all.steps > 1 ? float(all.steps) : 0.f, 1.f};  // of a body each step's own walk
  for (std::size_t i = 0; i < order.size(); ++i) {
    const Density& a = *order[i];
    abi::AirNeed& need = needs_[walked + i];
    need = {0, 1e6f};
    const bool still = !camera && a.pose.size() == 1;
    if (a.kind == Density::Kind::Haze) {  // one that thins out upward, as the eye rises and nods
      if (a.shape[0] > 0 && !still) need = {4, 1};
      continue;
    }
    std::optional<Shape> before;
    double way = 0, soft = INFINITY;
    for (U k = 0; k <= (still ? 0u : 4u); ++k) {
      const Sight e = all.at(k / 4.).eye;
      Map m = all.place(a, i, k / 4.);
      const Density drawn = resolved(a, m, e, p).a;
      Shape now = shape_of(drawn, m, e, p);
      if (before) way += most_moved(*before, now);
      soft = std::min(soft, now.soft), before = std::move(now);
    }
    need = {float(std::min(way, 1e6)), float(std::clamp(soft, .5, 1e6))};
  }
  double most = 0;
  for (U i = walked; i < layers_; ++i) most = std::max(most, double(needs_[i].way) / needs_[i].soft);
  moments_ = std::bit_ceil(U(std::clamp(std::ceil(most), double(kLeastMoments), double(kMostMoments))));
  if (walked) moments_ = std::max(moments_, std::bit_ceil(all.steps));
}
std::uint64_t AirShutter::stride() const { return (row_bytes(layers_) + 15) & ~std::uint64_t(15); }
std::uint64_t AirShutter::bytes() const {
  if (!layers_) return 0;
  const std::uint64_t words = std::uint64_t(layers_ + 31) / 32 * tiles(picture_.width) * tiles(picture_.height);
  return (sizeof(abi::AirShutter) + moments_ * stride() + layers_ * sizeof(abi::AirNeed) + words * sizeof(U) + 15) & ~std::uint64_t(15);
}
void AirShutter::put(U own, U look, U bodies, std::span<std::byte> to, const AirSpread& spread) const {
  if (!layers_) return;
  if (to.size() < bytes()) throw std::invalid_argument("view3d: no room for the shutter's air");
  const scene::FrameDescription& d = *frame_;
  const AirPicture& p = picture_;
  const auto order = in_order(*d.scene3);
  const Meanwhile all(d, p, order);
  const U walked = layers_ - U(order.size()), across = tiles(p.width), words = (layers_ + 31) / 32;
  const std::uint64_t needs = sizeof(abi::AirShutter) + moments_ * stride(), table = needs + layers_ * sizeof(abi::AirNeed);
  const abi::AirShutter head{moments_, U(stride() / sizeof(U)), layers_, U(needs / sizeof(U)), U(d.overlay.size())};
  std::memcpy(to.data(), &head, sizeof head);
  std::memcpy(to.data() + needs, needs_.data(), needs_.size() * sizeof(abi::AirNeed));
  std::vector<std::shared_ptr<const std::vector<BodyArea>>> areas(walked ? all.steps : 1);
  for (U k = 0; k < areas.size(); ++k) areas[k] = body_areas(d, p, k);
  for (U k = 0; k < moments_; ++k) {
    const double t = (k + .5) / moments_;
    const Instant at = all.at(t);
    const std::uint64_t begins = sizeof(abi::AirShutter) + k * stride();
    put_instant(d, p, at, order, *areas[walked ? at.step : 0], own, look, bodies + 2 * walked * at.step, U((table - begins) / sizeof(U)), to.data() + begins, [&](std::size_t i) { return all.place(*order[i], i, t); });
  }
  std::vector<U> bits(std::size_t(words) * across * tiles(p.height));
  for (const auto& of : areas) mark(bits, words, *of, p);
  std::vector<Instant> ends;
  const bool camera = d.view->steps.size() > 1;
  for (U k = 0; k <= (camera || all.steps > 1 ? kParts : 0); ++k) ends.push_back(all.at(double(k) / kParts));
  for (std::size_t i = 0; i < order.size(); ++i) {
    const Density& a = *order[i];
    const bool still = !camera && a.pose.size() == 1;
    Box last;  // where it was at the end before, over the picture's half width and height and as the lens is moved; it may be beside the picture
    for (U k = 0; k < (still ? 1 : ends.size()); ++k) {
      const Sight& eye = ends[k].eye;
      Map m = all.place(a, i, double(k) / kParts);
      const Density drawn = resolved(a, m, eye, p).a;
      Box now = box_of(drawn, m, eye, p);
      const bool there = now.lo[0] <= now.hi[0];
      if (spread && there) {
        double near = INFINITY, far = -INFINITY;
        std::array<V3, 8> corners;
        for (int c = 0; c < 8; ++c) corners[std::size_t(c)] = {c & 1 ? 1. : -1., c & 2 ? 1. : -1., c & 4 ? 1. : drawn.one_way() ? 0. : -1.};
        Box none;
        corner_bounds(corners, m, eye, none, &near, &far);
        const double more = std::clamp(spread(std::max(near, 0.), std::max(far, 0.)), 0., double(std::max(p.width, p.height)));
        for (int c = 0; c < 2; ++c) now.lo[c] -= 2 * more / (c ? p.height : p.width), now.hi[c] += 2 * more / (c ? p.height : p.width);
      }
      for (int c = 0; c < 2; ++c) now.lo[c] += eye.moved[c], now.hi[c] += eye.moved[c];
      Box both = now;
      if (there && last.lo[0] <= last.hi[0])
        for (int c = 0; c < 2; ++c) both.lo[c] = std::min(last.lo[c], now.lo[c]), both.hi[c] = std::max(last.hi[c], now.hi[c]);
      Sight unmoved = eye;
      unmoved.moved[0] = unmoved.moved[1] = 0;
      mark(bits, words, across, U(walked + i), there ? tiles_of(both, unmoved, p) : Tiles{});
      last = now;
    }
  }
  std::memcpy(to.data() + table, bits.data(), bits.size() * sizeof(U));
}

AirTiles air_tiles(const scene::FrameDescription& d, const AirPicture& p, U step, std::span<const U> among) {
  const U across = tiles(p.width), columns = (p.width + 7) / 8, rows = (p.height + 7) / 8;
  std::vector<bool> has(std::size_t(across) * tiles(p.height)), walked(has.size());
  const Sight e = sight(at_step(d.view->steps, step), p);
  for (const auto areas = walks_of(d, p, step); const BodyArea& a : *areas) {
    const auto shows = shown_in(a, p);
    for (std::size_t t = 0; t < walked.size(); ++t) walked[t] = walked[t] || shows[t];
  }
  for (const Density& a : d.scene3->densities) {
    if (is_walked(a)) continue;
    Map m = placed(a, d.scene3->origin, step);
    const Density wide = resolved(a, m, e, p).a;
    const Tiles t = tiles_of(wide, m, e, p);
    for (U y = t.y0; y < t.y1; ++y) std::fill_n(has.begin() + std::ptrdiff_t(y * across + t.x0), t.x1 - t.x0, true);
  }
  AirTiles out;
  const auto put = [&](U x, U y) {
    const std::size_t t = y / 2 * across + x / 2;
    (walked[t] ? out.bodies : has[t] ? out.some : out.none).push_back(y * columns + x);
  };
  if (p.lines && !d.scene3->lines.empty()) has.assign(has.size(), true);  // where they are is known on the GPU alone
  if (among.empty())
    for (U y = 0; y < rows; ++y)
      for (U x = 0; x < columns; ++x) put(x, y);
  else
    for (const U t : among) put(t % columns, t / columns);
  return out;
}

}  // namespace palladion::render::view3d
