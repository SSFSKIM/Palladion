// N1's presence row (program.h, Varies' presence): at open, per frame, the steps of ever() that something present at
// the frame needs. In order:
//
// 1. When each node's own Visible can be nonzero, in Flicks. A Visible step that cannot vary keeps the resident value. One
//    that is a function of time alone (no read, no time of its own in its base) holds its value between two of its track's
//    clip bounds wherever no clip runs that can change it (varies.cpp's classes, and a Tween between two equal constants,
//    whose value is its `from`: properties.cpp tween_value), so it is evaluated once per such piece, through the
//    evaluator's own step, a step clip that copies its samples cut where they change; a piece some other clip runs over
//    shows. One with no track whose base value reads, or reads time, is enclosed piece by piece over
//    intervals; one that reads time is cut further where that leaves it open.
//    Any other Visible step shows at every instant.
// 2. Present: the node's own Visible and every ancestor's can be nonzero. That is the evaluator's inherited visibility
//    (scene.cpp's paint step), so where a node is not present it is hidden, at every instant of every frame not present.
// 3. What a frame reads directly: every step of the lights, the cutters, the camera, a shader and its values, the view group
//    and its ancestors, and the fill colour of the node that gives the background, at every frame; of all else that is not a
//    Screen 2D node outside cards (what stands in space, and cards), its paint step's visibility at every frame and every
//    other step where it is present: the 3D scene is gathered from what shows as the frame opens; of a Screen 2D node, what the
//    paint walk reads where it is present (its Visible, its paint step's visibility, its LayerOpacity, the opacity of one
//    that fades as one picture, and its ZIndex, PaintRank and Order, these three where a node that may be ordered by it is
//    too), and, for one that draws, every step where it is present. Where a node is not present the walk takes it as
//    hidden without reading its visibility (the walk's epochs skip an outermost one, and a nested one is asked of
//    present()), and places no mover that is not. Nothing of a Source is read so: the pictures that show it lead to it.
// 4. Closed under what a step reads (its live reads, the read graph's waits, and what varies.cpp's step_varies follows:
//    a node's own properties, its parent's transform or paint, the visibility of the parents of the nodes it may be
//    ordered by, its own transform for its geometry), so a step needed at a frame finds everything it reads up to date
//    there. And what the writer reads with it: a picture that shades a form shows the lit shapes in it by their Gradient steps,
//    for which its Content step can't wait, since they may wait for it (reads.cpp).
// 5. When each part of the 3D objects can change (Parts3, D21): the changes of every step that its objects' records are
//    computed from, by the same following. Where those are too many to be worth it, or presence is off, the part is one
//    that every frame writes.
// 6. What a frame's opening needs (Varies::opening_steps), by the same following from what is read there
//    (eval::read_at_opening), and when that changes.
// 7. Epochs: maximal runs of frames needing the same steps, consecutive epochs never equal.
//
// The Visible of a node with time of its own is worked out so in that time, and shows in the frames that show such an
// instant of it (own_times.h).
//
// Where a step's reads cannot be followed (a read N1 has no rule for, one of a step not yet reached), presence is off:
// every step is needed at every frame, as before it.
#include "palladion/eval/wide_selection.h"
#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <queue>
#include <string>

#include "palladion/eval/expr_program.h"
#include "program.h"

namespace palladion::scene::detail {

namespace {

using Kind = EvalStep::Kind;
using P = S::PropertyId;
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
/// Half-open spans [a, b), ascending, disjoint and apart (two that touch are one); kMin and kMax unbounded.
using Spans = Varies::Frames;

/// Appends [a, b) to spans ending no later than it starts.
void push(Spans& s, std::int64_t a, std::int64_t b) {
  if (a >= b) return;
  if (!s.empty() && a <= s.back().second) {
    s.back().second = std::max(s.back().second, b);
    return;
  }
  s.emplace_back(a, b);
}

Spans meet(const Spans& x, const Spans& y) {
  Spans out;
  for (std::size_t i = 0, j = 0; i < x.size() && j < y.size();) {
    push(out, std::max(x[i].first, y[j].first), std::min(x[i].second, y[j].second));
    if (x[i].second < y[j].second)
      ++i;
    else
      ++j;
  }
  return out;
}

bool covers(const Spans& big, const Spans& small) {
  std::size_t i = 0;
  for (const auto& [a, b] : small) {
    while (i < big.size() && big[i].second <= a) ++i;
    if (i == big.size() || big[i].first > a || big[i].second < b) return false;
  }
  return true;
}

/// into = into joined with add; whether it grew.
bool join(Spans& into, const Spans& add) {
  if (add.empty() || covers(into, add)) return false;
  Spans out;
  out.reserve(into.size() + add.size());
  std::size_t i = 0, j = 0;
  while (i < into.size() || j < add.size()) {
    const bool left = j == add.size() || (i < into.size() && into[i].first <= add[j].first);
    const auto& s = left ? into[i++] : add[j++];
    push(out, s.first, s.second);
  }
  into = std::move(out);
  return true;
}

/// The frames at some instant of which a span of `t` (Flicks) lies: frame f's instants are
/// [frame_start(f), frame_start(f + 1)), and every shutter step's instant is one of them.
Spans frames_of(const Spans& t, const eval::FrameGrid& grid) {
  Spans out;
  for (const auto& [a, b] : t) push(out, a == kMin ? kMin : grid.frame_at(a), b == kMax ? kMax : grid.frame_at(b - 1) + 1);
  return out;
}

/// A Tween between two equal constants: from + (to - from) * r is `from` at every instant of its run (r is its linear
/// progress there, finite; properties.cpp tween_value, any property but Rotation, which it blends and normalizes).
bool constant_tween(const eval::ClipEval& c, const eval::TrackEval& tr) {
  if (eval::is_turn(tr.property) || c.kind != S::ClipContent::Tween || c.from_current || c.reads || c.rate ||
      c.from.program || c.to.program)
    return false;
  const std::uint32_t dims = tr.components;
  for (std::uint32_t j = 0; j < dims && j < c.from.values.size(); ++j)
    if (std::bit_cast<std::uint64_t>(c.from.values[j]) != std::bit_cast<std::uint64_t>(c.to.values[j])) return false;
  return true;
}

}  // namespace

void Varies::index_presence(const EvaluatedScene& resident, Parts3* parts, bool in_space) {
  one_epoch();
  if (parts) {
    parts->changes.clear();
    for (Parts3::Part& p : parts->parts) p.always = every_step_;
  }
  // Until they are known below: a part with a node that varies.
  const auto unknown = [&] {
    if (parts)
      for (Parts3::Part& p : parts->parts)
        for (std::uint32_t x = p.begin; x < p.end; ++x) p.always |= std::ranges::any_of(e_.nodes[parts->nodes[x]].marks, [&](std::uint32_t m) {
            for (std::int32_t up = std::int32_t(e_.marks[m].node); up >= 0; up = e_.nodes[std::size_t(up)].parent)
              if (node_varies(std::uint32_t(up))) return true;
            return false;
          }) || node_varies(parts->nodes[x]) || (e_.nodes[parts->nodes[x]].copied >= 0 && node_varies(std::uint32_t(e_.nodes[parts->nodes[x]].copied)));
  };
  auto off = [&](std::string why) {
    presence_off_ = std::move(why);
    unknown();
  };
  if (every_step_) return off("every step varies (OpenOptions::every_step_varies)");
  if (ever_.empty()) return off("nothing varies");
  for (std::uint32_t s : ever_)
    for (std::uint32_t r : e_.order[s].reads) {
      if (r >= reads_.size() || (reads_[r].always && !reads_[r].followed)) return off("read " + std::to_string(r) + " has no rule in N1 (D3)");
      for (std::uint32_t d : reads_[r].steps)
        if (d >= s) return off("read " + std::to_string(r) + " is of a step not yet reached");
    }
  const std::size_t count = e_.nodes.size(), K = eval::kPropertyCount;
  const Spans all{{kMin, kMax}};

  // The steps of each node, and each step's slot in ever_.
  std::vector<std::int32_t> prop_step(count * K, -1), transform_step(count, -1), paint_step(count, -1),
      geometry_step(count, -1);
  for (std::uint32_t s = 0; s < e_.order.size(); ++s) {
    const EvalStep& step = e_.order[s];
    switch (step.kind) {
      case Kind::Property: prop_step[std::size_t(step.node) * K + std::size_t(step.property)] = std::int32_t(s); break;
      case Kind::Transform: transform_step[step.node] = std::int32_t(s); break;
      case Kind::Paint: paint_step[step.node] = std::int32_t(s); break;
      case Kind::Geometry: geometry_step[step.node] = std::int32_t(s); break;
      case Kind::Gradient:
      case Kind::Content: break;  // the read graph's waits alone lead to them
    }
  }
  std::vector<std::int32_t> slot_of(e_.order.size(), -1);
  for (std::uint32_t j = 0; j < ever_.size(); ++j) slot_of[ever_[j]] = std::int32_t(j);

  // 1. Each node's own Visible, in Flicks of the time it has of its own.
  std::vector<Spans> vis(count);
  // A property step alone at an instant of its node's time, in a scene that owns the node.
  const auto run_alone = [&](const Scene& view, std::size_t s, std::int64_t at) {
    if (times_.none()) return e_.run_step(view, s, at, {});
    e_.run_step_at(view.seen_from(e_.domain_of[e_.order[s].node]), s, at, {}, nullptr);
  };
  std::vector<std::uint32_t> pieces;  // the nodes evaluated piece by piece
  std::vector<Spans> unsure(count);
  std::vector<std::uint32_t> reading;  // the nodes whose Visible is an expression: enclosed piece by piece
  for (std::uint32_t n = 0; n < count; ++n) {
    const std::size_t v = std::size_t(n) * K + std::size_t(P::Visible);
    const std::int32_t vs = prop_step[v];
    if (vs < 0 || !ever_flag_[std::size_t(vs)]) {
      if (resident.nodes[n][P::Visible][0] != 0) vis[n] = all;
      continue;
    }
    const eval::NodePrep& p = e_.nodes[n];
    const std::int32_t t = p.track[std::size_t(P::Visible)];
    if ((t < 0 && p.base[std::size_t(P::Visible)].program) || (!e_.order[std::size_t(vs)].reads.empty() && !base_time_[v])) {
      reading.push_back(n);
      continue;
    }
    if (t < 0 || base_time_[v] || p.base[std::size_t(P::Visible)].time || p.base[std::size_t(P::Visible)].reads) {
      vis[n] = all;  // not a function of time alone that N1 reads here: shown
      continue;
    }
    const eval::TrackEval& tr = e_.tracks[std::size_t(t)];
    const Track& own = tracks_[std::size_t(t)];
    std::vector<std::pair<std::int64_t, std::int64_t>> runs;
    for (std::size_t c = 0; c < tr.clips.size(); ++c) {
      const eval::ClipEval& ce = tr.clips[c];
      if (ce.start < ce.end && !(c < own.constant.size() && own.constant[c]) && !constant_tween(ce, tr) &&
          !own.copied[c])
        runs.emplace_back(ce.start, ce.end);
    }
    std::sort(runs.begin(), runs.end());
    for (const auto& [a, b] : runs) push(unsure[n], a, b);
    pieces.push_back(n);
  }
  if (!pieces.empty()) {
    // A scene owning those nodes over the resident scene, in which their Visible steps run alone.
    std::vector<std::int32_t> place(count, -1);
    EvaluatedScene own;
    e_.shell_of(resident, own);
    for (std::uint32_t n : pieces) {
      place[n] = std::int32_t(own.nodes.size());
      own.nodes.push_back(resident.nodes[n]);
    }
    const Scene view(own, std::span<const eval::EvaluatedNode>(resident.nodes), std::span<const std::int32_t>(place));
    for (std::uint32_t n : pieces) {
      const std::size_t vs = std::size_t(prop_step[std::size_t(n) * K + std::size_t(P::Visible)]);
      const std::vector<std::int64_t> bounds = cuts_of(tracks_[std::size_t(e_.nodes[n].track[std::size_t(P::Visible)])]);
      const Spans& u = unsure[n];
      std::size_t k = 0;
      for (std::size_t i = 0; i <= bounds.size(); ++i) {
        // Piece i: [bounds[i - 1], bounds[i]), unbounded at either end; a clip's span is half-open, a clip that ended
        // holds its end value, so the value at the piece's first instant is its value throughout.
        const std::int64_t lo = i == 0 ? kMin : bounds[i - 1], hi = i == bounds.size() ? kMax : bounds[i];
        while (k < u.size() && u[k].second <= lo) ++k;
        bool shows = k < u.size() && u[k].first <= lo;  // a clip that can change it runs over the piece
        if (!shows) {
          const std::int64_t at = i > 0 ? lo : bounds.empty() ? resident.time : bounds[0] - 1;
          run_alone(view, vs, at);
          shows = view.node(n)[P::Visible][0] != 0;
        }
        if (shows) push(vis[n], lo, hi);
      }
    }
  }

  // A Visible step that reads (the SDK's presence tracker and predicate, python/palladion/timeline/presence.py
  // presence_target), or is an expression of time, is enclosed piece by piece: its base value's program (it has no track
  // of its own) over intervals (expr_program.h's Box: an enclosure of every value an instant in it takes), each read it
  // takes enclosed in turn. A property whose step cannot vary reads its resident value; one that is a function of time
  // alone, its value on the piece (the pieces are cut at the clip bounds of every such property reached, and one that a
  // clip which can change it runs over is not known); one with no track whose base value reads or reads time, its program
  // over the piece likewise; anything else (another channel, a tracked property that reads, a rotation), every value
  // and NaN. Hidden over a piece where 0 is all its Visible can be. Where an expression of time can be more,
  // the piece is halved between frames, level by level, for as long as `kLooks` enclosures last.
  if (!reading.empty()) {
    constexpr double kInf = std::numeric_limits<double>::infinity();
    const eval::Interval anything{-kInf, kInf, true, true};
    const std::size_t reads_count = e_.read_entries.size();
    enum class Source : char { Unknown, Constant, Pieces, Program };
    std::vector<Source> source(reads_count, Source::Unknown);
    std::vector<char> elsewhen(reads_count, 0);  // taken by a node that finds what it reads at another time than its own
    if (!times_.none())
      for (const EvalStep& step : e_.order)
        for (std::uint32_t r : step.reads)
          if (r < reads_count && !eval::TimeDomains::holds(e_, e_.domain_of[e_.read_entries[r].node], e_.domain_of[step.node]))
            elsewhen[r] = 1;
    for (std::uint32_t r = 0; r < reads_count; ++r) {
      if (elsewhen[r]) continue;
      const EvalImpl::ReadEntry& re = e_.read_entries[r];
      if (re.channel != S::ReadChannel::Property || re.captured || re.node >= count) continue;
      const std::size_t k = std::size_t(re.node) * K + std::size_t(re.property);
      const std::int32_t st = prop_step[k];
      const eval::NodePrep& q = e_.nodes[re.node];
      const eval::ValueSource& base = q.base[std::size_t(re.property)];
      const std::int32_t t = q.track[std::size_t(re.property)];
      if (st < 0 || !ever_flag_[std::size_t(st)])
        source[r] = Source::Constant;
      else if (eval::is_turn(re.property))
        continue;  // normalized by its step (scene.cpp run_step): not enclosed here
      else if (e_.order[std::size_t(st)].reads.empty() && !base_time_[k] && !base.time && !base.reads && t >= 0)
        source[r] = Source::Pieces;
      else if (t < 0 && base.program)
        source[r] = Source::Program;
    }
    auto step_reads = [&](std::uint32_t r) -> const std::vector<std::uint32_t>& {
      const EvalImpl::ReadEntry& re = e_.read_entries[r];
      return e_.order[std::size_t(prop_step[std::size_t(re.node) * K + std::size_t(re.property)])].reads;
    };
    // The clips of a tracked source that can change it, per track.
    std::vector<std::int8_t> unsure_made(e_.tracks.size(), 0);
    std::vector<Spans> track_unsure(e_.tracks.size());
    auto unsure_of = [&](std::int32_t t) -> const Spans& {
      if (!unsure_made[std::size_t(t)]) {
        unsure_made[std::size_t(t)] = 1;
        const eval::TrackEval& tr = e_.tracks[std::size_t(t)];
        const Track& own = tracks_[std::size_t(t)];
        std::vector<std::pair<std::int64_t, std::int64_t>> runs;
        for (std::size_t c = 0; c < tr.clips.size(); ++c) {
          const eval::ClipEval& ce = tr.clips[c];
          if (ce.start < ce.end && !(c < own.constant.size() && own.constant[c]) && !constant_tween(ce, tr) &&
          !own.copied[c])
            runs.emplace_back(ce.start, ce.end);
        }
        std::sort(runs.begin(), runs.end());
        for (const auto& [a, b] : runs) push(track_unsure[std::size_t(t)], a, b);
      }
      return track_unsure[std::size_t(t)];
    };
    // A scene owning every tracked source's node, in which their steps run alone.
    std::vector<std::int32_t> place(count, -1);
    EvaluatedScene own;
    e_.shell_of(resident, own);
    std::vector<char> seen(reads_count, 0);
    std::vector<std::uint32_t> todo;
    for (std::uint32_t n : reading)
      for (std::uint32_t r : e_.order[std::size_t(prop_step[std::size_t(n) * K + std::size_t(P::Visible)])].reads)
        if (r < reads_count && !seen[r]) seen[r] = 1, todo.push_back(r);
    for (std::size_t k = 0; k < todo.size(); ++k) {
      const std::uint32_t r = todo[k], m = e_.read_entries[r].node;
      if (source[r] == Source::Pieces && place[m] < 0) {
        place[m] = std::int32_t(own.nodes.size());
        own.nodes.push_back(resident.nodes[m]);
      }
      if (source[r] == Source::Program)
        for (std::uint32_t r2 : step_reads(r))
          if (r2 < reads_count && !seen[r2]) seen[r2] = 1, todo.push_back(r2);
    }
    const Scene view(own, std::span<const eval::EvaluatedNode>(resident.nodes), std::span<const std::int32_t>(place));
    std::vector<eval::Interval> value(reads_count, anything);
    std::vector<char> known(reads_count, 0);
    std::vector<std::uint32_t> touched;
    std::vector<std::int64_t> cuts;
    // The cuts a read's enclosure needs: every tracked source's clip bounds it reaches.
    std::vector<char> cut_seen(reads_count, 0);
    std::vector<std::uint32_t> cut_touched;
    auto add_cuts = [&](auto&& self, std::uint32_t r) -> void {
      if (r >= reads_count || cut_seen[r]) return;
      cut_seen[r] = 1;
      cut_touched.push_back(r);
      const EvalImpl::ReadEntry& re = e_.read_entries[r];
      if (source[r] == Source::Pieces) {
        const std::vector<std::int64_t> b = cuts_of(tracks_[std::size_t(e_.nodes[re.node].track[std::size_t(re.property)])]);
        cuts.insert(cuts.end(), b.begin(), b.end());
      } else if (source[r] == Source::Program) {
        for (std::uint32_t r2 : step_reads(r)) self(self, r2);
      }
    };
    auto enclose = [&](auto&& self, std::uint32_t r, std::int64_t a, std::int64_t b) -> void {
      if (r >= reads_count || known[r]) return;
      known[r] = 1;
      touched.push_back(r);
      const EvalImpl::ReadEntry& re = e_.read_entries[r];
      const std::size_t k = std::size_t(re.node) * K + std::size_t(re.property);
      switch (source[r]) {
        case Source::Constant: value[r] = eval::Interval::point(resident.nodes[re.node][re.property][re.component]); break;
        case Source::Pieces: {
          const std::int32_t t = e_.nodes[re.node].track[std::size_t(re.property)];
          const Spans& u = unsure_of(t);
          const auto x = std::upper_bound(u.begin(), u.end(), a, [](std::int64_t v, const auto& g) { return v < g.second; });
          if (x != u.end() && x->first < b) {
            value[r] = anything;  // a clip that can change it runs over the piece
            break;
          }
          const std::int64_t at = a != kMin ? a : b != kMax ? b - 1 : resident.time;
          run_alone(view, std::size_t(prop_step[k]), at);
          value[r] = eval::Interval::point(view.node(re.node)[re.property][re.component]);
          break;
        }
        case Source::Program: {
          for (std::uint32_t r2 : step_reads(r)) self(self, r2, a, b);
          const eval::Box box{eval::Interval::of(eval::FrameGrid::seconds(a), eval::FrameGrid::seconds(b)), {}, value};
          std::array<eval::Interval, 4> out{};
          const auto& program = *e_.nodes[re.node].base[std::size_t(re.property)].program;
          if (program.output_count() > out.size() || re.component >= program.output_count()) {
            value[r] = anything;
            break;
          }
          program.evaluate(box, std::span<eval::Interval>(out.data(), program.output_count()));
          value[r] = out[re.component];
          break;
        }
        case Source::Unknown: value[r] = anything; break;
      }
    };
    for (std::uint32_t n : reading) {
      const eval::NodePrep& p = e_.nodes[n];
      const eval::ValueSource& base = p.base[std::size_t(P::Visible)];
      if (p.track[std::size_t(P::Visible)] >= 0 || !base.program || base.program->output_count() != 1) {
        vis[n] = all;  // a track of its own over a value that reads: not enclosed here
        continue;
      }
      const std::vector<std::uint32_t>& own_reads =
          e_.order[std::size_t(prop_step[std::size_t(n) * K + std::size_t(P::Visible)])].reads;
      cuts.clear();
      for (std::uint32_t r : own_reads) add_cuts(add_cuts, r);
      for (std::uint32_t r : cut_touched) cut_seen[r] = 0;
      cut_touched.clear();
      std::sort(cuts.begin(), cuts.end());
      cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
      const bool timed = base_time_[std::size_t(n) * K + std::size_t(P::Visible)] != 0;
      if (timed) {  // what lies outside the scene is not worth a look
        const std::int64_t last = e_.grid.frame_start(e_.duration);
        for (const std::int64_t at : {std::int64_t(0), last}) cuts.insert(std::lower_bound(cuts.begin(), cuts.end(), at), at);
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
      }
      if (cuts.empty() || cuts.front() != kMin) cuts.insert(cuts.begin(), kMin);
      if (cuts.back() != kMax) cuts.push_back(kMax);
      const auto shows = [&](std::int64_t a, std::int64_t b) {
        for (std::uint32_t r : touched) known[r] = 0, value[r] = anything;
        touched.clear();
        for (std::uint32_t r : own_reads) enclose(enclose, r, a, b);
        const eval::Box box{eval::Interval::of(eval::FrameGrid::seconds(a), eval::FrameGrid::seconds(b)), {}, value};
        eval::Interval x;
        base.program->evaluate(box, std::span<eval::Interval>(&x, 1));
        return x.may_be_nan || (!x.empty() && !(x.lo == 0 && x.hi == 0));
      };
      constexpr std::size_t kLooks = 256;
      std::size_t looks = 0;
      Spans level, next, shown;
      for (std::size_t i = 0; i + 1 < cuts.size(); ++i) level.emplace_back(cuts[i], cuts[i + 1]);
      for (; !level.empty(); std::swap(level, next)) {
        next.clear();
        const bool halve = timed && (looks += level.size()) + 2 * level.size() <= kLooks;
        for (const auto& [a, b] : level) {
          if (!shows(a, b)) continue;
          const std::int64_t middle = a == kMin || b == kMax
                                          ? a
                                          : e_.grid.frame_start((e_.grid.frame_at(a) + e_.grid.frame_at(b - 1) + 1) / 2);
          if (halve && a < middle && middle < b) next.emplace_back(a, middle), next.emplace_back(middle, b);
          else shown.emplace_back(a, b);
        }
      }
      std::sort(shown.begin(), shown.end());
      for (const auto& [a, b] : shown) push(vis[n], a, b);
      for (std::uint32_t r : touched) known[r] = 0, value[r] = anything;
      touched.clear();
    }
  }

  for (std::uint32_t n = 0; n < count && !times_.none(); ++n)
    if (e_.domain_of[n] != 0) vis[n] = times_.when(e_.domain_of[n], vis[n]);

  // 2. Present, top down, and in frames.
  present_.assign(count, {});
  std::vector<Spans> pres(count);
  std::vector<std::uint32_t> todo(e_.roots.begin(), e_.roots.end());
  for (std::uint32_t r : todo) pres[r] = vis[r];
  for (std::size_t k = 0; k < todo.size(); ++k) {
    const std::uint32_t n = todo[k];
    present_[n] = frames_of(pres[n], e_.grid);
    for (std::uint32_t c : e_.nodes[n].children) {
      pres[c] = meet(vis[c], pres[n]);
      todo.push_back(c);
    }
  }

  placed_.clear();
  if (!e_.ordered.empty() || e_.planes) placed_ = present_;
  for (const eval::Ordered& o : e_.ordered)
    for (std::uint32_t by : o.reach) join(placed_[by], present_[o.node]);
  if (e_.planes)  // and a ground's, with all that it is painted within, by what lies and stands on it
    for (const eval::LayerPrep& l : e_.layers) {
      std::vector<std::int32_t> grounds;
      const auto add = [&](const eval::LayerPrep& x) {
        for (const auto& e : x.entries)
          if (e.on >= 0 && std::ranges::find(grounds, e.on) == grounds.end()) grounds.push_back(e.on);
      };
      add(l);
      for (std::size_t k = 0; k < grounds.size(); ++k) {
        const eval::LayerPrep& g = e_.layers[std::size_t(grounds[k])];
        for (std::int32_t m = std::int32_t(g.node); m >= 0; m = e_.nodes[std::size_t(m)].parent) join(placed_[std::size_t(m)], present_[l.node]);
        add(g);
      }
    }

  // 3. What a frame reads directly. A paint step writes its node's visibility, which the walk and a child's paint step
  // read, and its opacity and stroke scale, which only what the node draws reads (its own draws and, inherited, its
  // subtree's): its need is two items, the visibility's (the slot's own) and the opacity's (`opacity_of`), so a group
  // whose children are hidden under it runs its paint step for its visibility alone, not the Opacity or StrokeScale
  // steps it would read for the rest. The step runs where either is needed.
  std::vector<char> above(count, 0);
  if (e_.view_group != eval::kWorldFrame)
    for (std::int32_t m = std::int32_t(e_.view_group); m >= 0; m = e_.nodes[std::size_t(m)].parent) above[std::size_t(m)] = 1;
  std::vector<char> holds_mark(count, 0);  // marks lie over one another in the scene's order, though nothing else that is drawn goes by it
  for (const auto& mark : e_.marks)
    for (std::int32_t m = e_.nodes[mark.node].parent; m >= 0; m = e_.nodes[std::size_t(m)].parent) holds_mark[std::size_t(m)] = 1;
  const std::uint32_t slots = std::uint32_t(ever_.size());
  std::vector<std::int32_t> opacity_of(slots, -1);
  std::uint32_t items = slots;
  for (std::uint32_t j = 0; j < slots; ++j)
    if (e_.order[ever_[j]].kind == Kind::Paint) opacity_of[j] = std::int32_t(items++);
  std::vector<std::uint32_t> slot_at(items);  // an item's slot
  for (std::uint32_t j = 0; j < slots; ++j) {
    slot_at[j] = j;
    if (opacity_of[j] >= 0) slot_at[std::size_t(opacity_of[j])] = j;
  }
  std::vector<Spans> need(items);
  for (std::uint32_t j = 0; j < slots; ++j) {
    const EvalStep& step = e_.order[ever_[j]];
    const std::uint32_t n = step.node;
    const eval::NodePrep& p = e_.nodes[n];
    const bool screen = p.embedding == S::Embedding::Screen && p.card < 0 && p.kind != S::NodeKind::Surface &&
                        p.kind != S::NodeKind::Light && p.kind != S::NodeKind::Camera && p.kind != S::NodeKind::Cutter && p.kind != S::NodeKind::Density && p.kind != S::NodeKind::SurfaceMark &&
                        !eval::is_shader(p.kind) && (!p.copies || p.flat_copies()) && p.kind != S::NodeKind::FrameFinish && p.kind != S::NodeKind::Footage && p.kind != S::NodeKind::Lines && !above[n] &&
                        std::int32_t(n) != e_.camera;
    const bool places = step.kind == Kind::Property &&
                        (step.property == P::ZIndex || step.property == P::PaintRank || step.property == P::Order);
    if (!screen) {
      // Whether it shows is asked of all that stands in space or on a card. The rest of what does nothing hidden waits until it may.
      const bool hides = in_space && p.kind != S::NodeKind::Light && p.kind != S::NodeKind::Camera && p.kind != S::NodeKind::Cutter && !eval::is_shader(p.kind) &&
                         p.kind != S::NodeKind::FrameFinish && p.kind != S::NodeKind::Footage && !above[n] && !p.layered && !p.sourced && n != e_.background_of;
      need[j] = !hides || step.kind == Kind::Paint ? all : places ? placed(n) : present_[n];
      if (opacity_of[j] >= 0) need[std::size_t(opacity_of[j])] = hides ? present_[n] : all;
      continue;
    }
    if (n == e_.background_of && step.kind == Kind::Property && step.property == P::FillColor) {
      need[j] = all;  // the frame's background, whether the node shows or not
      continue;
    }
    if (p.sourced) continue;  // no frame paints it: what the pictures that show it need alone
    if (p.layered) {  // how it stands, and what its picture shows, which its Content step follows
      const bool stands = step.kind == Kind::Property && (step.property == P::WorldChoice || step.property == P::Distance || step.property == P::PlaneTurn);
      need[j] = places || stands ? placed(n) : present_[n];
      if (opacity_of[j] >= 0) need[std::size_t(opacity_of[j])] = present_[n];
      continue;
    }
    if (places) need[j] = holds_mark[n] ? all : placed(n);
    if (step.kind == Kind::Paint ||
        (step.kind == Kind::Property && (step.property == P::Visible || step.property == P::LayerOpacity)))
      need[j] = present_[n];
    if (p.fades && opacity_of[j] >= 0) join(need[std::size_t(opacity_of[j])], present_[n]);  // its group's
    if (p.paints_2d()) join(need[opacity_of[j] >= 0 ? std::size_t(opacity_of[j]) : j], present_[n]);
  }

  // 4. Closed under what a step reads: an item's need joined into each item it reads, until nothing grows (latest
  // first, as a step reads earlier ones). What reads a paint step other than its children's paint steps reads all of
  // it (its opacity item, which reads its visibility item).
  const eval::ReadGraph* graph = e_.clip_graph ? &e_.clip_graph->steps() : nullptr;
  if (graph && graph->waits.empty()) graph = nullptr;
  std::vector<std::int32_t> graph_at;  // per step of Impl::order, its place in the read graph's order
  if (graph) {
    graph_at.assign(e_.order.size(), -1);
    for (std::size_t q = 0; q < e_.order_of.size(); ++q)
      if (const std::int32_t s = e_.order_of[q]; s >= 0) graph_at[std::size_t(s)] = std::int32_t(q);
  }
  std::vector<std::vector<std::uint32_t>> lit_in;  // by a SoftPicture that shades a form: the steps that light what is in it
  {
    std::vector<std::int32_t> lights(count, -1);
    std::vector<std::vector<std::uint32_t>> below;
    for (std::uint32_t s = 0; s < e_.order.size(); ++s)
      if (const EvalStep& step = e_.order[s]; step.kind == Kind::Gradient && e_.nodes[step.node].any_paint([](const auto& use) { return use.form != eval::kNone; })) lights[step.node] = std::int32_t(s);
    for (std::uint32_t j = 0; j < slots; ++j) {
      const std::uint32_t n = e_.order[ever_[j]].node;
      if (e_.order[ever_[j]].kind != Kind::Content) continue;
      if (e_.nodes[n].kind == S::NodeKind::WideLight) {
        // Its read graph follows the *inputs* of the pictures' paints to avoid a cycle. At writing
        // time the paints themselves must exist too, even those of a Source the film never shows.
        if (lit_in.empty()) lit_in.resize(count);
        const auto& comp = *e_.pkg->composition();
        const auto& w = *comp.nodes()->Get(n)->kind_as_WideLight();
        std::vector<char> shown(count);
        const auto include = [&](const auto* list) {
          const eval::WideSelection selected(comp, *list);
          for (std::uint32_t i = 0; i < count; ++i)
            if (selected.of[i] >= eval::WideSelection::mask) shown[i] = 1;
        };
        for (const auto* g : *w.gives()) {
          if (const auto* p = g->kind_as_WideSurface()) {
            include(p->nodes());
            if (p->within()) include(p->within());
          }
          if (const auto* p = g->kind_as_WidePicture()) include(p->nodes());
        }
        if (w.stoppers()) for (const auto* p : *w.stoppers()) include(p->nodes());
        for (std::uint32_t s = 0; s < e_.order.size(); ++s)
          if (e_.order[s].kind == Kind::Gradient && shown[e_.order[s].node]) lit_in[n].push_back(s);
        continue;
      }
      if (e_.nodes[n].kind != S::NodeKind::SoftPicture) continue;
      if (below.empty()) {
        below.resize(count), lit_in.resize(count);
        for (std::uint32_t i = 0; i < count; ++i)
          if (e_.nodes[i].parent >= 0 && e_.nodes[i].part != S::Part::Source) below[std::size_t(e_.nodes[i].parent)].push_back(i);
      }
      for (const std::uint32_t m : eval::may_hold(e_.pkg->composition()->nodes()->Get(n)->kind_as_SoftPicture()->source(), below, e_.ordered))
        if (lights[m] >= 0) lit_in[n].push_back(std::uint32_t(lights[m]));
    }
  }
  // `placed`: whether a geometry step is followed to its node's place, which gives its bounds and only a curve's points.
  auto reads = [&](std::uint32_t item, auto&& take, bool placed = true) {
    const std::uint32_t j = slot_at[item];
    const std::uint32_t s = ever_[j];
    const EvalStep& step = e_.order[s];
    const std::uint32_t n = step.node;
    const eval::NodePrep& p = e_.nodes[n];
    auto at = [&](std::int32_t x) {  // all of step x
      if (x < 0 || slot_of[std::size_t(x)] < 0) return;
      const std::uint32_t k = std::uint32_t(slot_of[std::size_t(x)]);
      take(opacity_of[k] >= 0 ? std::uint32_t(opacity_of[k]) : k);
    };
    auto prop = [&](P q) { at(prop_step[std::size_t(n) * K + std::size_t(q)]); };
    auto paint_of = [&](std::int32_t node, bool opacity) {  // that part of the paint step of it, if there is one
      if (node < 0) return;
      const std::int32_t x = paint_step[std::size_t(node)];
      if (x < 0 || slot_of[std::size_t(x)] < 0) return;
      const std::uint32_t k = std::uint32_t(slot_of[std::size_t(x)]);
      take(opacity ? std::uint32_t(opacity_of[k]) : k);
    };
    // What the node's own time has of the scene outside is worked out apart (EvaluatedScene::waited).
    const auto outside = [&](std::uint32_t r) { return e_.seen_outside(times_.none() ? 0 : e_.domain_of[n], r); };
    for (std::uint32_t r : step.reads)
      if (!outside(r))
        for (std::uint32_t d : reads_[r].steps) at(std::int32_t(d));
    // The visibility: its own Visible, its parent's visibility, and its place's (scene_impl.h place_shows).
    if (step.kind == Kind::Paint && item == j) {
      prop(P::Visible);
      paint_of(p.parent, false);
      if (p.ordered) {
        prop(P::Order);
        for (std::uint32_t by : p.ordered->reach) {
          at(prop_step[std::size_t(by) * K + std::size_t(P::Order)]);
          paint_of(e_.nodes[by].parent, false);
        }
      }
      return;
    }
    if (graph && graph_at[s] >= 0 && std::size_t(graph_at[s]) < graph->waits.size())
      for (std::uint32_t q : graph->waits[std::size_t(graph_at[s])])
        if (q < e_.order_of.size() && std::ranges::none_of(step.reads, [&](std::uint32_t r) {
              return outside(r) && std::ranges::find(graph->read_steps[r], q) != graph->read_steps[r].end();
            }) &&
            !(step.kind == Kind::Gradient && e_.order_of[q] >= 0 && p.takes_apart(std::uint32_t(e_.order_of[q]))))
          at(e_.order_of[q]);
    switch (step.kind) {
      case Kind::Property:
        break;
      case Kind::Transform:
        for (P q : kTransformProps) prop(q);
        prop(P::Choice);
        if (p.parent >= 0) at(transform_step[std::size_t(p.parent)]);
        if (p.unplaced) at(geometry_step[n]);  // it places the geometry's bounds too
        break;
      case Kind::Paint:  // the opacity: all its paint properties, its parent's opacity, its own visibility
        for (P q : kPaintProps) prop(q);
        paint_of(p.parent, true);
        take(j);
        break;
      case Kind::Geometry:
        if (placed || p.samples_curve()) at(transform_step[n]);
        for (P q : kGeometryProps) prop(q);
        prop(P::Choice);
        for (std::uint32_t v : p.kernel.given) at(prop_step[std::size_t(v) * K + std::size_t(eval::given_by(e_.nodes[v].kind))]);
        if (const eval::NodePrep::RowsUse* rows = p.uses_rows())
          for (std::uint32_t t : rows->tables) at(prop_step[std::size_t(t) * K + std::size_t(P::SampleTime)]);
        break;
      case Kind::Content:  // and the graph's waits, above
        if (n < lit_in.size())
          for (const std::uint32_t x : lit_in[n]) at(std::int32_t(x));
        break;
      case Kind::Gradient:
        if (p.in_paint_box() || p.repaints()) at(geometry_step[n]);
        p.each_paint([&](const eval::NodePrep::PaintPrep& use) {
          if (use.seen_from != eval::kHere) return;
          const auto of = [&](std::uint32_t node, P q) { at(prop_step[std::size_t(node) * K + std::size_t(q)]); };
          for (P q : eval::kGradientProps)
            if (!use.image && !use.soft) of(use.node, q);
          for (P q : eval::kImageProps)
            if (use.image || use.soft) of(use.node, q);
          if (use.footage != eval::kNone) of(use.footage, P::SampleTime);
          for (std::uint32_t stop : use.stops)
            for (P q : eval::kStopProps) of(stop, q);
        });
        if (p.shader_from == eval::kHere)
          for (std::uint32_t v : p.shader_values) at(prop_step[std::size_t(v) * K + std::size_t(eval::given_by(e_.nodes[v].kind))]);
        if (p.edge && p.edge->seen_from == eval::kHere)
          p.edge->each_value([&](std::uint32_t node, std::span<const P> ids) {
            for (P q : ids) at(prop_step[std::size_t(node) * K + std::size_t(q)]);
          });
        break;
    }
  };
  {
    // By slot, latest first; a paint step's opacity item just after (above) its visibility item.
    std::priority_queue<std::pair<std::uint64_t, std::uint32_t>> work;
    auto key = [&](std::uint32_t item) { return 2 * std::uint64_t(slot_at[item]) + (item >= slots ? 1 : 0); };
    std::vector<char> queued(items, 0);
    for (std::uint32_t i = 0; i < items; ++i)
      if (!need[i].empty()) {
        work.push({key(i), i});
        queued[i] = 1;
      }
    while (!work.empty()) {
      const std::uint32_t i = work.top().second;
      work.pop();
      queued[i] = 0;
      reads(i, [&](std::uint32_t k) {
        if (k != i && join(need[k], need[i]) && !queued[k]) {
          queued[k] = 1;
          work.push({key(k), k});
        }
      });
    }
    // A paint step runs where either item is needed; what its opacity item needs is kept for the self-check.
    opacity_.assign(count, {});
    for (std::uint32_t j = 0; j < slots; ++j)
      if (opacity_of[j] >= 0) {
        opacity_[e_.order[ever_[j]].node] = need[std::size_t(opacity_of[j])];
        join(need[j], need[std::size_t(opacity_of[j])]);
      }
    need.resize(slots);
  }

  // Each step's own changes (runs), and whether it varies at every instant by itself. Those of a node with time of its
  // own are kept in that time.
  std::vector<char> always(ever_.size(), 0);
  std::vector<std::uint32_t> tagged_at;  // per slot its first in tagged_, before they are sorted
  tagged_own_.assign(times_.domains(), {});
  {
    ChangesByTime buf = times_.found();
    std::vector<std::uint32_t> seen;
    for (std::uint32_t j = 0; j < ever_.size(); ++j) {
      buf.clear();
      always[j] = own_changes(j, buf, seen);
      tagged_at.push_back(std::uint32_t(tagged_.size()));
      if (always[j]) continue;
      for (const Change& c : buf.scene) tagged_.push_back({c.first, c.last, j});
      for (std::uint32_t d = 1; d < tagged_own_.size(); ++d) {
        if (buf.whenever[d]) tagged_own_[d].push_back({{kMin, kMax, j}, 0});
        else
          for (const Change& c : buf.own[d]) tagged_own_[d].push_back({{c.first, c.last, j}, 0});
      }
    }
    tagged_at.push_back(std::uint32_t(tagged_.size()));
    for (std::vector<Own>& all : tagged_own_) {
      std::sort(all.begin(), all.end(), [](const Own& a, const Own& b) { return a.first < b.first; });
      std::int64_t reach = kMin;
      for (Own& c : all) c.reach = reach = std::max(reach, c.last);
    }
  }

  // 5. The parts' changes.
  if (parts) {
    std::vector<std::int32_t> part_of(count, -1);
    for (std::size_t x = 0; x < parts->parts.size(); ++x)
      for (std::uint32_t k = parts->parts[x].begin; k < parts->parts[x].end; ++k) part_of[parts->nodes[k]] = std::int32_t(x);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> start;  // a part, and an item of one of its objects
    for (std::uint32_t j = 0; j < slots; ++j)
      if (const std::int32_t x = part_of[e_.order[ever_[j]].node]; x >= 0)
        start.emplace_back(std::uint32_t(x), opacity_of[j] >= 0 ? std::uint32_t(opacity_of[j]) : j);
    for (std::size_t x = 0; x < parts->parts.size(); ++x)  // and the rows that it is copied for
      for (std::uint32_t k = parts->parts[x].begin; k < parts->parts[x].end; ++k)
        if (const std::int32_t over = e_.nodes[parts->nodes[k]].copied; over >= 0)
          if (const std::int32_t s = geometry_step[std::size_t(over)]; s >= 0 && slot_of[std::size_t(s)] >= 0)
            start.emplace_back(std::uint32_t(x), std::uint32_t(slot_of[std::size_t(s)]));
    if (!e_.marks.empty()) {  // and what lies painted on it
      std::vector<std::vector<std::uint32_t>> items_of(e_.marks.size());
      std::map<std::uint32_t, std::size_t> mark_at;
      for (std::size_t m = 0; m < e_.marks.size(); ++m) mark_at.emplace(e_.marks[m].node, m);
      for (std::uint32_t j = 0; j < slots; ++j)
        if (const auto at = mark_at.find(e_.order[ever_[j]].node); at != mark_at.end()) items_of[at->second].push_back(opacity_of[j] >= 0 ? std::uint32_t(opacity_of[j]) : j);
      std::map<std::uint32_t, std::vector<std::uint32_t>> ranks;  // by node, the items of its PaintRank
      for (std::uint32_t j = 0; j < slots; ++j)
        if (const EvalStep& step = e_.order[ever_[j]]; e_.nodes[step.node].holds_mark && step.kind == Kind::Property && step.property == P::PaintRank) ranks[step.node].push_back(j);
      for (std::size_t m = 0; !ranks.empty() && m < e_.marks.size(); ++m)  // with the ranks of what holds it
        for (std::int32_t up = e_.nodes[e_.marks[m].node].parent; up >= 0; up = e_.nodes[std::size_t(up)].parent)
          if (const auto at = ranks.find(std::uint32_t(up)); at != ranks.end()) items_of[m].insert(items_of[m].end(), at->second.begin(), at->second.end());
      for (std::size_t m = 0; m < e_.marks.size(); ++m)  // and the rows that it is there for
        if (const std::uint32_t over = e_.marks[m].copies; over != eval::kNone)
          if (const std::int32_t s = geometry_step[over]; s >= 0 && slot_of[std::size_t(s)] >= 0) items_of[m].push_back(std::uint32_t(slot_of[std::size_t(s)]));
      for (std::size_t x = 0; x < parts->parts.size(); ++x)
        for (std::uint32_t k = parts->parts[x].begin; k < parts->parts[x].end; ++k)
          for (const std::uint32_t m : e_.nodes[parts->nodes[k]].marks)
            for (const std::uint32_t item : items_of[m]) start.emplace_back(std::uint32_t(x), item);
    }
    std::sort(start.begin(), start.end());
    // Following is seldom more than a few items an object. Past these, a table shared by all has its readers walk it whole.
    std::size_t visits = 64 * std::size_t(items) + (std::size_t(1) << 20);
    constexpr std::size_t kMostChanges = std::size_t(1) << 22;
    std::vector<std::uint32_t> seen(items, 0), stack;
    ChangesByTime found = times_.found();
    std::vector<std::uint32_t> placed_seen;
    for (std::size_t s = 0; s < start.size();) {
      const std::uint32_t x = start[s].first;
      Parts3::Part& part = parts->parts[x];
      const auto visit = [&](std::uint32_t item) {
        if (seen[item] == x + 1) return;
        seen[item] = x + 1;
        stack.push_back(item);
      };
      for (; s < start.size() && start[s].first == x; ++s) visit(start[s].second);
      found.clear();
      while (!stack.empty() && !part.always) {
        const std::uint32_t item = stack.back(), slot = slot_at[item];
        stack.pop_back();
        part.always = always[slot] || visits == 0 || found.scene.size() + parts->changes.size() > kMostChanges;
        visits -= visits > 0;
        if (!times_.none()) own_changes(slot, found, placed_seen);
        else
          for (std::uint32_t t = tagged_at[slot]; t < tagged_at[slot + 1]; ++t) found.scene.push_back({tagged_[t].first, tagged_[t].last});
        reads(item, visit);
      }
      stack.clear();
      if (part.always) continue;
      times_.into_scene(found);
      join(found.scene);
      part.first = std::uint32_t(parts->changes.size());
      for (const Change& c : found.scene) parts->changes.push_back({c.first, c.last});
      part.last = std::uint32_t(parts->changes.size());
    }
  }
  std::sort(tagged_.begin(), tagged_.end(), [](const Tagged& a, const Tagged& b) { return a.first < b.first; });

  // 6. The opening's: when what is read there changes, then the steps that make it, which are more. A node on a card is
  // read by its place on the card (EvaluatedNode::local), so it changes with its own transform properties and not where
  // the card goes; but it is its transform step that writes it.
  if (!opening_.empty()) {
    std::vector<char> seen(items, 0);
    std::vector<std::uint32_t> stack, placed;
    const auto take = [&](std::uint32_t item) {
      if (!seen[item]) seen[item] = 1, stack.push_back(item);
    };
    const auto start = [&](bool steps) {
      std::ranges::fill(seen, 0);
      for (std::uint32_t j = 0; j < slots; ++j) {
        const EvalStep& step = e_.order[ever_[j]];
        const std::int32_t card = e_.nodes[step.node].card;
        if (eval::read_at_opening(e_.nodes, step) || (steps && step.kind == Kind::Transform && card >= 0 && std::uint32_t(card) != step.node))
          take(opacity_of[j] >= 0 ? std::uint32_t(opacity_of[j]) : j);
      }
    };
    ChangesByTime found = times_.found();
    opening_always_ = false;
    start(false);
    while (!stack.empty() && !opening_always_) {
      const std::uint32_t item = stack.back();
      stack.pop_back();
      opening_always_ = own_changes(slot_at[item], found, placed, true);
      reads(item, take, false);
    }
    stack.clear();
    if (opening_always_) found.clear();
    times_.into_scene(found);
    join(found.scene);
    opening_changes_ = std::move(found.scene);
    opening_changes_.shrink_to_fit();
    start(true);
    while (!stack.empty()) {
      const std::uint32_t item = stack.back();
      stack.pop_back();
      reads(item, take);
    }
    std::vector<char> in(slots, 0);
    for (std::uint32_t i = 0; i < items; ++i)
      if (seen[i]) in[slot_at[i]] = 1;
    opening_.clear();
    for (std::uint32_t j = 0; j < slots; ++j)
      if (in[j]) {
        if (opening_.empty() || opening_.back().end != j) opening_.push_back({j, j});
        ++opening_.back().end;
      }
  }

  // 7. Epochs, by a sweep over the frames where a step's need begins or ends.
  struct Event {
    std::int64_t frame;
    std::uint32_t slot;
    bool on;
  };
  std::vector<Event> events;
  std::vector<std::uint64_t> on((ever_.size() + 63) / 64, 0);
  std::uint32_t always_on = 0;  // needed steps that vary at every instant
  for (std::uint32_t j = 0; j < ever_.size(); ++j)
    for (const auto& [a, b] : need[j]) {
      if (a == kMin) {
        on[j / 64] |= std::uint64_t(1) << (j % 64);
        always_on += always[j];
      } else {
        events.push_back({a, j, true});
      }
      if (b != kMax) events.push_back({b, j, false});
    }
  std::sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.frame < b.frame; });
  constexpr std::size_t kMostRanges = std::size_t(1) << 24;  // 128 MiB of stretches: presence off beyond it
  std::vector<std::int64_t> first;
  std::vector<std::uint32_t> at;
  std::vector<Range> ranges;
  std::vector<char> epoch_always;
  // Epoch k is ranges[at[k], at[k + 1]); a set equal to the epoch before's makes no new epoch.
  auto emit = [&](std::int64_t frame) {
    const std::size_t begin = ranges.size();
    for (std::size_t w = 0; w < on.size(); ++w)
      for (std::uint64_t bits = on[w]; bits;) {
        const unsigned b = unsigned(std::countr_zero(bits));
        const unsigned len = unsigned(std::countr_one(bits >> b));
        const std::uint32_t lo = std::uint32_t(w * 64 + b);
        if (ranges.size() > begin && ranges.back().end == lo)
          ranges.back().end = lo + len;
        else
          ranges.push_back({lo, lo + len});
        bits = b + len >= 64 ? 0 : bits & (~std::uint64_t(0) << (b + len));
      }
    if (!at.empty()) {
      const std::size_t previous = at.back();
      if (ranges.size() - begin == begin - previous &&
          std::equal(ranges.begin() + std::ptrdiff_t(begin), ranges.end(), ranges.begin() + std::ptrdiff_t(previous),
                     [](const Range& x, const Range& y) { return x.begin == y.begin && x.end == y.end; })) {
        ranges.resize(begin);
        return;
      }
    }
    first.push_back(frame);
    epoch_always.push_back(always_on > 0);
    at.push_back(std::uint32_t(begin));
  };
  emit(kMin);
  for (std::size_t k = 0; k < events.size();) {
    const std::int64_t frame = events[k].frame;
    for (; k < events.size() && events[k].frame == frame; ++k) {
      const Event& x = events[k];
      std::uint64_t& word = on[x.slot / 64];
      const std::uint64_t bit = std::uint64_t(1) << (x.slot % 64);
      if (x.on && !(word & bit)) {
        word |= bit;
        always_on += always[x.slot];
      } else if (!x.on && (word & bit)) {
        word &= ~bit;
        always_on -= always[x.slot];
      }
    }
    emit(frame);
    if (in_space && ranges.size() > kMostRanges / 4) return index_presence(resident, parts, false);  // many things that come and go, each at its own time
    if (ranges.size() > kMostRanges) {
      tagged_.clear();
      present_.clear();
      placed_.clear();
      opacity_.clear();
      return off("more than " + std::to_string(kMostRanges) + " stretches of steps over the epochs");
    }
  }
  at.push_back(std::uint32_t(ranges.size()));
  epoch_first_ = std::move(first);
  epoch_at_ = std::move(at);
  ranges_ = std::move(ranges);
  epoch_always_ = std::move(epoch_always);
  presence_ = true;
  presence_off_.clear();
}

void Parts3::part(std::span<const char> varies) {
  parts.clear();
  std::uint32_t open = 0;  // the first object of the part being gathered
  const auto close = [&](std::uint32_t end) {
    if (open < end) parts.push_back({open, end});
    open = end;
  };
  for (std::uint32_t x = 0; x < nodes.size();) {
    std::uint32_t still = x;
    while (still < nodes.size() && !varies[nodes[still]]) ++still;
    if (still - x >= kShortest) {
      close(x);
      close(x = still);
      continue;
    }
    if (++x - open == kMost) close(x);
  }
  close(std::uint32_t(nodes.size()));
}

bool Parts3::holds(std::uint32_t x, std::int64_t t0, std::int64_t t1, std::int64_t& from, std::int64_t& to) const {
  const Part& p = parts[x];
  return !p.always && holds_over(std::span(changes).subspan(p.first, p.last - p.first), t0, t1, from, to);
}

std::vector<std::uint64_t> Varies::labels() const {
  std::vector<std::uint64_t> out(e_.order.size(), 0);
  for (std::uint32_t s : ever_) out[s] = 1;
  for (std::uint32_t epoch = 0; epoch < epochs(); ++epoch)
    for (const Range* r = ranges_begin(epoch); r != ranges_end(epoch); ++r)
      for (std::uint32_t slot = r->begin; slot < r->end; ++slot) {
        std::uint64_t& x = out[ever_[slot]];
        x = (x ^ (epoch + 2)) * 0x9e3779b97f4a7c15ull;
        x ^= x >> 29;
        x |= 1;
      }
  return out;
}

}  // namespace palladion::scene::detail
