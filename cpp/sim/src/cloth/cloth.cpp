// A cloth's run: its name, and its steps on the card. How it is solved, and why so: the study's page (cloth.h).
#include "palladion/sim/cloth.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

#include "../together/partner.h"
#include "card.h"
#include "palladion/ir/shape_block.h"
#include "palladion/shaders/pld_sim_shaders.h"
#include "palladion/sim/solver_text.h"  // written by CMake: the hash of this directory's text
#include "record.h"
#include "tiles.h"
#include "worn.h"

namespace palladion::sim {
namespace {

using namespace cloth;

// The study's numbers. Each is said there with what it was tried against.
constexpr double kSoft = .25;       // of the fabric's stretch: nobody sees half a percent, and a step may be twice as long
constexpr double kUneven = 2.5;     // the square of how much faster than its middle point's a point's wobble may be
constexpr double kSafety = .55;     // of the longest step that the fastest wobble allows
constexpr double kPeriod = 1e-3;    // seconds: how often pairs are looked for and air is felt
constexpr double kDamp = .3;        // of a step
constexpr double kStill = .05, kHard = .12, kSoak = .1, kSqueeze = 1;
constexpr double kMostGap = .0025, kGapShare = .33;  // metres kept between two sides, and the most of the spacing
constexpr double kAhead = .5;       // of the spacing: how far a point may leave its straight way in a period before the step is done again with shorter ones
constexpr double kAir = 1.2;        // kg/m3
constexpr double kAcross = .5 * kAir * 1.6, kAlong = .5 * kAir * .05;  // clothFeel says what becomes of the first at larger angles
constexpr double kLean = .5, kStand = .9;  // how a wind presses on a sheet by what it is in the large: by the angle, and by its square
constexpr double kEven = .7;  // how much of a wind goes by the cloth in the large, against the triangle's own face
constexpr double kCrowd = .15, kMostCrowd = .4;  // the side of the cubes in which layers share the wind: of the side of a square as large as the cloth, and metres at most
constexpr std::uint32_t kCrowdEvery = 4;  // periods
constexpr std::uint64_t kMostPairs = 60, kMostHits = 200;  // of tiles that come near each other, a tile; of places that nearly touch, a point
constexpr std::uint64_t kAnyPairs = 65535, kAnyHits = 8'000'000;  // and of any cloth: what one dispatch goes over in some 50 ms on an L4
constexpr std::uint64_t kBoxesAtOnce = 20'000'000, kWoundAtOnce = 100'000'000;  // as long a dispatch: pairs of tiles whose boxes are held against each other, and points times faces that a skin's winding is added up from
constexpr double kMostSmall = 100'000;  // small steps in a step
constexpr std::uint64_t kCrowdBytes = 12ull * 4 * 32 * 32 * 32;
constexpr float kResting = 2e-5f;   // metres: a sample whose points all lie so near the last one's is that one
constexpr float kFar = 1e5f;        // where the last sample's points are before there was one
constexpr std::uint32_t kMostWait = 64;
constexpr double kFastest = 300;    // metres a second: no cloth is

constexpr std::uint32_t kStiffBody = 1u << 30;  // in Scene.bodyOf

std::uint32_t whole_tiles(std::uint32_t n) { return (n + 63) / 64 * 64; }
std::uint32_t most_of(std::uint64_t list, std::uint64_t most) { return std::uint32_t(std::min(list, most)); }

// ---- What holds for the whole run -----------------------------------------------------------------------------------

struct Fixed {
  Cloth cloth;
  std::uint32_t tiles = 0, faces = 0, pinned = 0;
  std::uint32_t all_tiles = 0, body_points = 0;  // with the bodies'; whole tiles of them
  bool ropes = false;                            // a point of a pin may be some way from its place
  Bytes constant;  // everything that kernels read and never write
  struct {
    std::uint64_t free, tiles, rim, tri, hin, off, gat, otri, oedge, near, face, fold, faces, fgat, foff, pins, body, body_of;
  } at{};          // where in it
  struct Bending {
    std::uint32_t body = 0, first = 0;  // where its points begin among the bodies'; behind the last body come the pins that are led
    std::vector<std::uint32_t> order;   // of each place there, which of its points stands in it; ~0: none
    std::size_t count = 0;              // its points
    bool closed = false;                // its skin may fold into itself, and is no obstacle there
    std::uint32_t tile = 0, end = 0;    // its tiles, from and to before
  };
  std::vector<Bending> bending;
  std::vector<std::array<float, 3>> body;  // the bodies' points as they stand there, those that bend as they start
  double crowded = 0, gap = 0, ahead = 0, folding = 0, mass = 0;  // radians a second of the fastest bend; a point's median mass
  std::uint32_t fewest = 1, small = 1;  // periods of a step at least, and small steps in it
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

/// The small step is as short as the fastest wobble anywhere asks, and a needle of a triangle, which a mesh that nobody cut for cloth has a few of, wobbles
/// a hundred times as fast as the others. Its points are made as heavy to push as it takes for them to go along with the rest; they fall as fast as any.
void slowed(const ClothMesh& m, const Edges& edges, const std::vector<std::array<double, 4>>& folds, const Fabric& fabric, std::vector<double>& mass) {
  const auto most_of = [&](const std::vector<double>& pull) {  // no wobble is faster than the root of the greatest of these over the mass
    std::vector<double> fast(m.points);
    for (std::size_t v = 0; v < m.points; ++v) fast[v] = pull[v] / mass[v];
    std::nth_element(fast.begin(), fast.begin() + std::ptrdiff_t(fast.size() / 2), fast.end());
    return kUneven * fast[fast.size() / 2];
  };
  std::vector<double> pull(m.points, 0), bend(m.points, 0);
  const double stiff = kSoft * std::max({fabric.stretch_warp, fabric.stretch_weft, fabric.shear}) / 2;
  for (std::size_t f = 0; f < m.faces.size(); ++f) {
    double side[3], all = 0;
    for (std::size_t k = 0; k < 3; ++k) {
      const auto &a = m.pattern[3 * f + (k + 1) % 3], &b = m.pattern[3 * f + (k + 2) % 3];
      all += side[k] = std::hypot(b[0] - a[0], b[1] - a[1]);
    }
    const auto &q0 = m.pattern[3 * f], &q1 = m.pattern[3 * f + 1], &q2 = m.pattern[3 * f + 2];
    const double twice = std::abs((q1[0] - q0[0]) * (q2[1] - q0[1]) - (q1[1] - q0[1]) * (q2[0] - q0[0]));
    for (std::size_t k = 0; k < 3; ++k) pull[m.faces[f][k]] += (m.layers.empty() ? 1 : m.layers[f][0]) * stiff * side[k] * all / twice;
  }
  for (std::size_t h = 0; h < edges.hinges.size(); ++h) {
    double all = 0;
    for (const double w : folds[h]) all += std::abs(w);
    for (std::size_t k = 0; k < 4; ++k) bend[edges.hinges[h][k]] += std::abs(folds[h][k]) * all;
  }
  const double most = std::max(most_of(pull), most_of(bend));  // the step goes by the faster of the two
  for (std::size_t v = 0; v < m.points; ++v) mass[v] = std::max(mass[v], std::max(pull[v], bend[v]) / most);
}

Fixed fixed_of(Cloth c) {
  Fixed out;
  const ClothMesh& m = c.mesh;
  if (m.points == 0 || m.faces.empty()) throw std::runtime_error("the cloth has no faces");
  if (m.pattern.size() != 3 * m.faces.size() || m.start.size() != m.points || (!m.layers.empty() && m.layers.size() != m.faces.size()))
    throw std::runtime_error("the cloth's pattern, start or layers are not as many as its faces' corners, its points and its faces");
  for (const auto& f : m.faces)
    for (const std::uint32_t v : f)
      if (v >= m.points) throw std::runtime_error("a face of the cloth names a point that there is not");
  if (c.worn.among.size() != c.worn.shares.size()) throw std::runtime_error("what is drawn of the cloth doesn't say of each point where on it that is");
  for (const auto& a : c.worn.among)
    for (const std::uint32_t v : a)
      if (v >= m.points) throw std::runtime_error("what is drawn of the cloth names a point that the cloth has not");
  const Edges edges = edges_of(m.faces);
  Tiles t = tiles_of(m.points, m.faces, edges);
  std::vector<double> mass(m.points, 0);
  std::vector<double> lengths;
  std::vector<Face> face(m.faces.size());
  for (std::size_t f = 0; f < m.faces.size(); ++f) {
    const auto &q0 = m.pattern[3 * f], &q1 = m.pattern[3 * f + 1], &q2 = m.pattern[3 * f + 2];
    const double ax = q1[0] - q0[0], ay = q1[1] - q0[1], bx = q2[0] - q0[0], by = q2[1] - q0[1], det = ax * by - ay * bx;
    if (!(std::abs(det) > 1e-14)) throw std::runtime_error("a face of the cloth's pattern has no area");
    const double area = std::abs(det) / 2 * (m.layers.empty() ? 1 : m.layers[f][0]);
    face[f] = {{float(by / det), float(-bx / det), float(-ay / det), float(ax / det)}, float(area)};
    for (const std::uint32_t v : m.faces[f]) mass[v] += c.fabric.weight * area / 3;
    out.crowded += std::abs(det) / 2;
    lengths.insert(lengths.end(), {std::hypot(ax, ay), std::hypot(bx, by), std::hypot(bx - ax, by - ay)});
  }
  out.crowded = std::min(kMostCrowd, kCrowd * std::sqrt(out.crowded));
  for (const double w : mass)
    if (!(w > 0)) throw std::runtime_error("a point of the cloth is in no face");
  const auto median = [](std::vector<double> v) {
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(v.size() / 2), v.end());
    return v[v.size() / 2];
  };
  const std::vector<std::array<double, 4>> folds = folds_of(m, edges, c.fabric.bend_warp, c.fabric.bend_weft);
  slowed(m, edges, folds, c.fabric, mass);
  const Wobble wobble = fastest_of(m, edges, folds, mass, {kSoft * c.fabric.stretch_warp, kSoft * c.fabric.stretch_weft, kSoft * c.fabric.shear});
  out.gap = std::min(kMostGap, kGapShare * median(lengths)), out.ahead = std::max(out.gap, kAhead * median(lengths)), out.folding = wobble.across, out.mass = median(mass);
  // The small step is what the faster of the two wobbles allows, in the cloth's plane or across it. What damps a bend comes from the
  // speeds before the step and so takes from its room: a bend holds while (w t)^2 + 2 foldDamp w^2 t is below 4, and with the most that
  // write_record gives, .4 for the second's half, that is 2 at this step.
  const double fastest = std::max(wobble.along, wobble.across), periods = std::ceil(c.step / kPeriod), small = periods * std::max(std::ceil(c.step / periods * fastest / (kSafety * 2)), 1.);
  if (!(c.step > 0) || !(small <= kMostSmall) || !std::isfinite(wobble.across)) {
    const bool bends = wobble.across > wobble.along;
    char why[400];
    std::snprintf(why, sizeof why, "the cloth would take %.3g small steps in a step of %.3g s, and %.0f are the most: it is very stiff to %s (%.3g %s) for its weight (%.3g kg/m2) with its points %.3g mm apart, the closest %.3g. Points further apart, a softer fabric or a heavier one take fewer",
                  small, c.step, kMostSmall, bends ? "bend" : "stretch", bends ? std::max(c.fabric.bend_warp, c.fabric.bend_weft) : std::max({c.fabric.stretch_warp, c.fabric.stretch_weft, c.fabric.shear}), bends ? "N m" : "N/m",
                  c.fabric.weight, 1000 * median(lengths), 1000 * *std::ranges::min_element(lengths));
    throw std::runtime_error(why);
  }
  out.fewest = std::uint32_t(periods), out.small = std::uint32_t(small);

  const std::uint32_t points = whole_tiles(m.points);
  std::vector<float> free(points, 0);
  for (std::size_t v = 0; v < mass.size(); ++v) free[v] = float(1 / mass[v]);
  std::vector<Face> faces;
  std::vector<std::array<float, 4>> fold;
  for (const std::uint32_t f : t.face_of) faces.push_back(face[f]);
  for (const std::uint32_t h : t.hinge_of) fold.push_back({float(folds[h][0]), float(folds[h][1]), float(folds[h][2]), float(folds[h][3])});
  std::vector<PinnedPoint> pins;
  std::vector<char> held(m.points, 0);
  for (std::uint32_t p = 0; p < c.pins.size(); ++p) {
    if (c.pins[p].at.size() != c.pins[p].points.size() || (!c.pins[p].far.empty() && c.pins[p].far.size() != c.pins[p].points.size()))
      throw std::runtime_error("a pin of the cloth has not a place for each of its points");
    for (std::size_t i = 0; i < c.pins[p].points.size(); ++i) {
      const std::uint32_t v = c.pins[p].points[i];
      if (v >= m.points) throw std::runtime_error("a pin holds a point that the cloth has not");
      const float far = c.pins[p].far.empty() ? 0 : c.pins[p].far[i];
      if (!(far >= 0)) throw std::runtime_error("a point of the cloth may be less than nothing from where a pin holds it");
      if (std::exchange(held[v], 1)) continue;
      pins.push_back({v, p, c.pins[p].at[i], c.pins[p].stiff >= 0 ? kTied | std::uint32_t(c.pins[p].stiff) : c.pins[p].led ? std::uint32_t(i + 1) : 0, far});  // where that is, once the bodies' points are counted
      out.ropes = out.ropes || far > 0;
    }
  }
  // The bodies' points stand behind the cloth's, from a whole tile on.
  out.tiles = std::uint32_t(t.tiles.size());
  std::vector<std::array<float, 3>> body;
  std::vector<std::uint32_t> body_of;
  auto all_faces = m.faces;  // the cloth's, then the bodies'
  for (std::uint32_t b = 0; b < c.bodies.size(); ++b) {
    const ClothBody& q = c.bodies[b];
    for (const auto& f : q.faces)
      for (const std::uint32_t v : f)
        if (v >= q.points.size()) throw std::runtime_error("a face of what the cloth touches names a point that there is not");
    const BodyTiles s = body_tiles(q, points + std::uint32_t(body.size()));
    for (Tile tile : s.tiles.tiles) {
      tile.rim0 += std::uint32_t(t.rim.size()), tile.otri0 += std::uint32_t(t.otri.size()), tile.oedge0 += std::uint32_t(t.oedge.size());
      t.tiles.push_back(tile);
    }
    t.rim.insert(t.rim.end(), s.tiles.rim.begin(), s.tiles.rim.end()), t.otri.insert(t.otri.end(), s.tiles.otri.begin(), s.tiles.otri.end());
    t.oedge.insert(t.oedge.end(), s.tiles.oedge.begin(), s.tiles.oedge.end());
    if (q.bends) out.bending.push_back({b, std::uint32_t(body.size()), s.points, q.points.size(), !q.open && !s.tiles.tiles.empty(), std::uint32_t(t.tiles.size() - s.tiles.tiles.size()), std::uint32_t(t.tiles.size())});
    std::vector<std::uint32_t> place(q.points.size(), 0);  // of each of its points, where it stands now
    for (std::size_t i = 0; i < s.points.size(); ++i)
      if (s.points[i] != ~0u) place[s.points[i]] = points + std::uint32_t(body.size() + i);
    for (const auto& f : q.faces) all_faces.push_back({place[f[0]], place[f[1]], place[f[2]]});
    for (const std::uint32_t v : s.points) {
      body.push_back(v == ~0u ? std::array<float, 3>{} : q.points[v]);
      body_of.push_back(v == ~0u ? v : (q.stiff >= 0 ? std::uint32_t(q.stiff) | kStiffBody : std::uint32_t(c.pins.size()) + b) | (q.open ? 1u << 31 : 0u));
    }
  }
  out.all_tiles = std::uint32_t(t.tiles.size()), out.body_points = std::uint32_t(body.size());
  if (out.all_tiles > 65535) throw std::runtime_error("the cloth and what it touches have more than four million points");
  std::vector<std::uint32_t> of(points + body.size() + 1, 0), gat(3 * all_faces.size());  // of each point its faces
  for (const auto& f : all_faces)
    for (const std::uint32_t v : f) ++of[v + 1];
  for (std::size_t v = 0; v + 1 < of.size(); ++v) of[v + 1] += of[v];
  std::vector<std::uint32_t> next(of.begin(), of.end() - 1);
  for (std::size_t k = 0; k < 3; ++k)
    for (std::size_t f = 0; f < all_faces.size(); ++f) gat[next[all_faces[f][k]]++] = std::uint32_t(f);
  std::vector<std::uint32_t> led_from(c.pins.size(), 0);
  for (std::uint32_t p = 0; p < c.pins.size(); ++p) {
    if (!c.pins[p].led) continue;
    led_from[p] = std::uint32_t(body.size());
    Fixed::Bending b{std::uint32_t(c.bodies.size()) + p, led_from[p], std::vector<std::uint32_t>(c.pins[p].at.size()), c.pins[p].at.size(), false, 0, 0};
    std::iota(b.order.begin(), b.order.end(), 0u);
    out.bending.push_back(std::move(b));
    body.insert(body.end(), c.pins[p].at.begin(), c.pins[p].at.end());
  }
  for (PinnedPoint& p : pins)
    if (p.led && !(p.led & kTied)) p.led += led_from[p.hold];
  out.at = {put(out.constant, free), put(out.constant, t.tiles), put(out.constant, t.rim), put(out.constant, t.tri), put(out.constant, t.hin), put(out.constant, t.off),
            put(out.constant, t.gat), put(out.constant, t.otri), put(out.constant, t.oedge), put(out.constant, t.near), put(out.constant, faces), put(out.constant, fold),
            put(out.constant, all_faces), put(out.constant, gat), put(out.constant, of), put(out.constant, pins), put(out.constant, body), put(out.constant, body_of)};
  out.constant.resize((out.constant.size() + 15) / 16 * 16);
  out.faces = std::uint32_t(m.faces.size()), out.pinned = std::uint32_t(pins.size());
  out.cloth = std::move(c), out.body = std::move(body);
  return out;
}

// ---- What a step is given, as bytes ---------------------------------------------------------------------------------

struct GivenHead {
  ClothSpace space;
  float rub;
  std::uint32_t winds, holds, bends;
};
Bytes bytes_of(const ClothGiven& g) {
  const GivenHead head{g.space, g.rub, std::uint32_t(g.winds.size()), std::uint32_t(g.holds.size()), std::uint32_t(g.bends.size())};
  Bytes out(sizeof head);
  std::memcpy(out.data(), &head, sizeof head);
  const auto add = [&](const auto& v) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(v.data());
    out.insert(out.end(), p, p + v.size() * sizeof v[0]);
  };
  add(g.winds), add(g.holds), add(g.bends);
  return out;
}
ClothGiven given_of(std::span<const std::uint8_t> in) {
  GivenHead head{};
  if (in.size() < sizeof head) throw std::runtime_error("a cloth's step was given nothing");
  std::memcpy(&head, in.data(), sizeof head);
  ClothGiven g{head.space, head.rub, std::vector<ClothGust>(head.winds), std::vector<ClothHold>(head.holds), std::vector<std::array<ir::Hash, 2>>(head.bends)};
  in = in.subspan(sizeof head);
  if (in.size() != head.winds * sizeof(ClothGust) + head.holds * sizeof(ClothHold) + head.bends * sizeof g.bends[0]) throw std::runtime_error("a cloth's step was given something else");
  const auto take = [&](auto& v) {
    const std::size_t bytes = v.size() * sizeof v[0];
    if (bytes) std::memcpy(v.data(), in.data(), bytes);
    in = in.subspan(bytes);
  };
  take(g.winds), take(g.holds), take(g.bends);
  return g;
}

// ---- On the card ----------------------------------------------------------------------------------------------------

struct Kernels {
  std::shared_ptr<gpu::Pipeline> move, rebase, bodies, swing, pins, feel, boxes, crowd, pairs, args, find, touch, remember, recall, span, lumps, folded, far, store, pack, touch_both, move_both;
};
Kernels kernels_on(gpu::Device& d) {
  const auto make = [&](std::shared_ptr<const gpu::ShaderModule> m, const char* entry) {
    auto p = d.computePipeline({std::move(m), entry, std::string("sim.") + entry});
    if (!p) throw std::runtime_error(std::string("the card made no pipeline of the cloth's kernel ") + entry);
    return p;
  };
  using namespace shaders;
  return {make(cloth_step(), "clothMove"),   make(cloth_slow(), "clothRebase"), make(cloth_slow(), "clothBodies"), make(cloth_slow(), "clothSwing"), make(cloth_slow(), "clothPins"),     make(cloth_slow(), "clothFeel"),   make(cloth_touch(), "clothBoxes"), make(cloth_slow(), "clothCrowd"),
          make(cloth_touch(), "clothPairs"), make(cloth_touch(), "clothArgs"),  make(cloth_touch(), "clothFind"),    make(cloth_touch(), "clothTouch"), make(cloth_touch(), "clothRemember"),
          make(cloth_touch(), "clothRecall"), make(cloth_touch(), "clothSpan"), make(cloth_touch(), "clothLumps"),  make(cloth_touch(), "clothFolded"), make(cloth_pack(), "clothFar"),   make(cloth_pack(), "clothStore"),    make(cloth_pack(), "clothPack"),
          make(cloth_touch(), "clothTouchBoth"), make(cloth_step(), "clothMoveBoth")};
}

// How a step is cut, which hangs on how the last ones went.
struct Course {
  std::uint32_t periods = 1;  // of a step
  std::uint32_t calls = 0, wait = 4, tried = 0;  // steps that went well with so many; after how many fewer are tried; whether this one tries them
};

struct Kept {  // a state's head; then what lies in the state's first part, in its order
  char magic[16];
  std::uint32_t points, touching;
  Course course;
  std::uint32_t at;  // the step
};
constexpr char kMagic[16] = "pld.cloth/2";

using Points = std::function<ClothPoints(std::uint32_t, const ir::Hash&)>;

class ClothSolver final : public ClothPartner {
 public:
  /// `grow`: how a run with stiff bodies gets new room; none: there are none.
  ClothSolver(const Fixed& f, const Points& points_by_name, gpu::Device& d, std::function<void()> grow = {}) : beside_(grow), grow_(std::move(grow)), f_(f), points_by_name_(points_by_name), d_(d), k_(kernels_on(d)), n_(f.cloth.mesh.points), points_(whole_tiles(n_)), h_(f.cloth.step) {
    if (!beside_) constant_ = resident(d, f.constant, "a cloth's mesh");
    fewest_ = f.fewest, small_ = f.small;
    most_pairs_ = most_of(std::max(4096ull, f.all_tiles * 24ull), kAnyPairs), most_hits_ = most_of(std::max(65536ull, n_ * 8ull), kAnyHits);
    pace(fewest_);
    // Contact's smallest push: finer than `still`, or what lies would toggle between two of them for ever.
    quantum_ = float(f.mass * f.gap / (dt_ * dt_) * (beside_ ? 1.3e-7 : 2e-9));  // a point between a chest and the floor carries more
    beat_ = float(h_ / small_);
    if (!beside_) make_room();
  }
  ~ClothSolver() override {
    own_.reset();
    if (constant_) constant_->retire();
  }

  void lay(const Of& of, bool kept) override {
    const std::uint64_t n = points_, all = n + f_.body_points;
    if (kept) {
      o_.S0 = of(24 * all), o_.S1 = of(24 * all), o_.X = of(12 * all), o_.many = of(4 * n), o_.way = of(12 * n), o_.loose = of(8 * n), o_.stored = of(12 * n), o_.count = of(64);
      o_.hits0 = of(28ull * most_hits_), o_.hits1 = of(28ull * most_hits_);
      return;
    }
    table_ = std::bit_ceil(2 * most_hits_);
    o_.F = of(16 * n), o_.push = of(12 * n), o_.w = of(4 * n), o_.from = of(12 * n), o_.room = of(8 * n), o_.pairs = of(8ull * most_pairs_), o_.table = of(4ull * table_), o_.boxes = of(68ull * f_.all_tiles), o_.rope = of(28 * n), o_.crowd = of(kCrowdBytes), o_.ride = of(32 * n), o_.swing = of(36 * std::max<std::size_t>(f_.cloth.pins.size() + f_.cloth.bodies.size(), 1));
    o_.among = of(4 * n), o_.wide = of(12 * n), o_.away = of(4ull * f_.body_points), o_.span = of(28), told_ = false;
    if (std::ranges::any_of(f_.bending, &Fixed::Bending::closed)) o_.lumps = of(28ull * f_.all_tiles), o_.wound = of(4ull * f_.body_points);
    if (beside_) o_.tied = of(4 * n), o_.eases = of(24 * n);
    for (Slot& s : slots_) {
      s.holds.assign(f_.bending.size(), {}), s.whole = false;
      if (!f_.bending.empty()) s.at = of(12ull * f_.body.size()), s.speed = of(12ull * f_.body.size());
    }
  }
  Card::Sizes sizes() const override {
    Card::Sizes s;
    s.record = sizeof(Scene) + sizeof(ClothHold) * std::max<std::size_t>(f_.cloth.pins.size() + f_.cloth.bodies.size(), 1);
    std::uint64_t whole = 24ull * points_;
    for (const auto& [where, bytes] : lying()) whole += bytes;
    s.back = std::max<std::uint64_t>({4ull * (kHeadWords + 8 * (points_ / 64) + 3 * points_), whole, kPiece}), s.from = std::max<std::uint64_t>(24ull * points_, kPiece);
    s.at_once = std::clamp(3'600'000u / std::max(n_, 1u), 24u, 160u);
    return s;
  }
  void sit(Card* card) override { card_ = card, flip_ = turn_ = flip0_ = turn0_ = 0; }
  const Bytes& constant() const override { return f_.constant; }

  void begin() override {
    course_ = {fewest_, 0, 4, 0}, at_ = 0;
    pace(fewest_);
    std::vector<V3> x(points_, V3{});
    std::copy(f_.cloth.mesh.start.begin(), f_.cloth.mesh.start.end(), x.begin());
    clear();
    card_->write(o_.X, raw(x));
    ready();
    card_->finish();
  }

  void take(std::span<const std::uint8_t> given) override {
    given_ = given_of(given);
    if (given_.winds.size() > 4 || given_.holds.size() != f_.cloth.pins.size() + f_.cloth.bodies.size()) throw std::runtime_error("a cloth's step was given more than four winds, or not a hold for each pin and each body");
    if (given_.bends.size() != f_.bending.size()) throw std::runtime_error("a cloth's step was not told where the points of each body that bends are");
    before_ = course_, flip0_ = flip_, turn0_ = turn_;
    // A start under strain comes loose slowly: no further in a period than what is looked for.
    calm_ = at_ * h_ < f_.cloth.calm - 1e-9 ? float(.4 * (2 * f_.gap) * fewest_ / h_) : 0;
    measures_ = {}, told_ = false, over_pairs_ = over_hits_ = 0;
  }
  void undo(bool all) override {
    flip_ = flip0_, turn_ = turn0_;
    if (all) course_ = before_;
    card_->fill(o_.count + 4, 12, 0);
    nothing_given(), ready();
  }
  void cut(std::uint32_t periods, std::uint32_t subs) override {
    pace(periods, subs);
    if (measures_.again > 40) throw std::runtime_error("a step of the cloth did not come to an end: its points stray however short the periods are");
    bend();
    card_->fill(o_.count + 4, 12, 0), card_->fill(o_.count + 44, 16, 0);
  }
  Verdict told(bool anew) override {
    push(k_.far, {}, {points_ / 64});
    const std::array<std::uint32_t, 16> count = counts();
    over_pairs_ = count[1] > most_pairs_ ? count[1] : 0, over_hits_ = count[2] > most_hits_ ? count[2] : 0;
    if (count[11]) throw std::runtime_error("the table of the cloth's pairs was too small");
    measures_.fastest = std::sqrt(std::bit_cast<float>(count[12])), measures_.touching = count[7];
    Verdict v;
    v.longer = over_pairs_ || over_hits_, v.shorter = count[3] != 0 && subs_ > 1;
    if (v.good() && !anew && (count[14] || !(measures_.fastest < kFastest)))
      throw std::runtime_error("the cloth blew up: " + (count[14] ? std::to_string(count[14]) + " of its points are no numbers" : "a point goes " + std::to_string(int(measures_.fastest)) + " m/s"));
    if (!v.good()) ++measures_.again;
    return v;
  }
  void lengthen() override {
    if (!over_pairs_ && !over_hits_) return;
    // A cloth crumpled up on the floor has some 40 a point. One dispatch goes over a list, and must not hold the card for long.
    if (over_pairs_ > std::min(kMostPairs * f_.all_tiles + 4096, kAnyPairs) || over_hits_ > std::min(kMostHits * n_ + 65536, kAnyHits))
      throw std::runtime_error("the cloth is balled up or gone to pieces: its " + std::to_string(n_) + " points nearly touch in " + (over_hits_ ? std::to_string(over_hits_ / 1000) + " thousand" : "far too many") + " places");
    if (over_pairs_) most_pairs_ = most_of(over_pairs_ + over_pairs_ / 2ull, kAnyPairs);
    if (over_hits_) most_hits_ = most_of(over_hits_ + over_hits_ / 2ull, kAnyHits);
  }
  std::uint32_t small() const override { return small_; }
  std::uint32_t periods() const override { return course_.periods; }
  void halved() override { course_.periods *= 2; }
  double straight() const override { return .5 * f_.gap + .5 * f_.ahead; }  // cloth_scene.slang's looseness of a body
  void waits(bool on) override { waits_ = on; }
  bool first(const Stop& stop) override { return fold(stop); }
  void went() override {
    measures_.shortest = h_ / course_.periods;
    // Periods stay as short as the last step needed, and are tried longer after four steps that went well, or after twice as
    // many as the last time if that failed. What was done again for want of room alone says nothing here: how long the lists are is no
    // part of the state, and a run that is gone on with has other ones.
    course_.calls = course_.periods != before_.periods ? 0 : course_.calls + 1;
    if (course_.periods > before_.periods && course_.tried) course_.wait = std::min(2 * course_.wait, kMostWait);
    else if (course_.calls == 1 && course_.tried) course_.wait = 4;
    course_.tried = 0;
    if (course_.calls >= course_.wait && course_.periods > fewest_) course_.periods /= 2, course_.calls = 0, course_.tried = 1;
    ++at_;
  }

  void open(std::uint32_t j) override {
    const std::uint32_t groups = points_ / 64;
    Push p = of_period(j);
    push(k_.rebase, p, {groups});
    const std::uint32_t holds = std::uint32_t(given_.holds.size());
    if (f_.body_points) push(k_.bodies, p, {f_.body_points / 64}), push(k_.swing, p, {(holds + 63) / 64});
    if (f_.pinned) push(k_.pins, p, {(f_.pinned + 63) / 64});
    if (j % kCrowdEvery == 0) card_->fill(o_.crowd, kCrowdBytes, 0), push(k_.crowd, p, {groups});
    push(k_.feel, p, {groups});
    card_->fill(o_.table, 4ull * table_, 0);
    turn_ ^= 1;
    push(k_.remember, p, {1, 1});
    push(k_.boxes, p, {f_.all_tiles});
    const std::uint32_t rows = std::max(1u, std::uint32_t(kBoxesAtOnce / f_.all_tiles));  // in what order the pairs come is nothing's concern, from many threads as they are
    for (p.first = 0; p.first < f_.tiles; p.first += rows) push(k_.pairs, p, {std::min(rows, f_.tiles - p.first)});
    push(k_.args, p, {1}, true);
    push(k_.find, p, {1, 0});
    p.which = 1;
    push(k_.args, p, {1}, true);
    push(k_.recall, p, {1, 1});
  }
  void touch(std::uint32_t j, std::uint32_t i) override {
    Push p = of_period(j);
    p.sub = i, p.which = 1;
    push(beside_ ? k_.touch_both : k_.touch, p, {1, 1});
  }
  void move(std::uint32_t j, std::uint32_t i) override {
    Push p = of_period(j);
    p.sub = i, p.which = 1;
    push(beside_ ? k_.move_both : k_.move, p, {f_.tiles});
    flip_ ^= 1;
  }
  void close(std::uint32_t) override {}
  bool leave(const Stop& stop) override { return std::exchange(sent_, false) && stop && stop(); }

  bool step(std::span<const std::uint8_t> given, const Stop& stop) override {
    take(given);
    card_->save();
    for (;;) {
      cut(course_.periods, (small_ + course_.periods - 1) / course_.periods);
      if (!all_periods(stop)) {
        card_->finish();
        card_->load(), undo(true);
        card_->finish();
        return false;
      }
      const Verdict v = told(false);
      if (v.good()) break;
      card_->load(), undo(false);
      if (v.shorter && !v.longer) halved();
      if (v.longer) {  // a list that ran over is made longer, so no pair is ever left out
        const Bytes state = keep();
        const Course course = course_, before = before_;
        lengthen(), make_room(), restore(state), course_ = course, before_ = before;  // a state that is brought in lies in the first halves
        card_->save();
      }
    }
    went();
    return true;
  }

  std::vector<Block> samples() override {
    const std::uint32_t groups = points_ / 64, places = 8 * groups, speeds = places + (3 * n_ + 1) / 2;
    card_->fill(o_.count + 48, 12, 0);
    push(k_.far, {}, {groups});
    Push p;
    p.b[0] = kResting * kResting;
    push(k_.store, p, {groups});
    card_->read(o_.count, 64);
    Push q;
    q.sub = places, q.which = speeds;
    push(k_.pack, q, {groups}, false, true);
    const Bytes back = card_->finish();
    const auto* words = reinterpret_cast<const std::uint32_t*>(back.data());
    Block out;
    if (std::bit_cast<float>(words[13]) <= kResting * kResting) {
      out.same = true;
      return {out};
    }
    if (words[14]) throw std::runtime_error("the cloth blew up: " + std::to_string(words[14]) + " of its points are no numbers");
    Block all = packed(back.data() + 4 * kHeadWords, groups, places, speeds);
    return {f_.cloth.worn.among.empty() ? std::move(all) : worn_by(f_.cloth.worn, f_.cloth.mesh.faces, all)};
  }

  Bytes keep() override {
    // Pairs that rub nothing are found again as they were; the others stand in the order of their names.
    const std::uint32_t touching = std::min(counts()[7], most_hits_);
    card_->read(flip_ ? o_.S1 : o_.S0, 24ull * points_);
    for (const auto& [at, bytes] : lying()) card_->read(at, bytes);
    Bytes all = card_->finish();
    std::uint64_t whole = 24ull * points_;
    for (const auto& [at, bytes] : lying()) whole += bytes;
    all.resize(whole);
    for (std::uint64_t from = 0, end = 28ull * touching; from < end; from += kPiece) {
      const std::uint64_t piece = std::min(kPiece, end - from);
      card_->read((turn_ ? o_.hits1 : o_.hits0) + from, piece);
      const Bytes now = card_->finish();
      all.insert(all.end(), now.begin(), now.begin() + std::ptrdiff_t(piece));
    }
    std::vector<Contact> pairs(touching);
    if (touching) std::memcpy(pairs.data(), all.data() + whole, 28ull * touching);
    std::erase_if(pairs, [](const Contact& c) { return c.rub == V3{}; });
    std::sort(pairs.begin(), pairs.end(), [](const Contact& a, const Contact& b) { return std::tie(a.a, a.b, a.c, a.d) < std::tie(b.a, b.b, b.c, b.d); });
    all.resize(whole);
    Kept head{};
    std::memcpy(head.magic, kMagic, sizeof kMagic);
    head.points = n_, head.touching = std::uint32_t(pairs.size()), head.course = course_, head.at = at_;
    Bytes out(sizeof head + all.size() + 28 * pairs.size());
    std::memcpy(out.data(), &head, sizeof head), std::memcpy(out.data() + sizeof head, all.data(), all.size());
    if (!pairs.empty()) std::memcpy(out.data() + sizeof head + all.size(), pairs.data(), 28 * pairs.size());
    return out;
  }

  bool longer_for(std::span<const std::uint8_t> kept) override {
    Kept head{};
    if (kept.size() < sizeof head) return false;
    std::memcpy(&head, kept.data(), sizeof head);
    if (head.touching <= most_hits_ || head.touching > kAnyHits) return false;  // what isn't its state is refused by restore
    most_hits_ = most_of(head.touching + head.touching / 2ull, kAnyHits);
    return true;
  }
  void restore(std::span<const std::uint8_t> kept) override {
    Kept head{};
    std::uint64_t whole = 24ull * points_;
    for (const auto& [at, bytes] : lying()) whole += bytes;
    if (kept.size() < sizeof head) throw std::runtime_error("no state of this cloth");
    std::memcpy(&head, kept.data(), sizeof head);
    if (std::memcmp(head.magic, kMagic, sizeof kMagic) != 0 || head.points != n_ || kept.size() != sizeof head + whole + 28ull * head.touching) throw std::runtime_error("no state of this cloth");
    if (head.touching > kAnyHits) throw std::runtime_error("no state of this cloth");
    if (longer_for(kept)) make_room();
    course_ = head.course, at_ = head.at;
    pace(course_.periods);
    clear();
    std::span<const std::uint8_t> rest = kept.subspan(sizeof head);
    const auto take = [&](std::uint64_t at, std::uint64_t bytes) { card_->write(at, rest.first(bytes)), rest = rest.subspan(bytes); };
    take(o_.S0, 24ull * points_);
    for (const auto& [at, bytes] : lying()) take(at, bytes);
    take(o_.hits0, 28ull * head.touching);
    card_->fill(o_.count + 28, 4, head.touching);
    ready();
    card_->finish();
  }

  Measures measures() const override { return measures_; }

 private:
  static constexpr std::uint32_t kHeadWords = 16;  // of what comes back with a sample: the counts
  static constexpr std::uint64_t kPiece = 28ull << 17;  // bytes at a time, of the pairs that go to and fro with a state

  Push of_period(std::uint32_t j) const {
    Push p;
    p.a[0] = float(h_), p.a[1] = float(j) / float(course_.periods), p.a[2] = float(j + 1) / float(course_.periods), p.a[3] = dt_ * float(subs_);
    return p;
  }

  template <class T>
  static std::span<const std::uint8_t> raw(const std::vector<T>& v) { return {reinterpret_cast<const std::uint8_t*>(v.data()), v.size() * sizeof(T)}; }

  // Beside the points' places in the small steps: what the next step hangs on, and where the last sample was.
  std::array<std::pair<std::uint64_t, std::uint64_t>, 5> lying() const {
    return {{{o_.X, 12ull * points_}, {o_.many, 4ull * points_}, {o_.way, 12ull * points_}, {o_.loose, 8ull * points_}, {o_.stored, 12ull * points_}}};
  }

  // A step in so many periods, of not fewer small steps in all.
  void pace(std::uint32_t periods, std::uint32_t subs) { course_.periods = periods, subs_ = subs, dt_ = float(h_ / periods / subs); }
  void pace(std::uint32_t periods) { pace(periods, (small_ + periods - 1) / periods); }

  void make_room() {
    if (beside_) return grow_();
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
      throw std::runtime_error("a cloth of " + std::to_string(n_) + " points with " + std::to_string(most_hits_ / 1000) + " thousand places where it nearly touches takes " + std::to_string((at + kept) >> 20) +
                               " MB of the card, which it has not free. A larger spacing= takes less, as does a smaller cloth, or wait until others have done (" + e.what() + ")");
    }
    own_->record = [this](std::span<std::byte> to, const Card::Places& p) { write_record(to, p); };
    sit(own_.get());
  }

  // The points of the bodies that bend, as the step begins and as it ends: two slots that change places from step to step, so that
  // what was the end is there already.
  void bend() {
    if (f_.bending.empty()) return;
    const auto there = [&](std::size_t end) {
      std::size_t n = 0;
      for (std::size_t k = 0; k < f_.bending.size(); ++k) n += slots_[end].holds[k] == given_.bends[k][0];
      return n;
    };
    if (there(1) > there(0)) std::swap(slots_[0], slots_[1]);
    const std::vector<std::array<float, 3>> none(f_.body.size());
    std::map<std::pair<std::uint32_t, ir::Hash>, ClothPoints> seen;
    for (std::size_t end = 0; end < 2; ++end) {
      Slot& s = slots_[end];
      if (!std::exchange(s.whole, true)) card_->write(s.at, raw(f_.body)), card_->write(s.speed, raw(none));
      for (std::size_t k = 0; k < f_.bending.size(); ++k) {
        const ir::Hash& name = given_.bends[k][end];
        if (s.holds[k] == name) continue;
        const Fixed::Bending& b = f_.bending[k];
        const auto [at, fresh] = seen.try_emplace({b.body, name});
        if (fresh) at->second = points_by_name_(b.body, name);
        if (at->second.at.size() != b.count || at->second.speed.size() != b.count) throw std::runtime_error("what the cloth touches or hangs from has other points than when it began");
        std::vector<std::array<float, 3>> place(b.order.size()), speed(b.order.size());
        for (std::size_t i = 0; i < b.order.size(); ++i)
          if (b.order[i] != ~0u) place[i] = at->second.at[b.order[i]], speed[i] = at->second.speed[b.order[i]];
        card_->write(s.at + 12ull * b.first, raw(place)), card_->write(s.speed + 12ull * b.first, raw(speed));
        s.holds[k] = name;
      }
      card_->flush();  // what is written at once is no more than the state
    }
  }

  // What contact gives in a small step, before there is any.
  void nothing_given() {
    card_->fill(o_.F, 16ull * points_, 0), card_->fill(o_.wide, 12ull * points_, 0), card_->fill(o_.ride, 32ull * points_, 0), card_->fill(o_.room, 8ull * points_, ~0u);
    if (beside_) card_->fill(o_.eases, 24ull * points_, 0);
  }
  void clear() {
    flip_ = turn_ = 0;
    const std::uint64_t all = points_ + f_.body_points;
    card_->fill(o_.S0, 24 * all, 0), card_->fill(o_.S1, 24 * all, 0), card_->fill(o_.X, 12 * all, 0), card_->fill(o_.many, 4ull * points_, 16);
    card_->fill(o_.way, 12ull * points_, 0), card_->fill(o_.loose, 8ull * points_, 0), card_->fill(o_.stored, 12ull * points_, std::bit_cast<std::uint32_t>(kFar));
    card_->fill(o_.count, 64, 0), nothing_given();
    if (f_.body_points) card_->fill(o_.away, 4ull * f_.body_points, 0);
  }
  // The arguments by which the pairs that there are will be read.
  void ready() {
    Push p;
    p.which = 1;
    push(k_.args, p, {1}, true);
  }

  void write_record(std::span<std::byte> to, const Card::Places& p) const override {
    Scene s{};
    const auto state = [&](std::uint64_t at) { return p.state + at; };
    const auto fixed = [&](std::uint64_t at) { return p.constant + at; };
    s.S0 = state(o_.S0), s.S1 = state(o_.S1), s.X = state(o_.X), s.many = state(o_.many), s.way = state(o_.way), s.loose = state(o_.loose), s.hits0 = state(o_.hits0), s.hits1 = state(o_.hits1);
    s.stored = state(o_.stored), s.count = state(o_.count), s.F = state(o_.F), s.push = state(o_.push), s.w = state(o_.w), s.from = state(o_.from), s.room = state(o_.room);
    s.pairs = state(o_.pairs), s.table = state(o_.table), s.boxes = state(o_.boxes), s.rope = state(o_.rope), s.crowd = state(o_.crowd), s.ride = state(o_.ride), s.swing = state(o_.swing);
    s.away = state(o_.away), s.wound = state(o_.wound), s.lumps = state(o_.lumps), s.span = state(o_.span), s.among = state(o_.among), s.wide = state(o_.wide);
    s.free = fixed(f_.at.free), s.tiles = fixed(f_.at.tiles), s.rim = fixed(f_.at.rim), s.tri = fixed(f_.at.tri), s.hin = fixed(f_.at.hin), s.off = fixed(f_.at.off), s.gat = fixed(f_.at.gat);
    s.otri = fixed(f_.at.otri), s.oedge = fixed(f_.at.oedge), s.near = fixed(f_.at.near), s.face = fixed(f_.at.face), s.fold = fixed(f_.at.fold), s.faces = fixed(f_.at.faces);
    s.fgat = fixed(f_.at.fgat), s.foff = fixed(f_.at.foff), s.pins = fixed(f_.at.pins);
    if (!f_.body.empty()) s.bodyP = fixed(f_.at.body), s.bodyOf = fixed(f_.at.body_of);
    if (!f_.bending.empty())
      s.bodyP = state(slots_[0].at), s.bodyV = state(slots_[0].speed), s.bodyP1 = state(slots_[1].at), s.bodyV1 = state(slots_[1].speed), s.bends = 1;
    s.turns = p.turns, s.out = p.back + 4 * kHeadWords, s.holds = p.record + sizeof(Scene);
    s.tableN = table_, s.points = points_ + f_.body_points, s.cloth = n_, s.bodies = f_.body_points, s.tileN = f_.all_tiles, s.clothTiles = f_.tiles, s.maxPairs = most_pairs_, s.maxHits = most_hits_, s.base = points_, s.subs = subs_;
    s.pinN = f_.pinned, s.windN = std::uint32_t(given_.winds.size()), s.holdN = std::uint32_t(given_.holds.size());
    s.ropes = f_.ropes || std::ranges::any_of(given_.holds, [](const ClothHold& h) { return h.strength > 0 && (h.slack0 > 0 || h.slack1 > 0); });
    const Fabric& b = f_.cloth.fabric;
    s.kWarp = float(kSoft * b.stretch_warp), s.kWeft = float(kSoft * b.stretch_weft), s.kShear = float(kSoft * b.shear), s.squeeze = float(kSqueeze), s.damp = float(kDamp * h_ / small_);
    s.foldDamp = f_.folding > 0 ? float(std::min(b.loss, .4 / (h_ / small_ * f_.folding * f_.folding))) : 0;
    s.dt = dt_, s.gap = float(f_.gap), s.slack = float(f_.ahead), s.mu = float(b.friction), s.hard = float(kHard), s.soak = float(kSoak);
    s.airN = float(kAcross), s.airT = float(kAlong), s.lean = float(.5 * kAir * kLean), s.stand = float(.5 * kAir * kStand), s.crowded = float(f_.crowded), s.even = float(kEven), s.quantum = quantum_, s.still = float(kStill), s.calm = calm_, s.rub = std::min(given_.rub, .5f / dt_), s.space = given_.space;
    if (beside_) s.eases = state(o_.eases), s.tied = state(o_.tied), s.stiff = p.record + whole_bytes(sizes().record), s.waits = waits_, s.beat = beat_, s.mass = float(f_.mass);
    std::ranges::copy(f_.cloth.home, s.home);
    std::copy(given_.winds.begin(), given_.winds.end(), s.winds);
    std::memcpy(to.data(), &s, sizeof s);
    if (!given_.holds.empty()) std::memcpy(to.data() + sizeof s, given_.holds.data(), given_.holds.size() * sizeof(ClothHold));
  }

  void push(const std::shared_ptr<gpu::Pipeline>& kernel, Push p, Card::Groups groups, bool turns = false, bool back = false) {
    p.flip = flip_, p.turn = turn_;
    card_->run(kernel, p, groups, turns, back);
    if (card_->full()) card_->flush(), sent_ = true;
  }
  std::array<std::uint32_t, 16> counts() {
    card_->read(o_.count, 64);
    const Bytes back = card_->finish();
    std::array<std::uint32_t, 16> out{};
    std::memcpy(out.data(), back.data(), std::min(back.size(), sizeof out));
    return out;
  }

  // Where the skins of the bodies that bend have folded into themselves, as the step begins or as it ends. Once a step, as it hangs on
  // nothing that is done in it. False: to leave off.
  bool fold(const Stop& stop) {
    if (std::exchange(told_, true) || std::ranges::none_of(f_.bending, &Fixed::Bending::closed)) return true;
    Push p;
    p.a[0] = float(h_), p.a[1] = 0, p.a[2] = 1, p.a[3] = 1;  // the bodies' way in the whole step
    p.b[0] = float(2 * f_.gap);
    card_->fill(o_.span, 12, ~0u), card_->fill(o_.span + 12, 16, 0);
    push(k_.span, p, {points_ / 64}), push(k_.bodies, p, {f_.body_points / 64});
    for (p.which = 0; p.which < 2; ++p.which)
      for (const Fixed::Bending& b : f_.bending) {
        if (!b.closed) continue;
        p.first = b.tile, p.end = b.end;
        push(k_.lumps, p, {b.end - b.tile});
        // So many points and so many tiles at once that their faces, were all of them near, are no more than a dispatch may go over.
        const std::uint64_t faces = f_.cloth.bodies[b.body].faces.size(), groups = std::clamp<std::uint64_t>(kWoundAtOnce / (64 * faces), 1, 4096);
        const std::uint32_t tiles = 64 * faces <= kWoundAtOnce ? b.end - b.tile : std::uint32_t(kWoundAtOnce / (64 * kMostTouching)), all = std::uint32_t(b.order.size() / 64);
        for (std::uint32_t i = 0; i < all; i += std::uint32_t(groups))
          for (p.first = b.tile; p.first < b.end; p.first += tiles) {
            p.sub = b.first + 64 * i, p.end = std::min(b.end, p.first + tiles), p.c[0] = p.first == b.tile, p.c[1] = p.end == b.end;
            push(k_.folded, p, {std::min(all - i, std::uint32_t(groups))});
            if (leave(stop)) {
              told_ = false;
              return false;
            }
          }
      }
    return true;
  }

  bool all_periods(const Stop& stop) {
    if (!first(stop)) return false;
    for (std::uint32_t j = 0; j < course_.periods; ++j) {
      if (stop && stop()) return false;
      open(j);
      for (std::uint32_t i = 0; i < subs_; ++i) {
        touch(j, i), move(j, i);
        if (leave(stop)) return false;
      }
    }
    return true;
  }
  // A file of what the card has packed, with its head.
  Block packed(const std::uint8_t* body, std::uint32_t groups, std::uint32_t places, std::uint32_t speeds) const {
    ir::ShapeHead h{};
    std::memcpy(h.magic, ir::kShapeMagic, sizeof h.magic);
    h.points = n_, h.places = ir::PlaceForm::Groups, h.speeds = ir::SpeedForm::Groups;
    const auto next = [](std::uint64_t at) { return (at + 255) / 256 * 256; };
    const std::uint64_t groups_bytes = 32ull * groups, places_bytes = 6ull * n_, speeds_bytes = 4ull * n_;
    h.groups_at = 256, h.places_at = next(h.groups_at + groups_bytes), h.speeds_at = next(h.places_at + places_bytes), h.bytes = h.speeds_at + speeds_bytes;
    Block out;
    out.bytes.assign(h.bytes, 0);
    std::memcpy(out.bytes.data() + h.groups_at, body, groups_bytes);
    if (const float drawn = float(1 / f_.cloth.unit); drawn != 1) {  // a group's numbers all are lengths, or lengths a second
      auto* g = reinterpret_cast<float*>(out.bytes.data() + h.groups_at);
      for (std::uint32_t k = 0; k < 8 * groups; ++k) g[k] *= drawn;
    }
    std::memcpy(out.bytes.data() + h.places_at, body + 4ull * places, places_bytes);
    std::memcpy(out.bytes.data() + h.speeds_at, body + 4ull * speeds, speeds_bytes);
    constexpr float inf = std::numeric_limits<float>::infinity();
    std::array<float, 3> low{inf, inf, inf}, high{-inf, -inf, -inf}, fast{};
    for (std::uint32_t v = 0; v < n_; ++v) {
      const ir::ShapePoint p = ir::shape_point(h, out.bytes.data(), v);
      for (int k = 0; k < 3; ++k) low[k] = std::min(low[k], p.place[k]), high[k] = std::max(high[k], p.place[k]), fast[k] = std::max(fast[k], std::abs(p.speed[k]));
    }
    for (int k = 0; k < 3; ++k) h.low[k] = low[k], h.high[k] = high[k];
    std::memcpy(out.bytes.data(), &h, sizeof h);
    out.low = low, out.high = high, out.fastest = fast;
    return out;
  }

  const bool beside_;
  const std::function<void()> grow_;
  const Fixed& f_;
  const Points& points_by_name_;
  gpu::Device& d_;
  const Kernels k_;
  const std::uint32_t n_, points_;  // the cloth's points, and those with what fills its last tile
  const double h_;                  // a step's seconds
  std::shared_ptr<gpu::ResidentRange> constant_;
  std::unique_ptr<Card> own_;  // where nobody else is on it
  Card* card_ = nullptr;
  struct {
    std::uint64_t S0, S1, X, many, way, loose, stored, count, hits0, hits1, F, push, w, from, room, pairs, table, boxes, rope, crowd, ride, swing, among, wide, away, span, lumps, wound, tied, eases;
  } o_{};
  struct Slot {
    std::uint64_t at = 0, speed = 0;  // where in the state
    std::vector<ir::Hash> holds;      // the names of the points that each body that bends has in it
    bool whole = false;               // whether the others' are in it
  };
  std::array<Slot, 2> slots_;
  std::uint32_t fewest_ = 1, small_ = 1;  // Fixed's
  bool told_ = false;  // whether `away` is this step's
  bool sent_ = false;  // whether something went to the card since `stop` was asked
  std::uint32_t most_pairs_ = 0, most_hits_ = 0, table_ = 0;
  Course course_, before_;
  std::uint32_t subs_ = 1, flip_ = 0, turn_ = 0, at_ = 0, flip0_ = 0, turn0_ = 0;  // 0: as the step began
  std::uint32_t over_pairs_ = 0, over_hits_ = 0;  // how long a list should have been that ran over; 0: it didn't
  bool waits_ = false;
  float beat_ = 0, dt_ = 0, quantum_ = 0, calm_ = 0;
  ClothGiven given_;
  Measures measures_;
};

// ---- The plan -------------------------------------------------------------------------------------------------------

class ClothPlan final : public Plan {
 public:
  ClothPlan(Cloth cloth, std::function<ClothGiven(std::uint32_t)> given, Points points) : f_(fixed_of(std::move(cloth))), given_(std::move(given)), points_(std::move(points)) {
    settle = f_.cloth.settle, steps = f_.cloth.steps, a_second = std::uint32_t(std::lround(1 / f_.cloth.step));
  }
  double longest() const { return f_.cloth.step / f_.small; }
  ir::Hash start() const override {
    Bytes all;
    const auto add = [&](const void* p, std::size_t n) { all.insert(all.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
    const auto number = [&](double v) { add(&v, sizeof v); };
    const std::string_view text = kClothText;  // this solver's own, and its kernels as they were compiled for every backend
    add(text.data(), text.size());
    for (const auto& m : {shaders::cloth_step(), shaders::cloth_slow(), shaders::cloth_touch(), shaders::cloth_pack()}) {
      const ir::Hash spirv = ir::blake3(m->spirv), msl = ir::blake3({reinterpret_cast<const std::uint8_t*>(m->msl.data()), m->msl.size()});
      add(spirv.bytes.data(), 32), add(msl.bytes.data(), 32);
    }
    const Fabric& b = f_.cloth.fabric;
    for (const double v : {b.weight, b.stretch_warp, b.stretch_weft, b.shear, b.bend_warp, b.bend_weft, b.friction, b.loss, f_.cloth.step, f_.cloth.unit, f_.cloth.calm, double(f_.cloth.settle)}) number(v);
    add(f_.cloth.home.data(), sizeof f_.cloth.home);
    const ClothMesh& m = f_.cloth.mesh;
    number(m.points), number(double(m.faces.size())), number(double(m.layers.size()));
    add(m.faces.data(), m.faces.size() * 12), add(m.pattern.data(), m.pattern.size() * 16), add(m.start.data(), m.start.size() * 12), add(m.layers.data(), m.layers.size() * 8);
    const ClothWorn& w = f_.cloth.worn;
    number(double(w.among.size())), add(w.among.data(), w.among.size() * 12), add(w.shares.data(), w.shares.size() * 12);
    for (const ClothBody& b : f_.cloth.bodies) number(double(b.points.size())), number(double(b.faces.size())), number(b.open), number(b.bends), number(b.stiff), add(b.points.data(), b.points.size() * 12), add(b.faces.data(), b.faces.size() * 12);
    for (const ClothPin& p : f_.cloth.pins) number(double(p.points.size())), number(p.led), number(p.stiff), number(double(p.far.size())), add(p.points.data(), p.points.size() * 4), add(p.at.data(), p.at.size() * 12), add(p.far.data(), p.far.size() * 4);
    return ir::blake3(all);
  }
  Bytes given(std::uint32_t n) const override { return bytes_of(given_(n)); }
  std::unique_ptr<Solver> solver(gpu::Device* card) const override {
    if (!card) throw std::runtime_error("cloth is worked out on a card, and there is none");
    return std::make_unique<ClothSolver>(f_, points_, *card);
  }
  std::unique_ptr<ClothPartner> partner(gpu::Device& d, std::function<void()> grow) const { return std::make_unique<ClothSolver>(f_, points_, d, std::move(grow)); }
  double straight() const { return .5 * f_.gap + .5 * f_.ahead; }
  std::vector<std::array<ClothPoints, 2>> bends(std::uint32_t n) const {
    std::vector<std::array<ClothPoints, 2>> out;
    for (const auto& ends : given_(n).bends) {
      const std::uint32_t body = f_.bending.at(out.size()).body;
      out.push_back({points_(body, ends[0]), points_(body, ends[1])});
    }
    return out;
  }

 private:
  const Fixed f_;
  const std::function<ClothGiven(std::uint32_t)> given_;
  const Points points_;
};

}  // namespace

std::unique_ptr<Plan> cloth_plan(Cloth cloth, std::function<ClothGiven(std::uint32_t)> given, std::function<ClothPoints(std::uint32_t, const ir::Hash&)> points) {
  if (std::ranges::any_of(cloth.pins, [](const ClothPin& p) { return p.stiff >= 0; }) || std::ranges::any_of(cloth.bodies, [](const ClothBody& b) { return b.stiff >= 0; }))
    throw std::runtime_error("a cloth by itself names a stiff body, and there are none in its run");
  return cloth_beside(std::move(cloth), std::move(given), std::move(points));
}
std::unique_ptr<Plan> cloth_beside(Cloth cloth, std::function<ClothGiven(std::uint32_t)> given, std::function<ClothPoints(std::uint32_t, const ir::Hash&)> points) {
  return std::make_unique<ClothPlan>(std::move(cloth), std::move(given), std::move(points));
}
std::unique_ptr<ClothPartner> cloth_partner(const Plan& plan, gpu::Device& d, std::function<void()> grow) { return dynamic_cast<const ClothPlan&>(plan).partner(d, std::move(grow)); }
double cloth_straight(const Plan& plan) { return dynamic_cast<const ClothPlan&>(plan).straight(); }
double cloth_small_step(const Plan& plan) { return dynamic_cast<const ClothPlan&>(plan).longest(); }
std::vector<std::array<ClothPoints, 2>> cloth_bends(const Plan& plan, std::uint32_t n) { return dynamic_cast<const ClothPlan&>(plan).bends(n); }

}  // namespace palladion::sim
