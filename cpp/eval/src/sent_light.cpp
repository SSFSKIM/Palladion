#include "palladion/eval/sent_light.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <numbers>
#include <numeric>
#include <thread>
#include <tuple>

#include "palladion/eval/scene.h"
#include "palladion/ir/light.h"
#include "rays.h"
#include "scene_impl.h"

namespace palladion::eval {
namespace {

namespace S = schema;
using P = S::PropertyId;
using namespace rays;

constexpr std::uint32_t kGrid = 65;       // of a formula's corners along u and along v at most
constexpr std::uint32_t kTexels = 256;    // of an image along either side at most
constexpr std::uint32_t kLooks = 9;       // instants that a scene is looked at to begin with
constexpr unsigned kThreads = 16;
constexpr Mat4 kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
// Codes of 255, root mean square: what more places must bring, and what may lack at a moment by the numbers of others. The rays'
// own chance is in all that is compared, so it is squares that are taken from each other, and at points that no number was found by.
constexpr double kHeld = .01;             // how firmly numbers are held to those of fewer places
constexpr double kSteep = 1.5;           // how much more or less light than evenly comes from the way that has the most or the least
constexpr double kEnough = 4, kNoStep = 4, kNearer = 3;
double beside(double more, double less) { return more > less ? std::sqrt(more * more - less * less) : 0; }

double decoded(double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
float luminance(V3 v) { return .2126f * v.x + .7152f * v.y + .0722f * v.z; }
V3 mix(V3 a, V3 b, float t) { return a * (1 - t) + b * t; }
V3 v3(const std::array<double, 4>& v) { return {float(v[0]), float(v[1]), float(v[2])}; }

struct Random {
  std::uint64_t s;
  explicit Random(std::uint64_t seed) : s(seed * 0x9e3779b97f4a7c15ull + 77) { (*this)(), (*this)(); }
  float operator()() {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    const std::uint32_t x = std::uint32_t(((s >> 18) ^ s) >> 27), r = std::uint32_t(s >> 59);
    return float((x >> r | x << ((32 - r) & 31)) >> 8) * 0x1p-24f;
  }
};

/// An image, small, in linear light where it is a colour.
struct Picture {
  std::uint32_t width = 1, height = 1;
  std::vector<std::array<float, 4>> texels{{1, 1, 1, 1}};
};
struct Pressed {  // on a surface
  std::shared_ptr<const Picture> picture;
  std::array<double, 6> place{1, 0, 0, 1, 0, 0};
  S::Spread u = S::Spread::Pad, v = S::Spread::Pad;
  int set = 0;
  std::array<float, 4> at(float x, float y) const {
    const auto& m = place;
    const double det = m[0] * m[3] - m[1] * m[2], du = x - m[4], dv = y - m[5];
    const auto whole = [](double k, std::uint32_t n, S::Spread s) {
      k = std::floor(k * n);
      if (!std::isfinite(k)) return 0u;
      if (s == S::Spread::Pad) return std::uint32_t(std::clamp(k, 0., double(n - 1)));
      const double round = s == S::Spread::Repeat ? n : 2. * n, in = k - round * std::floor(k / round);
      return std::min(std::uint32_t(in < n ? in : round - 1 - in), n - 1);
    };
    const std::uint32_t i = whole((m[3] * du - m[2] * dv) / det, picture->width, u), j = whole(1 - (m[0] * dv - m[1] * du) / det, picture->height, v);
    return picture->texels[std::size_t(j) * picture->width + i];
  }
};

/// What a body is made of.
struct Look {
  V3 color, glow;
  float metal = 0, opacity = 1, share = 0, cut = 0;
  bool unlit = false, shades = true, palette = false, alpha = false;
  std::shared_ptr<const Pressed> pressed, glows, metals, holes;
  bool open() const { return opacity < 1 || alpha || holes; }
  /// Whether it is in no light's way: rays go on through it, and take along what it shines with.
  bool passed() const { return !shades || unlit; }
  bool shines() const { return !unlit && (glow.x > 0 || glow.y > 0 || glow.z > 0); }
};
struct Body {
  const Shape* shape = nullptr;
  std::uint32_t look = 0, node = 0;
  Move to_world, to_own;
};
struct Lamp {
  bool sun = true, shades = true, two_sided = false, lit = false;
  V3 at, x, y, way;  // a sun's `way` is where its light comes from, a panel's where it goes to
  float area = 0;
};
struct Eye {
  V3 from, ahead, across, down;
  bool lens = true, any = false;
  float exposure = 1;
};
struct Sky3 { std::array<V3, 3> part; };
struct Instant {
  std::int64_t frame = 0;
  std::vector<Look> looks;
  std::vector<Body> bodies;
  BoxTree tree;
  std::vector<Lamp> lamps;
  std::vector<V3> much;  // of each light, by which its numbers count
  Eye eye;
  std::size_t stamp = 0;                                  // of all that the numbers follow
  std::map<std::uint32_t, float> shown;  // how much of each surface shows
};

std::size_t stir(std::size_t h, std::size_t v) { return (h ^ v) * 0x100000001b3ull + (h >> 29); }
std::size_t stir(std::size_t h, V3 v) { return stir(stir(stir(h, std::bit_cast<std::uint32_t>(v.x)), std::bit_cast<std::uint32_t>(v.y)), std::bit_cast<std::uint32_t>(v.z)); }

class Gatherer {
 public:
  Gatherer(const ir::Container& package, const SceneEvaluator& evaluator, unsigned threads)
      : package_(package), evaluator_(evaluator), e_(impl_of(evaluator)), threads_(threads) {
    const auto& nodes = *package.package()->composition()->nodes();
    if (const auto* size = package.package()->composition()->frame_size(); size && size->y() > 0) aspect_ = size->x() / size->y();
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (nodes.Get(i)->kind_type() == S::NodeKind::Surface) surfaces_.push_back(i);
      else if (nodes.Get(i)->kind_type() == S::NodeKind::Light) lights_.push_back(i);
    for (const std::uint32_t i : lights_)
      if (const auto kind = e_.nodes[i].light; kind == S::LightKind::Directional || kind == S::LightKind::Rectangle) lamps_.push_back(i);
  }

  std::vector<SentLight::Light> lights() const {
    using Of = SentLight::Of;
    std::vector<SentLight::Light> out;
    for (const std::uint32_t i : lamps_) out.push_back({Of::Lamp, i});
    for (const Of of : {Of::Overhead, Of::Horizon, Of::Ground, Of::Glow, Of::Even}) out.push_back({of, 0});
    return out;
  }

  const std::array<double, 3>& origin() const { return origin_; }

  /// All of it but the tree of its bodies (grow).
  Instant at(std::int64_t frame) {
    const EvaluatedScene now = evaluator_.evaluate(evaluator_.grid().frame_start(frame));
    Instant out;
    out.frame = frame;
    if (e_.camera < 0) return out;
    const EvaluatedNode& cam = now.nodes[std::size_t(e_.camera)];
    if (!placed_) placed_ = true, origin_ = {std::round(cam.world[12]), std::round(cam.world[13]), std::round(cam.world[14])};
    eye(cam, out.eye);
    for (const std::uint32_t i : lamps_) lamp(now.nodes[i], e_.nodes[i], out);
    std::array<V3, 3> sky{};
    for (const std::uint32_t i : lights_) {
      const EvaluatedNode& n = now.nodes[i];
      const auto kind = e_.nodes[i].light;
      if (!n.visible || (kind != S::LightKind::Sky && kind != S::LightKind::Environment)) continue;
      const float strength = float(n[P::Illuminance][0]);
      const bool even = kind == S::LightKind::Environment;
      sky[0] = sky[0] + v3(n[P::LightColor]) * strength, sky[1] = sky[1] + v3(n[even ? P::LightColor : P::HorizonColor]) * strength;
      sky[2] = sky[2] + v3(n[even ? P::LightColor : P::GroundColor]) * strength;
    }
    out.much.insert(out.much.end(), sky.begin(), sky.end());
    out.much.push_back({1, 1, 1}), out.much.push_back({0, 0, 0});
    bodies(now, out);
    for (const Lamp& l : out.lamps) out.stamp = stir(stir(stir(stir(stir(out.stamp, l.at), l.x), l.y), l.way), std::size_t(l.lit));
    for (const Look& l : out.looks)
      out.stamp = stir(stir(stir(stir(stir(out.stamp, l.color), l.glow), V3{l.metal, l.opacity, l.share}), l.cut), std::size_t(l.unlit) | std::size_t(l.shades) << 1);
    for (const Body& b : out.bodies) {
      out.stamp = stir(stir(out.stamp, std::size_t(reinterpret_cast<std::uintptr_t>(b.shape))), b.look);
      for (const float v : b.to_world.m) out.stamp = stir(out.stamp, std::bit_cast<std::uint32_t>(v));
      float& much = out.shown[b.node];
      much = std::max(much, out.looks[b.look].opacity);
    }
    return out;
  }
  void grow(Instant& in) const {
    std::vector<Extent> boxes(in.bodies.size());
    each(in.bodies.size(), in.bodies.size() > 500 ? threads_ : 1, [&](std::size_t i) {
      const Body& b = in.bodies[i];
      if (!b.shape->box.any()) return;
      for (int k = 0; k < 8; ++k) boxes[i].grow(b.to_world.point({k & 1 ? b.shape->box.hi.x : b.shape->box.lo.x, k & 2 ? b.shape->box.hi.y : b.shape->box.lo.y, k & 4 ? b.shape->box.hi.z : b.shape->box.lo.z}));
      if (!finite(boxes[i].lo) || !finite(boxes[i].hi)) boxes[i] = {};
    });
    in.tree.build(boxes, threads_);
  }
  std::size_t triangles() const {
    std::size_t n = 0;
    for (const auto& s : shapes_) n += s->triangles.size();
    return n;
  }

 private:
  Move move(const Mat4& m) const {
    Move out;
    for (std::size_t r = 0; r < 3; ++r) {
      for (std::size_t c = 0; c < 3; ++c) out.m[4 * r + c] = float(m[4 * c + r]);
      out.m[4 * r + 3] = float(m[12 + r] - origin_[r]);
    }
    return out;
  }
  static std::optional<Move> back(const Move& a) {
    const auto& m = a.m;
    const V3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]};
    const V3 yz = cross(y, z), zx = cross(z, x), xy = cross(x, y);
    const float det = dot(x, yz);
    if (!(std::fabs(det) > 0) || !std::isfinite(1 / det)) return std::nullopt;
    Move out;
    const std::array<V3, 3> rows{yz * (1 / det), zx * (1 / det), xy * (1 / det)};
    const V3 at{m[3], m[7], m[11]};
    for (std::size_t r = 0; r < 3; ++r) out.m[4 * r] = rows[r].x, out.m[4 * r + 1] = rows[r].y, out.m[4 * r + 2] = rows[r].z, out.m[4 * r + 3] = -dot(rows[r], at);
    return out;
  }
  static V3 column(const Mat4& m, std::size_t c) { return {float(m[4 * c]), float(m[4 * c + 1]), float(m[4 * c + 2])}; }

  void eye(const EvaluatedNode& cam, Eye& out) const {
    const NodePrep& p = e_.nodes[std::size_t(e_.camera)];
    out.any = true, out.lens = p.projection == S::Projection::Perspective;
    const float tall = float(out.lens ? 2 * std::tan(cam[P::VerticalFov][0] / 2) : cam[P::OrthoHeight][0]), wide = tall * float(aspect_);
    const V3 x = unit(column(cam.world, 0)), y = unit(column(cam.world, 1)), z = unit(column(cam.world, 2));
    const double high = package_.package()->composition()->frame_size() ? package_.package()->composition()->frame_size()->y() : 1;
    out.from = {float(cam.world[12] - origin_[0]), float(cam.world[13] - origin_[1]), float(cam.world[14] - origin_[2])};
    out.across = x * wide, out.down = y * -tall;
    const V3 aside = x * float(cam[P::LensShift][0] / high * tall) + y * float(cam[P::LensShift][1] / high * tall);
    out.ahead = z * -1.f + (out.lens ? aside : V3{});
    if (!out.lens) out.from = out.from + aside;
    out.exposure = float(1 / (1.2 * std::exp2(cam[P::ExposureEv100][0])));
  }

  void lamp(const EvaluatedNode& n, const NodePrep& p, Instant& out) const {
    Lamp l;
    l.sun = p.light == S::LightKind::Directional, l.shades = p.casts_shadows, l.two_sided = p.two_sided;
    const double much = n[l.sun ? P::Illuminance : P::Power][0];
    const V3 light = v3(n[P::LightColor]) * float(much), z = unit(column(n.world, 2));
    l.lit = n.visible && std::max({light.x, light.y, light.z}) > 0;
    if (l.sun) l.way = z;
    else {
      l.at = {float(n.world[12] - origin_[0]), float(n.world[13] - origin_[1]), float(n.world[14] - origin_[2])};
      l.x = column(n.world, 0) * (p.width / 2), l.y = column(n.world, 1) * (p.height / 2), l.way = z * -1.f;
      const V3 a = cross(l.x, l.y);
      l.area = 4 * std::sqrt(dot(a, a));
      l.lit = l.lit && l.area > 0;
    }
    out.lamps.push_back(l), out.much.push_back(l.lit ? light : V3{});
  }

  std::shared_ptr<const Pressed> press(const NodePrep::MapPrep& map) {
    const PaintPrep& paint = *map.paint;
    if (!paint.image || !(std::fabs(paint.place[0] * paint.place[3] - paint.place[1] * paint.place[2]) > 0)) return nullptr;
    const bool light = map.kind == S::SurfaceMapKind::Color || map.kind == S::SurfaceMapKind::Emission;
    auto& held = pictures_[{paint.data, light}];
    if (!held) {
      const auto bytes = evaluator_.resource(paint.data);
      const auto* image = bytes ? flatbuffers::GetRoot<S::ImageData>(bytes->data()) : nullptr;
      if (!image || !image->pixels() || !image->width() || !image->height()) return nullptr;
      auto out = std::make_shared<Picture>();
      const std::uint32_t w = image->width(), h = image->height();
      out->width = std::min(w, kTexels), out->height = std::min(h, kTexels);
      out->texels.assign(std::size_t(out->width) * out->height, {});
      static const auto codes = [] {
        std::array<std::array<float, 256>, 2> t;
        for (std::size_t k = 0; k < 256; ++k) t[0][k] = float(k) / 255, t[1][k] = float(decoded(double(k) / 255));
        return t;
      }();
      const std::uint8_t* from = image->pixels()->data();
      each(out->height, threads_, [&](std::size_t j) {
        for (std::uint32_t i = 0; i < out->width; ++i) {
          std::array<float, 4> sum{};
          const std::uint32_t x0 = std::uint32_t(std::uint64_t(i) * w / out->width), x1 = std::uint32_t(std::uint64_t(i + 1) * w / out->width);
          const std::uint32_t y0 = std::uint32_t(j * h / out->height), y1 = std::uint32_t((j + 1) * h / out->height);
          const std::uint32_t dx = std::max(1u, (x1 - x0) / 4), dy = std::max(1u, (y1 - y0) / 4);
          float many = 0;
          for (std::uint32_t y = y0; y < y1; y += dy)
            for (std::uint32_t x = x0; x < x1; x += dx, ++many) {
              const std::uint8_t* t = from + (std::size_t(y) * w + x) * 4;
              for (std::size_t k = 0; k < 3; ++k) sum[k] += codes[light][t[k]];
              sum[3] += codes[0][t[3]];
            }
          for (float& v : sum) v /= many;
          out->texels[j * out->width + i] = sum;
        }
      });
      held = std::move(out);
    }
    return std::make_shared<const Pressed>(Pressed{held, paint.place, paint.wrap_u, paint.wrap_v, map.uv_set});
  }

  V3 palette(const NodePrep::ColorByPrep& by, double value) const {
    const auto& s = by.stops;
    if (s.empty()) return {1, 1, 1};
    const double at = by.high > by.low ? std::clamp((value - by.low) / double(by.high - by.low), 0., 1.) : value > by.high ? 1 : 0;
    std::size_t k = 0;
    while (k < s.size() && double(s[k].first) <= at) ++k;
    const auto light = [](const std::array<float, 3>& c) { return V3{float(decoded(c[0])), float(decoded(c[1])), float(decoded(c[2]))}; };
    if (k == 0 || k == s.size()) return light(s[k ? k - 1 : 0].second);
    // Between two stops in linear light, whichever space it is drawn in: near enough for what is sent on.
    return mix(light(s[k - 1].second), light(s[k].second), float((at - double(s[k - 1].first)) / double(s[k].first - s[k - 1].first)));
  }

  const Shape* mesh(std::uint32_t i, const NodePrep& p) {
    const auto key = std::pair{p.geometry.resource, p.color_by ? i : ~0u};
    if (const auto it = meshes_.find(key); it != meshes_.end()) return it->second;
    auto shape = std::make_unique<Shape>();
    const S::MeshData& m = *p.mesh;
    if (const auto* v = m.positions())
      for (std::uint32_t k = 0; k + 2 < v->size(); k += 3) shape->points.push_back({float((*v)[k]), float((*v)[k + 1]), float((*v)[k + 2])});
    if (const auto* t = m.indices())
      for (std::uint32_t k = 0; k + 2 < t->size(); k += 3)
        if (std::max({(*t)[k], (*t)[k + 1], (*t)[k + 2]}) < shape->points.size()) shape->triangles.push_back({(*t)[k], (*t)[k + 1], (*t)[k + 2]});
    const std::size_t n = shape->points.size();
    if (const auto* c = m.colors(); c && n && c->size() >= 3 * n) {
      const std::uint32_t wide = c->size() >= 4 * n ? 4 : 3;
      for (std::uint32_t k = 0; k < n; ++k) shape->colors.push_back({(*c)[k * wide], (*c)[k * wide + 1], (*c)[k * wide + 2]});
    }
    if (p.color_by) {
      shape->colors.clear();
      const std::size_t of = std::size_t(p.color_by->value);
      for (std::uint32_t k = 0; k < n; ++k)
        shape->colors.push_back(palette(*p.color_by, of < 3 ? double(shape->points[k][int(of)]) : m.values() && k < m.values()->size() ? (*m.values())[k] : 0));
    }
    if (!p.maps.empty()) {
      const std::array sets{m.uvs(), m.uvs2()};
      for (std::size_t s = 0; s < 2; ++s)
        if (sets[s] && sets[s]->size() == 2 * n)
          for (std::uint32_t k = 0; k < n; ++k) shape->uvs[s].push_back({float((*sets[s])[2 * k]), float((*sets[s])[2 * k + 1])});
    }
    fresh_.push_back(shape.get());
    shapes_.push_back(std::move(shape));
    return meshes_[key] = shapes_.back().get();
  }

  const Shape* formula(std::uint32_t i, const NodePrep& p, const EvaluatedScene& now) {
    std::vector<double> inputs = evaluator_.surface_inputs(i, now);
    if (p.color_by && p.color_by->formula) inputs.push_back(FrameGrid::seconds(now.time));
    auto& [before, shape] = formulas_[i];
    if (shape && before == inputs) return shape;
    before = std::move(inputs);
    const KernelInfo& k = p.kernel;
    auto made = std::make_unique<Shape>();
    const std::uint32_t nu = std::clamp(k.u_samples, 2u, kGrid), nv = std::clamp(k.v_samples, 2u, kGrid);
    made->points.resize(std::size_t(nu) * nv);
    if (p.color_by) made->colors.resize(made->points.size());
    if (!p.maps.empty()) made->uvs[0].resize(made->points.size());
    each(nv, threads_, [&](std::size_t y) {
      for (std::uint32_t x = 0; x < nu; ++x) {
        const double s = double(x) / (nu - 1), t = double(y) / (nv - 1);
        const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * s, k.domain[2] + (k.domain[3] - k.domain[2]) * t};
        double at[3];
        const Point point{FrameGrid::seconds(now.time), uv, now.reads};
        p.surface->evaluate(point, std::span<double>(at, 3));
        const std::size_t j = y * nu + x;
        made->points[j] = {float(at[0]), float(at[1]), float(at[2])};
        if (p.color_by) {
          const std::size_t of = std::size_t(p.color_by->value);
          double number = of < 3 ? at[of] : 0;
          if (p.color_by->formula) p.color_by->formula->evaluate(point, std::span<double>(&number, 1));
          made->colors[j] = palette(*p.color_by, number);
        }
        if (!p.maps.empty()) made->uvs[0][j] = {float(s), float(t)};
      }
    });
    for (std::uint32_t y = 0; y + 1 < nv; ++y)
      for (std::uint32_t x = 0; x + 1 < nu; ++x) {
        const std::uint32_t a = y * nu + x;
        made->triangles.push_back({a, a + 1, a + nu + 1}), made->triangles.push_back({a, a + nu + 1, a + nu});
      }
    fresh_.push_back(made.get());
    shapes_.push_back(std::move(made));
    return shape = shapes_.back().get();
  }

  Look look(std::uint32_t i, const NodePrep& p, const EvaluatedNode& n) {
    Look out;
    out.color = v3(n[P::BaseColor]), out.glow = v3(n[P::Emission]);
    out.metal = std::clamp(float(n[P::Metalness][0]), 0.f, 1.f), out.opacity = float(std::clamp(n.opacity, 0., 1.));
    out.unlit = n.domain == S::RadiometricDomain::DisplayReferred, out.shades = p.casts_shadows;
    if (p.color_by) out.palette = true, out.share = std::clamp(float(n[P::ColorByShare][0]), 0.f, 1.f);
    if (p.shader >= 0) {  // what a shader draws isn't known here: as bright as its stand-in, and no colour
      const float grey = luminance(out.color);
      out.color = {grey, grey, grey}, out.glow = {}, out.metal = 0;
    }
    auto& pressed = pressed_[i];
    if (pressed.size() != p.maps.size()) {
      pressed.clear();
      for (const auto& map : p.maps) pressed.push_back(press(map));
    }
    for (std::size_t k = 0; k < p.maps.size(); ++k) switch (p.maps[k].kind) {
        case S::SurfaceMapKind::Color: out.pressed = pressed[k], out.alpha = p.maps[k].alpha; break;
        case S::SurfaceMapKind::Emission: out.glows = pressed[k]; break;
        case S::SurfaceMapKind::MetalRoughness: out.metals = pressed[k]; break;
        case S::SurfaceMapKind::Cut: out.holes = pressed[k], out.cut = p.cut; break;
        default: break;
      }
    return out;
  }

  void bodies(const EvaluatedScene& now, Instant& out) {
    std::map<std::uint32_t, std::vector<std::pair<std::uint32_t, std::uint32_t>>> copied;  // the Copies, and what it copies: a surface, its look
    const auto wear = [&](const Shape* shape, std::uint32_t look, std::uint32_t node, const Mat4& world) {
      Body b{shape, look, node, move(world), {}};
      if (const auto own = back(b.to_world)) b.to_own = *own, out.bodies.push_back(b);
    };
    std::map<std::uint32_t, const Shape*> worn;
    for (const std::uint32_t i : surfaces_) {
      const NodePrep& p = e_.nodes[i];
      const EvaluatedNode& n = now.nodes[i];
      if (!n.visible || !opacity_shows(n.opacity)) continue;
      const Shape* shape = p.surface ? formula(i, p, now) : p.mesh ? mesh(i, p) : nullptr;
      if (!shape) continue;
      out.looks.push_back(look(i, p, n));
      const std::uint32_t l = std::uint32_t(out.looks.size() - 1);
      if (p.copied >= 0) copied[std::uint32_t(p.copied)].push_back({i, l}), worn[i] = shape;
      else wear(shape, l, i, n.world);
    }
    for (const auto& [node, of] : copied) copies(node, of, worn, now, out, wear);
    // Their trees, the large ones each by every thread and the small ones beside each other.
    std::vector<Shape*> small;
    for (Shape* s : fresh_)
      if (s->triangles.size() > 20000) s->ready(threads_);
      else small.push_back(s);
    each(small.size(), threads_, [&](std::size_t k) { small[k]->ready(1); });
    fresh_.clear();
  }

  template <class Wear>
  void copies(std::uint32_t node, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& of, const std::map<std::uint32_t, const Shape*>& worn,
              const EvaluatedScene& now, Instant& out, Wear&& wear) {
    const auto* c = package_.package()->composition()->nodes()->Get(node)->kind_as_Copies();
    const RowTables::Instant at{now.time, now.reads};
    const RowTable* table = e_.rows ? e_.rows->table(c->table()) : nullptr;
    if (!table) return;
    struct Part {
      std::uint32_t surface, look, child, color;
      Mat4 below;
    };
    std::vector<Part> parts;
    for (const auto& [i, l] : of) {
      Mat4 below = kIdentity;
      for (std::uint32_t j = i; j != node; j = std::uint32_t(e_.nodes[j].parent)) below = multiply(now.nodes[j].local, below);
      parts.push_back({i, l, e_.nodes[i].child, e_.rows->own(i, P::BaseColor), below});
    }
    for (std::uint32_t row = 0; row < table->rows(); ++row) {
      const auto value = [&](std::uint32_t column, std::span<double> to) { return column == kNone || e_.rows->value(c->table(), column, row, at, to); };
      double shown = 1, which = 0;
      std::array<double, 3> place{}, size{1, 1, 1};
      std::array<double, 4> turn{0, 0, 0, 1};
      if (!table->there(row, e_.rows->moment(c->table(), at)) || !value(c->shown(), {&shown, 1}) || shown == 0 || !value(c->which(), {&which, 1})) continue;
      const std::uint32_t wide = c->size() == kNone ? 3 : e_.rows->width(c->table(), c->size());
      if (!value(c->place(), place) || !value(c->turn(), turn) || !value(c->size(), std::span(size).first(wide))) continue;
      if (wide == 1) size[1] = size[2] = size[0];
      const auto [x, y, z, w] = turn;
      const std::array<double, 9> r{1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 2 * (x * y - z * w), 1 - 2 * (x * x + z * z),
                                    2 * (y * z + x * w),     2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
      Mat4 m = kIdentity;
      for (std::size_t a = 0; a < 3; ++a) {
        for (std::size_t b = 0; b < 3; ++b) m[4 * a + b] = r[3 * a + b] * size[a];
        m[12 + a] = place[a];
      }
      const Mat4 there = multiply(now.nodes[node].world, m);
      for (const Part& p : parts) {
        if (double(p.child) != std::nearbyint(which)) continue;
        std::uint32_t look = p.look;
        if (std::array<double, 3> color{}; p.color != kNone && e_.rows->value(c->table(), p.color, row, at, color)) {
          out.looks.push_back(out.looks[look]);
          out.looks.back().color = {float(color[0]), float(color[1]), float(color[2])}, look = std::uint32_t(out.looks.size() - 1);
        }
        wear(worn.at(p.surface), look, p.surface, multiply(there, p.below));
      }
    }
  }

  const ir::Container& package_;
  const SceneEvaluator& evaluator_;
  const SceneEvaluator::Impl& e_;
  unsigned threads_;
  double aspect_ = 16. / 9;
  bool placed_ = false;
  std::array<double, 3> origin_{};
  std::vector<std::uint32_t> surfaces_, lights_, lamps_;
  std::vector<std::unique_ptr<Shape>> shapes_;  // all of them stay: an instant's bodies name them
  std::vector<Shape*> fresh_;
  std::map<std::pair<ir::Hash, std::uint32_t>, const Shape*> meshes_;
  std::map<std::uint32_t, std::pair<std::vector<double>, const Shape*>> formulas_;
  std::map<std::pair<ir::Hash, bool>, std::shared_ptr<const Picture>> pictures_;
  std::map<std::uint32_t, std::vector<std::shared_ptr<const Pressed>>> pressed_;
};

// -- the rays ---------------------------------------------------------------------------------------------------------------

struct Matter {
  V3 matte, mirror, glow;
};

class Tracer {
 public:
  explicit Tracer(const Instant& in) : in_(in) {}

  enum class Of { Seen, Back, Way };
  /// The first thing met past `from`: of all that is `Seen`; of what sends light `Back`; or whether there is one in its `Way`
  /// before `far`. What is partly open is met by chance.
  Hit meet(V3 from, V3 way, float far, Of of, Random& r) const {
    Hit best;
    best.t = far;
    walk(in_.tree, from, way, far, [&](std::uint32_t first, std::uint32_t count, float until) {
      for (std::uint32_t i = first; i < first + count; ++i) {
        const std::uint32_t id = in_.tree.order[i];
        const Body& b = in_.bodies[id];
        const Look& look = in_.looks[b.look];
        if (of != Of::Seen && look.passed() && (of == Of::Way || !look.shines())) continue;
        const V3 o = b.to_own.point(from), d = b.to_own.way(way);
        walk(b.shape->tree, o, d, until, [&](std::uint32_t at, std::uint32_t many, float left) {
          for (std::uint32_t k = at; k < at + many; ++k) {
            const Shape::Side& s = b.shape->sides[k];
            const V3 p = cross(d, s.ac);
            const float f = 1 / dot(s.ab, p);
            const V3 to = o - s.a;
            const float u = f * dot(to, p);
            if (!(u >= 0 && u <= 1)) continue;
            const V3 q = cross(to, s.ab);
            const float v = f * dot(d, q), t = f * dot(s.ac, q);
            if (!(v >= 0 && u + v <= 1 && t > 0 && t < left)) continue;
            const Hit hit{t, id, s.triangle, u, v};
            if (look.open() && r() >= opacity(hit)) continue;
            best = hit, left = until = t;
            if (of == Of::Way) return until = -1;
          }
          return left;
        });
        if (until < 0) return until;
      }
      return until;
    });
    return best;
  }

  /// Facing where `way` comes from.
  V3 normal(const Hit& h, V3 way) const {
    const Body& b = in_.bodies[h.body];
    const auto& [i, j, k] = b.shape->triangles[h.triangle];
    const V3 a = b.shape->points[i], n = unit(cross(b.to_world.way(b.shape->points[j] - a), b.to_world.way(b.shape->points[k] - a)));
    return dot(n, way) > 0 ? n * -1.f : n;
  }
  bool unlit(const Hit& h) const { return look(h).unlit; }
  bool passed(const Hit& h) const { return look(h).passed(); }
  Matter matter(const Hit& h) const {
    const Look& l = look(h);
    const Body& b = in_.bodies[h.body];
    V3 color = l.color, glow = l.glow;
    float metal = l.metal;
    if (!b.shape->colors.empty()) {
      const auto& [i, j, k] = b.shape->triangles[h.triangle];
      const V3 c = b.shape->colors[i] * (1 - h.b - h.c) + b.shape->colors[j] * h.b + b.shape->colors[k] * h.c;
      color = l.palette ? mix(color, c, l.share) : color * c;
    }
    const auto times = [&](const std::shared_ptr<const Pressed>& p, V3 v) {
      const auto t = texel(*p, h);
      return v * V3{t[0], t[1], t[2]};
    };
    if (l.pressed) color = times(l.pressed, color);
    if (l.glows) glow = times(l.glows, glow);
    if (l.metals) metal *= texel(*l.metals, h)[2];
    color = {std::clamp(color.x, 0.f, 1.f), std::clamp(color.y, 0.f, 1.f), std::clamp(color.z, 0.f, 1.f)};
    return {color * (1 - metal), color * metal + V3{1, 1, 1} * (.04f * (1 - metal)), glow};
  }

 private:
  const Look& look(const Hit& h) const { return in_.looks[in_.bodies[h.body].look]; }
  std::array<float, 4> texel(const Pressed& p, const Hit& h) const {
    const Shape& s = *in_.bodies[h.body].shape;
    const auto& uv = s.uvs[std::size_t(p.set & 1)];
    if (uv.empty()) return {1, 1, 1, 1};
    const auto& [i, j, k] = s.triangles[h.triangle];
    const float a = 1 - h.b - h.c;
    return p.at(uv[i][0] * a + uv[j][0] * h.b + uv[k][0] * h.c, uv[i][1] * a + uv[j][1] * h.b + uv[k][1] * h.c);
  }
  float opacity(const Hit& h) const {
    const Look& l = look(h);
    float out = l.opacity;
    if (l.alpha && l.pressed) out *= texel(*l.pressed, h)[3];
    if (l.holes && texel(*l.holes, h)[0] < l.cut) out = 0;
    return out;
  }
  const Instant& in_;
};

/// Points that the camera sees, and what comes to them.
struct Seen {
  std::vector<V3> x, n, matte, mirror;
  std::vector<float> open, exposure;
  std::vector<V3> sent;     // by point, then light
  std::vector<float> free;  // by point, then ray: how far it went before it met something
  std::size_t size() const { return x.size(); }
  void add(const Seen& s) {
    const auto put = [](auto& to, const auto& from) { to.insert(to.end(), from.begin(), from.end()); };
    put(x, s.x), put(n, s.n), put(matte, s.matte), put(mirror, s.mirror), put(open, s.open), put(exposure, s.exposure), put(sent, s.sent), put(free, s.free);
  }
  /// How open each is where what stands nearer than `near` darkens (shaders/sky/around.slang leaves).
  void open_by(float near) {
    const std::size_t rays = size() ? free.size() / size() : 0;
    for (std::size_t i = 0; i < size(); ++i) {
      float sum = 0;
      for (std::size_t k = i * rays; k < (i + 1) * rays; ++k) sum += free[k] < near ? free[k] / (2 * near) : 1;
      open[i] = sum / float(rays);
    }
  }
  /// No more than `most` of them, evenly.
  void thin(std::size_t most) {
    const std::size_t step = (size() + most - 1) / most, lights = size() ? sent.size() / size() : 0, rays = size() ? free.size() / size() : 0;
    if (step < 2) return;
    Seen out;
    for (std::size_t i = 0; i < size(); i += step) {
      out.x.push_back(x[i]), out.n.push_back(n[i]), out.matte.push_back(matte[i]), out.mirror.push_back(mirror[i]), out.open.push_back(open[i]), out.exposure.push_back(exposure[i]);
      out.free.insert(out.free.end(), free.begin() + std::ptrdiff_t(i * rays), free.begin() + std::ptrdiff_t((i + 1) * rays));
      out.sent.insert(out.sent.end(), sent.begin() + std::ptrdiff_t(i * lights), sent.begin() + std::ptrdiff_t((i + 1) * lights));
    }
    *this = std::move(out);
  }
};

/// `points` of them, evenly over the picture of `eye`; those from `first` on of a sequence that never repeats itself.
Seen look_about(const Instant& in, const Eye& eye, std::uint32_t first, std::uint32_t points, std::uint32_t rays, unsigned threads) {
  const Tracer tracer(in);
  const std::size_t L = in.lamps.size(), lights = in.much.size();
  struct One {
    bool any = false;
    V3 x, n;
    Matter is;
  };
  std::vector<One> got(points);
  std::vector<float> free(std::size_t(points) * rays);
  std::vector<V3> sent(std::size_t(points) * lights);
  constexpr std::uint32_t kBatch = 32;
  each((points + kBatch - 1) / kBatch, threads, [&](std::size_t batch) {
    for (std::uint32_t i = std::uint32_t(batch) * kBatch; i < std::min(points, (std::uint32_t(batch) + 1) * kBatch); ++i) {
      Random r(first + i);
      const double fx = (first + i) * .7548776662466927, fy = (first + i) * .5698402909980532;
      const V3 aside = eye.across * (float(fx - std::floor(fx)) - .5f) + eye.down * (float(fy - std::floor(fy)) - .5f);
      const V3 way = unit(eye.lens ? eye.ahead + aside : eye.ahead), from = eye.lens ? eye.from : eye.from + aside;
      const Hit seen = tracer.meet(from, way, Extent::kFar, Tracer::Of::Seen, r);
      if (!seen.any() || tracer.unlit(seen)) continue;
      One& p = got[i];
      p = {true, from + way * seen.t, tracer.normal(seen, way), tracer.matter(seen)};
      V3* e = &sent[std::size_t(i) * lights];
      const auto off = [](V3 at) { return 2e-5f + 5e-6f * std::max({std::fabs(at.x), std::fabs(at.y), std::fabs(at.z)}); };
      const auto turned = [&](V3 n) {
        const float z = 2 * r() - 1, a = 2 * std::numbers::pi_v<float> * r(), s = std::sqrt(std::max(0.f, 1 - z * z));
        return unit(n + V3{s * std::cos(a), s * std::sin(a), z} * .9999f);
      };
      for (std::uint32_t k = 0; k < rays; ++k) {
        V3 n = p.n, o = p.x + n * off(p.x), left{1, 1, 1};
        for (int bounce = 0; bounce < 16; ++bounce) {
          const V3 v = turned(n);
          float went = 0;
          Hit h = tracer.meet(o, v, Extent::kFar, Tracer::Of::Back, r);
          for (int through = 0; h.any() && tracer.passed(h) && through < 64; ++through) {
            e[L + 3] = e[L + 3] + left * tracer.matter(h).glow;
            const float on = h.t + off(o + v * h.t);
            o = o + v * on, went += on;
            h = tracer.meet(o, v, Extent::kFar, Tracer::Of::Back, r);
          }
          if (bounce == 0) free[std::size_t(i) * rays + k] = h.any() ? went + h.t : Extent::kFar;
          if (!h.any()) {
            e[L + 4] = e[L + 4] + left;
            if (bounce && v.z < 0) e[L + 2] = e[L + 2] + left;
            else if (bounce) e[L] = e[L] + left * v.z, e[L + 1] = e[L + 1] + left * (1 - v.z);
            break;
          }
          const Matter m = tracer.matter(h);
          e[L + 3] = e[L + 3] + left * m.glow;
          n = tracer.normal(h, v), o = o + v * h.t, o = o + n * off(o);
          left = left * (m.matte * .96f + m.mirror);
          for (std::size_t l = 0; l < L; ++l) {
            const Lamp& lamp = in.lamps[l];
            if (!lamp.lit) continue;
            V3 to = lamp.way;
            float far = Extent::kFar, much = 0;
            if (lamp.sun) much = std::max(0.f, dot(n, to)) * std::numbers::inv_pi_v<float>;
            else {  // of one lumen: the light it gives is 1 / (pi area), over its sides
              const V3 q = lamp.at + lamp.x * (2 * r() - 1) + lamp.y * (2 * r() - 1) - o;
              far = std::sqrt(dot(q, q)), to = q * (1 / far);
              float goes = -dot(lamp.way, to);
              if (lamp.two_sided) goes = std::fabs(goes) / 2;
              much = std::max(0.f, dot(n, to)) * std::max(0.f, goes) / (far * far) * std::numbers::inv_pi_v<float> * std::numbers::inv_pi_v<float>;
            }
            if (much > 0 && !(lamp.shades && tracer.meet(o, to, far * .9999f, Tracer::Of::Way, r).any())) e[l] = e[l] + left * much;
          }
          if (bounce > 1) {
            const float stay = std::min(.95f, std::max({left.x, left.y, left.z}));
            if (r() >= stay) break;
            left = left * (1 / stay);
          }
        }
      }
      for (std::size_t l = 0; l < lights; ++l) e[l] = e[l] * (1.f / float(rays));
    }
  });
  Seen out;
  for (std::uint32_t i = 0; i < points; ++i) {
    if (!got[i].any) continue;
    out.x.push_back(got[i].x), out.n.push_back(got[i].n), out.matte.push_back(got[i].is.matte), out.mirror.push_back(got[i].is.mirror), out.open.push_back(1), out.exposure.push_back(eye.exposure);
    out.free.insert(out.free.end(), free.begin() + std::ptrdiff_t(i * rays), free.begin() + std::ptrdiff_t((i + 1) * rays));
    out.sent.insert(out.sent.end(), sent.begin() + std::ptrdiff_t(i * lights), sent.begin() + std::ptrdiff_t((i + 1) * lights));
  }
  return out;
}

// -- the places -------------------------------------------------------------------------------------------------------------

/// What of the light a hollow keeps, by how open it is and by the surface's own colour (shaders/view3d/lamps_of.slang openByBounces).
float lifted(float open, float color) { return open / (1 - .9f * std::clamp(color, 0.f, 1.f) * (1 - open)); }

struct Places {
  std::vector<V3> at;
  float reach = 1;

  /// How much of the light at `x` is each place's (shaders/view3d/lamps_of.slang sentBack); together 1.
  void weigh(V3 x, std::span<float> out) const {
    float all = 0;
    for (std::size_t k = 0; k < at.size(); ++k) {
      const V3 d = at[k] - x;
      const float near = 1 / (dot(d, d) / (reach * reach) + .02f);
      all += out[k] = near * near;
    }
    for (float& w : out) w /= all;
  }

  /// `n` places among the points: far from each other to begin with, then each in the middle of the points it is the nearest of.
  static Places among(const std::vector<V3>& points, std::size_t n, unsigned threads) {
    Places out;
    const std::size_t step = std::max<std::size_t>(1, points.size() / 4096);
    std::vector<V3> p;
    for (std::size_t i = 0; i < points.size(); i += step) p.push_back(points[i]);
    n = std::min(n, p.size());
    Random r(2);
    std::vector<float> far(p.size(), Extent::kFar);
    out.at.push_back(p[std::size_t(r() * float(p.size() - 1))]);
    while (out.at.size() < n) {
      double all = 0;
      for (std::size_t i = 0; i < p.size(); ++i) {
        const V3 d = p[i] - out.at.back();
        far[i] = std::min(far[i], dot(d, d)), all += double(far[i]);
      }
      if (!(all > 0)) break;
      double until = double(r()) * all;
      std::size_t i = 0;
      while (i + 1 < p.size() && (until -= double(far[i])) > 0) ++i;
      out.at.push_back(p[i]);
    }
    std::vector<std::uint32_t> of(p.size());
    const auto nearest = [&](std::size_t from, std::size_t to) {
      for (std::size_t i = from; i < to; ++i) {
        float best = Extent::kFar;
        for (std::uint32_t k = 0; k < out.at.size(); ++k)
          if (const V3 d = p[i] - out.at[k]; dot(d, d) < best) best = dot(d, d), of[i] = k;
      }
    };
    for (int round = 0; round < 12; ++round) {
      each((p.size() + 255) / 256, threads, [&](std::size_t b) { nearest(b * 256, std::min(p.size(), (b + 1) * 256)); });
      std::vector<V3> sum(out.at.size());
      std::vector<float> many(out.at.size(), 0);
      for (std::size_t i = 0; i < p.size(); ++i) sum[of[i]] = sum[of[i]] + p[i], ++many[of[i]];
      for (std::size_t k = 0; k < out.at.size(); ++k)
        if (many[k] > 0) out.at[k] = sum[k] * (1 / many[k]);
    }
    double square = 0;
    for (std::size_t i = 0; i < p.size(); ++i) square += double(dot(p[i] - out.at[of[i]], p[i] - out.at[of[i]]));
    out.reach = std::max(float(std::sqrt(square / double(p.size()))), 1e-4f);
    return out;
  }
};

void back(const std::vector<double>& a, std::vector<double>& b, std::size_t n, std::size_t columns);
/// Solves a x = b for each of the columns of b (n rows of `columns`), of a positive definite a, of which the lower half is read.
void solve(std::vector<double>& a, std::vector<double>& b, std::size_t n, std::size_t columns) {
  for (std::size_t j = 0; j < n; ++j) {
    double* row = &a[j * n];
    for (std::size_t k = 0; k <= j; ++k) {
      const double* above = &a[k * n];
      double sum = row[k];
      for (std::size_t i = 0; i < k; ++i) sum -= row[i] * above[i];
      row[k] = k == j ? std::sqrt(std::max(sum, 1e-300)) : sum / above[k];
    }
  }
  back(a, b, n, columns);
}
void back(const std::vector<double>& a, std::vector<double>& b, std::size_t n, std::size_t columns) {  // with what solve has left in `a`
  for (std::size_t j = 0; j < n; ++j) {
    for (std::size_t k = 0; k < j; ++k)
      for (std::size_t c = 0; c < columns; ++c) b[j * columns + c] -= a[j * n + k] * b[k * columns + c];
    for (std::size_t c = 0; c < columns; ++c) b[j * columns + c] /= a[j * n + j];
  }
  for (std::size_t j = n; j-- > 0;) {
    for (std::size_t k = j + 1; k < n; ++k)
      for (std::size_t c = 0; c < columns; ++c) b[j * columns + c] -= a[k * n + j] * b[k * columns + c];
    for (std::size_t c = 0; c < columns; ++c) b[j * columns + c] /= a[j * n + j];
  }
}

using Numbers = std::vector<SentLight::Place>;  // by light, then place

/// About the code of 255 that light of so much shows as, and by how much that rises with the light: so much more in the dark.
float shown(float light) { return light > 0 ? 255 * std::pow(1 - std::exp(-1.2f * light), 1 / 2.2f) : 0; }
float rises(float light) {
  const float x = std::max(light, .002f), gone = std::exp(-1.2f * x);
  return 255 / 2.2f * 1.2f * gone * std::pow(1 - gone, 1 / 2.2f - 1);
}

/// The numbers of `places` at another place: what a fit of more places is held towards.
Numbers carried(const Places& places, const Numbers& numbers, const Places& to, std::size_t lights) {
  const std::size_t K = places.at.size();
  Numbers out(lights * to.at.size());
  std::vector<float> w(K);
  for (std::size_t j = 0; j < to.at.size(); ++j) {
    places.weigh(to.at[j], w);
    for (std::size_t l = 0; l < lights; ++l)
      for (std::size_t k = 0; k < K; ++k)
        for (std::size_t c = 0; c < 3; ++c)
          for (std::size_t x = 0; x < 4; ++x) out[l * to.at.size() + j][c][x] += w[k] * numbers[l * K + k][c][x];
  }
  return out;
}

/// The numbers whose blend comes nearest to what seen points got, each point counting by what a difference there would show of
/// the light of `much` that `known` says; without that all alike. Where few points tell they are held towards `known`, else towards
/// four numbers for the whole scene.
class Fit {
 public:
  Fit(const Places& places, const Seen& seen, std::size_t lights, unsigned threads, const std::vector<V3>& much, const Numbers* known = nullptr)
      : K_(places.at.size()), q_(4 * K_), lights_(lights), threads_(threads), towards_(known ? *known : whole(seen, K_, lights)) {
    // The squares, a colour and a part of the points at a time: what is added up does not depend on how many threads do it. Of two
    // parts that are neighbours one has the even points and one the odd.
    each(3 * kParts, threads_, [&](std::size_t job) {
      const std::size_t c = job / kParts, part = job % kParts;
      std::vector<float>&a = squares_[job], &b = sums_[job];
      a.assign(q_ * q_, 0), b.assign(q_ * lights_, 0);
      std::vector<float> rest(lights_), row(q_), w(K_);
      const float eye = c == 0 ? .2126f : c == 1 ? .7152f : .0722f;
      for (std::size_t i = part; i < seen.size(); i += kParts) {
        const float g = lifted(seen.open[i], seen.matte[i][int(c)]);
        const V3 n = seen.n[i];
        places.weigh(seen.x[i], w);
        for (std::size_t k = 0; k < K_; ++k) {
          const float v = g * w[k];
          row[4 * k] = v, row[4 * k + 1] = v * n.x, row[4 * k + 2] = v * n.y, row[4 * k + 3] = v * n.z;
        }
        float is = 0;
        for (std::size_t l = 0; l < lights_; ++l) {
          float said = 0;
          for (std::size_t k = 0; k < K_; ++k) {
            const auto& four = towards_[l * K_ + k][c];
            said += row[4 * k] * four[0] + row[4 * k + 1] * four[1] + row[4 * k + 2] * four[2] + row[4 * k + 3] * four[3];
          }
          rest[l] = seen.sent[i * lights_ + l][int(c)] - said;
          is += said * much[l][int(c)];
        }
        if (known) {
          const float shade = (seen.matte[i][int(c)] + seen.mirror[i][int(c)]) * seen.exposure[i], count = eye * shade * rises(shade * std::max(is, 0.f));
          for (float& v : row) v *= count;
          for (float& v : rest) v *= count;
        }
        for (std::size_t x = 0; x < q_; ++x) {
          const float v = row[x];
          float *at = &a[x * q_], *to = &b[x * lights_];
          const float* of = row.data();
          for (std::size_t y = 0; y <= x; ++y) at[y] += v * of[y];
          for (std::size_t l = 0; l < lights_; ++l) to[l] += v * rest[l];
        }
      }
    });
  }

  /// Of every point, or of the even ones.
  Numbers numbers(bool every = true) const {
    Numbers out = towards_;
    each(3, threads_, [&](std::size_t c) {
      std::vector<double> a(q_ * q_, 0), b(q_ * lights_, 0);
      for (std::size_t part = 0; part < kParts; part += every ? 1 : 2) {
        const std::vector<float>&from = squares_[c * kParts + part], &sums = sums_[c * kParts + part];
        for (std::size_t x = 0; x < a.size(); ++x) a[x] += double(from[x]);
        for (std::size_t x = 0; x < b.size(); ++x) b[x] += double(sums[x]);
      }
      double trace = 0;
      for (std::size_t x = 0; x < q_; ++x) trace += a[x * q_ + x];
      for (std::size_t x = 0; x < q_; ++x) a[x * q_ + x] += kHeld * trace / double(q_) + 1e-9;
      even_out(a, b, trace / double(q_), c, out);
    });
    return out;
  }

 private:
  static constexpr std::size_t kParts = 16;

  /// Solves a x = b for what is to be added to `out`, so that no place says of any way that less than nothing comes from there: a
  /// surface that mirrors reads ways that no point faced. By turns the least squares and the nearest numbers that say so.
  void even_out(std::vector<double>& a, const std::vector<double>& b, double scale, std::size_t c, Numbers& out) const {
    const std::size_t N = q_ * lights_;
    const double firm = .03 * scale;
    for (std::size_t x = 0; x < q_; ++x) a[x * q_ + x] += firm;
    std::vector<double> z(N, 0), u(N, 0), x(N);
    const Numbers from = out;
    bool factored = false;
    for (int turn = 0; turn < 40; ++turn) {
      for (std::size_t i = 0; i < N; ++i) x[i] = b[i] + firm * (z[i] - u[i]);
      factored ? back(a, x, q_, lights_) : solve(a, x, q_, lights_), factored = true;
      bool met = true;
      for (std::size_t l = 0; l < lights_; ++l)
        for (std::size_t k = 0; k < K_; ++k) {
          std::array<double, 4> v, w;
          const auto at = [&](std::size_t j) { return (4 * k + j) * lights_ + l; };
          for (std::size_t j = 0; j < 4; ++j) v[j] = double(from[l * K_ + k][c][j]) + x[at(j)] + u[at(j)];
          w = v;
          const double steep = std::sqrt(v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
          if (steep > kSteep * std::max(v[0], 0.)) {
            met = false;
            const double even = std::max(0., (v[0] + kSteep * steep) / (1 + kSteep * kSteep)), share = steep > 0 ? kSteep * even / steep : 0;
            w = {even, v[1] * share, v[2] * share, v[3] * share};
          }
          for (std::size_t j = 0; j < 4; ++j) z[at(j)] = w[j] - double(from[l * K_ + k][c][j]), u[at(j)] = v[j] - w[j];
        }
      if (met && turn == 0) break;
    }
    for (std::size_t l = 0; l < lights_; ++l)
      for (std::size_t k = 0; k < K_; ++k)
        for (std::size_t j = 0; j < 4; ++j) out[l * K_ + k][c][j] += float(z[(4 * k + j) * lights_ + l]);
  }

  static Numbers whole(const Seen& seen, std::size_t K, std::size_t lights) {
    Numbers out(lights * K);
    for (std::size_t c = 0; c < 3; ++c) {
      std::vector<double> a(16, 0), b(4 * lights, 0);
      double all = 0;
      for (std::size_t i = 0; i < seen.size(); ++i) {
        const V3 m = seen.n[i];
        const double g = lifted(seen.open[i], seen.matte[i][int(c)]), row[4] = {g, g * m.x, g * m.y, g * m.z};
        all += g * g;
        for (std::size_t x = 0; x < 4; ++x) {
          for (std::size_t y = 0; y <= x; ++y) a[4 * x + y] += row[x] * row[y];
          for (std::size_t l = 0; l < lights; ++l) b[x * lights + l] += row[x] * double(seen.sent[i * lights + l][int(c)]);
        }
      }
      for (std::size_t x = 0; x < 4; ++x) a[5 * x] += (x ? .02 : 1e-9) * all + 1e-12;
      solve(a, b, 4, lights);
      for (std::size_t l = 0; l < lights; ++l)
        for (std::size_t k = 0; k < K; ++k)
          for (std::size_t x = 0; x < 4; ++x) out[l * K + k][c][x] = float(b[x * lights + l]);
    }
    return out;
  }

  std::size_t K_, q_, lights_;
  unsigned threads_;
  Numbers towards_;
  std::array<std::vector<float>, 3 * kParts> squares_, sums_;
};

/// About how many codes of 255 the picture differs by at every `step`th seen point, root mean square, between what they got
/// and what `numbers` say.
double lacks(const Places& places, const Numbers& numbers, const Seen& seen, const std::vector<V3>& much, std::size_t first, std::size_t step) {
  const std::size_t K = places.at.size(), lights = much.size();
  double sum = 0;
  std::size_t many = 0;
  std::vector<float> w(K);
  for (std::size_t i = first; i < seen.size(); i += step) {
    places.weigh(seen.x[i], w);
    std::array<float, 2> light{};
    for (int c = 0; c < 3; ++c) {
      float is = 0, said = 0;
      for (std::size_t l = 0; l < lights; ++l) {
        is += seen.sent[i * lights + l][c] * much[l][c];
        if (much[l][c] == 0) continue;
        for (std::size_t k = 0; k < K; ++k) {
          const auto& f = numbers[l * K + k][std::size_t(c)];
          said += much[l][c] * w[k] * (f[0] + f[1] * seen.n[i].x + f[2] * seen.n[i].y + f[3] * seen.n[i].z);
        }
      }
      const float part = c == 0 ? .2126f : c == 1 ? .7152f : .0722f;
      const float shade = part * (seen.matte[i][c] + seen.mirror[i][c]);
      light[0] += shade * is, light[1] += shade * std::max(said, 0.f) * lifted(seen.open[i], seen.matte[i][c]);
    }
    const double off = double(shown(light[0] * seen.exposure[i]) - shown(light[1] * seen.exposure[i]));
    sum += off * off, ++many;
  }
  return many ? std::sqrt(sum / double(many)) : 0;
}

/// Whether something comes or goes at once from one instant to the next.
bool cut_between(const Instant& a, const Instant& b) {
  const auto one = [](const Instant& in, const Instant& other) {
    return std::ranges::any_of(in.shown, [&](const auto& s) {
      const auto it = other.shown.find(s.first);
      return s.second > (it == other.shown.end() ? .3f : it->second + .5f);
    });
  };
  return one(a, b) || one(b, a);
}

}  // namespace

bool wants_sent_light(const S::ScenePackage& package) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  bool camera = false, asked = false;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    camera = camera || n.kind_type() == S::NodeKind::Camera;
    if (const S::Light* l = n.kind_as_Light())
      asked = asked || (l->kind() == S::LightKind::Fill ? l->automatic() : (l->kind() == S::LightKind::Sky || l->kind() == S::LightKind::Environment) && l->casts_shadows());
  }
  return camera && asked;
}

std::optional<SentLight> bake_sent_light(const ir::Container& package, ir::Diagnostics& diagnostics, const SentLightOptions& options) {
  const auto evaluator = SceneEvaluator::create(package, diagnostics);
  if (!evaluator) return std::nullopt;
  const unsigned threads = std::min(kThreads, options.threads ? options.threads : std::max(1u, std::thread::hardware_concurrency()));
  using Clock = std::chrono::steady_clock;
  SentLightOptions::Times times;
  auto began = Clock::now();
  const auto took = [&](double& of) {
    const auto now = Clock::now();
    of += std::chrono::duration<double>(now - began).count(), began = now;
  };
  Gatherer gather(package, *evaluator, threads);
  SentLight out;
  out.lights = gather.lights();
  const std::size_t lights = out.lights.size();
  const std::int64_t frames = std::max<std::int64_t>(evaluator->duration(), 1);

  struct Moment {
    Instant in;
    Seen seen;
    Numbers numbers, half;  // of all its points; of every other one
  };
  float near = 1;  // how near things darken
  const auto trace = [&](Moment& m, std::span<const Eye> eyes, std::uint32_t points) {
    gather.grow(m.in);
    took(times.gathered);
    // Where most of the picture is empty more of it is looked at, until about as many points are seen.
    std::uint32_t from = 0;
    for (std::uint32_t round = 0, of = points; round < 3 && of; ++round) {
      const std::uint32_t each_eye = of / std::uint32_t(eyes.size());
      for (const Eye& eye : eyes) m.seen.add(look_about(m.in, eye, from, each_eye, options.rays, threads)), from += each_eye;
      const std::uint32_t seen = std::uint32_t(m.seen.size());
      of = seen * 4 >= points * 3 ? 0 : std::min(points * 8, std::uint32_t(std::uint64_t(points - seen) * from / std::max(seen, 16u)));
    }
    times.points += std::uint32_t(m.seen.size());
    m.seen.open_by(near);
    took(times.traced);
  };
  std::vector<Moment> looks;
  const std::int64_t count = std::min<std::int64_t>(frames, kLooks);
  for (std::int64_t k = 0; k < count; ++k) looks.push_back({gather.at(count > 1 ? k * (frames - 1) / (count - 1) : 0), {}, {}, {}});
  if (!looks[0].in.eye.any) return out;
  std::vector<V3> much = looks[0].in.much;  // the most of each light, so that one which comes on later counts
  for (const Moment& m : looks)
    for (std::size_t l = 0; l < lights; ++l) much[l] = {std::max(much[l].x, m.in.much[l].x), std::max(much[l].y, m.in.much[l].y), std::max(much[l].z, m.in.much[l].z)};
  if (std::ranges::all_of(looks, [&](const Moment& m) { return m.in.stamp == looks[0].in.stamp; })) {
    std::vector<Eye> eyes;
    for (const Moment& m : looks)
      if (eyes.empty() || std::memcmp(&eyes.back(), &m.in.eye, sizeof(Eye)) != 0) eyes.push_back(m.in.eye);
    looks.resize(1);
    trace(looks[0], eyes, options.still);
  } else {
    for (Moment& m : looks) trace(m, std::array{m.in.eye}, options.moving);
  }

  // Of all the instants together, one in so many: the places, as many as bring something, four times as many each time.
  Seen all;
  for (const Moment& m : looks) all.add(m.seen);
  if (!all.size()) return out;
  all.thin(options.still);
  // How near things darken: what of some shares of the way that light goes freely leaves the least to say by a few places.
  {
    std::vector<float> met;
    for (const float t : all.free)
      if (t < Extent::kFar) met.push_back(t);
    if (!met.empty()) {
      std::ranges::nth_element(met, met.begin() + std::ptrdiff_t(met.size() / 2));
      const float middle = met[met.size() / 2];
      const Places few = Places::among(all.x, 16, threads);
      times.middle = middle;
      constexpr std::array kShares{.25f, .5f, .125f, 1.f, .0625f};  // the first of them that none is better than by much
      std::array<double, kShares.size()> off{};
      for (std::size_t k = 0; k < kShares.size(); ++k) {
        all.open_by(kShares[k] * middle);
        times.nears.push_back(off[k] = lacks(few, Fit(few, all, lights, threads, much).numbers(false), all, much, 1, 2));
      }
      const double least = std::ranges::min(off);
      std::size_t k = 0;
      while (beside(off[k], least) > kNearer) ++k;
      near = kShares[k] * middle;
    }
    all.open_by(near);
    for (Moment& m : looks) m.seen.open_by(near);
    out.near = near;
  }
  Places places;
  Numbers one;
  double lacked = 0;
  for (std::uint32_t n = 1; n <= options.most_places; n *= 4) {
    Places more = Places::among(all.x, n, threads);
    const Numbers held = n > 1 ? carried(places, one, more, lights) : Numbers{};
    const Fit of(more, all, lights, threads, much, n > 1 ? &held : nullptr);
    const double now = lacks(more, of.numbers(false), all, much, 1, 2);
    times.lacked.push_back(now);
    if (n == 1 || beside(lacked, now) > kEnough) places = std::move(more), one = of.numbers(), lacked = now;
  }
  took(times.fitted);

  std::vector<Moment> kept;
  const auto of_its_own = [&](Moment& m) {
    m.numbers = m.half = one;
    if (!m.seen.size()) return;
    const Fit own(places, m.seen, lights, threads, much, &one);
    m.numbers = own.numbers(), m.half = own.numbers(false);
  };
  const auto way = [&](const Moment& a, const Moment& b, std::int64_t frame) {
    const float share = float(frame - a.in.frame) / float(b.in.frame - a.in.frame);
    Numbers between = a.numbers;
    for (std::size_t i = 0; i < between.size(); ++i)
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t x = 0; x < 4; ++x) between[i][c][x] += (b.numbers[i][c][x] - a.numbers[i][c][x]) * share;
    return between;
  };
  /// How much more is missing at a moment by some numbers than by its own.
  const auto worse = [&](const Moment& m, const Numbers& numbers) { return beside(lacks(places, numbers, m.seen, much, 1, 2), lacks(places, m.half, m.seen, much, 1, 2)); };
  for (Moment& m : looks) of_its_own(m);
  const bool same = looks.size() == 1 || std::ranges::all_of(looks, [&](const Moment& m) { return worse(m, one) <= kNoStep; });
  if (same) {
    looks.resize(1), looks[0].numbers = one, kept = std::move(looks);
  } else {
    // Those between which the way is even enough; then, where it is not between two that were neighbours, more of them.
    std::vector<char> stays(looks.size(), 0);
    const auto split = [&](auto& self, std::size_t a, std::size_t b) -> void {
      stays[a] = stays[b] = 1;
      double most = kNoStep;
      std::size_t at = 0;
      for (std::size_t k = a + 1; k < b; ++k)
        if (const double off = worse(looks[k], way(looks[a], looks[b], looks[k].in.frame)); off > most) most = off, at = k;
      if (at) self(self, a, at), self(self, at, b);
    };
    split(split, 0, looks.size() - 1);
    std::vector<char> close;  // it and the next one were neighbours
    for (std::size_t k = 0; k < looks.size(); ++k)
      if (stays[k]) close.push_back(k + 1 < looks.size() && stays[k + 1]), kept.push_back(std::move(looks[k]));
    took(times.fitted);
    for (std::size_t k = 0; k + 1 < kept.size() && kept.size() < options.most_moments;) {
      const std::int64_t a = kept[k].in.frame, b = kept[k + 1].in.frame;
      if (!close[k] || b - a < 2) {
        ++k;
        continue;
      }
      if (cut_between(kept[k].in, kept[k + 1].in)) {  // the frame at which it comes or goes, and the one before
        Instant before = kept[k].in, after = kept[k + 1].in;
        while (after.frame - before.frame > 1) {
          Instant middle = gather.at(before.frame + (after.frame - before.frame) / 2);
          if (cut_between(before, middle)) after = std::move(middle);
          else before = std::move(middle);
        }
        if (cut_between(before, after) && kept.size() + 2 <= options.most_moments) {
          std::vector<Moment> both;
          for (Instant* i : {&before, &after})
            if (i->frame != a && i->frame != b) both.push_back({std::move(*i), {}, {}, {}}), trace(both.back(), std::array{both.back().in.eye}, options.moving), of_its_own(both.back());
          const std::size_t more = both.size();
          kept.insert(kept.begin() + std::ptrdiff_t(k) + 1, std::make_move_iterator(both.begin()), std::make_move_iterator(both.end()));
          close.insert(close.begin() + std::ptrdiff_t(k) + 1, more, 1);
          took(times.fitted);
          if (more) continue;
        }
        ++k;
        continue;
      }
      Moment middle{gather.at(a + (b - a) / 2), {}, {}, {}};
      trace(middle, std::array{middle.in.eye}, options.moving);
      of_its_own(middle);
      if (worse(middle, way(kept[k], kept[k + 1], middle.in.frame)) > kNoStep)
        kept.insert(kept.begin() + std::ptrdiff_t(k) + 1, std::move(middle)), close.insert(close.begin() + std::ptrdiff_t(k) + 1, 1);
      else ++k;
      took(times.fitted);
    }
  }

  for (const V3& p : places.at) out.places.push_back({p.x + gather.origin()[0], p.y + gather.origin()[1], p.z + gather.origin()[2]});
  out.reach = places.reach;
  for (Moment& m : kept) out.frames.push_back(m.in.frame), out.numbers.insert(out.numbers.end(), m.numbers.begin(), m.numbers.end());
  took(times.fitted);
  for (Moment& m : kept)
    if (options.check) {
      Seen closer = look_about(m.in, m.in.eye, 1u << 20, 4096, options.check, threads);
      closer.open_by(near);
      times.against.push_back(lacks(places, m.numbers, closer, much, 0, 1));
    }
  times.triangles = std::uint32_t(gather.triangles()), times.moments = std::uint32_t(kept.size());
  if (options.times) *options.times = times;
  return out;
}

std::shared_ptr<const SentLight> held_sent_light(const ir::Container& package, std::string& error) {
  const auto* baked = package.package()->baked();
  const S::SentLight* s = baked ? baked->sent_light() : nullptr;
  if (!s) return nullptr;
  const auto wrong = [&](const char* what) { return error = std::string("the package's sent light ") + what, nullptr; };
  auto out = std::make_shared<SentLight>();
  const std::uint32_t nodes = package.package()->composition()->nodes()->size();
  if (!s->places() || !s->places()->size() || s->places()->size() > ir::kMostSentPlaces || !s->lights() || !s->frames() || !s->frames()->size() || !s->numbers())
    return wrong("lacks its places, lights, moments or numbers");
  for (const S::Vec3* p : *s->places()) out->places.push_back({p->x(), p->y(), p->z()});
  if (!(s->reach() > 0) || !std::isfinite(s->reach())) return wrong("has a reach that is not finite and above 0");
  out->reach = s->reach();
  if (!(s->near() > 0) || !std::isfinite(s->near())) return wrong("has a nearness that is not finite and above 0");
  out->near = s->near();
  for (const S::SentLightKey* l : *s->lights()) {
    if (l->of() > S::SentLightOf::MAX || l->node() >= nodes) return wrong("is of a light that there is not");
    if (l->of() == S::SentLightOf::Lamp)
      if (const S::Light* of = package.package()->composition()->nodes()->Get(l->node())->kind_as_Light();
          !of || (of->kind() != S::LightKind::Directional && of->kind() != S::LightKind::Rectangle))
        return wrong("is of a lamp that is none");
    out->lights.push_back({SentLight::Of(l->of()), l->node()});
  }
  out->frames.assign(s->frames()->begin(), s->frames()->end());
  if (std::ranges::adjacent_find(out->frames, std::ranges::greater_equal{}) != out->frames.end()) return wrong("has moments that are not ascending");
  const auto* numbers = s->numbers()->index() < package.resources.size() ? flatbuffers::GetRoot<S::ColumnData>(package.resource(s->numbers()->index()).data()) : nullptr;
  const std::size_t n = out->frames.size() * out->lights.size() * out->places.size();
  if (!numbers || !numbers->singles() || numbers->singles()->size() != 12 * n) return wrong("has not twelve numbers for each moment, light and place");
  out->numbers.resize(n);
  std::memcpy(out->numbers.data(), numbers->singles()->data(), 12 * n * sizeof(float));
  return out;
}

}  // namespace palladion::eval
