// An outline whose points are one formula of numbers that each brings with it (package.fbs MappedPath): ten thousand
// points cost the formula once and their numbers, where an ExprPath has expressions of its own for each.
//
// A point's value is what the formula's Program gives for that point's row alone. What the formula holds that reads no
// Param is worked out once an instant and the rest over all rows in lanes, which changes no bit of it.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/linear_path.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// A formula written out for many rows at one instant.
class RowFormula {
 public:
  /// Of a program whose Params are the columns of a row.
  explicit RowFormula(std::shared_ptr<const Program> program);
  ~RowFormula();
  /// The outputs of each of `rows` rows at an instant, interleaved, into `out` (rows * output_count()); with `which`, of
  /// those rows alone, in its order.
  void run(const LinearColumns& columns, std::size_t rows, double seconds, std::span<const double> reads,
           std::span<double> out, const std::vector<std::uint32_t>* which = nullptr) const;

 private:
  struct Impl;
  std::unique_ptr<const Impl> impl_;
};

/// What evaluation keeps of a MappedPath. Its columns point into the package's resources, which the evaluator holds.
struct MappedPathPrep {
  std::vector<std::uint8_t> verbs;
  std::shared_ptr<const std::vector<std::uint32_t>> pieces;  // null: no curve was cut
  LinearColumns columns;
  std::uint32_t rows = 0;
  std::vector<std::uint32_t> map;            // outputs: x, y, and the width's share where there are three
  std::shared_ptr<const Program> program;    // `map` compiled, with a parameter a column
  std::shared_ptr<const RowFormula> formula;  // the same for all rows
  // What says which rows are there, likewise; without one all are.
  std::vector<std::uint32_t> keep;
  std::shared_ptr<const Program> keep_program;
  std::shared_ptr<const RowFormula> keep_formula;
  bool per_instant = false;                  // made at each instant, not once
};

/// The refusal (PACKAGE_INVALID) of a node's MappedPath, after the node's name and a colon, or empty when it is well
/// formed. `resource(i)` is resource i's bytes, for i below `count`.
std::string mapped_path_refusal(const schema::MappedPath& path, std::uint32_t count,
                                const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource);
/// What it keeps of one without a refusal, but for `program`, `formula` and `per_instant`.
MappedPathPrep prepare_mapped_path(const schema::MappedPath& path,
                                   const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource);

/// The path at one instant, its live reads' values in `reads`. A width is held between 0 and 1, NaN
/// as 0; where all are 1 the path has none.
std::shared_ptr<const EvaluatedPath> realize_mapped_path(const MappedPathPrep& prep, double seconds,
                                                         std::span<const double> reads);

}  // namespace palladion::eval
