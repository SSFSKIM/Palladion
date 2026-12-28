#include <algorithm>
#include <utility>

#include "palladion/render/expr/lowering.h"

namespace palladion::render::expr {

std::vector<std::uint8_t> divided_again(const Lowered& l) {
  using U = std::uint32_t;
  const auto& nodes = l.graph.nodes;
  std::vector<std::uint8_t> live(nodes.size(), 0), large(nodes.size(), 0), out(nodes.size(), 0);
  std::vector<std::pair<U, U>> states;  // a LoopState or a LoopResult, and the loop whose it is
  bool loops = false;
  for (const Scope& s : l.scopes)
    for (const U x : s.nodes) {
      live[x] = 1, loops |= nodes[x].op == ExprOp::Loop;
      if (nodes[x].op == ExprOp::LoopState) states.emplace_back(x, s.loop);
      if (nodes[x].op == ExprOp::LoopResult) states.emplace_back(x, nodes[x].a);
    }
  // A divisor of constants and a row's numbers is one constant to each form (Lowered::formed), as it is to a thing of that form alone.
  std::vector<std::uint8_t> row(l.formed ? nodes.size() : 0, 0);
  for (U x = 0; x < row.size(); ++x) {
    const auto of = nodes[x].operands();
    row[x] = nodes[x].op == ExprOp::Column || (of.begin() != of.end() && std::ranges::any_of(of, [&](U o) { return row[o]; }) && std::ranges::all_of(of, [&](U o) { return row[o] || nodes[o].op == ExprOp::Const; }));
  }
  const auto constant = [&](U x) { return nodes[x].op == ExprOp::Const || (l.formed && row[x]); };
  // Calls `of` for the two operands that a state of a loop is made of: what it begins as, and what it becomes.
  const auto both = [&](const std::pair<U, U>& state, const auto& of) {
    const auto& args = nodes[state.second].args;
    const U k = nodes[state.first].index;
    of(args[k]), of(args[args.size() / 2 + k]);
  };

  // What may be large since it is divided by something: a node comes after its operands, but for what a loop hands back.
  for (bool again = true; again;) {
    again = false;
    const auto put = [&](U x, bool is) {
      if (is && !large[x]) large[x] = 1, again = loops;
    };
    for (U x = 0; x < nodes.size(); ++x) {
      if (!live[x]) continue;
      const eval::ExprNode& n = nodes[x];
      switch (n.op) {
        case ExprOp::Div: put(x, !constant(n.b) || large[n.a]); break;
        case ExprOp::Pow: put(x, true); break;
        case ExprOp::Add: case ExprOp::Sub: case ExprOp::Mul: case ExprOp::Min: case ExprOp::Max: put(x, large[n.a] || large[n.b]); break;
        case ExprOp::Neg: case ExprOp::Abs: put(x, large[n.a]); break;
        case ExprOp::Select: put(x, large[n.b] || large[n.c]); break;
        default: break;
      }
    }
    for (const auto& s : states) both(s, [&](U of) { put(s.first, large[of]); });
  }

  for (bool again = true; again;) {
    again = false;
    const auto put = [&](U x) {
      if (x != kNone && !out[x]) out[x] = 1, again = loops;
    };
    for (U x = U(nodes.size()); x-- > 0;) {
      if (!live[x]) continue;
      const eval::ExprNode& n = nodes[x];
      switch (n.op) {
        case ExprOp::Div:
          if (!constant(n.b) || out[x]) put(n.a), put(n.b);
          break;
        case ExprOp::Mul:
          if (out[x] || large[n.b]) put(n.a);
          if (out[x] || large[n.a]) put(n.b);
          break;
        case ExprOp::Pow: case ExprOp::Log: put(n.a); break;
        case ExprOp::Atan2: put(n.a), put(n.b); break;
        case ExprOp::Add: case ExprOp::Sub: case ExprOp::Min: case ExprOp::Max:
          if (out[x]) put(n.a), put(n.b);
          break;
        case ExprOp::Select:
          if (out[x]) put(n.b), put(n.c);
          break;
        // As small as their operand where that is small.
        case ExprOp::Neg: case ExprOp::Abs: case ExprOp::Sqrt: case ExprOp::Sin: case ExprOp::Tan: case ExprOp::Asin:
        case ExprOp::Atan: case ExprOp::Sinh: case ExprOp::Tanh:
          if (out[x]) put(n.a);
          break;
        default: break;
      }
    }
    for (const auto& s : states)
      if (out[s.first]) both(s, put);
  }
  return out;
}

}  // namespace palladion::render::expr
