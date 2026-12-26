// Trim, dash and warp applied to a node's realized control points (C3 V2, composite AD8).
// Owner: C3's V2. The order on a path: its source's points, then warps; the dash pattern is laid
// along the whole path, and the trim cuts what it leaves (cpp/curve trim.h, dash.h).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/curve/dash.h"
#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The validation stage: a trim mode and a dash's numbers (a pattern's lengths, Manim's ratio
/// and count, and a dash length: not negative, finite, and not beside a pattern). A WarpClip's shape, and
/// that its node has control points of its own, is check_tracks' (tracks.h).
bool check_path_ops(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// A Path2D or Glyph declares how to trim its source. Only a Path2D may have a dash.
struct PathOpsSpec {
  schema::TrimMode mode = schema::TrimMode::Proportion;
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
/// A ParametricCurve's sampling at one tolerance (plot.h sample_curve) with each vertex's
/// parameter. One object belongs to one evaluation context and is never changed or shared with
/// another (scene_impl.h NodePrep::Sampling): apply_curve_ops' cache recognizes it by identity.
struct CurveSampling {
  std::shared_ptr<const EvaluatedPath> path;
  std::shared_ptr<const std::vector<double>> params;  // parallel to the path's vertices
  double t_min = 0, t_max = 0;                        // the curve's range, as authored
  std::span<const double> cuts;                       // open gaps, ascending even on a descending range
};
/// The curve evaluated as its sampling was, at the same shutter step (the same time, runtime
/// inputs and reads): its point at a parameter, and its sampling of a range at the same tolerance.
struct CurveContext {
  std::function<std::array<double, 2>(double t)> at;
  std::function<EvaluatedPath(double t0, double t1)> sample;
};
/// A ParametricCurve's parameter at a trim's position s (package.fbs TrimMode, Proportion on a
/// ParametricCurve): t_min where s <= 0 and t_max where s >= 1, the authored numbers themselves;
/// between them t_min + s (t_max - t_min), held between the two; t_min where t_min == t_max.
double curve_param(double s, double t_min, double t_max);
/// The path to draw of a ParametricCurve whose trim is in Proportion mode (package.fbs TrimMode):
/// the curve over the parameters from curve_param(TrimStart) to curve_param(TrimEnd), cut from
/// `sampling`, with no sampling of the curve where that sampling is complete. Where
/// draws_as_source holds, the sampling's path itself; a NaN end draws nothing, and where TrimEnd <
/// TrimStart after the clamp the path is the one at TrimEnd = TrimStart, as apply_path_ops' are.
///
/// How this evaluator meets the schema's bound: the vertices whose parameters lie strictly
/// between the two ends are the sampling's own, chord for chord. An end whose parameter is a
/// vertex's is that vertex; one strictly inside a chord or a cubic is its point nearest the curve's
/// own point there (one evaluation of `context.at`), which the sampler's certificate puts within
/// the tolerance of it. An end in a break takes the first point of the piece after it (a start)
/// or the last of the piece before (an end); two ends in one break, or equal ends, are one point,
/// written twice (a subpath of coincident points): the point that ends the piece before the
/// break, else the one that starts the piece after it.
///
/// With a dash, the dashes are laid along the whole sampling as apply_path_ops lays them, and
/// what of them lies between the two ends' points is drawn: no dash moves as the trim moves. A
/// dashed curve needs its whole sampling: where that is incomplete, so is the result.
///
/// Where the sampling is incomplete (C3 V7 5.5) and there is no dash, the visible range is
/// sampled anew (`context.sample`), still omitting declared gaps, and its own completeness
/// decides the frame. Two ends inside one such gap take the preceding point as above; at equal ends elsewhere,
/// the curve's point there, written twice (nothing where it is not finite). So is a range of one
/// parameter (t_min == t_max), whose sampling holds no point: every trim but the whole one is the
/// curve's point there.
///
/// The result depends only on the curve under the step's context, the trim and the sampling: the
/// cache returns a result only for the same sampling object and the same bits of TrimStart,
/// TrimEnd and DashOffset, never for a sampling of equal bytes (two curves can share one
/// sampling's bytes and differ between its vertices).
std::shared_ptr<const EvaluatedPath> apply_curve_ops(const PathOpsPrep& ops, const CurveSampling& sampling,
                                                     const CurveContext& context, const EvaluatedNode& node);
/// The path as `curve` works on it, its widths among the numbers of its points; and back.
curve::PathD path_d(const EvaluatedPath& path);
void take(EvaluatedPath& to, curve::PathD&& path);
/// How much wider than StrokeWidth the stroke of this path gets anywhere, at least 1.
double widest(const schema::PathData& data);
/// The same of a stroke's width at each point.
double widest(std::span<const double> widths);

/// A PathData resource as an EvaluatedPath.
EvaluatedPath evaluated_path(const schema::PathData& data);

/// A warp's map at one shutter step: a point in embedding coordinates to its image.
using WarpMap = std::function<std::array<double, 2>(double x, double y)>;
/// `start` captured at the clip's start in local units, `start_to_embedding` the
/// node's transform into its embedding's coordinates then; local-unit geometry out.
/// The points go into the embedding by that transform's 2D affine F0 (its x and y rows),
/// are warped there under the carried handle rule (curve/warp.h: lines and quadratics
/// come out as cubics), and come back into local units, so the node's transform at any
/// later time carries the warped shape. How they come back turns on σ1 ≥ σ2, the singular
/// values of F0's linear part A (closed form, +, −, ×, ÷ and sqrt only), and τ = 2^-20:
/// - σ2 > τ σ1, everything finite: by F0's inverse, the warped point itself taken back.
/// - otherwise, σ1 ≥ 2^-200: as a displacement, q + G (w(F0 q) − F0 q) for each control point q
///   of the start path raised to cubics in local units as curve::warp raises it, with G the
///   rank-1 pseudo-inverse of A. The part of the displacement across the collapsed direction is
///   dropped and none is amplified, so the result stays bounded when the transform reopens.
/// - otherwise (σ1 < 2^-200, or F0 not finite): the start path raised to cubics (G = 0).
/// The result is never empty for a start path that has points.
EvaluatedPath apply_warp(const EvaluatedPath& start, const Mat4& start_to_embedding, const WarpMap& map,
                         bool smooth_handles);

}  // namespace palladion::eval
