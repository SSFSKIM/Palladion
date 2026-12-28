// What a surface's formula reads besides its own places.
// Numbers on a grid that a shader makes: the evaluator bounds such numbers and knows none of them. Here they are made
// for one instant, and a formula's graph then reads them as numbers that were given; where it asks the mean over a width about a
// place, that is the exact one of what lies between the grid's places, by running sums.
// What given numbers are between two of their samples, where a package says a curve, straight or steps: written out from them at whole places.
// What a shader makes on a grid, and colours and light there: mixed straight, but they stand for a smooth thing, and the surface is lit by another slope of them.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/fields.h"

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
/// tables from the number `next` on are free. A mean over less than a 1000th of a step is one over that. The mean of a colour with an
/// alpha is by it.
std::uint32_t put_mean(eval::Graph& graph, std::uint32_t& next, const eval::FieldReading& reading, std::span<const std::uint32_t> place, std::uint32_t width);

/// What the patches of a curve go by, of numbers on places along `axes`, the first the fastest: at every place 2^axes, bit a of whose
/// index says that it is a slope along axis a, for each step: the number, its slopes, and the mixed ones, the mean over every order of the axes.
std::vector<double> curve_numbers(const std::vector<double>& values, std::span<const eval::GridField::Axis> axes);

/// What a package says of the samples that a graph reads (common.fbs SamplesBetween): of column `column` of the field that the entry
/// `entry` of `Graph::fields` reads, and of the table `resource`. Nothing of what a shader made and of this renderer's own tables.
struct SaysBetween {
  std::function<std::optional<schema::SamplesBetween>(std::uint32_t entry, std::uint32_t column)> of_field;
  std::function<std::optional<schema::SamplesBetween>(std::uint32_t resource)> of_table;
};

/// The entries of `Graph::fields`, numbers all, and the tables that eval was found to read as the package says, values and slopes.
struct ReadAlike {
  std::set<std::uint32_t> fields, tables;
  std::size_t read = 0, written = 0;  // of the components of grids' and tables' numbers how many are eval's to read, and how many are written out for their slopes
  double value = 0, slope = 0;        // the largest difference in a value at all, and in a slope of those that eval reads, as shares of the largest one met
};

/// The part of a graph that `outputs` reach, with every reading of a table or of numbers on a grid that the package says something of,
/// and of what a flow carries which is a curve, as a formula over the numbers at whole places alone. So values and slopes go by the
/// page and not by how eval reads such samples: straight ones are folded where they meet, and lit so. Colours and light on a grid stay
/// eval's to read where they are straight (Smoothed), and so does a mean over a width.
struct WrittenOut {
  eval::Graph graph;
  std::vector<eval::NodeFacts> facts;
  std::vector<std::uint32_t> outputs;  // in it; none where nothing is read so
  std::vector<char> own;               // by node: a reading at whole places that such a formula has, which is no mix

  /// `alike`: readings that stay eval's own, which is many times as fast; they count to `own` too.
  WrittenOut(const eval::Graph& from, std::span<const std::uint32_t> outputs, const SaysBetween& says, const ReadAlike& alike = {});
};

/// What of an instant `outputs` depend on: the reads, by number, and whether on the time.
struct TakesOf {
  std::set<std::uint32_t> reads;
  bool time = false;
};
TakesOf takes_of(const eval::Graph& graph, std::span<const std::uint32_t> outputs);

/// The first reading of `graph` that eval works out otherwise than `says` has it, in words; empty where there is none. What this renderer
/// doesn't write out itself (a material's number, a copy's row, a place in the script) is as good as eval's reading.
/// `alike` gets those whose slopes are the page's as well, at every place that was compared.
std::string read_otherwise(const eval::Graph& graph, const SaysBetween& says, ReadAlike* alike = nullptr);

/// The graph whose slopes give the normal that a surface is lit by (the light page, "A formula that reads samples along the surface"):
/// the same values, but where one that depends on the surface's place reads a column on a grid that is mixed between its places, its slope
/// is mixed between the samples' own. Given numbers are none of these any more once they are written out (WrittenOut). A sample's own
/// slope along an axis is the difference of its two
/// neighbours by the reading's rule for its ends over how far apart they are; past an end that is held it is 0. Between two samples of
/// time the slopes are mixed as the values are, along a rate too; what a flow carries has those of the place that it comes from, by the
/// chain rule through its way, the flow's own slopes mixed as any reading's.
struct Smoothed {
  eval::Graph graph;
  std::vector<eval::NodeFacts> facts;
  std::vector<std::uint32_t> outputs;  // in it; none where nothing is read so
  std::vector<std::uint32_t> held;     // in it too: what is to be worked out first at the place, for its values that have no slope there

  /// `reads`: how many reads the graph's own Read nodes are given. Those of `held` come after them. `own`: the nodes that are read as
  /// they are (WrittenOut).
  Smoothed(const eval::Graph& from, std::span<const eval::NodeFacts> facts, std::span<const std::uint32_t> outputs, std::uint32_t reads, std::span<const char> own = {});
};

}  // namespace palladion::reference::scene
