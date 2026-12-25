#include "palladion/eval/names.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <thread>

#include "palladion/eval/scene.h"
#include "palladion/names/plan.h"
#include "palladion/names/solids.h"
#include "scene_impl.h"
#include "shown.h"

namespace palladion::eval {
namespace {

namespace S = schema;
using names::Area;
using names::Sight;
using names::Vec2;
using names::Vec3;
using P = S::PropertyId;

constexpr std::uint32_t kNode = 0xFFFFFFFFu;  // package.fbs: none
constexpr double kGetsBy = .4;       // a place is seen while more of its light than this gets by what stands before it
constexpr double kNearIt = .02;      // of the thing's size: what of the thing is met so near a place is the skin the place is on
constexpr double kOnIt = .001;       // of its size, and what of another thing touches it there
constexpr double kInSpace = .004;    // of the way to a point that is no thing's: what it lies on, if it lies on something
constexpr double kBridge = 1;        // seconds in which no name shows that don't part a shot in two
constexpr std::size_t kPoints = 1600;  // strewn over the thing that names keep clear of
constexpr std::size_t kTried = 80;     // points of a part, of which its leader ends on one
constexpr double kAbout = .6;          // about each of them: of how far what is seen of the part reaches from its middle
constexpr std::size_t kLooks = 24;     // instants at which they are looked at
constexpr double kOtherPoint = .8;     // seconds that a point has to be seen longer than another to be changed for
constexpr double kJump = .6, kJumpOver = 5;  // a cut: units that places go in a frame, and how much more than in those about it
constexpr std::size_t kWide = 96, kTall = 54;  // cells of the frame in which it is told what the thing covers

std::string at_names(std::uint32_t n) { return "Composition.names[" + std::to_string(n) + "]"; }

Vec3 through(const Mat4& m, const Vec3& p) {
  Vec3 out;
  for (std::size_t k = 0; k < 3; ++k) out[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
  return out;
}
double span_of(const Vec3& a, const Vec3& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

/// A surface as rays meet it.
struct Hiding {
  std::uint32_t node = 0;
  std::shared_ptr<const names::Solid> still;  // null for one whose points change
};

names::Solid of_mesh(const S::MeshData& mesh) {
  std::vector<float> at;
  std::vector<std::uint32_t> triangles;
  if (const auto* p = mesh.positions()) at.assign(p->begin(), p->end());
  if (const auto* i = mesh.indices(); i && i->size()) triangles.assign(i->begin(), i->end());
  else
    for (std::uint32_t k = 0; k < at.size() / 3; ++k) triangles.push_back(k);
  return names::Solid(at, triangles);
}

/// A formula's surface, over at most kGrid by kGrid of its samples.
names::Solid of_formula(const NodePrep& p, std::int64_t time, std::span<const double> reads) {
  constexpr std::uint32_t kGrid = 49;
  const KernelInfo& k = p.kernel;
  const std::uint32_t nu = std::clamp(k.u_samples, 2u, kGrid), nv = std::clamp(k.v_samples, 2u, kGrid);
  std::vector<float> at;
  std::vector<std::uint32_t> triangles;
  for (std::uint32_t y = 0; y < nv; ++y)
    for (std::uint32_t x = 0; x < nu; ++x) {
      const double uv[2] = {k.domain[0] + (k.domain[1] - k.domain[0]) * x / (nu - 1),
                            k.domain[2] + (k.domain[3] - k.domain[2]) * y / (nv - 1)};
      double q[3];
      p.surface->evaluate(Point{FrameGrid::seconds(time), uv, reads}, std::span<double>(q, 3));
      for (const double c : q) at.push_back(float(c));
      if (const std::uint32_t i = y * nu + x; x && y)
        for (const std::uint32_t t : {i - nu - 1, i - nu, i, i - nu - 1, i, i - 1}) triangles.push_back(t);
    }
  return names::Solid(at, triangles);
}

/// A camera at an instant.
struct Eye {
  Vec3 at{};
  Mat4 view{};
  double lens = 0;  // the frame's units for one across, one ahead; of an orthographic one, for one across
  bool flat = false;
  /// x and y in the frame, and how far ahead.
  std::array<double, 3> sees(const Vec3& p) const {
    const Vec3 q = through(view, p);
    const double k = flat ? lens : lens / std::max(-q[2], 1e-9);
    return {q[0] * k, q[1] * k, -q[2]};
  }
  /// Where the ray to `p` starts.
  Vec3 from(const Vec3& p) const {
    if (!flat) return at;
    const double ahead = -through(view, p)[2];
    return {p[0] + view[2] * ahead, p[1] + view[6] * ahead, p[2] + view[10] * ahead};
  }
};

struct PlaceAsk {
  const S::NamePlace* said = nullptr;
  std::vector<std::uint32_t> own;   // surfaces, by their index in Bake::hiding_
  std::vector<char> is_own;         // of all of those
  double size = 0;                  // of its node with what is below it, in the world at the shot's middle
  std::vector<std::pair<std::uint32_t, Vec3>> points;  // to choose from: whose space, and where
  bool middle = false;              // the first of them is the middle of the thing, which is seen where its surface before it is
  std::vector<std::size_t> chosen;  // of each instant of the shot: one of them
};

/// The names of one entry while they are needed without a pause.
struct Shoot {
  std::uint32_t names = 0;
  std::int64_t first = 0, last = 0;  // frames
  std::vector<std::vector<PlaceAsk>> places;  // of each name
  std::vector<std::pair<std::uint32_t, Vec3>> strewn;  // over `around`
  double spacing = 0;                         // between those, in the world
  std::vector<std::pair<std::int64_t, std::int64_t>> needed;  // of each name, frames; empty: never
  names::Shot shot;
  names::Planned planned;
};

class NamesBake {
 public:
  NamesBake(const SceneEvaluator& evaluator, unsigned threads, ir::Diagnostics& d)
      : evaluator_(evaluator), e_(impl_of(evaluator)), comp_(*e_.pkg->composition()), d_(d),
        threads_(std::max(1u, threads ? threads : std::thread::hardware_concurrency())),
        frames_(std::max<std::int64_t>(evaluator.duration(), 1)), rate_(1 / FrameGrid::seconds(e_.grid.frame_start(1))) {}

  std::optional<std::vector<Bake>> run() {
    if (!follow_nothing()) return std::nullopt;
    gather();
    for (std::uint32_t n = 0; n < comp_.names()->size(); ++n) shots_of(n);
    for (Shoot& s : shoots_) prepare(s);
    for (Shoot& s : shoots_) choose(s);
    look();
    // A later entry keeps clear of the earlier ones that show while it does.
    for (std::size_t i = 0; i < shoots_.size(); ++i) place(i);
    return written();
  }

 private:
  const S::Names& entry(const Shoot& s) const { return *comp_.names()->Get(s.names); }

  /// Whether the eye and every place are known without what is written here.
  bool follow_nothing() const {
    std::vector<std::uint32_t> from, placed;
    if (e_.camera >= 0) from.push_back(std::uint32_t(e_.camera));
    for (const S::Names* g : *comp_.names())
      for (const S::Name* n : *g->names())
        for (const S::NamePlace* p : *n->places()) {
          if (p->node() != kNode) placed.push_back(p->node());
          for (const std::uint32_t x : {p->at(), p->there()})
            if (x != kNode) from.push_back(x);
        }
    return e_.missing_bakes(from, d_, false, placed);
  }

  template <class F>
  void each(std::size_t count, F&& f) const {
    const std::size_t workers = std::min<std::size_t>(threads_, count);
    if (workers < 2) {
      for (std::size_t i = 0; i < count; ++i) f(i);
      return;
    }
    std::atomic<std::size_t> next{0};
    std::vector<std::jthread> pool;
    for (std::size_t w = 0; w < workers; ++w)
      pool.emplace_back([&] {
        for (std::size_t i; (i = next.fetch_add(1)) < count;) f(i);
      });
  }

  void gather() {
    std::map<const S::MeshData*, std::shared_ptr<const names::Solid>> made;
    for (std::uint32_t i = 0; i < e_.nodes.size(); ++i) {
      const NodePrep& p = e_.nodes[i];
      if (p.kind != S::NodeKind::Surface || p.copied >= 0) continue;
      Hiding h{i, nullptr};
      if (p.mesh) made.try_emplace(p.mesh);
      hiding_.push_back(std::move(h));
    }
    std::vector<std::pair<const S::MeshData* const, std::shared_ptr<const names::Solid>>*> meshes;
    for (auto& m : made) meshes.push_back(&m);
    each(meshes.size(), [&](std::size_t i) { meshes[i]->second = std::make_shared<names::Solid>(of_mesh(*meshes[i]->first)); });
    const EvaluatedScene start = evaluator_.evaluate(e_.grid.frame_start(0));
    each(hiding_.size(), [&](std::size_t i) {
      const NodePrep& p = e_.nodes[hiding_[i].node];
      if (p.mesh) hiding_[i].still = made.at(p.mesh);
      else if (p.surface && !p.surface_varies) hiding_[i].still = std::make_shared<names::Solid>(of_formula(p, start.time, start.reads));
    });
  }

  /// The surfaces at or below a node.
  std::vector<std::uint32_t> below(std::uint32_t node) const {
    std::vector<std::uint32_t> out;
    for (std::uint32_t k = 0; k < hiding_.size(); ++k)
      for (std::int32_t i = std::int32_t(hiding_[k].node); i >= 0; i = e_.nodes[std::size_t(i)].parent)
        if (std::uint32_t(i) == node) {
          out.push_back(k);
          break;
        }
    return out;
  }

  static bool shows(const EvaluatedNode& n) { return n.visible && n.opacity > 0; }

  /// When each name of entry `n` is needed, and so its shots: names whose times touch belong to one.
  void shots_of(std::uint32_t n) {
    const S::Names& g = *comp_.names()->Get(n);
    std::vector<Frames> of(g.names()->size());
    each(of.size(), [&](std::size_t k) { of[k] = stretches(e_, e_.grid, std::int32_t(g.names()->Get(std::uint32_t(k))->words()), frames_); });
    std::map<std::int64_t, std::vector<std::pair<std::size_t, std::size_t>>> probes;
    for (std::size_t k = 0; k < of.size(); ++k) {
      for (std::size_t s = 0; s < of[k].size(); ++s) probes[of[k][s].first + (of[k][s].second - of[k][s].first) / 2].push_back({k, s});
    }
    std::vector<Frames> shown(of.size());
    for (const auto& [frame, asks] : probes) {
      const EvaluatedScene scene = evaluator_.evaluate(e_.grid.frame_start(frame));
      for (const auto& [k, s] : asks)
        if (shows(scene.nodes[g.names()->Get(std::uint32_t(k))->words()])) shown[k].push_back(of[k][s]);
    }
    Frames all;
    for (Frames& f : shown) {
      std::sort(f.begin(), f.end());
      all.insert(all.end(), f.begin(), f.end());
    }
    std::sort(all.begin(), all.end());
    const std::int64_t bridge = std::int64_t(std::lround(kBridge * rate_));
    for (const auto& [a, b] : all)
      if (!shoots_.empty() && shoots_.back().names == n && a <= shoots_.back().last + bridge) shoots_.back().last = std::max(shoots_.back().last, b);
      else shoots_.emplace_back(), shoots_.back().names = n, shoots_.back().first = a, shoots_.back().last = b;
    for (Shoot& s : shoots_) {
      if (s.names != n) continue;
      for (const Frames& f : shown) {
        std::pair<std::int64_t, std::int64_t> need{0, 0};
        for (const auto& [a, b] : f)
          if (a < s.last && b > s.first) need = {need.second > need.first ? need.first : a, b};
        s.needed.push_back(need);
      }
      // Room is kept for a name as long as any that shows together with it does.
      const auto own = s.needed;
      for (std::size_t i = 0; i < own.size(); ++i)
        for (const auto& [a, b] : own)
          if (own[i].first < own[i].second && a < own[i].second && own[i].first < b)
            s.needed[i] = {std::min(s.needed[i].first, a), std::max(s.needed[i].second, b)};
    }
  }

  Eye eye(const EvaluatedScene& scene) const {
    Eye out;
    if (e_.camera < 0) return out;
    const EvaluatedNode& c = scene.nodes[std::size_t(e_.camera)];
    out.view = inverse(c.world);
    out.at = {c.world[12], c.world[13], c.world[14]};
    out.flat = e_.nodes[std::size_t(e_.camera)].projection == S::Projection::Orthographic;
    out.lens = out.flat ? e_.frame_size[1] / c[P::OrthoHeight][0] : e_.frame_size[1] / 2 / std::tan(c[P::VerticalFov][0] / 2);
    return out;
  }

  /// The solid of a surface at an instant, made anew for one whose points change.
  std::shared_ptr<const names::Solid> solid(std::uint32_t k, const EvaluatedScene& scene) const {
    if (hiding_[k].still) return hiding_[k].still;
    const NodePrep& p = e_.nodes[hiding_[k].node];
    return p.surface ? std::make_shared<names::Solid>(of_formula(p, scene.time, scene.reads)) : std::make_shared<names::Solid>();
  }

  void prepare(Shoot& s) {
    const S::Names& g = entry(s);
    const EvaluatedScene scene = evaluator_.evaluate(e_.grid.frame_start((s.first + s.last) / 2));
    const auto box_of = [&](const std::vector<std::uint32_t>& surfaces) {
      Vec3 low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
      for (const std::uint32_t k : surfaces) {
        const auto body = solid(k, scene);
        for (int c = 0; c < 8 && !body->empty(); ++c) {
          const Vec3 q = through(scene.nodes[hiding_[k].node].world, {(c & 1 ? body->low() : body->high())[0], (c & 2 ? body->low() : body->high())[1],
                                                                     (c & 4 ? body->low() : body->high())[2]});
          for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], q[a]), high[a] = std::max(high[a], q[a]);
        }
      }
      return std::pair{low, high};
    };
    const auto size_of_all = [&](const std::vector<std::uint32_t>& surfaces) {
      const auto [low, high] = box_of(surfaces);
      return high[0] >= low[0] ? span_of(low, high) : 0;
    };
    const auto middle_of = [&](const std::vector<std::uint32_t>& surfaces) {
      const auto [low, high] = box_of(surfaces);
      return Vec3{(low[0] + high[0]) / 2, (low[1] + high[1]) / 2, (low[2] + high[2]) / 2};
    };
    /// Points over surfaces, each by its share of the whole area, and how far one is from the next.
    const auto strew = [&](const std::vector<std::uint32_t>& surfaces, std::size_t count, bool ends, double& spacing) {
      std::vector<std::pair<std::uint32_t, Vec3>> out;
      std::vector<double> areas;
      double total = 0;
      for (const std::uint32_t k : surfaces) {
        const Mat4& m = scene.nodes[hiding_[k].node].world;
        const double grown = std::cbrt(std::fabs(m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5])));
        total += areas.emplace_back(solid(k, scene)->area() * grown * grown);
      }
      for (std::size_t i = 0; i < surfaces.size(); ++i) {
        const auto body = solid(surfaces[i], scene);
        const std::size_t n = total > 0 ? std::size_t(std::ceil(double(count) * areas[i] / total)) : 0;
        for (const Vec3& p : body->strewn(n)) out.push_back({hiding_[surfaces[i]].node, p});
        if (ends)
          for (const Vec3& p : body->farthest()) out.push_back({hiding_[surfaces[i]].node, p});
      }
      spacing = std::sqrt(total / double(std::max<std::size_t>(count, 1)));
      return out;
    };

    for (const S::Name* n : *g.names()) {
      s.places.emplace_back();
      for (const S::NamePlace* p : *n->places()) {
        PlaceAsk ask;
        ask.said = p;
        ask.is_own.assign(hiding_.size(), 0);
        if (p->node() != kNode) {
          ask.own = below(p->node());
          for (const std::uint32_t k : ask.own) ask.is_own[k] = 1;
          ask.size = size_of_all(ask.own);
          double unused;
          if (p->point()) ask.points = {{p->node(), {p->point()->x(), p->point()->y(), p->point()->z()}}};
          else {
            ask.points = strew(ask.own, kTried, false, unused);
            if (const Mat4 inside = inverse(scene.nodes[p->node()].world); !ask.points.empty() && std::isfinite(inside[0] + inside[5] + inside[10] + inside[15])) {
              ask.points.insert(ask.points.begin(), {p->node(), through(inside, middle_of(ask.own))});
              ask.middle = true;
            }
          }
          if (ask.points.empty()) ask.points = {{p->node(), {0, 0, 0}}};
        }
        s.places.back().push_back(std::move(ask));
      }
    }
    std::vector<std::uint32_t> around;
    for (std::uint32_t k = 0; g.around() && k < g.around()->size(); ++k)
      for (const std::uint32_t x : below(g.around()->Get(k)))
        if (std::ranges::find(around, x) == around.end()) around.push_back(x);
    s.strewn = strew(around, kPoints, true, s.spacing);

    names::Shot& shot = s.shot;
    shot.rate = rate_, shot.instants = std::size_t(s.last - s.first);
    shot.stand = names::Stand(g.stand()), shot.keeps_hidden = g.keeps_hidden();
    const auto& a = *g.area();
    shot.area = {a[0], a[1], a[2], a[3]};
    shot.gap = g.gap(), shot.buff = g.buff(), shot.fade = g.fade();
    for (std::uint32_t k = 0; k < g.names()->size(); ++k) {
      names::Word w;
      const SceneEvaluator::Impl::ReadEntry whole{.node = g.names()->Get(k)->words(), .channel = S::ReadChannel::PointsBox};
      EvaluatedScene then = scene;
      const std::array<double, 6> box = e_.read_box(whole, StepScene(then), {});
      w.width = std::max(0., box[3] - box[0]), w.height = std::max(0., box[4] - box[1]);
      for (const PlaceAsk& p : s.places[k]) {
        w.places.emplace_back();
        w.places.back().at.resize(shot.instants), w.places.back().sight.resize(shot.instants, Sight::Out);
        if (p.said->there() != kNode && shot.stand == names::Stand::On) w.places.back().room.resize(shot.instants);
      }
      shot.words.push_back(std::move(w));
    }
  }

  /// What one instant's rays are asked against: the surfaces that show, those that hide most first.
  struct Barrier {
    const names::Solid* body;
    std::shared_ptr<const names::Solid> held;
    Mat4 inside;
    double lets_by;
    std::uint32_t surface;
  };
  std::vector<Barrier> barriers(const EvaluatedScene& scene) const {
    std::vector<Barrier> out;
    for (std::uint32_t k = 0; k < hiding_.size(); ++k) {
      const EvaluatedNode& n = scene.nodes[hiding_[k].node];
      if (!shows(n)) continue;
      auto body = solid(k, scene);
      if (body->empty()) continue;
      const Mat4 inside = inverse(n.world);
      if (!std::isfinite(inside[0] + inside[5] + inside[10] + inside[12] + inside[13] + inside[14])) continue;
      const names::Solid* at = body.get();
      out.push_back({at, std::move(body), inside, 1 - std::clamp(n.opacity, 0., 1.), k});
    }
    std::stable_sort(out.begin(), out.end(), [](const Barrier& a, const Barrier& b) { return a.lets_by < b.lets_by; });
    return out;
  }
  /// Whether the point `k` of a place, now at `to`, is seen from `from`.
  static bool open(const std::vector<Barrier>& barriers, const Vec3& from, const Vec3& to, const PlaceAsk& p, std::size_t k) {
    const double far = span_of(from, to);
    const auto on_the_way = [&](double share) {
      return Vec3{from[0] + share * (to[0] - from[0]), from[1] + share * (to[1] - from[1]), from[2] + share * (to[2] - from[2])};
    };
    const auto before = [&](double by) { return on_the_way(far > 0 ? std::max(0., 1 - std::max(by, 1e-4 * far) / far) : 0); };
    double by = 1;
    if (p.middle && k == 0) {
      // Where the way to the middle, and on, meets the thing: nothing stands before that. Of a thing that is seen through,
      // nothing in it either, for the leader would end on that.
      const Vec3 beyond = on_the_way(1 + p.size / std::max(far, 1e-9));
      double front = 1, lets_by = 1;
      for (const Barrier& b : barriers)
        if (p.is_own[b.surface])
          if (const double at = b.body->first(through(b.inside, from), through(b.inside, beyond)); at < front) front = at, lets_by = b.lets_by;
      if (front >= 1) return false;
      const double until = lets_by > kGetsBy ? 1 : front - kOnIt * p.size / std::max(far + p.size, 1e-9);
      const Vec3 end{from[0] + until * (beyond[0] - from[0]), from[1] + until * (beyond[1] - from[1]), from[2] + until * (beyond[2] - from[2])};
      for (const Barrier& b : barriers)
        if (!p.is_own[b.surface] && b.lets_by < 1 && b.body->meets(through(b.inside, from), through(b.inside, end)) && (by *= b.lets_by) <= kGetsBy) return false;
      return true;
    }
    const Vec3 own = before(kNearIt * p.size), other = before(p.own.empty() ? kInSpace * far : kOnIt * p.size);
    for (const Barrier& b : barriers)
      if (b.lets_by < 1 && b.body->meets(through(b.inside, from), through(b.inside, p.is_own[b.surface] ? own : other)) && (by *= b.lets_by) <= kGetsBy) return false;
    return true;
  }

  /// Which point of a part its leader ends on: of those strewn over it the one that is seen longest and lies near the middle
  /// of what is seen of it. Another later on where that is worth a change.
  void choose(Shoot& s) const {
    const std::size_t instants = s.shot.instants;
    bool any = false;
    for (auto& word : s.places)
      for (PlaceAsk& p : word) p.chosen.assign(instants, 0), any = any || p.points.size() > 1;
    if (!any) return;
    const std::size_t looks = std::clamp<std::size_t>(std::size_t(std::ceil(double(instants) / rate_ * 3)), 2, kLooks);
    std::vector<std::vector<std::vector<double>>> costs(s.places.size());  // of each name and place, look by look
    for (std::size_t w = 0; w < s.places.size(); ++w)
      for (const PlaceAsk& p : s.places[w]) costs[w].emplace_back(p.points.size() < 2 ? 0 : looks * p.points.size());
    each(looks, [&](std::size_t l) {
      const std::int64_t f = s.first + std::int64_t(l * (instants - 1) / (looks - 1));
      const EvaluatedScene scene = evaluator_.evaluate(e_.grid.frame_start(f));
      const Eye from = eye(scene);
      const std::vector<Barrier> walls = barriers(scene);
      for (std::size_t w = 0; w < s.places.size(); ++w)
        for (std::size_t q = 0; q < s.places[w].size(); ++q) {
          const PlaceAsk& p = s.places[w][q];
          if (p.points.size() < 2) continue;
          std::vector<std::array<double, 3>> at;
          std::vector<char> seen;
          Vec2 middle{0, 0};
          double count = 0;
          for (const auto& [node, point] : p.points) {
            const Vec3 x = through(scene.nodes[node].world, point);
            at.push_back(from.sees(x));
            const bool in = at.back()[2] > 0 && inside(s.shot.area, at.back(), .2);
            seen.push_back(in && open(walls, from.from(x), x, p, at.size() - 1));
            if (seen.back()) middle[0] += at.back()[0], middle[1] += at.back()[1], ++count;
          }
          double wide = 1e-9;
          for (std::size_t k = 0; k < at.size(); ++k)
            if (seen[k]) wide = std::max(wide, std::hypot(at[k][0] - middle[0] / count, at[k][1] - middle[1] / count));
          for (std::size_t k = 0; k < at.size(); ++k) {
            double cost = !count ? 0 : seen[k] ? 0 : 1;
            if (seen[k]) {
              // Away from the middle of what is seen; and away from its border, where what is seen near a point lies to one side.
              Vec2 aside{0, 0};
              double near = 0;
              for (std::size_t o = 0; o < at.size(); ++o) {
                const double x = (at[o][0] - at[k][0]) / wide, y = (at[o][1] - at[k][1]) / wide, r = x * x + y * y;
                if (!seen[o] || (p.middle && o == 0) || r > kAbout * kAbout) continue;
                aside[0] += x, aside[1] += y, ++near;
              }
              cost = p.middle && k == 0 ? 0 : .1 + .2 * std::hypot(at[k][0] - middle[0] / count, at[k][1] - middle[1] / count) / wide;
              if (near > 0) cost += .8 * std::hypot(aside[0], aside[1]) / (near * kAbout);
            }
            costs[w][q][l * at.size() + k] = cost;
          }
        }
    });
    const double seconds = double(instants) / rate_ / double(looks);
    for (std::size_t w = 0; w < s.places.size(); ++w)
      for (std::size_t q = 0; q < s.places[w].size(); ++q) {
        PlaceAsk& p = s.places[w][q];
        if (p.points.size() < 2) continue;
        const auto way = names::cheapest(costs[w][q], p.points.size(), kOtherPoint / seconds);
        for (std::size_t t = 0; t < instants; ++t) {
          p.chosen[t] = way[instants > 1 ? (t * (looks - 1) + (instants - 1) / 2) / (instants - 1) : 0];
          if (t && p.chosen[t] != p.chosen[t - 1]) s.shot.words[w].breaks.push_back(t);
        }
      }
    for (names::Word& w : s.shot.words) {
      std::sort(w.breaks.begin(), w.breaks.end());
      w.breaks.erase(std::unique(w.breaks.begin(), w.breaks.end()), w.breaks.end());
    }
  }

  static bool inside(const Area& a, const std::array<double, 3>& p, double more) {
    return p[0] > a.left - more && p[0] < a.right + more && p[1] > a.low - more && p[1] < a.high + more;
  }

  /// Every frame that a shot has, once for all of them: where the places are and whether they are seen.
  void look() {
    std::map<std::int64_t, std::vector<std::size_t>> frames;
    for (std::size_t i = 0; i < shoots_.size(); ++i) {
      Shoot& s = shoots_[i];
      s.shot.reach.resize(s.strewn.empty() ? 0 : s.shot.instants), s.shot.cover.resize(s.strewn.empty() ? 0 : s.shot.instants);
      for (std::int64_t f = s.first; f < s.last; ++f) frames[f].push_back(i);
    }
    std::vector<std::pair<std::int64_t, std::vector<std::size_t>>> list(frames.begin(), frames.end());
    each(list.size(), [&](std::size_t n) {
      const EvaluatedScene scene = evaluator_.evaluate(e_.grid.frame_start(list[n].first));
      const Eye from = eye(scene);
      const std::vector<Barrier> walls = barriers(scene);
      for (const std::size_t i : list[n].second) look_at(shoots_[i], std::size_t(list[n].first - shoots_[i].first), scene, from, walls);
    });
    for (Shoot& s : shoots_) {
      // The reach was looked at where places are weighed, at every third or so.
      const std::size_t step = weighed(s);
      for (std::size_t t = 0; t < s.shot.reach.size(); ++t) {
        const std::size_t a = t / step * step, b = std::min(a + step, s.shot.instants - 1) / step * step;
        const double k = b > a ? double(t - a) / double(b - a) : 0;
        const Area p = s.shot.reach[a], q = s.shot.reach[b];
        if (t != a && t != b)
          s.shot.reach[t] = {p.left + k * (q.left - p.left), p.low + k * (q.low - p.low), p.right + k * (q.right - p.right), p.high + k * (q.high - p.high)};
      }
      s.shot.cuts = cuts(s);
    }
  }
  std::size_t weighed(const Shoot&) const { return std::max<std::size_t>(1, std::size_t(std::lround(rate_ / 10))); }

  void look_at(Shoot& s, std::size_t t, const EvaluatedScene& scene, const Eye& from, const std::vector<Barrier>& walls) const {
    names::Shot& shot = s.shot;
    const std::int64_t frame = s.first + std::int64_t(t);
    const Area whole{-e_.frame_size[0] / 2, -e_.frame_size[1] / 2, e_.frame_size[0] / 2, e_.frame_size[1] / 2};
    for (std::size_t w = 0; w < s.places.size(); ++w)
      for (std::size_t q = 0; q < s.places[w].size(); ++q) {
        const PlaceAsk& p = s.places[w][q];
        names::Place& out = shot.words[w].places[q];
        std::array<double, 3> at{};
        bool seen = true;
        Vec3 x{};
        if (p.said->node() != kNode) {
          const auto& [node, point] = p.points[p.chosen[t]];
          x = through(scene.nodes[node].world, point);
          at = from.sees(x);
        } else {
          const auto& v = scene.nodes[p.said->at()][P::Value];
          at = {v[0], v[1], 1};
          if (p.said->there() != kNode) {
            const auto& u = scene.nodes[p.said->there()][P::Value];
            seen = u[0] > 0;
            if (!out.room.empty()) out.room[t] = u[1] > 0 ? u[1] : std::numeric_limits<double>::infinity();
          }
        }
        out.at[t] = {at[0], at[1]};
        const bool needed = frame >= s.needed[w].first && frame < s.needed[w].second;
        if (!needed || !(at[2] > 0) || !inside(whole, at, 0)) continue;
        if (p.said->node() != kNode) seen = shows(scene.nodes[p.said->node()]) && open(walls, from.from(x), x, p, p.chosen[t]);
        out.sight[t] = seen ? Sight::Seen : Sight::Hidden;
      }
    if (s.strewn.empty() || (t % weighed(s) && t + 1 != shot.instants)) return;
    constexpr double kFar = std::numeric_limits<double>::infinity();
    Area reach{kFar, kFar, -kFar, -kFar};
    names::Cover cover{kWide, kTall, std::vector<std::uint8_t>(kWide * kTall)};
    const double cw = (shot.area.right - shot.area.left) / double(kWide), ch = (shot.area.high - shot.area.low) / double(kTall);
    for (const auto& [node, point] : s.strewn) {
      if (!shows(scene.nodes[node])) continue;
      const std::array<double, 3> at = from.sees(through(scene.nodes[node].world, point));
      if (!(at[2] > 0)) {  // it is about the camera
        reach = whole;
        continue;
      }
      reach = {std::min(reach.left, at[0]), std::min(reach.low, at[1]), std::max(reach.right, at[0]), std::max(reach.high, at[1])};
      const double half = .6 * s.spacing * (from.flat ? from.lens : from.lens / at[2]);
      const auto cell = [](double v, std::size_t n) { return std::size_t(std::clamp(v, 0., double(n))); };
      const std::size_t x0 = cell(std::floor((at[0] - half - shot.area.left) / cw), kWide), x1 = cell(std::ceil((at[0] + half - shot.area.left) / cw), kWide);
      const std::size_t y0 = cell(std::floor((at[1] - half - shot.area.low) / ch), kTall), y1 = cell(std::ceil((at[1] + half - shot.area.low) / ch), kTall);
      for (std::size_t y = y0; y < y1; ++y) std::fill_n(cover.cells.begin() + std::ptrdiff_t(y * kWide + x0), x1 > x0 ? x1 - x0 : 0, 1);
    }
    if (!(reach.left <= reach.right)) reach = {0, 0, 0, 0};  // nothing of it shows
    shot.reach[t] = {std::max(reach.left, -1e3), std::max(reach.low, -1e3), std::min(reach.right, 1e3), std::min(reach.high, 1e3)};
    shot.cover[t] = std::move(cover);
  }

  /// The instants at which the picture jumps: most places go far in one frame, and hardly in the ones about it.
  static std::vector<std::size_t> cuts(const Shoot& s) {
    std::vector<double> went(s.shot.instants), one;
    for (std::size_t t = 1; t < s.shot.instants; ++t) {
      one.clear();
      for (const names::Word& w : s.shot.words)
        for (const names::Place& p : w.places) {
          const bool a = p.sight[t - 1] != Sight::Out, b = p.sight[t] != Sight::Out;
          if (a && b) one.push_back(std::hypot(p.at[t][0] - p.at[t - 1][0], p.at[t][1] - p.at[t - 1][1]));
        }
      if (one.empty()) continue;
      std::nth_element(one.begin(), one.begin() + std::ptrdiff_t(one.size() / 2), one.end());
      went[t] = one[one.size() / 2];
    }
    std::vector<std::size_t> out;
    for (std::size_t t = 1; t < went.size(); ++t)
      if (went[t] > kJump && went[t] > kJumpOver * std::max(went[t - 1], t + 1 < went.size() ? went[t + 1] : 0)) out.push_back(t);
    return out;
  }

  void place(std::size_t i) {
    Shoot& s = shoots_[i];
    // The earlier entries' names, in this one's instants.
    std::vector<names::Named> others;
    std::vector<const names::Word*> words;
    for (std::size_t j = 0; j < i; ++j) {
      const Shoot& o = shoots_[j];
      if (o.names == s.names || o.first >= s.last || o.last <= s.first) continue;
      for (std::size_t w = 0; w < o.planned.words.size(); ++w) {
        names::Named moved;
        for (names::Piece p : o.planned.words[w].pieces) {
          const std::int64_t a = o.first + std::int64_t(p.shown.first) - s.first, b = o.first + std::int64_t(p.shown.last) - s.first;
          if (b <= 0 || a >= std::int64_t(s.shot.instants)) continue;
          if (a < 0) p.at.erase(p.at.begin(), p.at.begin() - std::ptrdiff_t(a));
          p.shown.first = std::size_t(std::max<std::int64_t>(a, 0)), p.shown.last = std::size_t(b);
          moved.pieces.push_back(std::move(p));
        }
        if (moved.pieces.empty()) continue;
        others.push_back(std::move(moved)), words.push_back(&o.shot.words[w]);
      }
    }
    for (const names::Named& n : others) s.shot.others.push_back(&n);
    s.shot.other_words = std::move(words);
    s.planned = names::plan(s.shot);
    s.shot.others.clear(), s.shot.other_words.clear();
  }

  /// Samples of one Tracker over all shots of its entry.
  struct Samples {
    std::int64_t first = 0;
    std::vector<double> values;
    std::vector<std::uint32_t> jumps;
  };

  std::vector<Bake> written() const {
    std::map<std::uint32_t, std::uint32_t> track_of;  // of a Tracker
    for (std::uint32_t t = 0; comp_.tracks() && t < comp_.tracks()->size(); ++t)
      if (const S::Track* tr = comp_.tracks()->Get(t); tr->clips() && tr->clips()->size())
        if (const S::StepClip* c = tr->clips()->Get(0)->content_as_StepClip(); c && c->source() == S::StepSource::Planned) track_of[tr->node()] = t;
    std::map<std::uint32_t, Samples> of;
    for (const auto& [node, track] : track_of) of[node];
    for (const Shoot& s : shoots_) {
      const S::Names& g = entry(s);
      for (std::uint32_t w = 0; w < g.names()->size(); ++w) {
        const S::Name& n = *g.names()->Get(w);
        const names::Named& planned = s.planned.words[w];
        const names::Word& word = s.shot.words[w];
        std::vector<std::size_t> jumps = s.shot.cuts;
        for (const names::Piece& p : planned.pieces) jumps.push_back(p.shown.first), jumps.push_back(p.shown.last);
        // The words' place and side stay as they are after a piece, and before the first are the first's.
        std::size_t k = 0;
        const auto at = [&](std::size_t t) -> const names::Piece* {
          while (k + 1 < planned.pieces.size() && planned.pieces[k + 1].shown.first <= t) ++k;
          return planned.pieces.empty() ? nullptr : &planned.pieces[k];
        };
        add(of, n.at(), s, jumps, [&](std::size_t t) -> Vec2 {
          const names::Piece* p = at(t);
          if (!p) return {0, 0};
          const Vec2 q = p->at[std::clamp<std::size_t>(t, p->shown.first, p->shown.last - 1) - p->shown.first];
          return {q[0] + p->side * word.width / 2, q[1]};
        });
        k = 0;
        add(of, n.show(), s, jumps, [&](std::size_t t) -> Vec2 {
          const names::Piece* p = at(t);
          return p ? Vec2{double(p->side), p->shown.at(double(t), rate_)} : Vec2{0, 0};
        });
        for (std::uint32_t q = 0; q < n.places()->size(); ++q) {
          const names::Place& place = word.places[q];
          Vec2 last{0, 0};
          add(of, n.places()->Get(q)->end(), s, jumps, [&](std::size_t t) -> Vec2 {
            if (place.sight[t] != Sight::Out) last = place.at[t];
            return last;
          });
          add(of, n.places()->Get(q)->seen(), s, s.shot.cuts, [&](std::size_t t) -> Vec2 {
            double most = 0;
            for (const names::Stretch& x : planned.places[q]) most = std::max(most, x.at(double(t), rate_));
            return {most, 0};
          });
        }
      }
    }
    const std::int64_t step = e_.grid.frame_start(1);
    std::vector<Bake> out;
    for (auto& [node, x] : of) {
      const auto track = track_of.find(node);
      if (track == track_of.end()) continue;  // check_names has named it
      if (x.values.empty()) x.values = {0, 0};
      flatbuffers::FlatBufferBuilder fbb;
      fbb.ForceDefaults(true);
      const std::vector<double> none;
      fbb.Finish(S::CreateBakedTrackDataDirect(fbb, step, 2, &x.values, &none, x.first, &x.jumps));
      out.push_back({track->second, 0, {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}});
    }
    std::sort(out.begin(), out.end(), [](const Bake& a, const Bake& b) { return a.track < b.track; });
    return out;
  }

  /// The shot's samples of one Tracker, after those of the shots before it, whose last one holds until its first.
  template <class F>
  void add(std::map<std::uint32_t, Samples>& of, std::uint32_t node, const Shoot& s, const std::vector<std::size_t>& jumps, F&& value) const {
    const auto it = of.find(node);
    if (it == of.end()) return;
    Samples& x = it->second;
    if (x.values.empty()) x.first = s.first;
    else {
      const std::array<double, 2> held{x.values[x.values.size() - 2], x.values.back()};
      while (x.first + std::int64_t(x.values.size() / 2) < s.first) x.values.insert(x.values.end(), held.begin(), held.end());
    }
    const std::size_t base = x.values.size() / 2;
    std::vector<std::uint32_t> marks;
    if (base) marks.push_back(std::uint32_t(base - 1));
    for (const std::size_t j : jumps)
      if (base + j > 0 && j <= s.shot.instants) marks.push_back(std::uint32_t(base + j - 1));
    for (std::size_t t = 0; t < s.shot.instants; ++t) {
      const Vec2 v = value(t);
      x.values.insert(x.values.end(), v.begin(), v.end());
    }
    std::sort(marks.begin(), marks.end());
    marks.erase(std::unique(marks.begin(), marks.end()), marks.end());
    x.jumps.insert(x.jumps.end(), marks.begin(), marks.end());
    x.jumps.erase(std::unique(x.jumps.begin(), x.jumps.end()), x.jumps.end());
  }

  const SceneEvaluator& evaluator_;
  const SceneEvaluator::Impl& e_;
  const S::Composition& comp_;
  ir::Diagnostics& d_;
  std::size_t threads_;
  std::int64_t frames_;
  double rate_;
  std::vector<Hiding> hiding_;
  std::vector<Shoot> shoots_;
};

}  // namespace

bool check_names(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (!nodes) return true;
  const std::uint32_t count = nodes->size();
  bool ok = true;
  const auto refuse = [&](std::uint32_t node, const std::string& what) {
    ir::Diagnostic& x = d.add(ir::code("NAMES_INVALID"), what);
    if (node < count) {
      x.node_id = nodes->Get(node)->id();
      if (const auto* p = nodes->Get(node)->provenance()) {
        if (p->file()) x.file = p->file()->str();
        x.line = p->line();
      }
    }
    ok = false;
  };
  // The Trackers whose Value a Planned clip gives, and who asks for each.
  std::vector<char> planned(count, 0);
  for (std::uint32_t t = 0; comp->tracks() && t < comp->tracks()->size(); ++t) {
    const S::Track& tr = *comp->tracks()->Get(t);
    for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c) {
      const S::StepClip* st = tr.clips()->Get(c)->content_as_StepClip();
      if (!st || st->source() != S::StepSource::Planned || tr.node() >= count) continue;
      if (tr.property() != P::Value || !nodes->Get(tr.node())->kind_as_Tracker())
        refuse(tr.node(), "Composition.tracks[" + std::to_string(t) + "] has a planned StepClip and is not of a Tracker's Value");
      planned[tr.node()] = 1;
    }
  }
  const auto written = [&](std::uint32_t node, const std::string& what) {
    if (node >= count || planned[node] != 1)
      refuse(node, what + " names node " + std::to_string(node) + ", which is no Tracker with a planned Value, or serves another name too");
    else planned[node] = 2;
  };
  const auto tracker = [&](std::uint32_t node, const std::string& what) {
    if (node >= count || !nodes->Get(node)->kind_as_Tracker()) refuse(node, what + " names node " + std::to_string(node) + ", which is no Tracker");
  };
  for (std::uint32_t g = 0; comp->names() && g < comp->names()->size(); ++g) {
    const S::Names& names = *comp->names()->Get(g);
    const std::string what = at_names(g);
    const auto* area = names.area();
    bool good = area && area->size() == 4;
    for (std::uint32_t k = 0; good && k < 4; ++k) good = std::isfinite(area->Get(k));
    if (!good || !(area->Get(0) < area->Get(2)) || !(area->Get(1) < area->Get(3))) refuse(kNode, what + "'s area is not the corners of one");
    for (const double v : {names.gap(), names.buff(), names.fade()})
      if (!(v >= 0) || !std::isfinite(v)) refuse(kNode, what + "'s gap, buff or fade is below 0 or no number");
    for (std::uint32_t k = 0; names.around() && k < names.around()->size(); ++k)
      if (names.around()->Get(k) >= count) refuse(kNode, what + " keeps clear of node " + std::to_string(names.around()->Get(k)) + ", which does not exist");
    if (!names.names() || !names.names()->size()) refuse(kNode, what + " has no names");
    for (std::uint32_t n = 0; names.names() && n < names.names()->size(); ++n) {
      const S::Name& name = *names.names()->Get(n);
      const std::string one = what + ".names[" + std::to_string(n) + "]";
      if (name.words() >= count) refuse(kNode, one + " has no words");
      written(name.at(), one + ".at"), written(name.show(), one + ".show");
      if (!name.places() || !name.places()->size()) refuse(name.words(), one + " leads to no place");
      for (std::uint32_t q = 0; name.places() && q < name.places()->size(); ++q) {
        const S::NamePlace& p = *name.places()->Get(q);
        const std::string place = one + ".places[" + std::to_string(q) + "]";
        if ((p.node() != kNode) == (p.at() != kNode)) refuse(name.words(), place + " is given by a node or by a Tracker, one of the two");
        if (p.node() != kNode && p.node() >= count) refuse(name.words(), place + " names node " + std::to_string(p.node()) + ", which does not exist");
        if (p.point() && !(std::isfinite(p.point()->x()) && std::isfinite(p.point()->y()) && std::isfinite(p.point()->z())))
          refuse(name.words(), place + "'s point is not finite");
        if (p.at() != kNode) tracker(p.at(), place + ".at");
        if (p.there() != kNode) tracker(p.there(), place + ".there");
        written(p.end(), place + ".end"), written(p.seen(), place + ".seen");
      }
    }
  }
  for (std::uint32_t i = 0; i < count; ++i)
    if (planned[i] == 1) refuse(i, "node " + std::to_string(i) + "'s Value is planned, and no entry of Composition.names asks for it");
  return ok;
}

std::optional<std::vector<Bake>> bake_names(const ir::Container& package, unsigned threads, ir::Diagnostics& d) {
  const S::Composition* comp = package.package()->composition();
  if (!comp->names() || !comp->names()->size()) return std::vector<Bake>{};
  EvaluatorOptions options;
  options.defer_missing_bakes = true;
  const auto evaluator = SceneEvaluator::create(package, d, options);
  if (!evaluator) return std::nullopt;
  return NamesBake(*evaluator, threads, d).run();
}

}  // namespace palladion::eval
