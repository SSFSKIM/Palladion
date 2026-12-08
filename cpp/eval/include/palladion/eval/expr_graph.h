// An ExprIR graph in memory (root I2, C1 FD4): the flat, topologically ordered node
// array of schema::ExprGraph, read from a package or built in C++, and its
// validation against the operation table.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "palladion/eval/expr_ops.h"

namespace palladion::eval {

inline constexpr std::uint32_t kNone = 0xFFFFFFFFu;

struct ExprNode {
  ExprOp op = ExprOp::Const;
  ExprType type = ExprType::F64;
  std::uint32_t a = kNone, b = kNone, c = kNone;
  double value = 0;
  std::uint32_t index = 0;
  std::vector<std::uint32_t> args{};  // Loop: m initial values, then m updates

  /// The operands in order: a, b, c (those set), or `args`.
  std::vector<std::uint32_t> operands() const;
};

struct Graph {
  std::vector<ExprNode> nodes;
};

/// The graph of a schema table (an absent table is an empty graph).
Graph from_schema(const schema::ExprGraph* graph);
/// The schema object of a graph, for packing into a package or a kernel resource.
std::unique_ptr<schema::ExprGraphT> to_schema(const Graph& graph);
/// A graph as a FlatBuffers buffer whose root is ExprGraph (the kernel-resource form).
std::vector<std::uint8_t> serialize(const Graph& graph);

/// What validation learns about every node of a valid graph.
struct NodeFacts {
  bool has_time = false;           // binding times (root I2), transitive
  bool has_runtime_input = false;
  bool has_read = false;           // reads another node (a Read leaf, C3 AD6), transitive
  bool free = false;               // depends on a loop leaf not bound inside it
  std::uint32_t params = 0;        // 1 + the highest Param index it reads, or 0
  std::uint32_t states = 0;        // Loop: its state count m
};

/// Checks a whole graph against the operation table: known ops, operand counts and
/// order, types, loop structure (state counts and types, LoopState indices within
/// every loop whose body holds them, a trip count below 2^24 so f32 counts it
/// exactly), and RuntimeInput slots below `input_count`. On failure `error` names
/// the first offending node and the result is empty.
std::vector<NodeFacts> validate(const Graph& graph, std::uint32_t input_count, std::string& error);

/// The node's own shape, checked before anything follows its operands: a known op;
/// a loop's operands in `args` (m initial values, m updates) and none in a, b, c;
/// any other op's in a, b, c as its row's arity says and no `args`; every operand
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
  E runtime_input(std::uint32_t slot);
  /// A read of another node (C3 AD6): entry `index` of Composition.reads.
  E read(std::uint32_t index);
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
                      std::vector<std::uint32_t>>,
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
