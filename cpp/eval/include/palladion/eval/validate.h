// The build stage that validates a package's expressions and binding times
// (root I2; C1 FD3 step 2, FD4).
//
// - The scene's ExprGraph is checked against the operation table (expr_graph.h).
// - Every expression a field names is checked for its consumer: a scalar that does
//   not depend on a loop variable outside its loop, reading only the domain
//   parameters the consumer defines (a ParametricCurve's t, a ParametricSurface's u
//   and v, a rate function's progress, an ExprClip's clip-local time, a
//   ProgressClip's progress, current value and elapsed seconds, a WarpClip's
//   progress and point, a StepClip's progress, previous sample, elapsed seconds and
//   frame period (C3 AD13);
//   none elsewhere), and holding a captured read only in a ProgressClip's value,
//   a WarpClip's map or a StepClip's step, which have a start to take it at (C3 AD7).
// - A node's binding time (Constant or Time) is computed transitively, through reads too.
// - Every field marked `baked_sink` in the schema is baked by a stage that does not
//   evaluate the scene, so its value may vary with time but may not read another node
//   (SCHEMA_MEMBER_UNIMPLEMENTED): every ExprRef inside a table or union field's value,
//   or the node a field naming ExprGraph nodes directly holds (a rate). The walk is
//   driven by the attribute through the binary schema, so a sink added to the schema
//   needs no code here. A StepClip's step is baked too and is no such sink: the step
//   stage evaluates it with its reads (C3 AD13).
// - A Glyph's Choice (C3 AD9) is refused on any other node kind, when it varies with
//   time on a glyph whose geometry a WarpClip writes, and as a constant that selects
//   no item (not an integer from 0 to the number of the glyph's alternates).
// - V8's layout members (C3 Z6) are build input the layout stage bakes: their structure
//   is checked, poses and travels included. A node that states avoid (package.fbs Avoid)
//   has well-formed members and is no container nor an item in a flow, a pose with no
//   sets is a re-choice of such a node (or a container's re-layout that changes
//   nothing).
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/reads.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"

namespace reflection {
struct Object;
struct Field;
}  // namespace reflection

namespace palladion::eval {


/// What a read may not name beyond its shape (read_entry_invalid, reads.h): the one rule for a
/// Composition.reads entry (validate_expressions refuses it by name) and for a read the external
/// step stage first meets in a query (step_bake.h). A read whose node is out of range is Fine
/// here (the shape's to refuse).
enum class ReadRule : std::uint8_t {
  Fine,
  ChoiceNotGlyph,         // a Choice read of a node that is not a Glyph or a redraw slot (C3 AD9)
  BoxHoldsViewGroup,      // a box of a node that holds Composition.view_group: it takes in the camera's content
  UnframedUnderViewGroup,  // a World or box read of the group or under it, in world coordinates
  FramedOutsideViewGroup,  // the same, framed at a node that is neither the group nor under it
};
ReadRule read_rule(const schema::Composition& comp, std::uint32_t node, schema::ReadChannel channel,
                   schema::PropertyId property, std::uint32_t frame);

/// Adds PACKAGE_INVALID or SCHEMA_MEMBER_UNIMPLEMENTED diagnostics, and MORPH_ENDPOINT for a
/// node that draws a captured outline on the other side of the view group from one of its ends
/// (Composition.view_group); true when none.
bool validate_expressions(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);
/// The same with the package's resources, which bind its Sampled tables where a value is
/// evaluated at build (a constant Choice, check_choices); with `deferred`, the glyphs whose
/// constant Choice it could not evaluate there (check_choices), for check_deferred_choices; and with
/// `order`, the read graph it made, as below.
bool validate_expressions(const schema::ScenePackage& package, ir::Diagnostics& diagnostics,
                          const PackageResources& resources, std::vector<std::uint32_t>* deferred = nullptr,
                          std::optional<ReadGraph>* order = nullptr);
/// What validation makes of a package's expressions on its way, for the evaluator, which needs the same: the graph,
/// its tables not bound (bind_tables), and what its check found of each node (validate); the facts through reads
/// (facts_through_reads: the binding times, K1.e); and the read graph (read_graph). Each a pure function of the
/// package's composition. Empty where the package has none or fails before they are made.
struct CheckedExpressions {
  Graph graph;
  std::vector<NodeFacts> facts, through;
  std::optional<ReadGraph> order;
};
/// The same, keeping them in `made`.
bool validate_expressions(const schema::ScenePackage& package, ir::Diagnostics& diagnostics,
                          CheckedExpressions& made, const PackageResources* resources = nullptr);

/// The narration clips (Composition.narrations, C1 K9): each names a blob in range whose role
/// is "narration", and a Leaf interval under Timing.root whose min, preferred and max are its
/// duration (> 0) rounded up to the frame grid. Adds PACKAGE_INVALID naming the clip; true when
/// none. That two clips do not overlap needs the solve: check_narration_overlap, after it.
bool check_narrations(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Refuses two narration clips whose solved spans (`solved`, parallel to Timing.intervals, in
/// frames) overlap: mixing is not defined yet. NARRATION_OVERLAP names both and the frames.
bool check_narration_overlap(const schema::ScenePackage& package, std::span<const schema::SolvedInterval> solved,
                             ir::Diagnostics& diagnostics);

/// The generated video clips (Composition.generated, C3 AD12): each has a `key` in C6's asset
/// id grammar (is_asset_id) that no other clip has, a duration > 0, a Leaf interval under
/// Timing.root whose min, preferred and max are that duration rounded up to the frame grid, and,
/// when bound (`file` present), a file whose blob is in range with the role "generated-video", whose
/// frames, rate and size are positive and whose colour is specified (H.273's 2 and 0 are not). `interpolated`
/// is such a file of the role "interpolated-video" with no sound, `first` and `last` blobs of the role
/// "conditioning-frame", and each only beside `file`. Adds PACKAGE_INVALID naming the clip's index and key; true when none. Clips may overlap.
bool check_generated(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The sound effects (Composition.sounds, C7): each names a blob in range and an interval under Timing.root, at an offset
/// and a gain a mix can take, and ends, goes round, fades and follows a Tracker as one can. Otherwise PACKAGE_INVALID, one diagnostic for each.
bool check_sounds(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The videos that stand in the picture (C7; package.fbs Footage, ImagePaint.footage): each a bound generated clip or a file,
/// and an ImagePaint an image or one of those. Otherwise FOOTAGE_INVALID.
bool check_footage(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// C6's asset id grammar (the materializer's `Checker.asset_id`, formats/_check.py): one or more
/// '/'-separated segments of [a-z0-9][a-z0-9._-]*, at most 200 characters in all, no segment
/// ending in ".json".
bool is_asset_id(std::string_view id);

/// A Glyph's Choice (C3 AD9), given the graph's binding times through reads (`through`,
/// facts_through_reads', indexed as `graph`): PACKAGE_INVALID naming the node when it varies
/// with time on a glyph whose Geometry track holds a WarpClip (the clip's geometry holds after
/// it, and belongs to one item), and when its constant value is neither -1 (empty) nor an integer
/// from 0 to the number of the glyph's alternates. A constant is checked where the build can evaluate it:
/// a Constant, or an expression of constants and of Property reads of constants, transitively, its Sampled
/// tables bound from `resources` when given. One that reads a world or a box is not (those need
/// the layout and the typeset outlines, which come after validation): its glyph is appended to
/// `deferred`, for check_deferred_choices. validate_expressions calls it; true when it adds
/// nothing.
bool check_choices(const schema::ScenePackage& package, const Graph& graph, std::span<const NodeFacts> through,
                   ir::Diagnostics& diagnostics, const PackageResources* resources = nullptr,
                   std::vector<std::uint32_t>* deferred = nullptr);

/// The deferred constant choices of `glyphs` (validate_expressions' `deferred`), on `package` laid out and
/// typeset: each evaluated, and refused as check_choices refuses one at validation where it
/// names neither an item nor explicit empty. A glyph the typeset stage has not bound is skipped
/// (the entity stage refuses it) and, with `unchecked`, listed there: still owed a check. The build's bake stage calls it;
/// true when it adds nothing.
bool check_deferred_choices(const ir::Container& package, std::span<const std::uint32_t> glyphs,
                            ir::Diagnostics& diagnostics, std::vector<std::uint32_t>* unchecked = nullptr);

/// Which fields are baked sinks. The build's rule is the schema's `baked_sink`
/// attribute; a test passes another to show the walk honours whatever field the
/// rule names, a table-valued one or one naming ExprGraph nodes directly.
using SinkRule = std::function<bool(const reflection::Object& table, const reflection::Field& field)>;
bool validate_expressions(const schema::ScenePackage& package, ir::Diagnostics& diagnostics, const SinkRule& is_sink);

/// The fields that name ExprGraph nodes themselves, as "Table.field": ExprRef.outputs
/// and the node indices of ParametricCurve, ParametricSurface, Tween.rate, LayoutPose.rate
/// and LayoutTravel.rate. A
/// sink is one of these, or a table or union field holding ExprRefs.
std::vector<std::string> direct_expression_fields();

/// Every field of the schema marked `baked_sink`, as "Table.field".
std::vector<std::string> baked_sink_fields();

// C3's schema members (C3 AD6-AD9) reach the engine milestone by milestone; until a
// member is evaluated, the validation stage refuses every use of it by
// SCHEMA_MEMBER_UNIMPLEMENTED, naming it, so a package that uses one never renders
// wrong. V1's members are all evaluated now, and so are V2's (trim, dash and warps;
// captured outlines; glyph nodes): validate_expressions calls V2's checks (check_path_ops,
// check_outlines, check_glyph_nodes in their own headers).

/// Adds SCHEMA_MEMBER_UNIMPLEMENTED with `message`; returns false.
bool unimplemented(ir::Diagnostics& diagnostics, std::string message);

/// What a PathSwitch refuses (package.fbs), and C3's redraw floor (PathChoice, SampleMode): what PathChoice refuses, PACKAGE_INVALID naming
/// the slot: an alternate whose PathData has no points; a value that is not finite in an alternate's place or
/// points; on the Path2D a dash, a trim_mode other than Proportion, a TrimStart or TrimEnd base off its
/// default, or a TrimStart, TrimEnd, DashOffset or Geometry track with a clip; on a slot's Choice a clip that is not a StepClip, and a StepClip sample (Baked.tracks) that is
/// not an integer from 0 to the number of alternates. A StepClip whose sample_mode SampleMode does not declare
/// is PACKAGE_INVALID too (the container's load refuses it first). What reads points or samples runs where
/// `resources` is given. Every boundary a package crosses into a reader runs it: validate_expressions (the
/// build's validation and the scene evaluator's creation, with the Choice's base, check_choices), the range
/// evaluator's creation, and the build's publication (PackageBuild::finish), so a member a stage writes after
/// validation is checked too. True when it adds nothing.
bool check_redraw_slots(const schema::ScenePackage& package, ir::Diagnostics& diagnostics,
                        const PackageResources* resources = nullptr);

/// What check_redraw_slots' points scan found of the resources it read (PackageResources::points): the
/// scan of a resource, that its PathData's points are all finite, is a pure function of the resource's
/// bytes, so a resource found so need not be scanned again where its bytes are known to be the same:
/// by index within one build (a PackageBuild's resources never change), by hash across a process's
/// loads of packages verified in full (hashed_points_memo). Only a resource found finite is marked; a
/// bad one is scanned, and refused, every time.
struct PathPointsMemo {
  std::function<bool(std::uint32_t)> finite;  // resource r was found so before
  std::function<void(std::uint32_t)> mark;    // it is found so now
};
/// A memo over the process's set of resource hashes found finite, for `container` verified in full
/// (ir::Verify::Full: its bytes are the bytes its hashes name); nothing for any other container.
std::optional<PathPointsMemo> hashed_points_memo(const ir::Container& container);
/// Resources the points scan has read in this process, for tests.
std::uint64_t points_scans();

}  // namespace palladion::eval
