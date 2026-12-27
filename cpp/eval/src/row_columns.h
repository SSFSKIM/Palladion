// Whole columns of tables at an instant, every row's at once (cpp/eval, internal): what a Copies of 2D nodes is drawn from
// (package.fbs Copies, scene_impl.h CopiesPrep), which the processor works out. The numbers are RowTables::value's, bit for
// bit but for a scale's colours (scales.h without_scales), in lanes of rows (formula_program.h), and what neither time nor a
// read changes is worked out once.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "formula_program.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/tables.h"

namespace palladion::eval {

class RowColumns {
 public:
  /// `wanted`: tables and columns, all of one table's rows; `graph`, the one that `tables` were opened with. `itself`: beside
  /// those, last, the row itself of this table (kNone for none). Null with an error for what does not compile.
  static std::shared_ptr<const RowColumns> make(std::shared_ptr<const RowTables> tables, const Graph& graph,
                                                std::span<const std::pair<std::uint32_t, std::uint32_t>> wanted, std::uint32_t itself,
                                                std::string& error);

  /// What one who asks keeps from one instant to the next.
  class Kept {
    friend class RowColumns;
    struct Value {
      std::vector<double> values;            // a row after another; NaN where it is not there
      std::vector<double> from;              // the times, reads and moments it was made of
      std::vector<std::uint64_t> of;         // the turns of the values it was made of
      std::uint64_t turn = 0;                // when it was made
    };
    const RowColumns* whose = nullptr;
    std::vector<Value> values;
    std::uint64_t turn = 0;
    Rows scratch;
    std::vector<double> in, out, now;
    std::vector<double> ahead;  // of the formula in hand: what its RowPlan::Value::ahead gives at the instant
    std::vector<std::uint64_t> turns;
    std::vector<std::vector<double>> found;  // of the formula in hand: the rows that it asks for, then what it reads there
  };
  void at(const RowTables::Instant& at, Kept& kept) const;

  std::uint32_t rows() const { return rows_; }
  std::size_t size() const { return plan_.wanted.size(); }
  std::uint32_t width(std::size_t wanted) const { return plan_.values[plan_.wanted[wanted]].width; }
  schema::ColumnKind kind(std::size_t wanted) const { return plan_.values[plan_.wanted[wanted]].kind; }
  const double* values(std::size_t wanted, const Kept& kept) const { return kept.values[plan_.wanted[wanted]].values.data(); }
  /// How many of the values wanted, and of those that they read, are worked out a row at a time.
  std::size_t by_row() const;

 private:
  /// What an input of a formula's program is: the same for every row, a component of another value at the row, or of one at
  /// the row that the formula asks for.
  struct Input {
    enum class Of : std::uint8_t { Time, Read, Row, Beside, Found, Ahead } of = Of::Time;
    std::uint32_t index = 0, component = 0;  // a read; a value of the plan; a place in Formula::finds; an output of
                                             // RowPlan::Value::ahead
  };
  struct Stage {
    std::shared_ptr<const Program> program;  // holds what `lanes` reads
    FormulaProgram lanes;
    std::vector<Input> inputs;
    std::uint32_t outputs = 0;
    std::uint32_t finds = 0;  // its outputs are the rows of the finds from here on; the last stage's are the values
  };
  struct Find {
    std::uint32_t value = 0, component = 0;
  };
  struct Formula {
    std::vector<Stage> stages;  // none: worked out a row at a time
    std::vector<Find> finds;
    std::vector<std::uint32_t> reads;  // every read it follows but what it is given ahead
    bool time = false;
  };
  bool compile(std::uint32_t value, const Graph& graph, std::string& error);
  void work(std::uint32_t value, const RowTables::Instant& at, Kept& kept) const;
  void run(const Stage& stage, const RowTables::Instant& at, std::uint32_t rows, std::uint32_t width, Kept& kept, double* out) const;

  std::shared_ptr<const RowTables> tables_;
  RowPlan plan_;
  std::vector<Formula> formulas_;  // by value of the plan
  std::uint32_t rows_ = 0;
};

/// A row's map, x' y' and z' by x, y, z and 1: moved, turned by a unit quaternion or by an angle about z, and sized. The
/// same as of a group that has the row's place as its Translation, its turn as its Rotation or its Angle, and its size as
/// its Scale (scene.cpp local_transform).
struct RowMap {
  double m[3][4];

  RowMap(const double* place, std::uint32_t place_width, const double* turn, std::uint32_t turn_width, const double* size, std::uint32_t size_width) {
    double sx = 1, sy = 1, sz = 1;
    if (size) sx = size[0], sy = size_width == 1 ? sx : size[1], sz = size_width == 1 ? sx : size_width == 3 ? size[2] : 1;
    if (turn && turn_width == 4) {
      const double x = turn[0], y = turn[1], z = turn[2], w = turn[3];
      m[0][0] = (1 - 2 * (y * y + z * z)) * sx, m[0][1] = (2 * (x * y - z * w)) * sy, m[0][2] = (2 * (x * z + y * w)) * sz;
      m[1][0] = (2 * (x * y + z * w)) * sx, m[1][1] = (1 - 2 * (x * x + z * z)) * sy, m[1][2] = (2 * (y * z - x * w)) * sz;
      m[2][0] = (2 * (x * z - y * w)) * sx, m[2][1] = (2 * (y * z + x * w)) * sy, m[2][2] = (1 - 2 * (x * x + y * y)) * sz;
    } else {
      const Turn t = turn ? turn_of(*turn) : Turn{1, 0};
      m[0][0] = t.cos * sx, m[0][1] = -t.sin * sy, m[0][2] = 0;
      m[1][0] = t.sin * sx, m[1][1] = t.cos * sy, m[1][2] = 0;
      m[2][0] = 0, m[2][1] = 0, m[2][2] = sz;
    }
    m[0][3] = place ? place[0] : 0, m[1][3] = place ? place[1] : 0, m[2][3] = place && place_width == 3 ? place[2] : 0;
  }
  std::array<double, 16> whole() const {  // as a node's local map is kept: by columns
    std::array<double, 16> out{};
    for (std::size_t j = 0; j < 3; ++j)
      for (std::size_t k = 0; k < 4; ++k) out[4 * k + j] = m[j][k];
    out[15] = 1;
    return out;
  }
};

/// The rows of a flat NodePrep::CopiesPrep at the instant of `kept`: which of its children each shows, and where. A row that
/// is not there, or that a column gives something that is no number, is not drawn, as the GPU has it of surfaces.
class CopiedRows {
 public:
  template <class Prep>
  CopiedRows(const Prep& c, const RowColumns::Kept& kept) : rows_(c.rows->rows()) {
    const auto column = [&](std::uint32_t k) { return k == kNone ? Column{} : Column{c.rows->values(k, kept), c.rows->width(k)}; };
    place_ = column(c.place), turn_ = column(c.turn), size_ = column(c.size), shown_ = column(c.shown), which_ = column(c.which), itself_ = column(c.itself);
  }
  std::uint32_t rows() const { return rows_; }
  /// The child that row r shows, by its number among those that draw; kNone where it shows none.
  std::uint32_t child(std::uint32_t r) const {
    if (!itself_.finite(r) || (shown_.at && !(*shown_.row(r) >= 0.5)) || !place_.finite(r) || !turn_.finite(r) || !size_.finite(r)) return kNone;
    const double child = which_.at ? std::floor(*which_.row(r) + 0.5) : 0;
    return child >= 0 && child < 0x1p31 ? std::uint32_t(child) : kNone;
  }
  RowMap map(std::uint32_t r) const { return RowMap(place_.row(r), place_.width, turn_.row(r), turn_.width, size_.row(r), size_.width); }

 private:
  struct Column {
    const double* at = nullptr;
    std::uint32_t width = 0;
    const double* row(std::uint32_t r) const { return at ? at + std::size_t(r) * width : nullptr; }
    bool finite(std::uint32_t r) const {
      double sum = 0;  // of 0 times each: 0, or not a number
      for (std::uint32_t k = 0; at && k < width; ++k) sum += 0 * row(r)[k];
      return sum == 0;
    }
  };
  Column place_, turn_, size_, shown_, which_, itself_;
  std::uint32_t rows_;
};

}  // namespace palladion::eval
