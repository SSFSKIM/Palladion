#include "palladion/render/expr/lowering.h"

#include <algorithm>
#include <cstring>

#include "palladion/eval/expr_ops.h"
#include "palladion/render/expr/tape.h"

namespace palladion::render::expr {

// ------------------------------------------------------------------ the lowering table

namespace {

using F = SpirvForm;
using T = TapeOp;
constexpr T op_tape(ExprOp op) { return static_cast<T>(static_cast<std::uint8_t>(op)); }

// GLSL.std.450 extended instructions and core opcodes used by the rows.
enum : std::uint16_t {
  GlslFloor = 8, GlslCeil = 9, GlslSin = 13, GlslCos = 14, GlslTan = 15, GlslAsin = 16, GlslAcos = 17,
  GlslAtan = 18, GlslSinh = 19, GlslCosh = 20, GlslTanh = 21, GlslAtan2 = 25, GlslPow = 26, GlslExp = 27,
  GlslLog = 28, GlslSqrt = 31,
  OpFNegate = 127, OpFAdd = 129, OpFSub = 131, OpFMul = 133, OpFDiv = 136, OpLogicalOr = 166,
  OpLogicalAnd = 167, OpLogicalNot = 168, OpSelect = 169, OpFOrdEqual = 180, OpFOrdLessThan = 184,
  OpFOrdLessThanEqual = 188,
};

// MSL: Metal's fast transcendental functions under the backend's safe math mode
// (FD11: fast math for compiled kernels on Metal, held to the CPU-match test). Called
// by name rather than by a compiler mode, so NaN tests stay meaningful.
constexpr LowerRow kRows[] = {
    {ExprOp::Const, "Const", T::Const, F::Leaf, 0, "aux[slot]", "hoisted: read from the constant buffer"},
    {ExprOp::Time, "Time", T::Leaf, F::Leaf, 0, "leaves[base + slot]", "a leaf value of the step"},
    {ExprOp::Param, "Param", T::Param, F::Leaf, 0, "u, v", "the sample's parameter, tangent seeded"},
    {ExprOp::Add, "Add", op_tape(ExprOp::Add), F::Core, OpFAdd, "+", ""},
    {ExprOp::Sub, "Sub", op_tape(ExprOp::Sub), F::Core, OpFSub, "-", ""},
    {ExprOp::Mul, "Mul", op_tape(ExprOp::Mul), F::Core, OpFMul, "*", ""},
    {ExprOp::Div, "Div", op_tape(ExprOp::Div), F::Core, OpFDiv, "/", ""},
    {ExprOp::Neg, "Neg", op_tape(ExprOp::Neg), F::Core, OpFNegate, "-", ""},
    {ExprOp::Pow, "Pow", op_tape(ExprOp::Pow), F::Composite, GlslPow, "fast::pow",
     "pow(|a|, b) with C's cases: b = 0 or a = 1 gives 1, a = 0 by the sign of b, a < 0 needs an integer b "
     "(sign by its parity) and is NaN otherwise"},
    {ExprOp::Sin, "Sin", op_tape(ExprOp::Sin), F::Glsl, GlslSin, "fast::sin", "a - a^3 / 6 where |a| < 2^-5 and Lowered::divided"},
    {ExprOp::Cos, "Cos", op_tape(ExprOp::Cos), F::Glsl, GlslCos, "fast::cos", ""},
    {ExprOp::Tan, "Tan", op_tape(ExprOp::Tan), F::Glsl, GlslTan, "fast::tan", "a + a^3 / 3 where |a| < 2^-5 and Lowered::divided"},
    {ExprOp::Asin, "Asin", op_tape(ExprOp::Asin), F::Glsl, GlslAsin, "fast::asin", ""},
    {ExprOp::Acos, "Acos", op_tape(ExprOp::Acos), F::Glsl, GlslAcos, "fast::acos", ""},
    {ExprOp::Atan, "Atan", op_tape(ExprOp::Atan), F::Glsl, GlslAtan, "fast::atan", ""},
    {ExprOp::Atan2, "Atan2", op_tape(ExprOp::Atan2), F::Composite, GlslAtan2, "fast::atan2",
     "atan2(a, b), with the origin, where GLSL leaves it undefined, as C's +-0 or +-pi by the signs"},
    {ExprOp::Sinh, "Sinh", op_tape(ExprOp::Sinh), F::Glsl, GlslSinh, "fast::sinh", "a + a^3 / 6 where |a| < 2^-5 and Lowered::divided"},
    {ExprOp::Cosh, "Cosh", op_tape(ExprOp::Cosh), F::Glsl, GlslCosh, "fast::cosh", ""},
    {ExprOp::Tanh, "Tanh", op_tape(ExprOp::Tanh), F::Glsl, GlslTanh, "fast::tanh", ""},
    {ExprOp::Exp, "Exp", op_tape(ExprOp::Exp), F::Glsl, GlslExp, "fast::exp", ""},
    {ExprOp::Log, "Log", op_tape(ExprOp::Log), F::Glsl, GlslLog, "fast::log", ""},
    {ExprOp::Sqrt, "Sqrt", op_tape(ExprOp::Sqrt), F::Glsl, GlslSqrt, "sqrt", ""},
    {ExprOp::Abs, "Abs", op_tape(ExprOp::Abs), F::Composite, 0, "signbit, abs",
     "|a|, tangent negated where a's sign bit is set (the table's side)"},
    {ExprOp::Floor, "Floor", op_tape(ExprOp::Floor), F::Glsl, GlslFloor, "floor", ""},
    {ExprOp::Ceil, "Ceil", op_tape(ExprOp::Ceil), F::Glsl, GlslCeil, "ceil", ""},
    {ExprOp::Min, "Min", op_tape(ExprOp::Min), F::Composite, 0, "isnan, <, signbit, ?:",
     "NaN propagates (a's first), else a where a < b or a == b with a's sign bit set"},
    {ExprOp::Max, "Max", op_tape(ExprOp::Max), F::Composite, 0, "isnan, <, signbit, ?:",
     "NaN propagates (a's first), else a where b < a or a == b with a's sign bit clear"},
    {ExprOp::Lt, "Lt", op_tape(ExprOp::Lt), F::Core, OpFOrdLessThan, "<", ""},
    {ExprOp::Le, "Le", op_tape(ExprOp::Le), F::Core, OpFOrdLessThanEqual, "<=", ""},
    {ExprOp::Eq, "Eq", op_tape(ExprOp::Eq), F::Core, OpFOrdEqual, "==", ""},
    {ExprOp::Not, "Not", op_tape(ExprOp::Not), F::Core, OpLogicalNot, "!", ""},
    {ExprOp::And, "And", op_tape(ExprOp::And), F::Core, OpLogicalAnd, "&&", ""},
    {ExprOp::Or, "Or", op_tape(ExprOp::Or), F::Core, OpLogicalOr, "||", ""},
    {ExprOp::Select, "Select", op_tape(ExprOp::Select), F::Core, OpSelect, "?:", ""},
    {ExprOp::LoopIndex, "LoopIndex", T::LoopIndex, F::Control, 0, "float(k)", "the loop counter, converted"},
    {ExprOp::LoopState, "LoopState", T::None, F::Control, 0, "state variable",
     "the state's variable inside the body (tape: its register)"},
    {ExprOp::Loop, "Loop", T::LoopBegin, F::Control, 0, "for",
     "a counted loop (SPIR-V: OpLoopMerge with function variables; tape: LoopBegin .. LoopEnd); updates are "
     "computed from the states at the iteration's start, then stored together"},
    {ExprOp::LoopResult, "LoopResult", T::None, F::Control, 0, "state variable",
     "the state's variable after the loop (tape: its register)"},
    {ExprOp::Read, "Read", T::Leaf, F::Leaf, 0, "leaves[base + slot]", "a read of another node: a leaf value of the step"},
    {ExprOp::Mod, "Mod", op_tape(ExprOp::Mod), F::Composite, 0, "floor, /, *, -, ?:",
     "a mod b as the operation table's sign rule: q = floor(a / b), p = a - b q (a where b is infinite, NaN where "
     "a is too), b added where p is nonzero and its sign is not b's, a zero given b's sign; tangent a' - k b', k = q "
     "less 1 where b was added. Not GLSL's mod or Metal's fmod (x - y floor or trunc(x / y), no sign step); "
     "the CPU value is fmod's (exact for operands of one sign) and this is not: within ea + k eb + u (2|a| + (3k + 1)|b|), a period "
     "more near a multiple, unbounded past a quotient of 2^22 (the operation table's f32 rule)"},
    {ExprOp::Sampled, "Sampled", op_tape(ExprOp::Sampled), F::Composite, 0, "aux[at + i], floor, *, +, ?:",
     "a column of a table (columns.h): s = (a - min) scale held to [0, n - 1], i = min(floor(s), n - 2), f = s - i, "
     "the stated cubic and its slope, nearest with no slope, or straight; v[i+1] where f is 1, NaN where a is not finite. "
     "For straight the tangent is not that line's: "
     "the slopes at its two samples, each the mean of the segments beside it, mixed by f, so that a surface over a "
     "smooth function's samples is lit as smooth, as a mesh of them is; the first and last segment's own at the ends, 0 outside. "
     "A table with corners has its segment's own slope"},
    {ExprOp::Column, "Column", T::None, F::CpuOnly, 0, "none",
     "a value of a table of rows: a load where a column is worked out for every row (lower_rows, rows.h); validation refuses "
     "it in a parametric surface, and lower() in any graph it is given"},
    {ExprOp::Field, "Field", T::None, F::CpuOnly, 0, "none",
     "a field at a place: a kernel gets it as a leaf where the place is one for the whole surface, and any other as Fetch and Held"},
    {ExprOp::ScaleColor, "ScaleColor", T::None, F::CpuOnly, 0, "none",
     "the colour of a value on a scale: written out in other operations before a row's kernel is lowered (eval/scales.h "
     "without_scales); a surface gets it as a leaf where the value is one for all of it, and any other is refused"},
    {ExprOp::Random, "Random", op_tape(ExprOp::Random), F::Composite, 0, "floor, ^, *, +, >>, float",
     "the bits of the shader module's random(index, 0, int3(a, b, c)), each operand n = floor(x + 0.5) taken modulo 2^32 (|n| less "
     "its whole part of 2^32, negated as a uint below 0), 0 for one that is absent; NaN where one is not finite. No tangent. The "
     "tape has the seed's halves above the registers of a and b"},
    {eval::kFetch, "Fetch", T::None, F::Composite, 0, "read",
     "a component of a texel of one of the surface's textures; by the emitted kernels of the frame's graph alone"},
    {eval::kHeld, "Held", T::None, F::Composite, 0, "x", "the number itself, without its tangent"},
};

}  // namespace

std::span<const LowerRow> lowering_table() { return kRows; }

const LowerRow* find_lowering(std::uint32_t id) {
  if (id >= std::size(kRows) || static_cast<std::uint32_t>(kRows[id].op) != id) return nullptr;
  return &kRows[id];
}

// ------------------------------------------------------------------ the analysis

namespace {

/// Which tangents an op's result may carry, given its operands' (`t` of an operand).
template <class F>
std::uint8_t node_tangents(const eval::ExprNode& n, F t) {
  if (n.op == eval::kFetch || n.op == eval::kHeld) return 0;
  switch (n.op) {
    case ExprOp::Const:
    case ExprOp::Time:
    case ExprOp::Read:
    case ExprOp::LoopIndex:
    case ExprOp::Floor:
    case ExprOp::Ceil:
    case ExprOp::Lt:
    case ExprOp::Le:
    case ExprOp::Eq:
    case ExprOp::Not:
    case ExprOp::And:
    case ExprOp::Or:
    case ExprOp::Random:
      return 0;
    case ExprOp::Param:
      return n.index < 8 ? static_cast<std::uint8_t>(1u << n.index) : 0;
    case ExprOp::Select:
      return t(n.b) | t(n.c);
    default: {
      std::uint8_t m = 0;
      for (std::uint32_t o : {n.a, n.b, n.c})
        if (o != kNone) m |= t(o);
      return m;
    }
  }
}

struct Analysis {
  const eval::Graph& g;
  std::vector<eval::NodeFacts> facts;
  std::vector<std::uint8_t> live;
  std::vector<std::vector<std::uint32_t>> body_of;  // per Loop node (by graph index)
  Lowered& out;
  std::string& error;

  /// Instantiates scope `s` (its node list set) and, recursively, the bodies of its loops.
  bool instantiate(std::uint32_t s) {
    if (out.scopes.size() > 100000) {
      error = "the expression's loops nest into more than 100000 scopes";
      return false;
    }
    const std::size_t n = g.nodes.size();
    out.scopes[s].member.assign(n, 0);
    out.scopes[s].tangents.assign(n, 0);
    out.scopes[s].body.assign(n, kNone);
    for (std::uint32_t x : out.scopes[s].nodes) out.scopes[s].member[x] = 1;
    for (std::uint32_t x : out.scopes[s].nodes) {
      if (g.nodes[x].op != ExprOp::Loop) continue;
      const std::uint32_t b = static_cast<std::uint32_t>(out.scopes.size());
      Scope body;
      body.loop = x;
      body.parent = s;
      body.depth = out.scopes[s].depth + 1;
      body.nodes = body_of[x];
      out.max_depth = std::max(out.max_depth, body.depth);
      out.scopes.push_back(std::move(body));
      out.scopes[s].body[x] = b;
      if (!instantiate(b)) return false;
    }
    return true;
  }

  /// Tangent masks of scope `s`, given its loop's state masks (bodies) and the masks
  /// of its enclosing scopes. A loop's state masks are a fixed point over its body.
  void tangents(std::uint32_t s) {
    Scope& sc = out.scopes[s];
    for (std::uint32_t x : sc.nodes) {
      const eval::ExprNode& nd = g.nodes[x];
      auto t = [&](std::uint32_t o) { return out.tangents_of(s, o); };
      switch (nd.op) {
        case ExprOp::LoopState:
          sc.tangents[x] = sc.state_tangents[nd.index];
          continue;
        case ExprOp::LoopResult: {
          const std::uint32_t h = out.home(s, nd.a);
          sc.tangents[x] = out.scopes[out.scopes[h].body[nd.a]].state_tangents[nd.index];
          continue;
        }
        case ExprOp::Loop: {
          const std::uint32_t b = sc.body[x];
          const std::uint32_t m = static_cast<std::uint32_t>(nd.args.size() / 2);
          std::vector<std::uint8_t> st(m);
          for (std::uint32_t j = 0; j < m; ++j) st[j] = t(nd.args[j]);
          for (;;) {
            out.scopes[b].state_tangents = st;
            tangents(b);
            bool changed = false;
            for (std::uint32_t j = 0; j < m; ++j) {
              const std::uint8_t u = st[j] | out.tangents_of(b, nd.args[m + j]);
              changed |= u != st[j];
              st[j] = u;
            }
            if (!changed) break;
          }
          sc.tangents[x] = 0;
          continue;
        }
        default:
          break;
      }
      sc.tangents[x] = node_tangents(nd, t);
    }
  }
};

void put32(std::vector<std::uint8_t>& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

}  // namespace

static std::optional<Lowered> lowered(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::uint32_t params,
                                      bool rows, std::uint32_t arguments, std::string& error) {
  if (arguments && (outputs.empty() || outputs.size() > 4)) return error = "a formula of a place gives 1 to 4 numbers, not " + std::to_string(outputs.size()), std::nullopt;
  if (!arguments && (rows ? outputs.empty() || outputs.size() > 4 : outputs.size() != 3)) {
    if (rows) return error = "a column has 1 to 4 outputs, not " + std::to_string(outputs.size()), std::nullopt;
    error = "an expression surface has three outputs (x, y, z), not " + std::to_string(outputs.size());
    return std::nullopt;
  }
  if (!rows && !arguments && (params < 1 || params > kMaxParams)) {
    error = "an expression surface has 1 or 2 parameters, not " + std::to_string(params);
    return std::nullopt;
  }
  const auto& nodes = graph.nodes;
  Lowered out;
  Analysis a{graph, eval::validate(graph, error), {}, {}, out, error};
  if (a.facts.empty() && !nodes.empty()) return std::nullopt;

  // The live part: what the outputs reach.
  a.live.assign(nodes.size(), 0);
  std::vector<std::uint32_t> stack;
  for (std::uint32_t o : outputs) {
    if (o >= nodes.size()) {
      error = "output " + std::to_string(o) + " is not a node of the graph";
      return std::nullopt;
    }
    if (nodes[o].type != eval::ExprType::F64) {
      error = "expression node " + std::to_string(o) + " is an output but not a number";
      return std::nullopt;
    }
    if (a.facts[o].free) {
      error = "expression node " + std::to_string(o) + " depends on a loop variable outside its loop";
      return std::nullopt;
    }
    stack.push_back(o);
  }
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (a.live[x]) continue;
    a.live[x] = 1;
    for (std::uint32_t o : nodes[x].operands()) stack.push_back(o);
  }
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (a.live[i] && (nodes[i].op == (rows ? ExprOp::Sampled : ExprOp::Column) || nodes[i].op == ExprOp::Field || nodes[i].op == ExprOp::ScaleColor)) {
      error = "expression node " + std::to_string(i) + " is a " + std::string(eval::op_row(nodes[i].op).name) +
              " node, which only the CPU evaluates" + (rows ? " for the rows of a table" : "");
      return std::nullopt;
    }
  for (std::uint32_t i = 0; arguments && i < nodes.size(); ++i)
    if (a.live[i] && (nodes[i].op == ExprOp::Time || nodes[i].op == ExprOp::Read || nodes[i].op == ExprOp::Sampled)) {
      error = "expression node " + std::to_string(i) + " is a " + std::string(eval::op_row(nodes[i].op).name) + " node, and a formula of a place is given all that it knows as arguments";
      return std::nullopt;
    }
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (a.live[i] && nodes[i].op == eval::kFetch) out.textures = std::max(out.textures, nodes[i].index / 4 + 1);
  out.column_of.assign(nodes.size(), kNone);
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    if (!a.live[i] || nodes[i].op != ExprOp::Sampled) continue;
    const auto t = graph.tables.find(nodes[i].resource);
    if (t == graph.tables.end() || !t->second || t->second->count() < 2) {
      error = "expression node " + std::to_string(i) + " reads a table that its kernel does not have";
      return std::nullopt;
    }
    if (t->second->count() > (1u << 24)) {  // f32 holds each place among them
      error = "expression node " + std::to_string(i) + " reads a table of " + std::to_string(t->second->count()) + " samples along a surface; the most is 2^24";
      return std::nullopt;
    }
    Column c{t->second, nodes[i].index, static_cast<std::uint32_t>(out.columns.size())};
    for (std::uint32_t k = 0; k < c.domain; ++k)
      if (out.columns[k].table == c.table) c.domain = k;
    out.column_of[i] = static_cast<std::uint32_t>(out.columns.size());
    out.columns.push_back(std::move(c));
  }
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (a.live[i] && nodes[i].op == ExprOp::Param && nodes[i].index >= (arguments ? arguments : rows ? 1 : params)) {
      error = "expression node " + std::to_string(i) + " reads Param " + std::to_string(nodes[i].index) +
              ", but the surface has " + std::to_string(params) + " parameter(s)";
      return std::nullopt;
    }

  // Bodies, as eval::Program defines them: the free nodes a loop's updates reach, the
  // updates of nested loops excluded (a nested Loop's initial values belong here).
  a.body_of.resize(nodes.size());
  for (std::uint32_t l = 0; l < nodes.size(); ++l) {
    if (!a.live[l] || nodes[l].op != ExprOp::Loop) continue;
    const auto& args = nodes[l].args;
    const std::size_t m = args.size() / 2;
    std::vector<std::uint8_t> mark(nodes.size(), 0);
    stack.assign(args.begin() + static_cast<std::ptrdiff_t>(m), args.end());
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (!a.facts[x].free || mark[x]) continue;
      mark[x] = 1;
      a.body_of[l].push_back(x);
      const eval::ExprNode& n = nodes[x];
      if (n.op == ExprOp::Loop) {
        for (std::size_t k = 0; k < n.args.size() / 2; ++k) stack.push_back(n.args[k]);
      } else {
        for (std::uint32_t o : n.operands()) stack.push_back(o);
      }
    }
    std::sort(a.body_of[l].begin(), a.body_of[l].end());
  }

  out.graph = graph;
  out.outputs.assign(outputs.begin(), outputs.end());
  out.rows = rows;
  out.arguments = arguments;
  out.params = params;
  Scope top;
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (a.live[i] && !a.facts[i].free) top.nodes.push_back(i);
  out.scopes.push_back(std::move(top));
  if (!a.instantiate(0)) return std::nullopt;
  a.tangents(0);

  // Leaves (every Time and Read node of the graph, live or not:
  // KernelGeometry's leaf_count is a function of the kernel) and constants (live ones).
  // A read of another node (C3 AD6) is supplied per step exactly as time is.
  auto leaf = [](const eval::ExprNode& n) {
    return n.op == ExprOp::Time || n.op == ExprOp::Read;
  };
  out.leaf_slot.assign(nodes.size(), kNone);
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (leaf(nodes[i])) out.leaf_slot[i] = out.leaf_count++;

  // Constants per use, and the structure key: the live graph without its constants,
  // each use of one written as a marker and its type, so how equal constants were
  // hash-consed does not enter it.
  constexpr std::uint32_t kConstUse = 0xFFFFFFFEu;
  std::vector<std::uint8_t> b;
  const std::string_view tag = "palladion.expr.structure.v3";
  b.insert(b.end(), tag.begin(), tag.end());
  put32(b, params);
  if (rows) put32(b, std::uint32_t(outputs.size()));
  if (arguments) put32(b, kNone), put32(b, arguments), put32(b, std::uint32_t(outputs.size()));
  std::vector<std::uint32_t> dense(nodes.size(), kNone);
  std::uint32_t next = 0;
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (a.live[i] && nodes[i].op != ExprOp::Const) dense[i] = next++;
  put32(b, next);
  auto operand = [&](std::uint32_t consumer, std::uint32_t k, std::uint32_t o) {
    if (o == kNone) return put32(b, kNone);
    if (nodes[o].op != ExprOp::Const) return put32(b, dense[o]);
    out.const_uses[{consumer, k}] = static_cast<std::uint32_t>(out.constants.size());
    out.constants.push_back(static_cast<float>(nodes[o].value));
    put32(b, kConstUse);
    put32(b, static_cast<std::uint32_t>(nodes[o].type));
  };
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    if (!a.live[i] || nodes[i].op == ExprOp::Const) continue;
    const eval::ExprNode& n = nodes[i];
    put32(b, static_cast<std::uint32_t>(n.op));
    put32(b, static_cast<std::uint32_t>(n.type));
    operand(i, 0, n.a);
    operand(i, 1, n.b);
    operand(i, 2, n.c);
    // A Sampled node's table and component are its column's; which others read the same table shares their position.
    put32(b, leaf(n) ? out.leaf_slot[i] : n.op == ExprOp::Sampled ? out.columns[out.column_of[i]].domain : n.index);
    // Unlike a tape, a kernel specialises the reading so that a line with no tangents still needs just two loads.
    if (n.op == ExprOp::Sampled) put32(b, std::uint32_t(out.columns[out.column_of[i]].table->between));
    put32(b, static_cast<std::uint32_t>(n.args.size()));
    for (std::uint32_t j = 0; j < n.args.size(); ++j) operand(i, 3 + j, n.args[j]);
  }
  for (std::uint32_t k = 0; k < outputs.size(); ++k) operand(kNone, k, outputs[k]);
  out.structure = ir::blake3(b);
  out.divided = divided_again(out);
  // Of the graph's order and the lightest, the one whose tape needs fewer registers: `held` counts a formula's numbers, and not
  // where they lie, so a formula that the interpreter can draw in one of the two is drawn.
  const auto put = [&](std::vector<std::vector<std::uint32_t>>& order) {
    for (std::uint32_t s = 0; s < out.scopes.size(); ++s) out.scopes[s].nodes.swap(order[s]);
  };
  std::vector<std::vector<std::uint32_t>> order;
  for (std::uint32_t s = 0; s < out.scopes.size(); ++s) order.push_back(lightest_order(out, s));
  const bool taped = !rows && !arguments && !out.textures;
  const std::uint32_t own = taped ? tape_registers(out) : 0;
  put(order);
  if (taped && tape_registers(out) > own) put(order);
  return out;
}

std::optional<Lowered> lower(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::uint32_t params,
                             std::string& error) {
  return lowered(graph, outputs, params, false, 0, error);
}

std::optional<Lowered> lower_rows(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::string& error) {
  return lowered(graph, outputs, 0, true, 0, error);
}

std::optional<Lowered> lower_place(const eval::Graph& graph, std::span<const std::uint32_t> outputs, std::uint32_t arguments, std::string& error) {
  if (!arguments) return error = "a formula of a place takes one number at least", std::nullopt;
  return lowered(graph, outputs, 0, false, arguments, error);
}

bool slopes_are_meant(const Lowered& l) {
  if (l.textures) return false;
  for (std::uint32_t s = 0; s < l.scopes.size(); ++s)
    for (const std::uint32_t x : l.scopes[s].nodes)
      if (l.graph.nodes[x].op == ExprOp::Sampled && l.tangents_of(s, l.graph.nodes[x].a) &&
          l.columns[l.column_of[x]].table->between != schema::SamplesBetween::Curve) return false;
  return true;
}

}  // namespace palladion::render::expr
