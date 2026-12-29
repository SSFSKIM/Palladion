#include "palladion/render/expr/tape.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <map>
#include <queue>
#include <set>

#include "palladion/eval/expr_ops.h"
#include "palladion/render/expr/columns.h"

namespace palladion::render::expr {

namespace {

// A virtual instruction: operand fields hold virtual registers where the op reads
// registers, literals otherwise.
struct VInstr {
  TapeOp op;
  std::uint32_t code;  // the opcode word's op (computational ops: their ExprOp id)
  int dst = -1;
  std::uint32_t a = 0, b = 0, c = 0;
  int ra = -1, rb = -1, rc = -1;  // virtual registers read (-1: none)
};

struct Compiler {
  const Lowered& L;
  std::string& error;
  std::vector<VInstr> code;
  int vregs = 0;
  std::vector<std::vector<int>> vreg;                       // [scope][node]
  std::vector<std::vector<int>> states;                     // per scope (bodies): state vregs
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<int>> results;  // (scope, Loop node)
  std::vector<std::pair<std::size_t, std::size_t>> loops;  // (LoopBegin, LoopEnd) positions

  int fresh() { return vregs++; }

  std::size_t emit(VInstr i) {
    code.push_back(i);
    return code.size() - 1;
  }

  /// The register holding `node` as read in `scope`; a constant is rematerialized here.
  int operand(std::uint32_t scope, std::uint32_t node) {
    const eval::ExprNode& n = L.graph.nodes[node];
    if (n.op == ExprOp::Const) {
      const int r = fresh();
      emit({TapeOp::Const, 0, r, std::bit_cast<std::uint32_t>(static_cast<float>(n.value))});
      return r;
    }
    return vreg[L.home(scope, node)][node];
  }

  void scope(std::uint32_t s) {
    const Scope& sc = L.scopes[s];
    for (std::uint32_t x : sc.nodes) {
      const eval::ExprNode& n = L.graph.nodes[x];
      switch (n.op) {
        case ExprOp::Const:
          break;  // rematerialized at each use
        case ExprOp::Time:
        case ExprOp::Read:
          vreg[s][x] = fresh();
          emit({TapeOp::Leaf, static_cast<std::uint32_t>(TapeOp::Leaf), vreg[s][x], L.leaf_slot[x]});
          break;
        case ExprOp::Param:
          vreg[s][x] = fresh();
          emit({TapeOp::Param, static_cast<std::uint32_t>(TapeOp::Param), vreg[s][x], n.index});
          break;
        case ExprOp::LoopIndex:
          vreg[s][x] = fresh();
          emit({TapeOp::LoopIndex, static_cast<std::uint32_t>(TapeOp::LoopIndex), vreg[s][x], sc.depth - 1});
          break;
        case ExprOp::LoopState:
          vreg[s][x] = states[s][n.index];
          break;
        case ExprOp::LoopResult:
          vreg[s][x] = results.at({L.home(s, n.a), n.a})[n.index];
          break;
        case ExprOp::Loop:
          loop(s, x);
          break;
        default: {
          VInstr i{static_cast<TapeOp>(static_cast<std::uint8_t>(n.op)), static_cast<std::uint32_t>(n.op)};
          int* regs[3] = {&i.ra, &i.rb, &i.rc};
          const std::uint32_t ops[3] = {n.a, n.b, n.c};
          for (int k = 0; k < 3; ++k)
            if (ops[k] != kNone) *regs[k] = operand(s, ops[k]);
          if (n.op == ExprOp::Sampled) i.b = kColumnHeader * L.column_of[x];  // from the first header on
          if (L.divided[x] && (n.op == ExprOp::Sin || n.op == ExprOp::Cos || n.op == ExprOp::Tan || n.op == ExprOp::Sinh || n.op == ExprOp::Cosh)) i.b = 1;
          if (n.op == ExprOp::Random) {
            for (int k = 0; k < 3; ++k)
              if (*regs[k] < 0) emit({TapeOp::Const, 0, *regs[k] = fresh()});
            i.a = n.index << 16, i.b = n.index & 0xFFFF0000u;  // the seed, above their registers
          }
          i.dst = vreg[s][x] = fresh();
          emit(i);
        }
      }
    }
  }

  void loop(std::uint32_t s, std::uint32_t x) {
    const eval::ExprNode& n = L.graph.nodes[x];
    const std::uint32_t b = L.scopes[s].body[x];
    const std::size_t m = n.args.size() / 2;
    const std::uint32_t slot = L.scopes[b].depth - 1;
    std::vector<int> st(m);
    for (std::size_t j = 0; j < m; ++j) {
      const int src = operand(s, n.args[j]);
      st[j] = fresh();
      emit({TapeOp::Mov, static_cast<std::uint32_t>(TapeOp::Mov), st[j], 0, 0, 0, src});
    }
    const std::size_t begin = emit({TapeOp::LoopBegin, static_cast<std::uint32_t>(TapeOp::LoopBegin), -1, n.index, slot});
    states[b] = st;
    scope(b);
    std::vector<int> upd(m);
    const std::set<int> state_set(st.begin(), st.end());
    for (std::size_t j = 0; j < m; ++j) upd[j] = operand(b, n.args[m + j]);
    // States are replaced together: an update that is itself a state is copied first.
    for (std::size_t j = 0; j < m; ++j)
      if (state_set.count(upd[j])) {
        const int t = fresh();
        emit({TapeOp::Mov, static_cast<std::uint32_t>(TapeOp::Mov), t, 0, 0, 0, upd[j]});
        upd[j] = t;
      }
    for (std::size_t j = 0; j < m; ++j)
      emit({TapeOp::Mov, static_cast<std::uint32_t>(TapeOp::Mov), st[j], 0, 0, 0, upd[j]});
    const std::size_t end =
        emit({TapeOp::LoopEnd, static_cast<std::uint32_t>(TapeOp::LoopEnd), -1, slot, 0, n.index});
    // Instruction k of the tape is code[k - 1].
    code[begin].c = static_cast<std::uint32_t>(end + 2);
    code[end].b = static_cast<std::uint32_t>(begin + 2);
    loops.emplace_back(begin, end);
    results[{s, x}] = st;
  }
};

// The code of a formula, and a register of the interpreter's for each of its virtual ones, however many that takes.
struct Allocated {
  std::vector<VInstr> code;
  std::vector<int> phys;
  std::uint32_t used = 0;
};
Allocated allocated(const Lowered& L, std::string& error) {
  Compiler c{L, error, {}, 0, {}, {}, {}, {}};
  c.vreg.assign(L.scopes.size(), std::vector<int>(L.graph.nodes.size(), -1));
  c.states.resize(L.scopes.size());
  c.scope(0);
  for (std::uint32_t k = 0; k < 3; ++k) {
    const int r = c.operand(0, L.outputs[k]);
    c.emit({TapeOp::Out, static_cast<std::uint32_t>(TapeOp::Out), static_cast<int>(k), 0, 0, 0, r});
  }

  // Live intervals over instruction positions. A register read inside a loop and
  // defined before it stays live to the loop's end: the next iteration reads it again.
  const int V = c.vregs;
  std::vector<std::size_t> start(V, SIZE_MAX), end(V, 0);
  std::vector<std::vector<std::size_t>> uses(V);
  for (std::size_t p = 0; p < c.code.size(); ++p) {
    const VInstr& i = c.code[p];
    if (i.op == TapeOp::Out) {
      // Out's dst field is the output index, not a register.
    } else if (i.dst >= 0) {
      start[i.dst] = std::min(start[i.dst], p);
      end[i.dst] = std::max(end[i.dst], p);
    }
    for (int r : {i.ra, i.rb, i.rc})
      if (r >= 0) {
        uses[r].push_back(p);
        end[r] = std::max(end[r], p);
      }
  }
  for (auto [b, e] : c.loops)
    for (int r = 0; r < V; ++r)
      if (start[r] < b)
        for (std::size_t u : uses[r])
          if (u > b && u <= e) {
            end[r] = std::max(end[r], e);
            break;
          }

  // Linear scan. An instruction reads its operands before writing, so a register whose
  // interval ends where another's starts is free for it.
  std::vector<int> order(V);
  for (int r = 0; r < V; ++r) order[r] = r;
  std::sort(order.begin(), order.end(), [&](int x, int y) { return start[x] < start[y] || (start[x] == start[y] && x < y); });
  std::vector<int> phys(V, -1);
  std::multimap<std::size_t, int> active;  // end -> virtual register
  // The lowest free register is next, so the tape does not depend on the order frees happened in.
  std::priority_queue<int, std::vector<int>, std::greater<>> free_regs;
  int used = 0;
  for (int r : order) {
    if (start[r] == SIZE_MAX) continue;  // never written (cannot happen for a valid tape)
    while (!active.empty() && active.begin()->first <= start[r]) {
      free_regs.push(phys[active.begin()->second]);
      active.erase(active.begin());
    }
    if (free_regs.empty()) {
      phys[r] = used++;
    } else {
      phys[r] = free_regs.top();
      free_regs.pop();
    }
    active.emplace(end[r], r);
  }
  return {std::move(c.code), std::move(phys), static_cast<std::uint32_t>(used)};
}

}  // namespace

std::uint32_t tape_registers(const Lowered& lowered) {
  std::string none;
  return allocated(lowered, none).used;
}

std::optional<Tape> compile_tape(const Lowered& L, std::string& error) {
  if (L.textures) return error = "the formula reads a field from point to point, and the interpreter reads no texture", std::nullopt;
  if (L.formed) return error = "the formula reads the row of each copy, and the interpreter reads no rows", std::nullopt;
  if (L.max_depth > kTapeCounters) {
    error = "the expression nests " + std::to_string(L.max_depth) + " loops; the interpreter has " +
            std::to_string(kTapeCounters) + " loop counters";
    return std::nullopt;
  }
  const Allocated c = allocated(L, error);
  const auto& [code, phys, used] = c;
  if (used > kTapeRegisters) {
    error = "the expression needs " + std::to_string(used) + " registers; the interpreter has " +
            std::to_string(kTapeRegisters);
    return std::nullopt;
  }

  Tape t;
  t.instructions = static_cast<std::uint32_t>(code.size());
  t.registers = used;
  t.words = {t.instructions, t.registers, kTapeMagic, 0};
  for (const VInstr& i : code) {
    const std::uint32_t dst = i.op == TapeOp::Out ? static_cast<std::uint32_t>(i.dst)
                              : i.dst >= 0        ? static_cast<std::uint32_t>(phys[i.dst])
                                                  : 0;
    const std::uint32_t b = i.b + (i.op == static_cast<TapeOp>(ExprOp::Sampled) ? t.headers() : 0);
    const std::uint32_t above = i.op == static_cast<TapeOp>(ExprOp::Random) ? 0xFFFF0000u : 0;  // what a register leaves of a field
    auto field = [&](int reg, std::uint32_t literal) { return reg >= 0 ? static_cast<std::uint32_t>(phys[reg]) | (literal & above) : literal; };
    t.words.insert(t.words.end(), {i.code | dst << 8, field(i.ra, i.a), field(i.rb, b), field(i.rc, i.c)});
  }
  put_headers(t.words, L);
  // The interpreter does not zero its registers, which this guarantees.
  if (std::string why = tape_undefined_read(t.words); !why.empty()) {
    error = "internal: the tape compiler emitted " + why;
    return std::nullopt;
  }
  return t;
}

std::string tape_undefined_read(std::span<const std::uint32_t> tape) {
  if (tape.size() < 4 || tape.size() / 4 - 1 < tape[0]) return "a truncated tape";
  const std::uint32_t n = tape[0];
  std::vector<bool> defined(kTapeRegisters, false);
  std::vector<std::vector<bool>> outer;  // the defined set at each open LoopBegin
  for (std::uint32_t pc = 1; pc <= n; ++pc) {
    const std::uint32_t w0 = tape[4 * pc], op = w0 & 255u, dst = (w0 >> 8) & (kTapeRegisters - 1);
    const std::uint32_t held = op == static_cast<std::uint32_t>(ExprOp::Random) ? 0xFFFFu : 0xFFFFFFFFu;  // the seed is above
    const std::uint32_t operands[3] = {tape[4 * pc + 1] & held, tape[4 * pc + 2] & held, tape[4 * pc + 3]};
    std::uint32_t reads = 0;
    bool writes = true;
    switch (static_cast<TapeOp>(op)) {
      case TapeOp::Const: case TapeOp::Leaf: case TapeOp::Param: case TapeOp::LoopIndex: break;
      case TapeOp::Mov: reads = 1; break;
      case TapeOp::Out: reads = 1, writes = false; break;
      case TapeOp::LoopBegin: outer.push_back(defined), writes = false; break;
      case TapeOp::LoopEnd:
        if (outer.empty()) return "a LoopEnd without its LoopBegin at instruction " + std::to_string(pc);
        // The body may run no times: after the loop only what was defined before it is.
        defined = std::move(outer.back());
        outer.pop_back();
        writes = false;
        break;
      default:
        if ((op < static_cast<std::uint32_t>(ExprOp::Add) || op > static_cast<std::uint32_t>(ExprOp::Select)) &&
            op != static_cast<std::uint32_t>(ExprOp::Mod) && op != static_cast<std::uint32_t>(ExprOp::Sampled) &&
            op != static_cast<std::uint32_t>(ExprOp::Random))
          return "an unknown op " + std::to_string(op) + " at instruction " + std::to_string(pc);
        reads = op == static_cast<std::uint32_t>(ExprOp::Random) ? 3 : eval::op_row(static_cast<eval::ExprOp>(op)).arity;
    }
    for (std::uint32_t k = 0; k < reads; ++k)
      if (operands[k] >= kTapeRegisters || !defined[operands[k]])
        return "a read of register " + std::to_string(operands[k]) + " before any write, at instruction " +
               std::to_string(pc);
    if (writes) defined[dst] = true;
  }
  return outer.empty() ? "" : "a LoopBegin without its LoopEnd";
}

}  // namespace palladion::render::expr
