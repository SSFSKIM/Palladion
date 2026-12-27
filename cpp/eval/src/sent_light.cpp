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
#include <set>
#include <thread>
#include <tuple>

#include "palladion/eval/scene.h"
#include "palladion/ir/light.h"
#include "palladion/ir/light_colour.h"
#include "answer_cells.h"
#include "frame_light.h"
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
constexpr std::size_t kShines = 16;       // things that change how they shine, with numbers of their own
constexpr Mat4 kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
// Codes of 255, root mean square: what more places must bring, and what may lack at a moment by the numbers of others. The rays'
// own chance is in all that is compared, so it is squares that are taken from each other, and at points that no number was found by.
constexpr double kHeld = .01, kSmooth = 3;  // how firmly numbers are held to those of fewer places, and to those of places near by
constexpr double kSteep = 1.2;           // how much more or less light than evenly comes from the way that has the most or the least
// Of surfaces that wear a shader, at one moment: rays that find where their colours are asked for, and how often each goes on; points spread over
// each evenly, for what gives light of its own; and how many cells their answers are kept by.
constexpr std::uint32_t kAskRays = 1024, kAskDeep = 3, kAskSpread = 512, kAskCells = 512, kAskLeast = 4;
// And whether any gives light: the points of each shader at a moment, and more on the copies that have the least and the most of a number.
constexpr std::uint32_t kAskShines = 64, kAskEnds = 4;
// The steps that the shaders of one scene are run for in all (the runner's; some 70 million are a second of one processor), and the part of
// what is left that one moment may take: a dear shader is asked at fewer points, and at last at none but what it said before. They are
// given out in the points' order until there are none left: at once to as many as would take a kAskWave-th of the rest if each were as
// dear as the dearest of its shader so far, or as kAskGuess before there is one.
constexpr std::uint64_t kAskSteps = 32'000'000, kAskShare = 4, kAskWave = 8, kAskGuess = 125'000, kAskThread = 500'000;
constexpr std::size_t kAskFew = 16, kAskMost = 128;
// What the picture's height covers where a shader is asked, in the scene's units: as in a scene drawn flat, and of a smaller thing all of it.
constexpr float kAskFrame = 8;
constexpr float kDullest = .3f;           // the square of a roughness
constexpr double kEnough = 2.5, kNoStep = 4;
constexpr float kTone = .5f;  // how far apart black and white are, for what shares a place, against the picture's width
constexpr float kNear = .25f;
constexpr float kFar = 4.5f;  // how many times its reach a place counts at most
constexpr std::size_t kNumbers = SentLight::kNumbers;
double beside(double more, double less) { return more > less ? std::sqrt(more * more - less * less) : 0; }

double decoded(double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
/// How bright light is. All that is counted here is light (ir/light_colour.h): what a scene states is turned once, where it is read.
float luminance(V3 v) { return float(ir::kLightWeights[0]) * v.x + float(ir::kLightWeights[1]) * v.y + float(ir::kLightWeights[2]) * v.z; }
V3 to_light(V3 v) {
  const auto c = ir::to_light(std::array{v.x, v.y, v.z});
  return {c[0], c[1], c[2]};
}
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
  float rough = .5f, metal = 0, opacity = 1, share = 0, cut = 0;
  bool unlit = false, shades = true, palette = false, alpha = false;
  float throws = 1;   // of its glow, over what is seen of it
  int shine = -1;     // which Shine its glow is counted with, for each unit of it: the glow is then 1
  float strong = 0;   // about how strongly it glows in the film
  std::shared_ptr<const Pressed> pressed, glows, metals, holes;
  V3 inner, inner_glow;  // of its cut faces
  bool shader = false;   // a package's shader gives its look
  int worn = -1;         // which of the instant's that is, where it can be asked
  bool through = false;  // and that one lets light through somewhere
  std::shared_ptr<const std::vector<SurfaceAnswers::Own>> own;  // the numbers of it that this copy has of its own
  bool open() const { return opacity < 1 || alpha || holes || through; }
  /// Whether it is in no light's way: rays go on through it, and take along what it shines with.
  bool passed() const { return !shades || unlit; }
  bool shines() const { return !unlit && (glow.x > 0 || glow.y > 0 || glow.z > 0); }
};
struct Body {
  Shape* shape = nullptr;
  std::uint32_t look = 0, node = 0;
  float chance = 0;  // that light is asked of it, of all that shines
  Move to_world, to_own;
  bool mirrored = false;  // its triangles turn the other way round in the scene
  int cuts = -1;         // which of Instant::cut_by take parts of it away
  int whole = -1;        // of the first of those that bound a body which is cut: which of Instant::wholes they are
  bool inwards = false;  // its triangles are written the other way round
};
/// A Cutter (package.fbs), as shaders/view3d/cutter.slang's inCutter has it for rays.
struct Cut {
  S::CutterShape shape = S::CutterShape::HalfSpace;
  Move to_own;
  bool takes(V3 at) const {
    const auto& m = to_own.m;
    const V3 q = to_own.point(at);
    const auto least = [&](std::size_t r) { return 2e-6f * (std::fabs(m[4 * r] * at.x) + std::fabs(m[4 * r + 1] * at.y) + std::fabs(m[4 * r + 2] * at.z) + std::fabs(m[4 * r + 3])); };
    const V3 l{least(0), least(1), least(2)};
    if (shape == S::CutterShape::HalfSpace) return q.z > -l.z;
    if (std::fabs(q.x) > .5f + l.x || std::fabs(q.y) > .5f + l.y || std::fabs(q.z) > .5f + l.z) return false;
    const bool ball = shape == S::CutterShape::Ball;
    const float r = .5f + std::max({l.x, l.y, ball ? l.z : 0});
    return shape == S::CutterShape::Box || q.x * q.x + q.y * q.y + (ball ? q.z * q.z : 0) < r * r;
  }
  /// Where a ray leaves it, and what is square to it there; nothing where it does not, or before it begins.
  std::optional<std::pair<float, V3>> left(V3 from, V3 way) const {
    const V3 o = to_own.point(from), d = to_own.way(way);
    V3 n{0, 0, 1};
    float in = -Extent::kFar, out = Extent::kFar;
    if (shape == S::CutterShape::HalfSpace) {
      if (!(d.z < 0)) return std::nullopt;
      out = -o.z / d.z;
    } else {
      const auto slab = [&](float at, float goes, V3 side) {
        if (goes == 0) {
          if (std::fabs(at) > .5f) out = -1;
          return;
        }
        const float a = (-.5f - at) / goes, b = (.5f - at) / goes;
        in = std::max(in, std::min(a, b));
        if (std::max(a, b) < out) out = std::max(a, b), n = side;
      };
      const auto round = [&](V3 all) {
        const V3 p = o * all, q = d * all;
        const float a = dot(q, q), b = dot(p, q), c = dot(p, p) - .25f, root = b * b - a * c;
        if (!(a > 0)) {
          if (c > 0) out = -1;
          return;
        }
        if (!(root > 0)) return void(out = -1);
        const float s = std::sqrt(root);
        in = std::max(in, (-b - s) / a);
        if ((s - b) / a < out) out = (s - b) / a, n = p + q * out;
      };
      if (shape == S::CutterShape::Ball) round({1, 1, 1});
      else slab(o.z, d.z, {0, 0, 1});
      if (shape == S::CutterShape::Box) slab(o.x, d.x, {1, 0, 0}), slab(o.y, d.y, {0, 1, 0});
      if (shape == S::CutterShape::Cylinder) round({1, 1, 0});
    }
    if (!(out > 0) || !(out > in)) return std::nullopt;
    const auto& m = to_own.m;
    return std::pair{out, unit(V3{m[0], m[1], m[2]} * n.x + V3{m[4], m[5], m[6]} * n.y + V3{m[8], m[9], m[10]} * n.z)};
  }
};
struct Lamp {
  bool sun = true, two_sided = false, lit = false;
  V3 at, x, y, way;  // a sun's `way` is where its light comes from, a panel's and a ball's where it goes to
  float area = 0;    // a panel's
  float radius = -1;  // a ball's; below 0 it is none
  float angle = 0, softness = 0;
  ir::Cone cone;
  std::uint32_t node = 0;
};
struct Eye {
  V3 from, ahead, across, down;
  bool lens = true, any = false;
  float exposure = 1;
};
struct Sky3 { std::array<V3, 3> part; };
/// A surface that wears a package's shader, and what that answered.
struct Worn {
  std::uint32_t node = 0;
  std::shared_ptr<const SurfaceAnswers::Call> call;
  AnswerCells cells;
};
struct Instant {
  std::int64_t frame = 0;
  std::vector<Look> looks;
  std::vector<Body> bodies;
  BoxTree tree;
  std::vector<Cut> cutters;
  std::vector<std::vector<std::uint32_t>> cut_by;  // each a list of `cutters`
  std::vector<std::vector<std::uint32_t>> wholes;  // each a list of `bodies` that bound one together
  std::vector<Lamp> lamps;
  const LampReach* reach = nullptr;
  std::vector<V3> much;  // of each light, by which its numbers count
  std::vector<std::pair<double, std::uint32_t>> shining;  // the chances up to each body that shines and its own
  Eye eye;
  std::size_t stamp = 0;                                  // of all that the numbers follow
  std::map<std::uint32_t, float> shown;  // how much of each surface shows
  std::vector<Worn> worn;
};

std::size_t stir(std::size_t h, std::size_t v) { return (h ^ v) * 0x100000001b3ull + (h >> 29); }
std::size_t stir(std::size_t h, V3 v) { return stir(stir(stir(h, std::bit_cast<std::uint32_t>(v.x)), std::bit_cast<std::uint32_t>(v.y)), std::bit_cast<std::uint32_t>(v.z)); }

class Gatherer {
 public:
  Gatherer(const ir::Container& package, const SceneEvaluator& evaluator, unsigned threads, const OpenSurfaceAnswers& answers)
      : package_(package), evaluator_(evaluator), e_(impl_of(evaluator)), threads_(threads), answers_(answers ? answers(package, evaluator) : nullptr) {
    const auto& nodes = *package.package()->composition()->nodes();
    if (const auto* size = package.package()->composition()->frame_size(); size && size->y() > 0) aspect_ = size->x() / size->y();
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (nodes.Get(i)->kind_type() == S::NodeKind::Surface) surfaces_.push_back(i);
      else if (nodes.Get(i)->kind_type() == S::NodeKind::Light) lights_.push_back(i);
    for (const std::uint32_t i : lights_)
      if (ir::is_lamp(e_.nodes[i].light)) lamps_.push_back(i);
    // What changes how it shines has numbers of its own, up to so many; the rest of them are Glow's, moment by moment.
    for (const std::uint32_t i : surfaces_) {
      if (e_.nodes[i].shader >= 0) continue;  // its Emission is not read
      const bool changes = e_.nodes[i].base[std::size_t(P::Emission)].program ||
                           std::ranges::any_of(e_.tracks, [&](const TrackEval& t) { return t.node == i && t.property == P::Emission; });
      if (changes && e_.nodes[i].lights_others > 0 && !stood_for(i) && e_.nodes[i].domain == S::RadiometricDomain::SceneReferred && shines_.size() < kShines) shines_.push_back(i);
    }
    strong_.resize(nodes.size(), 0);
    for (const std::uint32_t i : surfaces_)
      if (const NodePrep& p = e_.nodes[i]; !p.cut_by.empty() && (p.body || p.body_with != kNone)) ++bounding_[p.body ? i : p.body_with];
  }

  std::vector<SentLight::Light> lights() const {
    using Of = SentLight::Of;
    std::vector<SentLight::Light> out;
    for (const std::uint32_t i : lamps_) out.push_back({Of::Lamp, i});
    for (const Of of : {Of::Overhead, Of::Horizon, Of::Ground, Of::Glow, Of::Even}) out.push_back({of, 0});
    for (const std::uint32_t i : shines_) out.push_back({Of::Shine, i});
    return out;
  }

  const std::array<double, 3>& origin() const { return origin_; }

  /// All of it but the tree of its bodies (grow).
  Instant at(std::int64_t frame) {
    const EvaluatedScene now = evaluator_.evaluate(evaluator_.grid().frame_start(frame));
    Instant out;
    out.frame = frame, out.reach = &e_.lamp_reach;
    if (e_.camera < 0) return out;
    const EvaluatedNode& cam = now.nodes[std::size_t(e_.camera)];
    if (!placed_) placed_ = true, origin_ = {std::round(cam.world[12]), std::round(cam.world[13]), std::round(cam.world[14])};
    eye(cam, out.eye);
    for (const std::uint32_t i : lamps_) lamp(now.nodes[i], i, out);
    std::array<V3, 3> sky{};
    for (const std::uint32_t i : lights_) {
      const EvaluatedNode& n = now.nodes[i];
      const auto kind = e_.nodes[i].light;
      if (!n.visible || (kind != S::LightKind::Sky && kind != S::LightKind::Environment)) continue;
      const float strength = float(n[P::Illuminance][0]);
      const bool even = kind == S::LightKind::Environment;
      std::array<V3, 3> own{v3(n[P::LightColor]), v3(n[even ? P::LightColor : P::HorizonColor]), v3(n[even ? P::LightColor : P::GroundColor])};
      if (const auto& image = e_.nodes[i].sky_image) {
        const auto three = as_sky(image->parts, turn_of(n.world).value_or(std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1}));
        for (std::size_t k = 0; k < 3; ++k) own[k] = v3(n[P::LightColor]) * V3{float(three[k][0]), float(three[k][1]), float(three[k][2])};
      }
      for (std::size_t k = 0; k < 3; ++k) sky[k] = sky[k] + to_light(own[k] * strength);
    }
    out.much.insert(out.much.end(), sky.begin(), sky.end());
    out.much.push_back({1, 1, 1}), out.much.push_back({0, 0, 0});
    for (const std::uint32_t i : shines_) out.much.push_back(now.nodes[i].visible ? to_light(v3(now.nodes[i][P::Emission])) : V3{});
    bodies(now, out);
    for (const Lamp& l : out.lamps) out.stamp = stir(stir(stir(stir(stir(out.stamp, l.at), l.x), l.y), l.way), std::size_t(l.lit)), out.stamp = stir(out.stamp, V3{l.radius, l.angle, l.softness});
    for (const Look& l : out.looks)
      out.stamp = stir(stir(stir(stir(stir(stir(stir(out.stamp, l.color), l.glow), l.inner), l.inner_glow), V3{l.metal, l.opacity, l.share}), l.cut), std::size_t(l.unlit) | std::size_t(l.shades) << 1);
    const auto stir_in = [&](const auto& v) {
      for (const auto& x : v) out.stamp = stir(out.stamp, std::bit_cast<std::conditional_t<sizeof(x) == 1, std::uint8_t, std::uint64_t>>(x));
    };
    for (const Worn& w : out.worn) stir_in(w.call->follows.bytes);
    for (const Look& l : out.looks)
      if (l.own)
        for (const auto& [node, numbers] : *l.own) out.stamp = stir(out.stamp, node), stir_in(numbers);
    for (const Body& b : out.bodies) {
      out.stamp = stir(stir(out.stamp, std::size_t(reinterpret_cast<std::uintptr_t>(b.shape))), b.look);
      for (const float v : b.to_world.m) out.stamp = stir(out.stamp, std::bit_cast<std::uint32_t>(v));
      float& much = out.shown[b.node];
      much = std::max(much, out.looks[b.look].opacity);
    }
    for (const Cut& c : out.cutters)
      for (const float v : c.to_own.m) out.stamp = stir(out.stamp, std::bit_cast<std::uint32_t>(v));
    for (const auto& by : out.cut_by)  // one that comes or goes
      for (const std::uint32_t c : by) out.stamp = stir(out.stamp, std::size_t(c) + 1);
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
    // The first of those that bound a body has its cut faces, wherever in it they are.
    for (std::size_t i = 0; i < in.bodies.size(); ++i)
      if (in.bodies[i].whole >= 0)
        for (const std::uint32_t k : in.wholes[std::size_t(in.bodies[i].whole)])
          if (k != i && boxes[k].any()) boxes[i].grow(boxes[k].lo), boxes[i].grow(boxes[k].hi);
    in.tree.build(boxes, threads_);
  }
  /// What the shaders that surfaces wear answer where the picture's light asks for it.
  void ask(Instant& in, std::span<const Eye> eyes);
  /// Whether one of them gives light of its own at the `turn`-th of the moments that are looked at.
  bool shader_shines(Instant& in, std::uint32_t turn);
  /// What shines, by how much.
  void shine(Instant& in) const {
    double all = 0;
    std::vector<double> power(in.bodies.size(), 0);
    for (std::size_t i = 0; i < in.bodies.size(); ++i) {
      const Body& b = in.bodies[i];
      const Look& look = in.looks[b.look];
      if (!look.shines()) continue;
      b.shape->measure();
      if (b.shape->areas.empty() || !(b.shape->areas.back() > 0)) continue;
      const auto& m = b.to_world.m;
      const V3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]};
      const double size = std::cbrt(double(dot(cross(x, y), cross(x, y))) * double(dot(cross(y, z), cross(y, z))) * double(dot(cross(z, x), cross(z, x))));
      all += power[i] = double(std::max(strong_[b.node], 1e-6f) * look.throws * look.opacity) * b.shape->areas.back() * std::sqrt(size);
    }
    if (!(all > 0) || !std::isfinite(all)) return;
    double until = 0;
    for (std::size_t i = 0; i < in.bodies.size(); ++i)
      if (power[i] > 0) in.bodies[i].chance = float(power[i] / all), until += power[i] / all, in.shining.push_back({until, std::uint32_t(i)});
  }
  std::uint64_t asked_steps() const { return steps_; }
  std::size_t asked() const { return asked_; }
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

  void lamp(const EvaluatedNode& n, std::uint32_t i, Instant& out) const {
    const NodePrep& p = e_.nodes[i];
    Lamp l;
    l.sun = p.light == S::LightKind::Directional, l.two_sided = p.two_sided, l.node = i;
    const double much = n[l.sun ? P::Illuminance : P::Power][0];
    const V3 light = to_light(v3(n[P::LightColor])) * float(much), z = unit(column(n.world, 2));
    l.lit = n.visible && std::max({light.x, light.y, light.z}) > 0;
    l.at = {float(n.world[12] - origin_[0]), float(n.world[13] - origin_[1]), float(n.world[14] - origin_[2])};
    if (l.sun) l.way = z;
    else if (p.light == S::LightKind::Ball) {
      ir::LampValue v;
      l.lit = l.lit && LightSteps::ball(n, n.world, origin_, v);
      l.way = z * -1.f, l.radius = v.radius, l.angle = v.angle, l.softness = v.softness, l.cone = ir::Cone::of(v.angle, v.softness);
    } else {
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

  /// What a ColorScale's colours on a surface follow at the moment: its range, and what is there where it has none.
  static std::vector<double> scale_now(const NodePrep& p, const EvaluatedNode& n) {
    if (!p.color_by || !p.color_by->scale || !n.paints || n.paints->shader.empty()) return {};
    const auto& range = n.paints->shader[0];
    return {range[0], range[1], n[P::BaseColor][0], n[P::BaseColor][1], n[P::BaseColor][2]};
  }

  V3 palette(const NodePrep::ColorByPrep& by, double value, const std::vector<double>& scale) const {
    if (by.scale && scale.size() == 5) {
      const auto c = by.scale->colour(value, scale[0], scale[1]);
      return c[3] > 0 ? V3{float(decoded(float(c[0]))), float(decoded(float(c[1]))), float(decoded(float(c[2])))} : V3{float(scale[2]), float(scale[3]), float(scale[4])};
    }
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

  Shape* mesh(std::uint32_t i, const NodePrep& p, const EvaluatedNode& n) {
    const auto key = std::pair{p.geometry.resource, p.color_by ? i : ~0u};
    const auto scale = scale_now(p, n);
    if (const auto it = meshes_.find(key); it != meshes_.end() && it->second.first == scale) return it->second.second;
    auto shape = std::make_unique<Shape>();
    const S::MeshData& m = *p.mesh;
    if (const auto* v = m.positions())
      for (std::uint32_t k = 0; k + 2 < v->size(); k += 3) shape->points.push_back({float((*v)[k]), float((*v)[k + 1]), float((*v)[k + 2])});
    if (const auto* t = m.indices())
      for (std::uint32_t k = 0; k + 2 < t->size(); k += 3)
        if (std::max({(*t)[k], (*t)[k + 1], (*t)[k + 2]}) < shape->points.size()) shape->triangles.push_back({(*t)[k], (*t)[k + 1], (*t)[k + 2]});
    const std::size_t corners = shape->points.size();
    if (const auto* c = m.colors(); c && corners && c->size() >= 3 * corners) {
      const std::uint32_t wide = c->size() >= 4 * corners ? 4 : 3;
      for (std::uint32_t k = 0; k < corners; ++k) shape->colors.push_back({(*c)[k * wide], (*c)[k * wide + 1], (*c)[k * wide + 2]});
    }
    if (p.color_by) {
      shape->colors.clear();
      const std::size_t of = std::size_t(p.color_by->value);
      for (std::uint32_t k = 0; k < corners; ++k)
        shape->colors.push_back(palette(*p.color_by, of < 3 ? double(shape->points[k][int(of)]) : m.values() && k < m.values()->size() ? (*m.values())[k] : 0, scale));
    }
    if (!p.maps.empty()) {
      const std::array sets{m.uvs(), m.uvs2()};
      for (std::size_t s = 0; s < 2; ++s)
        if (sets[s] && sets[s]->size() == 2 * corners)
          for (std::uint32_t k = 0; k < corners; ++k) shape->uvs[s].push_back({float((*sets[s])[2 * k]), float((*sets[s])[2 * k + 1])});
    }
    fresh_.push_back(shape.get());
    shapes_.push_back(std::move(shape));
    meshes_[key] = {scale, shapes_.back().get()};
    return shapes_.back().get();
  }

  Shape* formula(std::uint32_t i, const NodePrep& p, const EvaluatedScene& now) {
    std::vector<double> inputs = evaluator_.surface_inputs(i, now);
    if (p.color_by && p.color_by->formula) inputs.push_back(FrameGrid::seconds(now.time));
    const auto scale = scale_now(p, now.nodes[i]);
    inputs.insert(inputs.end(), scale.begin(), scale.end());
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
          made->colors[j] = palette(*p.color_by, number, scale);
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

  /// Whether a lamp stands in it, which is then the light that it gives.
  bool stood_for(std::uint32_t i) const {
    return std::ranges::any_of(lamps_, [&](std::uint32_t l) { return e_.nodes[l].stands_in >= 0 && is_under(e_.nodes, i, e_.nodes[l].stands_in); });
  }

  Look look(std::uint32_t i, const NodePrep& p, const EvaluatedNode& n) {
    Look out;
    const auto mine = std::ranges::find(shines_, i);
    if (mine != shines_.end()) out.shine = int(mine - shines_.begin());
    out.color = v3(n[P::BaseColor]), out.glow = v3(n[P::Emission]);
    out.rough = std::clamp(float(n[P::Roughness][0]), 0.f, 1.f);
    out.metal = std::clamp(float(n[P::Metalness][0]), 0.f, 1.f), out.opacity = float(std::clamp(n.opacity, 0., 1.));
    out.unlit = n.domain == S::RadiometricDomain::DisplayReferred, out.shades = p.casts_shadows;
    out.throws = p.lights_others;
    if (out.unlit || stood_for(i)) out.glow = {};
    if (p.shader < 0) strong_[i] = std::max(strong_[i], luminance(to_light(out.glow)));
    if (out.shine >= 0) out.glow = {1, 1, 1};
    if (p.color_by) out.palette = true, out.share = std::clamp(float(n[P::ColorByShare][0]), 0.f, 1.f);
    // Of what wears a shader this is what is known where that has no answer: the one colour that its light is said to have.
    if (p.shader >= 0) out.shader = true, out.glow = {}, out.metal = 0, out.rough = 1, out.shades = p.casts_shadows && !p.lets_through;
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

  /// The colour of a body's cut faces, and in `look` the light that they send: as render/cuts has them (Faced).
  V3 inner(const NodePrep& p, const EvaluatedNode& n, const Shape& shape, Look& look) const {
    const auto mean = [](const std::shared_ptr<const Pressed>& p) {
      V3 sum;
      if (!p) return V3{1, 1, 1};
      for (const auto& t : p->picture->texels) sum = sum + V3{t[0], t[1], t[2]};
      return sum * (1 / float(p->picture->texels.size()));
    };
    V3 color = look.color;
    look.inner_glow = look.glow * mean(look.glows);
    if (p.base.states(std::size_t(P::CutColor)) || p.track[std::size_t(P::CutColor)] >= 0) {
      color = v3(n[P::CutColor]);
      look.inner_glow = color * std::max({look.inner_glow.x, look.inner_glow.y, look.inner_glow.z});
      return color;
    }
    if (look.shader) return color;  // as where it has no answer (Tracer::matter)
    if (!shape.colors.empty()) {
      V3 sum;
      for (const V3& c : shape.colors) sum = sum + c;
      sum = sum * (1 / float(shape.colors.size()));
      color = look.palette ? mix(color, sum, look.share) : color * sum;
    }
    return color * mean(look.pressed);
  }

  void bodies(const EvaluatedScene& now, Instant& out) {
    std::map<std::uint32_t, std::vector<std::uint32_t>> wholes;  // by the first surface that bounds one: its bodies
    std::map<std::uint32_t, std::vector<std::pair<std::uint32_t, std::uint32_t>>> copied;  // the Copies, and what it copies: a surface, its look
    const auto wear = [&](Shape* shape, std::uint32_t look, std::uint32_t node, const Mat4& world) {
      Body b{shape, look, node, 0, move(world), {}};
      const NodePrep& p = e_.nodes[node];
      b.inwards = p.surface && (p.kernel.domain[1] < p.kernel.domain[0]) != (p.kernel.domain[3] < p.kernel.domain[2]);
      const auto& m = b.to_world.m;
      b.mirrored = dot(cross(V3{m[0], m[4], m[8]}, V3{m[1], m[5], m[9]}), V3{m[2], m[6], m[10]}) < 0;
      if (const auto own = back(b.to_world)) b.to_own = *own, out.bodies.push_back(b);
    };
    std::map<std::uint32_t, Shape*> worn;
    std::map<std::vector<std::uint32_t>, int> lists;  // of Cutters, as nodes, and which of cut_by they are
    std::map<std::uint32_t, std::uint32_t> cutters;   // by node; one that is not there, or that is flat, takes nothing
    const auto cut = [&](std::uint32_t i, const NodePrep& p, Shape* shape, std::uint32_t l) {
      Body& b = out.bodies.back();
      const auto [at, fresh] = lists.try_emplace(p.cut_by, -1);
      if (fresh) {
        std::vector<std::uint32_t> by;
        for (const std::uint32_t c : p.cut_by) {
          const auto [k, is_new] = cutters.try_emplace(c, ~0u);
          const EvaluatedNode& n = now.nodes[c];
          if (is_new && n.visible)
            if (const auto own = back(move(n.world))) k->second = std::uint32_t(out.cutters.size()), out.cutters.push_back({package_.package()->composition()->nodes()->Get(c)->kind_as_Cutter()->shape(), *own});
          if (k->second != ~0u) by.push_back(k->second);
        }
        if (!by.empty()) at->second = int(out.cut_by.size()), out.cut_by.push_back(std::move(by));
      }
      if ((b.cuts = at->second) < 0 || (!p.body && p.body_with == kNone)) return;
      wholes[p.body ? i : p.body_with].push_back(std::uint32_t(out.bodies.size() - 1));
      if (p.body) out.looks[l].inner = inner(p, now.nodes[i], *shape, out.looks[l]);
    };
    for (const std::uint32_t i : surfaces_) {
      const NodePrep& p = e_.nodes[i];
      const EvaluatedNode& n = now.nodes[i];
      if (!n.visible || !opacity_shows(n.opacity)) continue;
      Shape* shape = p.surface ? formula(i, p, now) : p.mesh ? mesh(i, p, n) : nullptr;
      if (!shape) continue;
      out.looks.push_back(look(i, p, n));
      const std::uint32_t l = std::uint32_t(out.looks.size() - 1);
      if (p.shader >= 0 && answers_)
        if (auto call = answers_->call(i, now)) out.looks[l].worn = int(out.worn.size()), out.worn.push_back({i, std::move(call), {}});
      if (p.copied >= 0) copied[std::uint32_t(p.copied)].push_back({i, l}), worn[i] = shape;
      else if (const std::size_t before = out.bodies.size(); wear(shape, l, i, n.world), out.bodies.size() > before && !p.cut_by.empty()) cut(i, p, shape, l);
    }
    for (auto& [first, of] : wholes) {
      const auto at = std::ranges::find_if(of, [&](std::uint32_t b) { return out.bodies[b].node == first; });
      if (at == of.end() || of.size() != bounding_.at(first)) continue;  // with one of them away it is open, and has no face
      out.bodies[*at].whole = int(out.wholes.size()), out.wholes.push_back(std::move(of));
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
  void copies(std::uint32_t node, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& of, const std::map<std::uint32_t, Shape*>& worn,
              const EvaluatedScene& now, Instant& out, Wear&& wear) {
    const auto* c = package_.package()->composition()->nodes()->Get(node)->kind_as_Copies();
    const RowTables::Instant at{now.time, now.reads};
    const RowTable* table = e_.rows ? e_.rows->table(c->table()) : nullptr;
    if (!table) return;
    struct Part {
      std::uint32_t surface, look, child, color, glow, metal;
      Mat4 below;
      std::vector<std::pair<std::uint32_t, std::uint32_t>> own;  // the numbers of its shader that each copy has, and their columns
    };
    std::vector<Part> parts;
    for (const auto& [i, l] : of) {
      Mat4 below = kIdentity;
      for (std::uint32_t j = i; j != node; j = std::uint32_t(e_.nodes[j].parent)) below = multiply(now.nodes[j].local, below);
      const auto plain = [&](P p) { return out.looks[l].shader ? kNone : e_.rows->own(i, p); };
      parts.push_back({i, l, e_.nodes[i].child, e_.rows->own(i, P::BaseColor), plain(P::Emission), plain(P::Metalness), below, {}});
      if (out.looks[l].worn >= 0)
        for (const std::uint32_t v : e_.nodes[std::size_t(e_.nodes[i].shader)].children)
          if (const std::uint32_t column = e_.rows->own(v, P::ShaderElement); column != kNone) parts.back().own.push_back({v, column});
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
        std::array<double, 3> own{};
        const auto other = [&]() -> Look& {
          if (look == p.look) out.looks.push_back(Look(out.looks[look])), look = std::uint32_t(out.looks.size() - 1);
          return out.looks[look];
        };
        if (p.color != kNone && e_.rows->value(c->table(), p.color, row, at, own)) other().color = {float(own[0]), float(own[1]), float(own[2])};
        if (p.glow != kNone && e_.rows->value(c->table(), p.glow, row, at, own)) {
          if (!out.looks[look].unlit && !stood_for(p.surface)) other().glow = {float(own[0]), float(own[1]), float(own[2])}, strong_[p.surface] = std::max(strong_[p.surface], luminance(to_light(out.looks[look].glow)));
        }
        if (p.metal != kNone && e_.rows->value(c->table(), p.metal, row, at, {own.data(), 1})) other().metal = std::clamp(float(own[0]), 0.f, 1.f);
        if (!p.own.empty()) {
          std::vector<SurfaceAnswers::Own> all;
          for (const auto& [node, column] : p.own)
            if (std::array<double, 4> v{}; e_.rows->value(c->table(), column, row, at, std::span(v).first(e_.rows->width(c->table(), column)))) all.push_back({node, v});
          other().own = std::make_shared<const std::vector<SurfaceAnswers::Own>>(std::move(all));
        }
        wear(worn.at(p.surface), look, p.surface, multiply(there, p.below));
      }
    }
  }

  /// A point of a body that wears a shader, and on which side of it.
  struct Spot {
    Hit hit;
    bool front = true;
  };
  /// The `k`-th of those spread evenly over it: of a sheet on either side by turns, of what is closed on the outside.
  Spot spread(const Instant& in, std::uint32_t body, std::uint32_t k) const;
  /// The bodies that wear one, their shapes ready to be asked about.
  std::vector<std::uint32_t> wearing(const Instant& in);
  SurfacePoint point(const Instant& in, const Spot& s, float wide) const;
  /// Asks the shaders of `spots`, one after the other until no more than `keep` of the steps are left: the answers that there are.
  std::vector<SurfaceAnswer> answers(const Instant& in, std::span<const Spot> spots, std::span<const float> wide, std::uint64_t keep = 0);

  const ir::Container& package_;
  const SceneEvaluator& evaluator_;
  const SceneEvaluator::Impl& e_;
  unsigned threads_;
  std::unique_ptr<SurfaceAnswers> answers_;
  std::uint64_t left_ = kAskSteps, steps_ = 0;  // of the steps, and those that were taken
  std::size_t asked_ = 0;           // points
  std::map<std::uint32_t, double> cost_;            // by surface: the steps that a point of it took last
  std::map<std::uint32_t, std::uint64_t> dearest_;  // and the most that one took
  std::map<std::uint32_t, AnswerCells> said_;       // and all that it said then
  std::map<const Shape*, bool> closed_;
  double aspect_ = 16. / 9;
  bool placed_ = false;
  std::array<double, 3> origin_{};
  std::vector<std::uint32_t> surfaces_, lights_, lamps_, shines_;
  std::vector<float> strong_;  // by node: the most that it shone so far
  std::map<std::uint32_t, std::size_t> bounding_;  // by the first Surface of a body that is cut: how many bound it
  std::vector<std::unique_ptr<Shape>> shapes_;  // all of them stay: an instant's bodies name them
  std::vector<Shape*> fresh_;
  std::map<std::pair<ir::Hash, std::uint32_t>, std::pair<std::vector<double>, Shape*>> meshes_;  // with what a scale on it follows (scale_now)
  std::map<std::uint32_t, std::pair<std::vector<double>, Shape*>> formulas_;
  std::map<std::pair<ir::Hash, bool>, std::shared_ptr<const Picture>> pictures_;
  std::map<std::uint32_t, std::vector<std::shared_ptr<const Pressed>>> pressed_;
};

// -- the rays ---------------------------------------------------------------------------------------------------------------

struct Matter {
  V3 matte, mirror, glow;
  float rough = .5f;
};

class Tracer {
 public:
  explicit Tracer(const Instant& in) : in_(in) {}

  enum class Of { Seen, Back, Way };
  /// The first thing met past `from`: of all that is `Seen`; of what sends light `Back`; or whether there is one in its `Way`
  /// before `far`. What is partly open is met by chance.
  /// `lamp`: in the way of whose light, by its node.
  Hit meet(V3 from, V3 way, float far, Of of, Random& r, std::uint32_t lamp = kNone) const {
    Hit best;
    best.t = far;
    walk(in_.tree, from, way, far, [&](std::uint32_t first, std::uint32_t count, float until) {
      for (std::uint32_t i = first; i < first + count; ++i) {
        const std::uint32_t id = in_.tree.order[i];
        const Body& b = in_.bodies[id];
        const Look& look = in_.looks[b.look];
        if (of != Of::Seen && look.passed() && (of == Of::Way || !look.shines())) continue;
        if (lamp != kNone && !in_.reach->sort.empty() && !in_.reach->casts(lamp, in_.reach->sort[b.node])) continue;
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
            if (b.cuts >= 0 && taken(b, from + way * t)) continue;
            const Hit hit{t, id, s.triangle, u, v};
            if (look.open() && r() >= opacity(hit, way)) continue;
            best = hit, left = until = t;
            if (of == Of::Way) return until = -1;
          }
          return left;
        });
        if (until >= 0 && b.whole >= 0) face(id, from, way, of, r, best, until);
        if (until < 0) return until;
      }
      return until;
    });
    return best;
  }

  /// Facing where `way` comes from.
  V3 normal(const Hit& h, V3 way) const {
    if (h.cut) return dot(h.n, way) > 0 ? h.n * -1.f : h.n;
    const Body& b = in_.bodies[h.body];
    const auto& [i, j, k] = b.shape->triangles[h.triangle];
    const V3 a = b.shape->points[i], n = unit(cross(b.to_world.way(b.shape->points[j] - a), b.to_world.way(b.shape->points[k] - a)));
    return dot(n, way) > 0 ? n * -1.f : n;
  }
  /// Whether a lamp has to do with it.
  bool lights(std::uint32_t lamp, const Hit& h) const { return in_.reach->sort.empty() || in_.reach->lights(lamp, in_.reach->sort[in_.bodies[h.body].node]); }
  bool unlit(const Hit& h) const { return look(h).unlit; }
  bool passed(const Hit& h) const { return look(h).passed(); }
  /// On the side where `way` comes from.
  Matter matter(const Hit& h, V3 way) const {
    const Look& l = look(h);
    const Body& b = in_.bodies[h.body];
    // A cut face is as `inner` has it: a shader is asked about what has triangles.
    if (const SurfaceAnswer* a = h.cut ? nullptr : answer(h, way); a && a->known) return {lit(a->matte), lit(a->mirror), lit(a->glow), a->rough};
    V3 color = l.color, glow = l.shader ? V3{} : l.glow;
    float metal = l.metal, rough = l.rough;
    if (h.cut) color = l.inner, glow = l.inner_glow;
    if (!h.cut && !l.shader && !b.shape->colors.empty()) {
      const auto& [i, j, k] = b.shape->triangles[h.triangle];
      const V3 c = b.shape->colors[i] * (1 - h.b - h.c) + b.shape->colors[j] * h.b + b.shape->colors[k] * h.c;
      color = l.palette ? mix(color, c, l.share) : color * c;
    }
    const auto times = [&](const std::shared_ptr<const Pressed>& p, V3 v) {
      const auto t = texel(*p, h);
      return v * V3{t[0], t[1], t[2]};
    };
    const bool pressed = !h.cut && !l.shader;
    if (l.pressed && pressed) color = times(l.pressed, color);
    if (l.glows && pressed) glow = times(l.glows, glow);
    if (l.metals && pressed) {
      const auto t = texel(*l.metals, h);
      metal *= t[2], rough *= t[1];
    }
    color = {std::clamp(color.x, 0.f, 1.f), std::clamp(color.y, 0.f, 1.f), std::clamp(color.z, 0.f, 1.f)};
    color = to_light(color), glow = to_light(glow);
    return {color * (1 - metal), color * metal + V3{1, 1, 1} * (.04f * (1 - metal)), glow, rough};
  }

  int shine(const Hit& h) const { return look(h).shine; }
  /// How much of what is seen of its glow it throws along a way that is not mirrored, or that something so rough mirrors.
  float throws(const Hit& h, float rough = 1) const {
    const float t = std::clamp((rough - .1f) / .3f, 0.f, 1.f);
    return 1 + (look(h).throws - 1) * t * t * (3 - 2 * t);
  }

  /// How likely `ask` gives the point of `h`, for each unit of its area.
  float asked(const Hit& h) const {
    const Body& b = in_.bodies[h.body];
    if (!(b.chance > 0) || h.cut) return 0;
    const auto& [i, j, k] = b.shape->triangles[h.triangle];
    const V3 n = cross(b.to_world.way(b.shape->points[j] - b.shape->points[i]), b.to_world.way(b.shape->points[k] - b.shape->points[i]));
    const float there = std::sqrt(dot(n, n)) / 2;
    return there > 0 ? b.chance * b.shape->area(h.triangle) / float(b.shape->areas.back()) / there : 0;
  }
  /// A point of what shines, by how much light it gives; nothing where nothing does.
  std::optional<std::pair<Hit, V3>> ask(Random& r) const {
    if (in_.shining.empty()) return std::nullopt;
    const double one = double(r());
    const auto at = std::ranges::lower_bound(in_.shining, one, {}, &std::pair<double, std::uint32_t>::first);
    const std::uint32_t body = at == in_.shining.end() ? in_.shining.back().second : at->second;
    const Body& b = in_.bodies[body];
    const auto& areas = b.shape->areas;
    const std::uint32_t t = std::uint32_t(std::min<std::ptrdiff_t>(std::ranges::upper_bound(areas, double(r()) * areas.back()) - areas.begin(), std::ptrdiff_t(areas.size()) - 1));
    const float s = std::sqrt(r()), u = r();
    const Hit h{0, body, t, s * (1 - u), s * u};
    const auto& [i, j, k] = b.shape->triangles[t];
    const V3 there = b.to_world.point(b.shape->points[i] * (1 - s) + b.shape->points[j] * h.b + b.shape->points[k] * h.c);
    if (b.cuts >= 0 && taken(b, there)) return std::nullopt;
    return std::pair{h, there};
  }
  float opacity(const Hit& h, V3 way) const {
    const Look& l = look(h);
    float out = l.opacity;
    if (h.cut) return out;
    if (l.alpha && l.pressed) out *= texel(*l.pressed, h)[3];
    if (l.holes && texel(*l.holes, h)[0] < l.cut) out = 0;
    if (l.through)
      if (const SurfaceAnswer* a = answer(h, way); a && a->known) out *= a->opacity;
    return out;
  }
  /// Where it is, and which side of it `way` meets.
  AnswerCells::Place place(const Hit& h, V3 way) const {
    AnswerCells::Place out = place(h, true);
    if (dot(out.n, way) > 0) out.n = out.n * -1.f, out.front = false;
    return out;
  }
  AnswerCells::Place place(const Hit& h, bool front) const {
    const Body& b = in_.bodies[h.body];
    const auto& [i, j, k] = b.shape->triangles[h.triangle];
    const V3 p = b.to_world.point(b.shape->points[i]), q = b.to_world.way(b.shape->points[j] - b.shape->points[i]), r = b.to_world.way(b.shape->points[k] - b.shape->points[i]);
    return {p + q * h.b + r * h.c, unit(cross(q, r)) * (front != (b.mirrored != b.inwards) ? 1.f : -1.f), front};
  }

 private:
  static V3 lit(const std::array<float, 3>& v) { return {v[0], v[1], v[2]}; }
  /// What its shader said about there, on the side where `way` comes from.
  const SurfaceAnswer* answer(const Hit& h, V3 way) const {
    const int worn = look(h).worn;
    if (worn < 0 || in_.worn[std::size_t(worn)].cells.empty()) return nullptr;
    return &in_.worn[std::size_t(worn)].cells.at(place(h, way));
  }
  const Look& look(const Hit& h) const { return in_.looks[in_.bodies[h.body].look]; }
  bool taken(const Body& b, V3 at, std::uint32_t but = kNone) const {
    return std::ranges::any_of(in_.cut_by[std::size_t(b.cuts)], [&](std::uint32_t c) { return c != but && in_.cutters[c].takes(at); });
  }
  /// Whether a place lies in a body, whole: the first of its skins that a ray meets from there is one that it leaves by.
  bool within(const std::vector<std::uint32_t>& whole, V3 at, V3 way) const {
    float first = Extent::kFar;
    bool leaves = false;
    for (const std::uint32_t k : whole) {
      const Body& b = in_.bodies[k];
      const V3 o = b.to_own.point(at), d = b.to_own.way(way);
      walk(b.shape->tree, o, d, first, [&](std::uint32_t from, std::uint32_t many, float left) {
        for (std::uint32_t i = from; i < from + many; ++i) {
          const Shape::Side& s = b.shape->sides[i];
          const V3 p = cross(d, s.ac);
          const float det = dot(s.ab, p), f = 1 / det;
          const V3 to = o - s.a;
          const float u = f * dot(to, p);
          if (!(u >= 0 && u <= 1)) continue;
          const V3 q = cross(to, s.ab);
          const float v = f * dot(d, q), t = f * dot(s.ac, q);
          if (!(v >= 0 && u + v <= 1 && t > 0 && t < left)) continue;
          first = left = t, leaves = (det < 0) != b.inwards;  // -det is the way times what is square to the triangle
        }
        return left;
      });
    }
    return leaves;
  }
  /// The cut faces of a body: where the ray leaves a Cutter and is in what that left of the body.
  void face(std::uint32_t id, V3 from, V3 way, Of of, Random& r, Hit& best, float& until) const {
    const Body& b = in_.bodies[id];
    for (const std::uint32_t c : in_.cut_by[std::size_t(b.cuts)]) {
      const auto at = in_.cutters[c].left(from, way);
      if (!at || !(at->first < until)) continue;
      const V3 there = from + way * at->first;
      if (taken(b, there, c) || !within(in_.wholes[std::size_t(b.whole)], there, way)) continue;
      const Look& look = in_.looks[b.look];
      if (look.open() && r() >= look.opacity) continue;
      best = Hit{at->first, id, 0, 0, 0, true, at->second}, until = at->first;
      if (of == Of::Way) return void(until = -1);
    }
  }
  std::array<float, 4> texel(const Pressed& p, const Hit& h) const {
    const Shape& s = *in_.bodies[h.body].shape;
    const auto& uv = s.uvs[std::size_t(p.set & 1)];
    if (uv.empty()) return {1, 1, 1, 1};
    const auto& [i, j, k] = s.triangles[h.triangle];
    const float a = 1 - h.b - h.c;
    return p.at(uv[i][0] * a + uv[j][0] * h.b + uv[k][0] * h.c, uv[i][1] * a + uv[j][1] * h.b + uv[k][1] * h.c);
  }
  const Instant& in_;
};

// -- what shaders say of the surfaces that wear them ------------------------------------------------------------------------

Gatherer::Spot Gatherer::spread(const Instant& in, std::uint32_t body, std::uint32_t k) const {
  const Shape& s = *in.bodies[body].shape;
  const auto part = [&](double by) { return (k + .5) * by - std::floor((k + .5) * by); };
  const auto at = std::ranges::upper_bound(s.areas, part(.8191725133961645) * (s.areas.empty() ? 0 : s.areas.back()));
  const float r = float(std::sqrt(part(.6710436067037893))), u = float(part(.5497004779019703));
  const Hit h{0, body, std::uint32_t(std::min<std::ptrdiff_t>(at - s.areas.begin(), std::ptrdiff_t(s.triangles.size()) - 1)), r * (1 - u), r * u};
  const double side = k * .6180339887498949 + body * .7548776662466927;
  return {h, side - std::floor(side) < .5 || closed_.at(&s)};
}

/// Whether its triangles close round something: then the ways that they face, by their areas, make nothing together.
bool closes(const Shape& s) {
  std::array<double, 3> sum{};
  double all = 0;
  for (const auto& [i, j, k] : s.triangles) {
    const V3 n = cross(s.points[j] - s.points[i], s.points[k] - s.points[i]);
    sum[0] += double(n.x), sum[1] += double(n.y), sum[2] += double(n.z), all += double(std::sqrt(dot(n, n)));
  }
  return std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]) < 1e-3 * all;
}

std::vector<std::uint32_t> Gatherer::wearing(const Instant& in) {
  std::vector<std::uint32_t> out;
  std::vector<std::pair<Shape*, bool>> fresh;
  for (std::uint32_t i = 0; i < in.bodies.size(); ++i) {
    Shape* const s = in.bodies[i].shape;
    if (in.looks[in.bodies[i].look].worn < 0 || s->triangles.empty()) continue;
    out.push_back(i);
    if (closed_.try_emplace(s).second) fresh.push_back({s, false});
  }
  each(fresh.size(), threads_, [&](std::size_t k) { fresh[k].first->measure(), fresh[k].second = closes(*fresh[k].first); });
  for (const auto& [s, closed] : fresh) closed_[s] = closed;
  return out;
}

SurfacePoint Gatherer::point(const Instant& in, const Spot& s, float wide) const {
  const Hit& h = s.hit;
  const Body& b = in.bodies[h.body];
  const Shape& shape = *b.shape;
  const NodePrep& p = e_.nodes[b.node];
  const auto& at = shape.triangles[h.triangle];
  const std::array<float, 3> w{1 - h.b - h.c, h.b, h.c};
  const V3 own = shape.points[at[0]] * w[0] + shape.points[at[1]] * w[1] + shape.points[at[2]] * w[2];
  const V3 e = b.to_world.way(shape.points[at[1]] - shape.points[at[0]]), f = b.to_world.way(shape.points[at[2]] - shape.points[at[0]]);
  const auto [x, n, front] = Tracer(in).place(h, s.front);
  const V3 all = b.to_world.way(shape.box.hi - shape.box.lo);
  const float size = std::sqrt(dot(all, all));
  // Nothing of where the camera stands: what it sends on is the same whoever films it.
  SurfacePoint out;
  out.front = front, out.frame = std::max(std::min(kAskFrame, size), 1e-6f);
  wide = std::max(std::min(wide, .5f * size), out.frame / 1080);
  const V3 one = unit(e) * wide, two = cross(n, unit(e)) * wide;
  const auto three = [](V3 v) { return std::array{v.x, v.y, v.z}; };
  out.position = {float(double(x.x) + origin_[0]), float(double(x.y) + origin_[1]), float(double(x.z) + origin_[2])};
  out.x = three(one), out.y = three(two), out.normal = three(n);
  out.own = three(own), out.own_x = three(b.to_own.way(one)), out.own_y = three(b.to_own.way(two));
  const Look& look = in.looks[b.look];
  out.base = three(look.color);
  // How far each way goes along the triangle's two sides, by which what its corners have changes along it.
  const float ee = dot(e, e), ef = dot(e, f), ff = dot(f, f), square = ee * ff - ef * ef;
  const auto along = [&](V3 v) {
    const float a = dot(v, e), c = dot(v, f);
    return square > 0 ? std::array{(ff * a - ef * c) / square, (ee * c - ef * a) / square} : std::array{0.f, 0.f};
  };
  const auto go = std::array{along(one), along(two)};
  // And so how much more each corner counts for there.
  const std::array<std::array<float, 3>, 2> by{{{-go[0][0] - go[0][1], go[0][0], go[0][1]}, {-go[1][0] - go[1][1], go[1][0], go[1][1]}}};
  const auto pair = [&](auto&& corner, std::array<float, 2>& to, std::array<float, 2>& to_x, std::array<float, 2>& to_y) {
    for (std::size_t c = 0; c < 2; ++c) {
      const float p0 = corner(at[0], c), p1 = corner(at[1], c), p2 = corner(at[2], c);
      to[c] = p0 * w[0] + p1 * w[1] + p2 * w[2];
      to_x[c] = (p1 - p0) * go[0][0] + (p2 - p0) * go[0][1], to_y[c] = (p1 - p0) * go[1][0] + (p2 - p0) * go[1][1];
    }
  };
  if (p.surface) {
    const std::uint32_t across = std::clamp(p.kernel.u_samples, 2u, kGrid), down = std::clamp(p.kernel.v_samples, 2u, kGrid);
    pair([&](std::uint32_t i, std::size_t c) { return c ? float(i / across) / float(down - 1) : float(i % across) / float(across - 1); }, out.uv, out.uv_x, out.uv_y);
    return out;
  }
  const S::MeshData& mesh = *p.mesh;
  const std::size_t corners = shape.points.size();
  const auto uvs = [&](const auto* v, auto&... to) {
    if (v && v->size() == 2 * corners) pair([&](std::uint32_t i, std::size_t c) { return float((*v)[2 * i + std::uint32_t(c)]); }, to...);
  };
  uvs(mesh.uvs(), out.uv, out.uv_x, out.uv_y), uvs(mesh.uvs2(), out.uv2, out.uv2_x, out.uv2_y);
  if (const auto* c = mesh.colors(); c && corners && c->size() >= 3 * corners) {
    const std::uint32_t parts = c->size() >= 4 * corners ? 4 : 3;
    out.color[3] = parts == 4 ? 0 : 1;
    for (std::uint32_t k = 0; k < parts; ++k)
      for (std::size_t i = 0; i < 3; ++i) {
        const float there = float((*c)[at[i] * parts + k]);
        out.color[k] += w[i] * there, out.color_x[k] += by[0][i] * there, out.color_y[k] += by[1][i] * there;
      }
  }
  if (const auto* v = mesh.values(); v && v->size() == corners)
    for (std::size_t i = 0; i < 3; ++i) {
      const float there = float((*v)[at[i]]);
      out.value += w[i] * there, out.value_x += by[0][i] * there, out.value_y += by[1][i] * there;
    }
  return out;
}

std::vector<SurfaceAnswer> Gatherer::answers(const Instant& in, std::span<const Spot> spots, std::span<const float> wide, std::uint64_t keep) {
  struct Part {
    std::shared_ptr<const SurfaceAnswers::Call> call;
    std::size_t from = 0, count = 0;
  };
  std::map<std::uint32_t, std::shared_ptr<const SurfaceAnswers::Call>> copies;  // by look, with the copy's own numbers
  std::vector<SurfaceAnswer> out;
  while (out.size() < spots.size() && left_ > keep) {
    const std::size_t from = out.size();
    std::size_t to = from;
    std::uint64_t take = 0;
    for (; to < spots.size() && to < from + kAskMost && (to < from + kAskFew || take < left_ / kAskWave); ++to) {
      const auto at = dearest_.find(in.bodies[spots[to].hit.body].node);
      take += at == dearest_.end() ? kAskGuess : at->second;
    }
    out.resize(to);
    std::vector<SurfacePoint> points(to - from);
    std::vector<Part> parts;
    for (std::size_t i = from; i < to; ++i) {
      points[i - from] = point(in, spots[i], wide[i]);
      const std::uint32_t l = in.bodies[spots[i].hit.body].look;
      const Worn& worn = in.worn[std::size_t(in.looks[l].worn)];
      std::shared_ptr<const SurfaceAnswers::Call> call = worn.call;
      if (const auto& own = in.looks[l].own) {
        const auto [at, fresh] = copies.try_emplace(l);
        if (fresh) at->second = worn.call->with(*own);
        call = at->second;
      }
      if (!parts.empty() && parts.back().call == call && parts.back().count < kAskMost / 16) ++parts.back().count;
      else parts.push_back({call, i, 1});
    }
    // A thread is begun for what takes longer than to begin one.
    each(parts.size(), unsigned(std::min<std::uint64_t>(threads_, 1 + take / kAskThread)), [&](std::size_t k) {
      const Part& p = parts[k];
      if (p.call) p.call->at(std::span(points).subspan(p.from - from, p.count), std::span(out).subspan(p.from, p.count));
    });
    for (std::size_t i = from; i < to; ++i) {
      const std::uint32_t node = in.bodies[spots[i].hit.body].node;
      if (stood_for(node)) out[i].glow = {};
      left_ -= std::min(left_, out[i].steps), steps_ += out[i].steps;
      std::uint64_t& most = dearest_[node];
      most = std::max(most, out[i].steps);
    }
  }
  asked_ += out.size();
  return out;
}

void Gatherer::ask(Instant& in, std::span<const Eye> eyes) {
  if (in.worn.empty()) return;
  const Tracer tracer(in);
  std::vector<Spot> met(kAskRays * kAskDeep);
  each(kAskRays / 64, threads_, [&](std::size_t part) {
    for (std::size_t i = part * 64; i < (part + 1) * 64; ++i) {
      Random r(0xa5c0 + i);
      const Eye& eye = eyes[i % eyes.size()];
      const double fx = double(i) * .7548776662466927, fy = double(i) * .5698402909980532;
      const V3 aside = eye.across * (float(fx - std::floor(fx)) - .5f) + eye.down * (float(fy - std::floor(fy)) - .5f);
      V3 way = unit(eye.lens ? eye.ahead + aside : eye.ahead), o = eye.lens ? eye.from : eye.from + aside;
      for (std::uint32_t k = 0; k < kAskDeep; ++k) {
        const Hit h = tracer.meet(o, way, Extent::kFar, k ? Tracer::Of::Back : Tracer::Of::Seen, r);
        if (!h.any()) break;
        if (!h.cut && in.looks[in.bodies[h.body].look].worn >= 0) met[i * kAskDeep + k] = {h, tracer.place(h, way).front};
        const V3 n = tracer.normal(h, way), x = o + way * h.t;
        V3 to;
        do to = {2 * r() - 1, 2 * r() - 1, 2 * r() - 1};
        while (dot(to, to) > 1 || !(dot(to, to) > 1e-6f));
        o = x + n * (2e-5f + 5e-6f * std::max({std::fabs(x.x), std::fabs(x.y), std::fabs(x.z)})), way = unit(n + unit(to) * .999f);
      }
    }
  });
  std::erase_if(met, [](const Spot& s) { return !s.hit.any(); });
  const std::vector<std::uint32_t> all = wearing(in);
  for (std::uint32_t k = 0; k < kAskSpread && !all.empty(); ++k)
    met.push_back(all.size() > kAskSpread ? spread(in, all[std::size_t(k) * all.size() / kAskSpread], 0) : spread(in, all[k % all.size()], k / std::uint32_t(all.size())));

  struct Asked {
    std::vector<Spot> spots;
    std::vector<AnswerCells::Place> places;
  };
  std::vector<Asked> of(in.worn.size());
  const auto put = [&](const Spot& s) {
    Asked& a = of[std::size_t(in.looks[in.bodies[s.hit.body].look].worn)];
    const AnswerCells::Place p = tracer.place(s.hit, s.front);
    if (finite(p.x) && finite(p.n)) a.spots.push_back(s), a.places.push_back(p);
  };
  for (const Spot& s : met) put(s);
  for (const std::uint32_t i : all)  // and of what neither met, a few
    if (of[std::size_t(in.looks[in.bodies[i].look].worn)].places.empty())
      for (std::uint32_t k = 0; k < kAskLeast; ++k) put(spread(in, i, k));
  // What a point of each costs, where that isn't known: one of them tells.
  std::vector<Spot> spots;
  std::vector<float> wide;
  std::vector<std::size_t> whose;
  for (std::size_t w = 0; w < of.size(); ++w)
    if (!cost_.contains(in.worn[w].node) && !of[w].spots.empty()) spots.push_back(of[w].spots[of[w].spots.size() / 2]), wide.push_back(0), whose.push_back(w);
  {
    const auto said = answers(in, spots, wide);
    for (std::size_t i = 0; i < said.size(); ++i) cost_[in.worn[whose[i]].node] = double(said[i].steps);
  }
  spots.clear(), wide.clear(), whose.clear();
  const double may = double(left_ / kAskShare);
  std::vector<AnswerCells::Place> places;
  for (std::size_t w = 0; w < of.size(); ++w) {
    if (of[w].spots.empty() || !left_) continue;
    AnswerCells& cells = in.worn[w].cells;
    const double share = double(of[w].spots.size()) / double(met.size()), many = std::min(kAskCells * share, may * share / std::max(cost_[in.worn[w].node], 1.));
    cells.divide(of[w].places, std::max<std::size_t>(std::size_t(many), kAskLeast));
    for (const AnswerCells::Cell& c : cells.cells) spots.push_back(of[w].spots[c.place]), places.push_back(of[w].places[c.place]), wide.push_back(c.wide), whose.push_back(w);
  }
  auto said = answers(in, spots, wide);
  // With no steps left a place keeps what was said about there before.
  const auto before = [&](std::size_t w) {
    const auto at = said_.find(in.worn[w].node);
    return at != said_.end() ? &at->second : nullptr;
  };
  for (std::size_t i = said.size(); i < spots.size(); ++i) {
    const AnswerCells* had = before(whose[i]);
    said.push_back(had ? had->at(places[i]) : SurfaceAnswer{}), said.back().steps = 0;
  }
  for (std::size_t w = 0; w < of.size(); ++w)
    if (const AnswerCells* had = before(w); had && in.worn[w].cells.cells.empty()) in.worn[w].cells = *had;
  std::vector<double> steps(of.size(), 0);
  for (std::size_t i = 0; i < said.size(); ++i) in.worn[whose[i]].cells.answers.push_back(said[i]), steps[whose[i]] += double(said[i].steps);
  for (std::size_t w = 0; w < of.size(); ++w) {
    Worn& worn = in.worn[w];
    if (worn.cells.empty()) continue;
    if (steps[w] > 0) cost_[worn.node] = steps[w] / double(worn.cells.answers.size());
    said_[worn.node] = worn.cells;
    V3 glow;
    bool through = false;
    for (const SurfaceAnswer& a : worn.cells.answers) {
      if (!a.known) continue;
      glow = glow + V3{a.glow[0], a.glow[1], a.glow[2]} * (1 / float(worn.cells.answers.size()));
      through = through || a.opacity < .999f;
    }
    strong_[worn.node] = std::max(strong_[worn.node], luminance(glow));
    for (Look& l : in.looks)
      if (l.worn == int(w)) l.glow = glow, l.through = through;
  }
}

bool Gatherer::shader_shines(Instant& in, std::uint32_t turn) {
  std::map<int, std::vector<std::uint32_t>> of;  // the bodies that wear each
  for (const std::uint32_t i : wearing(in))
    if (const Look& l = in.looks[in.bodies[i].look]; l.throws > 0) of[l.worn].push_back(i);
  std::vector<Spot> spots;
  for (const auto& [w, bodies] : of) {
    // Over all of them, at other places and on other copies each time.
    const double part = turn * .6180339887498949;
    for (std::uint32_t k = 0; k < kAskShines; ++k) {
      const std::size_t at = bodies.size() > kAskShines ? std::size_t((k + part - std::floor(part)) * double(bodies.size()) / kAskShines) : k % bodies.size();
      spots.push_back(spread(in, bodies[std::min(at, bodies.size() - 1)], turn * kAskShines + k));
    }
    // What gives light by a number that its row has gives most where that is the least or the most.
    std::map<std::pair<std::uint32_t, std::size_t>, std::array<std::pair<double, std::uint32_t>, 2>> ends;
    for (const std::uint32_t i : bodies)
      if (const auto& own = in.looks[in.bodies[i].look].own)
        for (const auto& [node, v] : *own)
          for (std::size_t c = 0; c < v.size(); ++c) {
            const auto [at, fresh] = ends.try_emplace({node, c}, std::array{std::pair{v[c], i}, std::pair{v[c], i}});
            if (v[c] < at->second[0].first) at->second[0] = {v[c], i};
            if (v[c] > at->second[1].first) at->second[1] = {v[c], i};
          }
    std::set<std::uint32_t> most;
    for (const auto& [_, both] : ends)
      if (both[0].first < both[1].first) most.insert({both[0].second, both[1].second});
    for (const std::uint32_t i : most)
      for (std::uint32_t k = 0; k < kAskEnds; ++k) spots.push_back(spread(in, i, turn * kAskEnds + k));
  }
  // Half of the steps are for what is measured then.
  const auto said = answers(in, spots, std::vector<float>(spots.size(), 0), kAskSteps / 2);
  return std::ranges::any_of(said, [](const SurfaceAnswer& a) { return a.known && std::ranges::max(a.glow) > 0; });
}

/// Points that the camera sees, and what comes to them.
struct Seen {
  std::vector<V3> x, n, matte, mirror;
  std::vector<float> open, exposure, scale;  // `scale`: how large a thing there has to be to look so large
  std::vector<V3> sent;     // by point, then light
  std::vector<float> free;  // by point, then ray: how far it went before it met something
  std::vector<V3> ways;     // and which way
  std::vector<V3> toward;   // the normal, less what of the light's ways is shut, by which way it lies: the normal where all is open
  std::size_t size() const { return x.size(); }
  void add(const Seen& s) {
    const auto put = [](auto& to, const auto& from) { to.insert(to.end(), from.begin(), from.end()); };
    put(x, s.x), put(n, s.n), put(matte, s.matte), put(mirror, s.mirror), put(open, s.open), put(exposure, s.exposure), put(scale, s.scale), put(sent, s.sent), put(free, s.free), put(ways, s.ways), put(toward, s.toward);
  }
  /// How open each is where what stands nearer than `near` darkens (shaders/sky/around.slang leaves).
  void open_by(float near) {
    const std::size_t rays = size() ? free.size() / size() : 0;
    for (std::size_t i = 0; i < size(); ++i) {
      float shut = 0;
      V3 by{0, 0, 0};
      for (std::size_t k = i * rays; k < (i + 1) * rays; ++k)
        if (free[k] < near) shut += 1 - free[k] / (2 * near), by = by + ways[k] * (1 - free[k] / (2 * near));
      open[i] = 1 - shut / float(rays), toward[i] = n[i] - by * (1.5f / float(rays));
    }
  }
  /// No more than `most` of them, evenly.
  void thin(std::size_t most) {
    const std::size_t step = (size() + most - 1) / most, lights = size() ? sent.size() / size() : 0, rays = size() ? free.size() / size() : 0;
    if (step < 2) return;
    Seen out;
    for (std::size_t i = 0; i < size(); i += step) {
      out.x.push_back(x[i]), out.n.push_back(n[i]), out.matte.push_back(matte[i]), out.mirror.push_back(mirror[i]), out.open.push_back(open[i]), out.toward.push_back(toward[i]), out.exposure.push_back(exposure[i]), out.scale.push_back(scale[i]);
      out.free.insert(out.free.end(), free.begin() + std::ptrdiff_t(i * rays), free.begin() + std::ptrdiff_t((i + 1) * rays));
      out.ways.insert(out.ways.end(), ways.begin() + std::ptrdiff_t(i * rays), ways.begin() + std::ptrdiff_t((i + 1) * rays));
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
  std::vector<V3> ways(std::size_t(points) * rays);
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
      p = {true, from + way * seen.t, tracer.normal(seen, way), tracer.matter(seen, way)};
      V3* e = &sent[std::size_t(i) * lights];
      const auto off = [](V3 at) { return 2e-5f + 5e-6f * std::max({std::fabs(at.x), std::fabs(at.y), std::fabs(at.z)}); };
      const auto evenly_about = [](V3 n, float u, float v) {  // by the cosine
        const float z = 2 * u - 1, a = 2 * std::numbers::pi_v<float> * v, s = std::sqrt(std::max(0.f, 1 - z * z));
        return unit(n + V3{s * std::cos(a), s * std::sin(a), z} * .9999f);
      };
      const auto turned = [&](V3 n) {
        const float u = r();
        return evenly_about(n, u, r());
      };
      // What a lamp gives a place, by which one that sends all of it on evenly is lit: how much, from where, and how far that is.
      const auto given = [&](const Lamp& lamp, V3 o, V3 n) {
        V3 to = lamp.way;
        float far = Extent::kFar, much = 0;
        if (lamp.sun) much = std::max(0.f, dot(n, to)) * std::numbers::inv_pi_v<float>;
        else if (lamp.radius >= 0) {  // of one lumen: a quarter of 1 / pi every way, but for its cone
          const V3 middle = lamp.at - o;
          const float square = std::max(dot(middle, middle), std::max(lamp.radius * lamp.radius, 1e-12f)), cosine = dot(unit(middle) * -1.f, lamp.way);
          V3 side{2 * r() - 1, 2 * r() - 1, 2 * r() - 1};
          side = side - middle * (dot(side, middle) / square);
          const V3 q = middle + unit(side) * (lamp.radius * std::sqrt(r()));
          far = std::sqrt(dot(q, q)), to = q * (1 / far);
          much = std::max(0.f, dot(n, to)) * float(lamp.cone.at(double(cosine))) / (4 * square) * std::numbers::inv_pi_v<float> * std::numbers::inv_pi_v<float>;
        } else {  // of one lumen: the light it gives is 1 / (pi area), over its sides
          const V3 q = lamp.at + lamp.x * (2 * r() - 1) + lamp.y * (2 * r() - 1) - o;
          far = std::sqrt(dot(q, q)), to = q * (1 / far);
          float goes = -dot(lamp.way, to);
          if (lamp.two_sided) goes = std::fabs(goes) / 2;
          much = std::max(0.f, dot(n, to)) * std::max(0.f, goes) / (far * far) * std::numbers::inv_pi_v<float> * std::numbers::inv_pi_v<float>;
        }
        return std::tuple{much, to, far};
      };
      const double at_u = double(r()), at_v = double(r());
      for (std::uint32_t k = 0; k < rays; ++k) {
        V3 n = p.n, o = p.x + n * off(p.x), left{1, 1, 1};
        // The first ways of a point lie evenly among each other: how open it is, and which way, is told by these few.
        const float u = float(at_u + k * .7548776662466927), v = float(at_v + k * .5698402909980532);
        V3 way = evenly_about(n, u - std::floor(u), v - std::floor(v));
        bool mirrored = false;  // the way is one that a metal mirrors
        float dull = 1;         // how rough that metal is
        for (int bounce = 0; bounce < 16; ++bounce) {
          const V3 v = way;
          // Of what shines a point is asked for by its power, and the way that light comes from finds some too: each counts by how
          // likely it was to find the point, against both.
          const auto shone = [&](const Hit& hit, V3 along, V3 light) {
            V3& to = e[tracer.shine(hit) < 0 ? L + 3 : L + 5 + std::size_t(tracer.shine(hit))];
            to = to + light * tracer.matter(hit, along).glow * tracer.throws(hit, mirrored ? dull : 1);
          };
          if (const auto from = mirrored ? std::nullopt : tracer.ask(r)) {
            const V3 q = from->second - o;
            const float square = dot(q, q), far = std::sqrt(square);
            const V3 to = q * (1 / far);
            const float mine = dot(n, to), its = std::fabs(dot(tracer.normal(from->first, to), to));
            if (mine > 0 && its > 1e-6f && square > 0) {
              const float asked = tracer.asked(from->first) * square / its, found = mine * std::numbers::inv_pi_v<float>;
              const float light = tracer.opacity(from->first, to) * found / (asked + found);
              if (light > 0 && !tracer.meet(o, to, far * .9999f, Tracer::Of::Way, r).any()) shone(from->first, to, left * light);
            }
          }
          const float facing = dot(n, v);
          const auto met = [&](const Hit& hit, float far) {
            const float its = std::fabs(dot(tracer.normal(hit, v), v)), asked = tracer.asked(hit) * far * far / std::max(its, 1e-6f), found = facing * std::numbers::inv_pi_v<float>;
            shone(hit, v, mirrored ? left : left * (found / (asked + found)));
          };
          float went = 0;
          Hit h = tracer.meet(o, v, Extent::kFar, Tracer::Of::Back, r);
          for (int through = 0; h.any() && tracer.passed(h) && through < 64; ++through) {
            met(h, went + h.t);
            const float on = h.t + off(o + v * h.t);
            o = o + v * on, went += on;
            h = tracer.meet(o, v, Extent::kFar, Tracer::Of::Back, r);
          }
          if (bounce == 0) free[std::size_t(i) * rays + k] = h.any() ? went + h.t : Extent::kFar, ways[std::size_t(i) * rays + k] = v;
          if (!h.any()) {
            e[L + 4] = e[L + 4] + left;
            if (bounce && v.z < 0) e[L + 2] = e[L + 2] + left;
            else if (bounce) e[L] = e[L] + left * v.z, e[L + 1] = e[L + 1] + left * (1 - v.z);
            break;
          }
          const Matter m = tracer.matter(h, v);
          met(h, went + h.t);
          n = tracer.normal(h, v), o = o + v * h.t, o = o + n * off(o);
          // Of what it sends on, a metal's part goes about the way that it mirrors: of a lamp's light as if it were no smoother than
          // kDullest, or few would ever meet the bright spots that a polished one throws.
          const float matte = luminance(m.matte), mirror = luminance(m.mirror) - .04f, share = mirror > .02f ? mirror / (matte + mirror) : 0;
          const V3 evenly = share > 0 ? m.matte * .96f : m.matte * .96f + m.mirror;
          for (std::size_t l = 0; l < L; ++l) {
            const Lamp& lamp = in.lamps[l];
            if (!lamp.lit || !tracer.lights(lamp.node, h)) continue;
            const auto [much, to, far] = given(lamp, o, n);
            if (!(much > 0)) continue;
            V3 on = evenly;
            if (share > 0) {
              const float wide = std::max(m.rough * m.rough, kDullest), square = wide * wide, up = std::max(dot(n, to), 1e-3f), out = std::max(-dot(n, v), 1e-3f), z = dot(n, unit(to - v));
              const float round = z * z * (square - 1) + 1, seen = .5f / (up * std::sqrt(out * out * (1 - square) + square) + out * std::sqrt(up * up * (1 - square) + square));
              on = on + m.mirror * (square / (round * round) * seen);
            }
            if (!tracer.meet(o, to, far * .9999f, Tracer::Of::Way, r, lamp.node).any()) e[l] = e[l] + left * on * much;
          }
          mirrored = share > 0 && r() < share;
          if (mirrored) {
            left = left * m.mirror * (1 / share), dull = m.rough;
            const float wide = m.rough * m.rough, u = r(), z = std::sqrt((1 - u) / (1 + (wide * wide - 1) * u)), s = std::sqrt(std::max(0.f, 1 - z * z)), a = 2 * std::numbers::pi_v<float> * r();
            const V3 side = unit(cross(n, std::fabs(n.x) < .7f ? V3{1, 0, 0} : V3{0, 1, 0})), other = cross(n, side), half = n * z + side * (s * std::cos(a)) + other * (s * std::sin(a));
            way = v - half * (2 * dot(v, half));
            if (!(dot(way, n) > 0)) break;
          } else {
            left = left * evenly * (1 / (1 - share)), way = turned(n);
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
    out.x.push_back(got[i].x), out.n.push_back(got[i].n), out.matte.push_back(got[i].is.matte), out.mirror.push_back(got[i].is.mirror), out.open.push_back(1), out.toward.push_back(got[i].n), out.exposure.push_back(eye.exposure);
    const V3 off = got[i].x - eye.from;
    out.scale.push_back(eye.lens ? std::sqrt(dot(off, off) * dot(eye.down, eye.down)) : std::sqrt(dot(eye.down, eye.down)));
    out.free.insert(out.free.end(), free.begin() + std::ptrdiff_t(i * rays), free.begin() + std::ptrdiff_t((i + 1) * rays));
    out.ways.insert(out.ways.end(), ways.begin() + std::ptrdiff_t(i * rays), ways.begin() + std::ptrdiff_t((i + 1) * rays));
    out.sent.insert(out.sent.end(), sent.begin() + std::ptrdiff_t(i * lights), sent.begin() + std::ptrdiff_t((i + 1) * lights));
  }
  return out;
}

// -- the places -------------------------------------------------------------------------------------------------------------

/// What of the light a hollow keeps, by how open it is and by the surface's own colour (shaders/view3d/lamps_of.slang openByBounces).
float lifted(float open, float color) { return open / (1 - .9f * std::clamp(color, 0.f, 1.f) * (1 - open)); }
/// By what each of a place's numbers counts at a surface, in one colour (package.fbs SentLight).
std::array<float, kNumbers> counts(V3 toward, float open, float color) {
  const float a = lifted(open, color), deep = std::min(open / ir::kSentDeep, 1.f), by = deep * a / std::max(open, 1e-4f);
  return {deep, by * toward.x, by * toward.y, by * toward.z, deep * (a - 1)};
}

using Numbers = std::vector<SentLight::Place>;  // by light, then place

float shown(float light);
struct Places {
  std::vector<V3> at;
  std::vector<float> reach;  // how far each reaches
  std::vector<float> seen;  // by two of them: how much of the way between what lies about each is free

  /// Finds `seen`, of the points that they were made of.
  void look(const Tracer& tracer, const std::vector<V3>& x, const std::vector<V3>& n) {
    const std::size_t K = at.size();
    std::vector<std::vector<std::uint32_t>> of(K);
    const std::size_t step = std::max<std::size_t>(1, x.size() / 2048);
    for (std::uint32_t i = 0; i < x.size(); i += std::uint32_t(step)) {
      std::size_t best = 0;
      float least = Extent::kFar;
      for (std::size_t k = 0; k < K; ++k)
        if (const V3 d = x[i] - at[k]; dot(d, d) < least) least = dot(d, d), best = k;
      of[best].push_back(i);
    }
    seen.assign(K * K, 0);
    Random r(5);
    constexpr int kWays = 8;
    for (std::size_t a = 0; a < K; ++a)
      for (std::size_t b = 0; b < a; ++b) {
        if (of[a].empty() || of[b].empty()) continue;
        int free = 0;
        for (int w = 0; w < kWays; ++w) {
          const auto one = [&](const std::vector<std::uint32_t>& from, std::size_t of_) {
            const std::uint32_t i = from[std::size_t(r() * float(from.size()))];
            return x[i] + n[i] * (.02f * reach[of_]);
          };
          const V3 p = one(of[a], a), q = one(of[b], b) - p;
          const float far = std::sqrt(dot(q, q));
          free += !(far > 0) || !tracer.meet(p, q * (1 / far), far * .999f, Tracer::Of::Way, r).any();
        }
        seen[a * K + b] = seen[b * K + a] = float(free) / kWays;
      }
  }

  /// How much of the light at `x` is each place's (shaders/view3d/lamps_of.slang sentBack); together 1.
  void weigh(V3 x, std::span<float> out) const {
    float all = 0;
    for (std::size_t k = 0; k < at.size(); ++k) {
      const V3 d = at[k] - x;
      const float p = 1 / (kFar * kFar * reach[k] * reach[k]), t = std::max(1 - dot(d, d) * p, 0.f);
      all += out[k] = p * t * t * t;
    }
    if (all > 0) {
      for (float& w : out) w /= all;
      return;
    }
    // Beyond them all, where no camera looked when they were made.
    for (std::size_t k = 0; k < at.size(); ++k) {
      const V3 d = at[k] - x;
      const float p = 1 / (kFar * kFar * reach[k] * reach[k]), t = 1 / (1 + dot(d, d) * p);
      all += out[k] = p * (t * t) * (t * t);
    }
    for (float& w : out) w /= all;
  }

  /// `n` places among the points: far from each other to begin with, then each in the middle of the points it is the nearest of.
  /// Points whose light shows alike lie nearer to each other than their places do, so that a dark room beside a bright one has
  /// places of its own: `tones`, by point, is what it shows as, 0 to 1.
  static Places among(const Seen& seen, const std::vector<float>& tones, std::size_t n, unsigned threads) {
    const std::vector<V3>& points = seen.x;
    Places out;
    const std::size_t step = std::max<std::size_t>(1, points.size() / 4096);
    std::vector<V3> p;
    std::vector<float> fine, tone;  // 1 / scale^2
    for (std::size_t i = 0; i < points.size(); i += step) p.push_back(points[i]), fine.push_back(1 / std::max(seen.scale[i] * seen.scale[i], 1e-12f)), tone.push_back(tones[i]);
    std::vector<float> its;  // by place, its tone
    n = std::min(n, p.size());
    Random r(2);
    std::vector<float> far(p.size(), Extent::kFar);
    const std::size_t first = std::size_t(r() * float(p.size() - 1));
    out.at.push_back(p[first]), its.push_back(tone[first]);
    const auto apart = [&](std::size_t i, std::size_t k) {  // in the picture's own size, squared
      const V3 d = p[i] - out.at[k];
      const float t = kTone * (tone[i] - its[k]);
      return dot(d, d) * fine[i] + t * t;
    };
    while (out.at.size() < n) {
      double all = 0;
      for (std::size_t i = 0; i < p.size(); ++i) {
        far[i] = std::min(far[i], apart(i, out.at.size() - 1)), all += double(far[i]);
      }
      if (!(all > 0)) break;
      double until = double(r()) * all;
      std::size_t i = 0;
      while (i + 1 < p.size() && (until -= double(far[i])) > 0) ++i;
      out.at.push_back(p[i]), its.push_back(tone[i]);
    }
    std::vector<std::uint32_t> of(p.size());
    const auto nearest = [&](std::size_t from, std::size_t to) {
      for (std::size_t i = from; i < to; ++i) {
        float best = Extent::kFar;
        for (std::uint32_t k = 0; k < out.at.size(); ++k)
          if (const float d = apart(i, k); d < best) best = d, of[i] = k;
      }
    };
    for (int round = 0; round < 12; ++round) {
      each((p.size() + 255) / 256, threads, [&](std::size_t b) { nearest(b * 256, std::min(p.size(), (b + 1) * 256)); });
      std::vector<V3> sum(out.at.size());
      std::vector<float> many(out.at.size(), 0), tones_of(out.at.size(), 0), each_(out.at.size(), 0);
      for (std::size_t i = 0; i < p.size(); ++i) sum[of[i]] = sum[of[i]] + p[i] * fine[i], many[of[i]] += fine[i], tones_of[of[i]] += tone[i], ++each_[of[i]];
      for (std::size_t k = 0; k < out.at.size(); ++k)
        if (many[k] > 0) out.at[k] = sum[k] * (1 / many[k]), its[k] = tones_of[k] / each_[k];
    }
    std::vector<double> square(out.at.size(), 0), many(out.at.size(), 1e-30);
    for (std::size_t i = 0; i < p.size(); ++i) square[of[i]] += double(dot(p[i] - out.at[of[i]], p[i] - out.at[of[i]])), ++many[of[i]];
    for (std::size_t k = 0; k < out.at.size(); ++k) {
      float next = Extent::kFar;
      for (std::size_t j = 0; j < out.at.size(); ++j)
        if (const V3 d = out.at[j] - out.at[k]; j != k) next = std::min(next, dot(d, d));
      out.reach.push_back(std::max({float(std::sqrt(square[k] / many[k])), out.at.size() > 1 ? .35f * std::sqrt(next) : 0, 1e-4f}));
    }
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
          for (std::size_t x = 0; x < kNumbers; ++x) out[l * to.at.size() + j][c][x] += w[k] * numbers[l * K + k][c][x];
  }
  return out;
}

/// The numbers whose blend comes nearest to what seen points got, each point counting by what a difference there would show of
/// the light of `much` that `known` says; without that all alike. Where few points tell they are held towards `known`, else towards
/// the same few numbers for the whole scene.
class Fit {
 public:
  Fit(const Places& places, const Seen& seen, std::size_t lights, unsigned threads, const std::vector<V3>& much, const Numbers* known = nullptr)
      : places_(places), K_(places.at.size()), q_(kNumbers * K_), lights_(lights), threads_(threads), towards_(known ? *known : whole(seen, K_, lights)) {
    // The squares, a colour and a part of the points at a time: what is added up does not depend on how many threads do it. Of two
    // parts that are neighbours one has the even points and one the odd.
    each(3 * kParts, threads_, [&](std::size_t job) {
      const std::size_t c = job / kParts, part = job % kParts;
      std::vector<float>&a = squares_[job], &b = sums_[job];
      a.assign(q_ * q_, 0), b.assign(q_ * lights_, 0);
      std::vector<float> rest(lights_), row(q_), w(K_);
      const float eye = float(ir::kLightWeights[c]);
      for (std::size_t i = part; i < seen.size(); i += kParts) {
        const auto one = counts(seen.toward[i], seen.open[i], seen.matte[i][int(c)]);
        places.weigh(seen.x[i], w);
        for (std::size_t k = 0; k < K_; ++k) {
          float* v = &row[kNumbers * k];
          for (std::size_t x = 0; x < kNumbers; ++x) v[x] = w[k] * one[x];
        }
        float is = 0;
        for (std::size_t l = 0; l < lights_; ++l) {
          float said = 0;
          for (std::size_t k = 0; k < K_; ++k) {
            const auto& of = towards_[l * K_ + k][c];
            for (std::size_t x = 0; x < kNumbers; ++x) said += row[kNumbers * k + x] * of[x];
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
      if (!places_.seen.empty()) smooth(a, b, c);
      even_out(a, b, trace / double(q_), c, out);
    });
    return out;
  }

 private:
  static constexpr std::size_t kParts = 16;

  /// Holds places that see each other to numbers that are alike, the nearer the more, each by what a difference there shows.
  void smooth(std::vector<double>& a, std::vector<double>& b, std::size_t c) const {
    std::vector<double> much(K_);
    for (std::size_t k = 0; k < K_; ++k) much[k] = a[kNumbers * k * (q_ + 1)];
    for (std::size_t k = 0; k < K_; ++k)
      for (std::size_t j = 0; j < k; ++j) {
        const V3 d = places_.at[k] - places_.at[j];
        const double near = double(places_.reach[k] * places_.reach[j]) / double(dot(d, d) + 1e-12f), tie = kSmooth * double(places_.seen[k * K_ + j]) * std::min(near, 1.) * near * std::sqrt(much[k] * much[j]);
        if (!(tie > 0)) continue;
        for (std::size_t x = 0; x < kNumbers; ++x) {
          const std::size_t p = kNumbers * k + x, q = kNumbers * j + x;
          a[p * q_ + p] += tie, a[q * q_ + q] += tie, a[p * q_ + q] -= tie;
          for (std::size_t l = 0; l < lights_; ++l) {
            const double off = tie * double(towards_[l * K_ + k][c][x] - towards_[l * K_ + j][c][x]);
            b[p * lights_ + l] -= off, b[q * lights_ + l] += off;
          }
        }
      }
  }

  /// Solves a x = b for what is to be added to `out`, so that no place says of any way that less than nothing comes from there: a
  /// surface that mirrors reads ways that no point faced. Where the least squares say so of a light, by turns they and the
  /// nearest numbers that don't.
  void even_out(std::vector<double>& a, const std::vector<double>& b, double scale, std::size_t c, Numbers& out) const {
    std::vector<double> x = b, firmer = a;
    solve(a, x, q_, lights_);
    const Numbers from = out;
    const auto held = [&](const std::array<double, kNumbers>& v) {
      const double steep = std::sqrt(v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
      if (steep <= kSteep * std::max(v[0], 0.) && v[4] >= 0 && v[4] <= kSteep * v[0]) return v;
      const bool more = steep > kSteep * std::max(v[0], 0.);
      const double even = more ? std::max(0., (v[0] + kSteep * steep) / (1 + kSteep * kSteep)) : v[0], share = more && steep > 0 ? kSteep * even / steep : more ? 0 : 1;
      return std::array{even, v[1] * share, v[2] * share, v[3] * share, std::clamp(v[4], 0., kSteep * even)};
    };
    std::vector<std::size_t> wrong;
    for (std::size_t l = 0; l < lights_; ++l) {
      bool met = true;
      for (std::size_t k = 0; k < K_; ++k) {
        std::array<double, kNumbers> v;
        for (std::size_t j = 0; j < kNumbers; ++j) v[j] = double(out[l * K_ + k][c][j] += float(x[(kNumbers * k + j) * lights_ + l]));
        met = met && held(v) == v;
      }
      if (!met) wrong.push_back(l);
    }
    if (wrong.empty()) return;
    const std::size_t W = wrong.size(), N = q_ * W;
    const double firm = .03 * scale;
    for (std::size_t i = 0; i < q_; ++i) firmer[i * q_ + i] += firm;
    std::vector<double> z(N), u(N, 0), y(N);
    for (std::size_t i = 0; i < q_; ++i)
      for (std::size_t w = 0; w < W; ++w) z[i * W + w] = x[i * lights_ + wrong[w]];
    for (int turn = 0; turn < 24; ++turn) {
      for (std::size_t i = 0; i < q_; ++i)
        for (std::size_t w = 0; w < W; ++w) y[i * W + w] = b[i * lights_ + wrong[w]] + firm * (z[i * W + w] - u[i * W + w]);
      turn ? back(firmer, y, q_, W) : solve(firmer, y, q_, W);
      for (std::size_t w = 0; w < W; ++w)
        for (std::size_t k = 0; k < K_; ++k) {
          std::array<double, kNumbers> v;
          for (std::size_t j = 0; j < kNumbers; ++j) v[j] = double(from[wrong[w] * K_ + k][c][j]) + y[(kNumbers * k + j) * W + w] + u[(kNumbers * k + j) * W + w];
          const std::array<double, kNumbers> to = held(v);
          for (std::size_t j = 0; j < kNumbers; ++j) z[(kNumbers * k + j) * W + w] = to[j] - double(from[wrong[w] * K_ + k][c][j]), u[(kNumbers * k + j) * W + w] = v[j] - to[j];
        }
    }
    for (std::size_t w = 0; w < W; ++w)
      for (std::size_t k = 0; k < K_; ++k)
        for (std::size_t j = 0; j < kNumbers; ++j) out[wrong[w] * K_ + k][c][j] = from[wrong[w] * K_ + k][c][j] + float(z[(kNumbers * k + j) * W + w]);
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
          for (std::size_t x = 0; x < kNumbers; ++x) out[l * K + k][c][x] = float(b[x % 4 * lights + l]);
    }
    return out;
  }

  const Places& places_;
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
      const auto one = counts(seen.toward[i], seen.open[i], seen.matte[i][c]);
      for (std::size_t l = 0; l < lights; ++l) {
        is += seen.sent[i * lights + l][c] * much[l][c];
        if (much[l][c] == 0) continue;
        for (std::size_t k = 0; k < K; ++k) {
          const auto& f = numbers[l * K + k][std::size_t(c)];
          float here = 0;
          for (std::size_t x = 0; x < kNumbers; ++x) here += f[x] * one[x];
          said += much[l][c] * w[k] * here;
        }
      }
      const float part = float(ir::kLightWeights[std::size_t(c)]);
      const float shade = part * (seen.matte[i][c] + seen.mirror[i][c]);
      light[0] += shade * is, light[1] += shade * std::max(said, 0.f);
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
    if (const S::Surface* f = n.kind_as_Surface(); f && f->lights_others() > 0 && n.domain() != S::RadiometricDomain::DisplayReferred && n.properties())
      asked = asked || std::ranges::any_of(*n.properties(), [](const S::Property* p) { return p->id() == P::Emission; });
    if (const S::Light* l = n.kind_as_Light())
      asked = asked || (l->kind() == S::LightKind::Fill ? l->automatic() : (l->kind() == S::LightKind::Sky || l->kind() == S::LightKind::Environment) && l->casts_shadows());
  }
  return camera && asked;
}

bool may_want_sent_light(const S::ScenePackage& package) {
  if (wants_sent_light(package)) return true;
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  bool camera = false, wears = false;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const S::Surface* f = nodes->Get(i)->kind_as_Surface();
    camera = camera || nodes->Get(i)->kind_type() == S::NodeKind::Camera, wears = wears || (f && f->shader() != kNone && f->lights_others() > 0);
  }
  return camera && wears;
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
  Gatherer gather(package, *evaluator, threads, options.answers);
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
    gather.ask(m.in, eyes);
    gather.shine(m.in);
    took(times.asked);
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
  const auto told = [&] {
    times.answers = std::uint32_t(gather.asked()), times.steps = gather.asked_steps();
    if (options.times) *options.times = times;
  };
  if (options.answers && !wants_sent_light(*package.package()) && std::ranges::none_of(looks, [&](Moment& m) { return gather.shader_shines(m.in, std::uint32_t(&m - looks.data())); })) return told(), out;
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
  // How near things darken: a share of the way that light goes freely, which one hardly matters where how much is measured.
  {
    std::vector<float> met;
    for (const float t : all.free)
      if (t < Extent::kFar) met.push_back(t);
    if (!met.empty()) {
      std::ranges::nth_element(met, met.begin() + std::ptrdiff_t(met.size() / 2));
      const float middle = met[met.size() / 2];
      times.middle = middle;
      near = kNear * middle;
    }
    all.open_by(near);
    for (Moment& m : looks) m.seen.open_by(near);
    out.near = near;
  }
  std::vector<float> tones(all.size());
  for (std::size_t i = 0; i < all.size(); ++i) {
    V3 light{0, 0, 0};
    for (std::size_t l = 0; l < lights; ++l) light = light + all.sent[i * lights + l] * much[l];
    tones[i] = shown(luminance((all.matte[i] + all.mirror[i]) * light) * all.exposure[i]) / 255;
  }
  Places places;
  Numbers one;
  double lacked = 0;
  for (std::uint32_t n = 1; n <= options.most_places; n *= 4) {
    Places more = Places::among(all, tones, n, threads);
    if (n > 1) more.look(Tracer(looks[0].in), all.x, all.n);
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
        for (std::size_t x = 0; x < kNumbers; ++x) between[i][c][x] += (b.numbers[i][c][x] - a.numbers[i][c][x]) * share;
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
  out.reaches = places.reach;
  for (Moment& m : kept) out.frames.push_back(m.in.frame), out.numbers.insert(out.numbers.end(), m.numbers.begin(), m.numbers.end());
  // Where the numbers change, every frame says whether anything has moved since the one before.
  if (kept.size() > 1) {
    std::size_t before = gather.at(kept.front().in.frame).stamp;
    for (std::int64_t f = kept.front().in.frame + 1, from = f - 1; f <= kept.back().in.frame; ++f) {
      const std::size_t now = gather.at(f).stamp;
      if (now != before) from = f;
      else if (!out.rests.empty() && out.rests.back()[0] == from) out.rests.back()[1] = f;
      else out.rests.push_back({from, f});
      before = now;
    }
    took(times.gathered);
  }
  took(times.fitted);
  for (Moment& m : kept)
    if (options.check) {
      Seen closer = look_about(m.in, m.in.eye, 1u << 20, 4096, options.check, threads);
      closer.open_by(near);
      times.against.push_back(lacks(places, m.numbers, closer, much, 0, 1));
    }
  times.triangles = std::uint32_t(gather.triangles()), times.moments = std::uint32_t(kept.size());
  told();
  return out;
}

SentLight::Between SentLight::between(const FrameGrid& grid, std::int64_t time) const {
  const std::size_t next = std::size_t(std::ranges::upper_bound(frames, grid.frame_at(time)) - frames.begin()), one = next ? next - 1 : 0;
  if (!next || next == frames.size() || frames[next] - frames[one] < 2) return {one, one, 0};
  const std::int64_t from = grid.frame_start(frames[one]), to = grid.frame_start(frames[next]);
  // Of the time up to t, that in which nothing rests; the last frame of a rest is of it whole.
  double gone = double(time - from), all = double(to - from);
  for (auto r = std::ranges::lower_bound(rests, frames[one], {}, [](const auto& x) { return x[1]; }); r != rests.end() && (*r)[0] < frames[next]; ++r) {
    const std::int64_t a = std::max(from, grid.frame_start((*r)[0])), b = std::min(to, grid.frame_start((*r)[1] + 1));
    all -= double(b - a), gone -= double(std::clamp(time, a, b) - a);
  }
  if (!(all > 0) || !(gone > 0)) return {one, one, 0};
  return {one, next, gone / all};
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
  if (!s->reaches() || s->reaches()->size() != s->places()->size() || std::ranges::any_of(*s->reaches(), [](float r) { return !(r > 0) || !std::isfinite(r); }))
    return wrong("has not a reach for each place that is finite and above 0");
  out->reaches.assign(s->reaches()->begin(), s->reaches()->end());
  if (!(s->near() > 0) || !std::isfinite(s->near())) return wrong("has a nearness that is not finite and above 0");
  out->near = s->near();
  for (const S::SentLightKey* l : *s->lights()) {
    if (l->of() > S::SentLightOf::MAX || l->node() >= nodes) return wrong("is of a light that there is not");
    if (l->of() == S::SentLightOf::Lamp)
      if (const S::Light* of = package.package()->composition()->nodes()->Get(l->node())->kind_as_Light();
          !of || !ir::is_lamp(of->kind()))
        return wrong("is of a lamp that is none");
    if (l->of() == S::SentLightOf::Shine && !package.package()->composition()->nodes()->Get(l->node())->kind_as_Surface()) return wrong("is of what shines and is no surface");
    out->lights.push_back({SentLight::Of(l->of()), l->node()});
  }
  out->frames.assign(s->frames()->begin(), s->frames()->end());
  if (std::ranges::adjacent_find(out->frames, std::ranges::greater_equal{}) != out->frames.end()) return wrong("has moments that are not ascending");
  for (std::uint32_t k = 0; s->rests() && k + 1 < s->rests()->size(); k += 2) out->rests.push_back({s->rests()->Get(k), s->rests()->Get(k + 1)});
  if (s->rests() && (s->rests()->size() % 2 || std::ranges::any_of(out->rests, [](const auto& r) { return r[1] <= r[0]; }) ||
                     std::ranges::adjacent_find(out->rests, [](const auto& a, const auto& b) { return b[0] <= a[1]; }) != out->rests.end()))
    return wrong("has rests that are not stretches one after another");
  const auto* numbers = s->numbers()->index() < package.resources.size() ? flatbuffers::GetRoot<S::ColumnData>(package.resource(s->numbers()->index()).data()) : nullptr;
  const std::size_t n = out->frames.size() * out->lights.size() * out->places.size();
  if (!numbers || !numbers->singles() || numbers->singles()->size() != 3 * kNumbers * n) return wrong("has not fifteen numbers for each moment, light and place");
  out->numbers.resize(n);
  std::memcpy(out->numbers.data(), numbers->singles()->data(), 3 * kNumbers * n * sizeof(float));
  return out;
}

}  // namespace palladion::eval
