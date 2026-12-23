// StepTrail (C3 V7; package.fbs StepTrail and BakedTrail): the history of a baked step track,
// drawn over an integer range. Manim's TracedPath is one: its traced point is the step of a
// step clip on a hidden holder, and the trail draws that track's samples.
//
// The build's trail stage (bake_trails, after the step clips and before the morphs) joins
// the track's samples into one hash-addressed polyline, Baked.trails: components 0 and 1 of
// samples 1.. of each clip in time order, the first point doubled. Its point j (j >= 1) is the
// trail's j-th sample overall and point 0 is point 1 again, so segment j joins point j - 1 to
// point j and segment 1 is the degenerate one.
//
// At time t the trail is a range of that polyline (trail_range), never its points: c, the
// samples reached by t, counts each clip that ended at or before t whole, and of the clip
// that spans t its k = floor((t - start) / frame) in integer Flicks; the range is segments
// max(1, c - keep + 1)..c, nothing when c = 0. At a shutter step inside a clip (t not a
// frame's start) a head point follows: the holder's playback value there, sample k mixed
// with sample k + 1 as the clip's own playback mixes them (bake.h sample_step). So a frame's
// evaluation is O(log clips) whatever the trail's length, and the points are made only where
// something draws them partly (materialise_trail). A trail shown whole (segments 1 to the
// last, no head point) is drawn by its resource's hash.
//
// Bounds. The node's local bounds are the whole polyline's, at every instant: K5.d's switch
// and culling read a superset, which only sends a draw past the switch early. A box read by
// another node takes the drawn window's box, head point included (NodeGeometry::window_bounds),
// filled only for a trail some box read of the package names: from a prefix table of the
// points' boxes made at creation when `keep` is 0 (O(1) a frame), else by a scan of the
// window (O(keep)). A read through a transform that mixes x and y takes the window's points
// instead (reads.cpp), O(the window's samples) a read.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/time.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// One clip of a trail's track as the range reads it: its solved span and its bake's sample
/// spacing (a frame) in Flicks, its samples N (the frames of its span), the samples of the clips
/// before it, and its bake (null where the step stage has not written it yet).
struct TrailClip {
  std::uint32_t clip = 0;  // its index in the track
  std::int64_t start = 0, end = 0, step = 0;
  std::uint64_t samples = 0, before = 0;
  const schema::BakedTrackData* data = nullptr;
  /// Its samples are copied over each frame (bake.h step_copies; a held clip): no head point mixes
  /// toward the next one, so a shutter step inside frame k draws what frame k's start draws.
  bool copies = false;
};

/// What an evaluator holds of a StepTrail node, made once at its creation (prepare_trail).
struct TrailPrep {
  std::uint32_t track = 0, keep = 0;
  schema::PropertyId property = schema::PropertyId::Translation;
  std::vector<TrailClip> clips;  // in time order, disjoint
  std::uint64_t total = 0;       // the trail's samples: its polyline holds total + 1 points
  /// Baked.trails names its polyline. Under EvaluatorOptions::defer_missing_bakes a package not
  /// through the trail stage yet has none: the trail then draws nothing and its bounds and any
  /// box over it are NaN, so nothing stands in for what is not baked.
  bool baked = false;
  ir::Hash resource;                      // the polyline's, when baked
  const schema::PathData* data = nullptr;  // the polyline, in the package's bytes
  std::span<const double> points;          // its x, y per point
  Bounds whole;                            // every point's box: the node's local bounds
  bool window = false;                     // a box read of the package names it: window_bounds kept
  /// With `window` and keep 0: per point j, the box of points 0..j (min x, min y, max x, max y).
  std::vector<std::array<double, 4>> prefix;
};

/// A trail's drawn range at an instant: segments first..last of its polyline (first >= 1), and
/// the head point's LineTo, if any.
struct TrailRange {
  ir::Hash resource;
  const schema::PathData* data = nullptr;
  std::span<const double> points;
  std::uint64_t first = 0, last = 0, total = 0;
  std::optional<std::array<double, 2>> head;
  /// Drawn by its resource's hash: every segment and no head point.
  bool whole() const { return first == 1 && last == total && !head; }
};

/// The range of `prep`'s trail at `t` (Flicks); nothing when no sample has been reached (c = 0)
/// or the trail is not baked. Pure: any thread, any order.
std::optional<TrailRange> trail_range(const TrailPrep& prep, std::int64_t t);
/// The same for node i of an evaluator (`n` its evaluated node), which N1's writer calls; nothing
/// for a node that is not a StepTrail.
std::optional<TrailRange> trail_range(const SceneEvaluator::Impl& e, const EvaluatedNode& n, std::uint32_t i,
                                      std::int64_t t);
/// The range an evaluated node holds (NodeGeometry's Trail fields), as trail_range made it.
std::optional<TrailRange> held_range(const TrailPrep& prep, const NodeGeometry& geometry);
/// Exactly the range as a path: point first - 1, LineTo points first..last, then the head
/// point's LineTo, in doubles. Pure.
std::shared_ptr<const EvaluatedPath> materialise_trail(const TrailRange& range);
/// The range's box in local units, head point included (window_bounds); empty for no range.
Bounds trail_window_bounds(const TrailPrep& prep, const std::optional<TrailRange>& range);
/// The range written into an evaluated node's geometry (kind Trail): the hash, the segments, the
/// head point and, for a trail some box read names, the window's box.
void set_trail_geometry(const TrailPrep& prep, const std::optional<TrailRange>& range, NodeGeometry& out);

/// Why a StepTrail is refused at load: the code and the message (without the node's name).
struct TrailProblem {
  const ir::DiagnosticCode* code = nullptr;
  std::string message;
};
/// Node `node` (a Path2D whose source is a StepTrail) of `package` as an evaluator holds it,
/// after check_trails passed: its track's clips by their solved spans, in time order and
/// disjoint, each with its bake (`bake(track, clip)`, null where none is written); its polyline
/// (Baked.trails), a PathData of one MoveTo then LineTos holding the track's samples plus one
/// points, each held by float32 (TRAIL_SAMPLE_UNREPRESENTABLE otherwise). A package without the
/// polyline is refused unless `defer` (EvaluatorOptions::defer_missing_bakes). Nothing, with
/// `why`, when refused (PACKAGE_INVALID unless named).
std::optional<TrailPrep> prepare_trail(
    const ir::Container& package, std::uint32_t node, const FrameGrid& grid,
    const std::function<const schema::BakedTrackData*(std::uint32_t, std::uint32_t)>& bake, bool defer,
    TrailProblem& why);

/// The structural rules (validate.cpp calls it at validation and at load), PACKAGE_INVALID
/// unless named: a StepTrail's track exists, is not of its own node, holds at least one clip
/// (an empty track has no sample to double), holds only StepClips, and its property has two or
/// more components; a TrimStart or TrimEnd off its default, a track on either or on DashOffset,
/// a Dash, or a clip on its Geometry track (a WarpClip) is SCHEMA_MEMBER_UNIMPLEMENTED; and
/// Baked.trails, where present, is sorted by node, one entry per node, each a StepTrail naming a
/// resource. True when none fails.
bool check_trails(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The trail stage's output for one node: its polyline as a PathData FlatBuffer.
struct TrailBaked {
  std::uint32_t node = 0;
  std::vector<std::uint8_t> data;
};
/// The trail stage (ir::bake_stage, after the step clips): one polyline per StepTrail node,
/// sorted by node, from its track's baked samples (Baked.tracks) and nothing evaluated. Nothing,
/// with the diagnostics, for a track whose clips are not in time order or overlap, a clip whose
/// bake is missing or does not hold one sample per frame of its span and its start
/// (PACKAGE_INVALID), or a sample float32 cannot hold (TRAIL_SAMPLE_UNREPRESENTABLE, naming
/// the trail, its clip, the sample of how many and the component). Empty for a package with no
/// StepTrail.
std::optional<std::vector<TrailBaked>> bake_trails(const schema::ScenePackage& package,
                                                   const PackageResources& resources, ir::Diagnostics& diagnostics);

/// Which StepTrail's geometry a read can take, before the trail stage has written any: a box
/// read whose subtree holds a StepTrail, or a read whose value is computed from one that can,
/// through what it reads (reads.h read_sources, then the reads of each source's values and
/// geometry, transitively). Made once per package; `of` answers per read, so a stage asks it of
/// each read it is about to take (the step stage's refusal, a spring's).
class TrailReach {
 public:
  explicit TrailReach(const schema::ScenePackage& package);
  /// Whether the package holds a StepTrail (otherwise `of` answers nothing at once).
  bool any() const { return !trails_.empty(); }
  /// A StepTrail whose geometry Composition.reads[`read`] can take (the first the walk finds), or
  /// nothing. Single-threaded.
  std::optional<std::uint32_t> of(std::uint32_t read) const;
  /// The same for any read by what it names: one the external step stage first meets in a query.
  std::optional<std::uint32_t> of(const ReadAt& read) const;

 private:
  const schema::ScenePackage* package_ = nullptr;
  std::vector<char> trails_;  // per node: a StepTrail; empty without one
  Graph graph_;
  std::vector<std::vector<std::uint32_t>> content_;  // each node's children but for clips and masks
  std::unique_ptr<const ValueRoots> roots_;
};

}  // namespace palladion::eval
