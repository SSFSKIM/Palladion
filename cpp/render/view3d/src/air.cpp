#include "palladion/render/view3d/air.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "palladion/ir/look.h"
#include "palladion/render/view3d/prepare.h"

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
// eye + (s ahead + s (q.x across + q.y up)) in perspective, and eye + s ahead + q.x across + q.y up else.
struct Sight {
  V3 eye, across, up, ahead;
  bool perspective;
};
Sight sight(const scene::CameraStep& c, const AirPicture& p) {
  const auto& v = c.view_from_world;
  Map world;
  const auto column = [&](int k) { return V3{v[std::size_t(4 * k)], v[std::size_t(4 * k + 1)], v[std::size_t(4 * k + 2)]}; };
  if (!inverse({column(0), column(1), column(2), column(3)}, world)) throw std::invalid_argument("view.steps: the camera has no place");
  const double unit = std::sqrt(dot(world.z, world.z));
  const bool perspective = c.projection == schema::Projection::Perspective;
  const double half = perspective ? std::tan(double(c.vertical_fov) / 2) / unit : double(c.ortho_height) / 2;
  const double wide = double(p.width) / (p.height - 2 * p.margin), high = double(p.height) / (p.height - 2 * p.margin);  // over the frame's height
  return {world.at, half * wide * world.x, half * high * world.y, -1 / unit * world.z, perspective};
}

template <class T>
const T& at_step(const std::vector<T>& all, U k) {
  return all.size() == 1 ? all.front() : all.at(k);
}
Map placed(const Density& d, const scene::Vec3d& origin, U step) {
  const scene::Pose& p = at_step(d.pose, step);
  const auto column = [&](std::size_t k) { return V3{p.turn[4 * k], p.turn[4 * k + 1], p.turn[4 * k + 2]}; };
  return {column(0), column(1), column(2), {p.at[0] - origin[0], p.at[1] - origin[1], p.at[2] - origin[2]}};
}

// Its sum through the middle, across what has a length.
double through_middle(const Density& d) {
  const double a = d.shape[0], half = 9. / 16, w = 1 / (1 + a * a);  // `half`: what is left two fifths of the way along
  if (d.kind == Density::Kind::Ball) return 16. / 15;
  if (d.kind == Density::Kind::Cone) return 16. / 15 / ((1 + a) / 2) * half;
  if (d.kind == Density::Kind::Shaft) return (2 - a) * half;
  return 2 / a * std::atan(1 / a) - 2 * w * (1 + w * (2. / 3 + w * 8 / 15));
}

// The part of the picture, -1 to 1 each way, where it may show.
struct Box {
  double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
  void whole() { lo[0] = lo[1] = -1, hi[0] = hi[1] = 1; }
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

// A Cone's or a Shaft's: by its eight corners, which lie round it.
void corner_bounds(const Density& a, const Map& m, const Sight& e, Box& box) {
  const V3 view[3] = {1 / dot(e.across, e.across) * e.across, 1 / dot(e.up, e.up) * e.up, 1 / dot(e.ahead, e.ahead) * e.ahead};
  V3 seen[8];
  int before = 0;
  for (int k = 0; k < 8; ++k) {
    const double z = k >> 2, r = a.kind == Density::Kind::Cone && z == 0 ? a.shape[0] : 1;
    const V3 p = m.turn({k & 1 ? r : -r, k & 2 ? r : -r, z}) + m.at - e.eye;
    seen[k] = {dot(view[0], p), dot(view[1], p), dot(view[2], p)};
    before += seen[k][2] > 1e-6;
  }
  if (!before) return;
  if (e.perspective && before < 8) return box.whole();
  for (const V3& p : seen)
    for (int c = 0; c < 2; ++c) {
      const double v = e.perspective ? p[std::size_t(c)] / p[2] : p[std::size_t(c)];
      box.lo[c] = std::min(box.lo[c], v), box.hi[c] = std::max(box.hi[c], v);
    }
}
void bounds(const Density& a, const Map& m, const Sight& e, Box& box) {
  if (Map in; !inverse(m, in)) return;
  if (a.kind >= Density::Kind::Cone) corner_bounds(a, m, e, box);
  else ball_bounds(m, e, box);
}

// A pixel asks along one line of sight. What is thinner than that can show would come and go as it moves; it is drawn as wide
// as that takes, and as much fainter: a far lamp, a thin beam, a window's sharp edge. Its picture holds as much light as before.
constexpr double kWidth = 1.5, kCore = .55;  // px: of a side that falls to nothing, and of a Halo's core
struct Resolved {
  Density a;
  double gain, start = 1;  // AirLayer's
};
Resolved resolved(const Density& given, std::span<Map> at, std::span<const Sight> eyes, const AirPicture& p) {
  Resolved r{given, given.kind == Density::Kind::Haze ? given.amount : given.amount / through_middle(given)};
  if (given.kind == Density::Kind::Haze) return r;
  Density& d = r.a;
  if (d.kind == Density::Kind::Shaft) d.shape[1] = d.shape[0];  // the softness along y, by itself from here on
  const Sight& e = eyes[at.size() / 2];
  const Map& m = at[at.size() / 2];
  const auto length = [](const V3& v) { return std::sqrt(dot(v, v)); };
  const auto px = [&](const V3& place) {  // a pixel's width there, in the scene's units
    return 2 * length(e.across) / p.width * (e.perspective ? std::max(dot(e.ahead, place - e.eye) / dot(e.ahead, e.ahead), 0.) : 1);
  };
  const auto widen = [&](double x, double y, double z) {
    for (Map& to : at) to.x = x * to.x, to.y = y * to.y, to.z = z * to.z;
  };
  if (d.kind == Density::Kind::Ball || d.kind == Density::Kind::Halo) {
    // Its outline is an ellipse, of which the shorter half axis counts.
    const auto row = [&](const V3& v) { const V3 u = 1 / length(v) * v; return V3{dot(u, m.x), dot(u, m.y), dot(u, m.z)}; };
    const V3 i = row(e.across), j = row(e.up);
    const double a = dot(i, i), b = dot(i, j), c = dot(j, j), one = px(m.at);
    double half = std::sqrt(std::max((a + c - std::hypot(a - c, 2 * b)) / 2, 0.));
    if (half > 0 && half < kWidth * one) {
      const double k = kWidth * one / half;
      widen(k, k, k), half *= k, r.gain /= k * k;
    }
    if (d.kind == Density::Kind::Halo && half > 0) d.shape[0] = std::max(d.shape[0], float(kCore * one / half));
    return r;
  }
  const double start = px(m.at), end = px(m.at + m.z), x = length(m.x), y = length(m.y), most = std::max(start, end);
  if (!(x > 0 && y > 0)) return r;
  const bool cone = d.kind == Density::Kind::Cone;
  r.start = std::clamp(kWidth * start / std::max(length(m.z), 1e-30), 1e-6, 1.);
  const double kx = std::max(1., kWidth * (cone ? end : most) / x), ky = std::max(1., kWidth * (cone ? end : most) / y);
  widen(kx, ky, 1);
  if (cone) {  // one that ends nearer than its lamp stands may be the wider there
    r.gain /= std::sqrt(kx * ky);
    d.shape[0] = std::max(d.shape[0], float(kWidth * start / std::min(kx * x, ky * y)));
    return r;
  }
  r.gain /= std::sqrt(kx * ky);
  const double was = 2 - d.shape[0];
  d.shape[0] = std::max(d.shape[0], float(std::min(kWidth * most / (kx * x), 1.)));
  d.shape[1] = std::max(d.shape[1], float(std::min(kWidth * most / (ky * y), 1.)));
  r.gain *= was / (2 - d.shape[0]) * was / (2 - d.shape[1]);
  return r;
}

std::vector<const Density*> in_order(const scene::Scene3& s) {  // those that cover first
  std::vector<const Density*> out;
  for (const bool covers : {true, false})
    for (const Density& d : s.densities)
      if (d.covers == covers) out.push_back(&d);
  return out;
}
constexpr U tiles(U px) { return (px + abi::kAirTile - 1) / abi::kAirTile; }
std::uint64_t bit_words(const scene::Scene3& s, const AirPicture& p) {
  return std::uint64_t(s.densities.size() + 31) / 32 * tiles(p.width) * tiles(p.height);
}
// The tiles where a layer may show at any of these moments, half open; none: x0 == x1.
struct Tiles {
  U x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
Tiles tiles_of(const Box& b, const AirPicture& p) {
  if (!(b.lo[0] <= b.hi[0])) return {};
  // Half a pixel more on each side, for the float arithmetic of whoever asks.
  const auto range = [](double lo, double hi, U px) {
    const double a = std::clamp((lo * .5 + .5) * px - .5, 0., double(px)), z = std::clamp((hi * .5 + .5) * px + .5, 0., double(px));
    return std::pair{U(a) / abi::kAirTile, a < z ? std::min(U(std::ceil(z)) / abi::kAirTile + 1, tiles(px)) : 0};
  };
  const auto [x0, x1] = range(b.lo[0], b.hi[0], p.width);
  const auto [y0, y1] = range(-b.hi[1], -b.lo[1], p.height);
  return x0 < x1 && y0 < y1 ? Tiles{x0, y0, x1, y1} : Tiles{};
}
Tiles tiles_of(const Density& a, const Map* at, std::span<const Sight> eyes, const AirPicture& p, Box* where = nullptr) {
  Box box;
  if (a.kind == Density::Kind::Haze) box.whole();
  else
    for (std::size_t k = 0; k < eyes.size(); ++k) bounds(a, at[k], eyes[k], box);
  if (a.kind >= Density::Kind::Cone)  // half of where it begins lies before it
    for (int c = 0; c < 2; ++c) {
      const double more = kWidth / (c ? p.height : p.width);
      box.lo[c] -= more, box.hi[c] += more;
    }
  if (where) *where = box;
  return tiles_of(box, p);
}
std::vector<Sight> sights(const scene::View& view, const AirPicture& p, std::span<const U> steps) {
  std::vector<Sight> out;
  for (const U k : steps) out.push_back(sight(at_step(view.steps, k), p));
  return out;
}
// How often a layer passes by its own width on the picture while the shutter is open, and one over that width in px.
struct Pace {
  float passes = 0, narrow = 0;
};
Pace pace_of(const Density& a, std::span<const Map> at, std::span<const Sight> eyes, const AirPicture& p) {
  const double high = p.height - 2. * p.margin, more = at.size() > 1 ? double(at.size()) / double(at.size() - 1) : 0;
  if (a.kind == Density::Kind::Haze) return a.shape[0] > 0 ? Pace{at.size() > 1 ? 2.f : 0.f, float(10 / high)} : Pace{};
  double width = high, way = 0;
  Box before;
  for (std::size_t k = 0; k < at.size(); ++k) {
    Box now;
    bounds(a, at[k], eyes[k], now);
    if (!(now.lo[0] <= now.hi[0])) continue;
    const double px[2] = {p.width / 2., p.height / 2.};
    width = std::min({width, (now.hi[0] - now.lo[0]) * px[0], (now.hi[1] - now.lo[1]) * px[1]});
    if (before.lo[0] <= before.hi[0]) {
      double step = 0;
      for (int c = 0; c < 2; ++c) step = std::max({step, std::fabs(now.lo[c] - before.lo[c]) * px[c], std::fabs(now.hi[c] - before.hi[c]) * px[c]});
      way += step;
    }
    before = now;
  }
  // A Ball is about as wide as half of its side, a Halo's bright middle as its core, a Cone's as the lamp; a Shaft's side as it
  // is soft.
  const double narrow = 1 / std::max(width * (a.kind == Density::Kind::Ball ? .25 : std::max((a.kind == Density::Kind::Cone ? .25 : .5) * a.shape[0], .02)), 1.);
  // Something may turn where it is, or pass by the eye.
  return {float(std::min(at.size() > 1 ? std::max(way * more * narrow, .1) : 0., 1000.)), float(narrow)};
}
std::uint16_t half_of(float v) {  // rounded up a little, and never to nothing
  if (!(v > 0)) return 0;
  int e;
  const float m = std::frexp(std::clamp(v, 0x1p-14f, 60000.f), &e);  // m in [.5, 1)
  const U bits = U(std::ceil((double(m) * 2 - 1) * 1024));
  return std::uint16_t(((U(e - 1 + 15)) << 10) + bits);
}
bool same(const void* a, const void* b, std::size_t n) { return !std::memcmp(a, b, n); }
}  // namespace

AirLook AirLook::of(const scene::FrameDescription& d, std::string_view asked) {
  AirLook out;
  if (!d.scene3->lights_air() || (out.by = developer(ir::shown_by(asked, d.scene3->air_look))) == Developer::None) return out;
  std::array<double, 3> shown;
  std::ranges::transform(d.view->background, shown.begin(), [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); });
  const auto light = light_of(out.by, shown), back = view3d::developed(out.by, light);
  std::ranges::transform(light, out.behind.begin(), [](double v) { return float(v); });
  std::ranges::transform(back, out.developed.begin(), [](double v) { return float(v); });
  return out;
}

bool air_moves(const scene::FrameDescription& d) {
  const auto alike = [](const auto& all) { return std::ranges::all_of(all, [&](const auto& x) { return same(&x, &all.front(), sizeof x); }); };
  if (!d.scene3 || d.scene3->densities.empty()) return false;
  return !alike(d.view->steps) || !std::ranges::all_of(d.scene3->densities, [&](const Density& a) { return alike(a.pose); });
}

std::uint64_t air_bytes(const scene::FrameDescription& d, const AirPicture& p, U moments, bool paced) {
  const auto n = d.scene3 ? std::uint64_t(d.scene3->densities.size()) : 0;
  if (!n) return 0;
  return (sizeof(abi::AirHead) + n * (sizeof(abi::AirLayer) + moments * sizeof(abi::AirRow)) + (bit_words(*d.scene3, p) + (paced ? tiles(p.width) * tiles(p.height) : 0)) * sizeof(U) + 15) & ~std::uint64_t(15);
}

void put_air(const scene::FrameDescription& d, const AirPicture& p, std::span<const U> steps, U records, const AirLook& look, std::span<std::byte> to, std::optional<U> reach) {
  if (!d.scene3 || d.scene3->densities.empty()) return;
  const scene::Scene3& s = *d.scene3;
  if (to.size() < air_bytes(d, p, U(steps.size()), reach.has_value())) throw std::invalid_argument("view3d: no room for the air");
  const auto order = in_order(s);
  const U n = U(order.size()), across = tiles(p.width), down = tiles(p.height), words = (n + 31) / 32;
  const auto& cameras = d.view->steps;
  const scene::CameraStep& first = at_step(cameras, steps[0]);
  const auto depth = raster_depth(first);
  const bool perspective = first.projection == schema::Projection::Perspective;
  const double half = std::tan(double(first.vertical_fov) / 2);
  abi::AirHead head{n, U(std::ranges::count_if(order, &Density::covers)), across, U(steps.size()),
                    {float(2. / p.width), float(-2. / p.height)}, {-1, 1}, {depth[0], depth[1]}, {0, 0}, perspective, records, down, U(look.by), {look.behind[0], look.behind[1], look.behind[2]}, 0, {look.developed[0], look.developed[1], look.developed[2]}, 0};
  if (perspective) head.half[0] = float(half * p.width / (p.height - 2 * p.margin)), head.half[1] = float(half * p.height / (p.height - 2 * p.margin));
  std::byte* out = to.data();
  std::memcpy(out, &head, sizeof head), out += sizeof head;
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));  // prepare.cpp's
  std::byte* rows = out + n * sizeof(abi::AirLayer);
  const auto eyes = sights(*d.view, p, steps);
  std::vector<Map> maps(steps.size());
  std::vector<U> bits(std::size_t(words) * across * down);
  std::vector<Pace> paces(reach ? across * down : 0);
  for (U i = 0; i < n; ++i) {
    for (std::size_t k = 0; k < steps.size(); ++k) maps[k] = placed(*order[i], s.origin, steps[k]);
    const auto [a, gain, start] = resolved(*order[i], maps, eyes, p);
    abi::AirLayer l{};
    const bool shown = a.domain == schema::RadiometricDomain::DisplayReferred;
    for (std::size_t c = 0; c < 3; ++c) l.colour[c] = float(a.color[c] * (shown ? 1. : exposure));
    l.kind = U(a.kind) | (a.covers ? 1u << 8 : 0u) | (shown ? 1u << 9 : 0u);
    l.gain = float(gain), l.a = a.shape[0], l.b = a.shape[1], l.start = float(start);
    std::memcpy(out, &l, sizeof l), out += sizeof l;
    // What has a place has its rows stated at its own distance, where rounding matters least; behind the eye or at it, a
    // little before it. One distance for all moments, between which a row is then linear.
    double own = 1;
    if (Map in; a.kind != Density::Kind::Haze && inverse(maps[steps.size() / 2], in)) {
      const Sight& e = eyes[steps.size() / 2];
      const V3 eye = in.turn(e.eye) + in.at - V3{0, 0, a.kind >= Density::Kind::Cone ? .5 : 0.}, ahead = in.turn(e.ahead);
      own = std::max(-dot(eye, ahead) / dot(ahead, ahead), .25 / std::sqrt(dot(ahead, ahead)));
    }
    for (std::size_t k = 0; k < steps.size(); ++k) {
      const Sight& e = eyes[k];
      const Map& m = maps[k];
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
        const V3 eye = in.turn(e.eye) + in.at, ahead = in.turn(e.ahead), x = in.turn(e.across), y = in.turn(e.up);
        const double wide = e.perspective ? own : 1;
        r.at = float(own), r.inv = e.perspective ? float(1 / own) : 0;
        put(r.p, eye + double(r.at) * ahead), put(r.d, ahead), put(r.px, wide * x), put(r.py, wide * y);
      } else {
        r.p[0] = 2, r.p[2] = 2;  // beside it, whatever the line of sight
      }
      std::memcpy(rows, &r, sizeof r), rows += sizeof r;
    }
    const Tiles t = tiles_of(a, maps.data(), eyes, p);
    for (U y = t.y0; y < t.y1; ++y)
      for (U x = t.x0; x < t.x1; ++x) bits[std::size_t(words) * (y * across + x) + i / 32] |= 1u << (i % 32);
    if (!reach || t.x0 == t.x1) continue;
    const Pace pace = pace_of(a, maps, eyes, p);
    const U beside = tiles(*reach);
    for (U y = t.y0 - std::min(t.y0, beside); y < std::min(t.y1 + beside, down); ++y)
      for (U x = t.x0 - std::min(t.x0, beside); x < std::min(t.x1 + beside, across); ++x) {
        Pace& to = paces[y * across + x];
        to.narrow = std::max(to.narrow, pace.narrow);
        if (y >= t.y0 && y < t.y1 && x >= t.x0 && x < t.x1) to.passes = std::max(to.passes, pace.passes);
      }
  }
  out = rows;
  std::memcpy(out, bits.data(), bits.size() * sizeof(U)), out += bits.size() * sizeof(U);
  std::vector<U> words_of(paces.size());
  std::ranges::transform(paces, words_of.begin(), [](const Pace& a) { return U(half_of(a.passes)) | U(half_of(a.narrow)) << 16; });
  if (reach) std::memcpy(out, words_of.data(), words_of.size() * sizeof(U));
}

AirTiles air_tiles(const scene::FrameDescription& d, const AirPicture& p, std::span<const U> steps, std::span<const U> among) {
  const U across = tiles(p.width), columns = (p.width + 7) / 8, rows = (p.height + 7) / 8;
  std::vector<bool> has(std::size_t(across) * tiles(p.height));
  const auto eyes = sights(*d.view, p, steps);
  std::vector<Map> maps(steps.size());
  for (const Density& a : d.scene3->densities) {
    for (std::size_t k = 0; k < steps.size(); ++k) maps[k] = placed(a, d.scene3->origin, steps[k]);
    const Tiles t = tiles_of(resolved(a, maps, eyes, p).a, maps.data(), eyes, p);
    for (U y = t.y0; y < t.y1; ++y) std::fill_n(has.begin() + std::ptrdiff_t(y * across + t.x0), t.x1 - t.x0, true);
  }
  AirTiles out;
  const auto put = [&](U x, U y) { (has[y / 2 * across + x / 2] ? out.some : out.none).push_back(y * columns + x); };
  if (among.empty())
    for (U y = 0; y < rows; ++y)
      for (U x = 0; x < columns; ++x) put(x, y);
  else
    for (const U t : among) put(t % columns, t / columns);
  return out;
}

}  // namespace palladion::render::view3d
