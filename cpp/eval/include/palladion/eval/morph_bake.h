// Morph paths (C3 V2, composite AD8): validation, the build's bake of the aligned endpoints,
// and their evaluation. Owner: C3's V2.
//
// A Morph path names a source node, a target node and a timing interval. The build's bake
// stage (ir/build.h; after layout and the spring bakes) evaluates the source at the interval's solved
// start, before activation (state 2 of that instant, C3 AD7), and the target in the left limit
// of its end (state 1); takes each one's geometry as evaluated (its trim, dash and warps
// applied) into the morph node's parent space, in the two dimensions the renderer draws in:
// through the 2D affine the endpoint is drawn with (of its world transform on the screen, of
// its transform within its card on an in-world card), onto the morph's card where the
// endpoint is drawn on another card in the same plane, then back through the 2D affine the
// morph's parent gives the morph at the same instant (a morph that is its own card's root is
// baked in the plane of its parent's frame, so that nothing of its own transform is baked); aligns the two by the morph's rule
// (curve/morph.h); and writes the aligned arrays with both styles as a MorphData resource,
// named by Baked.morphs. The morph node's own transform then applies to those points as to
// any path's. A Glyph endpoint gives the item chosen at its instant; at the empty choice it is
// an empty path, which aligns as a point at choice 0's placement, so the morph grows from or
// shrinks to that point (C3 AD9): every contour of the other end meets it (under the topology
// rule, whose box map cannot scale from a point, the empty end's points are set to it). Its
// Choice counts as its transform in what may not reach a runtime input. An endpoint may be an
// earlier Morph held at its end (C3 AD15): one whose solved interval ends at or before the
// start of the morph that names it. It is taken as it draws at the sample, its shape and paint
// at its progress there (its last, unless a later clip moves it), its points a curve per
// aligned cubic, padding included and no closing curve added (curve::aligned_manim_points), as
// Manim's transformed object holds them; so a chain of morphs aligns as Manim's chain of
// Transforms of one object does, and a later link bakes after the earlier ones (plan_morphs).
//
// Evaluation interpolates by the node's MorphProgress p: the points along Manim's straight
// path, or along an arc of `path_arc` radians when |path_arc| >= 0.01 (Manim's
// path_along_arc about the z axis, ported in morph_bake.cpp), under the aligned verbs at every
// p, the one-point subpaths at either end included, as Manim's renderer keeps them; and the
// style as (1 - p) * source + p * target in sRGB-encoded values. That style is the base value
// of the node's FillColor, FillOpacity, StrokeColor, StrokeOpacity and StrokeWidth (schema
// version 21, C3 AD15), each computed in the property's own step after MorphProgress's
// (reads.h), so a read of one sees it; what the node itself sets as their base is not used.
// The node's own track of one applies over it as any track over its base: a clip in force or
// held governs, a released one gives it back at its end, an additive one adds, and one that
// starts from the current value with nothing before it starts from the style at the progress
// in force then. So paint written on a held result after its morph shows, from the paint it
// holds. Such a clip starts at or after the solved end of the morph's interval
// (MORPH_PAINT_DURING): inside it the style is the morph's at every progress, as Manim's
// Transform writes it on every frame. A progress that is not finite draws nothing, and leaves
// the five the node's own values. Trim, dash and warps of the morph node apply to the result.
//
// Baked, so no runtime input may reach it (root I1): check_morphs refuses one in what the
// endpoints' points, styles and transforms are computed from, and in what places the morph's
// parent, up to the camera's view group when they lie under it (C3 AD4): below the group the
// bake is in the group's coordinates, so a camera driven by a runtime input reaches no baked
// value, except the points of a curve endpoint, whose sampling follows its drawn stretch.
// A spring is baked before any morph, so its track may not read one
// (check_springs_before_morphs). Morphs bake in the order of what their endpoints reach
// (plan_morphs), each level on an
// evaluator of the package with the earlier levels baked; a morph not baked yet has no
// geometry there, and the order guarantees nothing sampled reads one.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The validation stage, on a wire package and again on a built one. PACKAGE_INVALID: a
/// morph whose source, target or interval does not exist, whose rule is unknown or whose
/// path arc is not finite, an endpoint without control points of its own (named by kind),
/// and a Baked.morphs that is not sorted by node, one bake per Morph node. MORPH_ENDPOINT, on
/// a package that carries solved intervals: an endpoint that is a Morph not held at its end
/// (its interval ends after the start of the morph that names it; plan_morphs decides it at
/// build).
/// The camera case of MORPH_ENDPOINT (a Morph node and its source and target neither all under
/// the view group nor all outside it, or a source or target that holds the view group) is the
/// validator's (validate.cpp), refused before the bake runs; nothing here checks it.
/// MORPH_PAINT_DURING, on a package that carries solved intervals: a clip on a Morph
/// node's fill or stroke (the five of morph_style) that starts before its interval's solved
/// end (plan_morphs decides it at build). BAKE_INPUT_UNAVAILABLE: a Spring on a Morph's fill or
/// stroke, which would start from the morph's style. EXPR_READ_CYCLE: morphs that name one another as
/// source or target round a cycle, or one that names itself. RUNTIME_INPUT_IN_BAKED_SINK: a
/// runtime input that
/// reaches a value the bake holds: an endpoint's points (its geometry's expressions, trim,
/// dash offset, warps), its fill and stroke, a held morph endpoint's progress, or a transform
/// property of an endpoint, of the morph's parent or of a node above either below the view
/// group (the walk stops at the group for the parent and for an endpoint whose points are its
/// own: a path resource, sampled function, expression path, morph, text, equation or glyph; it
/// passes it for any other, a curve's sampling following its world stretch: a curve of a
/// constant 2D function reached only there is refused naming the input, the camera's group
/// and a curve sampled at build in its place); directly, or through what such a value reads
/// (reads.h: a read carries the binding times of what it reads, a captured one at every
/// instant, since this runs before the solve). A runtime input in a value the bake does not
/// hold (opacity, visibility, a tracker nothing baked reads) is no refusal.
bool check_morphs(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Springs bake before morphs, each from its own track: BAKE_INPUT_UNAVAILABLE for each track
/// that holds a Spring where an expression of the track (a clip's, or the property's base
/// value) reads a morph, or a node that depends on one at any instant (reads.h NodeReach). (A
/// Spring on a Morph's own fill or stroke is check_morphs', C3 AD15.)
/// Needs no solved times: the build's validation stage runs it, before any bake. Says nothing
/// of a package whose expressions or reads do not validate.
bool check_springs_before_morphs(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The order morphs bake in: `levels[k]` holds the Morph nodes (ascending) that wait only for
/// morphs of earlier levels. A morph A waits for morph B when B is an endpoint of A or the
/// parent of A, or one of them depends on B where the bake samples it: the source at the
/// interval's start with the steps there applied, the target in the left limit of its end,
/// the parent at both. What a node depends on at an instant and state follows its parent, the
/// reads of its base values and geometry, and the reads of the clips that can give a value
/// there (started, and not released and over), a captured read at the start of its clip, and
/// for a clip on a Morph's fill or stroke that starts from its style (C3 AD15) what the node
/// depends on at that clip's start
/// (morph_bake.cpp's SampleReach states the rules; they may count more than evaluation reads,
/// never less). So a clip that starts after a sample, a released clip that ended before it,
/// and what a captured node comes to depend on after the capture are no dependency. On a
/// package not solved yet every read counts at every instant (reads.h NodeReach).
/// MORPH_ENDPOINT, first, for each endpoint that is a Morph not held at its end, and
/// MORPH_PAINT_DURING for each paint clip of a Morph that starts before its end (check_morphs).
/// EXPR_READ_CYCLE when morphs wait for one another, or one for itself: a morph whose source,
/// target or parent depends on the morph is refused here, and so are held morphs that name
/// each other, which the held rule allows only at zero length; none of them is baked. Empty levels for a package without
/// morphs.
std::optional<std::vector<std::vector<std::uint32_t>>> plan_morphs(const schema::ScenePackage& package,
                                                                   ir::Diagnostics& diagnostics);

struct MorphBaked {
  std::uint32_t node = 0;
  std::vector<std::uint8_t> data;  // a MorphData FlatBuffer
};
/// Bakes the morphs `nodes` (one level of plan_morphs) on `package`, the package built so
/// far and closed (solved, resolved, spring bakes, and the morphs of earlier levels). In the
/// order of `nodes`. Nothing, with the diagnostics, when the package does not evaluate, an
/// endpoint's curve is not resolved (PLOT_UNRESOLVED) or has a partial trim under a warp
/// (PLOT_TRIM_UNDER_WARP, scene.h EvaluatedPath::Refusal), an endpoint has no finite place in
/// the morph's parent space at its instant (PACKAGE_INVALID), an endpoint is drawn in a plane
/// the morph is not (MORPH_ENDPOINT: one on the screen and one on an in-world card, or cards
/// that do not lie in one plane at that instant), or the state a sample is
/// taken in holds, through two writers that nothing orders, a value of the morph's node, of
/// the sampled endpoint, of the morph's parent or of a node the last two depend on there
/// (AMBIGUOUS_PREDECESSOR, as SceneEvaluator::evaluate_in reports the tie).
std::optional<std::vector<MorphBaked>> bake_morphs(const ir::Container& package, std::span<const std::uint32_t> nodes,
                                                   ir::Diagnostics& diagnostics);

/// A Morph node's bake, read once. `data` is null when the package holds no bake for the
/// node (the build's own evaluator, before the node's level): it then has no geometry.
struct MorphPrep {
  struct Data;
  std::shared_ptr<const Data> data;
};
bool prepare_morph(const ir::Container& package, std::uint32_t node, const schema::Morph& morph, MorphPrep& out,
                   const std::string& node_name, ir::Diagnostics& diagnostics);
/// The geometry at `progress` (the node's MorphProgress). Never null; the same path object
/// for the same progress as the call before.
std::shared_ptr<const EvaluatedPath> morph_at(const MorphPrep& prep, double progress);
/// The morph's value of `property` at `progress` into `out`, for FillColor, FillOpacity,
/// StrokeColor, StrokeOpacity and StrokeWidth. False, with `out` as it was, for any other
/// property, for a morph with no bake and for a progress that is not finite: the node's own
/// value then stands.
bool morph_style(const MorphPrep& prep, schema::PropertyId property, double progress, std::array<double, 4>& out);
/// Whether `property` is one of those five: a Morph node's base value of it is its style.
bool is_morph_style(schema::PropertyId property);

}  // namespace palladion::eval
