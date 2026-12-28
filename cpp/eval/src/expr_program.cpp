#include "palladion/eval/expr_program.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

#include "node_marks.h"

namespace palladion::eval {

std::optional<Program> Program::compile(const Graph& graph, std::span<const std::uint32_t> outputs,
                                        std::uint32_t param_count, std::string& error,
                                        std::span<const NodeFacts> facts) {
  const auto& src = graph.nodes;
  const bool checked = !facts.empty();
  // The live subgraph: what the outputs reach, in source order. Its cost is its own size, not the
  // graph's: creating an evaluator compiles every expression of the package from the one graph.
  NodeMarks live(src.size());
  // Kept across calls: an evaluator compiles tens of thousands of expressions.
  thread_local std::vector<std::uint32_t> stack, from_live;
  stack.clear();
  from_live.clear();
  std::size_t operands = 0;
  for (std::uint32_t o : outputs) {
    if (o >= src.size()) {
      error = "output " + std::to_string(o) + " is not a node of the graph";
      return std::nullopt;
    }
    stack.push_back(o);
  }
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (!live.mark(x)) continue;
    from_live.push_back(x);
    // The shape first: what the remapping below follows must be in range and the
    // op's own (a malformed node may carry both a, b, c and args).
    if (!checked)
      if (std::string e = shape_error(src[x], x); !e.empty()) {
        error = e;
        return std::nullopt;
      }
    for (std::uint32_t o : src[x].operands()) stack.push_back(o), ++operands;
  }
  std::sort(from_live.begin(), from_live.end());
  for (std::uint32_t k = 0; k < from_live.size(); ++k) live.value(from_live[k]) = k;
  std::vector<NodeFacts> own;  // of the live nodes, where the caller has none of the graph's
  if (!checked && !from_live.empty()) {
    Graph sub;
    sub.nodes.reserve(from_live.size());
    for (const std::uint32_t at : from_live) {
      ExprNode n = src[at];
      for (std::uint32_t* o : {&n.a, &n.b, &n.c})
        if (*o != kNone) *o = live.value(*o);
      for (std::uint32_t& o : n.args) o = live.value(o);
      if (n.op == ExprOp::Sampled)
        if (const auto t = graph.tables.find(n.resource); t != graph.tables.end()) sub.tables.insert(*t);
      if (n.op == ExprOp::Field)
        if (const auto f = graph.fields.find(n.index); f != graph.fields.end()) sub.fields.insert(*f);
      if (n.op == ExprOp::ScaleColor)
        if (const auto s = graph.scales.find(n.index); s != graph.scales.end()) sub.scales.insert(*s);
      sub.nodes.push_back(std::move(n));
    }
    own = validate(sub, error);
    if (own.empty()) {
      // Name the node by its index in the caller's graph.
      for (std::size_t i = 0; i < from_live.size(); ++i) {
        const std::string local = "expression node " + std::to_string(i) + " ";
        if (error.starts_with(local)) {
          error = "expression node " + std::to_string(from_live[i]) + error.substr(local.size() - 1);
          break;
        }
      }
      return std::nullopt;
    }
  }

  Program p;
  p.param_count_ = param_count;
  p.nodes_.reserve(from_live.size());
  p.top_.reserve(from_live.size());
  p.operands_.reserve(operands);
  p.outputs_.reserve(outputs.size());
  for (std::uint32_t i = 0; i < from_live.size(); ++i) {
    const ExprNode& n = src[from_live[i]];
    const NodeFacts& fact = checked ? facts[from_live[i]] : own[i];
    if (n.op == ExprOp::Param && n.index >= param_count) {
      error = "expression node " + std::to_string(from_live[i]) + " reads Param " + std::to_string(n.index) +
              ", but its consumer has " + std::to_string(param_count) + " parameter(s)";
      return std::nullopt;
    }
    Node c{n.op, n.type, fact.free, from_live[i], static_cast<std::uint32_t>(p.operands_.size()), 0,
           n.value, n.index, fact.states, kNone, nullptr, nullptr, nullptr};
    if (n.op == ExprOp::Sampled) {
      const auto t = graph.tables.find(n.resource);
      if (t == graph.tables.end() || !t->second || t->second->count() < 2) {
        error = "expression node " + std::to_string(from_live[i]) + " reads sampled function resource " +
                std::to_string(n.resource) +
                ", which is not bound to a valid table (a bare graph has no resources; a package's graph binds them)";
        return std::nullopt;
      }
      p.tables_.push_back(t->second);
      c.table = t->second.get();
    }
    if (n.op == ExprOp::Field) {
      const auto f = graph.fields.find(n.index);
      if (f == graph.fields.end() || !f->second) {
        error = "expression node " + std::to_string(from_live[i]) + " reads a field, Composition.column_reads[" + std::to_string(n.index) +
                "], which is not bound to one (a bare graph has no resources; a package's graph binds them)";
        return std::nullopt;
      }
      p.fields_.push_back(f->second);
      c.field = f->second.get();
    }
    if (n.op == ExprOp::ScaleColor) {
      const auto s = graph.scales.find(n.index);
      if (s == graph.scales.end() || !s->second) {
        error = "expression node " + std::to_string(from_live[i]) + " reads the colour of a scale, Composition.column_reads[" +
                std::to_string(n.index) + "], which is not bound to one (a bare graph has no scales; a package's graph binds them)";
        return std::nullopt;
      }
      p.scales_.push_back(s->second);
      c.scale = s->second.get();
    }
    for (std::uint32_t o : n.operands()) p.operands_.push_back(live.value(o));
    c.count = static_cast<std::uint32_t>(p.operands_.size()) - c.first;
    if (n.op == ExprOp::Loop) c.body = p.loops_++;
    p.columns_ = p.columns_ || n.op == ExprOp::Column;
    p.nodes_.push_back(c);
    if (!c.free) p.top_.push_back(i);
  }
  for (std::uint32_t o : outputs) {
    const std::uint32_t l = live.value(o);
    if (p.nodes_[l].free) {
      error = "expression node " + std::to_string(o) + " depends on a loop variable outside its loop";
      return std::nullopt;
    }
    if (p.nodes_[l].type == ExprType::Tuple) {
      error = "expression node " + std::to_string(o) + " is a loop; its values are read with LoopResult";
      return std::nullopt;
    }
    p.outputs_.push_back(l);
  }
  // Each loop's body: the free nodes its updates reach, its nested loops' updates excluded.
  if (p.loops_ == 0) return p;
  p.bodies_.resize(p.loops_);
  std::vector<std::uint32_t> mark(p.nodes_.size(), kNone);
  for (std::uint32_t l = 0; l < p.nodes_.size(); ++l) {
    const Node& loop = p.nodes_[l];
    if (loop.op != ExprOp::Loop) continue;
    std::vector<std::uint32_t>& body = p.bodies_[loop.body];
    stack.assign(p.operands_.begin() + loop.first + loop.states, p.operands_.begin() + loop.first + loop.count);
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (!p.nodes_[x].free || mark[x] == l) continue;
      mark[x] = l;
      body.push_back(x);
      const Node& n = p.nodes_[x];
      const std::uint32_t reach = n.op == ExprOp::Loop ? n.states : n.count;
      for (std::uint32_t k = 0; k < reach; ++k) stack.push_back(p.operands_[n.first + k]);
    }
    std::sort(body.begin(), body.end());
  }
  return p;
}

// ------------------------------------------------------------------ evaluation

std::size_t Program::graph_nodes() const {
  std::size_t n = 0;
  for (const Node& x : nodes_) n = std::max(n, std::size_t(x.graph_index) + 1);
  return n;
}

Program::Split Program::split() const {
  Split out{*this, *this};
  // What reads a parameter, itself or through its operands (a loop's include its updates).
  std::vector<char> varies(nodes_.size(), 0);
  for (std::uint32_t i = 0; i < nodes_.size(); ++i) {
    const Node& n = nodes_[i];
    varies[i] = n.op == ExprOp::Param;
    for (std::uint32_t k = 0; k < n.count; ++k) varies[i] |= varies[operands_[n.first + k]];
  }
  // From the outputs down to the first nodes on each way that read none, outside every loop.
  std::vector<char> in_line(nodes_.size(), 0), in_instant(nodes_.size(), 0);
  std::vector<std::uint32_t> stack(outputs_.begin(), outputs_.end()), ends;
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (in_line[x]) continue;
    in_line[x] = 1;
    const Node& n = nodes_[x];
    if (n.free || varies[x]) stack.insert(stack.end(), operands_.begin() + n.first, operands_.begin() + n.first + n.count);
    else if (n.op != ExprOp::Const) ends.push_back(x);
  }
  std::sort(ends.begin(), ends.end());
  for (std::uint32_t j = 0; j < ends.size(); ++j) {
    Node& n = out.line.nodes_[ends[j]];
    n.op = ExprOp::Read, n.index = j, n.count = 0, n.table = nullptr, n.field = nullptr, n.scale = nullptr;
  }
  stack = ends;
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (in_instant[x]) continue;
    in_instant[x] = 1;
    const Node& n = nodes_[x];
    stack.insert(stack.end(), operands_.begin() + n.first, operands_.begin() + n.first + n.count);
  }
  out.instant.outputs_ = std::move(ends);
  out.instant.param_count_ = 0;
  out.line.keep(in_line);
  out.instant.keep(in_instant);
  return out;
}

bool Program::chooses() const {
  return std::any_of(nodes_.begin(), nodes_.end(), [&](const Node& n) {
    return n.op == ExprOp::Select && nodes_[operands_[n.first]].op == ExprOp::Read;
  });
}

std::vector<char> Program::reads_taken(std::span<const double> reads) const {
  std::vector<char> out(reads.size(), 0), seen(nodes_.size(), 0);
  std::vector<std::uint32_t> stack(outputs_.begin(), outputs_.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (seen[x]) continue;
    seen[x] = 1;
    const Node& n = nodes_[x];
    if (n.op == ExprOp::Read) out[n.index] = 1;
    const std::uint32_t* of = operands_.data() + n.first;
    if (n.op == ExprOp::Select && nodes_[of[0]].op == ExprOp::Read) {
      stack.push_back(of[0]), stack.push_back(of[reads[nodes_[of[0]].index] != 0 ? 1 : 2]);
      continue;
    }
    stack.insert(stack.end(), of, of + n.count);
  }
  return out;
}

void Program::keep(std::span<const char> kept) {
  std::vector<std::uint32_t> at(nodes_.size(), kNone), operands;
  std::vector<std::vector<std::uint32_t>> bodies;
  std::vector<Node> nodes;
  for (std::uint32_t i = 0; i < nodes_.size(); ++i) {
    if (!kept[i]) continue;
    at[i] = std::uint32_t(nodes.size());
    Node n = nodes_[i];
    const std::uint32_t first = std::uint32_t(operands.size());
    for (std::uint32_t k = 0; k < n.count; ++k) operands.push_back(at[operands_[n.first + k]]);
    n.first = first;
    if (n.op == ExprOp::Loop) {
      bodies.push_back(std::move(bodies_[n.body]));
      n.body = std::uint32_t(bodies.size() - 1);
    }
    nodes.push_back(n);
  }
  const auto move_to = [&](std::vector<std::uint32_t>& list) {
    std::erase_if(list, [&](std::uint32_t i) { return at[i] == kNone; });
    for (std::uint32_t& i : list) i = at[i];
  };
  move_to(top_), move_to(outputs_);
  for (std::vector<std::uint32_t>& body : bodies) move_to(body);
  nodes_ = std::move(nodes), operands_ = std::move(operands), bodies_ = std::move(bodies);
  loops_ = std::uint32_t(bodies_.size());
}

namespace {

struct ValueD {
  using T = double;
};
struct DualD {
  using T = Dual;
};
struct IntervalD {
  using T = Interval;
};
struct IntervalDualD {
  using T = IntervalDual;
};
struct BoundD {
  struct T {
    Dual v;
    Err e;
  };
};

}  // namespace

/// One evaluation call in domain D.
template <class D>
struct Run {
  using T = typename D::T;
  using Node = Program::Node;

  const Program& p;
  const Point* point = nullptr;
  const Box* box = nullptr;
  Decisions* decisions = nullptr;
  std::vector<T> main;
  std::vector<std::vector<T>> scratch, results;
  std::vector<std::uint32_t> occurrence;

  struct Frame {
    std::vector<T>* slots;
    double k;
    const T* states;
  };

  Run(const Program& program) : p(program), main(program.nodes_.size()), scratch(program.loops_), results(program.loops_) {}

  T& slot(std::uint32_t i, const Frame& f) { return p.nodes_[i].free ? (*f.slots)[i] : main[i]; }

  void top() {
    Frame f{&main, 0, nullptr};
    for (std::uint32_t i : p.top_) node(i, f);
  }

  void loop(std::uint32_t i, const Frame& f) {
    const Node& n = p.nodes_[i];
    const std::uint32_t m = n.states;
    std::vector<T> states(m), next(m);
    for (std::uint32_t j = 0; j < m; ++j) states[j] = slot(p.operands_[n.first + j], f);
    std::vector<T>& sc = scratch[n.body];
    if (sc.empty()) sc.resize(p.nodes_.size());
    const OpRow& row = op_row(ExprOp::Loop);
    for (std::uint32_t k = 0; k < n.index; ++k) {
      Frame g{&sc, static_cast<double>(k), states.data()};
      for (std::uint32_t b : p.bodies_[n.body]) node(b, g);
      for (std::uint32_t j = 0; j < m; ++j) next[j] = carry(row, slot(p.operands_[n.first + m + j], g));
      std::swap(states, next);
    }
    results[n.body] = std::move(states);
  }

  void node(std::uint32_t i, const Frame& f) {
    const Node& n = p.nodes_[i];
    const OpRow& row = op_row(n.op);
    T& out = slot(i, f);
    switch (n.op) {
      case ExprOp::Loop: loop(i, f); return;
      case ExprOp::LoopResult: {
        const Node& l = p.nodes_[p.operands_[n.first]];
        out = carry(row, results[l.body][n.index]);
        return;
      }
      case ExprOp::LoopState: out = carry(row, f.states[n.index]); return;
      default: break;
    }
    OpContext ctx = n.context();
    if (n.op == ExprOp::Column) {
      out = column(n, row, ctx, f);
      return;
    }
    if (row.flags & kLeaf) {
      out = leaf(n, row, ctx, f);
      return;
    }
    T x[kMostOperands]{};
    for (std::uint32_t k = 0; k < n.count; ++k) x[k] = slot(p.operands_[n.first + k], f);
    if ((row.flags & kDecision) && decisions != nullptr) ctx.side = decide(n, row, x);
    out = apply(row, x, ctx);
  }

  /// A value of a table: no parameter moves it, since a row is chosen and never mixed with another.
  T column(const Node& n, const OpRow& row, const OpContext& ctx, const Frame& f) {
    if constexpr (std::is_same_v<D, IntervalD> || std::is_same_v<D, IntervalDualD>) {
      const Interval any{-INFINITY, INFINITY, true, true};
      if constexpr (std::is_same_v<D, IntervalD>) return any;
      else return T{any, any};
    } else {
      const double at = n.count ? value_of(slot(p.operands_[n.first], f)) : 0;
      Dual v;
      v.v = point->columns ? point->columns->value(n.index, n.count ? &at : nullptr) : NAN;
      if constexpr (std::is_same_v<D, ValueD>) return v.v;
      else if constexpr (std::is_same_v<D, DualD>) return v;
      else return T{v, finish(row.f32_bound(&v, nullptr, v, ctx), v, computes(row))};
    }
  }

  int decide(const Node& n, const OpRow& row, const T* x) {
    if constexpr (std::is_same_v<D, DualD> || std::is_same_v<D, BoundD>) {
      if (occurrence.empty()) occurrence.assign(p.nodes_.size(), 0);
      const DecisionRef ref{n.graph_index, occurrence[&n - p.nodes_.data()]++};
      double v[kMostOperands];
      for (std::uint32_t k = 0; k < n.count; ++k) v[k] = value_of(x[k]);
      const Decision d = row.decide(v);
      int side = -1;
      for (const ForcedDecision& fd : decisions->forced)
        if (fd.at == ref) side = fd.side;
      if (decisions->near_margin > 0 && d.margin <= decisions->near_margin)
        decisions->near.push_back({ref, d.margin, side >= 0 ? side : d.side});
      return side;
    }
    return -1;
  }

  /// No finite bound where a bound is not a finite number (inf, or NaN from an
  /// indeterminate product), where the f64 value or a tangent is infinite, or where
  /// the reach of the value or of a tangent leaves f32's range (an f32 overflow).
  ///
  /// A number an operation computes or a constant gives (an F64 result or a Const:
  /// not a Bool decision, which is exact, nor a Select or a tuple, which pass on
  /// what they choose) also carries kUnderflow where f32 may hold it as a
  /// subnormal, an absolute allowance the rules' relative roundings lack: a result
  /// below f32's smallest normal may be flushed to zero (K8's shaders may flush
  /// subnormals; Metal's and Vulkan's defaults allow it), an error up to
  /// FLT_MIN = 2^-126, counted for up to four roundings in one operation's rule.
  /// f32 may hold a subnormal where |r| - e < FLT_MIN, except an exact zero (e = 0):
  /// an exact result that is zero or normal (an integer from floor, a loop's index,
  /// a structurally zero tangent) stays exact.
  static constexpr double kUnderflow = 4 * 0x1p-126;
  static double underflow(double v, double err) {
    if (std::fabs(v) - err >= FLT_MIN || (err == 0 && v == 0)) return err;
    return err + kUnderflow;
  }
  static Err finish(Err e, const Dual& r, bool computes) {
    auto escapes = [](double v, double err) {
      return !std::isfinite(err) || std::isinf(v) || (std::isfinite(v) && std::fabs(v) + err > FLT_MAX);
    };
    e.unbounded |= escapes(r.v, e.v);
    for (int i = 0; i < kTangents; ++i) e.unbounded |= escapes(r.d[i], e.d[i]);
    if (e.unbounded) {
      e.v = INFINITY;
      e.d.fill(INFINITY);
      return e;
    }
    if (computes) {
      e.v = underflow(r.v, e.v);
      for (int i = 0; i < kTangents; ++i) e.d[i] = underflow(r.d[i], e.d[i]);
    }
    return e;
  }
  static bool computes(const OpRow& row) { return row.result == Operand::F64 || row.op == ExprOp::Const; }

  static double value_of(const T& x) {
    if constexpr (std::is_same_v<D, DualD>) return x.v;
    else if constexpr (std::is_same_v<D, BoundD>) return x.v.v;
    else if constexpr (std::is_same_v<D, ValueD>) return x;
    else return 0;
  }

  T carry(const OpRow& row, const T& s) {
    const OpContext ctx;
    if constexpr (std::is_same_v<D, ValueD>) return row.value(&s, ctx);
    else if constexpr (std::is_same_v<D, DualD>) return row.derivative(&s, ctx);
    else if constexpr (std::is_same_v<D, IntervalD>) return row.interval(&s, ctx);
    else if constexpr (std::is_same_v<D, IntervalDualD>)
      return T{row.interval(&s.v, ctx), row.interval_derivative(&s, s.v, ctx)};
    else return T{row.derivative(&s.v, ctx), row.f32_bound(&s.v, &s.e, s.v, ctx)};
  }

  T apply(const OpRow& row, const T* x, const OpContext& ctx) {
    if constexpr (std::is_same_v<D, ValueD>) {
      return row.value(x, ctx);
    } else if constexpr (std::is_same_v<D, DualD>) {
      return row.derivative(x, ctx);
    } else if constexpr (std::is_same_v<D, IntervalD>) {
      return enclose(row, x, ctx);
    } else if constexpr (std::is_same_v<D, IntervalDualD>) {
      Interval v[kMostOperands];
      for (int k = 0; k < kMostOperands; ++k) v[k] = x[k].v;
      const Interval r = enclose(row, v, ctx);
      return T{r, row.interval_derivative(x, r, ctx)};
    } else {
      Dual xd[kMostOperands];
      Err xe[kMostOperands];
      for (int k = 0; k < kMostOperands; ++k) {
        xd[k] = x[k].v;
        xe[k] = x[k].e;
      }
      const Dual r = row.derivative(xd, ctx);
      Err e = row.f32_bound(xd, xe, r, ctx);
      // An operand with no finite bound leaves none here (Select's rule decides its own).
      if (row.op != ExprOp::Select)
        for (int k = 0; k < kMostOperands; ++k) e.unbounded |= xe[k].unbounded;
      return T{r, finish(e, r, computes(row))};
    }
  }

  static Interval enclose(const OpRow& row, const Interval* x, const OpContext& ctx) {
    Interval r = row.interval(x, ctx);
    if (r.is_point() && !r.may_be_nan) r.may_jump = false;  // constant over the box
    return r;
  }

  /// A leaf's binding, then its rule.
  T leaf(const Node& n, const OpRow& row, const OpContext& ctx, const Frame& f) {
    if constexpr (std::is_same_v<D, IntervalD> || std::is_same_v<D, IntervalDualD>) {
      Interval b;
      switch (n.op) {
        case ExprOp::Const: b = Interval::point(n.value); break;
        case ExprOp::Time: b = box->time; break;
        case ExprOp::Read: b = box->reads[n.index]; break;
        case ExprOp::Param: b = box->params[n.index]; break;
        default: b = Interval::point(f.k); break;  // LoopIndex
      }
      if constexpr (std::is_same_v<D, IntervalD>) {
        return row.interval(&b, ctx);
      } else {
        const IntervalDual seeded{b, Interval::point(n.op == ExprOp::Param && n.index == 0 ? 1.0 : 0.0)};
        return T{row.interval(&b, ctx), row.interval_derivative(&seeded, b, ctx)};
      }
    } else {
      Dual b;
      switch (n.op) {
        case ExprOp::Const: b.v = n.value; break;
        case ExprOp::Time: b.v = point->time; break;
        case ExprOp::Read: b.v = point->reads[n.index]; break;
        case ExprOp::Param:
          b.v = point->params[n.index];
          if (n.index < kTangents) b.d[n.index] = 1;
          break;
        default: b.v = f.k; break;  // LoopIndex
      }
      if constexpr (std::is_same_v<D, ValueD>) return row.value(&b.v, ctx);
      else if constexpr (std::is_same_v<D, DualD>) return row.derivative(&b, ctx);
      else {
        const Dual v = row.derivative(&b, ctx);
        return T{v, finish(row.f32_bound(&b, nullptr, v, ctx), v, computes(row))};
      }
    }
  }
};

void Program::evaluate(const Point& pt, std::span<double> out) const {
  if (loops_ == 0 && !columns_) {
    // The values of a program with no loop, which is nearly every one, evaluated once a frame for a clip
    // in force and wherever an instant is asked alone: the same rules in the same order as Run, the
    // arithmetic written here (each is one IEEE operation, the table's own) and no allocation a call.
    thread_local std::vector<double> scratch;
    if (scratch.size() < nodes_.size()) scratch.resize(nodes_.size());
    double* const v = scratch.data();
    const std::uint32_t* const from = operands_.data();
    const std::size_t count = nodes_.size();
    for (std::size_t i = 0; i < count; ++i) {
      const Node& n = nodes_[i];
      const std::uint32_t* const x = from + n.first;
      switch (n.op) {
        case ExprOp::Const: v[i] = n.value; break;
        case ExprOp::Time: v[i] = pt.time; break;
        case ExprOp::Read: v[i] = pt.reads[n.index]; break;
        case ExprOp::Param: v[i] = pt.params[n.index]; break;
        case ExprOp::Add: v[i] = v[x[0]] + v[x[1]]; break;
        case ExprOp::Sub: v[i] = v[x[0]] - v[x[1]]; break;
        case ExprOp::Mul: v[i] = v[x[0]] * v[x[1]]; break;
        case ExprOp::Div: v[i] = v[x[0]] / v[x[1]]; break;
        case ExprOp::Neg: v[i] = -v[x[0]]; break;
        case ExprOp::Lt: v[i] = v[x[0]] < v[x[1]] ? 1.0 : 0.0; break;
        case ExprOp::Le: v[i] = v[x[0]] <= v[x[1]] ? 1.0 : 0.0; break;
        case ExprOp::Select: v[i] = v[x[0]] != 0 ? v[x[1]] : v[x[2]]; break;
        default: {
          const double a[kMostOperands] = {v[x[0]], n.count > 1 ? v[x[1]] : 0, n.count > 2 ? v[x[2]] : 0, n.count > 3 ? v[x[3]] : 0};
          v[i] = op_row(n.op).value(a, n.context());
        }
      }
    }
    for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = v[outputs_[i]];
    return;
  }
  Run<ValueD> r(*this);
  r.point = &pt;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::evaluate(const Point& pt, std::span<Dual> out, Decisions* decisions) const {
  Run<DualD> r(*this);
  r.point = &pt;
  r.decisions = decisions;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::evaluate(const Box& b, std::span<Interval> out) const {
  Run<IntervalD> r(*this);
  r.box = &b;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::evaluate(const Box& b, std::span<IntervalDual> out) const {
  Run<IntervalDualD> r(*this);
  r.box = &b;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::bound(const Point& pt, std::span<Dual> values, std::span<Err> errors, Decisions* decisions) const {
  Run<BoundD> r(*this);
  r.point = &pt;
  r.decisions = decisions;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) {
    values[i] = r.main[outputs_[i]].v;
    errors[i] = r.main[outputs_[i]].e;
  }
}

}  // namespace palladion::eval
