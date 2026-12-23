// The timing solve's integer core: feasibility by Bellman-Ford and the earliest
// optimum by steepest descent with exact minimum cuts.
//
// The objective is a sum of convex functions of differences x[e] - x[s] under
// difference bounds: an L-natural-convex function on Z^n. It has three ranks, the
// waits and then the holds (both linear) before the terms (quadratic), and every
// cost below is a triple compared lexicographically. The lexicographic objective has
// the minimisers of M^2 * wait + M * hold + terms for every large enough M, an L-natural-convex function, so all
// that follows holds for it; and min-cut/max-flow needs only an ordered group. Such a function is
// minimal at x exactly when no move of a set X of variables by +1 or by -1 lowers
// it (Murota's optimality criterion), and the best such move is a minimum s-t cut,
// because the change a move makes is a submodular pairwise function of which
// variables are in X. Phase 1 takes the best move, as far along it as it keeps
// lowering the cost (the cost along a fixed move is convex in its length), until
// none lowers it. Phase 2 slides the optimum down: while some set can move by -1 at
// no cost, it moves the largest such set. The optima form a lattice, so this ends at
// its least element, the earliest optimum. Every quantity is an exact integer and
// every choice (the direction, the minimal or maximal minimum cut) is canonical, so
// the result depends on the problem alone.
//
// Before either, variables that the bounds hold at a fixed distance become one (`Rigid`). Most of
// a scene's timing is fixed lengths, so a lesson of thousands of intervals comes down to the few
// times that can move. The distances are constants, so the smaller problem has the same optima
// time by time, the earliest one included.
#include <algorithm>
#include <bit>
#include <limits>
#include <numeric>
#include <tuple>

#include "palladion/eval/timing.h"

namespace palladion::eval::timing {

namespace {

constexpr Int128 kInf = Int128(1) << 124;
const Cost kInfinite{kInf, 0, 0};

Cost operator+(Cost a, Cost b) { return {a.wait + b.wait, a.hold + b.hold, a.stretch + b.stretch}; }
Cost operator-(Cost a, Cost b) { return {a.wait - b.wait, a.hold - b.hold, a.stretch - b.stretch}; }
Cost operator-(Cost a) { return {-a.wait, -a.hold, -a.stretch}; }
Cost& operator+=(Cost& a, Cost b) { return a = a + b; }
Cost& operator-=(Cost& a, Cost b) { return a = a - b; }
bool positive(Cost a) { return Cost{} < a; }
bool negative(Cost a) { return a < Cost{}; }

/// Dinic's maximum flow, iterative, with two-rank capacities.
class MaxFlow {
 public:
  explicit MaxFlow(std::uint32_t n) : head_(n, kNil), level_(n), cursor_(n) {}

  void arc(std::uint32_t u, std::uint32_t v, Cost cap) {
    if (u == v || !positive(cap)) return;
    arcs_.push_back({v, head_[u], cap});
    head_[u] = std::uint32_t(arcs_.size() - 1);
    arcs_.push_back({u, head_[v], Cost{}});
    head_[v] = std::uint32_t(arcs_.size() - 1);
  }

  Cost run(std::uint32_t s, std::uint32_t t) {
    Cost flow;
    std::vector<std::uint32_t> path;  // arcs from s
    while (levels(s, t)) {
      for (std::size_t v = 0; v < head_.size(); ++v) cursor_[v] = head_[v];
      std::uint32_t u = s;
      path.clear();
      while (true) {
        if (u == t) {
          Cost push = kInfinite;
          for (std::uint32_t a : path) push = std::min(push, arcs_[a].cap);
          for (std::uint32_t a : path) {
            arcs_[a].cap -= push;
            arcs_[a ^ 1].cap += push;
          }
          flow += push;
          // Retreat to the tail of the first saturated arc.
          std::size_t keep = 0;
          while (keep < path.size() && positive(arcs_[path[keep]].cap)) ++keep;
          path.resize(keep);
          u = path.empty() ? s : arcs_[path.back()].to;
          continue;
        }
        std::uint32_t& a = cursor_[u];
        while (a != kNil && !(positive(arcs_[a].cap) && level_[arcs_[a].to] == level_[u] + 1)) a = arcs_[a].next;
        if (a != kNil) {
          path.push_back(a);
          u = arcs_[a].to;
          continue;
        }
        level_[u] = -1;  // dead end
        if (path.empty()) break;
        path.pop_back();
        u = path.empty() ? s : arcs_[path.back()].to;
        cursor_[u] = arcs_[cursor_[u]].next;
      }
    }
    return flow;
  }

  /// After run: the vertices reachable from s in the residual graph (the minimal
  /// minimum cut's source side), or those that cannot reach t (the maximal one's).
  std::vector<char> reachable_from(std::uint32_t s) const {
    std::vector<char> seen(head_.size(), 0);
    std::vector<std::uint32_t> stack{s};
    seen[s] = 1;
    while (!stack.empty()) {
      const std::uint32_t u = stack.back();
      stack.pop_back();
      for (std::uint32_t a = head_[u]; a != kNil; a = arcs_[a].next)
        if (positive(arcs_[a].cap) && !seen[arcs_[a].to]) {
          seen[arcs_[a].to] = 1;
          stack.push_back(arcs_[a].to);
        }
    }
    return seen;
  }
  std::vector<char> not_reaching(std::uint32_t t) const {
    std::vector<char> reaches(head_.size(), 0);
    std::vector<std::uint32_t> stack{t};
    reaches[t] = 1;
    while (!stack.empty()) {
      const std::uint32_t v = stack.back();
      stack.pop_back();
      // u reaches v through arc u->v with residual capacity: arc (v->u)'s twin.
      for (std::uint32_t a = head_[v]; a != kNil; a = arcs_[a].next) {
        const std::uint32_t u = arcs_[a].to;
        if (positive(arcs_[a ^ 1].cap) && !reaches[u]) {
          reaches[u] = 1;
          stack.push_back(u);
        }
      }
    }
    for (char& c : reaches) c = !c;
    return reaches;
  }

 private:
  static constexpr std::uint32_t kNil = std::numeric_limits<std::uint32_t>::max();
  struct Arc {
    std::uint32_t to, next;
    Cost cap;
  };

  bool levels(std::uint32_t s, std::uint32_t t) {
    std::fill(level_.begin(), level_.end(), -1);
    std::vector<std::uint32_t> queue{s};
    level_[s] = 0;
    for (std::size_t i = 0; i < queue.size(); ++i)
      for (std::uint32_t a = head_[queue[i]]; a != kNil; a = arcs_[a].next)
        if (positive(arcs_[a].cap) && level_[arcs_[a].to] < 0) {
          level_[arcs_[a].to] = level_[queue[i]] + 1;
          queue.push_back(arcs_[a].to);
        }
    return level_[t] >= 0;
  }

  std::vector<std::uint32_t> head_;
  std::vector<Arc> arcs_;
  std::vector<std::int64_t> level_;
  std::vector<std::uint32_t> cursor_;
};

/// The marginal costs of one term, divided by scale: moving its end alone by
/// eps * alpha, and its start alone.
struct Marginals {
  Int128 end, start;
};
Marginals marginals(const Problem& p, const Term& t, std::span<const std::int64_t> x, int eps, std::int64_t alpha) {
  const Int128 dev = Int128(x[t.end] - x[t.start]) * p.scale - t.target;  // (d - preferred) * scale
  const Int128 w = t.weight, step = Int128(eps) * alpha, sq = Int128(alpha) * alpha * p.scale;
  return {w * (2 * step * dev + sq), w * (-2 * step * dev + sq)};
}

struct Move {
  Cost cost;              // the change of the objective for one step (terms: scale^-1 times)
  std::vector<char> set;  // per variable
  bool empty = true;
};

/// The best move of a set by eps * alpha from x: the minimal (or maximal) minimum cut.
Move best_move(const Problem& p, std::span<const std::int64_t> x, int eps, std::int64_t alpha, bool maximal) {
  const std::uint32_t n = p.variables, s = n, t = n + 1;
  MaxFlow flow(n + 2);
  std::vector<Cost> unary(n);
  for (const Term& term : p.terms) {
    if (term.start == term.end || term.weight == 0) continue;
    const Marginals m = marginals(p, term, x, eps, alpha);
    // theta(in_start, in_end) = start*m.start + end*(-m.start) + (m.end + m.start)*[!start, end].
    unary[term.start].stretch += m.start;
    unary[term.end].stretch -= m.start;
    flow.arc(term.end, term.start, Cost{0, 0, m.end + m.start});
  }
  for (const Hold& h : p.holds) {  // linear: moving the end alone adds eps * alpha, the start alone removes it
    if (h.start == h.end) continue;
    unary[h.end].hold += Int128(eps) * alpha;
    unary[h.start].hold -= Int128(eps) * alpha;
  }
  for (const Hold& w : p.waits) {  // the same, a rank higher
    if (w.start == w.end) continue;
    unary[w.end].wait += Int128(eps) * alpha;
    unary[w.start].wait -= Int128(eps) * alpha;
  }
  for (const Bound& b : p.bounds) {
    if (b.a == b.b || b.c - (x[b.b] - x[b.a]) >= alpha) continue;  // room for the step: no constraint
    if (eps > 0)
      flow.arc(b.b, b.a, kInfinite);  // b up without a
    else
      flow.arc(b.a, b.b, kInfinite);  // a down without b
  }
  flow.arc(0, t, kInfinite);  // variable 0 never moves
  Cost constant;
  for (std::uint32_t v = 0; v < n; ++v) {
    if (positive(unary[v])) flow.arc(v, t, unary[v]);
    if (negative(unary[v])) {
      flow.arc(s, v, -unary[v]);
      constant += unary[v];
    }
  }
  Move m;
  m.cost = flow.run(s, t) + constant;
  m.set = maximal ? flow.not_reaching(t) : flow.reachable_from(s);
  m.set.resize(n);
  for (char c : m.set) m.empty = m.empty && !c;
  return m;
}

/// How many steps of alpha a move may take before it breaks a bound (kInf for no limit).
Int128 room(const Problem& p, std::span<const std::int64_t> x, const std::vector<char>& in, int eps,
            std::int64_t alpha) {
  Int128 r = kInf;
  for (const Bound& b : p.bounds) {
    const bool shrinks = eps > 0 ? (in[b.b] && !in[b.a]) : (in[b.a] && !in[b.b]);
    if (shrinks) r = std::min(r, (Int128(b.c) - (x[b.b] - x[b.a])) / alpha);
  }
  return r;
}

/// scale^-1 times how much each further step of alpha adds to a move's marginal cost
/// (the terms' rank: the waits' and the holds' are linear).
Int128 curvature(const Problem& p, const std::vector<char>& in, std::int64_t alpha) {
  Int128 b = 0;
  for (const Term& t : p.terms)
    if (t.start != t.end && in[t.start] != in[t.end]) b += 2 * Int128(t.weight) * alpha * alpha * p.scale;
  return b;
}

void apply(std::vector<std::int64_t>& x, const std::vector<char>& in, int eps, Int128 distance) {
  for (std::size_t v = 0; v < x.size(); ++v)
    if (in[v]) x[v] += eps * std::int64_t(distance);
}

/// Descent over moves of alpha, with exact line search, until no move of
/// alpha lowers the cost.
void descend(const Problem& p, std::vector<std::int64_t>& x, std::int64_t alpha) {
  while (true) {
    // Any lowering move is a descent; the upward one is tried first, since the solve
    // starts from the earliest feasible point.
    int eps = +1;
    Move m = best_move(p, x, eps, alpha, false);
    if (!negative(m.cost)) m = best_move(p, x, eps = -1, alpha, false);
    if (!negative(m.cost)) return;
    const Int128 limit = room(p, x, m.set, eps, alpha);
    if (m.cost.wait < 0 || (m.cost.wait == 0 && m.cost.hold < 0)) {
      // Every step lowers the waits or the holds (linear ranks), so the move goes as far
      // as the bounds let it: finite, since both are bounded below.
      apply(x, m.set, eps, limit * alpha);
      continue;
    }
    const Int128 b = curvature(p, m.set, alpha);  // > 0, since the move lowers a weighted term
    const Int128 best = (-m.cost.stretch + b - 1) / b;  // the fewest steps after which the cost stops falling
    apply(x, m.set, eps, std::min(best, limit) * alpha);
  }
}

/// The problem with every set of variables at fixed distances as one variable: `x[v]` is
/// `group[v]`'s value plus `offset[v]`. Variable 0 is still variable 0.
struct Rigid {
  Problem problem;
  std::vector<std::uint32_t> group;
  std::vector<std::int64_t> offset;
  bool contradiction = false;  // a bound inside a set does not hold

  explicit Rigid(const Problem& p) : group(p.variables), offset(p.variables, 0) {
    std::iota(group.begin(), group.end(), 0u);
    problem.variables = p.variables;
    problem.scale = p.scale;
    problem.bounds = p.bounds;
    // A set found in one round can hold two others at a distance in the next. It ends where nothing
    // more is found; a set left in two parts would cost time, not correctness, hence the limit.
    for (int round = 0; round < 32 && !contradiction && join(); ++round) {}
    for (const Term& t : p.terms) {
      const Term u{group[t.start], group[t.end], t.weight,
                   t.target - Int128(offset[t.end] - offset[t.start]) * p.scale};
      if (u.start != u.end) problem.terms.push_back(u);  // else a constant
    }
    auto holds = [&](const std::vector<Hold>& from, std::vector<Hold>& to) {
      for (const Hold& h : from)
        if (group[h.start] != group[h.end]) to.push_back({group[h.start], group[h.end]});
    };
    holds(p.holds, problem.holds);
    holds(p.waits, problem.waits);
  }

  std::vector<std::int64_t> expand(const std::vector<std::int64_t>& x) const {
    std::vector<std::int64_t> out(group.size());
    for (std::size_t v = 0; v < out.size(); ++v) out[v] = x[group[v]] + offset[v];
    return out;
  }

 private:
  /// Keeps each pair's tightest bounds, and joins the pairs they hold at one distance; false
  /// where there is none.
  bool join() {
    std::vector<Bound>& bounds = problem.bounds;
    const auto key = [](const Bound& b) {  // a pair's bounds together, each way's tightest first
      return std::tuple(std::min(b.a, b.b), std::max(b.a, b.b), b.a > b.b, b.c);
    };
    std::sort(bounds.begin(), bounds.end(), [&](const Bound& a, const Bound& b) { return key(a) < key(b); });
    std::vector<std::uint32_t> parent(problem.variables);
    std::iota(parent.begin(), parent.end(), 0u);
    std::vector<std::int64_t> above(problem.variables, 0);  // x[v] - x[parent[v]]
    const auto root = [&](std::uint32_t v) {
      std::uint32_t top = v;
      std::int64_t sum = 0;
      for (; parent[top] != top; top = parent[top]) sum += above[top];
      while (parent[v] != top && v != top) {
        const std::uint32_t next = parent[v];
        const std::int64_t rest = sum - above[v];
        parent[v] = top;
        above[v] = sum;
        v = next;
        sum = rest;
      }
      return top;
    };
    std::vector<Bound> kept;
    kept.reserve(bounds.size());
    bool joined = false;
    for (const Bound& b : bounds) {
      if (b.a == b.b) {
        contradiction = contradiction || b.c < 0;
        continue;
      }
      if (!kept.empty() && kept.back().a == b.a && kept.back().b == b.b) continue;  // a looser one
      kept.push_back(b);
      if (kept.size() < 2) continue;
      const Bound& other = kept[kept.size() - 2];
      if (other.a != b.b || other.b != b.a || other.c != -b.c) continue;
      const std::uint32_t u = root(b.a), v = root(b.b);  // x[b.b] = x[b.a] + b.c
      if (u == v) continue;  // whether it holds there is seen below
      const std::int64_t to = (u == b.a ? 0 : above[b.a]) + b.c - (v == b.b ? 0 : above[b.b]);  // x[v] - x[u]
      joined = true;
      if (u < v) {
        parent[v] = u;
        above[v] = to;
      } else {
        parent[u] = v;
        above[u] = -to;
      }
    }
    if (joined) {
      std::vector<std::uint32_t> number(problem.variables, 0);
      std::vector<std::int64_t> from(problem.variables, 0);
      std::uint32_t count = 0;
      for (std::uint32_t v = 0; v < problem.variables; ++v) {  // a set's root is its first variable
        const std::uint32_t top = root(v);
        number[v] = top == v ? count++ : number[top];
        from[v] = top == v ? 0 : above[v];
      }
      problem.variables = count;
      std::size_t at = 0;
      for (const Bound& b : kept) {
        const Bound c{number[b.a], number[b.b], b.c - (from[b.b] - from[b.a])};
        if (c.a != c.b)
          kept[at++] = c;
        else
          contradiction = contradiction || c.c < 0;
      }
      kept.resize(at);
      for (std::size_t v = 0; v < group.size(); ++v) {
        offset[v] += from[group[v]];
        group[v] = number[group[v]];
      }
    }
    bounds = std::move(kept);
    return joined;
  }
};

}  // namespace

Cost objective(const Problem& p, std::span<const std::int64_t> x) {
  Cost sum;
  for (const Hold& w : p.waits) sum.wait += x[w.end] - x[w.start];
  for (const Hold& h : p.holds) sum.hold += x[h.end] - x[h.start];
  for (const Term& t : p.terms) {
    const Int128 dev = Int128(x[t.end] - x[t.start]) * p.scale - t.target;
    sum.stretch += Int128(t.weight) * dev * dev;
  }
  return sum;
}

bool feasible(const Problem& p, std::span<const std::int64_t> x) {
  if (x[0] != 0) return false;
  for (const Bound& b : p.bounds)
    if (x[b.b] - x[b.a] > b.c) return false;
  return true;
}

std::optional<std::vector<std::int64_t>> earliest(const Problem& whole) {
  const Rigid rigid(whole);
  if (rigid.contradiction) return std::nullopt;
  const Problem& p = rigid.problem;
  // y = -x; x[b] - x[a] <= c is y[a] <= y[b] + c, an arc b -> a. Shortest paths from 0.
  const std::uint32_t n = p.variables;
  std::vector<Int128> y(n, kInf);
  y[0] = 0;
  for (std::uint32_t pass = 0;; ++pass) {
    bool changed = false;
    for (const Bound& b : p.bounds)
      if (y[b.b] != kInf && y[b.b] + b.c < y[b.a]) {
        y[b.a] = y[b.b] + b.c;
        changed = true;
      }
    if (!changed) break;
    if (pass == n) return std::nullopt;  // a negative cycle
  }
  std::vector<std::int64_t> x(n);
  for (std::uint32_t v = 0; v < n; ++v) {
    if (y[v] == kInf) return std::nullopt;  // unreachable: no earliest point
    x[v] = -std::int64_t(y[v]);
  }
  return rigid.expand(x);
}

std::vector<std::int64_t> optimize(const Problem& whole, std::vector<std::int64_t> from) {
  const Rigid rigid(whole);
  const Problem& p = rigid.problem;
  std::vector<std::int64_t> x(p.variables);
  for (std::size_t v = 0; v < from.size(); ++v) x[rigid.group[v]] = from[v] - rigid.offset[v];  // the same for each of a set
  // Phase 1: steepest descent, first over coarse moves (a scaled L-natural-convex
  // function stays one, so each scale's optimum is a good start for the next), then
  // over unit moves, after which x is an optimum (the unit criterion is exact).
  // The first scale is an eighth of the earliest point's extent, at most 2^16 frames
  // (which keeps every product within 128 bits under timing.h's limits).
  std::int64_t span = 8;
  for (std::int64_t v : x) span = std::max(span, v);
  for (std::int64_t alpha = std::min<std::int64_t>(std::int64_t(std::bit_floor(std::uint64_t(span / 8))), 1 << 16);
       alpha >= 1; alpha /= 2)
    descend(p, x, alpha);
  // Phase 2: slide down to the least optimum.
  while (true) {
    Move down = best_move(p, x, -1, 1, true);
    if (down.empty) break;
    const Int128 length = curvature(p, down.set, 1) > 0 ? 1 : room(p, x, down.set, -1, 1);
    apply(x, down.set, -1, length);
  }
  return rigid.expand(x);
}

}  // namespace palladion::eval::timing
