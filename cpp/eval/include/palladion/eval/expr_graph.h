// An ExprIR graph in memory (root I2, C1 FD4): the flat, topologically ordered node
// array of schema::ExprGraph, read from a package or built in C++, and its
// validation against the operation table.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "palladion/eval/expr_ops.h"
#include "palladion/ir/hash.h"

namespace palladion::eval {

inline constexpr std::uint32_t kNone = 0xFFFFFFFFu;

struct ExprNode {
  ExprOp op = ExprOp::Const;
  ExprType type = ExprType::F64;
  std::uint32_t a = kNone, b = kNone, c = kNone;
  double value = 0;
  std::uint32_t index = 0;
  std::vector<std::uint32_t> args{};  // Loop: m initial values, then m updates; Field: its place, then its moment
  std::uint32_t resource = kNone;     // Sampled: its SampledFunction's resource index

  /// The operands in order: a, b, c (those set), or `args`.
  class Operands;
  Operands operands() const;
};

/// A node's operands, where they stand: valid while the node is, and as long as it does not change. A walk asks every node
/// for them, so they are not a vector.
class ExprNode::Operands {
 public:
  explicit Operands(const ExprNode& n) : args_(n.args.data()), size_(std::uint32_t(n.args.size())), in_args_(size_ != 0) {
    if (in_args_) return;
    for (std::uint32_t o : {n.a, n.b, n.c})
      if (o != kNone) own_[size_++] = o;
  }
  const std::uint32_t* begin() const { return in_args_ ? args_ : own_; }
  const std::uint32_t* end() const { return begin() + size_; }
  std::size_t size() const { return size_; }
  std::uint32_t operator[](std::size_t i) const { return begin()[i]; }

 private:
  const std::uint32_t* args_;
  std::uint32_t own_[3] = {kNone, kNone, kNone};
  std::uint32_t size_;
  bool in_args_;
};
inline ExprNode::Operands ExprNode::operands() const { return Operands(*this); }

struct Graph {
  std::vector<ExprNode> nodes;
  /// The tables Sampled nodes read, by resource index (package_graph binds them from a
  /// package's resources; Builder::sampled from its caller). A program refuses a
  /// Sampled node whose table is not here.
  std::map<std::uint32_t, std::shared_ptr<const SampledTable>> tables;
  /// What Field nodes read, by the entry of Composition.column_reads that they name (package_graph binds them; Builder::field
  /// from its caller). A program refuses one whose entry is not here.
  std::map<std::uint32_t, std::shared_ptr<const FieldReading>> fields{};
  /// What ScaleColor nodes read, likewise.
  std::map<std::uint32_t, std::shared_ptr<const ScaleReading>> scales{};
  /// A surface's kernel only: the content of each table, by the index its Sampled nodes have (ExprGraph.tables).
  std::vector<ir::Hash> contents{};
  /// A surface's kernel only: the places at which the grids that it reads fold it (ExprGraph.folds).
  std::vector<schema::KernelFold> grid_folds{};
};

/// The graph of a schema table (an absent table is an empty graph) with no tables
/// bound: a kernel resource's, or one whose caller binds them (`pld-ir eval
/// --resource`); a program refuses a Sampled node left unbound. A package's graph is
/// package_graph's.
Graph from_schema(const schema::ExprGraph* graph);

struct PathPointsMemo;  // validate.h

/// A package's resources as its expressions read them: resource i's bytes, i below `count`.
/// `points`, where given: what a redraw slot's points scan already found of them (validate.h).
struct PackageResources {
  std::function<std::span<const std::uint8_t>(std::uint32_t)> bytes;
  std::uint32_t count = 0;
  const PathPointsMemo* points = nullptr;
};
/// The graph of a package's Composition.expr, every Sampled node's table bound from the
/// package's resources where they are a valid sampled function (resources.h; a node
/// whose resource is not stays unbound, and a program refuses it). Every evaluator of
/// a package builds its graph here, so none meets a Sampled node without its table.
Graph package_graph(const schema::ScenePackage& package, const PackageResources& resources);
/// Binds the tables, fields and scales of from_schema's graph of a package's Composition.expr: package_graph's second half. The
/// fields keep views of the resources, which outlive the graph and its programs.
void bind_tables(Graph& graph, const schema::ScenePackage& package, const PackageResources& resources);
/// The part of `graph` that `outputs` reach, as it is with nothing else in the scene: each node after its operands, in the
/// order the outputs name them (the SDK's own). `leaf` is given every node as it is placed and may number it anew: a
/// read's index is its place in the scene, which says nothing of the part. `renumbered`: the outputs in it.
/// `instead`, where given, is asked of each node before its operands are: a leaf that stands there for all of it.
Graph part_of(const Graph& graph, std::span<const std::uint32_t> outputs, std::vector<std::uint32_t>& renumbered,
              const std::function<void(ExprNode&)>& leaf,
              const std::function<std::optional<ExprNode>(std::uint32_t)>& instead = {});
/// The nodes of a graph that say the same: an operation of operands that say the same, all the way down. A script makes a
/// formula's nodes anew wherever it writes the formula again.
class SameNodes {
 public:
  explicit SameNodes(const Graph& graph) : graph_(graph) {}
  /// The first node asked about, itself or under one, that says what `node` says. (A loop's leaves are of the innermost loop
  /// about them, so the same body says the same in either loop.)
  std::uint32_t first(std::uint32_t node);

 private:
  const Graph& graph_;  // valid, and as it was
  std::vector<std::uint32_t> first_;  // of each node met; kNone
  std::unordered_multimap<std::uint64_t, std::uint32_t> by_content_;
};
/// The schema object of a graph, for packing into a package or a kernel resource.
std::unique_ptr<schema::ExprGraphT> to_schema(const Graph& graph);
/// The tables of several kernels, each read once.
using TablesByContent = std::map<ir::Hash, std::shared_ptr<const SampledTable>>;
/// The graph of a kernel resource, its tables bound from the resources that it names (`resource` gives the bytes of a
/// hash, or none; a table that is not there stays unbound). Nothing where `bytes` are no ExprGraph.
std::optional<Graph> kernel_graph(std::span<const std::uint8_t> bytes,
                                  const std::function<std::span<const std::uint8_t>(const ir::Hash&)>& resource, TablesByContent& tables);
/// A graph as a FlatBuffers buffer whose root is ExprGraph (the kernel-resource form).
std::vector<std::uint8_t> serialize(const Graph& graph);

/// What validation learns about every node of a valid graph.
struct NodeFacts {
  bool has_time = false;           // its binding time (root I2: Constant or Time), transitive
  bool has_read = false;           // reads another node (a Read or a Column leaf, C3 AD6), transitive
  bool free = false;               // depends on a loop leaf not bound inside it
  bool sampled = false;            // reads a table, a field or a scale (Sampled, Field, ScaleColor), transitive
  bool made = false;               // reads a column that a shader makes as a frame is drawn, transitive (find_made)
  std::uint32_t params = 0;        // 1 + the highest Param index it reads, or 0
  std::uint32_t states = 0;        // Loop: its state count m
};

/// Checks a whole graph against the operation table: known ops, operand counts and
/// order, types, loop structure (state counts and types, LoopState indices within
/// every loop whose body holds them, a trip count below 2^24 so f32 counts it
/// exactly). On failure `error` names the first offending node and the result is empty.
std::vector<NodeFacts> validate(const Graph& graph, std::string& error);
/// What validate says of a graph it passed before its tables were bound (bind_tables): a Sampled node that reads a
/// component its table does not have, the first one named. Empty when there is none. The facts are the same.
std::string sampled_error(const Graph& graph);
/// NodeFacts::made, once the fields are bound (bind_tables): no processor can work out such a value, only its bounds.
void find_made(const Graph& graph, std::span<NodeFacts> facts);

/// Where a surface is folded: at the samples of a table, or of a grid, that is straight between them, read at a place that moves along
/// one of the surface's own ways alone, `axis` (0: u, 1: v). Its folds are then lines across that way: where `(place - first) scale`
/// is a whole number of 0 to `last`, or any whole number (`endless`). (One read at a place that both move, or that goes by the
/// loop around it, is not told: its folds are no lines of a grid. Nor one read at whole places alone, which has no slope.)
struct Fold {
  std::uint32_t place = kNone;  // a node of the graph
  std::uint32_t axis = 0;
  double first = 0, scale = 1, last = 0;
  bool endless = false;
  bool operator==(const Fold&) const = default;
};
/// All of them, each once, of a valid graph whose tables are bound. Of grids those of a kernel (Graph::grid_folds): a scene's own graph
/// tells of none.
std::vector<Fold> folds_of(const Graph& graph, std::span<const std::uint32_t> outputs);
/// The ways that a surface is folded across, a bit for each axis.
std::uint32_t fold_axes(const Graph& graph, std::span<const std::uint32_t> outputs);

/// The node's own shape, checked before anything follows its operands: a known op;
/// a loop's operands in `args` (m initial values, m updates) and none in a, b, c;
/// any other op's in a, b, c as its row's arity says (Random's up to three) and no `args`; every operand
/// before the node (index `i`); a representable Param index. Empty when it holds.
std::string shape_error(const ExprNode& n, std::uint32_t i);

/// C++ construction of graphs, hash-consed like the Python tracer (tests, fixtures,
/// K8's kernels). Loop leaves bind to the innermost loop: a body built inside
/// another must take an enclosing loop's values as states of its own.
class Builder {
 public:
  struct E {
    Builder* b = nullptr;
    std::uint32_t id = kNone;
  };

  E constant(double v);
  E boolean(bool v);
  E time();
  E param(std::uint32_t i);
  /// A read of another node (C3 AD6): entry `index` of Composition.reads.
  E read(std::uint32_t index);
  /// A value of a table of rows: entry `index` of Composition.column_reads, of this row or of the one nearest to `row`.
  E column(std::uint32_t index);
  E column(std::uint32_t index, E row);
  /// Component `component` of `table` at `x`, the table bound as resource `resource`
  /// (a resource index names one table: the first bound to it stays).
  E sampled(std::shared_ptr<const SampledTable> table, std::uint32_t resource, E x, std::uint32_t component = 0);
  /// What `reading` gives at `place`, a number for each axis of its grid and then the moment, bound as entry `index` of
  /// Composition.column_reads (the first bound to it stays; none: unbound).
  E field(std::shared_ptr<const FieldReading> reading, std::uint32_t index, std::span<const E> place);
  /// The component of a scale's colour that `reading` names, of `value` between `low` and `high`, bound as entry `index` of
  /// Composition.column_reads as a field is.
  E scale_color(std::shared_ptr<const ScaleReading> reading, std::uint32_t index, E value, E low, E high);
  /// A number of chance for up to three whole numbers.
  E random(std::uint32_t seed, std::span<const E> numbers);
  /// Of a kernel (kFetch): the number of the frame's textures that `index` names, at a texel.
  E texel(std::uint32_t index, E x, E y);
  /// `n` as it is, whatever is equal to it already: a loop's states belong to their own.
  E append(ExprNode n);
  E op(ExprOp op, E a);
  E op(ExprOp op, E a, E b);
  E op(ExprOp op, E a, E b, E c);
  /// Runs `body(k, states)` `count` times from `init`; returns the final states.
  std::vector<E> loop(std::uint32_t count, std::vector<E> init,
                      const std::function<std::vector<E>(E k, std::span<const E> states)>& body);

  Graph graph;

 private:
  E add(ExprNode n);
  ExprType type_of(std::uint32_t id) const { return graph.nodes[id].type; }
  std::map<std::tuple<int, int, std::uint32_t, std::uint32_t, std::uint32_t, std::uint64_t, std::uint32_t,
                      std::vector<std::uint32_t>, std::uint32_t>,
           std::uint32_t>
      memo_;
};

using E = Builder::E;
E operator+(E a, E b);
E operator-(E a, E b);
E operator*(E a, E b);
E operator/(E a, E b);
E operator-(E a);
E operator+(E a, double k);
E operator+(double k, E a);
E operator-(E a, double k);
E operator-(double k, E a);
E operator*(E a, double k);
E operator*(double k, E a);
E operator/(E a, double k);
E operator/(double k, E a);
E pow(E a, E b);
E sin(E a);
E cos(E a);
E tan(E a);
E exp(E a);
E log(E a);
E sqrt(E a);
E abs(E a);
E floor(E a);
E min(E a, E b);
E max(E a, E b);
E lt(E a, E b);
E eq(E a, E b);
E select(E c, E a, E b);

}  // namespace palladion::eval
