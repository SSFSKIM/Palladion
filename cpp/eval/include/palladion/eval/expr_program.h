// The CPU evaluators of ExprIR (root I2: CPU evaluation is authoritative; C1 FD11).
//
// A Program is the part of a graph that some outputs reach, compiled once and
// evaluated at many points: values (f64), values with forward-mode derivatives,
// interval enclosures over a box (with or without the derivative's, with respect to
// Param 0), and the first-order f32 error bound beside the
// derivatives (S5's model, which a GPU evaluator's CPU-match test widens its
// tolerance by). Every evaluator applies the rules of the operation table
// (expr_ops.h) and nothing else. A Program is immutable and may be shared across
// threads; each call allocates its own scratch.
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_ops.h"

namespace palladion::eval {

/// What Column leaves read (package.fbs Table): the value of entry `index` of Composition.column_reads, of this row, or of
/// the row nearest to `*row` where that is given; NaN where there is none.
struct ColumnValues {
  virtual double value(std::uint32_t index, const double* row) const = 0;

 protected:
  ~ColumnValues() = default;
};

/// A point: absolute time in seconds, the domain parameters (a Program reads
/// Param i < its param count), and the value of every read (Composition.reads, by
/// index; C3 AD6), which a Read leaf reads. Without `columns` a Column leaf is NaN.
struct Point {
  double time = 0;
  std::span<const double> params;
  std::span<const double> reads;
  const ColumnValues* columns = nullptr;
};

/// A box: the same, each as an interval. A time pinned to a value is a point interval.
struct Box {
  Interval time = Interval::point(0);
  std::span<const Interval> params;
  std::span<const Interval> reads;
};

/// Decisions near their threshold, and decisions forced to a side (S5's check: at a
/// decision point either one-sided limit is a correct answer for a GPU evaluator).
/// A decision is named by its graph node and its occurrence: the how-many-th time
/// that node was evaluated in this call (a node in a loop body runs once per
/// iteration).
struct DecisionRef {
  std::uint32_t node = 0;
  std::uint32_t occurrence = 0;
  bool operator==(const DecisionRef&) const = default;
};
struct NearDecision {
  DecisionRef at;
  double margin = 0;  // relative, as Decision::margin
  int side = 0;       // the side taken (natural, or forced)
};
struct ForcedDecision {
  DecisionRef at;
  int side = 0;
};
struct Decisions {
  /// Report every decision whose margin is at most this (0 reports none; infinity
  /// reports every decision, e.g. to force them all to the sides one point took).
  double near_margin = 0;
  std::vector<NearDecision> near;
  std::vector<ForcedDecision> forced;
};

class Program {
 public:
  /// Compiles what `outputs` (graph node indices) reach. Fails, naming the node, on
  /// an invalid graph, an output that is a Loop or depends on an unbound loop leaf,
  /// or a Param at or above `param_count`. With `facts`, validate's of this graph, its nodes are not
  /// checked again: for a caller that compiles many expressions of one graph.
  static std::optional<Program> compile(const Graph& graph, std::span<const std::uint32_t> outputs,
                                        std::uint32_t param_count, std::string& error,
                                        std::span<const NodeFacts> facts = {});

  /// The program in two: `instant`, which reads no parameter, and `line`, which reads neither the time
  /// nor `reads` of the caller's but `instant`'s outputs as its reads 0, 1, and so on. `line` at the
  /// values `instant` has at a time and reads is this program there, bit for bit: they are all of the
  /// instant that it depends on. (Defined in expr_program.cpp; both hold what this one does.)
  struct Split;
  Split split() const;
  /// Of a `line`: which of its reads its outputs take where those are `reads`. A choice whose condition is one of them
  /// takes the branch that this picks and nothing of the other. `chooses` is whether it has such a choice; else it takes all.
  std::vector<char> reads_taken(std::span<const double> reads) const;
  bool chooses() const;

  /// Programs of one graph as one, its outputs theirs in turn: what several of them reach is worked out once, and each output
  /// is what its own program gives at the same point, bit for bit.
  static Program joined(std::span<const Program* const> of);
  /// Whether a loop is in both, of one graph; and whether it reads a Param from `from` up to `to`, that one not.
  bool shares_loop(const Program& other) const;
  bool reads_param(std::uint32_t from, std::uint32_t to) const;

  std::size_t output_count() const { return outputs_.size(); }
  std::uint32_t param_count() const { return param_count_; }
  /// One more than the largest index a node of it has in its graph.
  std::size_t graph_nodes() const;

  /// `out` has output_count() entries. Bool outputs are 0 or 1.
  void evaluate(const Point& p, std::span<double> out) const;
  /// A trial for checking shaders, not a value of the scene: made fields sampled at `share` of their declared range.
  void trial(const Point& p, double share, std::span<double> out) const;
  /// Values with their derivatives with respect to Param 0..kTangents-1.
  void evaluate(const Point& p, std::span<Dual> out, Decisions* decisions = nullptr) const;
  void evaluate(const Box& b, std::span<Interval> out) const;
  /// Enclosures with their derivatives' with respect to Param 0 over the box.
  void evaluate(const Box& b, std::span<IntervalDual> out) const;
  /// Values with derivatives, and the bound on an f32 evaluation's error in each.
  void bound(const Point& p, std::span<Dual> values, std::span<Err> errors, Decisions* decisions = nullptr) const;

  struct Node {
    ExprOp op;
    ExprType type;
    bool free;                  // evaluated inside the body of the loop that runs it
    std::uint32_t graph_index;  // the node's index in the source graph
    std::uint32_t first, count; // operands: operands_[first .. first + count)
    double value;
    std::uint32_t index;
    std::uint32_t states;       // Loop: m
    std::uint32_t body;         // Loop: its body in bodies_; otherwise unused
    const SampledTable* table;  // Sampled: its table (held by tables_)
    const FieldReading* field;  // Field: what it reads (held by fields_)
    const ScaleReading* scale;  // ScaleColor: likewise (held by scales_)
    OpContext context(int side = -1) const { return {value, index, side, table, field, scale}; }
  };

 private:
  template <class D>
  friend struct Run;
  friend class LineProgram;  // cpp/eval/src/expr_line.h
  friend class FormulaProgram;  // cpp/eval/src/formula_program.h
  friend class Formulas;  // cpp/eval/src/formulas.h
  friend class MissReader;  // cpp/eval/src/misses.cpp

  /// Drops the nodes not in `kept`, which holds what every node in it reads.
  void keep(std::span<const char> kept);
  struct Laid;  // expr_program.cpp: its loops written out for `evaluate`
  void lay_out();

  std::vector<Node> nodes_;                    // the live subgraph, topologically ordered
  std::vector<std::uint32_t> operands_;        // into nodes_
  std::vector<std::uint32_t> top_;             // the nodes evaluated outside every loop
  std::vector<std::vector<std::uint32_t>> bodies_;
  std::vector<std::uint32_t> outputs_;         // into nodes_
  std::vector<std::shared_ptr<const SampledTable>> tables_;  // what Sampled nodes read
  std::vector<std::shared_ptr<const FieldReading>> fields_;  // and Field nodes
  std::vector<std::shared_ptr<const ScaleReading>> scales_;  // and ScaleColor nodes
  std::uint32_t loops_ = 0;
  bool columns_ = false;                       // it has a Column leaf, whose value may be another program's
  std::uint32_t param_count_ = 0;
  std::shared_ptr<const Laid> laid_;           // where it has loops and no Column
};

struct Program::Split {
  Program instant, line;
};

}  // namespace palladion::eval
