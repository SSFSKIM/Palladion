// An outline that is a sum (package.fbs LinearPath): control points that are a constant matrix times a few values that
// change. The one place that sum is defined in the engine; the SDK's (python/palladion/core/linear.py) gives the same
// bits, which a test compares.
//
// Per coordinate, over the terms in order and over each one's columns in order: a column whose value's coordinate is 0
// is left out; the first product that is not left out begins the sum; +0 where all are. In binary64, each operation
// rounded by itself. A point that is not finite stays in the path, as an ExprPath's does (expr_path.h).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// The columns of one term, one after another, each `rows` entries: `wide` or `narrow`, the other null.
struct LinearColumns {
  const double* wide = nullptr;
  const float* narrow = nullptr;
  std::uint32_t columns = 0;
};

/// The sum: x and y of each of `rows` points, interleaved, into `out` (2 * rows). `values` holds x, y of each column's
/// value, the terms' columns in order.
void linear_sum(std::span<const LinearColumns> terms, std::span<const double> values, std::size_t rows,
                std::span<double> out);

/// The constant part of a LinearPath, or of a RestMesh, which has no verbs: its verbs, and the matrix its points are a sum
/// of the columns of.
struct LinearMatrix {
  std::vector<std::uint8_t> verbs;
  std::shared_ptr<const std::vector<std::uint32_t>> pieces;  // null: no curve was cut
  std::vector<double> widths;  // the stroke's at each point, or none
  std::vector<double> widths_to;  // of a captured outline whose ends differ in them: the target's (PathVerbs.widths_to)
  std::vector<LinearColumns> terms;
  std::uint32_t rows = 0;
  /// How much wider than its width a stroke gets (path_ops.h widest), at any of the instants.
  double widest() const;
};
/// What evaluation keeps of one. Its terms point into the package's resources, which the evaluator holds. Of a
/// captured one without its bake, the values alone: whoever realizes it brings the matrix (outline_capture.h).
struct LinearPathPrep : LinearMatrix {
  std::vector<std::uint32_t> values;       // outputs: x, y per column, term after term
  std::shared_ptr<const Program> program;  // `values` compiled, no parameter
  bool per_instant = false;                // made at each instant, not once
};

/// What is wrong with a LinearData resource that holds a row for each of `rows` points, or empty; `has` says whose they
/// are: "the path has 7 points".
std::string linear_columns_problem(std::span<const std::uint8_t> bytes, std::size_t rows, const std::string& has);

/// What is wrong with a PathVerbs resource, or empty: a verified buffer, every verb a PathVerb, the first (if any)
/// MoveTo, and pieces, where it has them, that add up to its segments within its subpaths. `points`: how many the verbs
/// consume.
std::string path_verbs_problem(std::span<const std::uint8_t> bytes, std::size_t& points);
/// Its verbs, and its pieces (null where it has none), of a resource without a problem.
std::vector<std::uint8_t> path_verbs(std::span<const std::uint8_t> bytes);
std::shared_ptr<const std::vector<std::uint32_t>> path_pieces(std::span<const std::uint8_t> bytes);

/// The stroke's width at each point, or none where it is even; and at the target's (PathVerbs.widths_to).
std::vector<double> path_widths(std::span<const std::uint8_t> bytes);
std::vector<double> path_widths_to(std::span<const std::uint8_t> bytes);

/// The refusal (PACKAGE_INVALID) of a node's LinearPath, after the node's name and a colon, or empty when it is well
/// formed. `resource(i)` is resource i's bytes, for i below `count`; `bake`, of a captured one, what the build made of it,
/// or null before it did.
std::string linear_path_refusal(const schema::LinearPath& path, const schema::OutlineBake* bake, std::uint32_t count,
                                const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource);
/// What it keeps of one without a refusal, but for `program` and `per_instant`.
LinearPathPrep prepare_linear_path(const schema::LinearPath& path, const schema::OutlineBake* bake,
                                   const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource);

/// The same of a RestMesh (package.fbs), its places and its terms.
std::string rest_mesh_refusal(const schema::RestMesh& mesh, std::uint32_t count,
                              const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource);
LinearPathPrep prepare_rest_mesh(const schema::RestMesh& mesh,
                                 const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource);

/// The path at one instant, its values evaluated at `seconds` with the scene's read values; `made`, the matrix of one
/// captured without its bake.
std::shared_ptr<const EvaluatedPath> realize_linear_path(const LinearPathPrep& prep, double seconds,
                                                         std::span<const double> reads, const LinearMatrix* made = nullptr);

}  // namespace palladion::eval
