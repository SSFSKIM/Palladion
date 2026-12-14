// Trim, dash and warp applied to a node's realized control points (C3 V2, composite AD8).
// Owner: C3's V2. The order on a path: its source's points, then warps; the dash pattern is laid
// along the whole path, and the trim cuts what it leaves (cpp/curve trim.h, dash.h).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "palladion/curve/dash.h"
#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The validation stage: a trim mode and a dash's numbers (a pattern's lengths, Manim's ratio
/// and count, and a dash length: not negative, finite, and not beside a pattern). A WarpClip's shape, and
/// that its node has control points of its own, is check_tracks' (tracks.h).
bool check_path_ops(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// What a node's kind declares of its path operations: a Path2D's trim mode and dash, read from
/// it (the Path2D overload of prepare_path_ops); a Glyph's outline is trimmed by proportion of
/// curves and has no dash (C3 AD8, package.fbs TrimStart).
struct PathOpsSpec {
  curve::TrimMode mode = curve::TrimMode::Proportion;
  const schema::Dash* dash = nullptr;
};

/// What a node declares of trim and dash, read once.
struct PathOpsPrep {
  /// False when the path is drawn as its source: no dash, and TrimStart and TrimEnd neither
  /// set nor tracked (`tracked` covers TrimStart, TrimEnd and DashOffset).
  bool any = false;
  curve::TrimMode mode = curve::TrimMode::Proportion;
  bool dash = false;
  bool manim = true;  // Manim's DashedVMobject, else the general pattern
  curve::ManimDash manim_dash;
  /// Above 0, Manim's DashedLine: `manim_dash.count` is not read, and the count is taken anew
  /// from each source path (curve::manim_dash_count).
  double dash_length = 0;
  std::vector<double> pattern;
  /// The last path drawn, kept for a source and values that repeat (a static or held trim).
  struct Cache;
  std::shared_ptr<Cache> cache;
  /// The spline of each constant source the operations cut (C3 V7's lift 1; prepare_ops_source):
  /// made at prepare and only read after it, so the threads that evaluate frames share it unlocked.
  struct SourceSpline;
  struct PreparedSource {
    std::shared_ptr<const EvaluatedPath> source;  // held, so its address names it
    std::shared_ptr<const SourceSpline> spline;
  };
  std::vector<PreparedSource> sources;
};
bool prepare_path_ops(const PathOpsSpec& spec, const schema::Node& node, bool tracked, PathOpsPrep& out,
                      const std::string& node_name, std::int32_t node_index, ir::Diagnostics& diagnostics);
/// A Path2D's: its dash checked (PACKAGE_INVALID), then the spec of its trim mode and dash.
bool prepare_path_ops(const schema::Path2D& path, const schema::Node& node, bool tracked, PathOpsPrep& out,
                      const std::string& node_name, std::int32_t node_index, ir::Diagnostics& diagnostics);
/// Makes, after prepare_path_ops, the spline (and the arc lengths the operations read) of `source`, a
/// path the evaluator holds for its life (a path resource's points; a SampledCurve's, or an ExprPath's
/// realized once at prepare): apply_path_ops given that object cuts it without making them again at
/// each instant its trim changes.
void prepare_ops_source(PathOpsPrep& ops, std::shared_ptr<const EvaluatedPath> source);
/// Whether `node` draws as its source at this instant: no path operation, or no dash and a range
/// [TrimStart, TrimEnd] with TrimStart <= 0 and TrimEnd >= 1 (a NaN end is never that).
/// apply_path_ops then returns the source itself, and a path resource is drawn by its hash.
bool draws_as_source(const PathOpsPrep& ops, const EvaluatedNode& node);
/// The path to draw, from `source` (local units, verbs kept) and `node`'s TrimStart,
/// TrimEnd and DashOffset; empty verbs draw nothing, and a NaN end or a Manim dash of count 0
/// is empty and complete whatever the source. Both ends clamp to [0, 1]; then where TrimEnd <
/// TrimStart the path is the one at TrimEnd = TrimStart (C3 V1): the equal range at its start.
/// Undashed, on a source with a curve, that is a degenerate curve there, which a reader of its
/// points or box reads as that point; under a dash it is what equal ends give (nothing in a gap).
/// A Manim count above 2^20 is refused at build. With a dash length the count is the source's
/// (its chord before the trim, so a reveal does not recount), and one above 2^20 draws no dash:
/// empty verbs, as complete as the source, so the frame is drawn; that holds for a path with no
/// curve too, whose moves are otherwise left as they are. A general pattern that would make more
/// than 2^20 dashes on the frame's path gives a path marked incomplete, which no snapshot draws.
/// `source` is the path the evaluator holds shared: the cache keeps it rather than a copy and
/// recognizes it by identity on the next step. Where draws_as_source holds, `source` itself.
std::shared_ptr<const EvaluatedPath> apply_path_ops(const PathOpsPrep& ops,
                                                    const std::shared_ptr<const EvaluatedPath>& source,
                                                    const EvaluatedNode& node);
/// A PathData resource as an EvaluatedPath.
EvaluatedPath evaluated_path(const schema::PathData& data);

/// A warp's map at one shutter step: a point in embedding coordinates to its image.
using WarpMap = std::function<std::array<double, 2>(double x, double y)>;
/// `start` captured at the clip's start in local units, `start_to_embedding` the
/// node's transform into its embedding's coordinates then; local-unit geometry out.
/// The points go into the embedding by that transform's 2D affine (its x and y rows),
/// are warped there under the carried handle rule (curve/warp.h: lines and quadratics
/// come out as cubics), and come back by the affine's inverse, so the node's transform
/// at any later time carries the warped shape. Where the affine cannot be inverted (its
/// determinant m[0] * m[5] - m[1] * m[4] is zero or not finite) the result is empty.
EvaluatedPath apply_warp(const EvaluatedPath& start, const Mat4& start_to_embedding, const WarpMap& map,
                         bool smooth_handles);

}  // namespace palladion::eval
