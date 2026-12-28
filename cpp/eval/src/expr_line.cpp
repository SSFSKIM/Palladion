#include "expr_line.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "palladion/eval/fields.h"

namespace palladion::eval {

namespace {

bool clean(const Interval& a) { return !a.may_jump && !a.may_be_nan; }
bool finite(const Interval& a) { return std::isfinite(a.lo) && std::isfinite(a.hi); }
bool zero(const Interval& a) { return a.lo == 0 && a.hi == 0 && clean(a); }

/// The table's enclosure of an operation, as Program's evaluators take it.
IntervalDual enclosed(const OpRow& row, const IntervalDual* x, const OpContext& ctx) {
  Interval v[kMostOperands];
  for (int k = 0; k < kMostOperands; ++k) v[k] = x[k].v;
  Interval r = row.interval(v, ctx);
  if (r.is_point() && !r.may_be_nan) r.may_jump = false;  // constant over the box
  return {r, row.interval_derivative(x, r, ctx)};
}
IntervalDual enclosed(const LineTable& table, const IntervalDual& x) {
  Interval r = table.enclose(x.v);
  if (r.is_point() && !r.may_be_nan) r.may_jump = false;
  return {r, table.slopes(x)};
}

}  // namespace

/// Runs a Program once over names instead of numbers, writing down what depends on Param 0.
struct LineProgram::Writer {
  using Node = Program::Node;

  /// A value: a constant of the line (at < kParam: number kParam - 1 - at of `constants`), Param 0,
  /// or the result of a written operation (an index in `written`).
  struct Name {
    static constexpr std::int32_t kParam = -1;
    std::int32_t at = kParam - 1;
    bool zero = false;         // 0 (of either sign) at every parameter of the range, and unmarked
    bool never_minus = false;  // never the zero with a minus sign
    bool constant() const { return at < kParam; }
    bool written() const { return at >= 0; }
  };
  struct Written {
    ExprOp op;
    std::uint8_t count;
    OpContext context;
    Name in[kMostOperands];
    std::int32_t table = kNoTable;  // Sampled, of a sum of tables: in `tables`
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
  std::vector<Constant> constants;
  std::vector<Written> written;
  std::vector<LineTable> tables;  // of sums (fold)
  std::size_t spent = 0;  // nodes visited: what writing a loop out costs
  std::size_t tables_read = 0;
  bool too_long = false;
  // Written operations' enclosures over the whole range, worked out where one is asked for (box_of).
  std::vector<IntervalDual> boxes;
  std::vector<char> boxed;
  std::vector<std::int32_t> asked;

  Writer(const Program& program, double seconds, std::span<const double> reads, Interval range, std::span<const Interval> around)
      : p(program), seconds(seconds), reads(reads), range(range), around(around) {}

  Name& slot(std::uint32_t i, const Frame& f) { return p.nodes_[i].free ? (*f.slots)[i] : main[i]; }
  const Constant& constant(const Name& x) const { return constants[std::size_t(Name::kParam - 1 - x.at)]; }

  void run() {
    main.resize(p.nodes_.size());
    scratch.resize(p.loops_);
    results.resize(p.loops_);
    constants.reserve(p.nodes_.size() + 8);
    written.reserve(p.nodes_.size());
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

  Name constant_of(double v, const IntervalDual& box) {
    Name x;
    x.at = Name::kParam - 1 - std::int32_t(constants.size());
    x.zero = v == 0 && eval::zero(box.v) && eval::zero(box.d);
    x.never_minus = !(v == 0 && std::signbit(v));
    constants.push_back({v, box});
    return x;
  }

  /// The enclosure of `x` and of its derivative over the whole range.
  IntervalDual box_of(const Name& x) {
    if (x.constant()) return constant(x).box;
    if (!x.written()) return {range, Interval::point(1.0)};
    if (boxed.size() < written.size()) boxed.resize(written.size(), 0), boxes.resize(written.size());
    asked.assign(1, x.at);
    while (!asked.empty()) {
      const std::size_t i = std::size_t(asked.back());
      const Written& w = written[i];
      if (!boxed[i]) {
        bool ready = true;
        for (int k = 0; k < w.count; ++k)
          if (w.in[k].written() && !boxed[std::size_t(w.in[k].at)]) asked.push_back(w.in[k].at), ready = false;
        if (!ready) continue;
        IntervalDual in[kMostOperands];
        for (int k = 0; k < w.count; ++k) {
          const Name& a = w.in[k];
          in[k] = a.written() ? boxes[std::size_t(a.at)] : a.constant() ? constant(a).box : IntervalDual{range, Interval::point(1.0)};
        }
        boxes[i] = w.table == kNoTable ? enclosed(op_row(w.op), in, w.context) : enclosed(tables[std::size_t(w.table)], in[0]);
        boxed[i] = 1;
      }
      asked.pop_back();
    }
    return boxes[std::size_t(x.at)];
  }

  void node(std::uint32_t i, const Frame& f) {
    if (++spent > kMostOps) {
      too_long = true;
      return;
    }
    const Node& n = p.nodes_[i];
    Name& out = slot(i, f);
    auto leaf = [this](double v) { return constant_of(v, {Interval::point(v), Interval::point(0.0)}); };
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
    if (constant) {
      double v[kMostOperands] = {};
      for (std::uint32_t k = 0; k < n.count; ++k) v[k] = this->constant(x[k]).value;
      const double r = row.value(v, ctx);
      if (around.empty() && std::isfinite(r) && line::short_cuts()) {
        out = leaf(r);
        return;
      }
      IntervalDual in[kMostOperands];
      for (std::uint32_t k = 0; k < n.count; ++k) in[k] = this->constant(x[k]).box;
      out = constant_of(r, enclosed(row, in, ctx));
      return;
    }
    // What the rules pass on unchanged is not written: a branch whose condition is decided, and
    // the other operand of an addition of 0 (whose sum of two zeros is the first's, or +0).
    if (n.op == ExprOp::Select && x[0].constant())
      if (const Constant& c = this->constant(x[0]); c.box.v.is_point() && clean(c.box.v)) {
        out = x[c.value != 0 ? 1 : 2];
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
    r.never_minus = n.op == ExprOp::Add && (x[0].never_minus || x[1].never_minus);
    auto tame = [this](const Name& a) {
      const IntervalDual b = box_of(a);
      return clean(b.v) && finite(b.v) && clean(b.d) && finite(b.d);
    };
    switch (n.op) {
      case ExprOp::Mul: r.zero = (x[0].zero && tame(x[1])) || (x[1].zero && tame(x[0])); break;
      case ExprOp::Div:
        if (x[0].zero && tame(x[1])) {
          const Interval by = box_of(x[1]).v;
          r.zero = by.lo > 0 || by.hi < 0;
        }
        break;
      case ExprOp::Neg: r.zero = x[0].zero; break;
      case ExprOp::Add: r.zero = x[0].zero && x[1].zero; break;
      case ExprOp::Sampled: ++tables_read; break;
      default: break;
    }
    written.push_back({n.op, static_cast<std::uint8_t>(n.count), ctx, {x[0], x[1], x[2], x[3]}});
    out = r;
  }

  // ---------------------------------------------------------------- sums of tables

  /// A number that a term of a sum is multiplied by, at the instant and over all the reads about it.
  struct Weight {
    double at = 1, lo = 1, hi = 1;
    void times(const Constant& c) { by(c.value, c.box.v.lo, c.box.v.hi, [](double a, double b) { return a * b; }); }
    void over(const Constant& c) { by(c.value, c.box.v.lo, c.box.v.hi, [](double a, double b) { return a / b; }); }
    void turn() { at = -at, lo = -lo, hi = -hi, std::swap(lo, hi); }

   private:
    template <class F>
    void by(double v, double l, double h, F f) {
      const double p = f(lo, l), q = f(lo, h), r = f(hi, l), s = f(hi, h);
      at = f(at, v), lo = std::min(std::min(p, q), std::min(r, s)), hi = std::max(std::max(p, q), std::max(r, s));
    }
  };
  bool number(const Name& x) const {
    if (!x.constant()) return false;
    const Constant& c = constant(x);
    return std::isfinite(c.value) && finite(c.box.v) && clean(c.box.v) && c.box.d.lo == 0 && c.box.d.hi == 0;
  }
  /// Whether an operation is a sum of its operands times numbers.
  bool linear(const Written& w) const {
    switch (w.op) {
      case ExprOp::Add:
      case ExprOp::Sub: return (!w.in[0].constant() || number(w.in[0])) && (!w.in[1].constant() || number(w.in[1]));
      case ExprOp::Neg: return true;
      case ExprOp::Mul: return number(w.in[0]) != number(w.in[1]);
      case ExprOp::Div:
        if (!number(w.in[1]) || w.in[0].constant()) return false;
        return constant(w.in[1]).box.v.lo > 0 || constant(w.in[1]).box.v.hi < 0;
      default: return false;
    }
  }
  /// The samples of a grid that reads at `x` take over the whole range: the first and how many.
  std::pair<std::uint32_t, std::uint32_t> reach(const TableGrid& grid, const Name& x) {
    const Interval over = box_of(x).v;
    if (!finite(over) || over.empty()) return {0, grid.count};
    const std::uint32_t k0 = grid.segment(over.lo), k1 = grid.segment(over.hi);
    const std::uint32_t first = k0 > 0 ? k0 - 1 : 0, last = std::min(k1 + 2, grid.count - 1);
    return {first, last - first + 1};
  }

  /// A sum in which two tables or more are read at one place, each times a number, reads their sum there instead. The
  /// numbers are the instant's, so this is once an instant what each parameter was asked for each term.
  void fold(std::vector<Name>& outputs) {
    const std::size_t n = written.size();
    // Who reads each result: an operation whose only reader is part of a sum is part of it.
    std::vector<std::uint32_t> uses(n, 0);
    std::vector<std::int32_t> reader(n, -1);
    for (const Name& o : outputs)
      if (o.written()) uses[std::size_t(o.at)] += 2;
    for (std::size_t i = n; i-- > 0;)
      if (uses[i])
        for (int k = 0; k < written[i].count; ++k)
          if (const Name& a = written[i].in[k]; a.written()) ++uses[std::size_t(a.at)], reader[std::size_t(a.at)] = std::int32_t(i);
    std::vector<char> sums(n);
    for (std::size_t i = 0; i < n; ++i) sums[i] = uses[i] && linear(written[i]);

    struct Term {
      Name of;
      Weight by;
      std::uint32_t order;
      bool table;
      std::uint32_t group = 0, turn = 0;  // of a table's read: where it is read, and its table, as they first come in the sum
    };
    std::vector<Written> old = std::move(written);
    written.clear();
    written.reserve(old.size());
    std::vector<Name> now(n);  // of an old result, where it stands now
    const auto renamed = [&](Name x) {
      if (x.written()) x.at = now[std::size_t(x.at)].at;
      return x;
    };
    // As they stood: what the terms are read at, by its enclosure.
    std::vector<IntervalDual> old_boxes = std::move(boxes);
    boxes.clear(), boxed.clear();
    std::vector<std::pair<Name, Weight>> open;
    std::vector<Term> terms;
    for (std::size_t i = 0; i < n; ++i) {
      if (!uses[i]) continue;
      const bool inner = sums[i] && uses[i] == 1 && sums[std::size_t(reader[i])];
      if (inner) {
        now[i].at = std::int32_t(i);  // of the old list: only the sum it is part of asks
        continue;
      }
      const auto keep = [&](std::size_t k) {
        Written w = old[k];
        for (int j = 0; j < w.count; ++j) w.in[j] = renamed(w.in[j]);
        now[k].at = std::int32_t(written.size());
        written.push_back(w);
      };
      if (!sums[i]) {
        keep(i);
        continue;
      }
      // The sum's terms, from the left.
      open.clear(), terms.clear();
      Constant offset{0, {Interval::point(0), Interval::point(0)}};
      std::vector<std::size_t> parts;
      open.push_back({Name{std::int32_t(i)}, {}});
      while (!open.empty()) {
        const auto [x, by] = open.back();
        open.pop_back();
        if (x.constant()) {
          Weight w = by;
          w.times(constant(x));
          offset.value += w.at, offset.box.v.lo += w.lo, offset.box.v.hi += w.hi;
          continue;
        }
        const std::size_t at = std::size_t(x.at);
        if (!x.written() || !(at == i || (sums[at] && uses[at] == 1))) {
          terms.push_back({x, by, std::uint32_t(terms.size()), x.written() && old[at].op == ExprOp::Sampled && old[at].context.table->between == schema::SamplesBetween::Straight});
          continue;
        }
        parts.push_back(at);
        const Written& w = old[at];
        Weight left = by, right = by;
        switch (w.op) {
          case ExprOp::Sub: right.turn(); [[fallthrough]];
          case ExprOp::Add: open.push_back({w.in[1], right}), open.push_back({w.in[0], left}); break;
          case ExprOp::Neg: left.turn(), open.push_back({w.in[0], left}); break;
          case ExprOp::Mul:
            left.times(constant(w.in[w.in[0].constant() ? 0 : 1])), open.push_back({w.in[w.in[0].constant() ? 1 : 0], left});
            break;
          default: left.over(constant(w.in[1])), open.push_back({w.in[0], left}); break;
        }
      }
      if (!sum_of(terms, offset, old, renamed, now[i])) {
        std::sort(parts.begin(), parts.end());
        for (const std::size_t k : parts) keep(k);
      }
    }
    for (Name& o : outputs) o = renamed(o);
  }

  /// Writes a sum whose tables are added up first, and names it; false, and nothing written, where no two are read at one
  /// place or their sum is not usable().
  template <class Terms, class Renamed>
  bool sum_of(Terms& terms, const Constant& offset, const std::vector<Written>& old, const Renamed& renamed, Name& result) {
    const auto tables_end = std::stable_partition(terms.begin(), terms.end(), [](const auto& t) { return t.table; });
    if (tables_end - terms.begin() < 2) return false;
    // Added in the order in which the sum has them, by which its last bits go: not by a number in the scene's graph, which
    // the rest of the scene moves, nor by where a table lies.
    std::map<std::tuple<std::int32_t, std::uint32_t, double, double>, std::uint32_t> groups;
    std::unordered_map<const SampledTable*, std::uint32_t> turns;
    const SampledTable* last = nullptr;
    for (auto t = terms.begin(); t != tables_end; ++t) {
      const Written& read = old[std::size_t(t->of.at)];
      const TableGrid grid = TableGrid::of(*read.context.table);
      t->group = groups.try_emplace({read.in[0].at, grid.count, grid.min, grid.max}, std::uint32_t(groups.size())).first->second;
      t->turn = read.context.table == last ? (t - 1)->turn : turns.try_emplace(read.context.table, std::uint32_t(turns.size())).first->second;
      last = read.context.table;
    }
    if (groups.size() == std::size_t(tables_end - terms.begin())) return false;
    std::stable_sort(terms.begin(), tables_end, [](const auto& a, const auto& b) { return std::pair{a.group, a.turn} < std::pair{b.group, b.turn}; });
    const std::size_t made = tables.size(), begun = written.size();
    Name sum;
    bool any = false;
    const auto add = [&](const Name& x, bool less = false) {
      if (!any && !less) {
        sum = x, any = true;
        return;
      }
      Name r;
      r.at = std::int32_t(written.size());
      if (any) written.push_back({less ? ExprOp::Sub : ExprOp::Add, 2, {}, {sum, x}});
      else written.push_back({ExprOp::Neg, 1, {}, {x}});
      sum = r, any = true;
    };
    std::vector<TableTerm> of;
    for (auto from = terms.begin(); from != tables_end;) {
      auto to = from + 1;
      while (to != tables_end && to->group == from->group) ++to;
      const Written& read = old[std::size_t(from->of.at)];
      const TableGrid grid = TableGrid::of(*read.context.table);
      of.clear();
      for (auto t = from; t != to; ++t) {
        const OpContext& c = old[std::size_t(t->of.at)].context;
        of.push_back({c.table, c.index, t->by.at, t->by.lo, t->by.hi});
      }
      const Name place = renamed(read.in[0]);
      const auto [first, size] = reach(grid, place);
      const bool with = from == terms.begin();  // the number of the sum goes into its first table
      tables.emplace_back(grid, first, size, of, !around.empty(), with ? offset.value : 0, with ? offset.box.v.lo : 0,
                          with ? offset.box.v.hi : 0);
      if (!tables.back().usable()) {
        while (tables.size() > made) tables.pop_back();
        written.resize(begun);
        if (boxed.size() > begun) boxed.resize(begun), boxes.resize(begun);
        return false;
      }
      Name r;
      r.at = std::int32_t(written.size());
      written.push_back({ExprOp::Sampled, 1, {}, {place}, std::int32_t(tables.size() - 1)});
      add(r);
      from = to;
    }
    std::stable_sort(tables_end, terms.end(), [](const auto& a, const auto& b) { return a.order < b.order; });
    for (auto t = tables_end; t != terms.end(); ++t) {
      const Name x = renamed(t->of);
      const bool exact = t->by.lo == t->by.hi;
      if (exact && t->by.at == 1) add(x);
      else if (exact && t->by.at == -1) add(x, true);
      else {
        const Name by = constant_of(t->by.at, {Interval::of(t->by.lo, t->by.hi), Interval::point(0.0)});
        Name r;
        r.at = std::int32_t(written.size());
        written.push_back({ExprOp::Mul, 2, {}, {by, x}});
        add(r);
      }
    }
    result.at = sum.at;
    return true;
  }
};

std::optional<LineProgram> LineProgram::make(const Program& program, double seconds, std::span<const double> reads,
                                             double lo, double hi, std::span<const Interval> around) {
  Writer w(program, seconds, reads, Interval::of(std::min(lo, hi), std::max(lo, hi)), around);
  w.run();
  if (w.too_long) return std::nullopt;
  LineProgram out;
  out.around_ = !around.empty();
  std::vector<Writer::Name> outputs;
  for (std::uint32_t o : program.outputs_) outputs.push_back(w.main[o]);
  if (w.tables_read > 1 && line::short_cuts()) w.fold(outputs);
  // The last operation that reads each result: none for one no output reaches.
  constexpr std::int32_t kNever = -1;
  const std::int32_t end = static_cast<std::int32_t>(w.written.size());
  std::vector<std::int32_t> last(w.written.size(), kNever), at(w.written.size(), 0);
  for (const Writer::Name& x : outputs)
    if (x.written()) last[std::size_t(x.at)] = end;
  for (std::int32_t i = end; i-- > 0;) {
    if (last[std::size_t(i)] == kNever) continue;
    const Writer::Written& o = w.written[std::size_t(i)];
    for (int k = 0; k < o.count; ++k)
      if (o.in[k].written()) last[std::size_t(o.in[k].at)] = std::max(last[std::size_t(o.in[k].at)], i);
  }
  // The tables: of each component that is read, the samples that its reads take; and which reads are at one place.
  struct Place {
    std::int32_t slot, last;
  };
  std::vector<std::int32_t> place_of, table_of;
  std::vector<Place> places;
  if (w.tables_read > 0) {
    for (const auto& t : program.tables_)
      if (t->between != schema::SamplesBetween::Straight) out.readings_.push_back(t);
    struct Column {
      TableTerm term;
      std::uint32_t from, to;
    };
    std::vector<Column> columns;
    std::map<std::pair<const SampledTable*, std::uint32_t>, std::int32_t> column_of;
    std::map<std::tuple<std::int32_t, double, double, std::uint32_t>, std::int32_t> known;
    place_of.assign(w.written.size(), 0), table_of.assign(w.written.size(), kNoTable);
    const std::int32_t sums = std::int32_t(w.tables.size());
    for (std::int32_t i = 0; i < end; ++i) {
      const Writer::Written& o = w.written[std::size_t(i)];
      if (last[std::size_t(i)] == kNever || o.op != ExprOp::Sampled) continue;
      // Only straight segments have the precomputed rises of LineTable. Other reads keep the operation table's rule.
      if (o.context.table && o.context.table->between != schema::SamplesBetween::Straight) continue;
      std::int32_t& table = table_of[std::size_t(i)];
      table = o.table;
      if (o.table == kNoTable) {
        const TableGrid grid = TableGrid::of(*o.context.table);
        const auto [first, size] = w.reach(grid, o.in[0]);
        const auto [found, fresh] = column_of.try_emplace({o.context.table, o.context.index}, std::int32_t(columns.size()));
        if (fresh) columns.push_back({{o.context.table, o.context.index}, first, first + size});
        Column& c = columns[std::size_t(found->second)];
        c.from = std::min(c.from, first), c.to = std::max(c.to, first + size);
        table = sums + found->second;
      }
      const TableGrid grid = o.table != kNoTable ? w.tables[std::size_t(o.table)].grid : TableGrid::of(*o.context.table);
      const auto [found, fresh] = known.try_emplace({o.in[0].at, grid.min, grid.max, grid.count}, std::int32_t(places.size()));
      if (fresh) places.push_back({-1, i});
      place_of[std::size_t(i)] = found->second;
      places[std::size_t(found->second)].last = i;
    }
    out.tables_ = std::move(w.tables);
    for (const Column& c : columns)
      out.tables_.emplace_back(TableGrid::of(*c.term.table), c.from, c.to - c.from, std::span(&c.term, 1), !around.empty());
  }
  // Registers, taken again after a result's last reader: a long sum needs a few. Places alike.
  std::vector<std::int32_t> free, free_places;
  auto ref = [&](const Writer::Name& x) -> Ref {
    if (x.written()) return at[std::size_t(x.at)];
    if (!x.constant()) return 0;
    out.constants_.push_back(w.constant(x));
    return ~static_cast<Ref>(out.constants_.size() - 1);
  };
  for (std::int32_t i = 0; i < end; ++i) {
    if (last[std::size_t(i)] == kNever) continue;
    const Writer::Written& o = w.written[std::size_t(i)];
    Op op{o.op, o.count, false, 0, {}, kNoTable, 0, o.context};
    for (int k = 0; k < o.count; ++k) op.in[k] = ref(o.in[k]);
    if (o.op == ExprOp::Sampled && table_of[std::size_t(i)] != kNoTable) {
      op.table = table_of[std::size_t(i)];
      Place& p = places[std::size_t(place_of[std::size_t(i)])];
      if (p.slot < 0) {
        op.places = true;
        if (free_places.empty()) free_places.push_back(static_cast<std::int32_t>(out.places_++));
        p.slot = free_places.back(), free_places.pop_back();
      }
      op.place = p.slot;
      if (p.last == i) free_places.push_back(p.slot);
    }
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
  for (const Writer::Name& x : outputs) out.outputs_.push_back(ref(x));
  return out;
}

std::size_t LineProgram::table_reads() const {
  return std::size_t(std::count_if(ops_.begin(), ops_.end(), [](const Op& op) { return op.op == ExprOp::Sampled; }));
}

namespace {
/// Lanes are worked out by whole vectors: those past the batch are its last one again.
std::size_t whole(std::size_t n) { return (n + line::kWide - 1) / line::kWide * line::kWide; }
void pad(double* row, std::size_t n) { std::fill(row + n, row + whole(n), row[n - 1]); }
}  // namespace

// ---------------------------------------------------------------- points

template <bool kSlopes>
void LineProgram::point_op(const Op& op, std::size_t n) {
  const line::Kernels& k = line::kernels();
  const std::size_t all = whole(n);
  const auto at = [&](std::int32_t r) { return values_.get() + std::size_t(r) * 2 * kLanes; };
  double* const out = at(op.out);
  const Ref a = op.in[0], b = op.in[1];
  const auto number = [&](Ref r) { return constants_[std::size_t(~r)].value; };
  switch (op.op) {
    case ExprOp::Add:
      if (a >= 0 && b >= 0) k.add_points(out, at(a), at(b), kSlopes, all);
      else k.offset_points(out, at(a >= 0 ? a : b), number(a >= 0 ? b : a), false, kSlopes, all);
      return;
    case ExprOp::Sub:
      if (a >= 0 && b >= 0) k.subtract_points(out, at(a), at(b), kSlopes, all);
      else if (a >= 0) k.offset_points(out, at(a), -number(b), false, kSlopes, all);
      else k.offset_points(out, at(b), number(a), true, kSlopes, all);
      return;
    case ExprOp::Mul:
      if (a >= 0 && b >= 0) k.multiply_points(out, at(a), at(b), kSlopes, all);
      else k.scale_points(out, at(a >= 0 ? a : b), number(a >= 0 ? b : a), kSlopes, all);
      return;
    case ExprOp::Sin:
    case ExprOp::Cos:
      if (!k.sine_points) break;
      k.sine_points(out, at(a), op.op == ExprOp::Sin, kSlopes, all);
      return;
    case ExprOp::Sampled: {
      if (op.table == kNoTable) break;
      const LineTable& table = tables_[std::size_t(op.table)];
      line::Places& place = point_places_[std::size_t(op.place)];
      if (op.places) k.place_points(table.grid, at(a), place, all);
      k.read_points(out, table, place, at(a), kSlopes, all);
      return;
    }
    default: break;
  }
  alignas(64) double fixed[kMostOperands][2 * kLanes];
  const double* x[kMostOperands];
  for (int j = 0; j < op.count; ++j) {
    if (op.in[j] >= 0) {
      x[j] = at(op.in[j]);
    } else {
      std::fill_n(fixed[j], all, number(op.in[j])), std::fill_n(fixed[j] + kLanes, all, 0.0);
      x[j] = fixed[j];
    }
  }
  if (op.op == ExprOp::Div) return k.divide_points(out, x[0], x[1], kSlopes, all);
  const OpRow& row = op_row(op.op);
  for (std::size_t i = 0; i < n; ++i) {
    if constexpr (kSlopes) {
      Dual v[kMostOperands];
      for (int j = 0; j < op.count; ++j) v[j].v = x[j][i], v[j].d[0] = x[j][kLanes + i];
      const Dual r = row.derivative(v, op.context);
      out[i] = r.v, out[kLanes + i] = r.d[0];
    } else {
      double v[kMostOperands] = {};
      for (int j = 0; j < op.count; ++j) v[j] = x[j][i];
      out[i] = row.value(v, op.context);
    }
  }
  pad(out, n);
  if constexpr (kSlopes) pad(out + kLanes, n);
}

template <bool kSlopes>
void LineProgram::at_points(std::span<const double> t, double* out) {
  values_.take(registers_ * 2 * kLanes);
  point_places_.resize(places_);
  for (std::size_t from = 0; from < t.size(); from += kLanes) {
    const std::size_t n = std::min(kLanes, t.size() - from);
    std::copy_n(t.data() + from, n, values_.get());
    pad(values_.get(), n);
    std::fill_n(values_.get() + kLanes, kLanes, 1.0);
    for (const Op& op : ops_) point_op<kSlopes>(op, n);
    for (std::size_t k = 0; k < outputs_.size(); ++k) {
      double *to = out + k * t.size() + from, *slope = to + outputs_.size() * t.size();
      if (const Ref r = outputs_[k]; r >= 0) {
        const double* v = values_.get() + std::size_t(r) * 2 * kLanes;
        std::copy_n(v, n, to);
        if (kSlopes) std::copy_n(v + kLanes, n, slope);
      } else {
        std::fill_n(to, n, constants_[std::size_t(~r)].value);
        if (kSlopes) std::fill_n(slope, n, 0.0);
      }
    }
  }
}
void LineProgram::points(std::span<const double> t, double* out) { at_points<false>(t, out); }
void LineProgram::knots(std::span<const double> t, double* out) { at_points<true>(t, out); }

// ---------------------------------------------------------------- boxes

IntervalDual LineProgram::lane(Ref r, std::size_t i) {
  if (r < 0) return constants_[std::size_t(~r)].box;
  const double* a = rows(r) + i;
  const std::uint8_t m = marks(r)[i];
  return {{a[0], a[kLanes], (m & LaneMarks::kValueJump) != 0, (m & LaneMarks::kValueNan) != 0},
          {a[2 * kLanes], a[3 * kLanes], (m & LaneMarks::kSlopeJump) != 0, (m & LaneMarks::kSlopeNan) != 0}};
}
void LineProgram::set_lane(std::int32_t r, std::size_t i, const IntervalDual& v) {
  double* to = rows(r) + i;
  to[0] = v.v.lo, to[kLanes] = v.v.hi, to[2 * kLanes] = v.d.lo, to[3 * kLanes] = v.d.hi;
  marks(r)[i] = std::uint8_t((v.v.may_jump ? LaneMarks::kValueJump : 0) | (v.v.may_be_nan ? LaneMarks::kValueNan : 0) |
                             (v.d.may_jump ? LaneMarks::kSlopeJump : 0) | (v.d.may_be_nan ? LaneMarks::kSlopeNan : 0));
}

/// One lane by the table's rules.
void LineProgram::enclose_one(const Op& op, std::size_t i) {
  IntervalDual x[kMostOperands];
  for (int k = 0; k < op.count; ++k) x[k] = lane(op.in[k], i);
  set_lane(op.out, i, op.table != kNoTable ? enclosed(tables_[std::size_t(op.table)], x[0]) : enclosed(op_row(op.op), x, op.context));
}

void LineProgram::enclose_op(const Op& op, int top, std::size_t n) {
  const line::Kernels& k = line::kernels();
  const std::size_t all = whole(n);
  double* const out = rows(op.out);
  const Ref a = op.in[0], b = op.count > 1 ? op.in[1] : 0;
  const auto tame = [&](Ref r) {
    if (r >= 0) return tame_[std::size_t(r)] != 0;
    const IntervalDual& c = constants_[std::size_t(~r)].box;
    return clean(c.v) && clean(c.d) && finite(c.v) && c.d.lo == 0 && c.d.hi == 0;
  };
  const auto of = [&](Ref r) -> const Interval& { return constants_[std::size_t(~r)].box.v; };
  int& reaches = top_[std::size_t(op.out)];
  reaches = top;
  if (op.table != kNoTable) {
    const LineTable& table = tables_[std::size_t(op.table)];
    line::BoxPlaces& place = box_places_[std::size_t(op.place)];
    if (op.places) k.place_boxes(table.grid, rows(a), tame(a) ? nullptr : marks(a), place, all);
    k.read_boxes(out, table, place, operand(a), top, all);
    std::fill_n(marks(op.out), all, std::uint8_t(0));
    const bool bounded = k.finite(out, 4, all);
    bool plain = true;
    for (std::size_t i = 0; i < n; ++i) {
      if (place.plain[i] && bounded) continue;
      enclose_one(op, i);
      plain = false;
      if (top <= 1) continue;
      // Beyond either end it is held; elsewhere a sample may lie in the box, or at an end of it.
      const Interval x = lane(a, i).v;
      const bool held = marks(op.out)[i] == 0 && !x.empty() && (x.hi < table.grid.min || x.lo > table.grid.max);
      if (place.plain[i] || held) continue;
      reinterpret_cast<std::int64_t*>(out + line::kRough * kLanes)[i] = -1;
    }
    if (top > 1) {
      for (std::size_t i = 0; !plain && i < n; ++i)
        if (!place.plain[i]) {
          for (std::size_t r = 4; r < 10; ++r) out[r * kLanes + i] = 0;
          const Interval x = lane(a, i).v;
          const bool held = marks(op.out)[i] == 0 && !x.empty() && (x.hi < table.grid.min || x.lo > table.grid.max);
          if (held) reinterpret_cast<std::int64_t*>(out + line::kRough * kLanes)[i] = 0;
        }
      for (std::size_t r = 0; r < line::kRows; ++r) pad(out + r * kLanes, n);
      k.settle(out, all);
    } else {
      for (std::size_t r = 0; r < 4; ++r) pad(out + r * kLanes, n);
    }
    tame_[std::size_t(op.out)] = plain || (k.finite(out, 4, all) && std::all_of(marks(op.out), marks(op.out) + n, [](std::uint8_t m) { return m == 0; }));
    return;
  }
  // The common operations on finite, unmarked operands, where the rules' corners are these ends.
  // A result that is not finite is the rules' to say: they have marks to set.
  bool done = false;
  if (op.count < 3 && tame(a) && (op.count < 2 || tame(b))) {
    done = true;
    switch (op.op) {
      case ExprOp::Add:
        if (a >= 0 && b >= 0) k.add(out, operand(a), operand(b), top, all);
        else k.offset(out, operand(a >= 0 ? a : b), of(a >= 0 ? b : a).lo, of(a >= 0 ? b : a).hi, false, top, all);
        break;
      case ExprOp::Sub:
        if (a >= 0 && b >= 0) k.subtract(out, operand(a), operand(b), top, all);
        else if (a >= 0) k.offset(out, operand(a), -of(b).hi, -of(b).lo, false, top, all);
        else k.offset(out, operand(b), of(a).lo, of(a).hi, true, top, all);
        break;
      case ExprOp::Mul:
        if (a >= 0 && b >= 0) {
          k.multiply(out, operand(a), operand(b), top, all);
        } else {
          const Interval& by = of(a < 0 ? a : b);
          const line::Operand x = operand(a < 0 ? b : a);
          if (by.is_point()) k.scale(out, x, by.lo, top, all);
          else k.scale_between(out, x, by.lo, by.hi, top, all);
        }
        break;
      case ExprOp::Div:
        done = b < 0 && of(b).is_point() && of(b).lo != 0;
        if (done) k.divide(out, operand(a), of(b).lo, top, all);
        break;
      case ExprOp::Neg: k.offset(out, operand(a), 0, 0, true, top, all); break;
      case ExprOp::Sin:
      case ExprOp::Cos:
        done = k.sine != nullptr;
        if (done) k.sine(out, operand(a), op.op == ExprOp::Sin, top, all);
        break;
      default: done = false; break;
    }
  }
  if (done && k.finite(out, 4, all)) {
    std::fill_n(marks(op.out), all, std::uint8_t(0));
    tame_[std::size_t(op.out)] = 1;
    if (top <= 1) return;
    // Of lines, a line; else a coefficient may have come out beyond the doubles.
    const bool line = op.op != ExprOp::Sin && op.op != ExprOp::Cos && (a < 0 || top_[std::size_t(a)] <= 1) &&
                      (op.count < 2 || b < 0 || top_[std::size_t(b)] <= 1) && (op.op != ExprOp::Mul || a < 0 || b < 0);
    if (line) reaches = 1;
    else k.settle(out, all);
    return;
  }
  for (std::size_t i = 0; i < n; ++i) enclose_one(op, i);
  for (std::size_t r = 0; r < 4; ++r) pad(out + r * kLanes, n);
  std::fill(marks(op.out) + n, marks(op.out) + all, marks(op.out)[n - 1]);
  tame_[std::size_t(op.out)] = k.finite(out, 4, all) && std::all_of(marks(op.out), marks(op.out) + n, [](std::uint8_t m) { return m == 0; });
  if (top > 1) raise_op(op, n);
}

/// The batch of boxes from `from` on. `step`: the derivative of the parameter that the coefficients are of.
void LineProgram::run(std::span<const double> lo, std::span<const double> hi, std::size_t from, std::size_t n, int top, const double* step) {
  rows_.take(registers_ * kStride);
  marks_.resize(registers_ * kLanes), tame_.resize(registers_), top_.resize(registers_), box_places_.resize(places_);
  double* const t = rows(0);
  std::copy_n(lo.data() + from, n, t), std::copy_n(hi.data() + from, n, t + kLanes);
  std::copy_n(step, n, t + 2 * kLanes), std::copy_n(step, n, t + 3 * kLanes);
  for (std::size_t r = 0; r < 4; ++r) pad(t + r * kLanes, n);
  std::fill_n(marks(0), kLanes, std::uint8_t(0));
  tame_[0] = line::kernels().finite(t, 4, whole(n)), top_[0] = 1;
  for (const Op& op : ops_) enclose_op(op, top, n);
}

void LineProgram::enclose(std::span<const double> lo, std::span<const double> hi, IntervalDual* out) {
  static constexpr auto kOnes = [] {
    std::array<double, kLanes> a{};
    a.fill(1.0);
    return a;
  }();
  const std::size_t all = lo.size();
  for (std::size_t from = 0; from < all; from += kLanes) {
    const std::size_t n = std::min(kLanes, all - from);
    run(lo, hi, from, n, 1, kOnes.data());
    for (std::size_t k = 0; k < outputs_.size(); ++k)
      for (std::size_t i = 0; i < n; ++i) out[k * all + from + i] = lane(outputs_[k], i);
  }
}

std::vector<double> LineProgram::corners_between(double lo, double hi) const {
  std::vector<double> out;
  const auto bends = [](const Op& op) {
    return op.op == ExprOp::Sampled || op.op == ExprOp::Field || op.op == ExprOp::Min || op.op == ExprOp::Max || op.op == ExprOp::Abs;
  };
  if (std::none_of(ops_.begin(), ops_.end(), bends)) return out;
  struct Affine {  // a + b t, where it is one
    double a = 0, b = 0;
    bool is = false;
    bool operator==(const Affine&) const = default;
  };
  std::vector<Affine> values(registers_);
  values[0] = {0, 1, true};
  std::vector<std::pair<Affine, TableGrid>> met;  // the last few: a sum of reads has one place and one grid
  const auto put = [&](double t) {
    if (lo < t && t < hi) out.push_back(t);
  };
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
      case ExprOp::Min:
      case ExprOp::Max:
        if (both && x.b != y.b) put((y.a - x.a) / (x.b - y.b));
        break;
      case ExprOp::Abs:
        if (x.is && x.b != 0) put(-x.a / x.b);
        break;
      case ExprOp::Sampled: {
        TableGrid grid = op.table == kNoTable ? TableGrid::of(*op.context.table) : tables_[std::size_t(op.table)].grid;
        if (op.table == kNoTable && op.context.table->between == schema::SamplesBetween::Nearest) {
          const double half = .5 * (grid.max - grid.min) / (grid.count - 1);
          grid.min += half, grid.max -= half;
          if (--grid.count == 1) {
            if (x.is && x.b != 0) put((grid.min - x.a) / x.b);
            break;
          }
        }
        const double last = double(grid.count) - 1, step = (grid.max - grid.min) / last;
        if (!x.is || x.b == 0 || !(last >= 1)) break;
        if (std::find(met.begin(), met.end(), std::pair{x, grid}) != met.end()) break;
        if (met.size() < 8) met.emplace_back(x, grid);
        else met[out.size() % 8] = {x, grid};
        const double from = (x.a + x.b * lo - grid.min) / step, to = (x.a + x.b * hi - grid.min) / step;
        const double first = std::max(0.0, std::ceil(std::min(from, to))), end = std::min(last, std::floor(std::max(from, to)));
        if (!(end - first < kMostKnots)) break;
        for (double k = first; k <= end; ++k) put((grid.min + k * step - x.a) / x.b);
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
          for (double k = first; k <= end; ++k) put((axis.first + (k + half) * axis.step - p.a) / p.b);
        }
        break;
      }
      default: break;
    }
    values[std::size_t(op.out)] = r;
  }
  if (!std::is_sorted(out.begin(), out.end())) std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}  // namespace palladion::eval
