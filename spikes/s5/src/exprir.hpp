// S5 prototype ExprIR: a pure scalar expression DAG with three leaves (u, v, t),
// forward-mode derivatives in d/du and d/dv, and an authoritative f64 CPU evaluator.
// Spike code (P1-D1: spikes/ are never merged into production paths).
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <map>

namespace s5 {

enum class Op : uint8_t {
  Const, U, V, T,                       // leaves (T = binding time `Time`, a uniform)
  Add, Sub, Mul, Div, Neg,
  Sin, Cos, Tan, Exp, Log, Sqrt,
  Abs, Floor, Min, Max,                 // decision points (piecewise)
  Lt, Eq,                               // bool-typed decision points
  Select,                               // select(cond, a, b): both arms pure, cond picks
  COUNT
};
const char* op_name(Op);
bool op_is_bool(Op);
bool op_is_decision(Op);  // Abs, Floor, Min, Max, Lt, Eq

struct Node { Op op; int a = -1, b = -1, c = -1; double k = 0.0; };

// A function graph: up to 3 outputs (position components). Nodes are in topological order.
struct Graph {
  std::vector<Node> nodes;
  int out[3] = {-1, -1, -1};
  int n_out = 0;
};

// ---- builder (tracing-style, hash-consed so the DAG shares subexpressions) ----
struct Builder;
struct E { Builder* g; int id; };
struct Builder {
  Graph G;
  std::map<std::tuple<int,int,int,int,uint64_t>, int> memo;
  int add(Op op, int a = -1, int b = -1, int c = -1, double k = 0.0);
  E c(double k) { return {this, add(Op::Const, -1, -1, -1, k)}; }
  E u() { return {this, add(Op::U)}; }
  E v() { return {this, add(Op::V)}; }
  E t() { return {this, add(Op::T)}; }
};
inline E mk(Op op, E a) { return {a.g, a.g->add(op, a.id)}; }
inline E mk(Op op, E a, E b) { return {a.g, a.g->add(op, a.id, b.id)}; }
inline E lift(E like, double k) { return like.g->c(k); }
inline E operator+(E a, E b) { return mk(Op::Add, a, b); }
inline E operator-(E a, E b) { return mk(Op::Sub, a, b); }
inline E operator*(E a, E b) { return mk(Op::Mul, a, b); }
inline E operator/(E a, E b) { return mk(Op::Div, a, b); }
inline E operator-(E a) { return mk(Op::Neg, a); }
inline E operator+(E a, double k) { return a + lift(a, k); }
inline E operator+(double k, E a) { return lift(a, k) + a; }
inline E operator-(E a, double k) { return a - lift(a, k); }
inline E operator-(double k, E a) { return lift(a, k) - a; }
inline E operator*(E a, double k) { return a * lift(a, k); }
inline E operator*(double k, E a) { return lift(a, k) * a; }
inline E operator/(E a, double k) { return a / lift(a, k); }
inline E operator/(double k, E a) { return lift(a, k) / a; }
inline E sin(E a) { return mk(Op::Sin, a); }
inline E cos(E a) { return mk(Op::Cos, a); }
inline E tan(E a) { return mk(Op::Tan, a); }
inline E exp(E a) { return mk(Op::Exp, a); }
inline E log(E a) { return mk(Op::Log, a); }
inline E sqrt(E a) { return mk(Op::Sqrt, a); }
inline E abs(E a) { return mk(Op::Abs, a); }
inline E floor(E a) { return mk(Op::Floor, a); }
inline E min(E a, E b) { return mk(Op::Min, a, b); }
inline E max(E a, E b) { return mk(Op::Max, a, b); }
inline E lt(E a, E b) { return mk(Op::Lt, a, b); }
inline E eq(E a, E b) { return mk(Op::Eq, a, b); }
inline E select(E c, E a, E b) { return {c.g, c.g->add(Op::Select, c.id, a.id, b.id)}; }
inline E sq(E a) { return a * a; }

// ---- authoritative CPU evaluator: f64 values plus forward-mode d/du, d/dv ----
struct Dual { double v = 0, du = 0, dv = 0; };

// Decision forcing: for a decision node near its threshold the CPU may be asked to take a
// specific side, so the GPU result can be matched against either one-sided limit.
// Lt/Eq: 0 = false, 1 = true. Abs/Min/Max: 0/1 = which arm. Floor: 0 = round(a)-1, 1 = round(a).
struct Near { int node; double margin; };
struct EvalOut {
  Dual out[3];
  Dual err[3];              // first-order f32 forward-error bound of out (value, d/du, d/dv) on a GPU target

  std::vector<Near> near;   // decision nodes within the registered margin (filled when requested)
};
void eval_cpu(const Graph& g, double u, double v, double t, EvalOut& r,
              const std::map<int,int>* force = nullptr, double near_rel = 0.0);

// ---- emission helpers shared by every backend ----
// Reachability-pruned live node list (topological), for emitters and the tape compiler.
std::vector<int> live_nodes(const Graph& g);
// Structural hash: op structure only (constants excluded) and with constants.
uint64_t hash_graph(const Graph& g, bool include_constants);

} // namespace s5
