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
// - its end, held after it as a tween's is: its expression at its end with its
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
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <tuple>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/tracks.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// A computation the evaluator makes once per clip (the header).
struct Memo {
  enum class Kind : std::uint8_t { Start, End, Capture };
  Kind kind = Kind::End;
  std::uint32_t track = 0, clip = 0;
};

/// The clips of a package as captures see them: spans, predecessors, and the reads
/// of each clip's expressions, with the order of evaluation's steps.
class ClipGraph {
 public:
  struct Clip {
    std::int64_t start = 0, end = 0;  // solved frames, half-open
    bool absolute = true;
    schema::ClipContent kind = schema::ClipContent::NONE;
    bool from_current = false;  // starts from the current value: has a Start
    std::int32_t pred = -1;     // that value's clip, or -1 for the base value
    /// The reads of its own expressions (Composition.reads indices, sorted).
    std::vector<std::uint32_t> live, captured;
    bool captures() const { return !captured.empty() || kind == schema::ClipContent::WarpClip; }
  };
  struct Track {
    std::uint32_t node = 0;
    schema::PropertyId property = schema::PropertyId::Translation;
    std::vector<Clip> clips;
    std::vector<std::uint32_t> base_live;  // the live reads of the property's base value
  };

  /// From a package whose expressions validated (`graph` its expressions, `steps`
  /// their read graph, which has `waits`), on its solved times and resolved
  /// predecessors.
  ClipGraph(const schema::ScenePackage& package, const Graph& graph, ReadGraph steps,
            std::span<const schema::SolvedInterval> solved, std::span<const Predecessor> predecessors);

  /// Which clips a computation at `at` leaves out (the header): every clip that
  /// starts then, zero-length steps included when `steps` is set (state 1), else
  /// those of positive length (state 2); and the reading clip, when `self`.
  struct Leave {
    std::int64_t at = 0;
    bool steps = false;
    bool self = false;
  };
  /// What computing `m` takes: the steps to run (positions in `order()`,
  /// ascending), at which frame and state, and the computations those steps and
  /// `m` itself need first.
  struct Plan {
    std::shared_ptr<const std::vector<std::uint32_t>> steps;
    Leave leave;
    std::vector<Memo> needs;
  };
  Plan plan(const Memo& m) const;

  /// EXPR_READ_CYCLE for computations that need one another (the header); true
  /// when there is none.
  bool check(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) const;

  const std::vector<Track>& tracks() const { return tracks_; }
  const Clip& clip(std::uint32_t track, std::uint32_t clip) const { return tracks_[track].clips[clip]; }
  const ReadGraph& steps() const { return steps_; }
  /// Whether any clip captures: only then can computations form a cycle that the
  /// read graph does not show.
  bool any_capture() const { return any_capture_; }

 private:
  /// The steps `reads` wait for, and those node `geometry_of`'s geometry step waits
  /// for (when not -1), transitively, with the steps they wait for directly:
  /// ascending. Shared by every plan with the same reads (the clips of a lagged
  /// group that capture one box).
  std::shared_ptr<const std::vector<std::uint32_t>> closure(std::vector<std::uint32_t> reads,
                                                            std::int64_t geometry_of) const;
  /// The computations the clips of track `t` selected at `at` need.
  void select(std::uint32_t t, const Leave& leave, const Memo& reader, std::vector<Memo>& out) const;
  void needs_of(std::span<const std::uint32_t> steps, const Leave& leave, const Memo& reader,
                std::vector<Memo>& out) const;

  ReadGraph steps_;
  std::vector<Track> tracks_;
  std::vector<std::int32_t> property_track_;  // by step_index: the track of a property step, or -1
  std::vector<std::int32_t> geometry_track_;  // by node: its Geometry track, or -1
  bool any_capture_ = false;
  struct Closures {
    std::mutex mutex;
    std::map<std::vector<std::uint32_t>, std::shared_ptr<const std::vector<std::uint32_t>>> by_seeds;
    // What a closure needs in a state no reader changes, by (closure, instant, steps):
    // the same for every clip starting at that instant (a lagged group's members).
    std::map<std::tuple<const void*, std::int64_t, bool>, std::vector<Memo>> needs;
  };
  std::shared_ptr<Closures> closures_ = std::make_shared<Closures>();
};

/// The build's check (resolve_tracks): EXPR_READ_CYCLE when clips need one
/// another's captures or ends at one instant. True, and nothing to do, for a
/// package with no captured read and no WarpClip.
bool check_captures(const schema::ScenePackage& package, std::span<const schema::SolvedInterval> solved,
                    std::span<const Predecessor> predecessors, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
