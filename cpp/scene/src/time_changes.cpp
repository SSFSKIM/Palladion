#include "time_changes.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include "palladion/eval/time.h"

namespace palladion::scene::detail {
namespace {

using eval::ExprOp;
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min(), kMax = std::numeric_limits<std::int64_t>::max();
// Instants are looked for within this of 0 (73 days): farther than any scene, and exact in binary64.
constexpr std::int64_t kFar = std::int64_t(1) << 52;

}  // namespace

// The time through sums, differences, products and quotients with constants, by the same operations as the evaluator's.
// Each rounds monotonely, so the whole never turns back.
struct TimeChanges::Clock {
  struct Step {
    ExprOp op;
    double by;
    bool first;  // the constant is the first operand
  };
  std::vector<Step> steps;  // outermost last
  bool falls = false;

  double at(std::int64_t t) const {
    double x = eval::FrameGrid::seconds(t);
    for (const Step& s : steps) switch (s.op) {
        case ExprOp::Add: x = s.first ? s.by + x : x + s.by; break;
        case ExprOp::Sub: x = s.first ? s.by - x : x - s.by; break;
        case ExprOp::Mul: x = s.first ? s.by * x : x * s.by; break;
        case ExprOp::Div: x = x / s.by; break;
        default: x = -x;
      }
    return x;
  }

  static std::optional<Clock> of(const eval::Graph& g, std::uint32_t node) {
    Clock c;
    for (;;) {
      const eval::ExprNode& n = g.nodes[node];
      if (n.op == ExprOp::Time) break;
      if (n.op == ExprOp::Neg) {
        c.steps.push_back({n.op, 0, false});
        node = n.a;
        c.falls = !c.falls;
        continue;
      }
      if (n.op != ExprOp::Add && n.op != ExprOp::Sub && n.op != ExprOp::Mul && n.op != ExprOp::Div) return {};
      const bool first = g.nodes[n.a].op == ExprOp::Const;
      if (first == (g.nodes[n.b].op == ExprOp::Const) || (first && n.op == ExprOp::Div)) return {};
      const double by = g.nodes[first ? n.a : n.b].value;
      const bool scales = n.op == ExprOp::Mul || n.op == ExprOp::Div;
      if (!std::isfinite(by) || (scales && by == 0)) return {};
      c.steps.push_back({n.op, by, first});
      if (scales ? by < 0 : n.op == ExprOp::Sub && first) c.falls = !c.falls;
      node = first ? n.b : n.a;
    }
    std::reverse(c.steps.begin(), c.steps.end());
    if (!std::isfinite(c.at(-kFar)) || !std::isfinite(c.at(kFar))) return {};
    return c;
  }
};

TimeChanges::TimeChanges(const eval::Graph& graph, std::span<const eval::NodeFacts> facts, std::int64_t frame)
    : graph_(graph), facts_(facts), shortest_(kShortest * std::max<std::int64_t>(frame, 1)), made_(graph.nodes.size(), kUnmade), lists_(1) {}

void TimeChanges::join(std::vector<TimeChange>& changes) {
  std::sort(changes.begin(), changes.end(), [](const TimeChange& a, const TimeChange& b) { return a.first < b.first; });
  std::size_t n = 0;
  for (const TimeChange& c : changes)
    if (n > 0 && c.first <= changes[n - 1].last)
      changes[n - 1].last = std::max(changes[n - 1].last, c.last);
    else
      changes[n++] = c;
  changes.resize(n);
}

// Where the table is known to give one sample. With s the place among the samples that the evaluator works out, samples i
// to j being equal to v give v wherever i <= s <= j: between two of them the value is v + f * 0. Of zeros of either sign
// that is 0, but for a -0 at s = j with less than 0 after it: that instant is left out. Outside the domain an end's sample
// is given as it is, a -0 too. s never turns back as time goes on, so each end of a stretch is found by one search over
// the instants.
bool TimeChanges::table_changes(std::uint32_t node, std::vector<TimeChange>& out) const {
  const eval::ExprNode& n = graph_.nodes[node];
  const auto found = graph_.tables.find(n.resource);
  if (found == graph_.tables.end() || !found->second) return false;
  const eval::SampledTable& t = *found->second;
  const std::uint32_t count = t.count();
  if (n.index >= t.dims || count < 2) return false;
  const std::optional<Clock> clock = Clock::of(graph_, n.a);
  if (!clock) return false;

  const std::int64_t way = clock->falls ? -1 : 1;  // instants are counted so that the table is read forwards
  const auto x_at = [&](std::int64_t u) { return clock->at(way * u); };
  const auto began = [&](double x) { return x > t.domain_min; };
  const auto ended = [&](double x) { return x >= t.domain_max; };
  const auto place = [&](double x) { return (x - t.domain_min) / (t.domain_max - t.domain_min) * double(count - 1); };
  if (began(x_at(-kFar)) || !ended(x_at(kFar))) return false;
  const auto first = [&](auto&& there) {  // the first instant of those at which it holds, kFar being one
    std::int64_t no = -kFar, yes = kFar;
    while (yes - no > 1) {
      const std::int64_t mid = no + (yes - no) / 2;
      (there(x_at(mid)) ? yes : no) = mid;
    }
    return yes;
  };
  const std::int64_t begin = first(began), end = first(ended);
  const auto sample = [&](std::uint32_t k) { return t.values[std::size_t(k) * t.dims + n.index]; };
  struct Hold {
    std::int64_t from, to;  // both in it
    std::int64_t length() const { return from == kMin || to == kMax ? kMax : to - from; }
  };
  std::vector<Hold> holds;
  const auto apart = [&](std::uint32_t k) { return sample(k) == 0 && std::signbit(sample(k)); };  // a -0
  for (std::uint32_t i = 0, j; i < count; i = j + 1) {
    for (j = i; j + 1 < count && sample(j + 1) == sample(i);) ++j;
    const bool starts = i == 0, ends = j == count - 1;
    if (!starts && !ends && double(j - i) / double(count - 1) * double(end - begin) < double(shortest_)) continue;
    if (starts && (i == j || apart(0))) holds.push_back({kMin, begin - 1});
    if (i < j)
      holds.push_back({!starts    ? first([&](double x) { return ended(x) || (began(x) && place(x) >= double(i)); })
                       : apart(0) ? begin
                                  : kMin,
                       !ends      ? first([&](double x) { return ended(x) || (began(x) && (apart(j) ? place(x) >= double(j) : place(x) > double(j))); }) - 1
                       : apart(j) ? end - 1
                                  : kMax});
    if (ends && (i == j || apart(j))) holds.push_back({end, kMax});
  }
  std::erase_if(holds, [&](const Hold& h) { return h.length() < shortest_; });
  if (holds.size() > kMost) {
    std::nth_element(holds.begin(), holds.begin() + kMost, holds.end(), [](const Hold& a, const Hold& b) { return a.length() > b.length(); });
    holds.resize(kMost);
    std::sort(holds.begin(), holds.end(), [](const Hold& a, const Hold& b) { return a.from < b.from; });
  }
  // The rest changes. The first hold reaches back to the beginning and the last one on to the end, whatever the table.
  for (std::size_t k = 1; k < holds.size(); ++k) {
    const std::int64_t from = holds[k - 1].to + 1, to = holds[k].from;
    out.push_back(way > 0 ? TimeChange{from, to} : TimeChange{1 - to, 1 - from});
  }
  join(out);
  return true;
}

void TimeChanges::make(std::uint32_t node) {
  std::vector<TimeChange> out;
  if (facts_[node].has_time) {
    const eval::ExprNode& n = graph_.nodes[node];
    if (n.op != ExprOp::Sampled || !table_changes(node, out)) {
      bool always = n.op == ExprOp::Time;
      for (const std::uint32_t o : n.operands()) {
        if (always || made_[o] == kAlways) {
          always = true;
          break;
        }
        const auto& list = lists_[std::size_t(made_[o])];
        out.insert(out.end(), list.begin(), list.end());
      }
      join(out);
      if (always || out.size() > 4 * kMost) {
        made_[node] = kAlways;
        return;
      }
    }
  }
  made_[node] = out.empty() ? 0 : std::int32_t(lists_.size());
  if (!out.empty()) lists_.push_back(std::move(out));
}

bool TimeChanges::of(std::span<const std::uint32_t> outputs, std::vector<TimeChange>& out) {
  out.clear();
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
    if (made_[output] == kAlways) return false;
    const auto& list = lists_[std::size_t(made_[output])];
    out.insert(out.end(), list.begin(), list.end());
  }
  join(out);
  return true;
}

}  // namespace palladion::scene::detail
