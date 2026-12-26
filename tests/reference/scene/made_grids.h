// Formulas over numbers on a grid that a shader makes. The evaluator bounds such numbers and knows none of them. Here they are made
// for one instant, and a formula's graph then reads them as numbers that were given; where it asks the mean over a width about a
// place, that is the exact one of what lies between the grid's places, by running sums.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "palladion/eval/expr_graph.h"

namespace palladion::reference::scene {

/// What a shader makes of a column of the field `node` at the instant: its numbers row after row, the first axis' places the fastest.
using MadeNumbers = std::function<std::shared_ptr<const std::vector<double>>(std::uint32_t node, std::uint32_t column)>;

/// The part of a package's graph that `outputs` reach, with the instant's numbers in place of the makers.
struct GridsMade {
  eval::Graph graph;
  std::vector<eval::NodeFacts> facts;
  std::vector<std::uint32_t> outputs;  // in it
  std::vector<std::shared_ptr<const void>> read;  // the numbers that it reads, one after another as it first meets them

  GridsMade(const eval::Graph& from, std::span<const std::uint32_t> outputs, const schema::ScenePackage& package, const MadeNumbers& numbers);
};

/// The mean over `width` (one number, the same along every axis, in the axes' units; its sign says nothing) about `place`, each axis'
/// own operand, of component `component` of `reading`'s column, which is constant and on one or two axes: written into `graph`, whose
/// field entries from `next` on are free. A mean over less than a 1000th of a step is one over that. The mean of a colour with an
/// alpha is by it.
std::uint32_t put_mean(eval::Graph& graph, std::uint32_t& next, const eval::FieldReading& reading, std::span<const std::uint32_t> place, std::uint32_t width);

}  // namespace palladion::reference::scene
