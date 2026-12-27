// One scale from value to colour (package.fbs ColorScale), in 64 bits for one value at a time: the definition that a formula's
// ScaleColor leaf reads, and that the shaders' reading of one on a surface is tested against.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/expr_ops.h"
#include "palladion/eval/stop_colours.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/hash.h"

namespace palladion::eval {

/// What a ColorScale holds that never moves: all but its range.
class ColourScale {
 public:
  struct Stop {
    double place;                 // in [0, 1], none before the one it follows
    std::array<double, 3> colour;  // encoded
  };
  ColourScale(std::vector<Stop> stops, schema::Interpolation interpolation, schema::ScaleSpacing spacing, std::optional<std::array<double, 3>> none);
  /// Of node `node` of a package whose scales passed check_scales; none where it is no ColorScale with a list of stops.
  static std::shared_ptr<const ColourScale> of(const schema::Composition& comp, std::uint32_t node);

  const std::vector<Stop>& stops() const { return stops_; }
  schema::Interpolation interpolation() const { return interpolation_; }
  schema::ScaleSpacing spacing() const { return spacing_; }
  /// The colour where a value has none; nothing where such a value has no colour either.
  const std::optional<std::array<double, 3>>& none() const { return none_; }

  /// Whether numbers have a place in the range from `low` to `high`: its ends are numbers, and by ratio on one side of 0.
  bool spans(double low, double high) const;
  /// How far `v` lies from `low` to `high`, from 0 to 1; not a number where that is none, or `v` larger than kMost.
  double place(double v, double low, double high) const;
  /// The number that `stop` is at where the range is from `low` to `high`, in the 32 bits that every reader of a scale
  /// compares numbers in. A number there belongs to the side of the greater ones: it has reached the stop, with the range
  /// rising, where in 32 bits it is that or more, and with the range falling where it is less. So a number that an author
  /// puts a colour at has that colour whoever reads it, and none works out the comparison along another way, whose last bit
  /// may differ.
  float edge(std::size_t stop, double low, double high) const;
  /// The colour of a number and its opacity, as at() has them, by the last stop it has reached.
  std::array<double, 4> colour(double v, double low, double high, std::array<double, 4>* slope = nullptr) const;
  static constexpr double kMost = 1e30;  // a number larger than this is none
  /// The colour at a place, encoded, and its opacity: not a number and 0 where the place is none and the scale has no
  /// colour for that. With `slope`, how fast the colour changes with the place, after a place that two colours meet at.
  std::array<double, 4> at(double place, std::array<double, 4>* slope = nullptr) const;
  /// What decides the colours, whatever package it is of.
  const ir::Hash& key() const { return key_; }

 private:
  std::array<double, 4> part(std::size_t stop, double t, std::array<double, 4>* slope) const;
  std::array<double, 4> of_none() const;

  std::vector<Stop> stops_;
  std::vector<StopColours> between_;  // from each stop to the one after it, the last to itself
  schema::Interpolation interpolation_;
  schema::ScaleSpacing spacing_;
  std::optional<std::array<double, 3>> none_;
  ir::Hash key_;
};

/// What a ScaleColor leaf reads: 0 to 2 the colour, 3 its opacity.
struct ScaleReading {
  std::shared_ptr<const ColourScale> scale;
  std::uint32_t component = 0;
};

/// Every ColorScale by what it says of itself and of its stops (SCALE_INVALID): a way to mix and a spacing there are, a
/// StopList with a colour at least, and nothing but its range that moves.
bool check_scales(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// `graph` with every ScaleColor written out in operations that read nothing, `outputs` renumbered in it: what a kernel
/// runs, which has no scales. The same values as the leaf's, but for the last bits. `ahead` gets the nodes of the result
/// that say where a scale's edges lie at the moment, which its range decides alone: worked out in 64 bits and handed to the
/// kernel, whose own 32 would miss the numbers that an author puts them at.
Graph without_scales(const Graph& graph, std::span<std::uint32_t> outputs, std::vector<std::uint32_t>* ahead = nullptr);

}  // namespace palladion::eval
