// Many formulas as one flat program over lanes (cpp/eval, internal). A Program (expr_program.h) is one
// value's expressions, run by an interpreter that takes every node of the graph it reaches at every call.
// A FormulaProgram is many of them written out as one list of operations: a node several read is run
// once, a loop is written out, what depends on no input is folded when the program is made, and each
// operation runs over the lanes of its rows, a lane an instant. Every number is the Program's own, bit
// for bit, whatever the lanes beside it hold (formula_lanes.h).
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "formula_lanes.h"
#include "palladion/eval/expr_program.h"

namespace palladion::eval {

/// Memory of `count` doubles, 64-byte aligned, uninitialized; kept while a larger one is not asked.
class Rows {
 public:
  double* take(std::size_t count);
  double* get() const { return data_.get(); }
  std::size_t bytes() const { return size_ * sizeof(double); }

 private:
  struct Free {
    void operator()(double* p) const;
  };
  std::unique_ptr<double[], Free> data_;
  std::size_t size_ = 0;
};

class FormulaProgram {
 public:
  /// What a formula's leaf stands for: the input of a column (`input`), a constant, or the value of
  /// another formula's node (`program` output `output`: a read of a property a formula gives).
  struct Leaf {
    enum class Kind : std::uint8_t { Input, Constant, Wire } kind = Kind::Input;
    std::uint32_t input = 0;
    double value = 0;
    const Program* program = nullptr;
    std::uint32_t output = 0;
  };
  struct Resolver {
    virtual ~Resolver() = default;
    virtual Leaf time() = 0;
    virtual Leaf read(std::uint32_t index) = 0;
    /// A domain parameter; a formula of a scene's instants has none.
    virtual Leaf param(std::uint32_t) { return {Leaf::Kind::Constant, 0, 0, nullptr, 0}; }
  };

  /// Operations a chunk aims at: a chunk's rows stay in the first-level cache while it runs.
  static constexpr std::size_t kChunk = 384;
  /// Longest formula written out (its loops included); a longer one is refused.
  static constexpr std::size_t kMostOps = 1u << 16;

  class Writer;

  std::size_t outputs(std::size_t formula) const { return formulas_[formula].count; }
  std::size_t formulas() const { return formulas_.size(); }
  std::size_t op_count() const { return ops_.size(); }
  std::size_t run_count() const { return runs_.size(); }
  std::size_t bytes() const;

  /// Where formula f's outputs go: a property's rows (components x W doubles, aligned), or a path's
  /// points a lane and its box (lanes::PointsOut).
  struct Out {
    double* rows = nullptr;
    double* const* points = nullptr;
    double* box = nullptr;
  };
  /// Runs every operation for W lanes (1, or lanes::kLanes with `wide`): `inputs[i * W + l]` is input i of
  /// lane l; `scratch` holds the rows between; `out(f)` says where formula f's outputs go.
  template <class OutOf>
  void run(bool wide, const double* inputs, std::size_t input_count, Rows& scratch, OutOf&& out) const {
    const std::size_t W = wide ? lanes::kLanes : 1;
    const lanes::Kernels& k = lanes::kernels(wide);
    double* rows = scratch.take(rows_ * W);
    for (std::size_t i = 0; i < input_count; ++i)
      for (std::size_t l = 0; l < W; ++l) rows[(input_row_ + i) * W + l] = inputs[i * W + l];
    for (const Chunk& c : chunks_) {
      k.run(runs_.data() + c.run_begin, c.run_end - c.run_begin, ops_.data(), constants_.data(), general_.data(), rows);
      for (std::uint32_t f = c.formula_begin; f < c.formula_end; ++f) {
        const Formula& x = formulas_[f];
        const Out o = out(f);
        const std::uint32_t* from = output_rows_.data() + x.first;
        if (o.points) {
          k.points(rows, {from, x.count, o.points, o.box});
        } else {
          for (std::size_t j = 0; j < x.count; ++j)
            for (std::size_t l = 0; l < W; ++l) o.rows[j * W + l] = rows[from[j] * W + l];
        }
      }
    }
  }

 private:
  struct Chunk {
    std::uint32_t run_begin, run_end, formula_begin, formula_end;
  };
  struct Formula {
    std::uint32_t first, count;  // into output_rows_
  };
  std::vector<lanes::Op> ops_;
  std::vector<lanes::Run> runs_;
  std::vector<lanes::GeneralOp> general_;
  std::vector<double> constants_;
  std::vector<Chunk> chunks_;
  std::vector<Formula> formulas_;
  std::vector<std::uint32_t> output_rows_;
  std::size_t rows_ = 0, input_row_ = 0;
};

/// Writes formulas down, then makes the program of them.
class FormulaProgram::Writer {
 public:
  explicit Writer(std::size_t graph_nodes) : main_(graph_nodes) {}
  /// Appends `program`'s outputs as the next formula; false (nothing appended) when it is longer than kMostOps.
  bool add(const Program& program, Resolver& leaves);
  FormulaProgram make(std::size_t input_count);

 private:
  struct Name {
    enum class At : std::uint8_t { None, Constant, Input, Op } at = At::None;
    std::uint32_t index = 0;  // of the input or the operation
    double value = 0;
  };
  struct Written {
    ExprOp op;
    std::uint8_t count;
    std::uint32_t index;
    const SampledTable* table;
    Name in[3];
  };
  struct Frame {
    std::vector<Name>* slots;
    double k;
    const Name* states;
  };
  Name& slot(const Program& p, std::uint32_t i, const Frame& f);
  bool nodes(const Program& p, Resolver& leaves);
  void node(const Program& p, std::uint32_t i, const Frame& f, Resolver& leaves);
  void loop(const Program& p, std::uint32_t i, const Frame& f, Resolver& leaves);
  Name written(ExprOp op, std::uint8_t count, std::uint32_t index, const SampledTable* table, const Name* in, double value);

  std::vector<Name> main_;  // by graph node: a node outside every loop has one value, whoever reads it
  std::unordered_map<std::uint32_t, std::vector<Name>> results_;  // by the graph node of a loop outside every loop
  std::unordered_map<std::uint32_t, std::vector<Name>> inner_;    // of a loop in a loop's body, this iteration's
  std::vector<Written> ops_;
  std::vector<std::uint32_t> ends_;     // per formula, the operations written up to its last
  std::vector<Name> outputs_;
  std::vector<std::uint32_t> firsts_;   // per formula, into outputs_
  std::size_t spent_ = 0;
  bool refused_ = false;
};

}  // namespace palladion::eval
