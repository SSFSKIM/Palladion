// The frame program's private half (C12 N1): what an opened scene holds, and the analysis of
// what varies. Reaches the evaluator's prepared state through scene_impl.h (the plan's D1), on
// N1's private include path; no public header of cpp/scene/include/ includes this file.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <future>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/opened_package.h"
#include "palladion/eval/property_set.h"
#include "palladion/ir/container.h"
#include "palladion/scene/clouds.h"
#include "palladion/scene/description.h"
#include "palladion/scene/frame_program.h"
#include "formulas.h"
#include "own_times.h"
#include "scene_impl.h"
#include "time_changes.h"

namespace palladion::scene::detail {

struct LayerTimes;   // layers.h
class StillTimes;    // still.h
class SharedLayers;
namespace S = palladion::schema;
using EvalImpl = eval::SceneEvaluator::Impl;
using eval::EvalStep;
using eval::EvaluatedNode;
using eval::EvaluatedScene;
using eval::PropertySet;
using eval::holds_over;
using eval::TimeChange;
using eval::TimeChanges;
/// The scene the steps and the writer read: a whole EvaluatedScene (the resident one), or a
/// worker's, which owns only the nodes with a step that can vary over the resident scene's nodes
/// (D6; entry 15's view, cpp/eval/src/scene_impl.h).
using Scene = eval::StepScene;

/// A span of Flicks (t0, t1]: a value can differ between instants t0 and t1 only if something
/// changes inside it; or all time.
struct Span {
  std::int64_t t0 = std::numeric_limits<std::int64_t>::min();
  std::int64_t t1 = std::numeric_limits<std::int64_t>::max();
  bool all() const {
    return t0 == std::numeric_limits<std::int64_t>::min() && t1 == std::numeric_limits<std::int64_t>::max();
  }
  /// The span between two instants, in either order (the question is symmetric: D5.4).
  static Span between(std::int64_t a, std::int64_t b) { return a < b ? Span{a, b} : Span{b, a}; }
};

// What a transform, paint and geometry step reads of its node's properties (varies.cpp, presence.cpp), besides, for a
// transform and a geometry step, its Choice.
using eval::kGeometryProps;
using eval::kPaintProps;
using eval::kTransformProps;

/// D19 at open (carry.cpp): the nodes under the view group, its read nodes, and whether the decision
/// holds for the package. With it on, D5's pass carries two flags down the tree where it carried one:
/// a step of a node under the group is *carried* where it would run again only because of what the
/// overlay header carries (the group's world transform and its inherited stroke scale), and such a
/// step varies only for a read node (Varies).
struct Carry {
  std::uint32_t group = eval::kWorldFrame;
  OpenCounts::Carry off = OpenCounts::Carry::NoViewGroup;  // On when the decision holds
  std::string why;
  std::vector<char> under;      // per node: strictly below the group (NodePrep::in_view); empty without one
  std::vector<char> read_node;  // per node: under the group and a read node (E3, W4, W5, closed upward)
  bool on() const { return off == OpenCounts::Carry::On; }
};
Carry carry_of(const EvalImpl& e, const OpenOptions& options);

/// The nearest node above or at both, or eval::kNone; and where `node` is in its space, by
/// the nodes' own transforms, which `local(node)` tells.
inline std::uint32_t holds_both(const EvalImpl& e, std::uint32_t a, std::uint32_t b) {
  return std::uint32_t(eval::common_above(a, b, [&](std::uint32_t m) { return e.nodes[m].parent; }));
}
inline eval::Mat4 among(const EvalImpl& e, const auto& local, std::uint32_t node, std::uint32_t above) {
  eval::Mat4 m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (std::uint32_t j = node; j != above; j = std::uint32_t(e.nodes[j].parent)) m = eval::multiply(local(j), m);
  return m;
}

/// The plan's D21: how the package's 3D objects go together in a frame's runs (Run3). Every frame has the same borders,
/// which is what lets frames share a run; no hash of a frame tells them. A run holds what shows of its objects, and one of
/// which nothing shows is not in the frame.
struct Parts3 {
  /// Objects of which nothing ever varies are a part wherever at least kShortest follow one another, of any length, since
  /// a frame shares it whole. All others go together in order, at most kMost to a part, since a frame in which one of
  /// them moves writes the whole part; fewer still ones than kShortest cost less there than their own part would.
  static constexpr std::uint32_t kShortest = 4, kMost = 32;
  struct Part {
    std::uint32_t begin = 0, end = 0;     // in `nodes`
    std::uint32_t first = 0, last = 0;    // its changes, in `changes`: when anything of it can change, disjoint, in order
    bool always = false;                  // not known when: written in every frame
  };
  using Change = TimeChange;
  std::vector<std::uint32_t> nodes;  // the Surfaces, in node order
  std::vector<Part> parts;
  std::vector<Change> changes;

  /// The parts' borders, from which nodes hold a step that can vary at some time.
  void part(std::span<const char> varies);
  /// The stretch of time around [t0, t1] over which nothing of part x changes; false where something does inside it.
  bool holds(std::uint32_t x, std::int64_t t0, std::int64_t t1, std::int64_t& from, std::int64_t& to) const;
};
/// What Around asks of a 3D draw beside the draw: its node, and what holds it in its own space at every shutter step.
struct Drawn3 {
  std::uint32_t node = 0;
  eval::Bounds box;
};
/// A draw of a run that shuts a space in (package.fbs Surface.closed): its place there, and the box round it in its own
/// space with the transform out of that.
struct Closed3 {
  std::uint32_t draw = 0;
  eval::Bounds local;
  eval::Mat4 world{};
};
/// What frames share of a part (D21): its run, by draw of it what Around asks, where the scene has a light it is for, and
/// its draws that shut a space in, with a box in the scene round each kTogether of them, which every frame looks through.
struct Shown3 {
  static constexpr std::size_t kTogether = 16;
  std::shared_ptr<const Run3> run;
  std::vector<Drawn3> drawn;
  std::vector<eval::Bounds> around;
  std::vector<Closed3> closed;
};
/// The run of a part with those of its draws drawn from both sides that the camera is in: `of`, the serial of the run that
/// frames with the camera elsewhere share, and which draws. The last one made is kept, as the camera is in the same things
/// for many frames.
struct Inside3 {
  std::uint64_t of = 0;
  std::vector<std::uint32_t> draws;
  std::shared_ptr<const Run3> run;
  bool is(std::uint64_t serial, const std::vector<std::uint32_t>& in) const { return of == serial && draws == in; }
};
/// It as the workers share it.
struct SharedInside3 {
  std::mutex mutex;
  Inside3 last;
};
/// Something of a frame over the stretch of time [from, to), over which nothing of it changes: a part's run (D21), or
/// what a card shows (D24).
template <class T>
struct Standing {
  std::int64_t from = 0, to = 0;  // none yet where they are equal
  std::shared_ptr<const T> made;  // null: nothing of it shows
  bool covers(std::int64_t t0, std::int64_t t1) const { return from <= t0 && t1 < to; }
};
/// It as the workers share it: the stretch made last. One that needs another stretch makes it in its place, and what
/// holds the old one keeps it.
template <class T>
struct SharedStanding {
  std::mutex mutex;
  Standing<T> last;
};

/// The plan's D5: per evaluation step of Impl::order, whether it can vary over a span. It is
/// static_path.cpp's pass with N1's differences: a read is followed by its channel instead of
/// carrying its source's time flag into its reader; a value's own time is its expression's own
/// Time leaf (validate's has_time, a read being a leaf); a clip's class is N1's (a ProgressClip
/// constant over its run when progress_clip_varies is false on those own-time facts, every other
/// clip moving: D3); anything unrecognised varies.
class Varies {
 public:
  /// `carry`: D19's analysis, when on (else D5's pass as at M3b; `every_step` is D19 off).
  /// `views`: the scenes of the views it shows. One at the scene's own time changes when its scene does.
  Varies(const EvalImpl& e, bool every_step, const Carry* carry = nullptr,
         std::int64_t unknown_read = -1, std::span<const OpenedScene::View> views = {});

  /// Scratch for one thread's queries (a worker's): sized once, cleared after each query.
  struct Scratch {
    // Per node with a step of ever() (node_slot_), its properties that vary; and at kShows (varies.cpp), where the
    // composition has a node that may be ordered by others, whether it is visible.
    std::vector<PropertySet> properties;
    std::vector<char> transform, paint, geometry;     // per node with a step of ever() (D6: a worker's state follows them)
    // D19: per such node, its transform and its paint carried only (what the header carries varies,
    // nothing else), and for a node outside the group the Visible or Opacity part of its paint.
    std::vector<char> transform_carried, paint_carried, paint_vo;
    std::vector<char> step;                 // per step of ever(), by its position there
    std::vector<signed char> read;          // per read: -1 not yet known, else 0 or 1
    std::vector<std::uint32_t> touched_reads;
    /// Of a package with time of its own (own_times.h), per domain, [0] the span asked about: what of the domain's time
    /// lies between its two instants, or over it. Empty in any other.
    std::vector<Span> own;
    struct Standing {  // where the domains stand at instants asked before
      std::int64_t t = 0;
      std::vector<Span> own;  // empty: none yet
    } standing[2];
  };
  Scratch scratch() const;

  /// The steps (positions in Impl::order, ascending) that can vary over `span`, whatever is present: between any two
  /// instants of it.
  void steps(Span span, Scratch& scratch, std::vector<std::uint32_t>& out) const;
  bool any(Span span, Scratch& scratch) const;

  // -- Presence (N1's presence row) ------------------------------------------------------------
  // A frame's description reads only what is present at it: the Screen 2D nodes it can draw and what
  // they read, the 3D scene, the camera. A step of ever() is *needed* at frame f when something present
  // at f reads it, directly or through what it feeds (a read, a parent's transform or paint, a node's
  // own properties), whatever its node shows; what nothing present reads is not run, and its value in a
  // worker's scene is stale until something needs it again. Known at open (index_presence) as epochs:
  // runs of frames over which the needed steps are the same, each a list of stretches of ever()'s slots.
  // A frame's set holds every step its instants need; it is closed under what a step reads, so a step
  // needed at f finds everything it reads up to date at f. Where what a step needs cannot be known at
  // open, presence is off: one epoch, every step of ever() needed at every frame.

  /// Made once at open, from the resident scene (whose values are the constants of every step that
  /// cannot vary). Called after the constructor; until then (and when off) one epoch needs everything.
  /// With `parts` (their borders made), when each part of the 3D objects changes, too.
  /// `in_space`: also of what stands in space and on cards, unless that takes too many stretches.
  void index_presence(const EvaluatedScene& resident, Parts3* parts = nullptr, bool in_space = true);
  bool presence() const { return presence_; }
  const std::string& presence_off() const { return presence_off_; }
  /// The epoch of a frame, and of the frame holding instant t.
  std::uint32_t epoch(std::int64_t frame) const;
  std::uint32_t epoch_at(std::int64_t t) const { return epoch(e_.grid.frame_at(t)); }
  std::uint32_t epochs() const { return std::uint32_t(epoch_first_.size()); }
  std::uint32_t ranges() const { return std::uint32_t(ranges_.size()); }
  /// The steps moving a scene from instant `from`, where every step needed there is up to date, to
  /// instant `to`: those needed at `to` that can vary between the two, and those needed at `to` that
  /// were not at `from` (their values are older), ascending.
  void steps(std::int64_t from, std::int64_t to, Scratch& scratch, std::vector<std::uint32_t>& out) const;
  /// The steps needed at instant t, ascending: what a scene copied from the resident scene runs at t.
  void needed(std::int64_t t, std::vector<std::uint32_t>& out) const;
  // A frame reads some of its values once, as its shutter opens (eval::read_at_opening), and with several steps none
  // stands there. Of what those values need, a frame needs what it needs of all.
  /// Whether one of them changes after t0 and by t1, both of one frame. It says so of more than does: of a curve on a card
  /// that moves, and of a track where a clip runs that a frame's opening and its steps see alike.
  bool opening_varies(std::int64_t t0, std::int64_t t1) const;
  /// Of the steps those values need at `to`, the ones that move a scene there from instant `from`, as steps() does, ascending; and
  /// all that they need at t.
  void opening_steps(std::int64_t from, std::int64_t to, Scratch& scratch, std::vector<std::uint32_t>& out) const;
  void opening_steps(std::int64_t t, std::vector<std::uint32_t>& out) const;
  /// Of the steps that place a frame's layers (eval's Impl::layer_run), the ones that can vary between instants `from` and `to`,
  /// ascending; and all of ever()'s. Whatever is present: a scene in which they ran at `from` stands at `to` once these have.
  void layer_steps(std::int64_t from, std::int64_t to, Scratch& scratch, std::vector<std::uint32_t>& out) const { part_steps(layers_, from, to, scratch, out); }
  void layer_steps(std::vector<std::uint32_t>& out) const { part_steps(layers_, out); }
  /// A stretch [begin, end) of ever()'s slots.
  struct Range {
    std::uint32_t begin = 0, end = 0;
  };
  /// Another part of the steps, asked as the layers' is: those at the places `run` of Impl::order, with all that they wait for among
  /// them (Impl::steps_of).
  std::vector<Range> part_of(std::vector<std::uint32_t> run) const;
  void part_steps(std::span<const Range> part, std::int64_t from, std::int64_t to, Scratch& scratch, std::vector<std::uint32_t>& out) const;
  void part_steps(std::span<const Range> part, std::vector<std::uint32_t>& out) const { steps_of(part, out); }
  /// Whether a step needed at `frame` can vary over `span`.
  bool any(std::int64_t frame, Span span, Scratch& scratch) const;
  /// Those steps, ascending: whatever instants of the span a scene goes between, all that it has to run are among them.
  void steps(std::int64_t frame, Span span, Scratch& scratch, std::vector<std::uint32_t>& out) const;
  /// Whether frames a and b need the same steps and none of them can vary over `span`.
  bool holds(std::int64_t a, std::int64_t b, Span span, Scratch& scratch) const;
  /// When something changes: from `first` until `last`.
  using Change = TimeChange;
  /// What makes nodes change in place, shape, opacity or in being shown, each by itself: the changes of their transform,
  /// paint and geometry steps and of all that those wait for. `always`: at every instant.
  struct Changes {
    bool always = false;
    std::vector<Change> at;  // in no order
  };
  std::vector<Changes> changes_of(std::span<const std::uint32_t> nodes) const;
  /// The steps that can vary and that a node's transform and its own properties wait for, theirs among them, ascending:
  /// run again at an instant in any scene, they place the node there.
  std::vector<std::uint32_t> placing(std::uint32_t node) const;
  /// The steps of `node` that can vary, and those that wait for them, one through another, ascending.
  std::vector<std::uint32_t> led_by(std::uint32_t node) const;

  /// Whether step s of Impl::order is needed at `frame` (one of ever() that is; the self-check's
  /// exemptions).
  bool needed_at(std::uint32_t s, std::int64_t frame) const;
  /// Per node, when it is present: the frames (half-open, merged; INT64_MIN and INT64_MAX unbounded)
  /// at some instant of which its own Visible and every ancestor's can be nonzero. Empty when off.
  using Frames = std::vector<std::pair<std::int64_t, std::int64_t>>;
  const Frames& present(std::uint32_t node) const { return present_[node]; }
  /// Per node, the frames at which its place in the paint order is read: where it is present, and where a node that
  /// may be ordered by it is (eval::Ordered::reach), whose place stands where this one is hidden. A layer's too, and all that
  /// it is within, where something that lies or stands on it is present: there how it stands is read as well.
  const Frames& placed(std::uint32_t node) const { return (placed_.empty() ? present_ : placed_)[node]; }
  /// Whether `node` is present at `frame` (always when off): where it is not, it is hidden at every instant of the frame,
  /// and nothing reads its visibility there (its paint step is not run for it).
  bool present_at(std::uint32_t node, std::int64_t frame) const;
  bool placed_at(std::uint32_t node, std::int64_t frame) const;
  /// Per node with a paint step of ever(), the frames at which its opacity and stroke scale are needed (what it and
  /// its subtree draw); at the other frames its paint step runs for its visibility alone, if at all. Empty when off.
  const Frames& opacity_needed(std::uint32_t node) const { return opacity_[node]; }
  /// OpenedScene::runs over [first, end) at `shutter`: neighbours (f - 1, f) are one run when
  /// they need the same steps and none of those changes from f - 1's opening to f's last instant.
  void runs(std::int64_t first, std::int64_t end, const eval::Shutter& shutter, std::vector<OpenedScene::Run>& out) const;
  /// Whether what surfaces send on is the same in frames a and b throughout. It was measured of the whole scene, and what is
  /// about to show changes it as well (eval's Impl::sent_goes_on).
  bool sent_alike(std::int64_t a, std::int64_t b, const eval::Shutter& shutter) const;

  /// Everything that makes a step vary by itself, joined over the steps and disjoint, in order of time: a span
  /// [t0, t1] at least a frame long varies (any) exactly when some change has first <= t1 and t0 < last. (A step
  /// clip's value changes every frame of its run, so a span a frame long inside the run always holds a change; a
  /// shorter one may not.) Empty with `always()` set: every span varies.
  const std::vector<Change>& changes() const { return changes_; }
  bool always() const { return always_; }

  /// Per step of Impl::order, what eval::Formulas takes: 0 where it never varies, else a label shared by
  /// the steps needed at the same epochs.
  std::vector<std::uint64_t> labels() const;
  /// Those that can vary at some time (over all time).
  const std::vector<std::uint32_t>& ever() const { return ever_; }
  /// Per node: whether some step of it can vary at some time.
  bool node_varies(std::uint32_t node) const { return node_varies_[node] != 0; }
  std::span<const char> nodes_varying() const { return node_varies_; }
  /// Per step: whether it can vary at some time.
  bool step_ever(std::uint32_t s) const { return ever_flag_[s] != 0; }
  /// Per node: whether its geometry's own expressions have a Time leaf (a read being a leaf).
  bool geometry_time(std::uint32_t node) const { return geometry_time_[node] != 0; }
  bool every_step() const { return every_step_; }

 private:
  friend class StillFinder;  // still.h: the same analysis, followed from what is drawn
  struct Track {  // per Impl::tracks, by N1's clip classes
    std::vector<std::int64_t> bounds;                            // clip starts and ends, sorted, unique
    std::vector<std::pair<std::int64_t, std::int64_t>> moving;  // [start, end) a moving clip changes, merged
    /// Each stretch of a step clip that copies its samples (D11) over which they differ from one frame to the next: its
    /// value is sample clamp(t - start, 0, end - start) / F (F = frame_start(1), as the evaluator reads it), so it
    /// changes exactly at start + kF, from `first` to `last`, and holds inside a frame. Sorted by `first`; `reach` is
    /// the latest `last` of this stretch and every one before it, so a query stops at the first back whose reach is
    /// behind the span.
    struct Stepped {
      std::int64_t start, first, last, reach;
    };
    std::vector<Stepped> stepped;
    std::vector<char> constant;  // per clip of the evaluator's track: a ProgressClip constant over its run
    std::vector<char> copied;    // per clip: its changes are all in `stepped` (step_runs read them)
  };
  struct ReadDeps {
    bool always = false;                 // another at every instant: a channel N1 has no rule for (D3), or one that goes by the time
    bool followed = false;               // the latter: `steps` are all else that it goes by, so presence can follow it
    std::vector<std::uint32_t> steps;    // positions in Impl::order
    std::vector<std::uint32_t> placed;   // nodes whose layout pose or travel the value folds in
  };

  /// A step clip's stretches of change, from its samples, into `out`; false where it has none to read (it is moving).
  bool step_runs(const eval::ClipEval& ce, const eval::TrackEval& tr, Track& out) const;
  /// The instants at which a track whose moving clips don't run can take another value.
  std::vector<std::int64_t> cuts_of(const Track& tr) const;
  bool clips_vary(const Track& tr, Span span) const;
  /// The span of node `node`'s own time that the query asks about.
  Span span_of(std::uint32_t node, Span span, const Scratch& scratch) const {
    return scratch.own.empty() ? span : scratch.own[e_.domain_of[node]];
  }
  /// Begins a query over `span`, or (`ends`) between its two instants alone: Scratch::own.
  void enter(Span span, bool ends, Scratch& scratch) const;
  const std::vector<Span>& standing(std::int64_t t, Scratch& scratch) const;
  bool placement_varies(std::uint32_t node, Span span) const;  // a layout key pose or a travel
  bool own_varies(std::uint32_t s, Span span, const Scratch& scratch) const;  // step s of Impl::order
  /// D22: when step s's own time changes it, where that is not at every instant; and whether it does over a span.
  std::optional<std::span<const TimeChange>> own_times(std::uint32_t s) const;
  bool time_varies(std::uint32_t s, Span span) const;
  bool read_varies(std::uint32_t r, std::uint32_t at, Span span, Scratch& scratch) const;
  /// Step ever()[slot]: whether it varies over the span, its flags set in `scratch`. `C`: D19's
  /// analysis (a node under the group, carried_), chosen once a query, so a package with none takes
  /// none of its tests per step.
  /// `forced`: it varies whatever its inputs (needed at the query's end and not at its start).
  template <bool C>
  bool step_varies(std::uint32_t slot, Span span, Scratch& scratch, bool forced = false) const;
  /// Whether step s of Impl::order was found varying in this query.
  bool reached(std::uint32_t s, const Scratch& scratch) const;
  template <bool C>
  void clear(Scratch& scratch) const;

  const Range* ranges_begin(std::uint32_t epoch) const { return ranges_.data() + epoch_at_[epoch]; }
  const Range* ranges_end(std::uint32_t epoch) const { return ranges_.data() + epoch_at_[epoch + 1]; }
  std::span<const Range> needs(std::uint32_t epoch) const { return {ranges_begin(epoch), ranges_end(epoch)}; }
  std::vector<Range> opening_at(std::uint32_t epoch) const;  // of them, those of the frame's opening
  bool same_ranges(std::uint32_t a, std::uint32_t b) const;
  template <bool C>
  void steps_in(std::span<const Range> at, std::uint32_t to, std::uint32_t from, Span span, Scratch& scratch, std::vector<std::uint32_t>& out) const;
  template <bool C>
  bool any_in(std::uint32_t epoch, Span span, Scratch& scratch) const;
  template <bool C>
  void clear_in(const Range* begin, const Range* end, Scratch& scratch) const;
  /// One epoch needing every step of ever(): presence off.
  void one_epoch();

  /// Of each step of Impl::order, those of ever_ that it waits for directly.
  std::vector<std::vector<std::uint32_t>> waits() const;

  const EvalImpl& e_;
  std::int64_t frame_period_ = 0;  // F: the evaluator's sample period for a step clip (frame_start(1))
  bool every_step_ = false;
  bool ordered_ = false;  // some node may be ordered by others
  // D19 (empty when off): per node, under the group, and a read node.
  std::vector<char> under_, read_node_;
  bool carried_ = false;  // a bit of under_ set: D19's analysis per step
  std::uint32_t group_ = eval::kWorldFrame;
  std::vector<Track> tracks_;
  std::vector<char> base_time_;      // per node * kPropertyCount: the base value has a Time leaf of its own
  std::vector<char> geometry_time_;  // per node: its geometry's expressions have a Time leaf of their own
  // D22: per step of Impl::order its stretch of own_times_, by own_at_, or -1 (nothing known). Empty without one.
  std::vector<std::int32_t> own_of_;
  std::vector<std::uint32_t> own_at_;
  std::vector<TimeChange> own_times_;
  std::vector<ReadDeps> reads_;
  std::vector<std::uint32_t> ever_;
  std::vector<char> ever_flag_;
  std::vector<char> node_varies_;
  std::vector<std::int32_t> node_slot_;  // per node: its place among the nodes with a step of ever_, or -1
  std::uint32_t node_slots_ = 0;
  void index_nodes();
  /// What a Content step or a Gradient step that paints with a SoftPicture follows (eval PictureWaits): the slots of
  /// ever() before it, and the nodes a layout pose or a travel may move. Per slot its place in `follows_`, or -1; empty
  /// without one.
  struct Follows {
    std::vector<std::uint32_t> slots, placed;
  };
  std::vector<Follows> follows_;
  std::vector<std::int32_t> follows_at_;
  const Follows* follows(std::uint32_t slot) const {
    return follows_at_.empty() || follows_at_[slot] < 0 ? nullptr : &follows_[std::size_t(follows_at_[slot])];
  }
  std::vector<Change> changes_;
  bool always_ = false;
  void join_changes();
  /// What makes step ever()[slot] vary by itself (join_changes' sources, step by step): its own
  /// changes into `out`, each in the time of the node it is of, and whether every span of the scene's time varies. `within`:
  /// of a frame's own instants alone, over which a step clip of a discrete property holds (eval ClipEval::holds) where the
  /// time is the scene's.
  bool own_changes(std::uint32_t slot, ChangesByTime& out, std::vector<std::uint32_t>& placed_seen, bool within = false) const;

  // Presence (index_presence): per epoch its first frame (epoch 0's INT64_MIN), its stretches of slots
  // (ranges_[epoch_at_[e], epoch_at_[e + 1])), and whether a step it needs varies at every instant.
  bool presence_ = false;
  std::string presence_off_;
  std::vector<std::int64_t> epoch_first_;
  std::vector<std::uint32_t> epoch_at_;
  std::vector<Range> ranges_;
  std::vector<char> epoch_always_;
  /// Each own change of a step that varies by itself over spans, with its slot, by `first` (runs).
  struct Tagged {
    std::int64_t first, last;
    std::uint32_t slot;
  };
  std::vector<Tagged> tagged_;
  // opening_steps' stretches of slots, and the changes of what is read, joined and in order of time.
  std::vector<Range> opening_;
  std::vector<Range> layers_;  // layer_steps'
  void steps_of(std::span<const Range> ranges, std::vector<std::uint32_t>& out) const;
  std::vector<Change> opening_changes_;
  bool opening_always_ = false;
  /// The same of the steps of each domain, in that domain's time; `reach`: the latest `last` up to and with this one.
  struct Own : Tagged {
    std::int64_t reach;
  };
  std::vector<std::vector<Own>> tagged_own_;
  OwnTimes times_;
  std::vector<Frames> present_;  // per node (present())
  std::vector<Frames> placed_;   // per node (placed()); empty where no node may be ordered by another
  std::vector<Frames> opacity_;  // per node (opacity_needed())
};

/// A resident node's overlay records, realized at first use (D8): its draws, whether they read a
/// curve that is not resolved (each frame that draws it is then refused), and whether they are
/// finite (finite_draws).
/// D19: a draw in view of a node whose world is not exact (OpenedScene::Impl::inexact) is written in its
/// plain form, which reads no world; whether a step takes it is decided per step (Writer::exceptional).
struct PlainForm {
  bool per_step = false;  // decided from the exact world at every step (outside the record's range, a
                          // path that is not complete, or a form that is not the switch's)
  bool switches = false;  // K5.d's switch applies (keeps_plain's kinds, non-empty bounds): `q` bounds it
  std::array<double, 4> q{};  // compare.h certifies_plain's q, from the locals below the group and the bounds
  /// The record's own factors below the group, which an exact draw of it reads as they are (none of
  /// them can change while the form is held): its width below the group (Writer::width_below_group),
  /// made for a draw in view; its record's range is within (else the form is per_step).
  double below = 0;
  bool has_below = false;
};

/// A resident node's records. D19: for a node whose world is not exact these are its plain form's
/// draws, realized only when a step first draws it plain; its form, which every step's decision reads,
/// is realized apart (in its run's RunForm), without the narrowing.
struct NodeRecords {
  std::vector<Draw2> draws;
  bool unresolved = false;
  bool finite = true;
  bool in_view = false;  // a draw of them is in view (Writer::header_of)
};

/// The whole overlay when nothing of it can vary (one step whatever the shutter steps), with the
/// nodes whose curves it reads unresolved, in paint order.
struct ResidentOverlay {
  OverlayStep step;
  std::vector<std::uint32_t> unresolved;
  bool finite = true;
  bool in_view = false;  // a draw of it is in view (Writer::header_of)
};

/// D19's half of a run of resident nodes (the run's nodes whose world is not exact): their places in
/// the run and their plain forms, made inline in place order (no form of its own per node, so a step's
/// decisions read them contiguously); of them, those decided per step; and the stretches (D19's kept
/// stretches) of at most kStretch consecutive places, each with the entry-wise largest q of its nodes
/// the switch applies to, which certifies them all at once. Made from the nodes' values when a frame
/// first reaches the run, before any of its records: a step whose decisions draw few of its nodes
/// plain realizes only theirs (Writer::run_span).
struct RunForm {
  std::vector<std::uint32_t> inexact;  // places in the run
  std::vector<PlainForm> forms;        // parallel to `inexact`
  std::vector<std::uint32_t> per_step;  // indices into `inexact`
  struct Stretch {
    std::uint32_t from = 0, to = 0;    // places
    std::uint32_t first = 0, last = 0;  // indices into `inexact`: its nodes the switch applies to among [first, last)
    std::array<double, 4> q{};
  };
  std::vector<Stretch> stretches;
};

/// A run of resident nodes the static paint walk always draws together (OpenedScene::Impl::walk):
/// their records' draws in paint order, realized when a frame first reaches the run (D19: when a
/// step first draws a long span of it plain).
struct RunRecords {
  std::vector<const Draw2*> draws;  // into the generation's NodeRecords
  std::vector<std::uint32_t> ends;  // per node of the run: the draws up to and including its own
  /// The run's nodes (by their place in the run) whose curves are unresolved: a walk that splits
  /// the run at a mover names them part by part.
  std::vector<std::uint32_t> unresolved;
  bool finite = true;
  std::vector<std::uint32_t> view_ends;  // per node of the run: its nodes up to and including it with a draw in view
};
inline constexpr std::uint32_t kStretch = 512;

/// The drawn geometry of a node whose geometry never varies (a constant inline path): narrowed
/// once for every worker.
struct ConstantGeometry {
  std::optional<GeometryRef> ref;
};

/// A once-realized object (D7): published by compare-and-swap (two workers may both make it; the
/// function is pure, and the loser's copy is dropped), read without a lock, immutable while held,
/// owned by its generation (Resident).
template <class T>
class Slot {
 public:
  Slot() = default;
  Slot(const Slot&) = delete;
  Slot& operator=(const Slot&) = delete;
  ~Slot() { delete p_.load(std::memory_order_relaxed); }
  const T* get() const { return p_.load(std::memory_order_acquire); }
  /// `made`, published if the slot is empty, else the object another worker published first.
  const T* publish(std::unique_ptr<T> made, bool& won) {
    const T* expected = nullptr;
    if (p_.compare_exchange_strong(expected, made.get(), std::memory_order_acq_rel, std::memory_order_acquire)) {
      won = true;
      return made.release();
    }
    won = false;
    return expected;
  }

 private:
  std::atomic<const T*> p_{nullptr};
};

/// One generation of the resident realizations (D7, D8). The opened scene holds the current one;
/// the control replaces it with an empty one. A worker reads the generation it loaded for a whole
/// frame, and the frame's description holds it, so emptying never frees what a held description
/// references (B13).
struct Resident {
  Resident(std::size_t nodes, std::size_t runs, std::size_t parts3, std::size_t cards)
      : records(new Slot<NodeRecords>[nodes]), geometry(new Slot<ConstantGeometry>[nodes]), runs(new Slot<RunRecords>[runs]),
        run_forms(new Slot<RunForm>[runs]), shared3(new SharedStanding<Shown3>[parts3]), inside3(new SharedInside3[parts3]),
        shared_cards(new SharedStanding<CardContent>[cards]), count(nodes) {}
  std::unique_ptr<Slot<NodeRecords>[]> records;        // per node with record_resident
  std::unique_ptr<Slot<ConstantGeometry>[]> geometry;  // per node with constant_geometry
  std::unique_ptr<Slot<RunRecords>[]> runs;            // per run of OpenedScene::Impl::walk
  std::unique_ptr<Slot<RunForm>[]> run_forms;          // D19: per such run
  std::unique_ptr<SharedStanding<Shown3>[]> shared3;   // D21: per part of OpenedScene::Impl::parts3
  std::unique_ptr<SharedInside3[]> inside3;            // and with the camera in some of it
  std::unique_ptr<SharedStanding<CardContent>[]> shared_cards;  // D24: per OpenedScene::Impl::card_roots
  Slot<ResidentOverlay> overlay;
  std::size_t count = 0;
  std::atomic<std::uint64_t> made{0}, dropped{0}, draws{0}, paths{0};
  std::atomic<std::uint64_t> forms_made{0};  // D19's run forms published (not counted in `made`)
};

/// A worker's hold on the generation it reads (D7), and on the opened scene: what a description
/// pins, its one reference (C12's rule: a later frame's describe writes no line another worker
/// writes). Each worker makes its own when it loads a generation, so the count a description takes
/// and drops is on a line only that worker and the description's consumer write, and the opened
/// scene's and the generation's counts are written once per worker and generation, not per frame.
/// The opened scene keeps it (Impl::resident_holds) while the generation is current and the worker
/// lives; a worker holds it weakly. Emptying the slots drops the opened scene's, so from then on
/// only the descriptions made from it (and a frame being described) keep the old generation alive,
/// whatever the workers do (no worker that never describes again holds one). Its own lines: the
/// block make_shared makes for it is aligned to them, its counts first.
struct alignas(128) ResidentHold {
  std::shared_ptr<const OpenedScene> scene;
  std::shared_ptr<Resident> generation;
  /// D21, D24: per part of the 3D objects the run that the worker's last frame shared, and per card what it showed. The
  /// worker's alone to read and write; a description that has one holds it by itself.
  mutable std::vector<Standing<Shown3>> held3;
  mutable std::vector<Inside3> inside3;
  mutable std::vector<Standing<CardContent>> held_cards;
};

/// The resident scene as a worker and the writer read it (D6): a view that owns no node over the
/// published resident scene's nodes (every place -1), so a write through it aborts in every build
/// (entry 15's rule) and the published scene is never passed by non-const reference. Its time and
/// reads are copies of the resident scene's, and its framed products (in_frame) are its own.
struct ResidentView {
  explicit ResidentView(const OpenedScene::Impl& o);
  EvaluatedScene shell;
  std::unique_ptr<Scene> view;
};

/// D6's shared place index, checked once at open in every build: every entry is -1 or below
/// `owned`, and no two nodes share a place. A bad entry aborts, naming the node and the numbers
/// (the subset scene reads place[i] with no check of its own).
void check_place(std::span<const std::int32_t> place, std::size_t owned);

}  // namespace palladion::scene::detail

namespace palladion::scene {

namespace detail {
class AroundCache;
struct ShaderPlan;
}

/// How much of a solid is seen from anywhere: its faces' areas along their normals, in its own space, those of a closed one at half. Seen along a way
/// w, it covers the sum of |face . w|; less than that where it has hollows. `rim`: points of it from the middle of its box, of which one is its
/// foremost nearly, whichever way it is seen. Of none, the ellipsoid in its box.
struct Facing {
  std::vector<std::array<float, 3>> faces, rim;
};

struct OpenedScene::Impl {
  std::shared_ptr<const eval::OpenedPackage> package;
  const eval::SceneEvaluator* evaluator = nullptr;  // the package's
  const detail::EvalImpl* e = nullptr;
  std::unique_ptr<detail::Varies> varies;
  OpenStages stages;
  OpenCounts counts;

  /// The scene's formulas (eval::Formulas), made when a worker first asks for several instants.
  mutable std::atomic<std::uint32_t> alone{0};  // frames of one instant described before that
  mutable std::once_flag formulas_once;
  mutable std::shared_ptr<const eval::Formulas> formulas_made;
  const std::shared_ptr<const eval::Formulas>& formulas() const;

  /// What the choice of the scene's kept layers goes by, and the pictures made of them (layers.h), at a worker's first
  /// frame with layers.
  mutable std::once_flag layers_once;
  mutable std::shared_ptr<const detail::LayerTimes> layer_times_made;
  mutable std::shared_ptr<detail::SharedLayers> shared_layers_made;
  void make_layers() const;
  void begin_layers() const;  // on a thread of its own, once: what the first frame needs of them only after it is evaluated

  /// The scene at `resident_time`, every step run; its `in_frame` empty. Never written after
  /// open returns (D6): a worker copies it, and a resident record reads it.
  detail::EvaluatedScene resident;
  std::int64_t resident_time = 0;

  // Tier 1's nodes, each in node order: the Surfaces in their parts, the cards' roots (a node may be both), lights, Densities and Lines.
  detail::Parts3 parts3;
  std::vector<std::uint32_t> card_roots;
  std::shared_ptr<const std::vector<detail::StillTimes>> card_times;  // when what each shows changes, in its own space
  std::vector<std::uint32_t> lights;
  std::vector<std::uint32_t> cutters;
  /// Where a surface lay when a mark that sticks to it was laid (eval's Impl::marks), by the mark's place there and the surface: from its
  /// own space to that of what holds both, or, of one that lies on what is copied, from the Copies'.
  /// One entry for each time that what holds of it changes, by when it does; one that lies `still` has the way to the mark's own space.
  struct Lain {
    std::int64_t since;
    bool still;
    eval::Mat4 way;
  };
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<Lain>> laid;
  std::vector<std::uint32_t> joints;  // the first of each body that several Surfaces bound, ascending
  std::vector<std::uint32_t> densities;
  std::vector<std::shared_ptr<const Facing>> shining;  // by node, of a solid that shines, else null (Writer::small_lamps)
  std::vector<char> shining_parts;  // whether a part of parts3 holds one: how it is drawn is then the camera's too, and no frame shares it
  /// Whether the evaluator's snapshots say what frames of this scene show: none knows of the balls that stand for small solids that shine.
  bool has_snapshots() const { return e->has_snapshots() && std::ranges::none_of(shining_parts, [](char x) { return x != 0; }); }
  std::vector<std::uint32_t> lines;
  /// Of those that are Clouds: its rows, and the cloud of them at the age 1, for one whose rows never change, else null; where all of it ever is, if its Age isn't 1 for good or its node says so; and of rows that move by samples
  /// alone, from where each has come, which is where it was first.
  struct CloudUse {
    std::shared_ptr<const Puffs> puffs;
    std::shared_ptr<const Cloud> cloud;
    std::optional<CloudBox> always;
    std::vector<std::array<float, 3>> from;
  };
  std::map<std::uint32_t, CloudUse> clouds;
  /// The Footage nodes, each with what is made again where its picture is another: by draw_slot and picture_slot, all that
  /// a step which follows it writes. A frame shows the picture of its opening at every step, and what is kept of a
  /// step may have been written after the picture had changed already, so no step that runs tells when it is to be written again.
  struct FootageUse {
    std::uint32_t node;
    std::vector<std::uint32_t> draws, pictures;
    std::vector<std::uint32_t> users;  // of a view: the nodes that paint with it
  };
  std::vector<FootageUse> footage;
  std::vector<OpenedScene::View> views;
  /// The scene's shaders (shaders.h); null in one without effects or shaders' materials.
  std::shared_ptr<const detail::ShaderPlan> shaders;
  /// Varying steps that gather numeric shader inputs on a surface or volume, in evaluation order.
  std::vector<std::uint32_t> shading_steps;

  // Paint order (D6). A mover is a node whose ZIndex, PaintRank or Order step can vary; every other
  // node keeps the resident scene's place at every instant, beside another node included
  // (eval::Ordered). `paint_list` is the skeleton: every node in the order the snapshot's paint()
  // visits it, visibility aside, each with the index just past its subtree (a hidden node skips its
  // subtree; what stands beside a node lies outside that), cut into segments: the roots' first, then
  // one per mover, holding the mover, its subtree and what stands beside it, with every mover cut out
  // of the segment it would sit in. With no mover (`order_static`) it is the one segment of the whole
  // order.
  bool order_static = false;
  struct Painted {
    std::uint32_t node = 0, end = 0;
  };
  std::vector<Painted> paint_list;
  struct Segment {
    std::uint32_t begin = 0, end = 0;            // in paint_list
    std::uint32_t walk_begin = 0, walk_end = 0;  // in walk
  };
  std::vector<Segment> segments;
  /// A place between two entries of the skeleton where movers can go: the position they go before,
  /// and its place among all such gaps in paint order (several can lie at one position: after a
  /// node's last child, after the node, after its parent).
  struct Gap {
    std::uint32_t at = 0, order = 0;
  };
  /// The constant nodes that stand side by side in one list (a node's children, the roots, or those
  /// on one side of a node), siblings[begin, end), sorted by ZIndex, PaintRank and node; a mover
  /// that joins them after c of them goes into the gap after the c-th, or `first`.
  struct Sibling {
    double z = 0, rank = 0;
    std::uint32_t node = 0;
    Gap after;
  };
  struct Table {
    std::uint32_t segment = 0, begin = 0, end = 0;
    Gap first;
    std::int32_t under = -1;  // the parent the list lies under: hidden, it hides them all; -1 for none
  };
  /// A mover, and the lists it can stand in: tables[mover_tables[places + k]], k the entry its Order
  /// picks (eval::Ordered::pick), 0 its own.
  struct Mover {
    std::uint32_t node = 0, segment = 0, places = 0;
  };
  std::vector<Mover> movers;
  std::vector<std::int32_t> mover_at;  // per node: its index in `movers`, or -1
  std::vector<Table> tables;
  std::vector<Sibling> siblings;
  static constexpr std::uint32_t kNoTable = 0xFFFFFFFFu;  // a list no frame paints
  std::vector<std::uint32_t> mover_tables;
  /// The paint walk, made once per segment from `paint_list` where visibility is constant (a node
  /// whose paint step never varies keeps the resident scene's): a frame reads the scene only for a
  /// node whose visibility can vary, and appends a run of resident nodes drawn together as one
  /// list. `at` is the item's first skeleton position, where a mover placed before it goes.
  struct Walk {
    enum class Kind : std::uint8_t {
      Run,    // `index`: a run of `runs`
      Node,   // `index`: a node always visible here (a varying Screen 2D node)
      Check,  // `index`: a node whose visibility varies: hidden, the walk goes on at `end`
    } kind = Kind::Run;
    std::uint32_t index = 0, end = 0, at = 0;
  };
  std::vector<Walk> walk;
  /// The presence row's walk: per epoch of the walk (its first frame; the first's INT64_MIN) the
  /// stretches of `walk` a frame visits, ascending (walk_ranges[walk_epoch_at[e], walk_epoch_at[e + 1])):
  /// every item but each outermost Check item (one inside no other's subtree) whose node is absent
  /// over the epoch (Varies::present), with its subtree. One epoch visiting all of it when presence is
  /// off. A frame reads no scene value of an item it does not visit.
  struct WalkRange {
    std::uint32_t begin = 0, end = 0;
  };
  std::vector<std::int64_t> walk_epoch_first;
  std::vector<std::uint32_t> walk_epoch_at;
  std::vector<WalkRange> walk_ranges;
  /// Per walk epoch, the stretches of `movers` placed over it (Varies::placed): each other is hidden at its every
  /// instant, it or an ancestor, and so is what could stand beside it, so nothing of its segment draws, and a frame
  /// places none of them
  /// (walk_movers[walk_mover_at[e], walk_mover_at[e + 1])).
  std::vector<std::uint32_t> walk_mover_at;
  std::vector<WalkRange> walk_movers;
  /// The walk epoch of `frame`, and its stretches of items and of movers.
  std::size_t walk_epoch(std::int64_t frame) const;
  std::span<const WalkRange> walk_at(std::size_t e) const {
    return {walk_ranges.data() + walk_epoch_at[e], walk_ranges.data() + walk_epoch_at[e + 1]};
  }
  std::span<const WalkRange> movers_at(std::size_t e) const {
    return {walk_movers.data() + walk_mover_at[e], walk_movers.data() + walk_mover_at[e + 1]};
  }
  std::vector<std::uint32_t> run_nodes;   // the runs' resident Screen 2D nodes, run after run
  std::vector<std::uint32_t> run_pos;     // each run node's skeleton position
  std::vector<std::uint32_t> run_starts;  // run r is run_nodes[run_starts[r], run_starts[r + 1])
  /// In a scene with groups, each run's stretches of nodes in one innermost group (eval Impl::group_of): the stretch's
  /// first place in the run, and the group. Run r's are run_groups[run_group_starts[r], run_group_starts[r + 1]).
  std::vector<std::pair<std::uint32_t, std::int32_t>> run_groups;
  std::vector<std::uint32_t> run_group_starts;

  /// Per node: its overlay records are resident (none of its steps can ever vary, and nothing
  /// else its records read can: a lattice's view group), realized at first use.
  std::vector<char> record_resident;
  /// Nothing of the overlay can vary: the whole overlay is one resident realization.
  bool overlay_resident = false;
  /// A resident node under the view group: its scene map (Impl::relative to the view group in
  /// the resident scene), made at open, since a realization at first use never writes the shared
  /// resident scene's framed products (D6). Index into `scene_maps`, or -1.
  std::vector<std::int32_t> scene_map_at;
  std::vector<eval::Mat4> scene_maps;

  /// D19: per node, whether its world transform, world bounds and stroke scale in a worker's or the
  /// resident scene can differ from the full evaluation's: a node under a moving view group that is
  /// no read node, whose transform and paint steps run only where something other than what the
  /// header carries varies. Empty: none (readers.h reads every node's).
  std::vector<char> inexact;
  /// Whether a bit of `inexact` is set: what chooses the writer's walk (a group under which every
  /// node is a read node holds the mask all clear).
  bool any_inexact = false;
  /// D19: the kept stretches of the walk's owned nodes (Node and Check items of inexact nodes that
  /// draw and have no resident records, consecutive in the walk, at most kStretch to a stretch):
  /// per node its stretch, or kNoStretch; stretch g is stretch_nodes[stretch_starts[g],
  /// stretch_starts[g + 1]). A worker keeps the maximum of their `q` (Kept::node_stretches).
  static constexpr std::uint32_t kNoStretch = ~std::uint32_t(0);
  std::vector<std::uint32_t> node_stretch;
  std::vector<std::uint32_t> stretch_starts, stretch_nodes;

  /// D6: per node, its place in a worker scene's own nodes (a node with a step that can vary), or
  /// -1, read from the resident scene; and the nodes a worker scene owns, in place order. Shared by
  /// every worker scene of the opened scene.
  std::vector<std::int32_t> place;
  std::vector<std::uint32_t> owned;
  /// Every node at -1: the place index of a view that owns no node (ResidentView).
  std::vector<std::int32_t> no_place;
  /// The same two of the scenes that a worker reads a frame's layers from (Varies::layer_steps).
  std::vector<std::int32_t> layer_place;
  std::vector<std::uint32_t> layer_owned;
  /// And of the scene that it reads the lights alone from (Worker::lights), with the steps that say how they shine, and how the
  /// things do whose light is sent on (Varies::part_steps).
  std::vector<detail::Varies::Range> light_steps;
  std::vector<std::int32_t> light_place;
  std::vector<std::uint32_t> light_owned;

  /// Per node: its place among the Screen 2D nodes that can vary, whose records a worker keeps
  /// between frames (D17), or -1.
  std::vector<std::int32_t> draw_slot;
  std::uint32_t draw_slots = 0;
  /// The draw slots of varying lattices: their records also read the view group's transform.
  std::vector<std::uint32_t> lattice_slots;
  std::int32_t view_transform = -1;  // the view group's transform step, or -1
  /// Per node: a draw in view (D18) whose records its own transform and paint steps do not
  /// rewrite: they mark it moved, and its writer keeps its records unless a property step ran on
  /// it or an ancestor below the view group, or an Opacity or Visible step on the group or above,
  /// since they were written (Kept). Not a lattice, a curve a frame may cut to the view, or a node with a
  /// layout pose or travel on its chain below the group (each reads what moves), and none that may stand beside another
  /// node (Node.order_by), itself or by what holds it: what fades it changes with its place.
  std::vector<char> moves_only;
  /// Per node: the view group or one of its ancestors (whose Opacity and Visible steps a draw in
  /// view reads; their transform and stroke scale are the header's).
  std::vector<char> above_view;
  /// By entity: the nodes a draw in view's placement composes (from just below the view group down
  /// to its node), which the comparison with production's world scales its bound by (compare.h);
  /// 0 for an entity not in view.
  std::vector<std::uint32_t> view_depth;
  /// The key views of the light from all round (around.h), found when a frame first needs them.
  std::shared_ptr<const detail::AroundCache> around;
  /// Per node a SoftPicture names: its place among them, by which a worker keeps its picture's content; else -1. Empty in
  /// a package without one.
  std::vector<std::int32_t> picture_slot;
  std::uint32_t picture_slots = 0;
  /// The nets at rest of its RestMeshes, by what the package holds of each.
  std::map<const schema::RestPlaces*, std::shared_ptr<const RestNet>> nets;
  /// Per node: its place among the nodes whose geometry step goes through the worker's memo (a
  /// source whose input list N1 states: D7), or -1.
  std::vector<std::int32_t> geometry_slot;
  std::uint32_t geometry_slots = 0;
  /// Per node: a drawn Path whose geometry step never varies, so its geometry is the resident
  /// scene's at every instant (a constant identity for the narrowing memo, a resident slot).
  std::vector<char> constant_geometry;

  /// The resident realizations' current generation (D7), replaced by the control.
  mutable std::mutex resident_mutex;
  mutable std::shared_ptr<detail::Resident> resident_set;
  std::shared_ptr<detail::Resident> empty_generation() const {
    return std::make_shared<detail::Resident>(e->nodes.size(), run_starts.empty() ? 0 : run_starts.size() - 1, parts3.parts.size(),
                                              card_roots.size());
  }
  mutable std::atomic<std::uint64_t> resident_epoch{0};
  mutable std::atomic<std::uint64_t> resident_emptied{0};
  /// SlotCounts over the scene's life (a generation's own counters are what it holds).
  mutable std::atomic<std::uint64_t> slots_made{0}, slots_dropped{0}, slots_draws{0}, slots_paths{0};
  /// The holds made on the current generation (detail::ResidentHold): one per worker that has read
  /// it and is alive. Emptied with the slots, and a worker's taken out when it ends.
  mutable std::vector<std::shared_ptr<const detail::ResidentHold>> resident_holds;
  /// The generation now, and its epoch (a worker loads it again when the epoch moved).
  std::shared_ptr<detail::Resident> generation(std::uint64_t& epoch) const {
    std::lock_guard lock(resident_mutex);
    epoch = resident_epoch.load(std::memory_order_relaxed);
    return resident_set;
  }
  /// A new hold on the generation now for a worker of `scene` (this one), kept here while the
  /// generation is current; and its epoch.
  std::shared_ptr<const detail::ResidentHold> hold(std::shared_ptr<const OpenedScene> scene, std::uint64_t& epoch) const;
  /// Takes the worker's hold (`held`, the one hold() gave it) out of resident_holds, when the
  /// worker ends: a description made from it keeps it.
  void release(const std::weak_ptr<const detail::ResidentHold>& held) const;

  /// The worker that describes the key views' scenes (worker.cpp), made for the first: its evaluated scene is large, and a
  /// film has few of them. Last here, so it ends while what it gives back its hold to is there.
  mutable std::mutex key_scenes_mutex;
  mutable std::shared_ptr<void> key_scenes;

  /// begin_layers's: it reads all of the above, so its end is waited for before they go.
  mutable std::once_flag layers_begun;
  mutable std::future<void> layers_making;
};

}  // namespace palladion::scene
