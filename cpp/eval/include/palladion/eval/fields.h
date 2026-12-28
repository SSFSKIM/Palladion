// Numbers on a grid (package.fbs SampledField), read between its places and between its samples. This is the definition of
// a field's value, in 64 bits, for one place at a time: what a formula (expr.fbs Field) and a label read, and what the
// shaders' reading (shaders/package/palladion/shader.slang FieldGrid) is tested against. What a package may state of one is
// tables.h's.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include "palladion/eval/expr_ops.h"
#include "palladion/eval/sample_curve.h"
#include "palladion/eval/tables.h"

namespace palladion::eval {

class GridField {
 public:
  using Four = std::array<double, 4>;
  /// From one end to the other, both finite.
  using Span = SampleSpan;
  struct Axis {
    std::uint32_t count;
    schema::Spread past;
    double first, step;
    std::uint32_t within(double i) const;  // the sample that the whole number `i` stands for
  };

  /// Of a field that passed check_fields and field_data_problem. It keeps views of the resources, which outlive it.
  GridField(const schema::SampledField& field, const PackageResources& resources);

  std::uint32_t axes() const { return std::uint32_t(axes_.size()); }
  const Axis& axis(std::size_t a) const { return axes_[a]; }
  const RowTable& rows() const { return rows_; }
  schema::ColumnKind kind(std::uint32_t column) const { return columns_[column].kind; }
  bool curved(std::uint32_t column) const { return columns_[column].between == schema::SamplesBetween::Curve; }
  /// Whether its samples are folds: given numbers that say Straight. What a shader makes, a Color and a Light are mixed straight too, and
  /// stand for something smooth.
  bool folded(std::uint32_t column) const {
    const Column& c = columns_[column];
    return c.kind == schema::ColumnKind::Number && c.between == schema::SamplesBetween::Straight && c.least.empty();
  }
  std::uint32_t width(std::uint32_t column) const { return columns_[column].width; }
  /// A kernel uses one texture for ordinary samples, one or two per component for a curve.
  std::uint32_t textures(std::uint32_t column) const { return curved(column) ? width(column) * (axes() == 3 ? 2 : 1) : 1; }
  std::uint32_t rate(std::uint32_t column) const { return columns_[column].rate; }  // kNone for none
  std::uint32_t flow() const { return flow_; }                                      // kNone for none
  /// Whether a shader makes it as a frame is drawn: no processor knows its numbers, but that they lie in its bounds.
  bool made(std::uint32_t column) const { return !columns_[column].least.empty(); }
  /// Whether the column is mixed between its samples.
  bool moves(std::uint32_t column) const { return rows_.sampled(column) && columns_[column].kind != schema::ColumnKind::Whole; }

  /// One moment. Plane m holds the derivative in the axes whose bits m sets (plane zero: the values).
  /// Inside a plane, row then component, in the order of the original column.
  struct Curve {
    std::size_t size;
    std::shared_ptr<double[]> data;
    double at(std::uint32_t mask, std::size_t i) const { return data[mask * size + i]; }
  };
  enum class Use { Upload, Cell };
  /// For a single cell a miss means use its local stencil, unless repeated reads justify a whole moment.
  std::shared_ptr<const Curve> curve(std::uint32_t column, std::uint32_t k, Use use = Use::Upload) const;

  /// The value of a column at a place in the axes' units, as many numbers as it is wide; not a number where the place has a
  /// part that is none. A Color stays encoded. Of a Light with an alpha whose mix is 0 the colour is 0.
  void value(std::uint32_t column, std::span<const double> place, RowTable::Moment m, std::span<double> out) const;
  /// The same with how it changes: `place` in the axes' units and `seconds` along the samples, each with its tangents. At a
  /// sample's own place, where it may have a corner, the slope is that of the cell after it.
  void value(std::uint32_t column, std::span<const Dual> place, const Dual& seconds, std::span<Dual> out) const;

  /// What component `j` of a column can be over a box of places and of seconds, none of them empty; and, with `slopes`, how
  /// fast it can change along each axis, in the axes' units, and last with the seconds (of a corner both its slopes). A
  /// slope that nothing bounds may be NaN.
  Interval over(std::uint32_t column, std::uint32_t j, std::span<const Interval> place, const Interval& seconds,
                std::span<Interval> slopes = {}) const;

  /// The values at the corners of a cell of sample k, one for each of the lower and the upper place along each axis (bit a of
  /// the index), `low` being whole numbers of steps from the first place. A Light's colours are times their alpha.
  void corners(std::uint32_t column, std::uint32_t k, const std::array<double, 3>& low, std::span<Four, 8> out) const;

 private:
  struct Bounds;  // the least and the greatest of blocks of a sample, coarser and coarser
  struct Reach;   // what a box touches
  std::uint32_t row(const std::array<std::uint32_t, 3>& at) const {
    return at[0] + axes_[0].count * (at[1] + (axes_.size() > 1 ? axes_[1].count : 1) * at[2]);
  }
  std::shared_ptr<const Bounds> blocks(std::uint32_t column, std::uint32_t k) const;

  RowTable rows_;
  std::vector<Axis> axes_;
  struct Column {
    schema::ColumnKind kind;
    schema::SamplesBetween between;
    std::uint32_t width, rate;
    std::vector<double> least, greatest;  // of a Made one
  };
  std::vector<Column> columns_;
  std::uint32_t flow_;
  /// The last few samples whose bounds were asked for: a box of time or a film of plots goes from one to the next.
  struct Kept {
    std::mutex lock;
    struct Pending {
      std::array<std::uint32_t, 2> key;
      std::once_flag once;
      std::shared_ptr<Curve> ready;
    };
    std::list<std::shared_ptr<Pending>> curves;
    std::atomic<std::uint64_t> change{0};
    std::size_t bytes = 0;
    std::list<std::pair<std::array<std::uint32_t, 2>, std::shared_ptr<const Bounds>>> blocks;
  };
  std::shared_ptr<Kept> kept_ = std::make_shared<Kept>();
};

/// What a Field leaf reads: a component of a column. Its operands are the place, a number for each axis, and the seconds
/// along the samples.
struct FieldReading {
  std::shared_ptr<const GridField> field;
  std::uint32_t column = 0, component = 0;

  std::uint32_t operands() const { return field->axes() + 1; }
  double value(const double* x) const;
  Dual value(const Dual* x) const;
  Interval over(const Interval* x, std::span<Interval> slopes = {}) const;
  /// What decides the values it gives, whatever package it is of.
  ir::Hash key() const;
};

/// The grid of a SampledField of any package; none where it is not one that check_fields and field_data_problem pass.
std::shared_ptr<const GridField> grid_field(const schema::SampledField& field, const PackageResources& resources);

}  // namespace palladion::eval
