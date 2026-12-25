#include "palladion/eval/misses.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <unordered_map>

#include "misses_lanes.h"

namespace palladion::eval {
using namespace misses;
using U = std::uint32_t;

namespace {

double top(const Interval& a) { return std::max(std::fabs(a.lo), std::fabs(a.hi)); }
double near(const Interval& a) { return a.lo <= 0 && a.hi >= 0 ? 0 : std::min(std::fabs(a.lo), std::fabs(a.hi)); }
/// Of each operand, how much of its D and E counts, and the two bounds of what the function's own bend adds (misses_lanes.h).
struct Rule {
  Interval range;
  double s[3] = {0, 0, 0}, l[3] = {INFINITY, INFINITY, INFINITY};
  double aa = 0, bb = 0, ab = 0;
};
/// Nothing is known but the range: a jump, or a function without bounds there.
Rule whole(const Interval& range) { return {range, {INFINITY, INFINITY, INFINITY}, {INFINITY, INFINITY, INFINITY}, INFINITY, INFINITY, INFINITY}; }

/// A function of one operand, whose slope's size is at most `slope` and whose bend's at most `bend`.
Rule curved(const Interval& range, double slope, double bend) { return {range, {slope}, {INFINITY}, bend}; }

/// The slopes of a one-operand row over a range.
Interval slopes(const OpRow& row, const Interval& x, const Interval& range, const OpContext& ctx) {
  const IntervalDual d{x, Interval::point(1)};
  return row.interval_derivative(&d, range, ctx);
}

Rule power(const Interval& a, const Interval& b, const Interval& range) {
  const auto of = [&](double minus) {
    const Interval x[2] = {a, Interval{b.lo - minus, b.hi - minus}};
    const Interval r = op_row(ExprOp::Pow).interval(x, {});
    return r.empty() || r.may_be_nan ? INFINITY : top(r);
  };
  if (range.empty() || !std::isfinite(top(range))) return whole(range);
  if (b.is_point()) {
    const double n = b.lo;
    if (n == 0) return {range};
    if (n == 1) return curved(range, 1, 0);
    return curved(range, std::fabs(n) * of(1), std::fabs(n * (n - 1)) * (n == 2 ? 1 : of(2)));
  }
  if (!(a.lo > 0)) return whole(range);
  const double t = top(b), r = top(range), l = std::max(std::fabs(std::log(a.lo)), std::fabs(std::log(a.hi)));
  Rule o{range, {t * of(1), r * l}};
  o.aa = t * (t + 1) * of(2), o.bb = r * l * l, o.ab = 2 * of(1) * (1 + t * l);
  return o;
}

Rule rule_of(ExprOp op, const Interval* x, const OpContext& ctx) {
  const OpRow& row = op_row(op);
  Interval range = row.interval(x, ctx);
  if (range.is_point() && !range.may_be_nan) return {range};
  const double t = top(x[0]), n = near(x[0]);
  switch (op) {
    case ExprOp::Div: {
      const double m = near(x[1]);
      if (!(m > 0)) return whole(range);
      Rule r{range, {1 / m, t / (m * m)}};
      r.bb = 2 * t / (m * m * m), r.ab = 2 / (m * m);
      return r;
    }
    case ExprOp::Pow: return power(x[0], x[1], range);
    case ExprOp::Tan: {
      const double r = top(range);
      return range.may_jump || !std::isfinite(r) ? whole(range) : curved(range, 1 + r * r, 2 * r * (1 + r * r));
    }
    case ExprOp::Asin: case ExprOp::Acos: {
      const double k = t < 1 ? 1 / std::sqrt((1 - t) * (1 + t)) : INFINITY;
      return curved(range, k, t < 1 ? t * k * k * k : INFINITY);
    }
    case ExprOp::Atan: return curved(range, 1 / (1 + n * n), std::min(.65, 2 * t / ((1 + n * n) * (1 + n * n))));
    case ExprOp::Atan2: {
      const double r = std::hypot(n, near(x[1]));
      if (range.may_jump || !(r > 0)) return whole(range);
      Rule o{range, {1 / r, 1 / r}};
      o.aa = o.bb = 1 / (r * r);  // the angle bends by no more in any direction
      return o;
    }
    case ExprOp::Sinh: return curved(range, std::cosh(t), std::sinh(t));
    case ExprOp::Cosh: return curved(range, std::sinh(t), std::cosh(t));
    case ExprOp::Tanh: {
      const double flat = std::tanh(n), k = (1 - flat) * (1 + flat);
      return curved(range, k, std::min(.7699, 2 * k * std::tanh(t)));
    }
    case ExprOp::Exp: return curved(range, range.hi, range.hi);
    case ExprOp::Log: return x[0].lo > 0 ? curved(range, 1 / x[0].lo, 1 / (x[0].lo * x[0].lo)) : whole(range);
    case ExprOp::Sqrt: {
      const double a = std::max(x[0].lo, 0.), k = .5 / std::sqrt(a);
      return curved(range, k, .5 * k / a);
    }
    case ExprOp::Abs: case ExprOp::Sampled: {  // corners, and nothing between them
      const Interval d = slopes(row, x[0], range, ctx);
      if (d.empty() || d.may_be_nan) return whole(range);
      return {range, {top(d)}, {.25 * (d.hi - d.lo)}, INFINITY};
    }
    case ExprOp::Mod: {
      if (range.may_jump || range.empty() || !(near(x[1]) > 0)) return whole(range);
      return {range, {1, t / near(x[1]) + 1}};  // the same multiple is taken away all over it
    }
    case ExprOp::Select: {
      const bool yes = x[0].lo == 1, no = x[0].hi == 0;
      if (!yes && !no) return whole(range);
      Rule r{range, {0, yes ? 1. : 0., yes ? 0. : 1.}, {0, 0, 0}};
      return r;
    }
    default: return whole(range);  // floor, ceil and decisions that the range leaves open
  }
}
/// sin(x) / x.
Rule sinc(const Interval& x) {
  const double m = near(x), i = 1 / m;
  Interval r = Interval::of(-.21723362821123, 1);
  if (m > 0) {
    const Interval over = [&] {
      const Interval s = op_row(ExprOp::Sin).interval(&x, {}), q[2] = {s, x};
      return op_row(ExprOp::Div).interval(q, {});
    }();
    r.lo = std::max(r.lo, over.lo), r.hi = std::min(r.hi, over.hi);
  }
  return curved(r, std::min(.43619, i + i * i), std::min(1 / 3., i + 2 * i * i + 2 * i * i * i));
}

struct Name {
  enum class Is : std::uint8_t { None, Constant, Line, Row } is = Is::None;
  U at = 0;
};

}  // namespace

struct Misses::Steps {
  // What is the same everywhere, in order: leaves of the instant, and operations on what came before.
  struct Number {
    ExprOp op;
    OpContext context;
    U count = 0, in[kMostOperands] = {};
  };
  // What is linear in u and v: out of lines and constants before it.
  struct Line {
    enum class Of : std::uint8_t { U, V, Plus, Minus, PlusC, MinusC, CMinus, TimesC, OverC } of;
    U a = 0, b = 0;
  };
  struct Step {
    enum class Do : std::uint8_t { Line, Add, Sub, Shift, Scale, Over, More, Mul, Square, Wave, WaveOf, Length, Min, Max, Sinc, Rule } what;
    bool minus = false;  // Shift and More: takes it away
    ExprOp op = ExprOp::Const;
    OpContext context{};
    U out = 0, count = 0;
    Name in[kMostOperands];
    double turned = 0;
    std::vector<U> squares{};  // Length: constants that are squared under the root, or stand there
  };
  std::vector<double> given;    // the constants that every instant has, and room for the rest
  std::vector<Number> numbers;  // the constant of numbers[i] is given.size() - numbers.size() + i, in Instant
  std::vector<Line> lines;
  std::vector<Step> steps;
  std::vector<Name> outputs;
  U rows = 0;
  std::size_t fixed() const { return given.size(); }
};

/// A formula as it is read: every node of the chain, loops written out, before it is known what each is.
struct MissNodes {
  struct Node {
    ExprOp op = ExprOp::Const;
    OpContext context{};
    U count = 0, in[kMostOperands] = {};
    bool varies = false, linear = false;
    U param = 0;
  };
  std::vector<Node> nodes;
  std::vector<U> outputs;
  bool too_long = false;
};

/// Reads Programs into it.
class MissReader {
 public:
  explicit MissReader(MissNodes& to) : to_(to) {}
  bool read(const Program& p) {
    p_ = &p;
    main_.assign(p.nodes_.size(), kNone);
    results_.assign(p.loops_, {});
    Frame f{&main_, 0, nullptr};
    for (const U i : p.top_)
      if (!node(i, f)) return false;
    std::vector<U> out;
    for (const U o : p.outputs_) out.push_back(main_[o]);
    to_.outputs = std::move(out);
    return true;
  }

 private:
  struct Frame {
    std::vector<U>* slots;
    double k;
    const U* states;
  };
  U& slot(U i, const Frame& f) { return p_->nodes_[i].free ? (*f.slots)[i] : main_[i]; }
  bool put(MissNodes::Node n, U& at) {
    if (to_.nodes.size() >= Misses::kMostSteps) return !(to_.too_long = true);
    bool all_linear = true;
    for (U k = 0; k < n.count; ++k) {
      const MissNodes::Node& x = to_.nodes[n.in[k]];
      n.varies |= x.varies;
      all_linear &= !x.varies || x.linear;
    }
    const auto fixed = [&](U k) { return !to_.nodes[n.in[k]].varies; };
    if (n.varies && n.count)
      n.linear = all_linear && (n.op == ExprOp::Add || n.op == ExprOp::Sub || n.op == ExprOp::Neg || (n.op == ExprOp::Mul && (fixed(0) || fixed(1))) ||
                                (n.op == ExprOp::Div && fixed(1)));
    at = U(to_.nodes.size());
    to_.nodes.push_back(n);
    return true;
  }
  bool loop(U i, const Frame& f) {
    const Program::Node& n = p_->nodes_[i];
    std::vector<U> states(n.states), next(n.states);
    for (U j = 0; j < n.states; ++j) states[j] = slot(p_->operands_[n.first + j], f);
    std::vector<U> inner(p_->nodes_.size(), kNone);
    for (U k = 0; k < n.index; ++k) {
      const Frame g{&inner, double(k), states.data()};
      for (const U b : p_->bodies_[n.body])
        if (!node(b, g)) return false;
      for (U j = 0; j < n.states; ++j) next[j] = slot(p_->operands_[n.first + n.states + j], g);
      std::swap(states, next);
    }
    results_[n.body] = std::move(states);
    return true;
  }
  bool node(U i, const Frame& f) {
    const Program::Node& n = p_->nodes_[i];
    MissNodes::Node o{n.op, n.context()};
    switch (n.op) {
      case ExprOp::Loop: return loop(i, f);
      case ExprOp::LoopResult: slot(i, f) = results_[p_->nodes_[p_->operands_[n.first]].body][n.index]; return true;
      case ExprOp::LoopState: slot(i, f) = f.states[n.index]; return true;
      case ExprOp::LoopIndex: o.op = ExprOp::Const, o.context.constant = f.k; break;
      case ExprOp::Param:
        if (!to_.outputs.empty() || chained_) {  // of a map: what the one before it gives
          if (n.index >= before_.size()) return false;
          slot(i, f) = before_[n.index];
          return true;
        }
        o.varies = o.linear = true, o.param = n.index;
        break;
      default: break;
    }
    for (U k = 0; k < n.count; ++k) o.in[o.count++] = slot(p_->operands_[n.first + k], f);
    return put(o, slot(i, f));
  }

 public:
  void next() { before_ = to_.outputs, to_.outputs.clear(), chained_ = true; }

 private:
  MissNodes& to_;
  const Program* p_ = nullptr;
  std::vector<U> main_, before_;
  std::vector<std::vector<U>> results_;
  bool chained_ = false;
};

Misses::Misses(std::unique_ptr<const Steps> s) : steps_(std::move(s)) {}
Misses::Misses(Misses&&) noexcept = default;
Misses& Misses::operator=(Misses&&) noexcept = default;
Misses::~Misses() = default;
std::size_t Misses::outputs() const { return steps_->outputs.size(); }
std::size_t Misses::steps() const { return steps_->steps.size(); }

std::optional<Misses> Misses::compile(std::span<const Program* const> chain, std::string& error) {
  MissNodes flat;
  MissReader reader(flat);
  for (std::size_t k = 0; k < chain.size(); ++k) {
    if (k) reader.next();
    if (k ? chain[k]->param_count() > chain[k - 1]->output_count() : chain[k]->param_count() > 2) {
      error = "a formula of " + std::to_string(chain[k]->param_count()) + " parameters, of which " + (k ? "the map before it gives fewer" : "a surface has two");
      return std::nullopt;
    }
    if (!reader.read(*chain[k])) {
      error = "its formula is longer than " + std::to_string(kMostSteps) + " operations, its loops written out";
      return std::nullopt;
    }
  }
  const std::vector<MissNodes::Node>& all = flat.nodes;
  auto s = std::make_unique<Steps>();
  // What the outputs reach, with what a length and a sin(x) / x need in place of their parts.
  struct Whole {
    std::vector<U> of, squared, plain;  // Length: its parts; constants under the root, squared or as they are
    U factor = kNone;                   // Sinc's
    U arg = kNone;
    bool length = false, sinc = false;
  };
  std::unordered_map<U, Whole> wholes;
  const auto is_square = [&](U i) -> U {
    const MissNodes::Node& n = all[i];
    if (n.op == ExprOp::Mul && n.in[0] == n.in[1]) return n.in[0];
    if (n.op == ExprOp::Pow && all[n.in[1]].op == ExprOp::Const && all[n.in[1]].context.constant == 2) return n.in[0];
    return kNone;
  };
  const auto length_of = [&](U under) {
    Whole w;
    std::vector<U> open{under};
    while (!open.empty()) {
      const U i = open.back();
      open.pop_back();
      const MissNodes::Node& n = all[i];
      if (const U x = is_square(i); x != kNone) (all[x].varies ? w.of : w.squared).push_back(x);
      else if (n.op == ExprOp::Add) open.push_back(n.in[0]), open.push_back(n.in[1]);
      else if (n.op == ExprOp::Const && n.context.constant >= 0) w.plain.push_back(i);
      else return Whole{};
    }
    w.length = !w.of.empty() && w.of.size() <= kMostOperands;
    return w;
  };
  std::vector<char> live(all.size(), 0);
  for (const U o : flat.outputs) live[o] = 1;
  for (U i = U(all.size()); i-- > 0;) {
    if (!live[i]) continue;
    const MissNodes::Node& n = all[i];
    Whole w;
    if (n.varies && (n.op == ExprOp::Sqrt || (n.op == ExprOp::Pow && all[n.in[1]].op == ExprOp::Const && all[n.in[1]].context.constant == .5))) w = length_of(n.in[0]);
    if (n.varies && n.op == ExprOp::Div) {
      U over = n.in[0], factor = kNone;
      if (all[over].op == ExprOp::Mul)
        for (int k = 0; k < 2; ++k)
          if (!all[all[n.in[0]].in[k]].varies) factor = all[n.in[0]].in[k], over = all[n.in[0]].in[1 - k];
      if (all[over].op == ExprOp::Sin && all[over].in[0] == n.in[1]) w.sinc = true, w.factor = factor, w.arg = n.in[1];
    }
    if (w.length || w.sinc) {
      for (const auto* list : {&w.of, &w.squared, &w.plain})
        for (const U x : *list) live[x] = 1;
      if (w.sinc) live[w.arg] = 1;
      if (w.factor != kNone) live[w.factor] = 1;
      wholes.emplace(i, std::move(w));
      continue;
    }
    for (U k = 0; k < n.count; ++k) live[n.in[k]] = 1;
  }

  // A product with a constant that only a sum reads is part of the sum.
  std::vector<U> readers(all.size(), 0);
  std::vector<char> summed(all.size(), 0);
  for (U i = 0; i < all.size(); ++i)
    if (live[i] && !wholes.contains(i))
      for (U k = 0; k < all[i].count; ++k) ++readers[all[i].in[k]];
  for (const auto& [i, w] : wholes)
    for (const auto* list : {&w.of, &w.squared, &w.plain})
      for (const U x : *list) readers[x] += 2;
  for (const auto& [i, w] : wholes)
    if (w.sinc) readers[w.arg] += 2;
  for (const U o : flat.outputs) readers[o] += 2;
  const auto scaled = [&](U i) {  // which operand is the constant, or -1
    const MissNodes::Node& n = all[i];
    if (n.op != ExprOp::Mul || !n.varies || n.linear || wholes.contains(i) || readers[i] != 1) return -1;
    return !all[n.in[0]].varies ? 0 : !all[n.in[1]].varies ? 1 : -1;
  };

  std::vector<Name> names(all.size());
  using Is = Name::Is;
  // Literal constants first, then those of the instant in order.
  for (U i = 0; i < all.size(); ++i)
    if (live[i] && all[i].op == ExprOp::Const) names[i] = {Is::Constant, U(s->given.size())}, s->given.push_back(all[i].context.constant);
  for (U i = 0; i < all.size(); ++i) {
    const MissNodes::Node& n = all[i];
    if (!live[i] || n.varies || n.op == ExprOp::Const) continue;
    Steps::Number x{n.op, n.context, n.count, {}};
    for (U k = 0; k < n.count; ++k) x.in[k] = names[n.in[k]].at;
    names[i] = {Is::Constant, U(s->given.size() + s->numbers.size())};
    s->numbers.push_back(x);
  }
  for (U i = 0; i < all.size(); ++i) {
    const MissNodes::Node& n = all[i];
    if (!live[i] || !n.varies || n.linear || wholes.contains(i) || (n.op != ExprOp::Add && n.op != ExprOp::Sub) || !all[n.in[0]].varies || !all[n.in[1]].varies) continue;
    if (scaled(n.in[1]) >= 0) summed[n.in[1]] = 1;
    else if (n.op == ExprOp::Add && scaled(n.in[0]) >= 0) summed[n.in[0]] = 1;
  }
  std::map<U, U> as_row;  // a line that a step reads as a row
  std::vector<U> last;    // of each row, the last step that reads it
  using Do = Steps::Step::Do;
  const auto row_of = [&](U i) {
    Name& n = names[i];
    if (n.is != Is::Line) return n;
    const auto [it, fresh] = as_row.try_emplace(n.at, U(last.size()));
    if (fresh) {
      Steps::Step x{Do::Line};
      x.in[0] = n, x.out = it->second;
      last.push_back(U(s->steps.size()));
      s->steps.push_back(std::move(x));
    }
    return Name{Is::Row, it->second};
  };
  for (U i = 0; i < all.size(); ++i) {
    const MissNodes::Node& n = all[i];
    if (!live[i] || !n.varies || summed[i]) continue;
    const auto a = [&](U k) { return names[n.in[k]]; };
    if (n.linear) {
      Steps::Line l{};
      using Of = Steps::Line::Of;
      if (n.op == ExprOp::Param) l.of = n.param ? Of::V : Of::U;
      else {
        const Name x = a(0), y = n.count > 1 ? a(1) : Name{};
        const bool cx = x.is == Is::Constant, cy = y.is == Is::Constant;
        l.a = cx ? y.at : x.at, l.b = cx ? x.at : y.at;
        switch (n.op) {
          case ExprOp::Add: l.of = cx || cy ? Of::PlusC : Of::Plus; break;
          case ExprOp::Sub: l.of = cx ? Of::CMinus : cy ? Of::MinusC : Of::Minus; break;
          case ExprOp::Mul: l.of = Of::TimesC; break;
          case ExprOp::Div: l.of = Of::OverC; break;
          default: l.of = Of::TimesC, l.b = kNone; break;  // Neg: by -1
        }
      }
      names[i] = {Is::Line, U(s->lines.size())};
      s->lines.push_back(l);
      continue;
    }
    Steps::Step x{Do::Rule};
    x.op = n.op, x.context = n.context;
    const auto takes = [&](U of) { x.in[x.count++] = row_of(of); };
    if (const auto w = wholes.find(i); w != wholes.end()) {
      if (w->second.length) {
        x.what = Do::Length;
        for (const U p : w->second.of) takes(p);
        for (const U p : w->second.squared) x.squares.push_back(names[p].at << 1 | 1);
        for (const U p : w->second.plain) x.squares.push_back(names[p].at << 1);
      } else {
        x.what = Do::Sinc;
        takes(w->second.arg);
        if (w->second.factor != kNone) x.in[1] = names[w->second.factor];
      }
    } else {
      const bool two = n.count == 2, c0 = a(0).is == Is::Constant, c1 = two && a(1).is == Is::Constant;
      const auto more = [&](U to, U product) {
        const int k = all[all[product].in[0]].varies ? 1 : 0;
        x.what = Do::More, x.minus = n.op == ExprOp::Sub, takes(to), takes(all[product].in[1 - k]), x.in[2] = names[all[product].in[k]];
      };
      const auto wave = [&](double turned) {
        x.turned = turned, x.what = Do::Wave;
        if (a(0).is == Is::Line) x.what = Do::WaveOf, x.in[0] = a(0);
        else takes(n.in[0]);
      };
      const auto with = [&](Do what, U row, U constant) { x.what = what, takes(row), x.in[1] = names[constant]; };
      switch (n.op) {
        case ExprOp::Add: c0 ? with(Do::Shift, n.in[1], n.in[0]) : c1 ? with(Do::Shift, n.in[0], n.in[1]) : summed[n.in[1]] ? more(n.in[0], n.in[1]) : summed[n.in[0]] ? more(n.in[1], n.in[0]) : (x.what = Do::Add, takes(n.in[0]), takes(n.in[1])); break;
        case ExprOp::Sub:
          if (c1) with(Do::Shift, n.in[0], n.in[1]), x.minus = true;
          else if (summed[n.in[1]]) more(n.in[0], n.in[1]);
          else x.what = Do::Sub, takes(n.in[0]), takes(n.in[1]);
          break;
        case ExprOp::Neg: x.what = Do::Scale, takes(n.in[0]); break;
        case ExprOp::Mul:
          if (c0) with(Do::Scale, n.in[1], n.in[0]);
          else if (c1) with(Do::Scale, n.in[0], n.in[1]);
          else if (n.in[0] == n.in[1]) x.what = Do::Square, takes(n.in[0]);
          else x.what = Do::Mul, takes(n.in[0]), takes(n.in[1]);
          break;
        case ExprOp::Div:
          if (c1) with(Do::Over, n.in[0], n.in[1]);
          else takes(n.in[0]), takes(n.in[1]);
          break;
        case ExprOp::Sin: wave(0); break;
        case ExprOp::Cos: wave(1.5707963267948966); break;
        case ExprOp::Min: case ExprOp::Max: x.what = n.op == ExprOp::Min ? Do::Min : Do::Max, takes(n.in[0]), takes(n.in[1]); break;
        default:
          for (U k = 0; k < n.count; ++k) takes(n.in[k]);
      }
    }
    x.out = U(last.size());
    for (U k = 0; k < x.count; ++k)
      if (x.in[k].is == Is::Row) last[x.in[k].at] = U(s->steps.size());
    last.push_back(U(s->steps.size()));
    names[i] = {Is::Row, x.out};
    s->steps.push_back(std::move(x));
  }
  for (const U o : flat.outputs) {
    s->outputs.push_back(names[o]);
    if (names[o].is == Is::Row) last[names[o].at] = kNone;
  }
  // Rows are taken again once nobody reads them, so that few are in use at a time and stay near the processor. A
  // constant that an operation has beside a row lies in a row of its own, written where it is read.
  std::vector<U> place(last.size(), kNone), open;
  const auto fresh = [&] {
    if (open.empty()) return s->rows++;
    const U r = open.back();
    open.pop_back();
    return r;
  };
  for (U i = 0; i < s->steps.size(); ++i) {
    Steps::Step& x = s->steps[i];
    U ended[kMostOperands], ends = 0;
    for (U k = 0; k < x.count; ++k) {
      if (x.what == Do::Line || x.in[k].is != Is::Row) continue;
      const U own = x.in[k].at;
      x.in[k].at = place[own];
      if (last[own] == i && std::find(ended, ended + ends, place[own]) == ended + ends) ended[ends++] = place[own];
    }
    const U own = x.out;
    x.out = place[own] = fresh();  // never one that the step reads
    for (U k = 0; k < ends; ++k) open.push_back(ended[k]);
    if (last[own] == i) open.push_back(x.out);
  }
  for (Name& o : s->outputs)
    if (o.is == Is::Row) o.at = place[o.at];
  return Misses(std::move(s));
}

void Misses::at(double time, std::span<const double> reads, Instant& out) const {
  const Steps& s = *steps_;
  std::vector<double>& c = out.constants;
  c.assign(s.given.begin(), s.given.end());
  c.reserve(s.given.size() + s.numbers.size());
  for (const Steps::Number& n : s.numbers) {
    double x[kMostOperands] = {};
    for (U k = 0; k < n.count; ++k) x[k] = c[n.in[k]];
    double v = NAN;
    if (n.op == ExprOp::Time) v = time;
    else if (n.op == ExprOp::Read) v = n.context.index < reads.size() ? reads[n.context.index] : NAN;
    else if (n.op != ExprOp::Column) v = op_row(n.op).value(x, n.context);
    c.push_back(v);
  }
  out.lines.resize(3 * s.lines.size());
  double* const l = out.lines.data();
  for (std::size_t i = 0; i < s.lines.size(); ++i) {
    const Steps::Line& x = s.lines[i];
    using Of = Steps::Line::Of;
    const double *a = l + 3 * x.a, *b = l + 3 * x.b;
    double* const o = l + 3 * i;
    const auto k = [&] { return x.b == kNone ? -1. : c[x.b]; };
    switch (x.of) {
      case Of::U: o[0] = 0, o[1] = 1, o[2] = 0; break;
      case Of::V: o[0] = 0, o[1] = 0, o[2] = 1; break;
      case Of::Plus: for (int j = 0; j < 3; ++j) o[j] = a[j] + b[j]; break;
      case Of::Minus: for (int j = 0; j < 3; ++j) o[j] = a[j] - b[j]; break;
      case Of::PlusC: o[0] = a[0] + k(), o[1] = a[1], o[2] = a[2]; break;
      case Of::MinusC: o[0] = a[0] - k(), o[1] = a[1], o[2] = a[2]; break;
      case Of::CMinus: o[0] = k() - a[0], o[1] = -a[1], o[2] = -a[2]; break;
      case Of::TimesC: for (int j = 0; j < 3; ++j) o[j] = a[j] * k(); break;
      case Of::OverC: for (int j = 0; j < 3; ++j) o[j] = a[j] / k(); break;
    }
  }
}

namespace {
float held(double x) { return std::isnan(x) ? INFINITY : float(x) * 1.0000002f; }
void constant(Row& o, double v) {
  std::fill(&o.lo[0][0], &o.lo[0][0] + kRanges * kTiles, v), std::fill(&o.hi[0][0], &o.hi[0][0] + kRanges * kTiles, v);
  std::fill(&o.w[0][0], &o.w[0][0] + kRanges * kTiles, 0.f);
  std::fill(&o.d[0][0][0], &o.d[0][0][0] + kWays * kWidths * kTiles, 0.f), std::fill(&o.e[0][0][0], &o.e[0][0][0] + kWays * kWidths * kTiles, 0.f);
}
}  // namespace

void Misses::bound(const Instant& at, std::span<const MissTile> tiles, std::span<float> out, std::span<Interval> ranges) const {
  const Steps& s = *steps_;
  if (out.size() < place(outputs(), tiles.size(), 0, 0, 0) || (!ranges.empty() && ranges.size() < tiles.size() * outputs())) throw std::invalid_argument("misses: no room for all of the tiles");
  const Kernels& k = kernels();
  struct Rows {
    Row* data = nullptr;
    std::size_t count = 0;
    ~Rows() { ::operator delete[](data, std::align_val_t{64}); }
    Row* take(std::size_t n) {
      if (n > count) {
        ::operator delete[](data, std::align_val_t{64});
        data = static_cast<Row*>(::operator new[](n * sizeof(Row), std::align_val_t{64})), count = n;
      }
      return data;
    }
  };
  thread_local Rows scratch;
  constexpr U kBeside = 3;  // rows for an operation's constants
  Row* const rows = scratch.take(s.rows + kBeside);
  const double *c = at.constants.data(), *lines = at.lines.data();
  thread_local Bend by;
  for (std::size_t first = 0; first < tiles.size(); first += kTiles) {
    const std::size_t count = std::min<std::size_t>(kTiles, tiles.size() - first);
    Block b;
    for (std::size_t i = 0; i < std::size_t(kTiles); ++i) {
      const MissTile& t = tiles[first + std::min(i, count - 1)];
      b.u[i] = .5 * (t.u0 + t.u1), b.v[i] = .5 * (t.v0 + t.v1), b.du[i] = float(t.du), b.dv[i] = float(t.dv);
      for (int r = 0; r < kRanges; ++r) b.hu[r][i] = .5 * std::fabs(t.u1 - t.u0) + widened(r) * std::fabs(t.du), b.hv[r][i] = .5 * std::fabs(t.v1 - t.v0) + widened(r) * std::fabs(t.dv);
    }
    for (const Steps::Step& x : s.steps) {
      using Do = Steps::Step::Do;
      Row& o = rows[x.out];
      const Row* in[kMostOperands] = {};
      U beside = 0;
      if (x.what != Do::Line)
        for (U j = 0; j < x.count; ++j) {
          if (x.in[j].is == Name::Is::Row) in[j] = rows + x.in[j].at;
          else constant(rows[s.rows + beside], c[x.in[j].at]), in[j] = rows + s.rows + beside++;
        }
      switch (x.what) {
        case Do::Line: k.line(o, lines + 3 * x.in[0].at, b); break;
        case Do::Add: k.add(o, *in[0], *in[1]); break;
        case Do::Sub: k.sub(o, *in[0], *in[1]); break;
        case Do::Shift: k.shift(o, *in[0], x.minus ? -c[x.in[1].at] : c[x.in[1].at]); break;
        case Do::Scale: k.scale(o, *in[0], x.in[1].is == Name::Is::Constant ? c[x.in[1].at] : -1.); break;
        case Do::More: k.more(o, *in[0], *in[1], x.minus ? -c[x.in[2].at] : c[x.in[2].at]); break;
        case Do::Over: k.scale(o, *in[0], 1 / c[x.in[1].at]); break;
        case Do::Mul: k.mul(o, *in[0], *in[1]); break;
        case Do::Square: k.square(o, *in[0]); break;
        case Do::Wave: k.wave(o, *in[0], x.turned); break;
        case Do::WaveOf: k.wave_of(o, lines + 3 * x.in[0].at, b, x.turned); break;
        case Do::Min: k.either(o, *in[0], *in[1], false); break;
        case Do::Max: k.either(o, *in[0], *in[1], true); break;
        case Do::Length: {
          double under = 0;
          for (const U q : x.squares) under += q & 1 ? c[q >> 1] * c[q >> 1] : c[q >> 1];
          k.length(o, in, int(x.count), under);
          break;
        }
        case Do::Sinc: case Do::Rule: {
          const double factor = x.what == Do::Sinc && x.in[1].is == Name::Is::Constant ? c[x.in[1].at] : 1;
          for (int r = 0; r < kRanges; ++r)
            for (int i = 0; i < kTiles; ++i) {
              Interval q[kMostOperands];
              for (U j = 0; j < x.count; ++j) q[j] = Interval::of(in[j]->lo[r][i], in[j]->hi[r][i]);
              Rule v = x.what == Do::Sinc ? sinc(q[0]) : rule_of(x.op, q, x.context);
              if (factor != 1) {
                const double lo = v.range.lo * factor, hi = v.range.hi * factor, f = std::fabs(factor);
                v.range.lo = std::min(lo, hi), v.range.hi = std::max(lo, hi), v.s[0] *= f, v.l[0] *= f, v.aa *= f;
              }
              const bool any = !v.range.empty();
              o.lo[r][i] = any ? v.range.lo : 0, o.hi[r][i] = any ? v.range.hi : 0;
              o.w[r][i] = held(o.hi[r][i] - o.lo[r][i]);
              for (int j = 0; j < 3; ++j) by.s[j][r][i] = held(v.s[j]), by.l[j][r][i] = held(v.l[j]);
              by.aa[r][i] = held(v.aa), by.bb[r][i] = held(v.bb), by.ab[r][i] = held(v.ab);
            }
          k.bend(o, in, int(std::min<U>(x.count, 3)), by);
        }
      }
    }
    for (std::size_t q = 0; q < s.outputs.size(); ++q) {
      const Name n = s.outputs[q];
      for (std::size_t i = 0; !ranges.empty() && i < count; ++i) {
        Interval& r = ranges[(first + i) * outputs() + q];
        if (n.is == Name::Is::Row) r = Interval::of(rows[n.at].lo[1][i], rows[n.at].hi[1][i]);
        else if (n.is == Name::Is::Constant) r = Interval::point(c[n.at]);
        else {
          const double* const l = lines + 3 * n.at;
          const double at_middle = l[0] + l[1] * b.u[i] + l[2] * b.v[i], by_ends = std::fabs(l[1]) * b.hu[1][i] + std::fabs(l[2]) * b.hv[1][i];
          r = Interval::of(at_middle - by_ends, at_middle + by_ends);
        }
      }
      for (std::size_t i = 0; i < count; ++i)
        for (int way = 0; way < kWays; ++way)
          for (int w = 0; w < kWidths; ++w) {
            out[place(outputs(), first + i, q, way, w)] = n.is == Name::Is::Row ? rows[n.at].e[way][w][i] : 0.f;
          }
    }
  }
}

}  // namespace palladion::eval
