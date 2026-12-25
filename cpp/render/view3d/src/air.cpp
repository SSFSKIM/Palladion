#include "palladion/render/view3d/air.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "palladion/ir/light_colour.h"
#include "palladion/ir/look.h"
#include "palladion/ir/output_transform.h"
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
  const double a = d.shape[0], half = 27. / 64, w = 1 / (1 + a * a);  // `half`: what is left halfway along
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
  if (a.one_way()) corner_bounds(a, m, e, box);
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
// The tiles where a layer may show, half open; none: x0 == x1.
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
Tiles tiles_of(const Density& a, const Map& m, const Sight& e, const AirPicture& p) {
  Box box;
  if (a.kind == Density::Kind::Haze) box.whole();
  else bounds(a, m, e, box);
  if (a.one_way())  // half of where it begins lies before it
    for (int c = 0; c < 2; ++c) {
      const double more = kWidth / (c ? p.height : p.width);
      box.lo[c] -= more, box.hi[c] += more;
    }
  return tiles_of(box, p);
}
}  // namespace

U air_look(const scene::FrameDescription& d, const schema::PresetSettingsT& s) {
  if (!d.scene3->develops()) return 0;
  const auto look = ir::shown_by(s.view_transform, d.scene3->air_look);
  return (look == "Khronos PBR Neutral" ? 1 : look == "AgX" ? 2 : 3) + (s.output_transform == ir::name(ir::OutputTransform::Pq) ? 3 : 0);
}

std::uint64_t air_bytes(const scene::FrameDescription& d, const AirPicture& p) {
  const auto n = d.scene3 ? std::uint64_t(d.scene3->densities.size()) : 0;
  if (!n) return 0;
  return (sizeof(abi::AirHead) + n * (sizeof(abi::AirLayer) + sizeof(abi::AirRow)) + bit_words(*d.scene3, p) * sizeof(U) + 15) & ~std::uint64_t(15);
}

void put_air(const scene::FrameDescription& d, const AirPicture& p, U step, U own, U look, std::span<std::byte> to) {
  if (!d.scene3 || d.scene3->densities.empty()) return;
  const scene::Scene3& s = *d.scene3;
  if (to.size() < air_bytes(d, p)) throw std::invalid_argument("view3d: no room for the air");
  const auto order = in_order(s);
  const U n = U(order.size()), across = tiles(p.width), down = tiles(p.height), words = (n + 31) / 32;
  const scene::CameraStep& camera = at_step(d.view->steps, step);
  const Sight e = sight(camera, p);
  const auto depth = raster_depth(camera);
  const double half = std::tan(double(camera.vertical_fov) / 2);
  abi::AirHead head{n, U(std::ranges::count_if(order, &Density::covers)), across, down,
                    {float(2. / p.width), float(-2. / p.height)}, {-1, 1}, {depth[0], depth[1]}, {0, 0},
                    e.perspective, own, look, 0};
  if (e.perspective) head.half[0] = float(half * p.width / (p.height - 2 * p.margin)), head.half[1] = float(half * p.height / (p.height - 2 * p.margin));
  std::byte* out = to.data();
  std::memcpy(out, &head, sizeof head), out += sizeof head;
  std::byte* rows = out + n * sizeof(abi::AirLayer);
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));  // prepare.cpp's
  std::vector<U> bits(std::size_t(words) * across * down);
  for (U i = 0; i < n; ++i) {
    Map m = placed(*order[i], s.origin, step);
    const auto [a, gain, start] = resolved(*order[i], m, e, p);
    abi::AirLayer l{};
    const bool shown = a.domain == schema::RadiometricDomain::DisplayReferred;
    for (std::size_t c = 0; c < 3; ++c) l.colour[c] = float(a.color[c] * (shown ? 1. : exposure));
    if (!shown) ir::turn_to_light(l.colour);
    l.kind = U(a.kind) | (a.covers ? 1u << 8 : 0u) | (shown ? 1u << 9 : 0u);
    l.gain = float(gain), l.a = a.shape[0], l.b = a.shape[1], l.start = float(start);
    std::memcpy(out, &l, sizeof l), out += sizeof l;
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
    std::memcpy(rows, &r, sizeof r), rows += sizeof r;
    const Tiles t = tiles_of(a, m, e, p);
    for (U y = t.y0; y < t.y1; ++y)
      for (U x = t.x0; x < t.x1; ++x) bits[std::size_t(words) * (y * across + x) + i / 32] |= 1u << (i % 32);
  }
  std::memcpy(rows, bits.data(), bits.size() * sizeof(U));
}

AirTiles air_tiles(const scene::FrameDescription& d, const AirPicture& p, U step, std::span<const U> among) {
  const U across = tiles(p.width), columns = (p.width + 7) / 8, rows = (p.height + 7) / 8;
  std::vector<bool> has(std::size_t(across) * tiles(p.height));
  const Sight e = sight(at_step(d.view->steps, step), p);
  for (const Density& a : d.scene3->densities) {
    Map m = placed(a, d.scene3->origin, step);
    const Density wide = resolved(a, m, e, p).a;
    const Tiles t = tiles_of(wide, m, e, p);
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
