// The avoidance pass: layout_avoid.h.
#include "layout_avoid.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_ops.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/range.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/time.h"
#include "palladion/ir/container.h"
#include "layout_items.h"
#include "layout_poses.h"

namespace palladion::daemon::jobs::layout {

namespace S = palladion::schema;
namespace lp = layout_poses;
using eval::Interval;

namespace {

thread_local AvoidWork g_last;

constexpr double kInf = std::numeric_limits<double>::infinity();
using Clock = std::chrono::steady_clock;
std::int64_t since(Clock::time_point t0) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count();
}

double below(double v) { return std::isfinite(v) ? std::nextafter(v, -kInf) : v; }
double above(double v) { return std::isfinite(v) ? std::nextafter(v, kInf) : v; }

// The operation table's interval rules (expr_ops.h): each an enclosure of the f64 operation the
// evaluator performs on the same operands.
Interval rule(eval::ExprOp op, const Interval& a, const Interval& b) {
  const Interval x[2] = {a, b};
  return eval::op_row(op).interval(x, eval::OpContext{});
}
bool finite(const Interval& v) { return !v.empty() && !v.may_be_nan && std::isfinite(v.lo) && std::isfinite(v.hi); }

// A number as few significant digits print that read back to it.
std::string exact(double v) {
  char text[32];
  for (int digits = 1; digits <= 17; ++digits) {
    std::snprintf(text, sizeof text, "%.*g", digits, v);
    if (std::strtod(text, nullptr) == v) break;
  }
  return text;
}

ir::Diagnostic& at(ir::Diagnostics& d, const S::ScenePackage& pkg, const ir::DiagnosticCode& code, std::uint32_t i,
                   std::string message) {
  ir::Diagnostic& x = d.add(code, std::move(message));
  const S::Node& n = *pkg.composition()->nodes()->Get(i);
  x.node_id = n.id();
  if (const S::Provenance* p = n.provenance()) {
    if (p->file()) x.file = p->file()->str();
    x.line = p->line();
  }
  return x;
}

// Every diagnostic of `from`, its message after `prefix`.
void forward(const ir::Diagnostics& from, const std::string& prefix, ir::Diagnostics& to) {
  for (const ir::Diagnostic& x : from.items()) {
    ir::Diagnostic& y = to.add(*x.code, prefix + x.message);
    y.node_id = x.node_id;
    y.file = x.file;
    y.line = x.line;
    y.measured = x.measured;
    y.threshold = x.threshold;
    y.time_start = x.time_start;
    y.time_end = x.time_end;
  }
}

using Origin = std::array<double, 2>;

// One node that states `avoid`, as the pass reads it.
struct Avoider {
  std::uint32_t node = 0;
  std::vector<Origin> candidates;
  std::vector<std::uint32_t> obstacles;
  double clearance = 0;
  // Its key poses: frame 0, then the solved end of each re-choice pose declared on it, ascending.
  std::vector<std::int64_t> keys;
  std::vector<int> key_pose;  // the pose (index in Composition.layout_poses) at each key; -1 for frame 0
  // Each key's span [start, end) where its pose has one (start < end), else start == end.
  std::vector<std::int64_t> span_start;
  std::vector<std::uint32_t> rate;
  Extent extent;
  // What is chosen: a candidate per key, and the rows that place it.
  std::vector<std::size_t> choice;
  std::vector<lp::Slot> slots;
  std::vector<lp::Travel> travels;
};

// A stretch of frames [f0, f1) over which the node stays at `at` or follows travel `travel`.
struct Piece {
  std::int64_t f0 = 0, f1 = 0;
  int travel = -1;
  Origin at{};
};

// A range at which an obstacle was not proven clear, at the build's resolution.
struct Leaf {
  std::uint32_t obstacle = 0;
  std::int64_t a = 0, b = 0;  // Flicks
  bool on_way = false;        // in a travel
};

enum class Verdict { Clear, Blocked, Error };

class Pass {
 public:
  Pass(const S::ScenePackage& pkg, const eval::FrameGrid& grid, eval::RangeEvaluator& range,
       const std::function<const eval::Graph&()>& graph, ir::Diagnostics& d)
      : pkg_(pkg), grid_(grid), range_(range), graph_(graph), d_(d) {
    cutoff_ = std::max<std::int64_t>(1, (grid.frame_start(1) - grid.frame_start(0)) / 16);
  }

  /// Chooses for `a` at each key pose, proving each choice over [proven, until) of the frames it
  /// determines. False where it refuses (the diagnostics added).
  bool choose(Avoider& a, std::int64_t scene_end) {
    const std::size_t keys = a.keys.size();
    a.choice.assign(keys, 0);
    std::int64_t proven = 0;
    for (std::size_t k = 0; k < keys; ++k) {
      // The frames choice k decides: up to the next key, or the start of a later key's span; the
      // last, up to the scene's end (frames [0, scene_end) render).
      std::int64_t until = k + 1 < keys ? a.keys[k + 1] : scene_end;
      for (std::size_t j = k + 1; j < keys; ++j)
        if (a.span_start[j] < a.keys[j]) until = std::min(until, a.span_start[j]);
      until = std::max(until, proven);
      bool chosen = false;
      for (std::size_t c = 0; c < a.candidates.size() && !chosen; ++c) {
        a.choice[k] = c;
        ++g_last.candidates;
        const auto t0 = Clock::now();
        const std::optional<std::vector<Piece>> pieces = trajectory(a, k + 1, proven, until);
        if (!pieces) return false;
        const Verdict v = prove(a, *pieces, nullptr);
        g_last.choose_ns += since(t0);
        if (v == Verdict::Error) return false;
        chosen = v == Verdict::Clear;
      }
      if (!chosen) return refuse(a, k, proven, until);
      proven = until;
    }
    // The rows: the trajectory with every key's choice.
    return bool(trajectory(a, keys, 0, 0));
  }

 private:
  const S::ScenePackage& pkg_;
  const eval::FrameGrid& grid_;
  eval::RangeEvaluator& range_;
  const std::function<const eval::Graph&()>& graph_;
  ir::Diagnostics& d_;
  std::int64_t cutoff_ = 1;
  std::map<std::uint32_t, std::optional<eval::Program>> rates_;
  std::set<std::uint32_t> unbounded_said_;

  const eval::Program* rate(std::uint32_t r, std::uint32_t node) {
    if (r == lp::kLinear) return nullptr;
    auto [it, fresh] = rates_.try_emplace(r);
    if (fresh) {
      std::string error;
      const std::uint32_t out[1] = {r};
      it->second = eval::Program::compile(graph_(), out, 1, error);
      if (!it->second)
        at(d_, pkg_, ir::code("LAYOUT_UNSUPPORTED"), node, named(pkg_, node) + ": a re-choice pose's rate does not compile: " + error);
    }
    return it->second ? &*it->second : nullptr;
  }

  // The node's slots and travels with the first `n` keys chosen and every later key keeping the
  // last choice (so no later span moves it), into a.slots and a.travels; and the pieces of
  // [f0, f1). Nothing, with the diagnostics, where a rate does not compile or a take-over's point
  // is not finite.
  std::optional<std::vector<Piece>> trajectory(Avoider& a, std::size_t n, std::int64_t f0, std::int64_t f1) {
    const auto origin = [&](std::size_t k) { return a.candidates[a.choice[k]]; };
    a.slots.clear();
    std::vector<lp::Span> spans;
    for (std::size_t k = 0; k < n; ++k) {
      if (k > 0 && origin(k) == origin(k - 1)) continue;  // the pose moves nothing: no slot, no travel
      a.slots.push_back({a.keys[k], origin(k)[0], origin(k)[1]});
      if (k > 0 && a.span_start[k] < a.keys[k]) spans.push_back({a.span_start[k], a.keys[k], a.rate[k], std::uint32_t(k)});
    }
    std::vector<lp::Absorbed> absorbed;
    const std::vector<lp::Governing> gov = lp::governing(spans, absorbed);
    bool ok = true;
    const lp::Reached reached = [&](const lp::Span& s, std::int64_t f) -> double {
      const std::int64_t t0 = grid_.frame_start(s.start), t1 = grid_.frame_start(s.end), t = grid_.frame_start(f);
      const double progress = f >= s.end ? 1.0 : double(t - t0) / double(t1 - t0);
      if (s.rate == lp::kLinear) return progress;
      const eval::Program* p = rate(s.rate, a.node);
      if (!p) {
        ok = false;
        return progress;
      }
      double r = 0;
      const double param[1] = {progress};
      p->evaluate(eval::Point{eval::FrameGrid::seconds(t), param, {}}, std::span<double>(&r, 1));
      return r;
    };
    a.travels = lp::travels(a.slots, spans, gov, reached);
    if (!ok) return std::nullopt;
    for (lp::Travel& t : a.travels) {
      if (std::isfinite(t.from[0]) && std::isfinite(t.from[1])) continue;
      at(d_, pkg_, ir::code("LAYOUT_UNSUPPORTED"), a.node,
         named(pkg_, a.node) + ": the rate of its re-choice pose ending at frame " +
             std::to_string(spans[std::size_t(t.carried)].end) + " is not a finite number at frame " +
             std::to_string(t.start) +
             ", where a later span takes it over, so the point it has carried it to there is not a point: give it a "
             "rate that is finite over its span");
      return std::nullopt;
    }
    // The pieces of [f0, f1): a travel over its frames, else the slot in force.
    std::vector<Piece> pieces;
    for (std::int64_t f = f0; f < f1;) {
      Piece p;
      p.f0 = f;
      const auto over = std::find_if(a.travels.begin(), a.travels.end(),
                                     [&](const lp::Travel& t) { return t.start <= f && f < t.until; });
      if (over != a.travels.end()) {
        p.travel = int(over - a.travels.begin());
        p.f1 = std::min(f1, over->until);
      } else {
        std::int64_t next = f1;
        for (const lp::Travel& t : a.travels)
          if (t.start > f) next = std::min(next, t.start);
        for (const lp::Slot& s : a.slots)
          if (s.frame > f) next = std::min(next, s.frame);
        p.f1 = next;
        const lp::Slot* in = &a.slots.front();
        for (const lp::Slot& s : a.slots)
          if (s.frame <= f) in = &s;
        p.at = {in->x, in->y};
      }
      f = p.f1;
      pieces.push_back(p);
    }
    return pieces;
  }

  // The node's origin over [t0, t1) in a piece: a point where it stays; where it travels, every
  // value from + (to - from) * rate(p) takes, p over the range (scene.cpp's NodePrep::Travel::at),
  // through the operation table's rules.
  std::optional<std::array<Interval, 2>> origin_over(const Avoider& a, const Piece& p, std::int64_t t0,
                                                     std::int64_t t1) {
    if (p.travel < 0) return std::array<Interval, 2>{Interval::point(p.at[0]), Interval::point(p.at[1])};
    const lp::Travel& tr = a.travels[std::size_t(p.travel)];
    const std::int64_t s = grid_.frame_start(tr.start), length = grid_.frame_start(tr.end) - s;
    Interval r = Interval::of(std::max(0.0, below(double(t0 - s) / double(length))),
                              std::min(1.0, above(double(t1 - s) / double(length))));
    if (tr.rate != lp::kLinear) {
      const eval::Program* prog = rate(tr.rate, a.node);
      if (!prog) return std::nullopt;
      const Interval params[1] = {r};
      const Interval time = Interval::of(std::max(0.0, below(eval::FrameGrid::seconds(t0))),
                                         above(eval::FrameGrid::seconds(t1)));
      prog->evaluate(eval::Box{time, params, {}}, std::span<Interval>(&r, 1));
    }
    std::array<Interval, 2> out;
    for (std::size_t j = 0; j < 2; ++j) {
      const Interval from = Interval::point(tr.from[j]), to = Interval::point(tr.to[j]);
      out[j] = rule(eval::ExprOp::Add, from, rule(eval::ExprOp::Mul, rule(eval::ExprOp::Sub, to, from), r));
    }
    return out;
  }

  // Whether box `b` keeps `c` from footprint box `f` along one axis: each gap rounded down.
  static bool separated(const eval::SweptBox& b, const eval::FootprintBox& f, double c) {
    const auto lo = b.min(), hi = b.max();
    return below(f.min[0] - hi[0]) >= c || below(lo[0] - f.max[0]) >= c || below(f.min[1] - hi[1]) >= c ||
           below(lo[1] - f.max[1]) >= c;
  }

  std::string asking(const Avoider& a, std::int64_t obstacle) const {
    std::string s = "avoidance of " + named(pkg_, a.node);
    if (obstacle >= 0) s += ", with " + named(pkg_, std::uint32_t(obstacle)) + " as its obstacle";
    return s + ": ";
  }

  // The obstacles of `live` not proven `a.clearance` from the node over [t0, t1) in piece p, into
  // `still`. Error where the range evaluator refuses (the refusal passed on).
  Verdict test(const Avoider& a, const Piece& p, std::int64_t t0, std::int64_t t1,
               const std::vector<std::uint32_t>& live, std::vector<std::uint32_t>& still) {
    still.clear();
    if (live.empty()) return Verdict::Clear;
    ++g_last.ranges;
    ir::Diagnostics why;
    const auto refused = [&](std::int64_t obstacle) {
      forward(why, asking(a, obstacle), d_);
      return Verdict::Error;
    };
    const auto origin = origin_over(a, p, t0, t1);
    if (!origin) return Verdict::Error;
    if (!finite((*origin)[0]) || !finite((*origin)[1])) {  // proves nothing: every obstacle stays
      still = live;
      return Verdict::Blocked;
    }
    // The node's presence with its origin on trial, as its box: a Visible that reads the node's
    // own place sees the candidate. Where the trial is refused (a value a clip takes once may read
    // the node's place) and presence without it is answered, the node may be visible here.
    std::optional<eval::Presence> shown = range_.visible(a.node, t0, t1, why, &*origin);
    if (!shown) {
      ir::Diagnostics plain;
      if (!range_.visible(a.node, t0, t1, plain)) {
        why = std::move(plain);
        return refused(-1);
      }
      ++g_last.unknown_presence;
      why = ir::Diagnostics{};  // the trial's refusal is answered by the fallback, not a cause
      shown = eval::Presence{true, false, true, false};
    }
    if (!shown->may) return Verdict::Clear;
    const std::optional<eval::SweptBox> box = range_.box(a.node, t0, t1, why, &*origin);
    if (!box) return refused(-1);
    if (box->empty) return Verdict::Clear;
    for (const std::uint32_t o : live) {
      const std::optional<eval::Presence> there = range_.visible(o, t0, t1, why);
      if (!there) return refused(o);
      if (!there->may) continue;
      const auto feet = range_.footprint(o, t0, t1, why);
      if (!feet) return refused(o);
      std::uint32_t asked = o;  // the node whose presence `shows` holds (a node's boxes run together)
      bool shows = true;
      for (const eval::FootprintBox& f : *feet) {
        // A box of a node beneath the obstacle obstructs only while that node may be visible.
        if (f.node != asked) {
          const std::optional<eval::Presence> its = range_.visible(f.node, t0, t1, why);
          if (!its) return refused(o);
          asked = f.node;
          shows = its->may;
        }
        if (!shows) continue;
        if (!(std::isfinite(f.min[0]) && std::isfinite(f.min[1]) && std::isfinite(f.max[0]) &&
              std::isfinite(f.max[1]))) {
          // Unbounded: background, not an obstacle (the schema owner's ruling for a plane with no ranges).
          if (unbounded_said_.insert(f.node).second)
            at(d_, pkg_, ir::code("AVOID_OBSTACLE_UNBOUNDED"), f.node,
               named(pkg_, f.node) + " is an obstacle of " + named(pkg_, a.node) +
                   " whose footprint is unbounded: it is taken as background, which obstructs nothing");
          continue;
        }
        if (!separated(*box, f, a.clearance)) {
          still.push_back(o);
          break;
        }
      }
    }
    return still.empty() ? Verdict::Clear : Verdict::Blocked;
  }

  // Bisects [t0, t1) down to the cutoff, stopping at the first range left unproven in time order
  // (the last, `backward`), which `first`, when given, receives.
  Verdict bisect(const Avoider& a, const Piece& p, std::int64_t t0, std::int64_t t1, const std::vector<std::uint32_t>& live,
                 Leaf* first, bool backward) {
    std::vector<std::uint32_t> still;
    const Verdict v = test(a, p, t0, t1, live, still);
    if (v != Verdict::Blocked) return v;
    if (t1 - t0 <= cutoff_) {
      if (first) *first = {*std::min_element(still.begin(), still.end()), t0, t1, p.travel >= 0};
      return Verdict::Blocked;
    }
    const std::int64_t mid = t0 + (t1 - t0) / 2;
    const std::int64_t halves[2][2] = {{t0, mid}, {mid, t1}};
    for (int h = 0; h < 2; ++h) {
      const auto& r = halves[backward ? 1 - h : h];
      const Verdict x = bisect(a, p, r[0], r[1], still, first, backward);
      if (x != Verdict::Clear) return x;
    }
    return Verdict::Clear;
  }

  // Whether the node is proven clear over `pieces` (of `only`, else every obstacle; of the stays
  // alone with `stays`), stopping at the first range left unproven in time order (the last,
  // `backward`), which `first`, when given, receives.
  Verdict prove(const Avoider& a, const std::vector<Piece>& pieces, Leaf* first = nullptr,
                const std::vector<std::uint32_t>* only = nullptr, bool backward = false, bool stays = false) {
    for (std::size_t k = 0; k < pieces.size(); ++k) {
      const Piece& p = pieces[backward ? pieces.size() - 1 - k : k];
      if (stays && p.travel >= 0) continue;
      const Verdict v = bisect(a, p, grid_.frame_start(p.f0), grid_.frame_start(p.f1), only ? *only : a.obstacles,
                               first, backward);
      if (v != Verdict::Clear) return v;
    }
    return Verdict::Clear;
  }

  // The point check that says "in the way": at the Flick [t, t + 1), both always visible, and the
  // node's box at its inner bounds closer than the clearance, along every axis, to a box of
  // obstacle o's footprint (of a node always visible) pulled inward by what may make it outer: 8
  // ulps of each edge (the footprint's outward rounding) and the spread of that node's points box
  // over the Flick (its motion). The range evaluator gives a footprint no inner bound, so this is
  // the witness in its place: a gap at the clearance, or within rounding of it, is not a hit.
  // Limit: the spread bounds a translating box's motion; a turning hull within one Flick may be
  // called in the way when it is only unproven (this words a refusal; it never accepts a candidate).
  // A box of a node whose points box is not answered (a trim that varies, a
  // function curve), though its footprint was, has no spread: it is not known to meet, and the
  // points box's refusal is no cause of anything (the footprint, which the proof used, stood).
  // Nothing, with the diagnostics, where the range evaluator refuses what the proof itself asked.
  std::optional<bool> meets(const Avoider& a, const Piece& p, std::int64_t t, std::uint32_t o) {
    ir::Diagnostics why;
    const auto refused = [&](std::int64_t obstacle) -> std::optional<bool> {
      forward(why, asking(a, obstacle), d_);
      return std::nullopt;
    };
    const auto origin = origin_over(a, p, t, t + 1);
    if (!origin) return std::nullopt;
    if (!finite((*origin)[0]) || !finite((*origin)[1])) return false;
    const std::optional<eval::Presence> shown = range_.visible(a.node, t, t + 1, why, &*origin);
    if (!shown || !shown->always) return false;  // a refused trial: not known to show
    const std::optional<eval::SweptBox> box = range_.box(a.node, t, t + 1, why, &*origin);
    if (!box) return refused(-1);
    if (box->empty) return false;
    const auto& c = box->components;
    const auto feet = range_.footprint(o, t, t + 1, why);
    if (!feet) return refused(o);
    // The nodes whose points box was not answered: asked once per call, not once per box (the
    // range evaluator caches answers, not refusals).
    std::set<std::uint32_t> unanswered;
    for (const eval::FootprintBox& f : *feet) {
      const std::optional<eval::Presence> its = range_.visible(f.node, t, t + 1, why);
      if (!its) return refused(o);
      if (!its->always) continue;
      // A segment can jump across the candidate while the path's extrema stay fixed.
      // Its sweep still blocks the proof, but this box cannot witness a hit.
      if (f.may_jump) continue;
      if (unanswered.count(f.node)) continue;
      ir::Diagnostics spread_why;  // dropped: an unanswered spread only leaves the box unwitnessed
      const std::optional<eval::SweptBox> points = range_.box(f.node, t, t + 1, spread_why);
      if (!points) {
        unanswered.insert(f.node);
        continue;
      }
      double spread = 0;
      for (const Interval& x : points->components) spread = std::max(spread, x.hi - x.lo);
      const auto in = [&](double edge, double toward) {
        const double ulp = std::nextafter(std::fabs(edge), kInf) - std::fabs(edge);
        return edge + toward * (8 * ulp + spread);
      };
      const double gap = std::max({in(f.min[0], 1) - c[3].lo, c[0].hi - in(f.max[0], -1), in(f.min[1], 1) - c[4].lo,
                                   c[1].hi - in(f.max[1], -1)});
      if (gap < a.clearance) return true;
    }
    return false;
  }

  std::string pose_at(const Avoider& a, std::size_t k) const {
    if (a.key_pose[k] < 0) return "frame 0";
    const S::LayoutPose& pose = *pkg_.composition()->layout_poses()->Get(std::uint32_t(a.key_pose[k]));
    std::string s = "its pose Composition.layout_poses[" + std::to_string(a.key_pose[k]) + "]";
    if (const S::Provenance* p = pose.provenance(); p && p->file())
      s += " (" + p->file()->str() + ":" + std::to_string(p->line()) + ")";
    return s + " at frame " + std::to_string(a.keys[k]);
  }

  // AVOID_NO_CLEAR_CANDIDATE for key k, whose choice was to be proven over frames [f0, f1).
  bool refuse(Avoider& a, std::size_t k, std::int64_t f0, std::int64_t f1) {
    std::string m = named(pkg_, a.node) + ": at " + pose_at(a, k) + " no candidate is proven clear of its obstacles ";
    std::size_t next = k + 1;  // the later pose whose end or span start ends this choice's frames
    for (std::size_t j = k + 1; j < a.keys.size(); ++j)
      if (a.span_start[j] == f1 || a.keys[j] == f1) {
        next = j;
        break;
      }
    m += k + 1 < a.keys.size() ? "until frame " + std::to_string(f1) + " (where " + pose_at(a, next) + " takes over)"
                               : "until the scene's end (its last frame, " + std::to_string(f1 - 1) + ")";
    m += ", keeping " + exact(a.clearance) + " from each";
    bool any_way = false;
    for (std::size_t c = 0; c < a.candidates.size(); ++c) {
      a.choice[k] = c;
      const auto pieces = trajectory(a, k + 1, f0, f1);
      if (!pieces) return false;
      m += "\n  candidate " + std::to_string(c) + " (" + exact(a.candidates[c][0]) + ", " + exact(a.candidates[c][1]) +
           "): ";
      // What the message needs, each found by a search that stops: the first range left unproven
      // and its obstacle o (the lowest-numbered there), the last range at which o is, and whether
      // the node is unproven anywhere it stays.
      Leaf first, last;
      Verdict v = prove(a, *pieces, &first);
      if (v == Verdict::Error) return false;
      if (v == Verdict::Clear) {  // not reached: the candidate was refused above
        m += "not proven clear";
        continue;
      }
      const std::uint32_t o = first.obstacle;
      const std::vector<std::uint32_t> just{o};
      v = prove(a, *pieces, &last, &just, true);
      if (v == Verdict::Error) return false;
      if (v == Verdict::Clear) last = first;
      bool stays = !first.on_way;
      if (!stays) {
        v = prove(a, *pieces, nullptr, nullptr, false, true);
        if (v == Verdict::Error) return false;
        stays = v == Verdict::Blocked;
      }
      // "In the way" where a point check finds the gap below the clearance: at the start, middle
      // and end of the first and last ranges, and midway between them.
      bool met = false;
      std::int64_t witness = 0;  // the Flick of the point check that found the gap below the clearance
      const std::int64_t at[7] = {first.a, first.a + (first.b - first.a) / 2, first.b - 1, first.a + (last.b - first.a) / 2,
                                  last.a,  last.a + (last.b - last.a) / 2,    last.b - 1};
      for (const std::int64_t t : at) {
        const Piece* piece = nullptr;
        for (const Piece& p : *pieces)
          if (grid_.frame_start(p.f0) <= t && t < grid_.frame_start(p.f1)) piece = &p;
        if (!piece) continue;
        const std::optional<bool> at_t = meets(a, *piece, t, o);
        if (!at_t) return false;
        if ((met = *at_t)) {
          witness = t;
          break;
        }
      }
      const std::int64_t lo = grid_.frame_at(first.a), hi = std::max(lo, grid_.frame_at(last.b - 1));
      const std::string frames = lo == hi ? "frame " + std::to_string(lo)
                                          : "frames " + std::to_string(lo) + "-" + std::to_string(hi);
      // The witnessed frame and the unproven span apart: the first and last frames not proven
      // clear need not bound one obstruction.
      if (met) {
        m += named(pkg_, o) + " is in the way at frame " + std::to_string(grid_.frame_at(witness)) +
             " (not proven clear over " + frames + ")";
      } else {
        m += "the build could not separate it from " + named(pkg_, o) + " at its resolution (ranges of a sixteenth of " +
             "a frame) over " + frames +
             ", though no instant checked finds them closer than the clearance (a gap at the clearance or within "
             "rounding of it, or two things that move together a little apart: a larger gap, or one parent for "
             "both, separates them)";
      }
      if (!stays) {
        for (const lp::Travel& t : a.travels)
          if (t.start <= grid_.frame_at(first.a) && grid_.frame_at(first.a) < t.until) {
            m += ", on the way there over its span (frames " + std::to_string(t.start) + " to " + std::to_string(t.end) +
                 "), not where it stays";
            break;
          }
        any_way = true;
      }
    }
    m += "\n  write a pose where the way clears (.animate(...).avoid()), add a candidate, or take the obstacle out of "
         "avoid=";
    if (any_way) m += "; a re-choice with run_time=0 steps instead of travelling";
    ir::Diagnostic& x = at(d_, pkg_, ir::code("AVOID_NO_CLEAR_CANDIDATE"), a.node, std::move(m));
    x.time_start = grid_.frame_start(f0);
    x.time_end = grid_.frame_start(f1);
    return false;
  }
};

// The nodes of `node`'s subtree (parents precede children).
std::vector<std::uint32_t> subtree(const std::vector<std::vector<std::uint32_t>>& children, std::uint32_t node) {
  std::vector<std::uint32_t> out{node};
  for (std::size_t k = 0; k < out.size(); ++k)
    for (const std::uint32_t c : children[out[k]]) out.push_back(c);
  return out;
}

// Per node, what the outlines the build captures for it are made from; `moves`: the expressions of their ends' moves.
std::vector<std::vector<eval::ReadTarget>> outline_ends(const S::ScenePackage& pkg,
                                                        const std::vector<std::vector<std::uint32_t>>& children,
                                                        std::span<const std::uint32_t> frames,
                                                        std::vector<std::vector<std::uint32_t>>& moves) {
  std::vector<std::vector<eval::ReadTarget>> out(children.size());
  const S::Composition& comp = *pkg.composition();
  eval::each_captured(comp, [&](std::uint32_t node, std::uint32_t, const S::OutlineCapture& c) {
    eval::outline_targets(comp, node, c, children, frames, out[node]);
    for (const S::OutlineEnd* end : {c.source(), c.target()})
      if (end->move() && end->move()->outputs())
        moves[node].insert(moves[node].end(), end->move()->outputs()->begin(), end->move()->outputs()->end());
  });
  return out;
}

}  // namespace

FrameReach::FrameReach(const S::ScenePackage& pkg) : pkg_(pkg) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const std::uint32_t count = nodes ? nodes->size() : 0;
  parent_.resize(count);
  depth_.resize(count);
  children_.resize(count);
  holds_.assign(count, 0);
  own_.resize(count);
  place_.resize(count);
  inherit_.resize(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::int32_t p = nodes->Get(i)->parent();
    const bool valid = p >= 0 && std::uint32_t(p) < i;  // parents precede (validation's rule)
    parent_[i] = valid ? p : -1;
    depth_[i] = valid ? depth_[std::size_t(p)] + 1 : 0;
    if (valid) children_[std::size_t(p)].push_back(i);
  }
  if (comp && comp->view_group() < count) {
    view_ = comp->view_group();
    for (std::int32_t m = std::int32_t(view_); m >= 0; m = parent_[std::size_t(m)]) holds_[std::size_t(m)] = 1;
  }
  if (!comp) return;
  placed_ = eval::point_frames(*comp);
  // Each node's expression roots, as NodeReach takes them (reads.cpp Roots): its properties' base
  // values and their tracks' clips, by whether the property places it (and Visible and Opacity,
  // which its subtree inherits), and its geometry's expressions.
  std::vector<std::vector<std::uint32_t>> own(count), place(count), inherit(count);
  ends_ = outline_ends(pkg, children_, placed_, own);
  if (!comp->reads() || comp->reads()->size() == 0) return;  // nothing is read: no other edges
  graph_ = eval::from_schema(comp->expr());
  const auto put_ref = [](std::vector<std::uint32_t>& out, const S::ExprRef* ref) {
    if (ref && ref->outputs()) out.insert(out.end(), ref->outputs()->begin(), ref->outputs()->end());
  };
  const auto put_value = [&](std::vector<std::uint32_t>& out, S::Value type, const void* v) {
    if (type == S::Value::ExprRef) put_ref(out, static_cast<const S::ExprRef*>(v));
  };
  const auto put_node = [](std::vector<std::uint32_t>& out, std::uint32_t x) {
    if (x != eval::kNone) out.push_back(x);
  };
  const auto roots_of = [&](std::uint32_t node, S::PropertyId id, auto&& put) {
    put(eval::places(id) ? place[node] : own[node]);
    if (id == S::PropertyId::Visible || id == S::PropertyId::Opacity) put(inherit[node]);
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *nodes->Get(i);
    if (const auto* props = n.properties())
      for (const S::Property* p : *props)
        roots_of(i, p->id(), [&](std::vector<std::uint32_t>& out) { put_value(out, p->value_type(), p->value()); });
    eval::each_point_root(n, [&](std::uint32_t x) { put_node(own[i], x); });
    if (const S::Surface* sf = n.kind_as_Surface()) {
      if (const S::ParametricSurface* ps = sf->source_as_ParametricSurface()) {
        put_node(own[i], ps->x());
        put_node(own[i], ps->y());
        put_node(own[i], ps->z());
      }
    }
  }
  if (const auto* tracks = comp->tracks())
    for (const S::Track* tr : *tracks) {
      if (tr->node() >= count || !tr->clips()) continue;
      for (const S::Clip* clip : *tr->clips())
        roots_of(tr->node(), tr->property(), [&](std::vector<std::uint32_t>& out) {
          if (const S::Tween* tw = clip->content_as_Tween()) {
            put_value(out, tw->from_type(), tw->from());
            put_value(out, tw->to_type(), tw->to());
            put_node(out, tw->rate());
          } else if (const S::ExprClip* ec = clip->content_as_ExprClip()) {
            put_ref(out, ec->value());
          } else if (const S::Spring* sp = clip->content_as_Spring()) {
            put_value(out, sp->target_type(), sp->target());
          } else if (const S::ProgressClip* pc = clip->content_as_ProgressClip()) {
            put_ref(out, pc->value());
          } else if (const S::WarpClip* wc = clip->content_as_WarpClip()) {
            put_ref(out, wc->map());
          }
        });
    }
  std::vector<std::uint32_t> stamp(graph_.nodes.size(), 0);
  std::uint32_t mark = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    edges_of(own[i], stamp, ++mark, own_[i]);
    edges_of(place[i], stamp, ++mark, place_[i]);
    edges_of(inherit[i], stamp, ++mark, inherit_[i]);
  }
}

void FrameReach::edges_of(std::span<const std::uint32_t> roots, std::vector<std::uint32_t>& stamp, std::uint32_t mark,
                         std::vector<Edge>& out) const {
  const S::Composition& comp = *pkg_.composition();
  const auto* reads = comp.reads();
  const std::uint32_t count = std::uint32_t(parent_.size());
  const auto in_frame = [&](std::uint32_t f) { return f == eval::kWorldFrame || f < count; };
  std::vector<std::uint32_t> stack(roots.begin(), roots.end());
  std::vector<eval::ReadTarget> targets;
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (x >= graph_.nodes.size()) {
      out.push_back({});  // an expression this cannot walk: taken as reaching the camera
      continue;
    }
    if (stamp[x] == mark) continue;
    stamp[x] = mark;
    const eval::ExprNode& e = graph_.nodes[x];
    if (e.op == eval::ExprOp::Read) {
      const S::Read* r = reads && e.index < reads->size() ? reads->Get(e.index) : nullptr;
      if (!r || r->node() >= count || !in_frame(r->frame())) {
        out.push_back({});
      } else {
        targets.clear();
        eval::read_targets(comp, *r, children_, placed_, targets);
        for (const eval::ReadTarget& t : targets)
          out.push_back(t.node < count && in_frame(t.frame) ? Edge{t, e.index} : Edge{});
      }
    }
    for (const std::uint32_t o : e.operands()) stack.push_back(o);
  }
}

bool FrameReach::higher(std::uint32_t a, std::uint32_t b) const {
  return b != eval::kWorldFrame && (a == eval::kWorldFrame || depth_[a] < depth_[b]);
}

std::uint32_t FrameReach::frame_of(std::uint32_t node) const {
  if (view_ == eval::kWorldFrame || node == view_) return eval::kWorldFrame;
  for (std::int32_t m = parent_[node]; m >= 0; m = parent_[std::size_t(m)])
    if (std::uint32_t(m) == view_) return view_;
  return eval::kWorldFrame;
}

FrameReach::Reached FrameReach::reach(std::span<const std::uint32_t> nodes, std::span<const std::uint32_t> outputs) const {
  Reached out;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> queue;  // a node and the frame it is reached under
  // `by_up`: reached from an ancestor taken for its inherited values (Reached::up), not as a value.
  const auto visit = [&](std::uint32_t x, std::uint32_t frame, std::uint32_t by, std::uint32_t read, bool by_up) {
    auto [it, fresh] = out.value.try_emplace(x, Visit{by, read, frame, by_up, kNone, kNone, false});
    Visit& v = it->second;
    if (read != kNone && v.read_at == kNone) {
      v.read_by = by;
      v.read_at = read;
      v.read_by_up = by_up;
    }
    if (!fresh) {
      if (!higher(frame, v.frame)) return;
      v.frame = frame;
    }
    queue.emplace_back(x, frame);
  };
  const auto follow = [&](const Edge& e, std::uint32_t by, bool by_up) {
    if (e.read == kNone) {
      out.opaque = true;
      return;
    }
    visit(e.at.node, e.at.frame, by, e.read, by_up);
  };
  for (const std::uint32_t n : nodes) {
    const std::uint32_t f = frame_of(n);
    visit(n, f, kNone, kNone, false);
    if (f == eval::kWorldFrame) continue;
    for (std::int32_t a = std::int32_t(f); a >= 0; a = parent_[std::size_t(a)])  // inherited Visible and Opacity
      if (out.up.try_emplace(std::uint32_t(a), n).second)
        for (const Edge& e : inherit_[std::size_t(a)]) follow(e, std::uint32_t(a), true);
  }
  if (!outputs.empty()) {
    std::vector<std::uint32_t> stamp(graph_.nodes.size(), 0);
    std::vector<Edge> edges;
    edges_of(outputs, stamp, 1, edges);
    for (const Edge& e : edges) follow(e, kNone, false);
  }
  while (!queue.empty()) {
    const auto [m, f] = queue.back();
    queue.pop_back();
    if (m != f && parent_[m] >= 0 && std::uint32_t(parent_[m]) != f) visit(std::uint32_t(parent_[m]), f, m, kNone, false);
    for (const Edge& e : own_[m]) follow(e, m, false);
    for (const eval::ReadTarget& e : ends_[m]) visit(e.node, e.frame, m, kNone, false);
    if (m != f)  // a node reached as its own frame: what makes its points, not what places it
      for (const Edge& e : place_[m]) follow(e, m, false);
  }
  return out;
}

std::vector<std::uint32_t> FrameReach::Reached::chain(std::uint32_t x) const {
  std::vector<std::uint32_t> out;
  auto it = value.find(x);
  if (it == value.end()) return out;
  out.push_back(x);
  std::uint32_t y = it->second.by;
  bool up_next = it->second.by_up;
  // Each step goes to a node reached before it (a tree of first visits), or to an ancestor taken for
  // its inherited values, from the start that took it.
  while (y != kNone && out.size() <= value.size() + this->up.size()) {
    out.push_back(y);
    if (up_next) {
      const auto u = this->up.find(y);
      if (u == this->up.end()) break;
      if (u->second != y) out.push_back(u->second);
      const auto s = value.find(u->second);
      y = s == value.end() ? kNone : s->second.by;
      up_next = s != value.end() && s->second.by_up;
      continue;
    }
    const auto v = value.find(y);
    if (v == value.end()) break;
    up_next = v->second.by_up;
    y = v->second.by;
  }
  std::reverse(out.begin(), out.end());
  return out;
}

SinkReach::SinkReach(const S::ScenePackage& pkg) : pkg_(pkg) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const std::uint32_t count = nodes ? nodes->size() : 0;
  parent_.resize(count);
  children_.resize(count);
  reads_.resize(count);
  layout_.resize(count);
  inherit_.resize(count);
  unresolved_.assign(count, 0);
  layout_unresolved_.assign(count, 0);
  under_.assign(count, 0);
  holds_.assign(count, 0);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::int32_t p = nodes->Get(i)->parent();
    const bool valid = p >= 0 && std::uint32_t(p) < i;  // parents precede (validation's rule)
    parent_[i] = valid ? p : -1;
    if (valid) children_[std::size_t(p)].push_back(i);
  }
  if (comp && comp->view_group() < count) {
    view_ = comp->view_group();
    for (std::int32_t m = std::int32_t(view_); m >= 0; m = parent_[std::size_t(m)]) holds_[std::size_t(m)] = 1;
    for (std::uint32_t i = 0; i < count; ++i)  // parents precede: one pass down
      under_[i] = parent_[i] >= 0 && (std::uint32_t(parent_[i]) == view_ || under_[std::size_t(parent_[i])]);
  }
  if (!comp) return;
  placed_ = eval::point_frames(*comp);
  // Each node's expressions: its properties' base values and their tracks' clips (Visible's and
  // Opacity's apart too), its geometry's, its layout tables' Values, and what a pose sets on it.
  std::vector<std::vector<std::uint32_t>> roots(count), lengths(count), inherit(count);
  ends_ = outline_ends(pkg, children_, placed_, roots);
  if (!comp->reads() || comp->reads()->size() == 0) return;  // nothing is read: nothing else to follow
  graph_ = eval::from_schema(comp->expr());
  const auto put_ref = [](std::vector<std::uint32_t>& out, const S::ExprRef* ref) {
    if (ref && ref->outputs()) out.insert(out.end(), ref->outputs()->begin(), ref->outputs()->end());
  };
  const auto put_value = [&](std::vector<std::uint32_t>& out, S::Value type, const void* v) {
    if (type == S::Value::ExprRef) put_ref(out, static_cast<const S::ExprRef*>(v));
  };
  const auto put_node = [](std::vector<std::uint32_t>& out, std::uint32_t x) {
    if (x != eval::kNone) out.push_back(x);
  };
  const auto put_prop = [&](std::uint32_t node, S::PropertyId id, auto&& put) {
    put(roots[node]);
    if (id == S::PropertyId::Visible || id == S::PropertyId::Opacity) put(inherit[node]);
  };
  const auto put_item = [&](std::vector<std::uint32_t>& out, const S::LayoutItem* x) {
    if (!x) return;
    put_value(out, x->basis_type(), x->basis());
    put_value(out, x->width_type(), x->width());
    put_value(out, x->height_type(), x->height());
  };
  const auto put_flex = [&](std::vector<std::uint32_t>& out, const S::FlexContainer* x) {
    if (!x) return;
    put_value(out, x->gap_type(), x->gap());
    put_value(out, x->padding_type(), x->padding());
    put_value(out, x->width_type(), x->width());
    put_value(out, x->height_type(), x->height());
  };
  const auto put_grid = [&](std::vector<std::uint32_t>& out, const S::GridContainer* x) {
    if (!x) return;
    put_value(out, x->column_gap_type(), x->column_gap());
    put_value(out, x->row_gap_type(), x->row_gap());
    put_value(out, x->width_type(), x->width());
    put_value(out, x->height_type(), x->height());
    put_value(out, x->padding_type(), x->padding());
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *nodes->Get(i);
    if (const auto* props = n.properties())
      for (const S::Property* p : *props)
        put_prop(i, p->id(), [&](std::vector<std::uint32_t>& out) { put_value(out, p->value_type(), p->value()); });
    eval::each_point_root(n, [&](std::uint32_t x) { put_node(roots[i], x); });
    if (const S::Surface* sf = n.kind_as_Surface()) {
      if (const S::ParametricSurface* ps = sf->source_as_ParametricSurface()) {
        put_node(roots[i], ps->x());
        put_node(roots[i], ps->y());
        put_node(roots[i], ps->z());
      }
    }
    put_item(lengths[i], n.layout_item());
    put_flex(lengths[i], n.kind_as_FlexContainer());
    put_grid(lengths[i], n.kind_as_GridContainer());
  }
  if (const auto* tracks = comp->tracks())
    for (const S::Track* tr : *tracks) {
      if (tr->node() >= count || !tr->clips()) continue;
      for (const S::Clip* clip : *tr->clips())
        put_prop(tr->node(), tr->property(), [&](std::vector<std::uint32_t>& out) {
          if (const S::Tween* tw = clip->content_as_Tween()) {
            put_value(out, tw->from_type(), tw->from());
            put_value(out, tw->to_type(), tw->to());
            put_node(out, tw->rate());
          } else if (const S::ExprClip* ec = clip->content_as_ExprClip()) {
            put_ref(out, ec->value());
          } else if (const S::Spring* sp = clip->content_as_Spring()) {
            put_value(out, sp->target_type(), sp->target());
          } else if (const S::ProgressClip* pc = clip->content_as_ProgressClip()) {
            put_ref(out, pc->value());
          } else if (const S::WarpClip* wc = clip->content_as_WarpClip()) {
            put_ref(out, wc->map());
          }
        });
    }
  if (const auto* poses = comp->layout_poses())
    for (const S::LayoutPose* pose : *poses) {
      if (pose->node() < count) put_node(lengths[pose->node()], pose->rate());
      if (pose->sets())
        for (const S::LayoutSet* set : *pose->sets()) {
          if (set->node() >= count) continue;
          put_item(lengths[set->node()], set->state_as_LayoutItem());
          put_flex(lengths[set->node()], set->state_as_FlexContainer());
          put_grid(lengths[set->node()], set->state_as_GridContainer());
        }
    }
  std::vector<std::uint32_t> stamp(graph_.nodes.size(), 0);
  std::uint32_t mark = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    bool lost = false;
    reads_of(roots[i], stamp, ++mark, reads_[i], lost);
    reads_of(inherit[i], stamp, ++mark, inherit_[i], lost);
    if (lost) unresolved_[i] = 1;
    bool lost_length = false;
    reads_of(lengths[i], stamp, ++mark, layout_[i], lost_length);
    if (lost_length) layout_unresolved_[i] = 1;
  }
}

void SinkReach::reads_of(std::span<const std::uint32_t> roots, std::vector<std::uint32_t>& stamp, std::uint32_t mark,
                         std::vector<std::uint32_t>& out, bool& unresolved) const {
  std::vector<std::uint32_t> stack(roots.begin(), roots.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (x >= graph_.nodes.size()) {
      unresolved = true;  // an expression this cannot walk
      continue;
    }
    if (stamp[x] == mark) continue;
    stamp[x] = mark;
    const eval::ExprNode& e = graph_.nodes[x];
    if (e.op == eval::ExprOp::Read) out.push_back(e.index);
    for (const std::uint32_t o : e.operands()) stack.push_back(o);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
}

void SinkReach::targets(std::uint32_t read, std::vector<std::uint32_t>& out, bool& unresolved) const {
  const S::Composition& comp = *pkg_.composition();
  const std::uint32_t count = std::uint32_t(parent_.size());
  const S::Read* r = comp.reads() && read < comp.reads()->size() ? comp.reads()->Get(read) : nullptr;
  if (!r || r->node() >= count || (r->frame() != eval::kWorldFrame && r->frame() >= count)) {
    unresolved = true;
    return;
  }
  out.push_back(r->node());  // its target, whatever its frame
  if (r->channel() == S::ReadChannel::Property) return;
  // A World or box read composes each node's locals up to its frame (a box read's every node, each
  // with its point frame): one framed above the group, of a node under it, composes the group's too.
  std::vector<eval::ReadTarget> placed;
  eval::read_targets(comp, *r, children_, placed_, placed);
  for (const eval::ReadTarget& t : placed) {
    if (t.node >= count) {
      unresolved = true;
      continue;
    }
    out.push_back(t.node);
    if (view_ != kNone && under_[t.node] && t.frame != view_ && !(t.frame < count && under_[t.frame]))
      out.push_back(view_);
  }
}

std::vector<std::uint32_t> SinkReach::subtree(std::uint32_t node) const {
  std::vector<std::uint32_t> out;
  for (std::vector<std::uint32_t> stack{node}; !stack.empty();) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    out.push_back(x);
    stack.insert(stack.end(), children_[x].begin(), children_[x].end());
  }
  return out;
}

std::vector<std::uint32_t> SinkReach::measured(std::uint32_t node, bool container) const {
  return container ? std::vector<std::uint32_t>{node} : subtree(node);
}

SinkReach::Closure SinkReach::closure(std::span<const std::uint32_t> nodes) const {
  bool under_any = false;
  for (const std::uint32_t n : nodes) under_any = under_any || under(n);
  std::vector<std::pair<std::uint32_t, std::uint32_t>> starts;
  for (const std::uint32_t n : nodes) starts.emplace_back(n, kNone);
  return walk(starts, true, kNone, under_any);
}

SinkReach::Closure SinkReach::lengths(std::uint32_t node) const {
  std::vector<std::uint32_t> t;
  bool lost = layout_unresolved_[node] != 0;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> starts;  // each target with its read
  for (const std::uint32_t r : layout_[node]) {
    t.clear();
    targets(r, t, lost);
    for (const std::uint32_t x : t) starts.emplace_back(x, r);
  }
  Closure out = walk(starts, false, node, under(node));
  if (lost && out.unresolved == kNone) out.unresolved = node;
  return out;
}

SinkReach::Closure SinkReach::walk(std::span<const std::pair<std::uint32_t, std::uint32_t>> starts, bool own,
                                   std::uint32_t by, bool under_any) const {
  Closure out;
  out.under = under_any;
  std::vector<std::uint32_t> queue;
  const auto visit = [&](std::uint32_t x, std::uint32_t from, std::uint32_t read) {
    if (read != kNone && holds_[x] && out.held == kNone) {
      out.held = x;
      out.held_by = from;
      out.held_read = read;
    }
    if (!out.nodes.try_emplace(x, Visit{from, read}).second) return;
    out.order.push_back(x);
    queue.push_back(x);
  };
  for (const auto& [n, read] : starts) visit(n, by, read);
  const std::size_t own_count = own ? queue.size() : 0;  // the sink's own nodes: their lengths too
  std::vector<std::uint32_t> t;
  for (std::size_t k = 0; k < queue.size(); ++k) {
    const std::uint32_t m = queue[k];
    if (unresolved_[m] && out.unresolved == kNone) out.unresolved = m;
    if (k < own_count && layout_unresolved_[m] && out.unresolved == kNone) out.unresolved = m;
    // Its parent (and so every ancestor): up to, not including, the group for a node under it.
    if (const std::int32_t p = parent_[m]; p >= 0 && !(under_[m] && std::uint32_t(p) == view_))
      visit(std::uint32_t(p), m, kNone);
    for (const eval::ReadTarget& e : ends_[m]) visit(e.node, m, kNone);
    const auto follow = [&](const std::vector<std::uint32_t>& rs) {
      for (const std::uint32_t r : rs) {
        t.clear();
        bool lost = false;
        targets(r, t, lost);
        if (lost && out.unresolved == kNone) out.unresolved = m;
        for (const std::uint32_t x : t) visit(x, m, r);
      }
    };
    follow(reads_[m]);
    if (k < own_count) follow(layout_[m]);
  }
  return out;
}

std::optional<SinkReach::CameraRead> SinkReach::inherited_read() const {
  if (!has_camera()) return std::nullopt;
  std::vector<std::uint32_t> t;
  for (std::int32_t a = std::int32_t(view_); a >= 0; a = parent_[std::size_t(a)]) {
    bool lost = false;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> starts;  // each target with its read
    for (const std::uint32_t r : inherit_[std::size_t(a)]) {
      t.clear();
      targets(r, t, lost);
      for (const std::uint32_t x : t) starts.emplace_back(x, r);
    }
    Closure c = walk(starts, false, kNone, true);
    if (lost && c.unresolved == kNone) c.unresolved = std::uint32_t(a);
    if (auto out = camera_read(c)) {
      out->clause = "the visible or opacity it inherits from " + named(std::uint32_t(a)) + ", which reads " + out->clause;
      return out;
    }
  }
  return std::nullopt;
}

std::vector<std::uint32_t> SinkReach::Closure::chain(std::uint32_t x) const {
  std::vector<std::uint32_t> out;
  for (auto it = nodes.find(x); it != nodes.end() && out.size() <= nodes.size(); it = nodes.find(it->second.by)) {
    if (std::find(out.begin(), out.end(), it->first) != out.end()) break;  // a repeat: the cycle once
    out.push_back(it->first);
    if (it->second.by == kNone) break;
  }
  std::reverse(out.begin(), out.end());
  return out;
}

std::string SinkReach::named(std::uint32_t i) const { return layout::named(pkg_, i); }

std::optional<SinkReach::CameraRead> SinkReach::camera_read(const Closure& c) const {
  if (!has_camera()) return std::nullopt;
  if (c.unresolved != kNone)
    return CameraRead{"a read or expression of " + named(c.unresolved) +
                          " this stage cannot follow, which it takes as leaving the camera's view group " + named(view_),
                      false};
  // Under the group: the first node reached that is not strictly under it. Outside: the first read
  // that reached the group or a node that holds it.
  std::uint32_t x = kNone;
  Visit v;
  std::vector<std::uint32_t> chain;
  if (c.under) {
    for (const std::uint32_t y : c.order)
      if (!under_[y]) {
        x = y;
        break;
      }
    if (x == kNone) return std::nullopt;
    v = c.nodes.at(x);
    chain = c.chain(x);
  } else {
    if (c.held == kNone) return std::nullopt;
    x = c.held;
    v = Visit{c.held_by, c.held_read};
    if (c.held_by != kNone) chain = c.chain(c.held_by);
    // The repeat rule on the assembled path: a node that reads itself (or one already on the
    // path) is printed once.
    if (std::find(chain.begin(), chain.end(), x) == chain.end()) chain.push_back(x);
  }
  CameraRead out;
  std::string what;
  if (v.read != kNone) {
    const S::Read& e = *pkg_.composition()->reads()->Get(v.read);
    if (e.node() != x) {
      what = x == view_ && !holds_[e.node()] ? "the transform of " + named(x) + ", through which it places " + named(e.node())
                                             : named(x) + ", in the box of " + named(e.node());
    } else if (e.channel() == S::ReadChannel::Property) {
      const eval::PropertyInfo* info = eval::property_info(e.property());
      what = "the " + std::string(info ? info->name : "?") + " of " + named(x);
      out.stroke_scale = x == view_ && e.property() == S::PropertyId::StrokeScale;
    } else {
      what = (e.channel() == S::ReadChannel::World ? "the transform of " : "the box of ") + named(x);
    }
  } else {
    what = named(x);  // an end of an outline, or an ancestor
  }
  what += x == view_   ? ", the camera's view group"
          : holds_[x] ? ", which holds the camera's view group " + named(view_)
                      : ", which lies outside the camera's view group " + named(view_);
  if (chain.size() > 1) {
    what += ", through ";
    for (std::size_t k = 0; k < chain.size(); ++k) what += (k ? " -> " : "") + named(chain[k]);
  }
  out.clause = std::move(what);
  return out;
}

const AvoidWork& last_avoid_work() { return g_last; }

bool layout_avoid(ir::PackageBuild& build, ir::Diagnostics& d, bool avoids, AvoidWork* work) {
  g_last = {};
  const auto report = [&](bool ok) {
    if (work) *work = g_last;
    return ok;
  };
  const S::ScenePackage& pkg = build.view();
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  if (!nodes) return report(true);
  const std::uint32_t count = nodes->size();
  const auto* poses = pkg.composition()->layout_poses();
  bool ok = true;

  // The avoiding nodes, where the stage's node scan found one: none walked, nothing allocated
  // otherwise.
  std::vector<int> rank;  // an avoiding node's place in node order
  std::vector<Avoider> avoiders;
  if (avoids) {
    rank.assign(count, -1);
    g_last.scanned = count;
    for (std::uint32_t i = 0; i < count; ++i)
      if (nodes->Get(i)->avoid()) {
        rank[i] = int(avoiders.size());
        avoiders.push_back({});
        avoiders.back().node = i;
      }
  }
  // A pose with no sets is a re-choice on a node that states `avoid`, and a re-layout that changes
  // nothing on a flex or grid container (the container stage's, as before avoidance); on any
  // other node it is refused.
  for (std::uint32_t k = 0; poses && k < poses->size(); ++k) {
    const S::LayoutPose& p = *poses->Get(k);
    if (p.sets() && p.sets()->size()) continue;
    if (p.node() < count && ((avoids && rank[p.node()] >= 0) || nodes->Get(p.node())->kind_as_FlexContainer() ||
                             nodes->Get(p.node())->kind_as_GridContainer()))
      continue;
    ir::Diagnostic& x = d.add(ir::code("PACKAGE_INVALID"),
                              "Composition.layout_poses[" + std::to_string(k) + "]: it has no sets, and its node " +
                                  std::to_string(p.node()) +
                                  " is neither a flex or grid container nor a node that states avoid: a pose with no "
                                  "sets is a re-choice of a node that avoids");
    if (const S::Provenance* pr = p.provenance()) {
      if (pr->file()) x.file = pr->file()->str();
      x.line = pr->line();
    }
    ok = false;
  }
  if (avoiders.empty() || !ok) return report(ok);

  std::vector<std::vector<std::uint32_t>> children(count);
  for (std::uint32_t i = 1; i < count; ++i)
    if (const int p = nodes->Get(i)->parent(); p >= 0 && std::uint32_t(p) < i) children[std::uint32_t(p)].push_back(i);
  const auto is_container = [&](std::uint32_t i) {
    return nodes->Get(i)->kind_as_FlexContainer() || nodes->Get(i)->kind_as_GridContainer();
  };
  const auto ancestor_of = [&](std::uint32_t a, std::uint32_t b) {  // a is b or one of b's ancestors
    for (std::int64_t i = b; i >= 0; i = nodes->Get(std::uint32_t(i))->parent())
      if (std::uint32_t(i) == a) return true;
    return false;
  };
  // The 2D camera's view group: the range evaluator answers a node below it in the group's
  // coordinates (range.h), so the node and its obstacles are measured in one frame only where
  // all lie below it or none does, and neither the node nor an obstacle holds the group. Validation
  // refuses any other
  // case first (check_view_group, PACKAGE_INVALID); this copy holds for a build that skips it,
  // as the stage's other refusals of an Avoid do.
  const std::uint32_t view = pkg.composition()->view_group();
  const auto in_view = [&](std::uint32_t i) { return view < count && i != view && ancestor_of(view, i); };

  // The members, and what the node is.
  for (Avoider& a : avoiders) {
    const std::uint32_t i = a.node;
    const S::Avoid& av = *nodes->Get(i)->avoid();
    const std::string me = named(pkg, i);
    const auto invalid = [&](const std::string& why) {
      at(d, pkg, ir::code("PACKAGE_INVALID"), i, me + ": its Avoid " + why);
      ok = false;
    };
    if (!av.candidates() || av.candidates()->size() == 0) invalid("has no candidates");
    for (std::uint32_t c = 0; av.candidates() && c < av.candidates()->size(); ++c) {
      const S::Vec2& v = *av.candidates()->Get(c);
      if (!std::isfinite(v.x()) || !std::isfinite(v.y())) invalid("candidate " + std::to_string(c) + " is not finite");
      a.candidates.push_back({v.x(), v.y()});
    }
    for (std::uint32_t k = 0; av.obstacles() && k < av.obstacles()->size(); ++k) {
      const std::uint32_t o = av.obstacles()->Get(k);
      if (o >= count)
        invalid("obstacle " + std::to_string(k) + " names node " + std::to_string(o) + ", which does not exist");
      else if (ancestor_of(o, i) || ancestor_of(i, o))
        invalid("names " + named(pkg, o) + " as an obstacle, which is the node, its ancestor or its descendant: a node "
                "cannot be clear of what holds it or what it holds");
      else if (in_view(o) != in_view(i) || (view < count && ancestor_of(o, view))) {
        at(d, pkg, ir::code("LAYOUT_UNSUPPORTED"), i,
           me + ": its obstacle " + named(pkg, o) +
               (ancestor_of(o, view) ? " holds the camera's view group " + named(pkg, view)
                                     : in_view(i) ? " lies outside the camera's view group " + named(pkg, view) +
                                                        ", which holds the node"
                                                  : " lies under the camera's view group " + named(pkg, view) +
                                                        ", which does not hold the node") +
               ": avoidance measures a node and its obstacles in one frame, the group's below it and the world's "
               "elsewhere; put both under the group, or both outside it");
        ok = false;
      } else {
        a.obstacles.push_back(o);
      }
    }
    a.clearance = av.clearance();
    if (!(std::isfinite(a.clearance) && a.clearance > 0)) invalid("clearance " + exact(a.clearance) + " is not a finite positive length");
    if (view < count && ancestor_of(i, view)) {
      at(d, pkg, ir::code("LAYOUT_UNSUPPORTED"), i,
         me + " states avoid and holds the camera's view group " + named(pkg, view) +
             ": avoidance would measure the group's content through the camera, in another frame than the node's "
             "own placement; let a node that does not hold the group state avoid");
      ok = false;
    }
    if (is_container(i)) {
      at(d, pkg, ir::code("LAYOUT_UNSUPPORTED"), i,
         me + " states avoid and is a flex or grid container, whose size the layout solves, while avoidance places "
              "a node of one extent measured before the solve (so a group holding a container cannot avoid either): "
              "place the container by its own transform, or let a node that holds no container avoid");
      ok = false;
    }
    if (const int p = nodes->Get(i)->parent(); p >= 0 && is_container(std::uint32_t(p))) {
      bool set_on = false;
      for (std::uint32_t k = 0; poses && k < poses->size(); ++k)
        if (const auto* sets = poses->Get(k)->sets())
          for (const S::LayoutSet* s : *sets) set_on = set_on || s->node() == i;
      const S::LayoutItem* item = nodes->Get(i)->layout_item();
      if (!item || item->in_flow() || set_on) {
        at(d, pkg, ir::code("LAYOUT_UNSUPPORTED"), i,
           me + " states avoid and is an item of a container, which places it in its flow: take it out of the flow "
                "(in_flow false, set by no pose), or place a label outside the container");
        ok = false;
      }
    }
  }
  if (!ok) return report(false);

  // Key poses: frame 0 and each re-choice pose's solved end; one re-choice per end.
  const S::Baked* baked = pkg.baked();
  const auto* solved = baked ? baked->solved() : nullptr;
  for (Avoider& a : avoiders) {
    std::vector<std::pair<std::int64_t, std::uint32_t>> ends;
    for (std::uint32_t k = 0; poses && k < poses->size(); ++k) {
      const S::LayoutPose& p = *poses->Get(k);
      if (p.node() != a.node || (p.sets() && p.sets()->size())) continue;
      if (!solved || p.interval() >= solved->size()) {
        at(d, pkg, ir::code("PACKAGE_INVALID"), a.node,
           "Composition.layout_poses[" + std::to_string(k) + "]: its interval has no solved time");
        ok = false;
        continue;
      }
      ends.emplace_back(solved->Get(p.interval())->end(), k);
    }
    std::stable_sort(ends.begin(), ends.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    a.keys = {0};
    a.key_pose = {-1};
    a.span_start = {0};
    a.rate = {lp::kLinear};
    for (std::size_t j = 0; j < ends.size(); ++j) {
      const auto [end, k] = ends[j];
      const S::LayoutPose& p = *poses->Get(k);
      if (j > 0 && ends[j - 1].first == end) {
        at(d, pkg, ir::code("LAYOUT_POSE_CONFLICT"), a.node,
           named(pkg, a.node) + ": Composition.layout_poses[" + std::to_string(ends[j - 1].second) + "] and [" +
               std::to_string(k) + "] both choose again at frame " + std::to_string(end) +
               ": one re-choice at one end; keep one of the two");
        ok = false;
        continue;
      }
      const std::int64_t start = solved->Get(p.interval())->start();
      if (end == 0) {
        a.key_pose[0] = int(k);
        continue;
      }
      a.keys.push_back(end);
      a.key_pose.push_back(int(k));
      a.span_start.push_back(start < end ? start : end);
      a.rate.push_back(p.rate());
    }
  }
  if (!ok) return report(false);

  // Two paths for avoidance's order and trial checks, keyed on one test: whether the package marks a
  // view group (layout_avoid.h, FrameReach). Without one, trunk's text: a scene with no camera must
  // not be able to tell this head landed (trunk's order check follows a framed read only to below
  // its frame, its trial check to all of the target's ancestors). With one, the frame-aware walk
  // and the camera's refusal (SinkReach's closure).
  const bool viewed = pkg.composition()->view_group() < count;
  if (!viewed)
  // What each choice reads: the node's subtree and each obstacle's, with what they reach. None may
  // reach an avoiding node placed later (or one in its own subtree), and no obstacle may reach the
  // node, whose origin is on trial while it is chosen.
  {
    std::optional<eval::NodeReach> reach = eval::NodeReach::of(pkg, d);
    if (!reach) return report(false);
    const auto chain_text = [&](const std::vector<std::uint32_t>& chain) {
      std::string s;
      for (std::size_t k = 0; k < chain.size(); ++k) s += (k ? " -> " : "") + named(pkg, chain[k]);
      return s;
    };
    for (const Avoider& a : avoiders) {
      std::vector<std::uint32_t> own = subtree(children, a.node);
      std::vector<std::uint32_t> from = own;
      for (const std::uint32_t o : a.obstacles)
        for (const std::uint32_t m : subtree(children, o)) from.push_back(m);
      std::set<std::uint32_t> deps(from.begin(), from.end());
      for (const std::uint32_t n : from)
        if (auto r = reach->reached(n, d)) deps.insert(r->begin(), r->end());
      const auto chains = reach->chains(from);
      for (const std::uint32_t b : deps)
        if (rank[b] > rank[a.node]) {
          at(d, pkg, ir::code("BAKE_INPUT_UNAVAILABLE"), a.node,
             named(pkg, a.node) + ": what its avoidance reads reaches " + named(pkg, b) +
                 ", which avoidance places later (in node order): " + chain_text(chains.to(b)) +
                 ". Declare that one first, or take it out of what this one reads");
          ok = false;
        }
      for (const std::uint32_t o : a.obstacles) {
        const std::vector<std::uint32_t> sub = subtree(children, o);
        const auto from_o = reach->chains(sub);
        if (const std::vector<std::uint32_t> c = from_o.to(a.node); !c.empty()) {
          at(d, pkg, ir::code("BAKE_INPUT_UNAVAILABLE"), a.node,
             named(pkg, a.node) + ": its obstacle " + named(pkg, o) +
                 " reaches the node itself, whose place is what is being chosen: " + chain_text(c) +
                 ". Take it out of avoid=, or make it independent of this node");
          ok = false;
        }
      }
    }
  }
  if (!ok) return report(false);
  if (viewed)
  // What each choice reads: the node's subtree and each obstacle's, with what they reach, each in
  // the frame it is measured in (SinkReach): below the camera's view group, nothing above the group
  // places it, so a camera that follows the node (its transform reads the node framed on the group)
  // is not in what an obstacle there reads. NodeReach::of checks the package's reads first.
  {
    if (!eval::NodeReach::of(pkg, d)) return report(false);
    const FrameReach sinks(pkg);
    const auto chain_text = [&](const std::vector<std::uint32_t>& chain) {
      std::string s;
      for (std::size_t k = 0; k < chain.size(); ++k) s += (k ? " -> " : "") + named(pkg, chain[k]);
      return s;
    };
    // A sink whose closure leaves the group (under it) or reads the camera (outside it) is refused
    // by name: its box or footprint could follow the camera.
    const SinkReach closures(pkg);
    const auto stroke_fact = [&](const SinkReach::CameraRead& c, std::uint32_t node) {
      return c.stroke_scale && closures.under(node)
                 ? std::string(" The camera's zoom already reaches every stroke below the group through the inherited "
                               "stroke_scale.")
                 : std::string();
    };
    for (const Avoider& a : avoiders) {
      std::optional<SinkReach::CameraRead> c = closures.camera_read(closures.closure(closures.subtree(a.node)));
      if (!c && closures.under(a.node)) c = closures.inherited_read();  // its obstacles share the group's chain
      if (c) {
        at(d, pkg, ir::code("LAYOUT_UNSUPPORTED"), a.node,
           named(pkg, a.node) + ": its box reads " + c->clause + ", so its choice could follow the camera." +
               stroke_fact(*c, a.node) + " Drop its avoid and the re-choice poses on it");
        ok = false;
      }
      for (const std::uint32_t o : a.obstacles)
        if (const auto c = closures.camera_read(closures.closure(closures.subtree(o)))) {
          at(d, pkg, ir::code("LAYOUT_UNSUPPORTED"), a.node,
             named(pkg, a.node) + ": its obstacle " + named(pkg, o) + "'s footprint reads " + c->clause +
                 ", so the choice could follow the camera." + stroke_fact(*c, o) + " Drop " + named(pkg, o) +
                 " from its obstacles");
          ok = false;
        }
    }
    if (!ok) return report(false);
    // None may reach an avoiding node placed later (or one in its own subtree), and no obstacle may
    // reach the node, whose origin is on trial while it is chosen.
    for (const Avoider& a : avoiders) {
      std::vector<std::uint32_t> from = subtree(children, a.node);
      for (const std::uint32_t o : a.obstacles)
        for (const std::uint32_t m : subtree(children, o)) from.push_back(m);
      const FrameReach::Reached reached = sinks.reach(from);
      std::vector<std::uint32_t> later;
      for (const auto& [b, visit] : reached.value)
        if (rank[b] > rank[a.node]) later.push_back(b);
      std::sort(later.begin(), later.end());
      for (const std::uint32_t b : later) {
        at(d, pkg, ir::code("BAKE_INPUT_UNAVAILABLE"), a.node,
           named(pkg, a.node) + ": what its avoidance reads reaches " + named(pkg, b) +
               ", which avoidance places later (in node order): " + chain_text(reached.chain(b)) +
               ". Declare that one first, or take it out of what this one reads");
        ok = false;
      }
      for (const std::uint32_t o : a.obstacles) {
        const FrameReach::Reached from_o = sinks.reach(subtree(children, o));
        if (const std::vector<std::uint32_t> c = from_o.chain(a.node); !c.empty()) {
          at(d, pkg, ir::code("BAKE_INPUT_UNAVAILABLE"), a.node,
             named(pkg, a.node) + ": its obstacle " + named(pkg, o) +
                 " reaches the node itself, whose place is what is being chosen: " + chain_text(c) +
                 ". Take it out of avoid=, or make it independent of this node");
          ok = false;
        }
      }
    }
  }
  if (!ok) return report(false);

  // The extent each avoiding node's boxes take, measured as an item's.
  std::optional<eval::Graph> graph_store;
  const std::function<const eval::Graph&()> graph = [&]() -> const eval::Graph& {
    if (!graph_store)
      graph_store = eval::package_graph(
          pkg, {[&](std::uint32_t r) { return build.resource(r); }, std::uint32_t(build.resource_count())});
    return *graph_store;
  };
  // A re-choice's rate is evaluated (a travel's progress) with no scene to read (a bake does not
  // evaluate reads yet, C3 V1 M4): one that reads another node is refused by name before any choice.
  for (const Avoider& a : avoiders)
    for (std::size_t k = 1; k < a.keys.size(); ++k) {
      if (!(a.span_start[k] < a.keys[k]) || a.rate[k] == lp::kLinear) continue;
      const std::uint32_t out[1] = {a.rate[k]};
      if (const std::optional<std::string> read = read_reached(pkg, graph(), out)) {
        std::string pose = "Composition.layout_poses[" + std::to_string(a.key_pose[k]) + "]";
        if (const S::Provenance* p = poses->Get(std::uint32_t(a.key_pose[k]))->provenance(); p && p->file())
          pose += " (" + p->file()->str() + ":" + std::to_string(p->line()) + ")";
        at(d, pkg, ir::code("LAYOUT_UNSUPPORTED"), a.node,
           named(pkg, a.node) + ": the rate of its re-choice pose " + pose + " reads " + *read +
               ", and the layout does not evaluate a read of another node yet: write that pose's rate "
               "without reading another node");
        ok = false;
      }
    }
  if (!ok) return report(false);
  {
    Items items(build, graph);
    for (Avoider& a : avoiders) {
      std::optional<Extent> e = items.measure(a.node, d);
      if (!e) return report(false);
      a.extent = *e;
    }
  }
  const eval::FrameGrid grid(pkg.frame_rate()->num(), pkg.frame_rate()->den());
  std::int64_t scene_end = 0;
  if (const auto* timing = pkg.composition()->timing(); timing && solved && timing->root() < solved->size())
    scene_end = solved->Get(timing->root())->end();

  // The package built so far, closed, and the range evaluator on it.
  const auto t_close = Clock::now();
  std::optional<ir::BuiltPackage> so_far = build.closed_so_far(d);
  if (!so_far) return report(false);
  std::optional<ir::Container> container = ir::parse_container(so_far->file, ir::Verify::Structure, d);
  if (!container) return report(false);
  container->verified = ir::Verify::Full;  // its hashes were computed from these bytes just now
  std::optional<eval::RangeEvaluator> range = eval::RangeEvaluator::create(*container, d);
  g_last.close_ns = since(t_close);
  g_last.evaluator = true;
  if (!range) return report(false);

  Pass pass(pkg, grid, *range, graph, d);
  for (std::size_t r = 0; r < avoiders.size(); ++r) {
    Avoider& a = avoiders[r];
    if (!pass.choose(a, scene_end)) return report(false);
    ++g_last.nodes;
    if (r + 1 == avoiders.size()) break;
    std::vector<eval::PlacedPose> placed;
    for (const lp::Slot& s : a.slots) placed.push_back({s.frame, {s.x, s.y}});
    std::vector<eval::PlacedTravel> moving;
    for (const lp::Travel& t : a.travels) moving.push_back({t.start, t.end, t.until, {t.from[0], t.from[1]}, {t.to[0], t.to[1]}, t.rate});
    const auto t_place = Clock::now();
    const bool placed_ok = range->place(a.node, placed, d, moving);
    g_last.place_ns += since(t_place);
    ++g_last.places;
    if (!placed_ok) return report(false);
  }

  g_last.scenes = range->work().scenes;

  // Warnings of re-choice spans that show nothing of their own.
  for (const Avoider& a : avoiders)
    for (std::size_t k = 1; k < a.keys.size(); ++k) {
      if (!(a.span_start[k] < a.keys[k])) continue;
      const bool moves = a.candidates[a.choice[k]] != a.candidates[a.choice[k - 1]];
      const bool governs = std::any_of(a.travels.begin(), a.travels.end(),
                                       [&](const lp::Travel& t) { return t.end == a.keys[k]; });
      if (moves && governs) continue;
      at(d, pkg, moves ? ir::code("LAYOUT_SPAN_ABSORBED") : ir::code("LAYOUT_SPAN_MOVES_NOTHING"), a.node,
         named(pkg, a.node) + ": its re-choice pose Composition.layout_poses[" + std::to_string(a.key_pose[k]) +
             "] declares a span, frames " + std::to_string(a.span_start[k]) + " to " + std::to_string(a.keys[k]) +
             (moves ? ", and a span of a later re-choice that ends later governs it over all of it, so it shows "
                      "nothing of its own"
                    : ", and the build chose there the candidate it already stood at, so nothing travels over it"));
    }

  // The rows, after the pass's last read of the package's view.
  std::vector<std::unique_ptr<S::LayoutBoxT>> boxes;
  std::vector<std::unique_ptr<S::LayoutTravelT>> travels;
  for (const Avoider& a : avoiders) {
    const Extent& e = a.extent;
    for (const lp::Slot& s : a.slots) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = a.node;
      box->frame = s.frame;
      const double x0 = s.x - e.ox, top = s.y + e.oy;
      box->min = std::make_unique<S::Vec2>(x0, top - e.h);
      box->max = std::make_unique<S::Vec2>(x0 + e.w, top);
      box->origin = std::make_unique<S::Vec2>(s.x, s.y);
      box->baseline = e.baseline ? s.y : top - e.h;
      if (e.baseline && *e.baseline != e.oy) box->baseline = top - *e.baseline;
      boxes.push_back(std::move(box));
    }
    for (const lp::Travel& t : a.travels) {
      auto row = std::make_unique<S::LayoutTravelT>();
      row->node = a.node;
      row->start = t.start;
      row->end = t.end;
      row->until = t.until;
      row->from = std::make_unique<S::Vec2>(t.from[0], t.from[1]);
      row->to = std::make_unique<S::Vec2>(t.to[0], t.to[1]);
      row->rate = t.rate;
      travels.push_back(std::move(row));
    }
  }
  range.reset();
  S::ScenePackageT& object = build.object();
  if (!object.baked) object.baked = std::make_unique<S::BakedT>();
  for (auto& b : boxes) object.baked->layout.push_back(std::move(b));
  std::stable_sort(object.baked->layout.begin(), object.baked->layout.end(), [](const auto& x, const auto& y) {
    return x->node != y->node ? x->node < y->node : x->frame < y->frame;
  });
  for (auto& t : travels) object.baked->layout_travel.push_back(std::move(t));
  std::stable_sort(object.baked->layout_travel.begin(), object.baked->layout_travel.end(),
                   [](const auto& x, const auto& y) { return x->node != y->node ? x->node < y->node : x->start < y->start; });
  return report(true);
}

}  // namespace palladion::daemon::jobs::layout
