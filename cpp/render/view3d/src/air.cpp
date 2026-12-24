#include "palladion/render/view3d/air.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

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

// Of a Halo, its sum through the middle.
double through_middle(const Density& d) {
  if (d.kind == Density::Kind::Ball) return 16. / 15;
  const double a = d.shape[0];
  return 2 / a * std::atan(1 / a) - 2 / (1 + a * a);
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
}  // namespace

std::uint64_t air_bytes(const scene::FrameDescription& d, const AirPicture& p, U moments) {
  const auto n = d.scene3 ? std::uint64_t(d.scene3->densities.size()) : 0;
  if (!n) return 0;
  return (sizeof(abi::AirHead) + n * (sizeof(abi::AirLayer) + moments * sizeof(abi::AirRow)) + bit_words(*d.scene3, p) * sizeof(U) + 15) & ~std::uint64_t(15);
}

void put_air(const scene::FrameDescription& d, const AirPicture& p, std::span<const U> steps, U records, std::span<std::byte> to) {
  if (!d.scene3 || d.scene3->densities.empty()) return;
  const scene::Scene3& s = *d.scene3;
  if (to.size() < air_bytes(d, p, U(steps.size()))) throw std::invalid_argument("view3d: no room for the air");
  const auto order = in_order(s);
  const U n = U(order.size()), across = tiles(p.width), down = tiles(p.height), words = (n + 31) / 32;
  const auto& cameras = d.view->steps;
  const scene::CameraStep& first = at_step(cameras, steps[0]);
  const auto depth = raster_depth(first);
  const bool perspective = first.projection == schema::Projection::Perspective;
  const double half = std::tan(double(first.vertical_fov) / 2);
  abi::AirHead head{n, U(std::ranges::count_if(order, &Density::covers)), across, U(steps.size()),
                    {float(2. / p.width), float(-2. / p.height)}, {-1, 1}, {depth[0], depth[1]}, {0, 0}, perspective, records, {}};
  if (perspective) head.half[0] = float(half * p.width / (p.height - 2 * p.margin)), head.half[1] = float(half * p.height / (p.height - 2 * p.margin));
  std::byte* out = to.data();
  std::memcpy(out, &head, sizeof head), out += sizeof head;
  const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));  // prepare.cpp's
  for (const Density* a : order) {
    abi::AirLayer l{};
    const bool shown = a->domain == schema::RadiometricDomain::DisplayReferred;
    for (std::size_t c = 0; c < 3; ++c) l.colour[c] = float(a->color[c] * (shown ? 1. : exposure));
    l.kind = U(a->kind) | (a->covers ? 1u << 8 : 0u) | (shown ? 1u << 9 : 0u);
    l.gain = float(a->kind == Density::Kind::Haze ? a->amount : a->amount / through_middle(*a));
    l.a = a->shape[0], l.b = a->shape[1];
    std::memcpy(out, &l, sizeof l), out += sizeof l;
  }
  std::vector<Sight> eyes;
  for (const U k : steps) eyes.push_back(sight(at_step(cameras, k), p));
  std::vector<Box> boxes(n);
  for (U i = 0; i < n; ++i)
    for (std::size_t k = 0; k < steps.size(); ++k) {
      const Density& a = *order[i];
      const Sight& e = eyes[k];
      const Map m = placed(a, s.origin, steps[k]);
      abi::AirRow r{};
      const auto put = [](float (&to)[3], const V3& v) { std::ranges::transform(v, to, [](double x) { return float(x); }); };
      if (a.kind == Density::Kind::Haze) {
        boxes[i].whole();
        r.at = 1, r.inv = e.perspective ? 1.f : 0.f;
        const double long_ = std::sqrt(dot(m.z, m.z));
        if (const double h = a.shape[0]; h > 0 && long_ > 0) {
          const V3 up = 1 / (long_ * h) * m.z;
          put(r.p, {0, 0, dot(up, e.eye + e.ahead - m.at)}), put(r.d, {0, 0, dot(up, e.ahead)});
          put(r.px, {0, 0, dot(up, e.across)}), put(r.py, {0, 0, dot(up, e.up)});
        }
      } else if (Map in; inverse(m, in)) {
        ball_bounds(m, e, boxes[i]);
        const V3 eye = in.turn(e.eye) + in.at, ahead = in.turn(e.ahead), x = in.turn(e.across), y = in.turn(e.up);
        // The row is stated at the shape's own distance, where rounding matters least; behind the eye or at it, a little before it.
        const double far = -dot(eye, ahead) / dot(ahead, ahead), size = 1 / std::sqrt(dot(ahead, ahead)), at = std::max(far, size / 4);
        const double wide = e.perspective ? at : 1;
        r.at = float(at), r.inv = e.perspective ? float(1 / at) : 0;
        put(r.p, eye + double(r.at) * ahead), put(r.d, ahead), put(r.px, wide * x), put(r.py, wide * y);
      } else {
        r.p[0] = 2;  // beside the unit ball, whatever the line of sight
      }
      std::memcpy(out, &r, sizeof r), out += sizeof r;
    }
  std::vector<U> bits(std::size_t(words) * across * down);
  for (U i = 0; i < n; ++i) {
    const Box& b = boxes[i];
    // Half a pixel more on each side, for the float arithmetic of whoever asks.
    const auto range = [](double lo, double hi, U px, U count) {
      const double a = std::clamp((lo * .5 + .5) * px - .5, 0., double(px)), z = std::clamp((hi * .5 + .5) * px + .5, 0., double(px));
      return std::pair{U(a) / abi::kAirTile, a < z ? std::min(U(std::ceil(z)) / abi::kAirTile + 1, count) : 0};
    };
    if (!(b.lo[0] <= b.hi[0])) continue;
    const auto [x0, x1] = range(b.lo[0], b.hi[0], p.width, across);
    const auto [y0, y1] = range(-b.hi[1], -b.lo[1], p.height, down);
    for (U y = y0; y < y1; ++y)
      for (U x = x0; x < x1; ++x) bits[std::size_t(words) * (y * across + x) + i / 32] |= 1u << (i % 32);
  }
  std::memcpy(out, bits.data(), bits.size() * sizeof(U));
}

}  // namespace palladion::render::view3d
