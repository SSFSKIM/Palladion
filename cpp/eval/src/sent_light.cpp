#include "palladion/eval/sent_light_kept.h"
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
#include <mutex>
#include <numbers>
#include <numeric>
#include <set>
#include <thread>
#include <tuple>

#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "palladion/ir/light.h"
#include "palladion/ir/light_colour.h"
#include "answer_cells.h"
#include "frame_light.h"
#include "sent_inside.h"
#include "rays.h"
#include "scene_impl.h"
#include "palladion/ir/shape_block.h"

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
constexpr double kHeld = .003, kSmooth = 1;  // how firmly numbers are held to those of fewer places, and to those of places near by
constexpr float kWithin = .75f;          // a place's reach, over how far off its points are
constexpr float kApart = .05f;           // places less near than that, against their reaches, are no neighbours
constexpr double kSteep = 1;             // how much more or less light than evenly comes from the way that has the most or the least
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
constexpr double kNoStep = 4;
constexpr double kGood = 1;              // codes of 255, root mean square over the picture: with no more than that missing no place is added
constexpr double kSure = 2;              // by how many of its likely errors something has to be worse to be held so
constexpr std::uint32_t kIdle = 2;       // rounds in a row that bring nothing
constexpr std::size_t kFewPlaces = 64;   // so many are always tried
constexpr std::size_t kPerPlace = 256;   // points that a place is fitted by, at least
constexpr double kAlike = 1;             // codes of 255 that two places beside each other are likely apart, but for what the surfaces there make of it
constexpr std::size_t kOut = 10;          // one point of so many is kept out of a fit, to judge it by
constexpr double kSettled = .01, kGrown = .05;        // codes of 255, root mean square over the picture, by which a turn of a fit still changes it; and of a fit that more places come after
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
  V3 mean{1, 1, 1};  // of its colours, by its alpha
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

/// What a shader says that a body, or a skin that is carved out of one, is made of.
struct Made {
  std::shared_ptr<const ShaderSays> says;  // null: none does
  std::shared_ptr<const SentInside> sends;  // found before rays are sent (grow)
};
/// Where a point of a surface lies in the body at rest.
SentInside::Place rested(const RestPlace& rest, V3 p) {
  SentInside::Place out;
  for (std::size_t r = 0; r < 3; ++r) out[r] = float(rest[4 * r] * double(p.x) + rest[4 * r + 1] * double(p.y) + rest[4 * r + 2] * double(p.z) + rest[4 * r + 3]);
  return out;
}
/// What a body is made of.
struct Look {
  V3 color, glow;
  float rough = .5f, metal = 0, opacity = 1, share = 0, cut = 0;
  bool unlit = false, shades = true, palette = false, alpha = false;
  float throws = 1;   // of its glow, over what is seen of it
  float gloss = 1;    // how much white gloss it has (Specular)
  int shine = -1;     // which Shine its glow is counted with, for each unit of it: the glow is then 1
  float strong = 0;   // about how strongly it glows in the film
  std::shared_ptr<const Pressed> pressed, glows, metals, holes;
  V3 inner, inner_glow;  // of its cut faces; the glow is counted as its skin's is
  V3 inner_light;        // and the light that is stated for its inside, which is for no unit of its skin's
  float inner_rough = .5f, inner_metal = 0;  // as the body states them, whatever a shader says of its skin
  Made skin, inside;     // where these are there, `color` and `inner` are what those leave unsaid
  RestPlace at_rest = kRestPlace;  // where it lies in the body at rest, of what has to do with a shader's
  bool shader = false;   // a package's shader gives its look
  int worn = -1;         // which of the instant's that is, where it can be asked
  bool through = false;  // and that one lets light through somewhere
  std::shared_ptr<const std::vector<SurfaceAnswers::Own>> own;  // the numbers of it that this copy has of its own
  bool open() const { return opacity < 1 || alpha || holes || through; }
  /// Whether the light of lamps and of the sky arrives as if it weren't there. What it is lit by it sends on, where the scene lights it.
  bool passed() const { return !shades || unlit; }
  float told = 0;                  // how strongly it glows by what its shader says, in the mean (grow)
  bool mute = false;               // no glow of its is sent: it is shown in its own colour, or a lamp stands in it that gives the light
  bool shines() const { return !unlit && (glow.x > 0 || glow.y > 0 || glow.z > 0 || told > 0); }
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
  bool sun = true, two_sided = false, lit = false;  // lit: there is a way for its light to come out
  bool casts = true;  // shadows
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
/// What a shape has at a moment whose points are data over time (SampledMesh) or bent by a rig (SkinnedMesh).
struct Pose {
  Shape* shape = nullptr;
  std::uint32_t node = 0;
  double along = 0;                                // in samples
  std::shared_ptr<const std::vector<float>> bent;  // or this
  std::vector<double> scale;                       // scale_now
  std::int64_t time = 0;                           // of a surface with a bend, when it is, and what that reads
  std::vector<double> reads;
  std::vector<double> row;                         // of a copy with a form of its own, what its bend reads of its row
};
// A copy's shader arguments enter the watch only as an equality test. Keep the rows that reached
// the shader, and ask their values only if nothing else changed.
struct WatchedShader {
  std::uint32_t table, surface;
  std::vector<std::uint32_t> columns, rows;
  struct When {  // by the time of the layer that holds the copies
    std::int64_t time;
    std::vector<double> reads;
    std::shared_ptr<const std::vector<double>> along;
  };
  std::shared_ptr<const When> when;
  RowTables::Instant at() const { return rows_at(when->time, when->reads, when->along); }
};
struct Instant {
  std::vector<WatchedShader> deferred;
  std::optional<std::size_t> shader_stamp;
  std::int64_t frame = 0;
  std::vector<Look> looks;
  std::map<std::uint32_t, ir::Hash> card_rows;  // only when watching: inputs can move even where the bake has no body
  std::vector<Body> bodies;
  BoxTree tree;
  std::vector<Cut> cutters;
  std::vector<std::vector<std::uint32_t>> cut_by;  // each a list of `cutters`
  std::vector<std::vector<std::uint32_t>> wholes;  // each a list of `bodies` that bound one together
  std::vector<Lamp> lamps;
  const LampReach* reach = nullptr;
  std::vector<V3> much;  // of each light, by which its numbers count
  std::array<float, 3> past{};  // how much of each of the sky's three comes of skies that cast no shadows, which nothing keeps off
  std::vector<std::pair<double, std::uint32_t>> shining;  // the chances up to each body that shines and its own
  Eye eye;
  std::size_t stamp = 0;                                  // of all that the numbers follow
  std::vector<Worn> worn;
  std::vector<Pose> poses;
};

std::size_t stir(std::size_t h, std::size_t v) { return (h ^ v) * 0x100000001b3ull + (h >> 29); }
std::size_t stir(std::size_t h, V3 v) { return stir(stir(stir(h, std::bit_cast<std::uint32_t>(v.x)), std::bit_cast<std::uint32_t>(v.y)), std::bit_cast<std::uint32_t>(v.z)); }

/// What is told apart by its bytes, as numbers without a gap between them.
struct Bytes {
  std::vector<std::uint8_t> bytes;
  template <class T>
  void put(const T& v) {
    static_assert(std::is_trivially_copyable_v<T> && (std::has_unique_object_representations_v<T> || std::is_floating_point_v<T> || sizeof(T) % sizeof(float) == 0));
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    bytes.insert(bytes.end(), p, p + sizeof v);
  }
  template <class T>
  void all(const std::vector<T>& v) {
    static_assert(std::is_trivially_copyable_v<T> && sizeof(T) % sizeof(float) == 0 && alignof(T) == alignof(float));
    put(v.size());
    const auto* p = reinterpret_cast<const std::uint8_t*>(v.data());
    bytes.insert(bytes.end(), p, p + v.size() * sizeof(T));
  }
};
/// The hash of something large that doesn't change any more, made once.
struct HashOnce {
  std::optional<ir::Hash> hash;
  template <class F>
  const ir::Hash& of(F&& put) {
    if (!hash) {
      Bytes b;
      put(b), hash = ir::blake3(b.bytes);
    }
    return *hash;
  }
};

class Gatherer {
 public:
  Gatherer(const ir::Container& package, const SceneEvaluator& evaluator, unsigned threads, const ir::Blobs* blobs, const OpenSurfaceAnswers& answers, const SceneSays* says)
      : package_(package), evaluator_(evaluator), e_(impl_of(evaluator)), threads_(threads), blobs_(blobs), says_(says), answers_(answers ? std::make_shared<Asked>(answers(package, evaluator)) : nullptr) {
    const auto& nodes = *package.package()->composition()->nodes();
    if (const auto* size = package.package()->composition()->frame_size(); size && size->y() > 0) aspect_ = size->x() / size->y();
    for (std::uint32_t i = 0; i < nodes.size(); ++i)
      if (nodes.Get(i)->kind_type() == S::NodeKind::Surface) surfaces_.push_back(i);
      else if (nodes.Get(i)->kind_type() == S::NodeKind::Light) lights_.push_back(i);
    for (const std::uint32_t i : lights_)
      if (ir::is_lamp(e_.nodes[i].light)) lamps_.push_back(i);
    // What changes how it shines has numbers of its own, up to so many; the rest of them are Glow's, moment by moment.
    std::vector<char> tracked(nodes.size(), 0);
    for (const TrackEval& t : e_.tracks)
      if (t.property == P::Emission && std::size_t(t.node) < tracked.size()) tracked[std::size_t(t.node)] = 1;
    for (const std::uint32_t i : surfaces_) {
      if (e_.nodes[i].shader >= 0 && !left_by(std::uint32_t(e_.nodes[i].shader)).light) continue;  // its Emission is not read
      if (e_.rows && e_.rows->own(i, P::Emission) != kNone) continue;  // each copy's is its row's: one number for them all is none's
      const bool changes = e_.nodes[i].base[std::size_t(P::Emission)].program || tracked[i];
      if (changes && e_.nodes[i].lights_others > 0 && !stood_for(i) && e_.nodes[i].domain == S::RadiometricDomain::SceneReferred && shines_.size() < kShines) shines_.push_back(i);
    }
    strong_.resize(nodes.size(), 0), asked_strong_.resize(nodes.size(), 0);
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
  /// The Shader nodes of what bodies are made of that could not be asked.
  const std::set<std::uint32_t>& untold() const { return untold_; }
  const auto& untold_rows() const { return untold_rows_; }

  /// Every frame beside the one before it (watch.h). No shape is made for it, and every thread does some of the frames.
  /// `cuts`: by the camera and the lights alone, for the jumps and no more; none where nodes have a time of their own. `whole`: with all
  /// of the scene worked out at every frame, for tests of the other way.
  SceneWatch watch(std::int64_t frames, bool cuts, bool whole = false) const {
    SceneWatch out;
    if (frames < 2 || e_.camera < 0 || (cuts && !e_.domains.empty())) return out;
    const std::size_t many = std::size_t(frames) - 1;
    if (!cuts) out.moved.assign(std::size_t(frames), 0);
    std::vector<char> jumps(std::size_t(frames), 0);
    // Of a few nodes alone a frame costs next to nothing beside a stretch's first, which is worked out in full.
    const std::size_t kStretch = cuts ? std::max<std::size_t>(32, (many + threads_ - 1) / threads_) : 32;
    const std::vector<char> asked = cuts ? lit_by() : followed();
    Gatherer about(*this, Watching{});
    about.stands(cuts);
    each((many + kStretch - 1) / kStretch, threads_, [&](std::size_t k) {
      Gatherer watch(about, Watching{});
      // Of the frame before the stretch and the one after it, too.
      const std::size_t first = k * kStretch + 1, end = std::min(first + kStretch, std::size_t(frames)), from = std::max<std::size_t>(first, 2) - 1, to = std::min(end + 1, std::size_t(frames));
      std::vector<Change> changes;
      std::vector<std::int64_t> times;
      for (std::size_t f = from - 1; f < to; ++f) times.push_back(evaluator_.grid().frame_start(std::int64_t(f)));
      Instant before;
      const auto next = [&](std::size_t k, const EvaluatedScene& scene) {
        Instant now = watch.at(std::int64_t(from + k) - 1, scene);
        if (k) changes.push_back(watch.change(before, now));
        before = std::move(now);
      };
      if (whole || !e_.domains.empty())  // with time of their own what stands still is not known
        for (std::size_t k = 0; k < times.size(); ++k) next(k, e_.evaluate(times[k]));
      else e_.evaluate_stretch(times, asked, [&](std::span<const char> written) { watch.moving(written); }, next);
      for (std::size_t f = first; f < end; ++f) {
        const std::size_t c = f - from;
        if (!cuts) out.moved[f] = changes[c].moved;
        jumps[f] = changes[c].jumps(c ? &changes[c - 1] : nullptr, c + 1 < changes.size() ? &changes[c + 1] : nullptr);
      }
    });
    for (std::size_t f = 1; f < jumps.size(); ++f)
      if (jumps[f]) out.jumps.push_back(std::int64_t(f));
    return out;
  }

  /// Of all that the rays and their numbers read of an instant that `at` gave, the data itself; a node by its place among its own kind,
  /// so that others about it may come and go. Not of its eye, and not of how bright its lamps are, which `much` holds. Each struct is
  /// taken apart by all of its members, so that one more doesn't compile until it is told here.
  ir::Hash digest(const Instant& in) {
    Bytes to;
    for (const Pose& pose : in.poses) {  // their points are there while rays are sent, and as they are hashed the first time
      if (held_[pose.shape].hash) continue;
      const bool there = !pose.shape->points.empty();
      if (!there) make(pose);
      hashed(*pose.shape);
      if (!there) *pose.shape = {};
    }
    const auto place = [&](std::uint32_t node) { return std::uint32_t(std::ranges::lower_bound(surfaces_, node) - surfaces_.begin()); };
    to.put(origin_);
    to.put(in.looks.size());
    for (const Look& l : in.looks) {
      const auto& [color, glow, rough, metal, opacity, share, cut, unlit, shades, palette, alpha, throws, gloss, shine, strong, pressed, glows, metals, holes, inner, inner_glow, inner_light, inner_rough, inner_metal, skin, inside, at_rest, shader, worn, through, own, told, mute] = l;
      for (const V3 v : {color, glow, inner, inner_glow, inner_light}) to.put(v);
      for (const float v : {rough, metal, opacity, share, cut, throws, gloss, strong, inner_rough, inner_metal}) to.put(v);
      for (const bool v : {unlit, shades, palette, alpha, shader, through, mute}) to.put(std::uint8_t(v));
      to.put(shine), to.put(worn), to.put(std::uint8_t(own != nullptr));
      if (own) {
        const auto of = std::uint32_t(e_.nodes[in.worn[std::size_t(worn)].node].shader);
        to.put(own->size());
        for (const auto& [value, numbers] : *own) to.put(value - of), to.put(numbers);
      }
      for (const Made* m : {&skin, &inside}) {
        const auto& [says, sends] = *m;  // `sends`, and `told`, come of the others (grow)
        to.put(says ? says->hash : ir::Hash{});
      }
      to.put(at_rest);
      for (const auto& p : {pressed, glows, metals, holes}) {
        to.put(std::uint8_t(p != nullptr));
        if (!p) continue;
        const auto& [picture, where, u, v, set] = *p;
        to.put(where), to.put(std::uint8_t(u)), to.put(std::uint8_t(v)), to.put(set);
        const Picture& image = *picture;
        to.put(held_[&image].of([&](Bytes& h) {
          const auto& [width, height, texels, mean] = image;  // `mean` is of these
          static_cast<void>(mean), h.put(width), h.put(height), h.all(texels);
        }));
      }
    }
    to.put(in.worn.size());
    for (const Worn& w : in.worn) {
      const auto& [node, call, cells] = w;  // `cells` come of these, and of what was asked before
      static_cast<void>(cells);
      to.put(place(node)), to.put(call->follows.bytes), to.put(e_.nodes[node].geometry.resource.bytes);  // with what its corners have
    }
    to.put(in.bodies.size());
    for (const Body& b : in.bodies) {
      const auto& [shape, look, node, chance, to_world, to_own, mirrored, cuts, whole, inwards] = b;  // `chance` and `mirrored` come of the others
      static_cast<void>(chance), static_cast<void>(mirrored);
      to.put(look), to.put(place(node)), to.put(to_world.m), to.put(to_own.m), to.put(cuts), to.put(whole), to.put(std::uint8_t(inwards));
      to.put(hashed(*shape));
    }
    to.put(in.cutters.size());
    for (const Cut& c : in.cutters) {
      const auto& [shape, to_own] = c;
      to.put(std::uint8_t(shape)), to.put(to_own.m);
    }
    for (const auto* lists : {&in.cut_by, &in.wholes}) {
      to.put(lists->size());
      for (const auto& l : *lists) to.all(l);
    }
    to.put(in.lamps.size());
    for (const Lamp& l : in.lamps) {
      const auto& [sun, two_sided, lit, casts, at, x, y, way, area, radius, angle, softness, cone, node] = l;
      for (const bool v : {sun, two_sided, lit, casts}) to.put(std::uint8_t(v));
      for (const V3 v : {at, x, y, way}) to.put(v);
      for (const float v : {area, radius, angle, softness}) to.put(v);  // the cone is of these two
      static_cast<void>(cone);
      for (const std::uint32_t i : surfaces_)
        if (!in.reach->sort.empty()) to.put(std::uint8_t(in.reach->lights(node, in.reach->sort[i]) | in.reach->casts(node, in.reach->sort[i]) << 1));
    }
    to.put(in.past);
    for (const std::uint32_t i : surfaces_) to.put(strong_[i]);
    return ir::blake3(to.bytes);
  }
  /// What the instants so far have left behind that the next ones are gathered by.
  const std::vector<float>& strong() const { return strong_; }
  void strong(std::vector<float> to) { strong_ = std::move(to); }

  /// All of it but the tree of its bodies (grow).
  Instant at(std::int64_t frame) { return at(frame, evaluator_.evaluate(evaluator_.grid().frame_start(frame))); }

 private:
  /// The same of the scene as it is then.
  Instant at(std::int64_t frame, const EvaluatedScene& now) {
    Instant out;
    out.frame = frame, out.reach = &e_.lamp_reach;
    if (e_.camera < 0) return out;
    const EvaluatedNode& cam = now.nodes[std::size_t(e_.camera)];
    if (!placed_) placed_ = true, origin_ = {std::round(cam.world[12]), std::round(cam.world[13]), std::round(cam.world[14])};
    eye(cam, out.eye);
    for (const std::uint32_t i : lamps_) lamp(now.nodes[i], i, out);
    std::array<V3, 3> sky{};
    std::array<std::array<float, 2>, 3> casting{};  // of each, what comes of the skies that cast and of the others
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
      for (std::size_t k = 0; k < 3; ++k) {
        const V3 light = to_light(own[k] * strength);
        sky[k] = sky[k] + light, casting[k][e_.nodes[i].casts_shadows ? 0 : 1] += luminance(light) + 1e-6f;
      }
    }
    for (std::size_t k = 0; k < 3; ++k)
      if (casting[k][1] > 0) out.past[k] = casting[k][1] / (casting[k][0] + casting[k][1]);
    out.much.insert(out.much.end(), sky.begin(), sky.end());
    out.much.push_back({1, 1, 1}), out.much.push_back({0, 0, 0});
    for (const std::uint32_t i : shines_) out.much.push_back(now.nodes[i].visible ? to_light(v3(now.nodes[i][P::Emission])) : V3{});
    bodies(now, out);
    out.stamp = stir(out.stamp, V3{out.past[0], out.past[1], out.past[2]});
    for (const Lamp& l : out.lamps) out.stamp = stir(stir(stir(stir(stir(out.stamp, l.at), l.x), l.y), l.way), std::size_t(l.lit) | std::size_t(l.casts) << 1), out.stamp = stir(out.stamp, V3{l.radius, l.angle, l.softness});
    for (const Look& l : out.looks)
      out.stamp = stir(stir(stir(stir(stir(stir(stir(stir(stir(out.stamp, l.color), l.glow), l.inner), l.inner_glow), l.inner_light), V3{l.metal, l.opacity, l.share}), V3{l.cut, l.rough, l.gloss}), V3{l.inner_rough, l.inner_metal, 0}), std::size_t(l.unlit) | std::size_t(l.shades) << 1);
    const auto stir_in = [&](const auto& v) {
      for (const auto& x : v) out.stamp = stir(out.stamp, std::bit_cast<std::conditional_t<sizeof(x) == 1, std::uint8_t, std::uint64_t>>(x));
    };
    for (const Worn& w : out.worn) stir_in(w.call->follows.bytes);
    for (const Look& l : out.looks)
      if (l.own)
        for (const auto& [node, numbers] : *l.own) out.stamp = stir(out.stamp, node), stir_in(numbers);
    for (const Look& l : out.looks) {
      if (!says_) break;
      for (const Made* m : {&l.skin, &l.inside})
        for (std::size_t k = 0; k < 4 && m->says; ++k) out.stamp = stir(out.stamp, std::size_t(std::bit_cast<std::array<std::uint64_t, 4>>(m->says->hash)[k]));
      for (const double v : l.at_rest) out.stamp = stir(out.stamp, std::bit_cast<std::size_t>(v));
    }
    for (const Body& b : out.bodies) {
      out.stamp = stir(stir(out.stamp, std::size_t(reinterpret_cast<std::uintptr_t>(b.shape))), b.look);
      for (const float v : b.to_world.m) out.stamp = stir(out.stamp, std::bit_cast<std::uint32_t>(v));
    }
    for (const Cut& c : out.cutters)
      for (const float v : c.to_own.m) out.stamp = stir(out.stamp, std::bit_cast<std::uint32_t>(v));
    for (const auto& by : out.cut_by)  // one that comes or goes
      for (const std::uint32_t c : by) out.stamp = stir(out.stamp, std::size_t(c) + 1);
    return out;
  }
  /// Of those that watch: where the surfaces are at the first frame. `cuts`: none is gathered from here on.
  void stands(bool cuts) {
    const EvaluatedScene now = evaluator_.evaluate(evaluator_.grid().frame_start(0));
    if (!placed_) at(0, now);  // the origin
    for (const std::uint32_t i : surfaces_) stands_.push_back({float(now.nodes[i].world[12] - origin_[0]), float(now.nodes[i].world[13] - origin_[1]), float(now.nodes[i].world[14] - origin_[2])});
    if (cuts) surfaces_.clear();
  }
  /// The camera, the lights and all that they go by.
  std::vector<char> lit_by() const {
    std::vector<char> out(e_.nodes.size(), 0);
    ir::Diagnostics unsaid;
    const auto reach = NodeReach::of(*package_.package(), unsaid);
    if (!reach) return out;
    std::vector<std::uint32_t> from = lights_;
    from.push_back(std::uint32_t(e_.camera));
    for (const std::uint32_t i : from) {
      out[i] = 1;
      if (const auto by = reach->reached(i, unsaid))
        for (const std::uint32_t j : *by) out[j] = 1;
    }
    return out;
  }
  /// Of those that watch: which nodes a change in a surface, a lamp or the camera may come from. All but what draws flat things that
  /// nothing reads and nothing solid lies below.
  std::vector<char> followed() const {
    const auto& nodes = *package_.package()->composition()->nodes();
    std::vector<char> out(nodes.size(), 0), read(nodes.size(), 0);
    for (const auto& r : e_.read_entries) read[r.node] = 1;  // and all below it, which its box holds
    for (std::uint32_t i = 0; i < nodes.size(); ++i) {
      const std::int32_t up = e_.nodes[i].parent;
      read[i] = read[i] || (up >= 0 && read[std::size_t(up)]);
      using K = S::NodeKind;
      switch (nodes.Get(i)->kind_type()) {
        case K::Path2D: case K::Text: case K::Equation: case K::Glyph: case K::GradientStop: case K::StopList: case K::LinearGradient: case K::RadialGradient: out[i] = read[i]; break;
        default: out[i] = 1;
      }
    }
    for (std::uint32_t i = std::uint32_t(nodes.size()); i-- > 0;)
      if (const std::int32_t up = e_.nodes[i].parent; up >= 0 && out[i]) out[std::size_t(up)] = 1;
    return out;
  }
  /// Of the surfaces only those are gathered from here on that something may change of while no more than `written` is another.
  void moving(std::span<const char> written) {
    std::erase_if(surfaces_, [&](std::uint32_t i) {
      const NodePrep& p = e_.nodes[i];
      if (written[i] || !p.cut_by.empty() || p.shader >= 0) return false;
      for (std::int32_t j = p.copied >= 0 ? p.parent : -1; j >= 0; j = j == p.copied ? -1 : e_.nodes[std::size_t(j)].parent)
        if (written[std::size_t(j)]) return false;
      if (p.copied < 0) return true;
      // Nor may what makes the fields change that the copies' formulas read.
      return std::ranges::none_of(e_.nodes[std::size_t(p.copied)].kernel.given, [&](std::uint32_t v) { return written[v] != 0; });
    });
  }

 public:
  /// The points of the instant's poses, which `at` leaves out: a film has as many poses as frames, and rays are sent at few.
  void fill(const Instant& in) {
    for (const Pose& pose : in.poses) {
      if (pose.shape->points.empty()) make(pose);
      if (pose.shape->sides.empty()) pose.shape->ready(threads_);
    }
  }
  void release(const Instant& in) {
    for (const Pose& pose : in.poses) *pose.shape = {};
  }
  void grow(Instant& in) {
    fill(in);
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
    for (std::size_t i = 0; i < in.bodies.size(); ++i) {
      const Body& b = in.bodies[i];
      Look& look = in.looks[b.look];
      if (look.skin.says && !look.skin.sends) look.skin.sends = sends(in, look.skin, {&b, 1}, true), look.told = look.mute ? 0 : told(b, look);
      if (!look.inside.says || b.whole < 0) continue;
      std::vector<Body> of;
      for (const std::uint32_t k : in.wholes[std::size_t(b.whole)]) of.push_back(in.bodies[k]);
      look.inside.sends = sends(in, look.inside, of, false);
    }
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
      all += power[i] = double(std::max({strong_[b.node], asked_strong_[b.node], look.told, 1e-6f}) * look.throws * look.opacity) * b.shape->areas.back() * std::sqrt(size);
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
  /// How much a scene changes from one frame to the next, about as a share of what is seen of it.
  struct Change {
    enum Kind : std::uint8_t { kEye, kStrength, kLamp };
    std::map<std::pair<Kind, std::uint32_t>, float> by;  // what the whole picture is seen from and lit by
    float moved = 0;                                     // of all that the numbers follow
    static constexpr float kSeen = .02f, kJump = 4;
    /// Whether one of them changes by far more than before it and after it.
    bool jumps(const Change* before, const Change* after) const {
      return std::ranges::any_of(by, [&](const auto& x) {
        float beside = 0;
        for (const Change* c : {before, after})
          if (c)
            if (const auto at = c->by.find(x.first); at != c->by.end()) beside = std::max(beside, at->second);
        return x.second > kSeen && x.second > kJump * beside;
      });
    }
  };
  Change change(Instant& a, Instant& b) {
    Change out;
    const auto size = [](V3 v) { return std::sqrt(dot(v, v)); };
    const auto part = [](float off, float of) { return off > 0 ? std::min(off / std::max(of, 1e-9f), 1.f) : 0.f; };
    const auto far = [&](V3 at) { return std::max(size(at - b.eye.from), 1e-3f); };
    const auto moves = [&](const Move& x, const Move& y) {
      float off = 0, all = 0;
      for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 3; ++c) off += (x.m[4 * r + c] - y.m[4 * r + c]) * (x.m[4 * r + c] - y.m[4 * r + c]), all += y.m[4 * r + c] * y.m[4 * r + c];
      const V3 p{x.m[3], x.m[7], x.m[11]}, q{y.m[3], y.m[7], y.m[11]};
      return part(std::sqrt(off), std::sqrt(all)) + part(size(p - q), far(q));
    };
    const auto put = [&](Change::Kind kind, std::uint32_t i, float much, bool follows) {
      if (!(much > 0)) return;
      out.by[{kind, i}] = much;
      if (follows) out.moved += much;
    };
    std::map<std::uint32_t, std::array<std::vector<const Body*>, 2>> bodies;
    for (const Body& x : a.bodies) bodies[x.node][0].push_back(&x);
    for (const Body& x : b.bodies) bodies[x.node][1].push_back(&x);
    double about = 0;
    for (const V3 at : stands_) about += double(far(at));
    about = stands_.empty() ? 1 : about / double(stands_.size());
    put(Change::kEye, 0, part(size(a.eye.from - b.eye.from), float(about)) + part(size(a.eye.ahead - b.eye.ahead) + size(a.eye.across - b.eye.across) + size(a.eye.down - b.eye.down), size(b.eye.across)), false);
    for (std::size_t l = 0; l < std::min(a.lamps.size(), b.lamps.size()) + 3; ++l)  // the lamps and the skies: what shines is a body
      put(Change::kStrength, std::uint32_t(l), part(size(a.much[l] - b.much[l]), std::max(size(a.much[l]), size(b.much[l]))), false);
    for (std::size_t l = 0; l < std::min(a.lamps.size(), b.lamps.size()); ++l) {
      const Lamp &x = a.lamps[l], &y = b.lamps[l];
      put(Change::kLamp, std::uint32_t(l), size(x.way - y.way) + part(size(x.x - y.x) + size(x.y - y.y), size(y.x) + size(y.y)) + part(std::fabs(x.radius - y.radius), std::fabs(y.radius)) + part(std::fabs(x.angle - y.angle), y.angle) +
                                             std::fabs(x.softness - y.softness) + (y.sun ? 0 : part(size(x.at - y.at), far(y.at))) + float(x.lit != y.lit), true);
    }
    for (const auto& [node, both] : bodies) {
      const auto& [was, is] = both;
      const auto shows = [&](const Instant& in, const std::vector<const Body*>& of) { return of.empty() ? 0 : in.looks[of[0]->look].opacity; };
      if (was.size() != is.size()) {  // it comes or goes, or some of a crowd do
        const float share = float(std::max(was.size(), is.size()) - std::min(was.size(), is.size())) / float(std::max(was.size(), is.size())), much = share * std::max(shows(a, was), shows(b, is));
        out.moved += much;
        continue;
      }
      for (std::size_t i = 0; i < is.size(); ++i) {
        const Look &x = a.looks[was[i]->look], &y = b.looks[is[i]->look];
        float off = moves(was[i]->to_world, is[i]->to_world) + size(x.color - y.color) + std::fabs(x.metal - y.metal) + std::fabs(x.rough - y.rough) + std::fabs(x.gloss - y.gloss) + std::fabs(x.inner_rough - y.inner_rough) + std::fabs(x.inner_metal - y.inner_metal) + std::fabs(x.opacity - y.opacity) + std::fabs(x.share - y.share) + std::fabs(x.cut - y.cut) +
                    part(size(x.glow - y.glow), std::max(size(x.glow), size(y.glow))) + size(x.inner - y.inner) + part(size(x.inner_glow - y.inner_glow), std::max(size(x.inner_glow), size(y.inner_glow))) + part(size(x.inner_light - y.inner_light), std::max(size(x.inner_light), size(y.inner_light))) + float(x.unlit != y.unlit) + float(x.shades != y.shades);
        const auto another = [](const Made& a, const Made& b) { return !a.says != !b.says || (a.says && a.says->hash != b.says->hash); };
        if (was[i]->shape != is[i]->shape) off += .02f;  // by how much isn't looked at
        // Nor by how much what its shader is asked with.
        if (x.worn >= 0 && y.worn >= 0 && a.worn[std::size_t(x.worn)].call->follows != b.worn[std::size_t(y.worn)].call->follows) off += .02f;
        if (another(x.skin, y.skin) || another(x.inside, y.inside) || x.at_rest != y.at_rest) off += .02f;  // nor here
        out.moved += off;
      }
    }
    if (a.cutters.size() != b.cutters.size() || a.cut_by != b.cut_by) out.moved += 1;
    else
      for (std::size_t c = 0; c < b.cutters.size(); ++c) out.moved += moves(a.cutters[c].to_own, b.cutters[c].to_own);
    out.moved = a.stamp == b.stamp && same_arguments(a, b) ? 0 : std::max(out.moved, 1e-6f);
    // By how much what the card makes of them is another isn't known, nor looked at.
    for (const auto& [node, key] : b.card_rows)
      if (const auto was = a.card_rows.find(node); was == a.card_rows.end() || was->second != key) out.moved += .02f;
    for (const auto& [node, key] : a.card_rows) out.moved += b.card_rows.contains(node) ? 0 : .02f;
    return out;
  }
  struct Watching {};
  /// Another that only watches, about the same origin.
  Gatherer(const Gatherer& of, Watching)
      : package_(of.package_), evaluator_(of.evaluator_), e_(of.e_), threads_(1), blobs_(of.blobs_), says_(of.says_), answers_(of.answers_), left_by_(of.left_by_), watching_(true), aspect_(of.aspect_), placed_(of.placed_), origin_(of.origin_),
        surfaces_(of.surfaces_), lights_(of.lights_), lamps_(of.lamps_), shines_(of.shines_), strong_(of.strong_), bounding_(of.bounding_), stands_(of.stands_) {}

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
    l.sun = p.light == S::LightKind::Directional, l.two_sided = p.two_sided, l.casts = p.casts_shadows, l.node = i;
    const double much = n[l.sun ? P::Illuminance : P::Power][0];
    const V3 light = to_light(v3(n[P::LightColor])) * float(much), z = unit(column(n.world, 2));
    // Its numbers are for each unit of it, whether it is on at the moment or not: it may come on before the next one.
    const bool on = n.visible && std::max({light.x, light.y, light.z}) > 0;
    l.lit = true;
    l.at = {float(n.world[12] - origin_[0]), float(n.world[13] - origin_[1]), float(n.world[14] - origin_[2])};
    if (l.sun) l.way = z;
    else if (p.light == S::LightKind::Ball) {
      ir::LampValue v;
      l.lit = LightSteps::ball(n, n.world, origin_, v);
      l.way = z * -1.f, l.radius = v.radius, l.angle = v.angle, l.softness = v.softness, l.cone = ir::Cone::of(v.angle, v.softness);
    } else {
      l.x = column(n.world, 0) * (p.width / 2), l.y = column(n.world, 1) * (p.height / 2), l.way = z * -1.f;
      const V3 a = cross(l.x, l.y);
      l.area = 4 * std::sqrt(dot(a, a));
      l.lit = l.area > 0;
    }
    out.lamps.push_back(l), out.much.push_back(on && l.lit ? light : V3{});
  }

  std::shared_ptr<const Pressed> press(const NodePrep::MapPrep& map) {
    const PaintPrep& paint = *map.paint;
    if (!paint.image || !(std::fabs(paint.place[0] * paint.place[3] - paint.place[1] * paint.place[2]) > 0)) return nullptr;
    const bool light = map.kind == S::SurfaceMapKind::Color || map.kind == S::SurfaceMapKind::Emission;
    if (paint.footage != 0xFFFFFFFFu) {  // a video or a view, whose pictures are other ones at every moment: a middle grey, as one is on average
      if (!light) return nullptr;
      auto& held = pictures_[{ir::Hash{}, true}];
      if (!held) held = std::make_shared<Picture>(Picture{1, 1, {{.18f, .18f, .18f, 1}}});
      auto on = std::make_shared<Pressed>();
      on->picture = held;
      return on;
    }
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
      V3 sum;
      float all = 0;
      for (const auto& t : out->texels) sum = sum + V3{t[0], t[1], t[2]} * t[3], all += t[3];
      if (all > 0) out->mean = sum * (1 / all);
      held = std::move(out);
    }
    return std::make_shared<const Pressed>(Pressed{held, paint.place, paint.wrap_u, paint.wrap_v, map.uv_set});
  }

  /// What a ColorScale's colours on a surface follow at the moment: its range, and what is there where it has none.
  static std::vector<double> scale_now(const NodePrep& p, const EvaluatedNode& n) {
    if (!p.color_by || !p.color_by->scale || !n.paints || n.paints->shader.empty()) return {};
    const auto& range = n.paints->shader[p.scale_value];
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

  /// While frames are only watched (moved), a shape without points in place of each: another than the one before where `follows` is.
  Shape* watched(std::uint32_t i, std::vector<double> follows) {
    Watched& w = watched_[i];
    if (w.follows != follows) w.follows = std::move(follows), w.odd = !w.odd;
    return &w.shapes[w.odd];
  }

  Shape* mesh(std::uint32_t i, const NodePrep& p, const EvaluatedNode& n) {
    const auto key = std::pair{p.geometry.resource, p.color_by ? i : ~0u};
    const auto scale = scale_now(p, n);
    if (watching_) return watched(i, scale);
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

  /// The shape of a SampledMesh or a SkinnedMesh as it is now, one for each pose that is ever asked for. Its points come with fill.
  Shape* posed(std::uint32_t i, const NodePrep& p, const EvaluatedNode& n, const EvaluatedScene& now, Instant& out, std::vector<double> row = {}) {
    if (p.shape && !blobs_ && !watching_) return nullptr;
    Pose pose{nullptr, i, n.geometry.along, n.geometry.bent, scale_now(p, n), 0, {}, std::move(row)};
    std::vector<double> of{pose.along};
    of.insert(of.end(), pose.scale.begin(), pose.scale.end());
    if (pose.bent) of.insert(of.end(), pose.bent->begin(), pose.bent->end());
    of.insert(of.end(), pose.row.begin(), pose.row.end());
    if (p.bend) {
      const auto inputs = evaluator_.surface_inputs(i, now);
      of.insert(of.end(), inputs.begin(), inputs.end());
      const auto [time, reads] = e_.taken_by(i, now);
      pose.time = time, pose.reads.assign(reads.begin(), reads.end());
    }
    if (watching_) return watched(i, std::move(of));
    Shape*& held = posed_[{i, ir::blake3({reinterpret_cast<const std::uint8_t*>(of.data()), of.size() * sizeof(double)})}];
    if (!held) shapes_.push_back(std::make_unique<Shape>()), held = shapes_.back().get();
    pose.shape = held;
    if (p.body && !p.cut_by.empty() && held->points.empty()) make(pose);  // its cut faces have the mean of its colours
    out.poses.push_back(std::move(pose));
    return held;
  }
  void make(const Pose& pose) const {
    const NodePrep& p = e_.nodes[pose.node];
    const NodePrep::ShapePrep::Own* const own = p.shape && !p.shape->own.empty() ? &p.shape->own[p.shape->nearest(pose.along)] : nullptr;
    std::optional<ir::Blobs::Held> faces;
    if (own) try {
        faces = blobs_->open(own->mesh);
        if (!shape_mesh_problem(faces->bytes).empty()) return;
      } catch (const std::runtime_error&) {
        return;  // the build says by itself which blob is missing
      }
    const auto bytes = own ? std::optional(faces->bytes) : evaluator_.resource(p.geometry.resource);
    if (!bytes) return;
    const auto& m = *flatbuffers::GetRoot<S::ShapeMesh>(bytes->data());
    const std::size_t points = m.points(), vertices = m.vertices() && m.vertices()->size() ? m.vertices()->size() : points;
    std::vector<V3> places(points);
    std::vector<double> values;
    const std::uint32_t value = p.shape && (p.shader >= 0 || (p.color_by && p.color_by->value == S::SurfaceValue::Vertex)) ? p.shape_value : kNone;
    if (p.shape) try {
        const NodePrep::ShapePrep& s = *p.shape;
        const std::size_t first = own ? s.nearest(pose.along) : std::min(std::size_t(pose.along), s.blocks.size() - 1), next = own ? first : std::min(first + 1, s.blocks.size() - 1);
        const double w = own ? pose.along - double(first) : next > first ? pose.along - double(first) : 0, h = FrameGrid::seconds(s.step);
        std::string why;
        const auto from = blobs_->open(s.blocks[first]), to = next > first && w > 0 ? blobs_->open(s.blocks[next]) : from;
        const auto a = ir::shape_head(from.bytes, from.bytes.size(), why), b = ir::shape_head(to.bytes, to.bytes.size(), why);
        if (!a || !b || a->points != points || b->points != points) return;
        if (value < 4) values.resize(points);
        for (std::uint32_t i = 0; i < points; ++i) {
          const ir::ShapePoint x = ir::shape_point(*a, from.bytes.data(), i), y = w > 0 ? ir::shape_point(*b, to.bytes.data(), i) : x;
          const auto at = [&](std::size_t k) {  // shapes.slang's way between them
            const double u = x.place[k], v = y.place[k];
            if (own) return float(u + x.speed[k] * w * h);
            if (!s.carried) return float(u + (v - u) * w);
            return float((2 * w * w * w - 3 * w * w + 1) * u + (w * w * w - 2 * w * w + w) * h * x.speed[k] + (3 * w * w - 2 * w * w * w) * v + (w * w * w - w * w) * h * y.speed[k]);
          };
          places[i] = {at(0), at(1), at(2)};
          if (value < 4) values[i] = x.values[value] + (double(y.values[value]) - x.values[value]) * w;
        }
      } catch (const std::runtime_error&) {
        return;  // the build says by itself which blob is missing
      }
    else if (p.skin && pose.bent) {
      std::vector<float> out;
      pose_skin(*p.skin->data, *pose.bent, out);
      if (out.size() < 3 * points) return;
      for (std::size_t i = 0; i < points; ++i) places[i] = {out[3 * i], out[3 * i + 1], out[3 * i + 2]};
    } else return;
    Shape& shape = *pose.shape;
    shape.points.resize(vertices);
    const auto point = [&](std::size_t k) { return vertices == points && !(m.vertices() && m.vertices()->size()) ? std::uint32_t(k) : (*m.vertices())[std::uint32_t(k)]; };
    for (std::size_t k = 0; k < vertices; ++k) shape.points[k] = places[point(k)];
    if (const auto* t = m.indices())
      for (std::uint32_t k = 0; k + 2 < t->size(); k += 3) shape.triangles.push_back({(*t)[k], (*t)[k + 1], (*t)[k + 2]});
    if (const auto* c = m.colors(); c && vertices && c->size() >= 3 * vertices) {
      const std::uint32_t wide = c->size() >= 4 * vertices ? 4 : 3;
      for (std::uint32_t k = 0; k < vertices; ++k) shape.colors.push_back({(*c)[k * wide], (*c)[k * wide + 1], (*c)[k * wide + 2]});
    }
    if (p.color_by) {
      shape.colors.clear();
      const std::size_t of = std::size_t(p.color_by->value);
      for (std::size_t k = 0; k < vertices; ++k) shape.colors.push_back(palette(*p.color_by, of < 3 ? double(shape.points[k][int(of)]) : values.empty() ? 0 : values[point(k)], pose.scale));
    }
    if (p.shader >= 0 && !values.empty())
      for (std::size_t k = 0; k < vertices; ++k) shape.values.push_back(float(values[point(k)]));
    if (const auto* uv = m.uvs(); uv && (!p.maps.empty() || p.shader >= 0) && uv->size() == 2 * vertices)
      for (std::uint32_t k = 0; k < vertices; ++k) shape.uvs[0].push_back({(*uv)[2 * k], (*uv)[2 * k + 1]});
    if (p.bend && p.shader >= 0) shape.rests = shape.points;
    if (p.bend) {  // its colours are by where it is at rest
      std::vector<double> told(3);
      told.insert(told.end(), pose.row.begin(), pose.row.end());
      for (V3& at : shape.points) {
        for (int k = 0; k < 3; ++k) told[std::size_t(k)] = at[k];
        std::array<double, 3> there{};
        p.bend->evaluate(Point{FrameGrid::seconds(pose.time), told, pose.reads}, there);
        at = {float(there[0]), float(there[1]), float(there[2])};
      }
    }
  }

  Shape* formula(std::uint32_t i, const NodePrep& p, const EvaluatedScene& now) {
    std::vector<double> inputs = evaluator_.surface_inputs(i, now);
    const auto taken = e_.taken_by(i, now);
    const double seconds = FrameGrid::seconds(taken.first);
    const std::span<const double> reads = taken.second;
    if (p.color_by && p.color_by->formula) inputs.push_back(seconds);
    const auto scale = scale_now(p, now.nodes[i]);
    inputs.insert(inputs.end(), scale.begin(), scale.end());
    if (watching_) return watched(i, std::move(inputs));
    auto& [before, shape] = formulas_[i];
    if (shape && before == inputs) return shape;
    before = std::move(inputs);
    const KernelInfo& k = p.kernel;
    auto made = std::make_unique<Shape>();
    const std::uint32_t nu = std::clamp(k.u_samples, 2u, kGrid), nv = std::clamp(k.v_samples, 2u, kGrid);
    made->points.resize(std::size_t(nu) * nv);
    if (p.color_by) made->colors.resize(made->points.size());
    if (!p.maps.empty()) made->uvs[0].resize(made->points.size());
    if (p.bend && p.shader >= 0) made->rests.resize(made->points.size());
    each(nv, threads_, [&](std::size_t y) {
      for (std::uint32_t x = 0; x < nu; ++x) {
        const double s = double(x) / (nu - 1), t = double(y) / (nv - 1);
        const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * s, k.domain[2] + (k.domain[3] - k.domain[2]) * t};
        double at[3];
        const Point point{seconds, uv, reads};
        p.surface->evaluate(point, std::span<double>(at, 3));
        const std::size_t j = y * nu + x;
        std::array<double, 3> there{at[0], at[1], at[2]};
        if (p.bend) p.bend->evaluate(Point{seconds, at, reads}, there);
        made->points[j] = {float(there[0]), float(there[1]), float(there[2])};
        if (!made->rests.empty()) made->rests[j] = {float(at[0]), float(at[1]), float(at[2])};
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

  /// Of the shader that a surface wears: whether it is a Matter, and whether that leaves the body's light as it is stated.
  struct Left {
    bool matter = false, light = false;
  };
  Left left_by(std::uint32_t shader) {
    const auto [at, fresh] = left_by_.try_emplace(shader);
    if (!fresh) return at->second;
    const S::ScenePackage& package = *package_.package();
    const std::int64_t row = package.composition()->nodes()->Get(shader)->kind_as_Shader()->point() == S::ShaderPoint::Matter ? baked_shader(package, shader) : -1;
    if (row < 0) return at->second;
    const auto* fields = package.baked()->shaders()->Get(std::uint32_t(row))->fields();
    return at->second = {true, fields && std::ranges::any_of(*fields, [](const S::ShaderField* f) { return f->name() && f->name()->string_view() == kInsideLightField; })};
  }

  Look look(std::uint32_t i, const NodePrep& p, const EvaluatedNode& n) {
    Look out;
    const Left left = p.shader >= 0 ? left_by(std::uint32_t(p.shader)) : Left{};
    const auto mine = std::ranges::find(shines_, i);
    if (mine != shines_.end()) out.shine = int(mine - shines_.begin());
    out.color = v3(n[P::BaseColor]), out.glow = v3(n[P::Emission]);
    out.rough = std::clamp(float(n[P::Roughness][0]), 0.f, 1.f), out.gloss = std::max(float(n[P::Specular][0]), 0.f);
    out.metal = std::clamp(float(n[P::Metalness][0]), 0.f, 1.f), out.opacity = float(std::clamp(n.opacity, 0., 1.));
    out.unlit = n.domain == S::RadiometricDomain::DisplayReferred, out.shades = p.casts_shadows;
    out.throws = p.lights_others;
    out.mute = out.unlit || stood_for(i);
    if (out.mute) out.glow = {};
    if (p.shader < 0 || left.light) strong_[i] = std::max(strong_[i], luminance(to_light(out.glow)));
    if (out.shine >= 0) out.glow = {1, 1, 1};
    if (p.color_by) out.palette = true, out.share = std::clamp(float(n[P::ColorByShare][0]), 0.f, 1.f);
    if (const auto& size = n[P::RestSize]; says_ && (p.shader >= 0 || p.body || p.body_with != kNone)) out.at_rest = at_rest_of(p.at_rest, size[0], size[1], size[2]);
    // Of what wears a shader this is what is known where that has no answer: the one colour that its light is said to have, and what a
    // Matter leaves as the body states it.
    if (p.shader >= 0) {
      out.shader = true, out.shades = p.casts_shadows && !p.lets_through;
      if (!left.light) out.glow = {};
      if (!left.matter) out.metal = 0, out.rough = 1;
      out.skin.says = made(std::uint32_t(p.shader), p, n);
      if (left.matter && says_ && !out.skin.says) {  // what this one draws isn't known here: as bright as its stand-in, and no colour
        const float grey = luminance(to_light(out.color));
        out.color = {grey, grey, grey}, out.glow = {}, out.metal = 0;
      }
    }
    if (watching_) return out;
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

  /// Of all that a shape holds, made once.
  const ir::Hash& hashed(const Shape& s) {
    return held_[&s].of([&](Bytes& b) { b.all(s.points), b.all(s.triangles), b.all(s.colors), b.all(s.uvs[0]), b.all(s.uvs[1]), b.all(s.values), b.all(s.rests); });
  }
  /// Of a Shader node that a surface or its body names: what it is asked by, if it is a Matter that can be.
  std::shared_ptr<const ShaderSays> made(std::uint32_t shader, const NodePrep& p, const EvaluatedNode& n) {
    if (!says_ || !n.paints) return nullptr;
    if (!is_matter(shader)) return nullptr;
    // Copies whose rows give its numbers have a call each: as bright as the stand-in.
    if (p.copied >= 0 && e_.rows && std::ranges::any_of(e_.nodes[shader].children, [&](std::uint32_t v) { return e_.rows->own(v, P::ShaderElement) != kNone; })) return untold_.insert(shader), nullptr;
    auto out = says_->says(shader, [&](std::uint32_t v, std::uint32_t x) { return n.paints->shader[p.value_at(v)][x]; });
    if (watching_) return out;  // whether anything is another than before is seen by its hash alone
    if (!out || !out->opens()) return untold_.insert(shader), nullptr;
    return out;
  }
  bool is_matter(std::uint32_t shader) const { return package_.package()->composition()->nodes()->Get(shader)->kind_as_Shader()->point() == S::ShaderPoint::Matter; }
  /// Of the bodies `of` that bound one together; or of the `skin` of a carved one, which lies at a depth of 0 everywhere.
  std::shared_ptr<const SentInside> sends(const Instant& in, const Made& m, std::span<const Body> of, bool skin) {
    const bool deep = m.says->reads_depth && !skin;
    SentInside::Place low, high;
    low.fill(Extent::kFar), high.fill(-Extent::kFar);
    Bytes key;
    key.put(m.says->hash);
    const auto at = [](const RestPlace& rest, V3 p) {
      std::array<double, 3> o;
      for (std::size_t r = 0; r < 3; ++r) o[r] = rest[4 * r] * double(p.x) + rest[4 * r + 1] * double(p.y) + rest[4 * r + 2] * double(p.z) + rest[4 * r + 3];
      return o;
    };
    for (const Body& b : of) {
      const RestPlace& rest = in.looks[b.look].at_rest;
      key.put(rest);
      if (deep) key.put(hashed(*b.shape));
      const Extent box = b.shape->own_box();
      for (int k = 0; k < 8 && box.any(); ++k) {
        const auto p = at(rest, {k & 1 ? box.hi.x : box.lo.x, k & 2 ? box.hi.y : box.lo.y, k & 4 ? box.hi.z : box.lo.z});
        for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], float(p[a])), high[a] = std::max(high[a], float(p[a]));
      }
    }
    if (!(std::ranges::all_of(low, [](float v) { return std::isfinite(v); }) && std::ranges::all_of(high, [](float v) { return std::isfinite(v); })) || low[0] > high[0]) return nullptr;
    key.put(low), key.put(high), key.put(std::uint8_t(deep));
    auto& had = sends_[ir::blake3(key.bytes)];
    if (had) return had;
    std::shared_ptr<const BodyDepth> depth;
    if (deep) {
      std::vector<BodyDepth::Triangle> all;
      for (const Body& b : of) {
        const RestPlace& rest = in.looks[b.look].at_rest;
        const double det = rest[0] * (rest[5] * rest[10] - rest[6] * rest[9]) - rest[1] * (rest[4] * rest[10] - rest[6] * rest[8]) + rest[2] * (rest[4] * rest[9] - rest[5] * rest[8]);
        const bool turned = b.inwards != (det < 0);
        for (const auto& [i, j, k] : b.shape->triangles) all.push_back({at(rest, b.shape->own()[i]), at(rest, b.shape->own()[turned ? k : j]), at(rest, b.shape->own()[turned ? j : k])});
      }
      depth = std::make_shared<const BodyDepth>(std::move(all));
    }
    return had = std::make_shared<const SentInside>(m.says, low, high, std::move(depth));
  }
  /// How strongly what is carved out of a Matter glows by itself, in the mean over places all over its skin: by it a point of its light is
  /// asked for. What it glows with that no place met is found by the ways that light comes from alone.
  static float told(const Body& b, const Look& look) {
    if (!look.skin.sends) return 0;
    b.shape->measure();
    const auto& areas = b.shape->areas;
    if (areas.empty() || !(areas.back() > 0)) return 0;
    constexpr int kPlaces = 64;
    float all = 0;
    for (int n = 0; n < kPlaces; ++n) {
      const double to = (n + .5) / kPlaces * areas.back();
      const std::size_t t = std::min<std::size_t>(std::size_t(std::ranges::upper_bound(areas, to) - areas.begin()), areas.size() - 1);
      const auto& [i, j, k] = b.shape->triangles[t];
      // Along the triangle by how far in it that lies, and across it by turns: a wall of two triangles is looked at all over too.
      const double before = t ? areas[t - 1] : 0, s = std::sqrt(std::clamp((to - before) / std::max(areas[t] - before, 1e-300), 0., 1.)), u = std::fmod(n * std::numbers::phi, 1.);
      const V3 at = b.shape->own()[i] * float(1 - s) + b.shape->own()[j] * float(s * (1 - u)) + b.shape->own()[k] * float(s * u);
      const SentInside::Sent said = look.skin.sends->at(rested(look.at_rest, at));
      all += luminance(V3{said.light[0], said.light[1], said.light[2]}) / kPlaces;
    }
    return all;
  }
  /// The colour of a body's cut faces, and in `look` the light that they send: as render/cuts has them (Faced).
  V3 inner(const NodePrep& p, const EvaluatedNode& n, const Shape& shape, Look& look) {
    const auto mean = [](const std::shared_ptr<const Pressed>& p) { return p ? p->picture->mean : V3{1, 1, 1}; };
    const auto stated = [&](std::size_t k) -> std::optional<V3> {  // by its Inside
      if (p.inside_values[k] == kNone) return std::nullopt;
      return v3(n.paints->shader[p.value_at(p.inside_values[k])]);
    };
    const auto color_in = stated(0), light_in = stated(2);
    V3 color = look.color;
    look.inner_glow = look.glow * mean(look.glows);
    // Its own Matter, or that of the skin, where no colour is stated for the inside that the type would never look at.
    const bool said = color_in || p.base.states(std::size_t(P::CutColor)) || p.track[std::size_t(P::CutColor)] >= 0;
    if (p.matter >= 0) look.inside.says = made(std::uint32_t(p.matter), p, n);
    const bool untold = p.matter >= 0 && says_ && !look.inside.says;  // as bright as stated, and no colour: as a skin's
    if (p.matter < 0 && look.skin.says && (!said || look.skin.says->uses_base)) look.inside.says = look.skin.says;
    look.inner_rough = std::clamp(float(n[P::Roughness][0]), 0.f, 1.f), look.inner_metal = untold ? 0 : std::clamp(float(n[P::Metalness][0]), 0.f, 1.f);
    const auto as_told = [&](V3 c) {
      if (!untold) return c;
      const float grey = luminance(to_light(c));
      return look.inner_glow = look.inner_light = {}, V3{grey, grey, grey};
    };
    if (said) {
      color = color_in ? *color_in : v3(n[P::CutColor]);
      look.inner_glow = color * std::max({look.inner_glow.x, look.inner_glow.y, look.inner_glow.z});
    }
    if (light_in) look.inner_glow = {}, look.inner_light = look.mute ? V3{} : *light_in;
    if (said || look.shader) return as_told(color);
    if (!shape.colors.empty()) {
      V3 sum;
      for (const V3& c : shape.colors) sum = sum + c;
      sum = sum * (1 / float(shape.colors.size()));
      color = look.palette ? mix(color, sum, look.share) : color * sum;
    }
    return as_told(color * mean(look.pressed));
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
      Shape* shape = p.forms ? nullptr : p.surface ? formula(i, p, now) : p.mesh ? mesh(i, p, n) : p.shape || p.skin ? posed(i, p, n, now, out) : nullptr;
      if (!shape && !p.forms) continue;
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

  // One CPU column plan per use, kept through a stretch of frames. RowColumns works the dependency
  // graph in lanes, reusing every column whose time, reads and samples are unchanged.
  struct Batch {
    std::vector<std::uint32_t> columns;
    std::shared_ptr<const RowColumns> program;
    RowColumns::Kept kept;
    struct Source { const double* data; std::uint32_t width; };
    std::map<std::uint32_t, Source> values;

    void prepare(const SceneEvaluator::Impl& e, std::uint32_t table, const RowTables::Instant& at, const std::vector<std::uint32_t>& wanted) {
      if (columns != wanted) {
        columns = wanted;
        values.clear();
        kept = {};
        std::vector<std::pair<std::uint32_t, std::uint32_t>> inputs;
        for (const auto c : columns) inputs.emplace_back(table, c);
        std::string error;
        program = RowColumns::make(e.rows, e.graph, inputs, kNone, error);
      }
      if (!program) return;
      program->at(at, kept);
      for (std::size_t k = 0; k < columns.size(); ++k) values[columns[k]] = {program->values(k, kept), program->width(k)};
    }
    bool read(const RowTables& tables, std::uint32_t table, const RowTables::Instant& at, std::uint32_t row, std::uint32_t column, std::span<double> to) const {
      if (!program) return tables.value(table, column, row, at, to);
      const auto [data, width] = values.at(column);
      std::copy_n(data + std::size_t(row) * width, width, to.data());
      return true;
    }
  };
  std::map<std::uint32_t, Batch> batches_, arguments_;

  std::size_t arguments(Instant& in) {
    if (in.shader_stamp) return *in.shader_stamp;
    std::size_t h = 0;
    for (const auto& d : in.deferred) {
      if (d.rows.empty()) continue;
      const auto at = d.at();
      Batch& batch = arguments_[d.surface];
      batch.prepare(e_, d.table, at, d.columns);
      for (const auto row : d.rows)
        for (const auto c : d.columns) {
          std::array<double, 4> v{};
          batch.read(*e_.rows, d.table, at, row, c, v);
          h = stir(h, c);
          for (const double x : v) h = stir(h, std::bit_cast<std::uint64_t>(x));
        }
    }
    in.shader_stamp = h;
    return h;
  }
  bool same_arguments(Instant& a, Instant& b) {
    // Equal inputs and the same selection of rows imply equal answers; the converse isn't true.
    const auto same = [&](const WatchedShader& x, const WatchedShader& y) {
      if (x.surface != y.surface || x.columns != y.columns || x.rows != y.rows) return false;
      for (const auto c : x.columns)
        if (e_.rows->key(x.table, c, x.at()) != e_.rows->key(y.table, c, y.at())) return false;
      return true;
    };
    return std::ranges::equal(a.deferred, b.deferred, same) || arguments(a) == arguments(b);
  }

  template <class Wear>
  void copies(std::uint32_t node, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& of, const std::map<std::uint32_t, Shape*>& worn,
              const EvaluatedScene& now, Instant& out, Wear&& wear) {
    const auto* c = package_.package()->composition()->nodes()->Get(node)->kind_as_Copies();
    const auto [time, reads] = e_.taken_by(node, now);
    const RowTables::Instant at = rows_at(time, reads, now.nodes[node].along);
    const RowTable* table = e_.rows ? e_.rows->table(c->table()) : nullptr;
    if (!table) return;
    const auto& copies = *e_.nodes[node].copies;
    const bool unplaced = copies.places && copies.places->plan.made;
    if (watching_ && (unplaced || (copies.looks && copies.looks->plan.made))) out.card_rows.emplace(node, evaluator_.copied_rows(node, now));
    if (unplaced) {
      untold_rows_[node] = true;
      return;
    }
    struct Part {
      std::uint32_t surface, look, child, color, glow, metal, rough, opacity;
      Mat4 below;
      std::vector<std::pair<std::uint32_t, std::uint32_t>> own;  // the numbers of its shader that each copy has, and their columns
    };
    // Keep each of the known contributions, e.g. a copy still emits light when its roughness is unknown.
    const auto known = [&](std::uint32_t column) {
      if (!copies.looks || !copies.looks->plan.needs_card(c->table(), column)) return column;
      untold_rows_[node] = false;
      return kNone;
    };
    std::vector<Part> parts;
    for (const auto& [i, l] : of) {
      Mat4 below = kIdentity;
      for (std::uint32_t j = i; j != node; j = std::uint32_t(e_.nodes[j].parent)) below = multiply(now.nodes[j].local, below);
      const bool shader = out.looks[l].shader;
      const Left left = shader ? left_by(std::uint32_t(e_.nodes[i].shader)) : Left{};
      const auto own = [&](P p, bool read) { return read ? known(e_.rows->own(i, p)) : kNone; };
      parts.push_back({i, l, e_.nodes[i].child, own(P::BaseColor, true), own(P::Emission, !shader || left.light), own(P::Metalness, !shader || left.matter), own(P::Roughness, !shader || left.matter), own(P::Opacity, true), below, {}});
      if (out.looks[l].worn >= 0)
        for (const std::uint32_t v : e_.nodes[std::size_t(e_.nodes[i].shader)].children)
          if (const std::uint32_t column = known(e_.rows->own(v, P::ShaderElement)); column != kNone) parts.back().own.push_back({v, column});
    }
    const std::size_t first = out.deferred.size();
    std::vector<std::uint32_t> wanted;
    for (const auto column : {c->place(), c->turn(), c->size(), c->shown(), c->which()})
      if (column != kNone) wanted.push_back(column);
    std::shared_ptr<const WatchedShader::When> when;
    if (watching_ && std::ranges::any_of(parts, [](const Part& p) { return !p.own.empty(); }))
      when = std::make_shared<const WatchedShader::When>(WatchedShader::When{time, {reads.begin(), reads.end()}, now.nodes[node].along});
    for (const Part& p : parts) {
      for (const auto column : {p.color, p.glow, p.metal, p.rough, p.opacity})
        if (column != kNone) wanted.push_back(column);
      if (watching_) {
        WatchedShader& d = out.deferred.emplace_back(WatchedShader{c->table(), p.surface, {}, {}, when});
        for (const auto& field : p.own) d.columns.push_back(field.second);
      } else {
        for (const auto& field : p.own) wanted.push_back(field.second);
      }
    }
    Batch& batch = batches_[node];
    batch.prepare(e_, c->table(), at, wanted);
    const auto sample = e_.rows->moment(c->table(), at);
    const auto value_of = [&](std::uint32_t row, std::uint32_t column, std::span<double> to) { return column == kNone || batch.read(*e_.rows, c->table(), at, row, column, to); };
    std::vector<std::pair<std::uint32_t, double>> there_are;  // the rows that show something, and which of the things
    for (std::uint32_t row = 0; row < table->rows(); ++row) {
      double shown = 1, which = 0;
      if (table->there(row, sample) && value_of(row, c->shown(), {&shown, 1}) && std::isfinite(shown) && shown != 0 && value_of(row, c->which(), {&which, 1})) there_are.emplace_back(row, std::nearbyint(which));
    }
    // Of a surface in a row's copy; nothing where it doesn't show there, by copies.slang's looked.
    const auto opacity_of = [&](std::uint32_t surface, std::uint32_t look, std::uint32_t row) -> std::optional<float> {
      const std::uint32_t column = known(e_.rows->own(surface, P::Opacity));
      double own = 1;
      if (column == kNone) return out.looks[look].opacity;
      if (!value_of(row, column, {&own, 1}) || !std::isfinite(own)) return std::nullopt;
      const float all = out.looks[look].opacity * std::clamp(float(own), 0.f, 1.f);
      return opacity_shows(all) ? std::optional(all) : std::nullopt;
    };
    const std::map<std::uint32_t, Formed> formed = forms(c->table(), of, at, there_are, now, out, opacity_of);
    for (const auto& [row, which] : there_are) {
      const auto value = [&, row = row](std::uint32_t column, std::span<double> to) { return value_of(row, column, to); };
      std::array<double, 3> place{}, size{1, 1, 1};
      std::array<double, 4> turn{0, 0, 0, 1};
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
        if (double(p.child) != which) continue;
        std::uint32_t look = p.look;
        std::array<double, 3> own{};
        const std::optional<float> opacity = opacity_of(p.surface, p.look, row);
        if (!opacity) continue;
        const auto other = [&]() -> Look& {
          if (look == p.look) out.looks.push_back(Look(out.looks[look])), look = std::uint32_t(out.looks.size() - 1);
          return out.looks[look];
        };
        if (p.opacity != kNone) other().opacity = *opacity;
        if (p.color != kNone && value(p.color, own)) other().color = {float(own[0]), float(own[1]), float(own[2])};
        if (p.glow != kNone && value(p.glow, own)) {
          if (!out.looks[look].unlit && !stood_for(p.surface)) other().glow = {float(own[0]), float(own[1]), float(own[2])}, strong_[p.surface] = std::max(strong_[p.surface], luminance(to_light(out.looks[look].glow)));
        }
        if (p.metal != kNone && value(p.metal, {own.data(), 1})) other().metal = std::clamp(float(own[0]), 0.f, 1.f);
        if (p.rough != kNone && value(p.rough, {own.data(), 1})) other().rough = std::clamp(float(own[0]), 0.f, 1.f);
        if (!watching_ && !p.own.empty()) {
          std::vector<SurfaceAnswers::Own> all;
          for (const auto& [node, column] : p.own)
            if (std::array<double, 4> v{}; value(column, std::span(v).first(e_.rows->width(c->table(), column)))) all.push_back({node, v});
          other().own = std::make_shared<const std::vector<SurfaceAnswers::Own>>(std::move(all));
        }
        const auto bent = formed.find(p.surface);
        Shape* const shape = bent == formed.end() ? worn.at(p.surface) : bent->second.of_row(row);
        if (!shape) continue;
        const auto before = out.bodies.size();
        wear(shape, look, p.surface, multiply(there, p.below));
        // A singular transform (for instance size zero) leaves no body. Two coincident
        // copies can take turns being visible with only their shader arguments to tell them apart.
        if (watching_ && !p.own.empty() && out.bodies.size() != before)
          out.deferred[first + std::size_t(&p - parts.data())].rows.push_back(row);
      }
    }
  }

  /// Of a copied surface whose copies have forms of their own: the shapes of those that some row shows, one for several of them where
  /// they are many. Light that is sent on is soft, and the forms of a table are of a kind.
  struct Formed {
    const RowForms* forms = nullptr;
    std::vector<Shape*> shapes;  // by form; null: no row shows it
    Shape* of_row(std::uint32_t row) const { return shapes[forms->of_row.empty() ? row : forms->of_row[row]]; }
  };
  static constexpr std::uint64_t kSentForms = 64, kSentPoints = 1u << 20;  // the most of them, and of their points
  template <class Opacity>
  std::map<std::uint32_t, Formed> forms(std::uint32_t table, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& of, const RowTables::Instant& at,
                                        const std::vector<std::pair<std::uint32_t, double>>& rows, const EvaluatedScene& now, Instant& out, Opacity&& opacity_of) {
    std::map<std::uint32_t, Formed> all;
    for (const auto& [i, look] : of) {
      const NodePrep& p = e_.nodes[i];
      if (!p.forms) continue;
      std::map<std::uint32_t, std::uint32_t> asked;  // a form that is shown, and a row that has it
      for (const auto& [row, which] : rows)
        if (which == double(p.child) && opacity_of(i, look, row)) asked.emplace(p.forms->of_row.empty() ? row : p.forms->of_row[row], row);
      Formed& to = all[i];
      to.forms = p.forms.get(), to.shapes.resize(p.forms->count);
      const std::size_t most = std::size_t(std::clamp<std::uint64_t>(kSentPoints / std::max(1u, p.shape->vertices), 1, kSentForms)), apart = std::max<std::size_t>(1, (asked.size() + most - 1) / most);
      std::vector<double> followed;
      Shape* shape = nullptr;
      std::size_t k = 0;
      for (const auto& [form, row] : asked) {
        if (k++ % apart == 0) {
          std::vector<double> numbers;
          for (const RowForms::Use& u : p.form_uses) {
            std::vector<double> of_row(e_.rows->width(table, p.forms->columns[u.value]));
            e_.rows->value(table, p.forms->columns[u.value], row, at, of_row);
            numbers.push_back(of_row[u.component]);
          }
          followed.push_back(double(form)), followed.insert(followed.end(), numbers.begin(), numbers.end());
          shape = watching_ ? nullptr : posed(i, p, now.nodes[i], now, out, std::move(numbers));
        }
        to.shapes[form] = shape;
      }
      if (watching_) std::ranges::fill(to.shapes, posed(i, p, now.nodes[i], now, out, std::move(followed)));
    }
    return all;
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
  const ir::Blobs* blobs_;
  const SceneSays* says_;  // of what bodies are made of; null: nobody can ask those shaders
  /// The shaders' answers, which one thread at a time asks for a Call; and so do those that watch.
  struct Asked {
    explicit Asked(std::unique_ptr<SurfaceAnswers> all) : of(std::move(all)) {}
    std::mutex lock;
    const std::unique_ptr<SurfaceAnswers> of;
    std::shared_ptr<const SurfaceAnswers::Call> call(std::uint32_t surface, const EvaluatedScene& now) {
      const std::lock_guard hold(lock);
      return of ? of->call(surface, now) : nullptr;
    }
  };
  std::shared_ptr<Asked> answers_;
  std::uint64_t left_ = kAskSteps, steps_ = 0;  // of the steps, and those that were taken
  std::size_t asked_ = 0;           // points
  std::map<std::uint32_t, double> cost_;            // by surface: the steps that a point of it took last
  std::map<std::uint32_t, std::uint64_t> dearest_;  // and the most that one took
  std::map<std::uint32_t, AnswerCells> said_;       // and all that it said then
  std::map<const Shape*, bool> closed_;
  std::map<std::uint32_t, Left> left_by_;  // by the Shader node
  bool watching_ = false;
  struct Watched {
    std::vector<double> follows;
    bool odd = false;
    std::array<Shape, 2> shapes;
  };
  std::map<std::uint32_t, Watched> watched_;
  double aspect_ = 16. / 9;
  bool placed_ = false;
  std::array<double, 3> origin_{};
  std::vector<std::uint32_t> surfaces_, lights_, lamps_, shines_;
  std::vector<float> strong_;  // by node: the most that it shone so far by what the scene states, of which `digest` tells
  std::vector<float> asked_strong_;  // and by what its shader answered, which follows from the instants before: who finds what is kept asks none
  std::map<ir::Hash, std::shared_ptr<const SentInside>> sends_;  // by all that one is made of
  std::set<std::uint32_t> untold_;
  std::map<std::uint32_t, bool> untold_rows_;  // by Copies node: true if the placement, false if only the look
  std::map<const void*, HashOnce> held_;  // of its shapes and pictures
  std::map<std::uint32_t, std::size_t> bounding_;  // by the first Surface of a body that is cut: how many bound it
  std::vector<V3> stands_;  // while frames are only watched: where the surfaces are at the first
  std::vector<std::unique_ptr<Shape>> shapes_;  // all of them stay: an instant's bodies name them
  std::vector<Shape*> fresh_;
  std::map<std::pair<std::uint32_t, ir::Hash>, Shape*> posed_;  // by the node, and what its pose follows
  std::map<std::pair<ir::Hash, std::uint32_t>, std::pair<std::vector<double>, Shape*>> meshes_;  // with what a scale on it follows (scale_now)
  std::map<std::uint32_t, std::pair<std::vector<double>, Shape*>> formulas_;
  std::map<std::pair<ir::Hash, bool>, std::shared_ptr<const Picture>> pictures_;
  std::map<std::uint32_t, std::vector<std::shared_ptr<const Pressed>>> pressed_;
};

// -- the rays ---------------------------------------------------------------------------------------------------------------

struct Matter {
  V3 matte, mirror, glow;  // `mirror`: of light that comes and goes straight
  float rough = .5f;
  float grazing = 1;       // and of light that grazes it
  V3 told;  // light that its shader says or that is stated for its inside, in the place of `glow` or of a share of it; not for a unit of a Shine, as that may be
};

/// How much of an even light a gloss gives back at one bounce (docs' 3d-light-definition, "The surface"), by its width and by the cosine of
/// the way it is seen along: F is f0 + (f90 - f0) (1 - v.h)^5, so it is f0 straight + f90 grazing.
class Gloss {
 public:
  struct Back {
    float straight = 1, grazing = 0;
  };
  Back at(float width, float cosine) const {
    const float x = std::sqrt(std::clamp(width, 0.f, 1.f)) * (kWide - 1), y = std::sqrt(std::clamp(cosine, 0.f, 1.f)) * (kAcross - 1);
    const std::size_t i = std::min(std::size_t(x), kWide - 2), j = std::min(std::size_t(y), kAcross - 2);
    const float u = x - float(i), v = y - float(j);
    const auto of = [&](float Back::*part) { return (of_[i][j].*part * (1 - v) + of_[i][j + 1].*part * v) * (1 - u) + (of_[i + 1][j].*part * (1 - v) + of_[i + 1][j + 1].*part * v) * u; };
    return {of(&Back::straight), of(&Back::grazing)};
  }
  static const Gloss& whole() {
    static const Gloss made;
    return made;
  }

  /// Of light from `l` seen from `v`, both unit and off the surface: D V at a width, where `z` is n.h.
  static float lobe(float width, float z, float in, float out) {
    const float square = width * width, round = z * z * (square - 1) + 1;
    return square / (std::numbers::pi_v<float> * round * round) * between(width, in, out);
  }
  static float between(float width, float in, float out) {  // V
    const float square = width * width;
    return .5f / (in * std::sqrt(out * out * (1 - square) + square) + out * std::sqrt(in * in * (1 - square) + square));
  }
  /// The way that a slope lies which something sees along `v` (n is z), by how much of each it sees; Heitz 2018.
  static V3 slope(V3 v, float width, float u1, float u2) {
    const V3 h = unit(V3{width * v.x, width * v.y, v.z});
    const float flat = h.x * h.x + h.y * h.y;
    const V3 x = flat > 0 ? V3{-h.y, h.x, 0} * (1 / std::sqrt(flat)) : V3{1, 0, 0}, y = cross(h, x);
    const float r = std::sqrt(u1), a = 2 * std::numbers::pi_v<float> * u2, p = r * std::cos(a), s = .5f * (1 + h.z);
    const float q = (1 - s) * std::sqrt(std::max(0.f, 1 - p * p)) + s * r * std::sin(a);
    const V3 at = x * p + y * q + h * std::sqrt(std::max(0.f, 1 - p * p - q * q));
    return unit(V3{width * at.x, width * at.y, std::max(at.z, 1e-6f)});
  }

 private:
  static constexpr std::size_t kWide = 24, kAcross = 24;
  Gloss() {
    constexpr int kSide = 24;
    for (std::size_t i = 0; i < kWide; ++i)
      for (std::size_t j = 0; j < kAcross; ++j) {
        const float x = float(i) / (kWide - 1), y = float(j) / (kAcross - 1), width = std::max(x * x, .002f), z = std::max(y * y, 1e-3f);
        const V3 v{std::sqrt(1 - z * z), 0, z};
        double straight = 0, grazing = 0;
        for (int a = 0; a < kSide; ++a)
          for (int b = 0; b < kSide; ++b) {
            const V3 h = slope(v, width, (float(a) + .5f) / kSide, (float(b) + .5f) / kSide), l = h * (2 * dot(v, h)) - v;
            if (!(l.z > 0)) continue;
            const float part = seen(width, l.z, z), far = std::pow(1 - std::clamp(dot(v, h), 0.f, 1.f), 5.f);
            straight += double(part * (1 - far)), grazing += double(part * far);
          }
        of_[i][j] = {float(straight / (kSide * kSide)), float(grazing / (kSide * kSide))};
      }
  }

 public:
  /// Of the light along a way that `slope` gave, how much isn't kept off by the slopes on its way out: G2 / G1.
  static float seen(float width, float in, float out) {
    const float square = width * width, of_out = out + std::sqrt(square + (1 - square) * out * out);  // 2 out / it is G1
    return 2 * in * between(width, in, out) * of_out;
  }

 private:
  std::array<std::array<Back, kAcross>, kWide> of_;
};

class Tracer {
 public:
  explicit Tracer(const Instant& in) : in_(in) {}

  /// What is met: all that is `Seen`; what the scene's light falls on, which sends it `Back`; what casts shadows and `Shuts` a way.
  /// `Between`, `Way`: whether there is one of the last two at all before `far`.
  enum class Of { Seen, Back, Between, Shuts, Way };
  static bool any_does(Of of) { return of == Of::Between || of == Of::Way; }
  /// The first thing met past `from`. What is partly open is met by chance.
  /// `lamp`: in the way of whose light, by its node.
  Hit meet(V3 from, V3 way, float far, Of of, Random& r, std::uint32_t lamp = kNone) const {
    Hit best;
    best.t = far;
    walk(in_.tree, from, way, far, [&](std::uint32_t first, std::uint32_t count, float until) {
      for (std::uint32_t i = first; i < first + count; ++i) {
        const std::uint32_t id = in_.tree.order[i];
        const Body& b = in_.bodies[id];
        const Look& look = in_.looks[b.look];
        if (of == Of::Back || of == Of::Between ? look.unlit : of != Of::Seen && look.passed()) continue;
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
            if (any_does(of)) return until = -1;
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
  /// On the side where `way` comes from. `x`: where that is.
  Matter matter(const Hit& h, V3 way, V3 x) const {
    const Look& l = look(h);
    const Body& b = in_.bodies[h.body];
    // A cut face is as `inner` has it: a shader is asked about what has triangles.
    if (const SurfaceAnswer* a = h.cut ? nullptr : answer(h, way); a && a->known) return {lit(a->matte), lit(a->mirror), lit(a->glow), a->rough, std::ranges::max(a->mirror) > 0 ? 1.f : 0.f, {}};
    V3 color = l.color, glow = l.worn >= 0 ? V3{} : l.glow;
    float metal = l.metal, rough = l.rough;
    if (h.cut) color = l.inner, glow = l.inner_glow, rough = l.inner_rough, metal = l.inner_metal;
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
    V3 told = h.cut ? to_light(l.inner_light) : V3{};
    if (const auto& sends = (h.cut ? l.inside : l.skin).sends) {
      V3 own = b.to_own.point(x);
      if (!h.cut && !b.shape->rests.empty()) {
        const auto& [i, j, k] = b.shape->triangles[h.triangle];
        own = b.shape->rests[i] * (1 - h.b - h.c) + b.shape->rests[j] * h.b + b.shape->rests[k] * h.c;
      }
      const SentInside::Sent s = sends->at(rested(l.at_rest, own));
      color = V3{s.color[0], s.color[1], s.color[2]} + color * (1 - s.colors);
      told = l.mute ? V3{} : V3{s.light[0], s.light[1], s.light[2]} + told * (1 - s.lights);
      glow = glow * (1 - s.lights);
    }
    return {color * (1 - metal), color * metal + V3{1, 1, 1} * (std::min(.04f * l.gloss, 1.f) * (1 - metal)), glow, rough, std::min(l.gloss, 1.f) * (1 - metal) + metal, told};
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
      if (any_does(of)) return void(until = -1);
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
    if (closed_.try_emplace(s).second || (s->areas.empty() && std::ranges::find(fresh, s, &std::pair<Shape*, bool>::first) == fresh.end())) fresh.push_back({s, false});  // a pose is made anew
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
  const std::vector<V3>& rests = shape.own();
  const V3 own = rests[at[0]] * w[0] + rests[at[1]] * w[1] + rests[at[2]] * w[2];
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
  if (!shape.rests.empty()) {
    const V3 a = rests[at[1]] - rests[at[0]], c = rests[at[2]] - rests[at[0]];
    out.own_x = three(a * go[0][0] + c * go[0][1]), out.own_y = three(a * go[1][0] + c * go[1][1]);
  }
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
  const std::size_t corners = shape.points.size();
  if (!p.mesh) {  // a pose, whose corners' numbers `make` has put with its points
    if (!shape.uvs[0].empty()) pair([&](std::uint32_t i, std::size_t c) { return shape.uvs[0][i][c]; }, out.uv, out.uv_x, out.uv_y);
    out.color[3] = shape.colors.empty() ? 0 : 1;
    for (std::size_t i = 0; i < 3 && !shape.colors.empty(); ++i)
      for (int k = 0; k < 3; ++k) {
        const float there = shape.colors[at[i]][k];
        out.color[std::size_t(k)] += w[i] * there, out.color_x[std::size_t(k)] += by[0][i] * there, out.color_y[std::size_t(k)] += by[1][i] * there;
      }
    for (std::size_t i = 0; i < 3 && !shape.values.empty(); ++i) out.value += w[i] * shape.values[at[i]], out.value_x += by[0][i] * shape.values[at[i]], out.value_y += by[1][i] * shape.values[at[i]];
    return out;
  }
  const S::MeshData& mesh = *p.mesh;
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
    asked_strong_[worn.node] = std::max(asked_strong_[worn.node], luminance(glow));
    for (Look& l : in.looks)
      if (l.worn == int(w)) l.glow = glow, l.through = through;
  }
}

bool Gatherer::shader_shines(Instant& in, std::uint32_t turn) {
  if (std::ranges::none_of(in.looks, [](const Look& l) { return l.worn >= 0; })) return false;
  fill(in);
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
  release(in);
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

struct Receiver {
  bool any = false;
  V3 x, n;
  Matter is;
  float scale = 1;
};

/// What comes to each receiver. The caller chooses the points, with the same random stream
/// as the rays from each so that any draws for a partly open surface count as before.
template <class Find>
Seen at_receivers(const Instant& in, float exposure, std::uint32_t first, std::uint32_t points, std::uint32_t rays, unsigned threads, Find find) {
  const Tracer tracer(in);
  const std::size_t L = in.lamps.size(), lights = in.much.size();
  std::vector<Receiver> got(points);
  std::vector<float> free(std::size_t(points) * rays);
  std::vector<V3> ways(std::size_t(points) * rays);
  std::vector<V3> sent(std::size_t(points) * lights);
  constexpr std::uint32_t kBatch = 32;
  each((points + kBatch - 1) / kBatch, threads, [&](std::size_t batch) {
    for (std::uint32_t i = std::uint32_t(batch) * kBatch; i < std::min(points, (std::uint32_t(batch) + 1) * kBatch); ++i) {
      Random r(first + i);
      Receiver& p = got[i];
      p = find(tracer, i, r);
      if (!p.any) continue;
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
      const std::uint64_t point = first + i;
      for (std::uint32_t k = 0; k < rays; ++k) {
        r = Random(point * 1024 + k + (std::uint64_t(1) << 40));  // its own, so that where one ends says nothing of the next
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
          const auto shone = [&](const Hit& hit, V3 along, V3 x, V3 light) {
            const Matter m = tracer.matter(hit, along, x);
            const float throws = tracer.throws(hit, mirrored ? dull : 1);
            V3& to = e[tracer.shine(hit) < 0 ? L + 3 : L + 5 + std::size_t(tracer.shine(hit))];
            to = to + light * m.glow * throws;
            e[L + 3] = e[L + 3] + light * m.told * throws;
          };
          if (const auto from = mirrored ? std::nullopt : tracer.ask(r)) {
            const V3 q = from->second - o;
            const float square = dot(q, q), far = std::sqrt(square);
            const V3 to = q * (1 / far);
            const float mine = dot(n, to), its = std::fabs(dot(tracer.normal(from->first, to), to));
            if (mine > 0 && its > 1e-6f && square > 0) {
              const float asked = tracer.asked(from->first) * square / its, found = mine * std::numbers::inv_pi_v<float>;
              const float light = tracer.opacity(from->first, to) * found / (asked + found);
              if (light > 0 && !tracer.meet(o, to, far * .9999f, Tracer::Of::Between, r).any()) shone(from->first, to, from->second, left * light);
            }
          }
          const float facing = dot(n, v);
          const Hit h = tracer.meet(o, v, Extent::kFar, Tracer::Of::Back, r);
          // The light of the sky arrives as if what casts no shadow weren't there, but in a mirror, which shows what is.
          Hit shuts = h;
          if (h.any() && !mirrored && tracer.passed(h)) shuts = tracer.meet(o, v, Extent::kFar, bounce ? Tracer::Of::Way : Tracer::Of::Shuts, r);
          if (bounce == 0) free[std::size_t(i) * rays + k] = shuts.any() ? shuts.t : Extent::kFar, ways[std::size_t(i) * rays + k] = v;
          if (!shuts.any()) {
            e[L + 4] = e[L + 4] + left;
            if (bounce) {
              const auto part = [&](std::size_t k) { return mirrored ? 1 : 1 - in.past[k]; };  // the rest came at once
              if (v.z < 0) e[L + 2] = e[L + 2] + left * part(2);
              else e[L] = e[L] + left * (v.z * part(0)), e[L + 1] = e[L + 1] + left * ((1 - v.z) * part(1));
            }
          }
          if (!h.any()) break;
          const Matter m = tracer.matter(h, v, o + v * h.t);
          {
            const float its = std::fabs(dot(tracer.normal(h, v), v)), asked = tracer.asked(h) * h.t * h.t / std::max(its, 1e-6f), found = facing * std::numbers::inv_pi_v<float>;
            shone(h, v, o + v * h.t, mirrored ? left : left * (found / (asked + found)));
          }
          n = tracer.normal(h, v), o = o + v * h.t, o = o + n * off(o);
          // What it sends on goes about the way that it mirrors by its gloss, which a rough floor has a good deal of where light grazes it, and
          // the rest evenly. Of a lamp's light the gloss is as if it were no smoother than kDullest, or few would ever meet the bright
          // spots that a polished one throws.
          const float width = std::max(m.rough * m.rough, .002f), out = std::max(-dot(n, v), 1e-3f);
          const Gloss::Back back = Gloss::whole().at(width, out);
          const V3 once = m.mirror * back.straight + V3{1, 1, 1} * (m.grazing * back.grazing);
          const float whole = back.straight + back.grazing, root = std::sqrt(whole);
          const auto again = [&](float f0) { return 1 + f0 * (1 / whole - 1) * root / (1 - f0 * (1 - root)); };  // what bounces more than once between its slopes
          const V3 more{again(m.mirror.x), again(m.mirror.y), again(m.mirror.z)};
          const V3 evenly = m.matte * V3{std::max(1 - once.x, 0.f), std::max(1 - once.y, 0.f), std::max(1 - once.z, 0.f)};
          const float matte = luminance(evenly), mirror = luminance(once * more), share = mirror > 0 ? mirror / (matte + mirror) : 0;
          const auto fresnel = [&](float cosine) {
            const float far = 1 - std::clamp(cosine, 0.f, 1.f), by = far * far * far * far * far;
            return (m.mirror * (1 - by) + V3{1, 1, 1} * (m.grazing * by)) * more;
          };
          for (std::size_t l = 0; l < L; ++l) {
            const Lamp& lamp = in.lamps[l];
            if (!lamp.lit || !tracer.lights(lamp.node, h)) continue;
            const auto [much, to, far] = given(lamp, o, n);
            if (!(much > 0)) continue;
            V3 on = evenly;
            if (share > 0) {
              const V3 half = unit(to - v);
              on = on + fresnel(dot(half, to)) * (std::numbers::pi_v<float> * Gloss::lobe(std::max(width, kDullest), dot(n, half), std::max(dot(n, to), 1e-3f), out));
            }
            if (!lamp.casts || !tracer.meet(o, to, far * .9999f, Tracer::Of::Way, r, lamp.node).any()) e[l] = e[l] + left * on * much;
          }
          if (in.past != std::array<float, 3>{}) {  // all that falls on a surface facing there, in a sky that nothing keeps off
            const float z = std::clamp(n.z, -1.f, 1.f), over = 2 * std::numbers::inv_pi_v<float> / 3 * ((std::numbers::pi_v<float> - float(std::acos(double(z)))) * z + std::sqrt(1 - z * z)), up = (1 + z) / 2;
            const V3 falls = left * evenly;
            e[L] = e[L] + falls * (over * in.past[0]), e[L + 1] = e[L + 1] + falls * ((up - over) * in.past[1]), e[L + 2] = e[L + 2] + falls * ((1 - up) * in.past[2]);
          }
          mirrored = share > 0 && r() < share;
          if (mirrored) {
            dull = m.rough;
            const V3 side = unit(cross(n, std::fabs(n.x) < .7f ? V3{1, 0, 0} : V3{0, 1, 0})), other = cross(n, side);
            const float u = r();
            const V3 half = Gloss::slope({-dot(v, side), -dot(v, other), out}, width, u, r()), about = side * half.x + other * half.y + n * half.z;
            way = v - about * (2 * dot(v, about));
            if (!(dot(way, n) > 0)) break;
            left = left * fresnel(dot(way, about)) * (Gloss::seen(width, dot(way, n), out) / share);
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
    out.x.push_back(got[i].x), out.n.push_back(got[i].n), out.matte.push_back(got[i].is.matte), out.mirror.push_back(got[i].is.mirror), out.open.push_back(1), out.toward.push_back(got[i].n), out.exposure.push_back(exposure);
    out.scale.push_back(got[i].scale);
    out.free.insert(out.free.end(), free.begin() + std::ptrdiff_t(i * rays), free.begin() + std::ptrdiff_t((i + 1) * rays));
    out.ways.insert(out.ways.end(), ways.begin() + std::ptrdiff_t(i * rays), ways.begin() + std::ptrdiff_t((i + 1) * rays));
    out.sent.insert(out.sent.end(), sent.begin() + std::ptrdiff_t(i * lights), sent.begin() + std::ptrdiff_t((i + 1) * lights));
  }
  return out;
}

/// `points` receivers evenly over the picture of `eye`, from `first` on of a sequence that never repeats itself.
Seen look_about(const Instant& in, const Eye& eye, std::uint32_t first, std::uint32_t points, std::uint32_t rays, unsigned threads) {
  return at_receivers(in, eye.exposure, first, points, rays, threads, [&](const Tracer& tracer, std::uint32_t i, Random& r) -> Receiver {
    const double fx = (first + i) * .7548776662466927, fy = (first + i) * .5698402909980532;
    const V3 aside = eye.across * (float(fx - std::floor(fx)) - .5f) + eye.down * (float(fy - std::floor(fy)) - .5f);
    const V3 way = unit(eye.lens ? eye.ahead + aside : eye.ahead), from = eye.lens ? eye.from : eye.from + aside;
    const Hit seen = tracer.meet(from, way, Extent::kFar, Tracer::Of::Seen, r);
    if (!seen.any() || tracer.unlit(seen)) return {};
    const V3 x = from + way * seen.t, off = x - eye.from;
    return {true, x, tracer.normal(seen, way), tracer.matter(seen, way, x),
            eye.lens ? std::sqrt(dot(off, off) * dot(eye.down, eye.down)) : std::sqrt(dot(eye.down, eye.down))};
  });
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
  struct Tie {
    std::uint32_t a, b;
    float near, seen;  // how near the two are, against their reaches; how much of the way between what lies about each is free
  };
  std::vector<Tie> ties;  // those near enough to have to do with each other

  /// Finds `ties`, of the points that they were made of.
  void look(const Tracer& tracer, const std::vector<V3>& x, const std::vector<V3>& n, unsigned threads) {
    const std::size_t K = at.size();
    const std::size_t step = std::max<std::size_t>(1, x.size() / std::max<std::size_t>(2048, 32 * K)), many = (x.size() + step - 1) / step;
    std::vector<std::uint32_t> nearest(many);
    each((many + 255) / 256, threads, [&](std::size_t part) {
      for (std::size_t i = part * 256; i < std::min(many, (part + 1) * 256); ++i) {
        float least = Extent::kFar;
        for (std::uint32_t k = 0; k < K; ++k)
          if (const V3 d = x[i * step] - at[k]; dot(d, d) < least) least = dot(d, d), nearest[i] = k;
      }
    });
    std::vector<std::vector<std::uint32_t>> of(K);
    for (std::size_t i = 0; i < many; ++i) of[nearest[i]].push_back(std::uint32_t(i * step));
    ties.clear();
    for (std::uint32_t a = 0; a < K; ++a)
      for (std::uint32_t b = 0; b < a; ++b) {
        const V3 d = at[a] - at[b];
        if (const float near = reach[a] * reach[b] / (dot(d, d) + 1e-12f); near > kApart && !of[a].empty() && !of[b].empty()) ties.push_back({a, b, near, 0});
      }
    Random r(5);
    constexpr std::size_t kWays = 8;
    const auto ends = [&](std::size_t a, std::size_t b) {
      const auto one = [&](std::size_t k) {
        const std::uint32_t i = of[k][std::size_t(r() * float(of[k].size()))];
        return x[i] + n[i] * (.02f * reach[k]);
      };
      const V3 p = one(a);
      return std::pair{p, one(b) - p};
    };
    const auto free = [&](const std::pair<V3, V3>& way, Random& chance) {
      const float far = std::sqrt(dot(way.second, way.second));
      return !(far > 0) || !tracer.meet(way.first, way.second * (1 / far), far * .999f, Tracer::Of::Way, chance).any();
    };
    std::vector<std::pair<V3, V3>> ways;
    for (const Tie& t : ties)
      for (std::size_t w = 0; w < kWays; ++w) ways.push_back(ends(t.a, t.b));
    each((ties.size() + 31) / 32, threads, [&](std::size_t part) {
      Random chance(6 + part);  // for what is partly open
      for (std::size_t k = part * 32; k < std::min(ties.size(), (part + 1) * 32); ++k)
        for (std::size_t w = 0; w < kWays; ++w) ties[k].seen += free(ways[k * kWays + w], chance) ? 1.f / kWays : 0;
    });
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
    const std::size_t step = std::max<std::size_t>(1, points.size() / std::max<std::size_t>(4096, 32 * n));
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
    out.reach_by(p, threads);
    return out;
  }

  /// These and up to `n` more, there where `lack` says that most is missing: one for every `step`th point.
  Places with(const Seen& seen, const std::vector<float>& lack, std::size_t step, std::size_t n, std::uint32_t turn, unsigned threads) const {
    Places out;
    out.at = at;
    const std::size_t many = lack.size(), had = at.size();
    std::vector<V3> p(many);
    std::vector<float> fine(many), far(many, Extent::kFar);
    for (std::size_t i = 0; i < many; ++i) p[i] = seen.x[i * step], fine[i] = 1 / std::max(seen.scale[i * step] * seen.scale[i * step], 1e-12f);
    std::vector<std::uint32_t> of(many);
    const auto nearest = [&](std::size_t from) {  // of the places from there on
      each((many + 255) / 256, threads, [&](std::size_t b) {
        for (std::size_t i = b * 256; i < std::min(many, (b + 1) * 256); ++i)
          for (std::size_t k = from; k < out.at.size(); ++k) {
            const V3 d = p[i] - out.at[k];
            if (const float apart = dot(d, d) * fine[i]; apart < far[i]) far[i] = apart, of[i] = std::uint32_t(k);
          }
      });
    };
    nearest(0);
    Random r(3 + turn);
    while (out.at.size() < had + n) {  // a few at a time, evenly over what is missing yet
      double all = 0;
      for (std::size_t i = 0; i < many; ++i) all += double(far[i] * lack[i]);
      if (!(all > 0)) break;
      const std::size_t from = out.at.size(), some = std::min(had + n - from, n / 16 + 1);
      double until = double(r()) * all / double(some);
      for (std::size_t i = 0; i < many && out.at.size() < from + some; ++i)
        if ((until -= double(far[i] * lack[i])) <= 0) {
          out.at.push_back(p[i]);
          while (until <= 0) until += all / double(some);
        }
      if (out.at.size() == from) break;
      nearest(from);
    }
    for (int round = 0; round < 6; ++round) {  // each new one into the middle of what is missing about it
      std::vector<V3> sum(out.at.size());
      std::vector<float> weight(out.at.size(), 0);
      for (std::size_t i = 0; i < many; ++i) {
        const float w = fine[i] * lack[i];
        sum[of[i]] = sum[of[i]] + p[i] * w, weight[of[i]] += w;
      }
      for (std::size_t k = had; k < out.at.size(); ++k)
        if (weight[k] > 0) out.at[k] = sum[k] * (1 / weight[k]);
      std::ranges::fill(far, Extent::kFar);
      nearest(0);
    }
    out.reach_by(p, threads);
    return out;
  }
  /// These without some.
  Places without(const std::vector<char>& gone, const Seen& seen, std::size_t step, unsigned threads) const {
    Places out;
    for (std::size_t k = 0; k < at.size(); ++k)
      if (!gone[k]) out.at.push_back(at[k]);
    std::vector<V3> p;
    for (std::size_t i = 0; i < seen.size(); i += step) p.push_back(seen.x[i]);
    out.reach_by(p, threads);
    return out;
  }

 private:
  /// How far each reaches, by the points that it is the nearest of and by how near another is.
  void reach_by(const std::vector<V3>& p, unsigned threads) {
    Places& out = *this;
    std::vector<std::uint32_t> of(p.size());
    each((p.size() + 255) / 256, threads, [&](std::size_t b) {
      for (std::size_t i = b * 256; i < std::min(p.size(), (b + 1) * 256); ++i) {
        float best = Extent::kFar;
        for (std::uint32_t k = 0; k < at.size(); ++k)
          if (const V3 d = p[i] - at[k]; dot(d, d) < best) best = dot(d, d), of[i] = k;
      }
    });
    out.reach.clear();
    std::vector<double> square(out.at.size(), 0), many(out.at.size(), 1e-30);
    for (std::size_t i = 0; i < p.size(); ++i) square[of[i]] += double(dot(p[i] - out.at[of[i]], p[i] - out.at[of[i]])), ++many[of[i]];
    for (std::size_t k = 0; k < out.at.size(); ++k) {
      float next = Extent::kFar;
      for (std::size_t j = 0; j < out.at.size(); ++j)
        if (const V3 d = out.at[j] - out.at[k]; j != k) next = std::min(next, dot(d, d));
      out.reach.push_back(std::max({float(std::sqrt(square[k] / many[k])), out.at.size() > 1 ? .35f * std::sqrt(next) : 0, 1e-4f}) * kWithin);
    }
  }
};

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
    for (std::size_t k = 0; k < j; ++k)
      for (std::size_t c = 0; c < columns; ++c) b[j * columns + c] -= row[k] * b[k * columns + c];
    for (std::size_t c = 0; c < columns; ++c) b[j * columns + c] /= row[j];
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

/// By some points, which places count there and how much: most are too far off.
struct Reached {
  std::size_t places = 0;
  std::vector<std::uint32_t> from{0}, place;  // `from`, by point: where its own begin, and at the end how many there are
  std::vector<float> weight;
  Reached() = default;
  Reached(const Places& all, const std::vector<V3>& x, unsigned threads) : places(all.at.size()) {
    constexpr std::size_t kBatch = 256;
    struct Part { std::vector<std::uint32_t> many, place; std::vector<float> weight; };
    std::vector<Part> parts((x.size() + kBatch - 1) / kBatch);
    each(parts.size(), threads, [&](std::size_t b) {
      std::vector<float> w(places);
      for (std::size_t i = b * kBatch; i < std::min(x.size(), (b + 1) * kBatch); ++i) {
        all.weigh(x[i], w);
        const std::size_t before = parts[b].place.size();
        for (std::uint32_t k = 0; k < places; ++k)
          if (w[k] != 0) parts[b].place.push_back(k), parts[b].weight.push_back(w[k]);
        parts[b].many.push_back(std::uint32_t(parts[b].place.size() - before));
      }
    });
    from.reserve(x.size() + 1);
    for (const Part& p : parts) {
      for (const std::uint32_t n : p.many) from.push_back(from.back() + n);
      place.insert(place.end(), p.place.begin(), p.place.end()), weight.insert(weight.end(), p.weight.begin(), p.weight.end());
    }
  }
};

/// The numbers of `places` for `to`, which begins with them, or with as many as it has: what a fit of more places is held towards.
Numbers carried(const Places& places, const Numbers& numbers, const Places& to, std::size_t lights) {
  const std::size_t K = places.at.size();
  Numbers out(lights * to.at.size());
  std::vector<float> w(K);
  for (std::size_t j = 0; j < to.at.size(); ++j) {
    if (j < K) {
      for (std::size_t l = 0; l < lights; ++l) out[l * to.at.size() + j] = numbers[l * K + j];
      continue;
    }
    places.weigh(to.at[j], w);
    for (std::size_t k = 0; k < K; ++k)
      for (std::size_t l = 0; l < lights && w[k] != 0; ++l)
        for (std::size_t c = 0; c < 3; ++c)
          for (std::size_t x = 0; x < kNumbers; ++x) out[l * to.at.size() + j][c][x] += w[k] * numbers[l * K + k][c][x];
  }
  return out;
}

/// The numbers whose blend comes nearest to what seen points got, each point counting by what a difference there would show of
/// the light of `much` that `known` says; without that all alike. Where few points tell they are held towards `known`, else towards
/// the same few numbers for the whole scene. No place says of any way that less than nothing comes from there, or more than
/// one of its points got: a surface that mirrors reads ways that no point faced.
class Fit {
 public:
  Fit(const Places& places, const Reached& there, const Seen& seen, std::size_t lights, unsigned threads, const std::vector<V3>& much, const Numbers* known = nullptr, const std::vector<float>* off = nullptr)
      : K_(places.at.size()), lights_(lights), groups_((lights + kAtOnce - 1) / kAtOnce), points_(seen.size()), threads_(threads), counted_(known), much_(much), towards_(known ? *known : whole(seen, K_, lights)) {
    // By place, the points that it counts at.
    std::vector<std::uint32_t> from(K_ + 1, 0), points(there.place.size()), at(there.place.size());
    for (const std::uint32_t k : there.place) ++from[k + 1];
    for (std::size_t k = 0; k < K_; ++k) from[k + 1] += from[k];
    std::vector<std::uint32_t> next(from.begin(), from.end() - 1);
    for (std::uint32_t i = 0; i < seen.size(); ++i)
      for (std::uint32_t e = there.from[i]; e < there.from[i + 1]; ++e) points[next[there.place[e]]] = i, at[next[there.place[e]]++] = e;
    // And the places that it has to do with, itself the first of them: those that count somewhere beside it, and its neighbours.
    std::vector<std::vector<std::pair<std::uint32_t, float>>> tied(K_);
    for (const Places::Tie& t : places.ties)
      if (const float tie = float(kSmooth) * t.seen * std::min(t.near, 1.f) * t.near; tie > 0) tied[t.a].push_back({t.b, tie}), tied[t.b].push_back({t.a, tie});
    std::vector<std::vector<std::uint32_t>> beside(K_);
    each(K_, threads_, [&](std::size_t k) {
      std::vector<char> is(K_, 0);
      is[k] = 1, beside[k].push_back(std::uint32_t(k));
      const auto add = [&](std::uint32_t j) { if (!is[j]) is[j] = 1, beside[k].push_back(j); };
      for (const auto& [j, tie] : tied[k]) add(j);
      for (std::uint32_t p = from[k]; p < from[k + 1]; ++p)
        for (std::uint32_t e = there.from[points[p]]; e < there.from[points[p] + 1]; ++e) add(there.place[e]);
    });
    row_.push_back(0);
    for (std::size_t k = 0; k < K_; ++k) col_.insert(col_.end(), beside[k].begin(), beside[k].end()), row_.push_back(std::uint32_t(col_.size()));
    // Where the two places' block stands in the other's row.
    std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> in(K_);
    for (std::uint32_t k = 0; k < K_; ++k)
      for (std::uint32_t s = row_[k]; s < row_[k + 1]; ++s) in[col_[s]].push_back({k, s});
    std::vector<std::uint32_t> other(col_.size());
    each(K_, threads_, [&](std::size_t k) {
      std::vector<std::uint32_t> slot(K_);
      for (std::uint32_t s = row_[k]; s < row_[k + 1]; ++s) slot[col_[s]] = s;
      for (const auto& [j, s] : in[k]) other[s] = slot[j];
    });
    // How strongly neighbours are held alike: as a fit of what each point tells of the difference between them, which is as much as kAlike
    // leaves likely. Where the rays' noise is large beside that many points have to tell it.
    firm_.assign(K_, 1);
    if (off)
      for (std::size_t k = 0; k < K_; ++k) {
        double all = 0, square = 0, noise = 0;
        for (std::uint32_t p = from[k]; p < from[k + 1]; ++p) {
          const double w = double(there.weight[at[p]]), is = double((*off)[points[p]]);
          all += w, square += w * w, noise += w * is * is;
        }
        if (all > 0) firm_[k] = float(std::sqrt(noise / all / square) / kAlike);
      }
    tie_.assign(col_.size(), 0);
    for (std::size_t k = 0; k < K_; ++k)
      for (std::size_t j = 0; j < tied[k].size(); ++j) tie_[row_[k] + 1 + j] = tied[k][j].second;

    // What each point says, a colour at a time: its five factors by each other, and by what of the light it got.
    std::vector<std::array<float, 16>> square(seen.size());
    std::vector<float> got(seen.size() * kNumbers * lights_);
    for (Side& side : sides_)
      for (std::size_t c = 0; c < 3; ++c) side.of[c].assign(col_.size(), {}), side.to[c].assign(K_ * kNumbers * kAtOnce * groups_, 0);
    for (std::size_t c = 0; c < 3; ++c) {
      // The light that is known, of all lights together.
      std::vector<std::array<float, kNumbers>> field(K_, std::array<float, kNumbers>{});
      for (std::size_t l = 0; l < lights_; ++l)
        for (std::size_t k = 0; k < K_; ++k)
          for (std::size_t x = 0; x < kNumbers; ++x) field[k][x] += much[l][int(c)] * towards_[l * K_ + k][c][x];
      const float eye = float(ir::kLightWeights[c]);
      each((seen.size() + 255) / 256, threads_, [&](std::size_t batch) {
        for (std::size_t i = batch * 256; i < std::min(seen.size(), (batch + 1) * 256); ++i) {
          auto one = counts(seen.toward[i], seen.open[i], seen.matte[i][int(c)]);
          float count = 1;
          if (known) {
            // Where the surface reads no more than it would with nothing near it (off_by), that is what the point tells of. Told otherwise it
            // would leave the colours of a contact shadow to chance, each a small difference of large numbers.
            const float by = one[0] * lifted(seen.open[i], seen.matte[i][int(c)]) / std::max(seen.open[i], 1e-4f);
            const std::array<float, kNumbers> free{by, by * seen.n[i].x, by * seen.n[i].y, by * seen.n[i].z, 0};
            float is = 0, most = 0;
            for (std::uint32_t e = there.from[i]; e < there.from[i + 1]; ++e)
              for (std::size_t x = 0; x < kNumbers; ++x) is += there.weight[e] * one[x] * field[there.place[e]][x], most += there.weight[e] * free[x] * field[there.place[e]][x];
            if (most < is) one = free, is = most;
            const float shade = (seen.matte[i][int(c)] + seen.mirror[i][int(c)]) * seen.exposure[i];
            count = eye * shade * rises(shade * std::max(is, 0.f)), count *= count;
          }
          for (std::size_t x = 0, at = 0; x < kNumbers; ++x)
            for (std::size_t y = 0; y <= x; ++y) square[i][at++] = count * one[x] * one[y];
          for (std::size_t x = 0; x < kNumbers; ++x)
            for (std::size_t l = 0; l < lights_; ++l) got[(i * kNumbers + x) * lights_ + l] = count * one[x] * seen.sent[i * lights_ + l][int(c)];
        }
      });
      // And no place sends more than one of its points got.
      most_[c].assign(K_ * lights_, 0);
      each(K_, threads_, [&](std::size_t k) {
        for (std::size_t l = 0; l < lights_; ++l) {
          float& most = most_[c][k * lights_ + l];
          if (from[k] == from[k + 1]) most = Extent::kFar;
          for (std::uint32_t p = from[k]; p < from[k + 1]; ++p) most = std::max(most, seen.sent[points[p] * lights_ + l][int(c)]);
        }
      });
      // By place, over its points: those of the fit, then those kept out of it. No two places write to the same numbers, so who adds first is no matter.
      each(K_, threads_, [&](std::size_t k) {
        std::vector<std::uint32_t> slot(K_);
        for (std::uint32_t s = row_[k]; s < row_[k + 1]; ++s) slot[col_[s]] = s - row_[k];
        for (const std::size_t odd : {0, 1}) {
          Side& side = sides_[odd];
          Block* of = &side.of[c][row_[k]];
          std::vector<double> to(kNumbers * lights_, 0);
          for (std::uint32_t p = from[k]; p < from[k + 1]; ++p) {
            const std::uint32_t i = points[p];
            if ((i % kOut == kOut - 1) != bool(odd)) continue;
            const float w = there.weight[at[p]];
            const float* mine = square[i].data();
            for (std::uint32_t e = at[p]; e < there.from[i + 1]; ++e) {  // those after it: the others have it so
              float* sum = of[slot[there.place[e]]].data();
              const float by = w * there.weight[e];
              for (std::size_t x = 0; x < 16; ++x) sum[x] += by * mine[x];
            }
            for (std::size_t x = 0; x < to.size(); ++x) to[x] += double(w * got[i * kNumbers * lights_ + x]);
          }
          for (std::size_t x = 0; x < kNumbers; ++x)
            for (std::size_t l = 0; l < lights_; ++l) side.to[c][at_of(k, x, l)] = float(to[x * lights_ + l]);
        }
      });
      each(K_, threads_, [&](std::size_t k) {
        for (std::uint32_t s = row_[k]; s < row_[k + 1]; ++s)
          if (col_[s] < k)
            for (Side& side : sides_) side.of[c][s] = side.of[c][other[s]];
      });
    }
  }

  /// Of every point, or without those kept out, until a turn changes no more than `settled` codes; the turns that it took are told in `turns`.
  Numbers numbers(bool every = true, double settled = kSettled, std::uint32_t* turns = nullptr) const {
    Numbers out(lights_ * K_);
    std::vector<std::uint32_t> took(3 * groups_, 0);
    each(3 * groups_, threads_, [&](std::size_t job) { took[job] = settle(job / groups_, job % groups_, every, settled, out); });
    if (turns) *turns = std::ranges::max(took);
    return out;
  }

 private:
  static constexpr std::size_t kAtOnce = 8;  // lights that are solved for together
  static constexpr int kTurns = 40;  // from the numbers of a fourth of the places there is little left to go
  using Block = std::array<float, 16>;  // the lower half of five by five, row by row; two places' block is the same either way round
  struct Side {
    std::array<std::vector<Block>, 3> of;  // by colour, then as col_
    std::array<std::vector<float>, 3> to;  // by colour; at_of
  };
  std::size_t at_of(std::size_t k, std::size_t x, std::size_t l) const { return ((l / kAtOnce * K_ + k) * kNumbers + x) * kAtOnce + l % kAtOnce; }

  /// Place after place gets the numbers that are best beside those that the others have now, to and fro until that changes nothing.
  std::uint32_t settle(std::size_t c, std::size_t group, bool every, double settled, Numbers& out) const {
    using Row = std::array<float, kAtOnce>;
    const std::size_t first = group * kAtOnce, many = std::min(lights_ - first, kAtOnce);
    const auto &fit = sides_[0].of[c], &out_of_it = sides_[1].of[c];
    std::vector<Block> of = fit;
    if (every)
      for (std::size_t s = 0; s < of.size(); ++s)
        for (std::size_t x = 0; x < 16; ++x) of[s][x] += out_of_it[s][x];
    static constexpr std::array<std::size_t, kNumbers> kOwn{0, 2, 5, 9, 14};
    double trace = 0;
    for (std::size_t k = 0; k < K_; ++k)
      for (const std::size_t x : kOwn) trace += double(of[row_[k]][x]);
    const float held = float(kHeld * trace / double(kNumbers * K_) + 1e-9);
    std::vector<float> size(K_);
    for (std::size_t k = 0; k < K_; ++k) size[k] = std::sqrt(of[row_[k]][0] + held) * firm_[k];
    struct Own {
      std::array<std::array<float, kNumbers>, kNumbers> is, undone;  // of a place by itself, and that turned round
      float step;
    };
    std::vector<Own> own(K_);
    std::vector<std::array<Row, kNumbers>> to(K_), now(K_);
    for (std::size_t k = 0; k < K_; ++k) {
      float ties = held;
      for (std::uint32_t s = row_[k] + 1; s < row_[k + 1]; ++s) {
        const float tie = tie_[s] * size[k] * size[col_[s]];
        ties += tie;
        for (const std::size_t x : kOwn) of[s][x] -= tie;
      }
      for (const std::size_t x : kOwn) of[row_[k]][x] += ties;
      Own& o = own[k];
      std::vector<double> a(kNumbers * kNumbers), one(kNumbers * kNumbers, 0);
      for (std::size_t x = 0, at = 0; x < kNumbers; ++x) {
        one[x * (kNumbers + 1)] = 1;
        for (std::size_t y = 0; y <= x; ++y, ++at) o.is[x][y] = o.is[y][x] = of[row_[k]][at], a[x * kNumbers + y] = double(of[row_[k]][at]);
      }
      solve(a, one, kNumbers, kNumbers);
      o.step = 0;
      for (std::size_t x = 0; x < kNumbers; ++x) {
        float row = 0;
        for (std::size_t y = 0; y < kNumbers; ++y) o.undone[x][y] = float(one[x * kNumbers + y]), row += std::fabs(o.is[x][y]);
        o.step = std::max(o.step, row);
      }
      o.step = 1 / o.step;
      for (std::size_t x = 0; x < kNumbers; ++x)
        for (std::size_t l = 0; l < kAtOnce; ++l) {
          const float was = l < many ? towards_[(first + l) * K_ + k][c][x] : 0;
          now[k][x][l] = was, to[k][x][l] = held * was + (l < many ? sides_[0].to[c][at_of(k, x, first + l)] + (every ? sides_[1].to[c][at_of(k, x, first + l)] : 0) : 0);
        }
    }
    const auto turn = [&](std::size_t k) {
      std::array<Row, kNumbers> rest = to[k], next{};
      for (std::uint32_t s = row_[k] + 1; s < row_[k + 1]; ++s) {
        const Block& b = of[s];
        const auto& v = now[col_[s]];
        for (std::size_t x = 0, at = 0; x < kNumbers; ++x)
          for (std::size_t y = 0; y <= x; ++y, ++at) {
            const float m = b[at];
            for (std::size_t l = 0; l < kAtOnce; ++l) rest[x][l] -= m * v[y][l];
            if (y != x)
              for (std::size_t l = 0; l < kAtOnce; ++l) rest[y][l] -= m * v[x][l];
          }
      }
      const Own& o = own[k];
      for (std::size_t x = 0; x < kNumbers; ++x)
        for (std::size_t y = 0; y < kNumbers; ++y)
          for (std::size_t l = 0; l < kAtOnce; ++l) next[x][l] += o.undone[x][y] * rest[y][l];
      Row changed{};
      for (std::size_t l = 0; l < many; ++l) {
        std::array<float, kNumbers> v, was;
        for (std::size_t x = 0; x < kNumbers; ++x) v[x] = next[x][l], was[x] = now[k][x][l];
        const float most = most_[c][k * lights_ + first + l];
        if (!may(v, most)) {  // then the best of those that may be
          for (int more = 0; more < 16; ++more) {
            const std::array<float, kNumbers> at = more ? v : kept(v, most);
            std::array<float, kNumbers> on = at;
            for (std::size_t x = 0; x < kNumbers; ++x) {
              float slope = -rest[x][l];
              for (std::size_t y = 0; y < kNumbers; ++y) slope += o.is[x][y] * at[y];
              on[x] -= o.step * slope;
            }
            v = kept(on, most);
          }
        }
        for (std::size_t x = 0; x < kNumbers; ++x)
          for (std::size_t y = 0; y < kNumbers; ++y) changed[l] += (v[x] - was[x]) * o.is[x][y] * (v[y] - was[y]);
        for (std::size_t x = 0; x < kNumbers; ++x) now[k][x][l] = v[x];
      }
      return changed;
    };
    std::uint32_t turns = 0;
    const double most = settled * settled * double(std::max<std::size_t>(points_, 1));
    while (turns < kTurns) {
      std::array<double, kAtOnce> changed{};
      for (std::size_t i = 0; i < K_; ++i) {
        const Row by = turn(turns & 1 ? K_ - 1 - i : i);
        for (std::size_t l = 0; l < many; ++l) changed[l] += double(by[l]);
      }
      ++turns;
      double worst = 0;
      for (std::size_t l = 0; l < many; ++l) worst = std::max(worst, changed[l] * (counted_ ? double(much_[first + l][int(c)]) * double(much_[first + l][int(c)]) : 1e6));
      if (worst <= most) break;
    }
    for (std::size_t k = 0; k < K_; ++k)
      for (std::size_t l = 0; l < many; ++l)
        for (std::size_t x = 0; x < kNumbers; ++x) out[(first + l) * K_ + k][c][x] = now[k][x][l];
    return turns;
  }

  /// `most`: what is sent along any way.
  static bool may(const std::array<float, kNumbers>& v, float most) {
    const float steep = float(kSteep) * std::max(v[0], 0.f), square = v[1] * v[1] + v[2] * v[2] + v[3] * v[3];
    return square <= steep * steep && v[4] >= 0 && v[4] <= steep && v[0] <= most && square <= (most - v[0]) * (most - v[0]);
  }
  /// About the nearest numbers by which no way sends less than nothing or more than `most`.
  static std::array<float, kNumbers> kept(const std::array<float, kNumbers>& v, float most) {
    const float steep = std::sqrt(v[1] * v[1] + v[2] * v[2] + v[3] * v[3]), by = float(kSteep);
    const bool more = steep > by * std::max(v[0], 0.f);
    const float even = more ? std::max(0.f, (v[0] + by * steep) / (1 + by * by)) : v[0], share = more && steep > 0 ? by * even / steep : more ? 0 : 1;
    const float all = even + steep * share, less = all > most ? most / all : 1;
    return {even * less, v[1] * share * less, v[2] * share * less, v[3] * share * less, std::clamp(v[4], 0.f, by * even * less)};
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

  std::size_t K_, lights_, groups_, points_;
  unsigned threads_;
  bool counted_;  // whether a point counts by codes of the picture
  const std::vector<V3>& much_;
  Numbers towards_;
  std::vector<std::uint32_t> row_, col_;  // by place, where its own begin in col_: the places that it has to do with, itself first, then its neighbours
  std::vector<float> tie_;                // as col_
  std::vector<float> firm_;               // by place: how strongly it is tied, over what its points weigh
  std::array<Side, 2> sides_;             // of the points of the fit, and of those kept out
  std::array<std::vector<float>, 3> most_;  // by colour, place and light: the most that a point of the place got
};

/// About how many codes of 255 more or less the picture has at every `step`th seen point, by what `numbers` say of the places that
/// count there, than by what the points got.
std::vector<float> off_by(const Reached& there, const Numbers& numbers, const Seen& seen, const std::vector<V3>& much, std::size_t first, std::size_t step, unsigned threads) {
  const std::size_t K = there.places, lights = much.size(), many = seen.size() > first ? (seen.size() - first + step - 1) / step : 0;
  constexpr std::size_t kBatch = 256;
  std::vector<std::array<std::array<float, kNumbers>, 3>> field(K);
  for (std::size_t k = 0; k < K; ++k)
    for (std::size_t c = 0; c < 3; ++c) {
      field[k][c].fill(0);
      for (std::size_t l = 0; l < lights; ++l)
        for (std::size_t x = 0; x < kNumbers; ++x) field[k][c][x] += much[l][int(c)] * numbers[l * K + k][c][x];
    }
  std::vector<float> out(many);
  each((many + kBatch - 1) / kBatch, threads, [&](std::size_t batch) {
    for (std::size_t j = batch * kBatch; j < std::min(many, (batch + 1) * kBatch); ++j) {
      const std::size_t i = first + j * step;
      std::array<float, 2> light{};
      const V3 toward = seen.toward[i], n = seen.n[i];
      for (int c = 0; c < 3; ++c) {
        float is = 0;
        std::array<float, kNumbers> all{};
        for (std::size_t l = 0; l < lights; ++l) is += seen.sent[i * lights + l][c] * much[l][c];
        for (std::uint32_t e = there.from[i]; e < there.from[i + 1]; ++e)
          for (std::size_t x = 0; x < kNumbers; ++x) all[x] += there.weight[e] * field[there.place[e]][std::size_t(c)][x];
        // As the surface reads them (shaders/view3d/lamps_of.slang sentBack): no more than with nothing near it, and no less than nothing.
        const auto one = counts(toward, seen.open[i], seen.matte[i][c]);
        const auto of = [&](V3 way) { return all[1] * way.x + all[2] * way.y + all[3] * way.z; };
        const float by = one[0] * lifted(seen.open[i], seen.matte[i][c]) / std::max(seen.open[i], 1e-4f), said = std::min(one[0] * all[0] + by * of(toward) + one[4] * all[4], by * std::max(all[0] + of(n), 0.f));
        const float part = float(ir::kLightWeights[std::size_t(c)]);
        const float shade = part * (seen.matte[i][c] + seen.mirror[i][c]);
        light[0] += shade * is, light[1] += shade * std::max(said, 0.f);
      }
      out[j] = shown(light[1] * seen.exposure[i]) - shown(light[0] * seen.exposure[i]);
    }
  });
  return out;
}
/// The root of their mean square.
double lacks(const std::vector<float>& off) {
  double sum = 0;
  for (const float x : off) sum += double(x) * double(x);
  return off.empty() ? 0 : std::sqrt(sum / double(off.size()));
}
double lacks(const Reached& there, const Numbers& numbers, const Seen& seen, const std::vector<V3>& much, std::size_t first, std::size_t step, unsigned threads) {
  return lacks(off_by(there, numbers, seen, much, first, step, threads));
}

/// Of some points, those that each lies among on its surface: what they have in common is no chance of their rays.
class Among {
 public:
  static constexpr std::size_t kNear = 12;
  Among(const Seen& seen, std::size_t step, unsigned threads) : step_(step), many_((seen.size() + step - 1) / step), near_(many_ * kNear) {
    // In cells of a few points each, so that no point is held against them all.
    Extent box;
    for (std::size_t i = 0; i < seen.size(); i += step) box.grow(seen.x[i]);
    std::array<std::vector<std::uint32_t>, 3> by;
    for (int a = 0; a < 3; ++a) {
      by[std::size_t(a)].resize(many_);
      std::iota(by[std::size_t(a)].begin(), by[std::size_t(a)].end(), 0u);
      std::ranges::sort(by[std::size_t(a)], {}, [&](std::uint32_t i) { return std::pair{seen.x[i * step][a], i}; });
    }
    // Along each axis in turn: from its own place outwards until the axis alone is farther than the farthest that is held.
    std::vector<std::array<std::uint32_t, 3>> place(many_);
    for (std::size_t a = 0; a < 3; ++a)
      for (std::uint32_t k = 0; k < many_; ++k) place[by[a][k]][a] = k;
    const V3 wide = box.hi - box.lo;
    const std::size_t axis = wide.x >= wide.y && wide.x >= wide.z ? 0 : wide.y >= wide.z ? 1 : 2;
    each((many_ + 63) / 64, threads, [&](std::size_t batch) {
      for (std::size_t i = batch * 64; i < std::min(many_, (batch + 1) * 64); ++i) {
        std::array<std::pair<float, std::uint32_t>, kNear> best;
        best.fill({Extent::kFar, std::uint32_t(i)});
        const V3 x = seen.x[i * step], n = seen.n[i * step];
        const auto look = [&](std::uint32_t j) {
          const V3 d = seen.x[j * step] - x;
          const float turned = 1 - dot(n, seen.n[j * step]), far = dot(d, d) * (1 + 16 * turned * turned) * (turned > .5f ? 16 : 1);
          if (far >= best.back().first) return;
          std::size_t at = kNear - 1;
          for (; at && best[at - 1].first > far; --at) best[at] = best[at - 1];
          best[at] = {far, j};
        };
        const auto& row = by[axis];
        std::size_t lo = place[i][axis], hi = lo + 1;
        look(std::uint32_t(i));
        for (bool down = true, up = true; down || up;) {
          if (down && (down = lo > 0)) {
            const std::uint32_t j = row[--lo];
            const float d = x[int(axis)] - seen.x[j * step][int(axis)];
            if (d * d > best.back().first) down = false;
            else look(j);
          }
          if (up && (up = hi < many_)) {
            const std::uint32_t j = row[hi++];
            const float d = x[int(axis)] - seen.x[j * step][int(axis)];
            if (d * d > best.back().first) up = false;
            else look(j);
          }
        }
        for (std::size_t k = 0; k < kNear; ++k) near_[i * kNear + k] = best[k].second;
      }
    });
  }
  /// The square of what `off`, one for each, has in common about each point, less what chance alone leaves of it on average: below 0 where that was less.
  std::vector<float> common(const std::vector<float>& off) const {
    std::vector<float> out(many_);
    for (std::size_t i = 0; i < many_; ++i) {
      float sum = 0, square = 0;
      for (std::size_t k = 0; k < kNear; ++k) {
        const float v = off[near_[i * kNear + k]];
        sum += v, square += v * v;
      }
      const float mean = sum / kNear, chance = (square / kNear - mean * mean) / (kNear - 1);
      out[i] = mean * mean - chance;
    }
    return out;
  }
  std::size_t step() const { return step_; }

 private:
  std::size_t step_, many_;
  std::vector<std::uint32_t> near_;
};

Bytes bytes_of(const Eye& e) {
  Bytes to;
  const auto& [from, ahead, across, down, lens, any, exposure] = e;
  for (const V3 v : {from, across, down, ahead}) to.put(v);
  to.put(std::uint8_t(lens)), to.put(std::uint8_t(any)), to.put(exposure);
  return to;
}
/// A state of the measuring, and what an instant that is looked at after it holds: the next state.
ir::Hash on(const ir::Hash& state, const ir::Hash& instant, const Eye& eye, std::int64_t frame) {
  Bytes to = bytes_of(eye);
  to.put(state.bytes), to.put(instant.bytes), to.put(frame);
  return ir::blake3(to.bytes);
}
bool alike(const Eye& a, const Eye& b) { return bytes_of(a).bytes == bytes_of(b).bytes; }

}  // namespace

namespace {
/// What of a package has to do with whether it is measured.
struct Asks {
  bool camera = false, around = false;  // a camera; an automatic fill of any strength, or a sky or an environment that casts shadows
  bool lit = false, casts = false;      // any light is stated; one that casts shadows
  std::optional<std::uint32_t> glows;   // the first surface that shines and lights others
  bool may_glow = false;                // or there is one whose shader can say so, here or there
  bool wears = false;                   // a surface that lights others wears a shader, which may shine
  bool glow_counts() const { return casts || !lit; }
  explicit Asks(const S::ScenePackage& package) {
    const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
    // Whether a Matter always says a light of its own: its code then never looks at the one stated for the body. Else it may, at a place.
    const auto sends = [&](std::uint32_t shader) {
      if (shader >= nodes->size() || !nodes->Get(shader)->kind_as_Shader() || nodes->Get(shader)->kind_as_Shader()->point() != S::ShaderPoint::Matter) return false;
      const std::int64_t row = baked_shader(package, shader);
      const auto* fields = row < 0 ? nullptr : package.baked()->shaders()->Get(std::uint32_t(row))->fields();
      may_glow = may_glow || fields;
      return fields && std::ranges::none_of(*fields, [](const S::ShaderField* x) { return x->name()->string_view() == kInsideLightField; });
    };
    // The Insides that have a light stated for all of them, a ShaderValue below each. It is seen where something cuts the body.
    std::set<std::uint32_t> shining;
    for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i)
      if (const S::ShaderValue* v = nodes->Get(i)->kind_as_ShaderValue(); v && v->field() && v->field()->string_view() == "light") shining.insert(std::uint32_t(nodes->Get(i)->parent()));
    const auto is_cut = [&](std::int64_t n) {
      for (std::size_t up = 0; n >= 0 && n < nodes->size() && up < nodes->size(); n = nodes->Get(std::uint32_t(n))->parent(), ++up)
        if (const auto* by = nodes->Get(std::uint32_t(n))->cut_by(); by && by->size()) return true;
      return false;
    };
    // Whether a light's strength is 0 at every moment. An automatic fill's then takes away all that is sent on of what lights the scene.
    const auto none = [&](std::uint32_t i) {
      if (const auto* tracks = package.composition()->tracks(); tracks && std::ranges::any_of(*tracks, [&](const S::Track* t) { return t->node() == i && t->property() == P::Illuminance; })) return false;
      const auto* properties = nodes->Get(i)->properties();
      return properties && std::ranges::any_of(*properties, [](const S::Property* p) {
        const S::Constant* v = p->id() == P::Illuminance ? p->value_as_Constant() : nullptr;
        return v && v->values() && v->values()->size() == 1 && v->values()->Get(0) == 0;
      });
    };
    for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
      const S::Node& n = *nodes->Get(i);
      camera = camera || n.kind_type() == S::NodeKind::Camera;
      if (const S::Surface* f = n.kind_as_Surface(); f && f->lights_others() > 0 && n.domain() != S::RadiometricDomain::DisplayReferred) {
        const S::Inside* in = f->inside() < nodes->size() ? nodes->Get(f->inside())->kind_as_Inside() : nullptr;
        const bool shines = (n.properties() && std::ranges::any_of(*n.properties(), [](const S::Property* p) { return p->id() == P::Emission; })) || sends(f->shader()) ||
                            (in && is_cut(i) && (sends(in->shader()) || shining.contains(f->inside())));
        if (shines && !glows) glows = i;
        wears = wears || f->shader() != kNone;
      }
      if (const S::Light* l = n.kind_as_Light()) {
        const bool all_round = l->kind() == S::LightKind::Sky || l->kind() == S::LightKind::Environment, fill = l->kind() == S::LightKind::Fill;
        lit = true, casts = casts || (!fill && l->casts_shadows());
        around = around || (fill ? l->automatic() && !none(i) : all_round && l->casts_shadows());
      }
    }
  }
};
}  // namespace

bool wants_sent_light(const S::ScenePackage& package) {
  const Asks asks(package);
  return asks.camera && (asks.around || ((asks.glows || asks.may_glow) && asks.glow_counts()));
}

bool sends_nothing(const S::ScenePackage& package, const SentLight& light) {
  if (light.places.empty()) return true;
  const Asks asks(package);
  if (asks.around || asks.glows) return false;
  for (std::size_t k = 0; k < light.numbers.size(); ++k)
    if (const auto of = light.lights[k / light.places.size() % light.lights.size()].of; of == SentLight::Of::Glow || of == SentLight::Of::Shine)
      for (const auto& c : light.numbers[k])
        if (std::ranges::any_of(c, [](float v) { return v != 0; })) return false;
  return true;
}

std::optional<std::uint32_t> glow_that_lights_nothing(const S::ScenePackage& package) {
  const Asks asks(package);
  return asks.camera && !asks.around && !asks.glow_counts() ? asks.glows : std::nullopt;
}

bool may_want_sent_light(const S::ScenePackage& package) {
  const Asks asks(package);
  return asks.camera && (asks.around || ((asks.glows || asks.may_glow || asks.wears) && asks.glow_counts()));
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
  const auto says = options.says ? options.says->of(*evaluator) : nullptr;
  Gatherer gather(package, *evaluator, threads, options.blobs, options.answers, says.get());
  SentLight out;
  out.lights = gather.lights();
  const std::size_t lights = out.lights.size();
  const std::int64_t frames = std::max<std::int64_t>(evaluator->duration(), 1);

  struct Moment {
    Instant in;
    Seen seen;
    Numbers numbers, half;  // of all its points; of every other one
    Reached there;          // which places count at its points, once its numbers are its own
    double lacks = 0;       // of the points that `half` wasn't made of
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
    gather.release(m.in);
    // The fit keeps the observations, not an acceleration tree and a copy of every body per
    // moment. Only the first is traced again to choose places (and every one for a check).
    if (!options.check && m.in.frame != 0) {
      const auto frame = m.in.frame;
      m.in = {};
      m.in.frame = frame;
    }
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
  const bool wanted = wants_sent_light(*package.package());  // else it is by a shader that shines, which has to be asked
  if (options.answers && !wanted && std::ranges::none_of(looks, [&](Moment& m) { return gather.shader_shines(m.in, std::uint32_t(&m - looks.data())); })) return told(), out.jumps = gather.watch(frames, true).jumps, out;
  std::vector<V3> much = looks[0].in.much;  // the most of each light, so that one which comes on later counts
  for (const Moment& m : looks)
    for (std::size_t l = 0; l < lights; ++l) much[l] = {std::max(much[l].x, m.in.much[l].x), std::max(much[l].y, m.in.much[l].y), std::max(much[l].z, m.in.much[l].z)};
  const bool still = std::ranges::all_of(looks, [&](const Moment& m) { return m.in.stamp == looks[0].in.stamp; });
  std::vector<Eye> eyes;
  for (const Moment& m : looks)
    if (eyes.empty() || !alike(eyes.back(), m.in.eye)) eyes.push_back(m.in.eye);

  const SceneWatch watched = still ? gather.watch(frames, true) : watch_scene(package, options.threads, options.answers, options.says, options.kept);
  took(times.gathered);
  /// Of all that moves from frame a to frame b, how much has until each of them.
  const auto gone = [&](std::int64_t a, std::int64_t b) {
    std::vector<float> out(std::size_t(b - a) + 1, 0);
    double all = 0;
    for (std::size_t i = 1; i < out.size(); ++i) all += double(watched.moved[std::size_t(a) + i]);
    double until = 0;
    for (std::size_t i = 1; i < out.size() && all > 0; ++i) until += double(watched.moved[std::size_t(a) + i]), out[i] = float(std::min(until / all, 1.));
    return out;
  };
  const auto rests = [&](std::int64_t a, std::int64_t b) { return std::all_of(watched.moved.begin() + a + 1, watched.moved.begin() + b + 1, [](float x) { return !(x > 0); }); };

  // What is kept: by the lights and all that is looked at to begin with; then by each frame that is asked for besides.
  KeptSentLight* const kept_light = options.check ? nullptr : options.kept;
  ir::Hash state;
  std::optional<KeptSentLight::Turn> turn;
  const auto look_at = [&](std::int64_t frame) {
    Instant in = gather.at(frame);
    if (!kept_light) return in;
    kept_light->keep(state, {frame, nullptr});
    state = on(state, gather.digest(in), in.eye, frame);
    return in;
  };
  const auto whole = [&] {  // how far the way from a moment to the next has gone by each frame, and what could not be asked
    for (const std::uint32_t i : gather.untold()) {
      const S::Node& n = *package.package()->composition()->nodes()->Get(i);
      ir::Diagnostic& said = diagnostics.add(ir::code("SHADER_NOT_SENT_ON"), "what node " + std::to_string(i) + " (Shader " + n.kind_as_Shader()->type_name()->str() +
                                                                                 ") draws can't be asked where light is measured: what stands round it gets the light of its plain color=, without the colour");
      said.node_id = n.id();
      if (const auto* p = n.provenance()) said.file = p->file() ? p->file()->str() : "", said.line = p->line();
    }
    for (const auto& [i, unplaced] : gather.untold_rows()) {
      const S::Node& n = *package.package()->composition()->nodes()->Get(i);
      ir::Diagnostic& said = diagnostics.add(ir::code("SHADER_NOT_SENT_ON"), "Copies node " + std::to_string(i) + " reads a field made on the card; " +
          (unplaced ? "where the copies stand or which are shown is unknown, so the light bake leaves them out" :
                      "the light bake uses the prototype's values for the parts of their look that depend on that field"));
      said.node_id = n.id();
      if (const auto* p = n.provenance()) said.file = p->file() ? p->file()->str() : "", said.line = p->line();
    }
    out.jumps = watched.jumps;
    if (out.frames.size() > 1) {
      out.gone.assign(std::size_t(out.frames.back() - out.frames.front()) + 1, 0);
      for (std::size_t k = 0; k + 1 < out.frames.size(); ++k) {
        const std::vector<float> until = gone(out.frames[k], out.frames[k + 1]);
        std::copy_n(until.begin(), until.size() - 1, out.gone.begin() + (out.frames[k] - out.frames.front()));
      }
    }
    times.triangles = std::uint32_t(gather.triangles()), times.moments = std::uint32_t(out.frames.size());
    told();
  };
  if (kept_light) {
    Bytes to;
    to.put(options.most_places), to.put(options.most_moments), to.put(still ? options.still : options.moving), to.put(options.still), to.put(options.rays);
    to.put(lights), to.put(std::uint8_t(still)), to.put(std::uint8_t(wanted));
    for (const SentLight::Light& l : out.lights) to.put(std::uint8_t(l.of));
    for (const V3 v : much) to.put(v);
    state = ir::blake3(to.bytes);
    if (still) {
      state = on(state, gather.digest(looks[0].in), eyes[0], 0);
      for (std::size_t k = 1; k < eyes.size(); ++k) state = on(state, {}, eyes[k], 0);
    } else {
      for (const Moment& m : looks) state = on(state, gather.digest(m.in), m.in.eye, m.in.frame);
      Bytes moved;
      moved.put(state.bytes), moved.all(watched.moved), state = ir::blake3(moved.bytes);
    }
    turn.emplace(*kept_light, state);
    const ir::Hash first = state;
    const std::vector<float> strong = gather.strong();
    while (const auto next = kept_light->find(state)) {
      if (next->result) {
        const std::vector<SentLight::Light> own = std::move(out.lights);
        out = *next->result, out.lights = own;
        times.middle = 0, times.kept = true;
        turn.reset();
        whole();
        return out;
      }
      const Instant in = gather.at(next->frame);
      state = on(state, gather.digest(in), in.eye, next->frame);
    }
    state = first, gather.strong(strong);
    took(times.gathered);
  }
  const auto tell = [&] {
    if (!kept_light) return;
    SentLight held = out;
    held.lights.clear();
    kept_light->keep(state, {-1, std::make_shared<const SentLight>(std::move(held))});
    turn.reset();
  };

  if (still) {
    looks.resize(1);
    trace(looks[0], eyes, options.still);
  } else {
    for (Moment& m : looks) trace(m, std::array{m.in.eye}, options.moving);
  }

  // Of all the instants together, one in so many: the places, as many as bring something.
  Seen all;
  for (const Moment& m : looks) all.add(m.seen);
  if (!all.size()) return told(), tell(), out;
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
  // One place, then more, always there where most is missing; a new one that surely makes the picture
  // round it worse, by the points that no fit was made of, goes again. Few places are told by few points.
  Places places = Places::among(all, tones, 1, threads);
  Numbers one, half;
  gather.fill(looks[0].in);
  const auto thinned = [&](std::size_t n) {
    Seen some = all;
    some.thin(std::max<std::size_t>(16384, kPerPlace * n));
    return some;
  };
  Seen some = thinned(1);
  Reached there(places, some.x, threads);
  {
    const Fit of(places, there, some, lights, threads, much);
    one = of.numbers(), half = of.numbers(false);
  }
  std::vector<float> off = off_by(there, half, some, much, 0, 1, threads);
  const auto out_of_it = [](const std::vector<float>& off) {
    std::vector<float> out;
    for (std::size_t i = kOut - 1; i < off.size(); i += kOut) out.push_back(off[i]);
    return out;
  };
  times.lacked.push_back(lacks(out_of_it(off)));
  // Few points with few rays tell whether a place helps, and its neighbours hold it where they don't: so one goes only where it is surely
  // worse. A round that brings nothing is no reason to stop: another tries other places, and as many as there may always be.
  const std::size_t most = std::min<std::size_t>(options.most_places, std::max<std::size_t>(kFewPlaces, all.size() / kPerPlace));
  std::uint32_t round = 0, idle = 0;
  std::optional<Among> about;
  while (places.at.size() < most) {
    const std::size_t had = places.at.size();
    if (idle >= kIdle) break;
    if (Seen more = thinned(2 * had); more.size() > some.size()) {
      some = std::move(more), there = Reached(places, some.x, threads), about.reset();
      off = off_by(there, half, some, much, 0, 1, threads);
    }
    if (!about) about.emplace(some, (some.size() + 32767) / 32768, threads);
    std::vector<float> seen_off;
    for (std::size_t i = 0; i < some.size(); i += about->step()) seen_off.push_back(off[i]);
    std::vector<float> missing = about->common(seen_off);
    const double square = std::accumulate(missing.begin(), missing.end(), 0.) / double(missing.size());  // of what is missing, without the rays' chance
    const std::size_t shows = std::size_t(std::ranges::count_if(missing, [](float x) { return x > 1; }));
    if (shows * 1000 < missing.size() || (had >= kFewPlaces && square < kGood * kGood)) break;
    for (float& x : missing) x = std::max(x, 0.f);
    const std::size_t tries = idle && had < kFewPlaces ? kFewPlaces : had;  // where a few more bring nothing many may
    Places more = places.with(some, missing, about->step(), std::min({tries, most - had, shows}), round++, threads);
    more.look(Tracer(looks[0].in), all.x, all.n, threads);
    Reached now(more, some.x, threads);
    const Numbers held = carried(places, half, more, lights);
    Numbers its = Fit(more, now, some, lights, threads, much, &held, &off).numbers(false, kGrown);
    std::vector<float> its_off = off_by(now, its, some, much, 0, 1, threads);
    // By place, how much more is missing than before at the points kept out, where it counts.
    std::vector<char> gone(more.at.size(), 0);
    std::vector<double> worse(more.at.size(), 0), chance(more.at.size(), 0);  // and the square of how far the rays' noise leaves that open
    for (std::size_t i = kOut - 1; i < some.size(); i += kOut) {
      const double was = double(off[i]), is = double(its_off[i]), by = is * is - was * was, noise = 2 * was * (is - was);
      for (std::uint32_t e = now.from[i]; e < now.from[i + 1]; ++e) {
        const double w = double(now.weight[e]);
        worse[now.place[e]] += w * by, chance[now.place[e]] += w * w * noise * noise;
      }
    }
    std::size_t left = 0;
    for (std::size_t k = had; k < gone.size(); ++k) gone[k] = worse[k] >= kSure * std::sqrt(chance[k]), left += gone[k];
    if (left && left < gone.size() - had) {  // the others with the numbers that they have: the next fit begins with them
      const Places fewer = more.without(gone, some, about->step(), threads);
      Numbers theirs(lights * fewer.at.size());
      for (std::size_t l = 0; l < lights; ++l)
        for (std::size_t k = 0, to = 0; k < gone.size(); ++k)
          if (!gone[k]) theirs[l * fewer.at.size() + to++] = its[l * gone.size() + k];
      more = fewer, its = std::move(theirs), now = Reached(more, some.x, threads);
      its_off = off_by(now, its, some, much, 0, 1, threads);
    }
    double by = 0, open = 0;  // of the whole picture the same
    for (std::size_t i = kOut - 1; i < some.size(); i += kOut) {
      const double was = double(off[i]), is = double(its_off[i]), noise = 2 * was * (is - was);
      by += is * is - was * was, open += noise * noise;
    }
    if (left < gone.size() - had && by < kSure * std::sqrt(open)) {
      places = std::move(more), half = std::move(its), there = std::move(now), off = std::move(its_off), idle = 0;
      times.lacked.push_back(lacks(out_of_it(off)));
    } else ++idle;
  }
  places.look(Tracer(looks[0].in), all.x, all.n, threads);  // their neighbours, as they are now
  {
    const Numbers held = half;
    const Reached whole(places, all.x, threads);
    const std::vector<float> missing = off_by(whole, held, all, much, 0, 1, threads);
    one = Fit(places, whole, all, lights, threads, much, &held, &missing).numbers();
  }
  gather.release(looks[0].in);
  took(times.fitted);

  std::vector<Moment> kept;
  const auto of_its_own = [&](Moment& m) {
    m.numbers = m.half = one;
    if (!m.seen.size()) return;
    m.there = Reached(places, m.seen.x, threads);
    const std::vector<float> missing = off_by(m.there, one, m.seen, much, 0, 1, threads);
    const Fit own(places, m.there, m.seen, lights, threads, much, &one, &missing);
    m.numbers = own.numbers(), m.half = own.numbers(false);
    // What shines by itself counts as it does at the moment: where none does now, the fit's hold on the whole film's is not to stay.
    for (std::size_t l = 0; l < lights; ++l) {
      if (out.lights[l].of != SentLight::Of::Glow) continue;
      bool any = false;
      for (std::size_t i = 0; i < m.seen.size() && !any; ++i) any = m.seen.sent[i * lights + l].x > 0 || m.seen.sent[i * lights + l].y > 0 || m.seen.sent[i * lights + l].z > 0;
      const std::size_t places_of = places.at.size();
      if (!any)
        for (Numbers* to : {&m.numbers, &m.half}) std::fill_n(to->begin() + std::ptrdiff_t(l * places_of), places_of, Numbers::value_type{});
    }
    m.lacks = lacks(m.there, m.half, m.seen, much, kOut - 1, kOut, threads);
  };
  const auto way = [&](const Moment& a, const Moment& b, std::int64_t frame) {
    const float share = gone(a.in.frame, b.in.frame)[std::size_t(frame - a.in.frame)];
    Numbers between = a.numbers;
    for (std::size_t i = 0; i < between.size(); ++i)
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t x = 0; x < kNumbers; ++x) between[i][c][x] += (b.numbers[i][c][x] - a.numbers[i][c][x]) * share;
    return between;
  };
  /// How much more is missing at a moment by some numbers than by its own.
  const auto worse = [&](const Moment& m, const Numbers& numbers) { return beside(lacks(m.there, numbers, m.seen, much, kOut - 1, kOut, threads), m.lacks); };
  if (looks.size() > 1)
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
      Moment middle;
      middle.in = look_at(a + (b - a) / 2);
      trace(middle, std::array{middle.in.eye}, options.moving);
      of_its_own(middle);
      if (worse(middle, way(kept[k], kept[k + 1], middle.in.frame)) > kNoStep)
        kept.insert(kept.begin() + std::ptrdiff_t(k) + 1, std::move(middle)), close.insert(close.begin() + std::ptrdiff_t(k) + 1, 1);
      else ++k;
      took(times.fitted);
    }
    // Two between which nothing moves have the same numbers, of what was seen of both; and what stood between them says nothing.
    for (std::size_t k = 0; k + 1 < kept.size(); ++k) {
      if (!rests(kept[k].in.frame, kept[k + 1].in.frame)) continue;
      kept[k].seen.add(kept[k + 1].seen);
      while (k + 2 < kept.size() && rests(kept[k + 1].in.frame, kept[k + 2].in.frame)) kept[k].seen.add(kept[k + 2].seen), kept.erase(kept.begin() + std::ptrdiff_t(k) + 1);
      of_its_own(kept[k]);
      kept[k + 1].numbers = kept[k].numbers, kept[k + 1].half = kept[k].half;
    }
  }

  for (const V3& p : places.at) out.places.push_back({p.x + gather.origin()[0], p.y + gather.origin()[1], p.z + gather.origin()[2]});
  out.reaches = places.reach;
  for (Moment& m : kept) out.frames.push_back(m.in.frame), out.numbers.insert(out.numbers.end(), m.numbers.begin(), m.numbers.end());
  tell();
  took(times.fitted);
  for (Moment& m : kept)
    if (options.check) {
      gather.fill(m.in);
      Seen closer = look_about(m.in, m.in.eye, 1u << 20, 4096, options.check, threads);
      closer.open_by(near);
      times.against.push_back(lacks(Reached(places, closer.x, threads), m.numbers, closer, much, 0, 1, threads));
    }
  whole();
  return out;
}

/// Of all that a watch goes by: the package without what is one constant for the whole film and only told apart from itself, as the
/// colours of most things and what their shaders are asked with. So a build in which such a one is another finds the watch of the one before.
ir::Hash watched_by(const ir::Container& package, const SceneEvaluator& evaluator, bool answers, bool says) {
  const auto& e = impl_of(evaluator);
  const std::unique_ptr<S::ScenePackageT> p(package.package()->UnPack());
  std::vector<std::vector<P>> used(e.nodes.size());  // by a track or a read
  for (const TrackEval& t : e.tracks)
    if (std::size_t(t.node) < used.size()) used[std::size_t(t.node)].push_back(t.property);
  for (const auto& r : e.read_entries)
    if (r.channel == S::ReadChannel::Property) used[r.node].push_back(r.property);
  p->composition->background.reset();  // it lights nothing
  // The shaders that say how surfaces look: what one is asked with is only held against the frame before.
  std::vector<char> worn(e.nodes.size(), 0);
  for (const NodePrep& n : e.nodes)
    if (n.shader >= 0)
      if (const S::Shader* of = package.package()->composition()->nodes()->Get(std::uint32_t(n.shader))->kind_as_Shader()) worn[std::size_t(n.shader)] = on_surface(of->point());
  for (std::size_t i = 0; i < p->composition->nodes.size(); ++i) {
    S::NodeT& n = *p->composition->nodes[i];
    const NodePrep& prep = e.nodes[i];
    S::SurfaceT* const surface = n.kind.AsSurface();
    if (surface && (!prep.cut_by.empty() || prep.body_with != kNone)) continue;  // its cut faces mix them
    if (surface && surface->color_by) surface->color_by->palette.clear();
    std::erase_if(n.properties, [&](const auto& x) {
      switch (x->id) {
        case P::BaseColor: case P::Emission: case P::Roughness: case P::Metalness: case P::Specular:
          if (!surface) return false;
          break;
        case P::FillColor: case P::StrokeColor: break;
        case P::ShaderElement:
          if (prep.parent < 0 || !worn[std::size_t(prep.parent)]) return false;
          break;
        default: return false;
      }
      return !prep.base[std::size_t(x->id)].program && std::ranges::find(used[i], x->id) == used[i].end();
    });
  }
  flatbuffers::FlatBufferBuilder out;
  out.Finish(S::ScenePackage::Pack(out, p.get()));
  Bytes to;
  to.put(ir::canonical_hash(*flatbuffers::GetRoot<S::ScenePackage>(out.GetBufferPointer())).bytes), to.put(std::uint8_t(answers)), to.put(std::uint8_t(says));
  for (const ir::ResourceSlot& r : package.resources) to.put(r.hash.bytes);
  return ir::blake3(to.bytes);
}

SceneWatch watch_scene(const ir::Container& package, unsigned threads, const OpenSurfaceAnswers& answers, const OpensShaderSays* says, KeptSentLight* kept, bool cuts, bool whole) {
  ir::Diagnostics unsaid;
  const auto evaluator = SceneEvaluator::create(package, unsaid);
  if (!evaluator || evaluator->duration() < 2) return {};
  if (cuts) kept = nullptr;  // it is found as soon as one that is kept
  ir::Hash key;
  if (kept) {
    key = watched_by(package, *evaluator, bool(answers), says);
    if (const auto had = kept->watched(key)) return *had;
  }
  const auto asks = says ? says->of(*evaluator) : nullptr;
  SceneWatch out = Gatherer(package, *evaluator, threads ? threads : std::max(1u, std::thread::hardware_concurrency()), nullptr, answers, asks.get()).watch(evaluator->duration(), cuts, whole);
  if (kept) kept->keep(key, out);
  return out;
}

SentLight::Between SentLight::between(const FrameGrid& grid, std::int64_t time) const {
  const std::int64_t frame = grid.frame_at(time);
  const std::size_t next = std::size_t(std::ranges::upper_bound(frames, frame) - frames.begin()), one = next ? next - 1 : 0;
  if (!next || next == frames.size()) return {one, one, 0};
  const std::size_t at = std::size_t(frame - frames.front());
  double share = double(gone[at]);
  if (!std::ranges::binary_search(jumps, frame + 1)) {  // else what comes at the next frame's start isn't there before it
    const std::int64_t from = grid.frame_start(frame), to = grid.frame_start(frame + 1);
    share += ((frame + 1 == frames[next] ? 1 : double(gone[at + 1])) - share) * double(time - from) / double(to - from);
  }
  if (!(share > 0)) return {one, one, 0};
  if (!(share < 1)) return {next, next, 0};
  return {one, next, share};
}

bool SceneEvaluator::Impl::sent_changes(std::int64_t from, std::int64_t to) const {
  if (!sent || from == to) return false;
  const auto a = sent->between(grid, grid.frame_start(grid.frame_at(from))), b = sent->between(grid, to);  // the first step is later than the opening
  return a.one != b.one || a.next != b.next || a.share != b.share;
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
  if (s->gone()) out->gone.assign(s->gone()->begin(), s->gone()->end());
  if (out->gone.size() != (out->frames.size() > 1 ? std::size_t(out->frames.back() - out->frames.front()) + 1 : 0) || !std::ranges::all_of(out->gone, [](float x) { return x >= 0 && x <= 1; }))
    return wrong("has not a share from 0 to 1 for each frame from its first moment to its last");
  const auto jumped = eval::jumps(*package.package());
  out->jumps.assign(jumped.begin(), jumped.end());
  const auto* numbers = s->numbers()->index() < package.resources.size() ? flatbuffers::GetRoot<S::ColumnData>(package.resource(s->numbers()->index()).data()) : nullptr;
  const std::size_t n = out->frames.size() * out->lights.size() * out->places.size();
  if (!numbers || !numbers->singles() || numbers->singles()->size() != 3 * kNumbers * n) return wrong("has not fifteen numbers for each moment, light and place");
  out->numbers.resize(n);
  std::memcpy(out->numbers.data(), numbers->singles()->data(), 3 * kNumbers * n * sizeof(float));
  return out;
}

}  // namespace palladion::eval
