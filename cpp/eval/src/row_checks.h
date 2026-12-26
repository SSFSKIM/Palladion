// What the checks of the nodes that draw by the rows of a table share (copies.cpp, lines.cpp): who a node is in a message, and
// whether the columns that it names are there and of the kind that it needs.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

class RowChecks {
 public:
  /// `graph` is a valid one's whose column reads passed check_column_reads.
  RowChecks(const schema::Composition& comp, const Graph& graph, ir::Diagnostics& diagnostics) : comp_(comp), graph_(graph), out_(diagnostics) {}

  bool ok() const { return ok_; }
  std::string named(std::uint32_t node) const;
  void refuse(const ir::DiagnosticCode& code, std::uint32_t node, const std::string& what);
  /// The table that `node` names; null, and refused, where node `table` is none.
  const schema::Table* table_of(const ir::DiagnosticCode& code, std::uint32_t node, std::uint32_t table);

  struct Wanted {
    const char* what;       // what of the node it gives
    std::uint32_t column;   // kNone for none
    std::array<schema::ColumnKind, 2> kinds;
    std::array<std::uint32_t, 2> widths;
    const char* is;         // the two in words
  };
  /// `table` as table_of took it.
  void columns(const ir::DiagnosticCode& code, std::uint32_t node, std::uint32_t table, std::span<const Wanted> wanted);

  /// Whether something that these columns (a table's node and the column) or expressions are worked out from is a sampled
  /// function, however far back it is read: what the GPU works out for every row has no form for one yet.
  bool sampled(std::vector<std::pair<std::uint32_t, std::uint32_t>> columns, std::vector<std::vector<std::uint32_t>> expressions) const;

 private:
  const schema::Composition& comp_;
  const Graph& graph_;
  ir::Diagnostics& out_;
  bool ok_ = true;
};

/// f(node) of every node of `graph` that `outputs` reach, each once.
template <class F>
void each_reached(const Graph& graph, std::span<const std::uint32_t> outputs, F&& f) {
  std::vector<char> met(graph.nodes.size(), 0);
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (x >= graph.nodes.size() || met[x]) continue;
    met[x] = 1;
    f(graph.nodes[x]);
    for (std::uint32_t o : graph.nodes[x].operands()) stack.push_back(o);
  }
}

}  // namespace palladion::eval
