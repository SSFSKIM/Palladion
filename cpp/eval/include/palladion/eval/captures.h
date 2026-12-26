// Captures (C3 AD7): what a clip takes at its start, before activation, and what
// the evaluator computes once per clip on demand.
//
// An instant t has three states, in Manim's order (C3 AD7): (1) its left limit,
// every clip that ends at t at its end value and nothing that starts at t applied;
// (2) the zero-length steps at t applied, in the order of what they read; (3) the
// clips of positive length that start at t active, which is what a frame shows.
// Besides the instant being evaluated (state 3), a clip's values may need:
//
// - its start, the current value it starts from (a from_current() Tween, a
//   ProgressClip): its predecessor's end, or the base value at its start with the
//   base's live reads taken in state 2;
// - its captures: each captured read of its expressions, and a WarpClip's geometry
//   and transform into its embedding, taken in state 2 at its start: clips ending
//   then are in, zero-length steps among them; clips of positive length that start
//   then are left out (an absolute one leaves its property at its current value, an
//   additive one adds nothing);
// - its end, held after it as a tween's is (never a released clip's: from its end
//   the property is what it would be without the clip): its expression at its end with its
//   start, its captures and its own live reads taken in state 1 of its end instant,
//   so the clip is continuous from the left at its end. A zero-length step reads
//   its live reads in state 2, with the steps it reads applied.
//
// The reading clip is always left out, so a step may capture its own node.
//
// Each is a computation at one instant over a part of the scene: the steps (reads.h)
// the reads it takes wait for, transitively, and nothing else, so a frame's value
// never depends on which frame was evaluated first, and a shard starting inside a
// clip computes, through the chain of earlier clips it needs, the values a render
// from frame 0 does. The computations a part needs are those of the clips it
// selects in its state: the active clip's start and captures, the held clip's end
// (ClipGraph::plan). They lead only backwards in time, so a cycle lies at one
// instant, among its steps: steps that capture or read one another. The build
// refuses one as EXPR_READ_CYCLE (check_captures), naming its nodes and frame.
//
// A layer's layout (package.fbs WorldLayer; world_layers.h) is one more computation of this kind, made once per entry:
// from the camera that the frame of its moment shows (state 3 there) and, where it begins as seen, from the entry before
// it and the node's Distance in that instant's left limit. One that lies on a ground needs the ground's plane there: the
// layouts of the ground's entries, and what turns and moves it. A Seen or a PlaceIn read needs the layout of the entry in force. A layout's
// moment may lie later than the instant that asks, so with layers a cycle need not lie at one instant.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <tuple>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/tracks.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// A computation the evaluator makes once per clip (the header), or once per entry of a layer: then `track` is the
/// layer's place in ClipGraph::layers and `clip` the entry's in its node's list. Before is the node's Distance in the left
/// limit of the entry's moment, and the plane that the entry before it stands on there.
struct Memo {
  enum class Kind : std::uint8_t { Start, End, Capture, Layout, Before };
  Kind kind = Kind::End;
  std::uint32_t track = 0, clip = 0;
  bool of_layer() const { return kind >= Kind::Layout; }
};

/// A track's clips sorted for selection at an instant, the rule of track_value
/// (scene.cpp): the absolute clip that spans t, else the latest absolute clip that
/// ended by t (by end, then start, then index) and holds its end, skipping the clips
/// `left_out` names; and the additive clips. A released clip (Clip.release) never
/// holds: from its end the selection is what it would be without it. Absolute clips
/// of positive length on one track do not overlap (PROPERTY_CONFLICT), so each
/// lookup is a binary search.
struct ClipIndex {
  std::vector<std::uint32_t> by_start;  // absolute, positive length: by start
  std::vector<std::uint32_t> by_end;    // absolute and not released: by (end, start, index)
  std::vector<std::uint32_t> additive;  // by index

  template <class Clips>
  static ClipIndex of(const Clips& clips) {
    ClipIndex out;
    for (std::uint32_t k = 0; k < clips.size(); ++k) {
      if (!clips[k].absolute) {
        out.additive.push_back(k);
        continue;
      }
      if (!clips[k].released) out.by_end.push_back(k);
      if (clips[k].end > clips[k].start) out.by_start.push_back(k);
    }
    std::sort(out.by_start.begin(), out.by_start.end(),
              [&](std::uint32_t a, std::uint32_t b) { return clips[a].start < clips[b].start; });
    std::sort(out.by_end.begin(), out.by_end.end(), [&](std::uint32_t a, std::uint32_t b) {
      return std::tuple(clips[a].end, clips[a].start, a) < std::tuple(clips[b].end, clips[b].start, b);
    });
    return out;
  }

  struct Selection {
    std::int32_t active = -1, held = -1;
    /// With no active clip, another clip held as late as `held` that is not an equal
    /// step of it (the clips' `equal_step`: equal steps are one write).
    std::int32_t tie = -1;
  };
  /// `tie` is looked for only when `find_tie` is set (a frame's value needs none)
  /// and no clip is active.
  template <class Clips, class LeftOut>
  Selection select(const Clips& clips, std::int64_t t, LeftOut&& left_out, bool find_tie = true) const {
    Selection out;
    auto s = std::upper_bound(by_start.begin(), by_start.end(), t,
                              [&](std::int64_t x, std::uint32_t k) { return x < clips[k].start; });
    if (s != by_start.begin()) {
      const std::uint32_t k = *std::prev(s);
      if (t < clips[k].end && !left_out(k)) out.active = std::int32_t(k);
    }
    auto e = std::upper_bound(by_end.begin(), by_end.end(), t,
                              [&](std::int64_t x, std::uint32_t k) { return x < clips[k].end; });
    while (e != by_end.begin()) {
      const std::uint32_t k = *--e;
      if (left_out(k)) continue;
      if (out.held < 0) {
        out.held = std::int32_t(k);
        if (!find_tie || out.active >= 0) break;  // a tie matters only to a hold
        continue;
      }
      const auto& h = clips[std::size_t(out.held)];
      if (clips[k].end != h.end || clips[k].start != h.start) break;
      if (h.equal_step >= 0 && clips[k].equal_step == h.equal_step) continue;
      out.tie = std::int32_t(k);
      break;
    }
    return out;
  }
};

/// The clips of a package as captures see them: spans, predecessors, and the reads
/// of each clip's expressions, with the order of evaluation's steps.
/// The instant of an anchor that a package's own timing has.
std::int64_t moment_of(const schema::TimeAnchor& at, const schema::ScenePackage& package, std::span<const schema::SolvedInterval> solved);

class ClipGraph {
 public:
  struct Clip {
    std::int64_t start = 0, end = 0;  // solved frames, half-open
    bool absolute = true;
    bool released = false;  // Clip.release: absent from its end, so its end is never needed
    std::int32_t holds = -1;  // of a WorldChoice's: the choice it leaves, where it is a constant one
    std::int32_t equal_step = -1;  // eval/src/equal_steps.h: equal steps share an id
    schema::ClipContent kind = schema::ClipContent::NONE;
    bool from_current = false;  // starts from the current value: has a Start
    std::int32_t pred = -1;     // that value's clip, or -1 for the base value
    /// The reads of its own expressions (Composition.reads indices, sorted). A StepClip's
    /// (C3 AD13) live reads are none: at render its value is its bake, as a Spring's is, and
    /// only the step stage takes its step's live reads (`step_live`; step_bake.h).
    std::vector<std::uint32_t> live, captured;
    std::vector<std::uint32_t> step_live;
    bool captures() const { return !captured.empty() || kind == schema::ClipContent::WarpClip; }
  };
  struct Track {
    std::uint32_t node = 0;
    schema::PropertyId property = schema::PropertyId::Translation;
    std::vector<Clip> clips;
    std::vector<std::uint32_t> base_live;  // the live reads of the property's base value
    /// A step the base value waits for besides its reads (a position in `steps().order`), or
    /// -1: a Morph's fill and stroke are its bake's at its progress (C3 AD15), whose step it
    /// is. A clip's start from the base runs it (plan); a walk that reaches the property
    /// through a read runs it already (reads.cpp: a read of a morph's style waits for it).
    std::int64_t base_step = -1;
    ClipIndex index;
  };

  /// A node with entries (package.fbs Node.world).
  struct Layer {
    std::uint32_t node = 0;
    struct Entry {
      std::int64_t moment = 0;  // the frame whose camera it is laid out for
      bool as_seen = false;
      bool plane = false;        // on a plane, its own or its ground's
      std::int32_t lies_on = -1;  // its ground, a place in layers()
    };
    std::vector<Entry> entries;
    bool ground = false;  // something lies on it: where it gets another entry, its places are carried over
  };

  /// From a package whose expressions validated (`graph` its expressions, `steps`
  /// their read graph, which has `waits`), on its solved times and resolved
  /// predecessors.
  ClipGraph(const schema::ScenePackage& package, const Graph& graph, ReadGraph steps,
            std::span<const schema::SolvedInterval> solved, std::span<const Predecessor> predecessors);

  /// Which clips a computation at `at` leaves out (the header): every clip that
  /// starts then, zero-length steps included when `steps` is set (state 1), else
  /// those of positive length (state 2); and the reading clip, when `self`. With
  /// `shows`, none: state 3 at `at`, what a frame shows (a read the step stage takes
  /// at a frame; no computation of the header reads it).
  struct Leave {
    std::int64_t at = 0;
    bool steps = false;
    bool self = false;
    bool shows = false;
    std::int64_t node = -1;  // as whose steps the reads are taken, at whose time `at` is; -1: the reader's
  };
  /// The part of one state a set of reads takes: the steps to run (positions in
  /// `steps().order`, ascending), found through what is in force in that state (a
  /// step's live reads are its active clip's, or its base value's when no clip
  /// holds it); the computations of the clips in force there; and the ties in
  /// force (two zero-length writers of one property at the instant, unordered).
  /// Shared by every computation with the same reads in a state no reader changes
  /// (a lagged group's members, capturing one box at its start).
  struct Walk {
    std::shared_ptr<const std::vector<std::uint32_t>> steps;  // shared with every state whose clips read nothing
    std::vector<Memo> needs;
    std::vector<std::array<std::uint32_t, 3>> ties;  // track, clip, clip
    mutable std::atomic<bool> ensured{false};        // the evaluator made every need
    mutable bool checked = false;                    // check() explored every need
  };
  /// What computing `m` takes: its own needs (its start, its captures, its
  /// predecessor's end), then the walk's, run at `leave`.
  struct Plan {
    std::shared_ptr<const Walk> walk;  // null when it runs no step
    Leave leave;
    std::vector<Memo> needs;
  };
  Plan plan(const Memo& m) const;

  /// The walk of a set of live reads in the state `leave` names, `reader` reading them
  /// (for the step stage, step_bake.h: the steps a read of a step clip's step waits for).
  /// `positions` are more steps the reader waits for (positions in `steps().order`, sorted):
  /// a read the package does not declare, by its read_dependencies (reads.h).
  std::shared_ptr<const Walk> walk_of(std::vector<std::uint32_t> reads, const Leave& leave, const Memo& reader,
                                      std::vector<std::uint32_t> positions = {}) const {
    return walk(std::move(reads), -1, leave, reader, std::move(positions));
  }
  /// The StepClips (C3 AD13) advancing at instant `leave.at` (running from before it, or
  /// ending there) that what `reads` take in that state can depend on: through the steps
  /// they wait for, the clips those select by their spans, and the starts, ends and
  /// captures taken at that instant, transitively, over every operand of every expression on
  /// the way. From the package alone: nothing is evaluated. Appended to `out` as (track,
  /// clip), sorted and unique.
  /// With `starting` (the external stage's read in the state a frame shows, step_bake.h), a step
  /// clip that starts at `leave.at` is kept as well: its sample 0 there may be unwritten.
  /// `positions` as walk_of's.
  void steps_reached(std::vector<std::uint32_t> reads, const Leave& leave, const Memo& reader,
                     std::vector<std::pair<std::uint32_t, std::uint32_t>>& out, bool starting = false,
                     std::vector<std::uint32_t> positions = {}) const;
  /// The same from one computation `m` at instant `at` (its end, start or capture there), in
  /// the left limit: the external stage's check of a clip ending at a cut (step_bake.h).
  void steps_reached_from(const Memo& m, std::int64_t at, std::vector<std::pair<std::uint32_t, std::uint32_t>>& out) const;

  /// EXPR_READ_CYCLE for computations that need one another, AMBIGUOUS_PREDECESSOR
  /// for a tie a state exposes (the header); true when there is neither.
  bool check(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) const;

  const std::vector<Layer>& layers() const { return layers_; }
  /// A node's place in layers(), or -1.
  std::int32_t layer_of(std::uint32_t node) const { return layer_of_.empty() ? -1 : layer_of_[node]; }
  const std::vector<Track>& tracks() const { return tracks_; }
  const Clip& clip(std::uint32_t track, std::uint32_t clip) const { return tracks_[track].clips[clip]; }
  /// The frame a computation is made at, a clip's or a layer's: whoever follows a plan's needs asks here.
  std::int64_t instant(const Memo& m) const {
    if (m.of_layer()) return layers_[m.track].entries[m.clip].moment;
    const Clip& c = clip(m.track, m.clip);
    return m.kind == Memo::Kind::End ? c.end : c.start;
  }
  const ReadGraph& steps() const { return steps_; }
  /// The track of a property step (node, property), or -1.
  std::int32_t track_of(std::uint32_t node, schema::PropertyId property) const {
    return property == schema::PropertyId::Geometry
               ? geometry_track_[node]
               : property_track_[step_index(node, EvalStep::Kind::Property, property)];
  }
  /// Of StepClip `clip` of `track`: an entry whose layout its step may ask for (every clip on the way counted) before the
  /// entry's moment, and which itself follows a StepClip. The step stage writes samples in the order of time, so it cannot
  /// make that one.
  std::optional<Memo> later_layout(std::uint32_t track, std::uint32_t clip) const;
  /// The steps that the layouts wait for of the layers which read `read` asks of, a Seen or a PlaceIn one; none for another.
  std::vector<std::uint32_t> layouts_under(std::uint32_t read) const;
  /// The live reads in force on track `t` at `at` under `leave` for `reader`.
  void in_force(std::uint32_t t, const Leave& leave, const Memo* reader, std::vector<Memo>* needs,
                std::vector<std::uint32_t>& reads, std::vector<std::array<std::uint32_t, 3>>* ties) const;

 private:
  void reach(const Walk* first, const Leave& leave, const Memo& reader, std::vector<Memo> memos, bool starting,
             std::vector<std::pair<std::uint32_t, std::uint32_t>>& out) const;
  /// `steps` are more steps to run (positions, sorted), with what they wait for.
  std::shared_ptr<const Walk> walk(std::vector<std::uint32_t> reads, std::int64_t geometry_of, const Leave& leave,
                                   const Memo& reader, std::vector<std::uint32_t> steps = {}) const;

  /// Whether a computation of a node of `reader`'s sees `node` at its own instant: in a package without time of its own
  /// always, else where the reader's domain is the node's or below it (package.fbs Node.shown_frame). What another node
  /// has in force depends on a time that only an evaluation gives: then the walk runs all that the node waits for, and
  /// the evaluator computes what a clip of it takes when it is asked for (scene.cpp).
  std::uint32_t reading_node(const Leave& leave, const Memo& reader) const {
    return leave.node >= 0 ? std::uint32_t(leave.node) : reader.of_layer() ? layers_[reader.track].node : tracks_[reader.track].node;
  }
  bool at_one_time(std::uint32_t reader, std::uint32_t node) const {
    if (domain_of_.empty()) return true;
    std::uint32_t d = domain_of_[reader];
    while (d > domain_of_[node]) d = domain_parent_[d];
    return d == domain_of_[node];
  }

  ReadGraph steps_;
  /// The layouts that `reads` need in the state `leave` names: of each Seen read's node, those of the entries its choice
  /// may pick there (the one it picks, where the choice is a constant).
  void layouts_needed(std::span<const std::uint32_t> reads, const Leave& leave, const Memo& reader, std::vector<Memo>& needs) const;
  /// Every entry's layout is made from the scene the frame of its moment shows; what a layout needs of it.
  std::vector<std::uint32_t> layout_steps(const Memo& m) const;
  /// The layouts by which entry `entry` of a layer is found on its plane in the state `leave` names, its own first; and,
  /// where `steps` is given, the steps that say how the plane stands there.
  void on_plane(std::uint32_t layer, std::uint32_t entry, const Leave& leave, const Memo& reader, std::vector<Memo>& needs,
                std::vector<std::uint32_t>* steps) const;
  /// The entry of a layer that its WorldChoice picks in the state `leave` names, counted from 1, or 0 for plain flat; -1
  /// where that is no constant.
  std::int32_t choice_in(std::uint32_t layer, const Leave& leave, const Memo* reader) const;
  /// Whether at a frame of clip `by` before the moment of `entry` its layout may be needed: by itself in force, or by one
  /// after it that began as the ones before were seen.
  bool asked_early(std::uint32_t layer, std::uint32_t entry, const Clip& by) const;

  std::vector<std::uint32_t> domain_of_, domain_parent_;  // own_time.h TimeDomains; empty without any
  std::vector<Track> tracks_;
  std::vector<Layer> layers_;
  std::vector<std::int32_t> layer_base_;  // by layer: its node's own WorldChoice where it is a constant, else -1
  std::vector<std::int32_t> layer_of_;  // by node; empty without layers
  // By read: the layers a Seen or a PlaceIn read asks of, places in layers(), else -1; empty without layers.
  std::vector<std::array<std::int32_t, 2>> read_layers_;
  std::vector<std::uint32_t> eye_;      // the steps that say what the camera shows (layout_steps), but the node's Distance
  std::vector<std::int32_t> property_track_;  // by step_index: the track of a property step, or -1
  std::vector<std::int32_t> geometry_track_;  // by node: its Geometry track, or -1
  // The steps a set of reads waits for with every clip in force, and the tracked
  // property steps among them; `fixed` when none of those reads another node, so
  // that the steps are the same in every state.
  struct Closure {
    std::shared_ptr<const std::vector<std::uint32_t>> steps;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> tracked;  // (position, track)
    bool fixed = true;
  };
  struct Walks {
    std::mutex mutex;
    std::map<std::vector<std::int64_t>, std::shared_ptr<const Closure>> closures;
    std::map<std::vector<std::int64_t>, std::shared_ptr<const Walk>> by_key;
    std::size_t size = 0;  // steps held: past a bound the cache starts again
  };
  std::shared_ptr<Walks> walks_ = std::make_shared<Walks>();
};

/// The build's check (resolve_tracks): EXPR_READ_CYCLE when clips need one
/// another's captures or ends at one instant. True, and nothing to do, for a
/// package with no captured read, no WarpClip and no layer. `order` as resolve_tracks takes it: without
/// it the reads are checked here, and their graph made.
bool check_captures(const schema::ScenePackage& package, std::span<const schema::SolvedInterval> solved,
                    std::span<const Predecessor> predecessors, ir::Diagnostics& diagnostics,
                    std::optional<ReadGraph> order = std::nullopt);

}  // namespace palladion::eval
