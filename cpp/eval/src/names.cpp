#include "palladion/eval/names.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <thread>

#include "palladion/eval/scene.h"
#include "palladion/names/plan.h"
#include "palladion/names/solids.h"
#include "palladion/ir/self_check.h"
#include "scene_impl.h"
#include "shown.h"
#include "sight.h"

namespace palladion::eval {
namespace {

namespace S = schema;
using names::Area;
using names::Sight;
using P = S::PropertyId;

constexpr std::uint32_t kNode = 0xFFFFFFFFu;  // package.fbs: none
constexpr double kBridge = 1;        // seconds in which no name shows that don't part a shot in two
constexpr std::size_t kPoints = 1600;  // strewn over the thing that names keep clear of
constexpr std::size_t kTried = 140;    // points of a part, of which its leader ends on one
constexpr double kAbout = .4;          // about each of them: of how far what is seen of the part reaches from its middle
constexpr std::size_t kLooks = 24;     // instants at which they are looked at
constexpr double kOtherPoint = .8;     // seconds that a point has to be seen longer than another to be changed for
constexpr double kApart = 1.2, kCrowded = .5;  // nearer than this to another leader's end it costs up to so much
constexpr double kJump = .6, kJumpOver = 5;  // a cut: units that places go in a frame, and how much more than in those about it
constexpr std::size_t kWide = 96, kTall = 54;  // cells of the frame in which it is told what the thing covers

std::string at_names(std::uint32_t n) { return "Composition.names[" + std::to_string(n) + "]"; }

struct PlaceAsk {
  const S::NamePlace* said = nullptr;
  Part part;
  std::vector<Spot> points;         // to choose from
  bool middle = false;              // the first of them is the middle of the thing
  std::vector<std::size_t> chosen;  // of each instant of the shot: one of them
};

/// The names of one entry while they are needed without a pause.
struct Shoot {
  std::uint32_t names = 0;
  std::int64_t first = 0, last = 0;  // frames
  std::vector<std::vector<PlaceAsk>> places;  // of each name
  std::vector<Spot> strewn;                   // over `around`
  double spacing = 0;                         // between those, in the world
  std::vector<std::pair<std::int64_t, std::int64_t>> needed;  // of each name, frames; empty: never
  names::Shot shot;
  names::Planned planned;
};

class NamesBake {
 public:
  /// `whole`: as Takes has it.
  NamesBake(const SceneEvaluator& evaluator, unsigned threads, ir::Diagnostics& d, bool whole = false)
      : evaluator_(evaluator), e_(impl_of(evaluator)), comp_(*e_.pkg->composition()), d_(d), whole_(whole),
        threads_(std::max(1u, threads ? threads : std::thread::hardware_concurrency())),
        frames_(std::max<std::int64_t>(evaluator.duration(), 1)), rate_(1 / FrameGrid::seconds(e_.grid.frame_start(1))) {}

  std::optional<std::vector<Bake>> run() {
    if (!follow_nothing()) return std::nullopt;
    Takes takes(e_, whole_);
    for (const S::Names* g : *comp_.names())
      for (const S::Name* n : *g->names())
        for (const S::NamePlace* p : *n->places()) {
          if (p->node() != kNode) takes.place(p->node());
          for (const std::uint32_t x : {p->at(), p->there()})
            if (x != kNode) takes.value(x, P::Value);
        }
    sight_.emplace(evaluator_, std::move(takes), [this](std::size_t count, const std::function<void(std::size_t)>& f) { each(count, f); });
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
    std::vector<std::thread> pool;
    for (std::size_t w = 0; w < workers; ++w)
      pool.emplace_back([&] {
        for (std::size_t i; (i = next.fetch_add(1)) < count;) f(i);
      });
    for (std::thread& t : pool) t.join();
  }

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
    Takes takes(e_, whole_);
    for (const S::Name* name : *g.names()) takes.place(name->words());
    takes.ready();
    for (const auto& [frame, asks] : probes) {
      const auto scene = takes.at(frame);
      for (const auto& [k, s] : asks)
        if (shows(scene->nodes[g.names()->Get(std::uint32_t(k))->words()])) shown[k].push_back(of[k][s]);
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

  void prepare(Shoot& s) {
    const S::Names& g = entry(s);
    const Seeing::Now now = sight_->now((s.first + s.last) / 2), end = sight_->now(s.last - 1);
    const EvaluatedScene& scene = *now.scene;
    for (const S::Name* n : *g.names()) {
      s.places.emplace_back();
      for (const S::NamePlace* p : *n->places()) {
        PlaceAsk ask;
        ask.said = p;
        ask.part.is_own.assign(sight_->count(), 0);
        if (p->node() != kNode) {
          ask.part.own = sight_->below(p->node());
          for (const std::uint32_t k : ask.part.own) ask.part.is_own[k] = 1;
          ask.part.copy = p->copy() == kNode ? -1 : std::int32_t(p->copy());
          const auto [low, high] = sight_->box(now, ask.part.own, ask.part.copy);
          const double size = high[0] >= low[0] ? span_of(low, high) : 0;
          double unused;
          if (p->point()) ask.points = {{p->node(), {p->point()->x(), p->point()->y(), p->point()->z()}}};
          else {
            ask.points = sight_->strewn(now, ask.part.own, kTried, false, unused, ask.part.copy);
            // Of a thing that is cut open, on its faces too: as they are in the middle of the shot, and at its end.
            for (const Seeing::Now* at : {&now, &end})
              for (const Spot& f : sight_->on_faces(*at, ask.part.own, kTried / 2)) ask.points.push_back(f);
            if (ask.part.copy >= 0) {
              // The copy may be one of several things that are copied: of the surface that a point was found on.
              if (!ask.points.empty()) {
                ask.points.insert(ask.points.begin(), sight_->of_copy(now, std::uint32_t(ask.points[0].copied), ask.points[0].row, between(low, high, .5)));
                ask.middle = true;
              }
            } else if (const Mat4 inside = inverse(scene.nodes[p->node()].world); !ask.points.empty() && std::isfinite(inside[0] + inside[5] + inside[10] + inside[15])) {
              ask.points.insert(ask.points.begin(), {p->node(), through(inside, between(low, high, .5)), 0, -1, 0, true});
              ask.middle = true;
            }
          }
          if (ask.points.empty()) ask.points = {{p->node(), {0, 0, 0}}};
          for (Spot& x : ask.points)  // of one of many copies: that one's
            x.size = x.copied < 0 || !now.copies[std::size_t(x.copied)] ? size : 2 * now.copies[std::size_t(x.copied)]->crowd.balls()[x.row].radius * sight_->grown_by(now, x);
        }
        s.places.back().push_back(std::move(ask));
      }
    }
    std::vector<std::uint32_t> around;
    for (std::uint32_t k = 0; g.around() && k < g.around()->size(); ++k)
      for (const std::uint32_t x : sight_->below(g.around()->Get(k)))
        if (std::ranges::find(around, x) == around.end()) around.push_back(x);
    s.strewn = sight_->strewn(now, around, kPoints, true, s.spacing);

    names::Shot& shot = s.shot;
    shot.rate = rate_, shot.instants = std::size_t(s.last - s.first);
    shot.stand = names::Stand(g.stand()), shot.keeps_hidden = g.keeps_hidden();
    const auto& a = *g.area();
    shot.area = {a[0], a[1], a[2], a[3]};
    shot.gap = g.gap(), shot.buff = g.buff(), shot.fade = g.fade();
    EvaluatedScene complete = evaluator_.evaluate(e_.grid.frame_start((s.first + s.last) / 2));
    for (std::uint32_t k = 0; k < g.names()->size(); ++k) {
      names::Word w;
      const SceneEvaluator::Impl::ReadEntry whole{.node = g.names()->Get(k)->words(), .channel = S::ReadChannel::PointsBox};
      const std::array<double, 6> box = e_.read_box(whole, StepScene(complete), {});
      w.width = std::max(0., box[3] - box[0]), w.height = std::max(0., box[4] - box[1]);
      for (const PlaceAsk& p : s.places[k]) {
        w.places.emplace_back();
        w.places.back().at.resize(shot.instants), w.places.back().sight.resize(shot.instants, Sight::Out);
        if (p.said->there() != kNode && shot.stand == names::Stand::On) w.places.back().room.resize(shot.instants);
      }
      shot.words.push_back(std::move(w));
    }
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
    std::vector<std::vector<std::vector<Vec2>>> places(s.places.size());   // and where the points are
    for (std::size_t w = 0; w < s.places.size(); ++w)
      for (const PlaceAsk& p : s.places[w]) costs[w].emplace_back(looks * p.points.size()), places[w].emplace_back(looks * p.points.size());
    each(looks, [&](std::size_t l) {
      const std::int64_t f = s.first + std::int64_t(l * (instants - 1) / (looks - 1));
      const Seeing::Now now = sight_->now(f);
      for (std::size_t w = 0; w < s.places.size(); ++w)
        for (std::size_t q = 0; q < s.places[w].size(); ++q) {
          const PlaceAsk& p = s.places[w][q];
          std::vector<std::array<double, 3>> at;
          std::vector<char> seen;
          Vec2 middle{0, 0};
          double count = 0;
          for (const Spot& point : p.points) {
            const Vec3 x = sight_->where(now, point);
            at.push_back(now.eye.sees(x));
            places[w][q][l * p.points.size() + at.size() - 1] = {at.back()[0], at.back()[1]};
            const bool in = at.back()[2] > 0 && inside(s.shot.area, at.back(), .2);
            seen.push_back(in && p.points.size() > 1 && sight_->open(now, p.part, point, x));
            if (seen.back()) middle[0] += at.back()[0], middle[1] += at.back()[1], ++count;
          }
          if (p.points.size() < 2) continue;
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
    std::vector<std::vector<Vec2>> ends;  // of each leader whose end is known, at each look
    for (std::size_t w = 0; w < s.places.size(); ++w)
      for (std::size_t q = 0; q < s.places[w].size(); ++q)
        if (s.places[w][q].points.size() == 1 && s.places[w][q].said->node() != kNode) ends.push_back(places[w][q]);
    for (std::size_t w = 0; w < s.places.size(); ++w)
      for (std::size_t q = 0; q < s.places[w].size(); ++q) {
        PlaceAsk& p = s.places[w][q];
        if (p.points.size() < 2) continue;
        // Away from where the leaders before it end, and those of points that were given: a ring's not beside another's.
        std::vector<double>& cost = costs[w][q];
        for (std::size_t l = 0; l < looks; ++l)
          for (const auto& at : ends)
            for (std::size_t k = 0; k < p.points.size(); ++k) {
              const Vec2& x = places[w][q][l * p.points.size() + k];
              const double r = std::hypot(x[0] - at[l][0], x[1] - at[l][1]) / kApart;
              if (r < 1) cost[l * p.points.size() + k] += kCrowded * (1 - r) * (1 - r);
            }
        const auto way = names::cheapest(cost, p.points.size(), kOtherPoint / seconds);
        ends.emplace_back();
        for (std::size_t l = 0; l < looks; ++l) ends.back().push_back(places[w][q][l * p.points.size() + way[l]]);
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
      const Seeing::Now now = sight_->now(list[n].first);
      for (const std::size_t i : list[n].second) look_at(shoots_[i], std::size_t(list[n].first - shoots_[i].first), now);
    });
    for (Shoot& s : shoots_) {
      s.shot.cuts = cuts(s);
      if (s.strewn.empty()) continue;
      // How far the thing reaches is looked at where places are weighed, at every third instant or so from each cut on, and
      // between those in a line, across no cut.
      std::vector<std::size_t> from{0}, at;
      from.insert(from.end(), s.shot.cuts.begin(), s.shot.cuts.end());
      from.push_back(s.shot.instants);
      const std::size_t step = weighed();
      for (std::size_t c = 0; c + 1 < from.size(); ++c) {
        for (std::size_t t = from[c]; t < from[c + 1]; t += step) at.push_back(t);
        if (at.back() + 1 < from[c + 1]) at.push_back(from[c + 1] - 1);
      }
      each(at.size(), [&](std::size_t i) {
        if (s.shot.cover[at[i]].cells.empty()) reach_at(s, at[i], sight_->now(s.first + std::int64_t(at[i])));
      });
      for (std::size_t i = 0; i + 1 < at.size(); ++i)
        for (std::size_t t = at[i] + 1; t < at[i + 1]; ++t) {
          const double k = double(t - at[i]) / double(at[i + 1] - at[i]);
          const Area p = s.shot.reach[at[i]], q = s.shot.reach[at[i + 1]];
          s.shot.reach[t] = {p.left + k * (q.left - p.left), p.low + k * (q.low - p.low), p.right + k * (q.right - p.right), p.high + k * (q.high - p.high)};
        }
    }
  }
  std::size_t weighed() const { return std::max<std::size_t>(1, std::size_t(std::lround(rate_ / 10))); }

  void look_at(Shoot& s, std::size_t t, const Seeing::Now& now) const {
    const EvaluatedScene& scene = *now.scene;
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
          x = sight_->where(now, p.points[p.chosen[t]]);
          at = now.eye.sees(x);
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
        if (p.said->node() != kNode) seen = shows(scene.nodes[p.said->node()]) && sight_->open(now, p.part, p.points[p.chosen[t]], x);
        out.sight[t] = seen ? Sight::Seen : Sight::Hidden;
      }
    if (!s.strewn.empty() && t % weighed() == 0) reach_at(s, t, now);
  }

  /// How far the thing reaches in the frame, and what of it it covers.
  void reach_at(Shoot& s, std::size_t t, const Seeing::Now& now) const {
    const EvaluatedScene& scene = *now.scene;
    names::Shot& shot = s.shot;
    const Area whole{-e_.frame_size[0] / 2, -e_.frame_size[1] / 2, e_.frame_size[0] / 2, e_.frame_size[1] / 2};
    constexpr double kFar = std::numeric_limits<double>::infinity();
    Area reach{kFar, kFar, -kFar, -kFar};
    names::Cover cover{kWide, kTall, std::vector<std::uint8_t>(kWide * kTall)};
    const double cw = (shot.area.right - shot.area.left) / double(kWide), ch = (shot.area.high - shot.area.low) / double(kTall);
    for (const Spot& point : s.strewn) {
      if (!shows(scene.nodes[point.node])) continue;
      const Vec3 x = sight_->where(now, point);
      if (!std::isfinite(x[0] + x[1] + x[2]) || sight_->taken(now, point, x)) continue;
      const std::array<double, 3> at = now.eye.sees(x);
      if (!(at[2] > 0)) {  // it is about the camera
        reach = whole;
        continue;
      }
      reach = {std::min(reach.left, at[0]), std::min(reach.low, at[1]), std::max(reach.right, at[0]), std::max(reach.high, at[1])};
      const double half = .6 * s.spacing * (now.eye.flat ? now.eye.lens : now.eye.lens / at[2]);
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
          // While it is in the frame: a leader that stays, dimmed, stays no longer than that.
          std::vector<names::Stretch> here;
          for (std::size_t t = 0; t < place.sight.size(); ++t) {
            if (place.sight[t] == Sight::Out) continue;
            const bool cut = std::ranges::find(s.shot.cuts, t) != s.shot.cuts.end();
            if (t == 0 || cut || place.sight[t - 1] == Sight::Out) here.push_back({t, t, t && !cut ? double(g.fade()) : 0, 0});
            here.back().last = t + 1;
          }
          for (names::Stretch& x : here)
            if (x.last < place.sight.size() && std::ranges::find(s.shot.cuts, x.last) == s.shot.cuts.end()) x.out = g.fade();
          add(of, n.places()->Get(q)->seen(), s, s.shot.cuts, [&](std::size_t t) -> Vec2 {
            double most = 0, in = 0;
            for (const names::Stretch& x : planned.places[q]) most = std::max(most, x.at(double(t), rate_));
            for (const names::Stretch& x : here) in = std::max(in, x.at(double(t), rate_));
            return {most, in};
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
  bool whole_;
  std::size_t threads_;
  std::int64_t frames_;
  double rate_;
  std::optional<Seeing> sight_;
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
        if (p.node() != kNode && std::none_of(nodes->begin(), nodes->end(), [](const S::Node* n) { return n->kind_as_Camera() != nullptr; }))
          refuse(name.words(), place + " is in space, and the composition has no camera that sees it");
        if (p.copy() != kNode && (p.point() || p.node() >= count || !nodes->Get(p.node())->kind_as_Copies()))
          refuse(name.words(), place + " is one copy: of a node that is a Copies, and no point of it");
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
  auto out = NamesBake(*evaluator, threads, d).run();
  if (out && ir::self_check()) {
    // What is looked at of a frame's scene is all that decides: whole scenes give the same plan.
    ir::Diagnostics unsaid;
    const auto whole = NamesBake(*evaluator, threads, unsaid, true).run();
    if (!whole || !std::ranges::equal(*out, *whole, [](const Bake& a, const Bake& b) { return a.track == b.track && a.clip == b.clip && a.data == b.data; })) {
      std::fputs("palladion: names are placed otherwise where every frame's scene is evaluated whole\n", stderr);
      std::abort();
    }
  }
  return out;
}

}  // namespace palladion::eval
