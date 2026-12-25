#include "expr_line.h"

#include "palladion/eval/fields.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace palladion::eval {

namespace {

bool clean(const Interval& a) { return !a.may_jump && !a.may_be_nan; }
bool finite(const Interval& a) { return std::isfinite(a.lo) && std::isfinite(a.hi); }

/// The table's enclosure of an operation, as Program's evaluators take it.
IntervalDual enclosed(const OpRow& row, const IntervalDual* x, const OpContext& ctx) {
  Interval v[kMostOperands];
  for (int k = 0; k < kMostOperands; ++k) v[k] = x[k].v;
  Interval r = row.interval(v, ctx);
  if (r.is_point() && !r.may_be_nan) r.may_jump = false;  // constant over the box
  return {r, row.interval_derivative(x, r, ctx)};
}

}  // namespace

/// Runs a Program once over names instead of numbers, writing down what depends on Param 0.
struct LineProgram::Writer {
  using Node = Program::Node;

  /// A value: a constant of the line, or the result of a written operation (`at`: an index in
  /// `written`, or kParam). Both carry their enclosure over the whole range.
  struct Name {
    static constexpr std::int32_t kConstant = -2, kParam = -1;
    std::int32_t at = kConstant;
    double value = 0;       // of a constant
    IntervalDual box{};
    bool zero = false;      // 0 (of either sign) at every parameter of the range, and unmarked
    bool never_minus = false;  // never the zero with a minus sign
    bool constant() const { return at == kConstant; }
  };
  struct Written {
    const Node* node;
    std::uint8_t count;
    Name in[kMostOperands];
  };
  struct Frame {
    std::vector<Name>* slots;
    double k;
    const Name* states;
  };

  const Program& p;
  double seconds;
  std::span<const double> reads;
  Interval range;
  std::span<const Interval> around;
  std::vector<Name> main;
  std::vector<std::vector<Name>> scratch, results;
  std::vector<Written> written;
  std::size_t spent = 0;  // nodes visited: what writing a loop out costs
  bool too_long = false;

  Name& slot(std::uint32_t i, const Frame& f) { return p.nodes_[i].free ? (*f.slots)[i] : main[i]; }

  void run() {
    main.resize(p.nodes_.size());
    scratch.resize(p.loops_);
    results.resize(p.loops_);
    Frame f{&main, 0, nullptr};
    for (std::uint32_t i : p.top_) {
      node(i, f);
      if (too_long) return;
    }
  }

  void loop(std::uint32_t i, const Frame& f) {
    const Node& n = p.nodes_[i];
    const std::uint32_t m = n.states;
    std::vector<Name> states(m), next(m);
    for (std::uint32_t j = 0; j < m; ++j) states[j] = slot(p.operands_[n.first + j], f);
    std::vector<Name>& sc = scratch[n.body];
    if (sc.empty()) sc.resize(p.nodes_.size());
    for (std::uint32_t k = 0; k < n.index; ++k) {
      Frame g{&sc, static_cast<double>(k), states.data()};
      for (std::uint32_t b : p.bodies_[n.body]) {
        node(b, g);
        if (too_long) return;
      }
      for (std::uint32_t j = 0; j < m; ++j) next[j] = slot(p.operands_[n.first + m + j], g);
      std::swap(states, next);
    }
    results[n.body] = std::move(states);
  }

  static Name constant_of(double v, const IntervalDual& box) {
    Name x;
    x.value = v;
    x.box = box;
    x.zero = v == 0 && box.v.lo == 0 && box.v.hi == 0 && clean(box.v) && box.d.lo == 0 && box.d.hi == 0 && clean(box.d);
    x.never_minus = !(v == 0 && std::signbit(v));
    return x;
  }

  void node(std::uint32_t i, const Frame& f) {
    if (++spent > kMostOps) {
      too_long = true;
      return;
    }
    const Node& n = p.nodes_[i];
    Name& out = slot(i, f);
    auto leaf = [](double v) { return constant_of(v, {Interval::point(v), Interval::point(0.0)}); };
    switch (n.op) {
      case ExprOp::Loop: loop(i, f); return;
      case ExprOp::LoopResult: out = results[p.nodes_[p.operands_[n.first]].body][n.index]; return;
      case ExprOp::LoopState: out = f.states[n.index]; return;
      case ExprOp::Const: out = leaf(n.value); return;
      case ExprOp::Time: out = leaf(seconds); return;
      case ExprOp::Read:
        out = around.empty() ? leaf(reads[n.index]) : constant_of(reads[n.index], {around[n.index], Interval::point(0.0)});
        return;
      case ExprOp::LoopIndex: out = leaf(f.k); return;
      case ExprOp::Param:
        out = Name{};
        out.at = Name::kParam;
        out.box = {range, Interval::point(1.0)};
        return;
      default: break;
    }
    const OpRow& row = op_row(n.op);
    const OpContext ctx = n.context();
    Name x[kMostOperands];
    bool constant = true;
    for (std::uint32_t k = 0; k < n.count; ++k) {
      x[k] = slot(p.operands_[n.first + k], f);
      constant &= x[k].constant();
    }
    const IntervalDual boxes[kMostOperands] = {x[0].box, x[1].box, x[2].box, x[3].box};
    const IntervalDual box = enclosed(row, boxes, ctx);
    if (constant) {
      const double v[kMostOperands] = {x[0].value, x[1].value, x[2].value, x[3].value};
      out = constant_of(row.value(v, ctx), box);
      return;
    }
    // What the rules pass on unchanged is not written: a branch whose condition is decided, and
    // the other operand of an addition of 0 (whose sum of two zeros is the first's, or +0).
    if (n.op == ExprOp::Select && x[0].constant() && x[0].box.v.is_point() && clean(x[0].box.v)) {
      out = x[x[0].value != 0 ? 1 : 2];
      return;
    }
    if (n.op == ExprOp::Add && (x[0].zero || x[1].zero)) {
      const Name& other = x[x[0].zero ? 1 : 0];
      if (other.never_minus) {
        out = other;
        return;
      }
    }
    Name r;
    r.at = static_cast<std::int32_t>(written.size());
    r.box = box;
    r.never_minus = n.op == ExprOp::Add && (x[0].never_minus || x[1].never_minus);
    auto tame = [](const Name& a) { return clean(a.box.v) && finite(a.box.v) && clean(a.box.d) && finite(a.box.d); };
    switch (n.op) {
      case ExprOp::Mul: r.zero = (x[0].zero && tame(x[1])) || (x[1].zero && tame(x[0])); break;
      case ExprOp::Div: r.zero = x[0].zero && tame(x[1]) && (x[1].box.v.lo > 0 || x[1].box.v.hi < 0); break;
      case ExprOp::Neg: r.zero = x[0].zero; break;
      case ExprOp::Add: r.zero = x[0].zero && x[1].zero; break;
      default: break;
    }
    written.push_back({&n, static_cast<std::uint8_t>(n.count), {x[0], x[1], x[2], x[3]}});
    out = r;
  }
};

std::optional<LineProgram> LineProgram::make(const Program& program, double seconds, std::span<const double> reads,
                                             double lo, double hi, std::span<const Interval> around) {
  Writer w{program, seconds, reads, Interval::of(std::min(lo, hi), std::max(lo, hi)), around, {}, {}, {}, {}};
  w.run();
  if (w.too_long) return std::nullopt;
  LineProgram out;
  out.around_ = !around.empty();
  // The last operation that reads each result: none for one no output reaches.
  constexpr std::int32_t kNever = -1;
  const std::int32_t end = static_cast<std::int32_t>(w.written.size());
  std::vector<std::int32_t> last(w.written.size(), kNever), at(w.written.size(), 0);
  for (std::uint32_t o : program.outputs_)
    if (const auto& x = w.main[o]; x.at >= 0) last[std::size_t(x.at)] = end;
  for (std::int32_t i = end; i-- > 0;) {
    if (last[std::size_t(i)] == kNever) continue;
    const Writer::Written& o = w.written[std::size_t(i)];
    for (int k = 0; k < o.count; ++k)
      if (o.in[k].at >= 0) last[std::size_t(o.in[k].at)] = std::max(last[std::size_t(o.in[k].at)], i);
  }
  // Registers, taken again after a result's last reader: a long sum needs a few.
  std::vector<std::int32_t> free;
  auto ref = [&](const Writer::Name& x) -> Ref {
    if (x.at >= 0) return at[std::size_t(x.at)];
    if (x.at == Writer::Name::kParam) return 0;
    out.constants_.push_back({x.value, x.box});
    return ~static_cast<Ref>(out.constants_.size() - 1);
  };
  for (std::int32_t i = 0; i < end; ++i) {
    if (last[std::size_t(i)] == kNever) continue;
    const Writer::Written& o = w.written[std::size_t(i)];
    Op op{o.node->op, o.count, o.node->context(), 0, {}};
    for (int k = 0; k < o.count; ++k) op.in[k] = ref(o.in[k]);
    if (free.empty()) free.push_back(static_cast<std::int32_t>(out.registers_++));
    op.out = at[std::size_t(i)] = free.back();  // no operand's: those are given back after
    free.pop_back();
    for (int k = 0; k < o.count; ++k) {
      const std::int32_t from = o.in[k].at;
      if (from >= 0 && last[std::size_t(from)] == i) {
        free.push_back(at[std::size_t(from)]);
        last[std::size_t(from)] = end;  // given back once, though it be read twice here
      }
    }
    out.ops_.push_back(op);
  }
  for (std::uint32_t o : program.outputs_) out.outputs_.push_back(ref(w.main[o]));
  out.values_.resize(out.registers_ * kLanes);
  out.ends_.resize(out.registers_ * 4 * kLanes);
  out.marks_.resize(out.registers_ * kLanes);
  return out;
}

void LineProgram::point_op(const Op& op, std::size_t n) {
  double* r = values_.data() + std::size_t(op.out) * kLanes;
  // An operand at a lane: a register's, or a constant.
  auto two = [&](auto f) {
    const Ref a = op.in[0], b = op.in[1];
    if (a >= 0 && b >= 0) {
      const double *x = values_.data() + std::size_t(a) * kLanes, *y = values_.data() + std::size_t(b) * kLanes;
      for (std::size_t i = 0; i < n; ++i) r[i] = f(x[i], y[i]);
    } else if (a >= 0) {
      const double* x = values_.data() + std::size_t(a) * kLanes;
      const double y = constants_[std::size_t(~b)].value;
      for (std::size_t i = 0; i < n; ++i) r[i] = f(x[i], y);
    } else {
      const double x = constants_[std::size_t(~a)].value;
      const double* y = values_.data() + std::size_t(b) * kLanes;
      for (std::size_t i = 0; i < n; ++i) r[i] = f(x, y[i]);
    }
  };
  switch (op.op) {
    case ExprOp::Add: two([](double a, double b) { return a + b; }); return;
    case ExprOp::Sub: two([](double a, double b) { return a - b; }); return;
    case ExprOp::Mul: two([](double a, double b) { return a * b; }); return;
    case ExprOp::Div: two([](double a, double b) { return a / b; }); return;
    default: break;
  }
  const ValueRule rule = op_row(op.op).value;
  const OpContext& ctx = op.context;
  for (std::size_t i = 0; i < n; ++i) {
    double x[kMostOperands] = {};
    for (int k = 0; k < op.count; ++k)
      x[k] = op.in[k] >= 0 ? values_[std::size_t(op.in[k]) * kLanes + i] : constants_[std::size_t(~op.in[k])].value;
    r[i] = rule(x, ctx);
  }
}

void LineProgram::points(std::span<const double> t, double* out) {
  for (std::size_t from = 0; from < t.size(); from += kLanes) {
    const std::size_t n = std::min(kLanes, t.size() - from);
    std::copy_n(t.data() + from, n, values_.data());
    for (const Op& op : ops_) point_op(op, n);
    for (std::size_t k = 0; k < outputs_.size(); ++k) {
      double* to = out + k * t.size() + from;
      if (const Ref r = outputs_[k]; r >= 0) std::copy_n(values_.data() + std::size_t(r) * kLanes, n, to);
      else std::fill_n(to, n, constants_[std::size_t(~r)].value);
    }
  }
}

/// One lane by the table's rules.
void LineProgram::enclose_one(const Op& op, std::size_t i) {
  using E = EnclosureLanes;
  IntervalDual x[kMostOperands];
  for (int k = 0; k < op.count; ++k) {
    if (op.in[k] < 0) {
      x[k] = constants_[std::size_t(~op.in[k])].box;
      continue;
    }
    const E a = lanes(op.in[k]);
    const std::uint8_t m = a.mark[i];
    x[k] = {{a.lo[i], a.hi[i], (m & E::kValueJump) != 0, (m & E::kValueNan) != 0},
            {a.dlo[i], a.dhi[i], (m & E::kSlopeJump) != 0, (m & E::kSlopeNan) != 0}};
  }
  const IntervalDual r = enclosed(op_row(op.op), x, op.context);
  const E to = lanes(op.out);
  to.lo[i] = r.v.lo;
  to.hi[i] = r.v.hi;
  to.dlo[i] = r.d.lo;
  to.dhi[i] = r.d.hi;
  to.mark[i] = std::uint8_t((r.v.may_jump ? E::kValueJump : 0) | (r.v.may_be_nan ? E::kValueNan : 0) |
                            (r.d.may_jump ? E::kSlopeJump : 0) | (r.d.may_be_nan ? E::kSlopeNan : 0));
}

void LineProgram::enclose_op(const Op& op, std::size_t n) {
  using E = EnclosureLanes;
  const E to = lanes(op.out);
  const Ref a = op.in[0], b = op.count > 1 ? op.in[1] : 0;
  // Whether every end of n lanes is finite: inf - inf and NaN - NaN are NaN.
  auto bounded = [n](const E& x) {
    double sum = 0;
    for (std::size_t i = 0; i < n; ++i)
      sum += (x.lo[i] - x.lo[i]) + (x.hi[i] - x.hi[i]) + (x.dlo[i] - x.dlo[i]) + (x.dhi[i] - x.dhi[i]);
    return sum == 0;
  };
  auto tame = [&](Ref r) {
    if (r < 0) {
      const IntervalDual& c = constants_[std::size_t(~r)].box;
      return clean(c.v) && clean(c.d) && finite(c.v) && c.d.lo == 0 && c.d.hi == 0;
    }
    const E x = lanes(r);
    std::uint8_t any = 0;
    for (std::size_t i = 0; i < n; ++i) any |= x.mark[i];
    return any == 0 && bounded(x);
  };
  // The common operations on finite, unmarked operands, where the rules' corners are these ends.
  // A result that is not finite is the rules' to say: they have marks to set.
  bool done = false;
  if (op.count < 3 && tame(a) && (op.count < 2 || tame(b))) {
    const auto corners = [](double p, double q, double r, double s, double& lo, double& hi) {
      const double c0 = p * r, c1 = p * s, c2 = q * r, c3 = q * s;
      lo = std::min(std::min(c0, c1), std::min(c2, c3));
      hi = std::max(std::max(c0, c1), std::max(c2, c3));
    };
    // A constant k with a register: a scale of both the value and the slope.
    auto scale = [&](const E& x, auto f) {
      for (std::size_t i = 0; i < n; ++i) {
        const double p = f(x.lo[i]), q = f(x.hi[i]), dp = f(x.dlo[i]), dq = f(x.dhi[i]);
        to.lo[i] = std::min(p, q), to.hi[i] = std::max(p, q);
        to.dlo[i] = std::min(dp, dq), to.dhi[i] = std::max(dp, dq);
      }
    };
    switch (op.op) {
      case ExprOp::Add:
        if (a >= 0 && b >= 0) {
          const E x = lanes(a), y = lanes(b);
          for (std::size_t i = 0; i < n; ++i) {
            to.lo[i] = x.lo[i] + y.lo[i], to.hi[i] = x.hi[i] + y.hi[i];
            to.dlo[i] = x.dlo[i] + y.dlo[i], to.dhi[i] = x.dhi[i] + y.dhi[i];
          }
        } else {
          const E x = lanes(a >= 0 ? a : b);
          const Interval& k = constants_[std::size_t(~(a >= 0 ? b : a))].box.v;
          for (std::size_t i = 0; i < n; ++i) {
            to.lo[i] = x.lo[i] + k.lo, to.hi[i] = x.hi[i] + k.hi;
            to.dlo[i] = x.dlo[i], to.dhi[i] = x.dhi[i];
          }
        }
        done = true;
        break;
      case ExprOp::Sub:
        if (a >= 0 && b >= 0) {
          const E x = lanes(a), y = lanes(b);
          for (std::size_t i = 0; i < n; ++i) {
            to.lo[i] = x.lo[i] - y.hi[i], to.hi[i] = x.hi[i] - y.lo[i];
            to.dlo[i] = x.dlo[i] - y.dhi[i], to.dhi[i] = x.dhi[i] - y.dlo[i];
          }
          done = true;
        } else if (a >= 0) {
          const E x = lanes(a);
          const Interval& k = constants_[std::size_t(~b)].box.v;
          for (std::size_t i = 0; i < n; ++i) {
            to.lo[i] = x.lo[i] - k.hi, to.hi[i] = x.hi[i] - k.lo;
            to.dlo[i] = x.dlo[i], to.dhi[i] = x.dhi[i];
          }
          done = true;
        }
        break;
      case ExprOp::Mul:
        if ((a < 0 || b < 0)) {
          const Interval& k = constants_[std::size_t(~(a < 0 ? a : b))].box.v;
          if (const E x = lanes(a < 0 ? b : a); k.is_point()) {
            scale(x, [k = k.lo](double v) { return v * k; });
          } else {
            for (std::size_t i = 0; i < n; ++i)
              corners(x.lo[i], x.hi[i], k.lo, k.hi, to.lo[i], to.hi[i]), corners(x.dlo[i], x.dhi[i], k.lo, k.hi, to.dlo[i], to.dhi[i]);
          }
          done = true;
        } else {
          const E x = lanes(a), y = lanes(b);
          for (std::size_t i = 0; i < n; ++i) {
            double al, ah, bl, bh, lo, hi;
            corners(x.lo[i], x.hi[i], y.lo[i], y.hi[i], lo, hi);
            corners(y.lo[i], y.hi[i], x.dlo[i], x.dhi[i], al, ah);
            corners(x.lo[i], x.hi[i], y.dlo[i], y.dhi[i], bl, bh);
            to.lo[i] = lo, to.hi[i] = hi, to.dlo[i] = al + bl, to.dhi[i] = ah + bh;
          }
          done = true;
        }
        break;
      case ExprOp::Div:
        if (a >= 0 && b < 0) {
          if (const Interval& k = constants_[std::size_t(~b)].box.v; k.is_point() && k.lo != 0) {
            scale(lanes(a), [k = k.lo](double v) { return v / k; });
            done = true;
          }
        }
        break;
      case ExprOp::Neg:
        if (const E x = lanes(a); true) {
          for (std::size_t i = 0; i < n; ++i) {
            const double lo = -x.hi[i], hi = -x.lo[i], dlo = -x.dhi[i], dhi = -x.dlo[i];
            to.lo[i] = lo, to.hi[i] = hi, to.dlo[i] = dlo, to.dhi[i] = dhi;
          }
        }
        done = true;
        break;
      case ExprOp::Sin:
      case ExprOp::Cos: sine_lanes(op.op == ExprOp::Sin, lanes(a), to, n, other_, kLanes); done = true; break;
      default: break;
    }
  }
  if (done && bounded(to)) {
    std::fill_n(to.mark, n, std::uint8_t(0));
    other_made_ = true;
    return;
  }
  other_made_ = false;
  for (std::size_t i = 0; i < n; ++i) enclose_one(op, i);
}

void LineProgram::enclose(std::span<const double> lo, std::span<const double> hi, IntervalDual* out) {
  using E = EnclosureLanes;
  const std::size_t all = lo.size();
  for (std::size_t from = 0; from < all; from += kLanes) {
    const std::size_t n = std::min(kLanes, all - from);
    const E t = lanes(0);
    std::copy_n(lo.data() + from, n, t.lo);
    std::copy_n(hi.data() + from, n, t.hi);
    std::fill_n(t.dlo, n, 1.0);
    std::fill_n(t.dhi, n, 1.0);
    std::fill_n(t.mark, n, std::uint8_t(0));
    for (const Op& op : ops_) enclose_op(op, n);
    for (std::size_t k = 0; k < outputs_.size(); ++k) {
      IntervalDual* to = out + k * all + from;
      const Ref r = outputs_[k];
      if (r < 0) {
        std::fill_n(to, n, constants_[std::size_t(~r)].box);
        continue;
      }
      const E x = lanes(r);
      for (std::size_t i = 0; i < n; ++i)
        to[i] = {{x.lo[i], x.hi[i], (x.mark[i] & E::kValueJump) != 0, (x.mark[i] & E::kValueNan) != 0},
                 {x.dlo[i], x.dhi[i], (x.mark[i] & E::kSlopeJump) != 0, (x.mark[i] & E::kSlopeNan) != 0}};
    }
  }
}

std::vector<double> LineProgram::knots_between(double lo, double hi) const {
  std::vector<double> out;
  if (std::none_of(ops_.begin(), ops_.end(), [](const Op& op) { return op.op == ExprOp::Sampled || op.op == ExprOp::Field; })) return out;
  struct Affine {  // a + b t, where it is one
    double a = 0, b = 0;
    bool is = false;
  };
  std::vector<Affine> values(registers_);
  values[0] = {0, 1, true};
  for (const Op& op : ops_) {
    const auto of = [&](int k) {
      if (op.in[k] >= 0) return values[std::size_t(op.in[k])];
      const Constant& c = constants_[std::size_t(~op.in[k])];
      return Affine{c.value, 0, !around_ || c.box.v.is_point()};
    };
    Affine r, x = of(0), y = op.count > 1 ? of(1) : Affine{};
    const bool both = x.is && y.is;
    switch (op.op) {
      case ExprOp::Neg: r = {-x.a, -x.b, x.is}; break;
      case ExprOp::Add: r = {x.a + y.a, x.b + y.b, both}; break;
      case ExprOp::Sub: r = {x.a - y.a, x.b - y.b, both}; break;
      case ExprOp::Mul:
        if (y.b != 0) std::swap(x, y);
        r = {x.a * y.a, x.b * y.a, both && y.b == 0};
        break;
      case ExprOp::Div: r = {x.a / y.a, x.b / y.a, both && y.b == 0 && y.a != 0}; break;
      case ExprOp::Sampled: {
        const SampledTable& table = *op.context.table;
        const double last = double(table.count()) - 1, step = (table.domain_max - table.domain_min) / last;
        if (!x.is || x.b == 0 || !(last >= 1)) break;
        const double from = (x.a + x.b * lo - table.domain_min) / step, to = (x.a + x.b * hi - table.domain_min) / step;
        const double first = std::max(0.0, std::ceil(std::min(from, to))), end = std::min(last, std::floor(std::max(from, to)));
        if (!(end - first < kMostKnots)) break;
        for (double k = first; k <= end; ++k)
          if (const double t = (table.domain_min + k * step - x.a) / x.b; lo < t && t < hi) out.push_back(t);
        break;
      }
      case ExprOp::Field: {  // where the line crosses from one cell to the next; what a flow has moved is not among them
        const FieldReading& field = *op.context.field;
        for (std::uint32_t a = 0; a < field.field->axes(); ++a) {
          const GridField::Axis& axis = field.field->axis(a);
          const Affine p = of(int(a));
          if (!p.is || p.b == 0) continue;
          const double from = (p.a + p.b * lo - axis.first) / axis.step, to = (p.a + p.b * hi - axis.first) / axis.step;
          const bool pad = axis.past == schema::Spread::Pad, whole = field.field->kind(field.column) == schema::ColumnKind::Whole;
          const double half = whole ? 0.5 : 0;
          double first = std::ceil(std::min(from, to) - half), end = std::floor(std::max(from, to) - half);
          if (pad) first = std::max(first, 0.0), end = std::min(end, double(axis.count) - 1);
          if (!(end - first < kMostKnots)) continue;
          for (double k = first; k <= end; ++k)
            if (const double t = (axis.first + (k + half) * axis.step - p.a) / p.b; lo < t && t < hi) out.push_back(t);
        }
        break;
      }
      default: break;
    }
    values[std::size_t(op.out)] = r;
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}  // namespace palladion::eval
