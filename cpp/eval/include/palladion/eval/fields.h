// Numbers on a grid (package.fbs SampledField), read between its places and between its samples. This is the definition of
// a field's value, in 64 bits, for one place at a time: what a formula and a label read, and what the shaders' reading
// (shaders/package/palladion/shader.slang FieldGrid) is tested against. What a package may state of one is tables.h's.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/eval/tables.h"

namespace palladion::eval {

class GridField {
 public:
  /// Of a field that passed check_fields and field_data_problem. It keeps views of the resources, which outlive it.
  GridField(const schema::SampledField& field, const PackageResources& resources);

  std::uint32_t axes() const { return std::uint32_t(axes_.size()); }
  const RowTable& rows() const { return rows_; }

  /// The value of a column at a place in the axes' units, as many numbers as it is wide; not a number where the place has a
  /// part that is none. A Color stays encoded. Of a Light with an alpha whose mix is 0 the colour is 0.
  void value(std::uint32_t column, std::span<const double> place, RowTable::Moment m, std::span<double> out) const;

 private:
  using Four = std::array<double, 4>;
  struct Axis {
    std::uint32_t count;
    schema::Spread past;
    double first, step;
    std::uint32_t within(double i) const;  // the sample that the whole number `i` stands for
  };
  /// Of the column at sample k, `q` in samples from the first one; a Light's colours times their alpha.
  Four mixed(std::uint32_t column, std::uint32_t k, const std::array<double, 3>& q) const;

  RowTable rows_;
  std::vector<Axis> axes_;
  struct Column {
    schema::ColumnKind kind;
    std::uint32_t width, rate;
  };
  std::vector<Column> columns_;
  std::uint32_t flow_;
};

}  // namespace palladion::eval
