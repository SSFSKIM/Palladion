// Expression paths (C3 AD6; package.fbs ExprPath): a Path2D whose verbs are a
// PathVerbs resource and whose control points are expression outputs, x and y per
// point the verbs consume, in local units, with no parameter. Its expressions may
// read time, runtime inputs and other nodes live (a captured read is refused by
// validation: it is taken at a clip's start, and a path is no clip).
//
// Evaluated on the CPU into the snapshot's inline path with its verbs kept. A path
// whose points neither read time nor read another node is realized once, when the
// evaluator is prepared, with the evaluator's runtime inputs, and every instant
// shares that one realization (as a constant ParametricCurve's samplings are
// shared); any other is realized in its node's geometry step at each instant, after
// the steps its live reads wait for (reads.h). Nothing of it is baked.
//
// A point that is not finite stays in the path, with no diagnostic: a pole is a
// legitimate frame, as for a curve. Boxes (reads.cpp) skip a point not finite in
// double precision. In the snapshot, which narrows to float32 (package.fbs, ExprPath):
// a point that is not finite in float32 is no error: each segment touching it is left
// out and drawing resumes at the next finite point. A closed subpath that lost a
// segment is drawn open: its Close stays a line back to its first point, so the run
// after its last gap continues through it into the run that starts there; runs
// between two gaps stay apart (frame_snapshot.cpp). (A fill closes each run as it
// closes any open subpath, cpp/curve's flatten.) Where a subpath's first point is
// itself not finite, its Close is among the segments left out and every run stays
// open; after that Close the pen is at the same point, so a segment drawn next without
// a MoveTo is left out too, and the subpath it begins starts there.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/scene.h"

namespace palladion::eval {

/// What evaluation keeps of a node's ExprPath.
struct ExprPathPrep {
  std::vector<std::uint8_t> verbs;         // PathVerb values
  std::vector<std::uint32_t> points;       // its outputs, x and y per point
  std::shared_ptr<const Program> program;  // `points` compiled, no parameter
  bool per_instant = false;                // realized at each instant, not once
};

/// What is wrong with an ExprPath whose PathVerbs resource is `bytes` and whose
/// points hold `outputs` expression outputs, or empty when they agree: a verified
/// PathVerbs buffer, every verb a PathVerb, the first (if any) MoveTo, and two
/// outputs per point its verbs consume.
std::string expr_path_problem(std::span<const std::uint8_t> bytes, std::size_t outputs);

/// The refusal (PACKAGE_INVALID) of a node's ExprPath, after the node's name and a
/// colon, or empty when it is well formed: one wording for the build's resource
/// check (resources.h) and for evaluation, so a package fails the same way whichever
/// catches it. `resource(i)` is resource i's bytes, for i below `count`.
std::string expr_path_refusal(const schema::ExprPath& path, std::uint32_t count,
                              const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource);

/// Whether an ExprPath's points vary with time: some output in `points` reads time
/// in `facts`. With validate()'s facts a read leaf is not time by itself; with
/// facts_through_reads' (K1.e's static path), a read carries the binding time of
/// what it reads, so a path reading a node that does not move holds.
bool expr_path_varies(std::span<const NodeFacts> facts, std::span<const std::uint32_t> points);

/// The path at one instant: its points evaluated at `seconds` with the evaluator's
/// runtime inputs and the scene's read values (those its live reads took).
std::shared_ptr<const EvaluatedPath> realize_expr_path(const ExprPathPrep& prep, double seconds,
                                                       std::span<const double> inputs,
                                                       std::span<const double> reads);

}  // namespace palladion::eval
