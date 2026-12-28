#include "time_changes.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "palladion/eval/time.h"

namespace palladion::eval {
namespace {

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min(), kMax = std::numeric_limits<std::int64_t>::max();
// Instants are looked for within this of 0 (73 days): farther than any scene, and exact in binary64.
constexpr std::int64_t kFar = std::int64_t(1) << 52;

bool is_const(const Graph& g, std::uint32_t node) { return g.nodes[node].op == ExprOp::Const; }

}  // namespace

// The time through sums, differences, products and quotients with constants, and the lesser or larger of it and one, by
// the same operations as the evaluator's. Each rounds monotonely, so the whole never turns back (it may stand still).
struct TimeChanges::Clock {
  struct Step {
    ExprOp op;
    double by;
    bool first;  // the constant is the first operand
  };
  std::vector<Step> steps;  // outermost last
  bool falls = false;

  double at(std::int64_t t) const {
    double x = FrameGrid::seconds(t);
    for (const Step& s : steps) switch (s.op) {
        case ExprOp::Add: x = s.first ? s.by + x : x + s.by; break;
        case ExprOp::Sub: x = s.first ? s.by - x : x - s.by; break;
        case ExprOp::Mul: x = s.first ? s.by * x : x * s.by; break;
        case ExprOp::Div: x = x / s.by; break;
        // Of two zeros either is taken: what follows, and what is asked here, take them for one number.
        case ExprOp::Min: x = std::min(x, s.by); break;
        case ExprOp::Max: x = std::max(x, s.by); break;
        default: x = -x;
      }
    return x;
  }

  static std::optional<Clock> of(const Graph& g, std::uint32_t node) {
    Clock c;
    for (;;) {
      const ExprNode& n = g.nodes[node];
      if (n.op == ExprOp::Time) break;
      if (n.op == ExprOp::Neg) {
        c.steps.push_back({n.op, 0, false});
        node = n.a;
        c.falls = !c.falls;
        continue;
      }
      const bool scales = n.op == ExprOp::Mul || n.op == ExprOp::Div;
      if (!scales && n.op != ExprOp::Add && n.op != ExprOp::Sub && n.op != ExprOp::Min && n.op != ExprOp::Max) return {};
      const bool first = is_const(g, n.a);
      if (first == is_const(g, n.b) || (first && n.op == ExprOp::Div)) return {};
      const double by = g.nodes[first ? n.a : n.b].value;
      if (!std::isfinite(by) || (scales && by == 0)) return {};
      c.steps.push_back({n.op, by, first});
      if (scales ? by < 0 : n.op == ExprOp::Sub && first) c.falls = !c.falls;
      node = first ? n.b : n.a;
    }
    std::reverse(c.steps.begin(), c.steps.end());
    if (!std::isfinite(c.at(-kFar)) || !std::isfinite(c.at(kFar))) return {};
    return c;
  }

  /// Instants counted so that the clock goes forward: the first at which `there` holds of it, `there` being false and
  /// then true as it goes forward. kMin where it always holds, kMax where it never does.
  template <class There>
  std::int64_t first(There&& there) const {
    const std::int64_t way = falls ? -1 : 1;
    std::int64_t no = -kFar, yes = kFar;
    if (there(at(way * no))) return kMin;
    if (!there(at(way * yes))) return kMax;
    while (yes - no > 1) {
      const std::int64_t mid = no + (yes - no) / 2;
      (there(at(way * mid)) ? yes : no) = mid;
    }
    return yes;
  }
  /// Of holds in instants so counted, the same in time.
  void turn(Holds& holds) const {
    if (!falls) return;
    const auto other = [](std::int64_t t) { return t == kMin ? kMax : t == kMax ? kMin : -t; };
    for (Hold& h : holds) h = {other(h.to), other(h.from)};
    std::reverse(holds.begin(), holds.end());
  }
  /// Appends the instants from `from` to before `end`, if there are any.
  static void put(Holds& holds, std::int64_t from, std::int64_t end) {
    if (from < end) holds.push_back({from, end == kMax ? kMax : end - 1});
  }
};

bool holds_over(std::span<const TimeChange> changes, std::int64_t t0, std::int64_t t1, std::int64_t& from, std::int64_t& to) {
  // The first change that is not over at t0.
  const auto next = std::partition_point(changes.begin(), changes.end(), [&](const TimeChange& c) { return c.last <= t0; });
  if (next != changes.end() && next->first <= t1) return false;
  from = next == changes.begin() ? kMin : std::prev(next)->last;
  to = next == changes.end() ? kMax : next->first;
  return true;
}

TimeChanges::TimeChanges(const Graph& graph, std::span<const NodeFacts> facts, std::int64_t frame)
    : graph_(graph), facts_(facts), shortest_(kShortest * std::max<std::int64_t>(frame, 1)), made_(graph.nodes.size(), kUnmade), lists_(2) {
  lists_[kStill] = {{kMin, kMax}};
}

TimeChanges::Holds TimeChanges::meet(const Holds& a, const Holds& b) {
  Holds out;
  for (std::size_t i = 0, j = 0; i < a.size() && j < b.size(); a[i].to < b[j].to ? ++i : ++j) {
    const Hold h{std::max(a[i].from, b[j].from), std::min(a[i].to, b[j].to)};
    if (h.from <= h.to) out.push_back(h);
  }
  return out;
}

// Two that have an instant in common are one: both have the value it has there.
void TimeChanges::join(std::vector<TimeChange>& changes) {
  std::sort(changes.begin(), changes.end(), [](const TimeChange& a, const TimeChange& b) { return a.first < b.first; });
  std::size_t n = 0;
  for (const TimeChange& c : changes)
    if (n > 0 && c.first <= changes[n - 1].last) changes[n - 1].last = std::max(changes[n - 1].last, c.last);
    else changes[n++] = c;
  changes.resize(n);
}

TimeChanges::Holds TimeChanges::join(Holds a, const Holds& b) {
  a.insert(a.end(), b.begin(), b.end());
  std::sort(a.begin(), a.end(), [](const Hold& x, const Hold& y) { return x.from < y.from; });
  std::size_t n = 0;
  for (const Hold& h : a)
    if (n > 0 && h.from <= a[n - 1].to)
      a[n - 1].to = std::max(a[n - 1].to, h.to);
    else
      a[n++] = h;
  a.resize(n);
  return a;
}

void TimeChanges::trim(Holds& holds) const {
  const auto length = [](const Hold& h) { return h.from == kMin || h.to == kMax ? kMax : h.to - h.from; };
  // A clock comes to a number a Flick beside the instant at which it was written to: a stretch of kShortest frames, wherever
  // it lies, is one that counts.
  std::erase_if(holds, [&](const Hold& h) { return length(h) < shortest_ - 4; });
  if (holds.size() <= kMost) return;
  std::nth_element(holds.begin(), holds.begin() + kMost, holds.end(), [&](const Hold& a, const Hold& b) { return length(a) > length(b); });
  holds.resize(kMost);
  std::sort(holds.begin(), holds.end(), [](const Hold& a, const Hold& b) { return a.from < b.from; });
}

// Where the table is known to give one sample. With s the place among the samples that the evaluator works out, samples i
// to j being equal to v give v wherever i <= s <= j: between two of them the value is v + f * 0. Of zeros of either sign
// that is 0, but for a -0 at s = j with less than 0 after it: that instant is left out. Outside the domain an end's sample
// is given as it is, a -0 too. s never turns back as its clock goes on, so each end of a stretch is found by one search
// over the instants.
TimeChanges::Holds TimeChanges::table_holds(const ExprNode& n) const {
  Holds out;
  const auto found = graph_.tables.find(n.resource);
  if (found == graph_.tables.end() || !found->second) return out;
  const SampledTable& t = *found->second;
  // Equal neighbours need not make a flat cubic; a nearest read can switch the sign of a zero.
  if (t.between != schema::SamplesBetween::Straight) return out;
  const std::uint32_t count = t.count();
  if (n.index >= t.dims || count < 2) return out;
  const std::optional<Clock> clock = Clock::of(graph_, n.a);
  if (!clock) return out;

  const auto began = [&](double x) { return x > t.domain_min; };
  const auto ended = [&](double x) { return x >= t.domain_max; };
  const auto place = [&](double x) { return (x - t.domain_min) / (t.domain_max - t.domain_min) * double(count - 1); };
  const std::int64_t begin = clock->first(began), end = clock->first(ended);
  const auto sample = [&](std::uint32_t k) { return t.values[std::size_t(k) * t.dims + n.index]; };
  const auto apart = [&](std::uint32_t k) { return sample(k) == 0 && std::signbit(sample(k)); };  // a -0
  const double span = begin == kMin || end == kMax ? std::numeric_limits<double>::infinity() : double(end - begin);
  for (std::uint32_t i = 0, j; i < count; i = j + 1) {
    for (j = i; j + 1 < count && sample(j + 1) == sample(i);) ++j;
    const bool starts = i == 0, ends = j == count - 1;
    if (!starts && !ends && double(j - i) / double(count - 1) * span < double(shortest_)) continue;
    if (starts && (i == j || apart(0))) Clock::put(out, kMin, begin);
    if (i < j)
      Clock::put(out,
                 !starts    ? clock->first([&](double x) { return ended(x) || (began(x) && place(x) >= double(i)); })
                 : apart(0) ? begin
                            : kMin,
                 !ends      ? clock->first([&](double x) { return ended(x) || (began(x) && (apart(j) ? place(x) >= double(j) : place(x) > double(j))); })
                 : apart(j) ? end
                            : kMax);
    if (ends && (i == j || apart(j))) Clock::put(out, end, kMax);
  }
  clock->turn(out);
  return out;
}

// The lesser or larger of a clock and a number is the number wherever the clock is strictly beyond it, and a comparison of
// the two is one truth on either side of the instant at which it turns.
TimeChanges::Holds TimeChanges::side_holds(const ExprNode& n) const {
  Holds out;
  const bool first = is_const(graph_, n.a);
  if (first == is_const(graph_, n.b)) return out;
  const double c = graph_.nodes[first ? n.a : n.b].value;
  const std::optional<Clock> clock = std::isnan(c) ? std::nullopt : Clock::of(graph_, first ? n.b : n.a);
  if (!clock) return out;
  const auto reached = [&](double x) { return x >= c; };
  const auto passed = [&](double x) { return x > c; };
  switch (n.op) {
    // `clock` goes forward by its values from the least to the largest: `first` counts instants that way.
    case ExprOp::Max: Clock::put(out, kMin, clock->first(reached)); break;
    case ExprOp::Min: Clock::put(out, clock->first(passed), kMax); break;
    default: {  // x < c and c <= x turn where x reaches c, x <= c and c < x where it passes it
      const std::int64_t turns = (n.op == ExprOp::Lt) == !first ? clock->first(reached) : clock->first(passed);
      Clock::put(out, kMin, turns);
      Clock::put(out, turns, kMax);
    }
  }
  clock->turn(out);
  return out;
}

/// What `node` is at instant `t` where that is a matter of the time and constants alone.
std::optional<bool> TimeChanges::truth(std::uint32_t node, std::int64_t t, int depth) const {
  const ExprNode& n = graph_.nodes[node];
  if (depth > 16) return {};
  const auto number = [&](std::uint32_t x) -> std::optional<double> {
    if (is_const(graph_, x)) return graph_.nodes[x].value;
    if (const auto clock = Clock::of(graph_, x)) return clock->at(t);
    return {};
  };
  switch (n.op) {
    case ExprOp::Const: return n.value != 0;
    case ExprOp::Not:
      if (const auto a = truth(n.a, t, depth + 1)) return !*a;
      return {};
    case ExprOp::And:
    case ExprOp::Or: {
      const auto a = truth(n.a, t, depth + 1), b = truth(n.b, t, depth + 1);
      const bool settles = n.op == ExprOp::Or;
      if ((a && *a == settles) || (b && *b == settles)) return settles;
      if (a && b) return !settles;
      return {};
    }
    case ExprOp::Lt:
    case ExprOp::Le: {
      const auto a = number(n.a), b = number(n.b);
      if (!a || !b) return {};
      return n.op == ExprOp::Lt ? *a < *b : *a <= *b;
    }
    default: return {};
  }
}

// A choice holds, over a stretch in which its condition does, where the branch it takes there holds.
TimeChanges::Holds TimeChanges::choice_holds(const ExprNode& n) const {
  Holds out;
  for (const Hold& h : holds(n.a)) {
    const std::int64_t t = h.from != kMin ? h.from : h.to != kMax ? h.to : 0;
    const auto takes = std::max(t, -kFar) == std::min(t, kFar) ? truth(n.a, t) : std::nullopt;
    const Holds stretch{h};
    const Holds held = takes ? meet(stretch, holds(*takes ? n.b : n.c)) : meet(meet(stretch, holds(n.b)), holds(n.c));
    out.insert(out.end(), held.begin(), held.end());
  }
  return out;
}

void TimeChanges::make(std::uint32_t node) {
  if (!facts_[node].has_time) {
    made_[node] = kStill;
    return;
  }
  const ExprNode& n = graph_.nodes[node];
  Holds out;
  if (n.op == ExprOp::Select) {
    out = choice_holds(n);
  } else if (n.op != ExprOp::Time && n.op != ExprOp::Column) {  // a row's value is its samples', or a formula's
    out = {{kMin, kMax}};
    for (const std::uint32_t o : n.operands()) out = meet(out, holds(o));
    if (n.op == ExprOp::Sampled)
      out = join(std::move(out), table_holds(n));
    else if (n.op == ExprOp::Min || n.op == ExprOp::Max || n.op == ExprOp::Lt || n.op == ExprOp::Le)
      out = join(std::move(out), side_holds(n));
  }
  trim(out);
  made_[node] = out.empty() ? kNever : std::int32_t(lists_.size());
  if (!out.empty()) lists_.push_back(std::move(out));
}

bool TimeChanges::of(std::span<const std::uint32_t> outputs, std::vector<TimeChange>& out) {
  out.clear();
  Holds all{{kMin, kMax}};
  for (const std::uint32_t output : outputs) {
    if (output >= graph_.nodes.size() || output >= facts_.size()) return false;
    stack_.assign(1, output);
    while (!stack_.empty()) {
      const std::uint32_t node = stack_.back();
      if (made_[node] != kUnmade) {
        stack_.pop_back();
        continue;
      }
      const std::size_t before = stack_.size();
      if (facts_[node].has_time && graph_.nodes[node].op != ExprOp::Time)
        for (const std::uint32_t o : graph_.nodes[node].operands())
          if (made_[o] == kUnmade) stack_.push_back(o);
      if (stack_.size() == before) make(node), stack_.pop_back();
    }
    all = meet(all, holds(output));
  }
  trim(all);
  if (all.empty()) return false;
  // What lies between two stretches is a change, from the first instant after the one to the first of the other.
  if (all.front().from != kMin) out.push_back({kMin, all.front().from});
  for (std::size_t k = 1; k < all.size(); ++k) out.push_back({all[k - 1].to + 1, all[k].from});
  if (all.back().to != kMax) out.push_back({all.back().to + 1, kMax});
  return true;
}

}  // namespace palladion::eval
