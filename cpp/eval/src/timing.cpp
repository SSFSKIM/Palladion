// The timing solve's build stage: the package's timing as an integer problem on the
// frame grid, its feasibility in continuous time and on the grid, and diagnostics
// that name the requirements of a conflicting cycle (timing.h).
#include "palladion/eval/timing.h"

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <string>
#include <tuple>

#include "palladion/eval/time.h"

namespace palladion::eval {

using timing::Int128;

namespace {

namespace S = palladion::schema;

constexpr std::int64_t kMinFlicks = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMaxFlicks = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kLimit = std::int64_t(1) << 48;
constexpr std::int64_t kMaxRateTerm = std::int64_t(1) << 20;
constexpr std::uint32_t kMaxIntervals = 1u << 20;
constexpr double kMaxWeight = 256.0;
constexpr double kWeightUnit = 65536.0;
constexpr Int128 kInf = Int128(1) << 124;

/// Why a difference bound exists, for naming a conflicting cycle.
enum class Why : std::uint8_t {
  IntervalMin,    // an interval lasts at least its min (or 0)
  IntervalMax,    // ... at most its max
  GroupEnd,       // a group ends at or after a child (index: the child)
  AfterStart,     // an interval's start is at or after the scene start
  CueAt,          // a cue sits at its frame (both directions)
  ConstraintLo,   // t_b - t_a >= lo
  ConstraintHi,   // t_b - t_a <= hi
};

/// x[b] - x[a] <= weight, in ticks (exact, continuous) and in frames (the grid).
struct Arc {
  std::uint32_t a, b;
  Int128 ticks;
  std::int64_t frames;
  Why why;
  std::uint32_t index;  // the interval, cue or constraint
  std::uint32_t group = 0;  // GroupEnd: the group
};

struct UnionFind {
  std::vector<std::uint32_t> parent;
  explicit UnionFind(std::uint32_t n) : parent(n) { std::iota(parent.begin(), parent.end(), 0u); }
  std::uint32_t find(std::uint32_t v) {
    while (parent[v] != v) v = parent[v] = parent[parent[v]];
    return v;
  }
  void unite(std::uint32_t a, std::uint32_t b) {
    a = find(a);
    b = find(b);
    if (a != b) parent[std::max(a, b)] = std::min(a, b);  // the smaller anchor represents
  }
};

bool unbounded(std::int64_t v) { return v == kMinFlicks || v == kMaxFlicks; }
bool in_limit(std::int64_t v) { return v >= -kLimit && v <= kLimit; }

std::string seconds(std::int64_t flicks) {
  char buf[48];
  std::snprintf(buf, sizeof buf, "%.9g s", FrameGrid::seconds(flicks));
  return buf;
}

class Solver {
 public:
  Solver(const S::ScenePackage& pkg, ir::Diagnostics& d)
      : pkg_(pkg), d_(d), grid_(pkg.frame_rate()->num(), pkg.frame_rate()->den()) {}

  std::optional<SolvedTiming> run();

 private:
  const S::Timing* timing() const { return pkg_.composition()->timing(); }
  const S::Interval& interval(std::uint32_t i) const { return *timing()->intervals()->Get(i); }
  std::uint32_t interval_count() const {
    return timing() && timing()->intervals() ? timing()->intervals()->size() : 0;
  }
  std::uint32_t start_of(std::uint32_t i) const { return 1 + 2 * i; }
  std::uint32_t end_of(std::uint32_t i) const { return 2 + 2 * i; }

  bool invalid(const std::string& what, const S::Provenance* where = nullptr) {
    ir::Diagnostic& diag = d_.add(ir::code("PACKAGE_INVALID"), "timing: " + what);
    locate(diag, where, -1);
    return false;
  }
  void locate(ir::Diagnostic& diag, const S::Provenance* where, std::int32_t node) const {
    if (where) {
      if (where->file()) diag.file = where->file()->str();
      diag.line = where->line();
    }
    const auto* nodes = pkg_.composition()->nodes();
    if (node >= 0 && nodes && std::uint32_t(node) < nodes->size()) diag.node_id = nodes->Get(node)->id();
  }

  bool check();
  std::optional<std::uint32_t> anchor(const S::TimeAnchor& a, bool bounded, const S::Constraint& c);
  void build();
  /// Per group with children, the child it holds to: a Sequential group's last; a
  /// Parallel group's with the latest preferred end, the first such in order.
  std::vector<std::int64_t> named_children() const;
  /// Sorts the arcs by what they say, not by where their tables list them, so the
  /// cycle a conflict reports, and the requirement it points at, do not depend on
  /// input order (the solution never does).
  void canonical_order();
  /// Shortest paths in y = -x from the scene start; a negative cycle as arcs, in order.
  std::optional<std::vector<Int128>> paths(bool on_grid, std::vector<std::uint32_t>& cycle) const;

  std::string name_interval(std::uint32_t i) const;
  std::string name_anchor(const S::TimeAnchor& a) const;
  std::string describe(const Arc& arc) const;
  const S::Provenance* provenance(const Arc& arc, std::int32_t& node) const;
  void report(const std::vector<std::uint32_t>& cycle, bool grid);

  const S::ScenePackage& pkg_;
  ir::Diagnostics& d_;
  FrameGrid grid_;
  std::int64_t q_ = 1, r_ = 1;  // a frame is q ticks, a Flick r ticks
  std::uint32_t anchors_ = 1;
  std::vector<std::int64_t> cue_frame_;  // per cue, when used
  std::vector<std::uint32_t> var_;       // anchor -> variable
  std::uint32_t variables_ = 0;
  std::vector<Arc> arcs_;
  timing::Problem problem_;
};

bool Solver::check() {
  const std::int64_t num = grid_.num(), den = grid_.den();
  const std::string rate = std::to_string(num) + "/" + std::to_string(den);
  if (num > kMaxRateTerm || den > kMaxRateTerm)
    return invalid("the frame rate " + rate + " has a term above 2^20; reduce the fraction");
  if (num < den || num > 1000 * den) return invalid("the frame rate " + rate + " is outside [1, 1000] fps");
  if (Int128(kFlicksPerSecond) * den % num != 0)
    return invalid("a frame at " + rate + " fps is not a whole number of Flicks (every standard rate's is)");
  const std::uint32_t n = interval_count();
  if (n > kMaxIntervals) return invalid("more than 2^20 intervals");
  if (n > 0 && timing()->root() >= n)
    return invalid("the root interval " + std::to_string(timing()->root()) + " does not exist");
  std::vector<std::int64_t> parent(n, -1);
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::Interval& iv = interval(i);
    const auto* where = iv.provenance();
    const std::string who = name_interval(i);
    if (!(unbounded(iv.min()) || in_limit(iv.min())) || iv.min() == kMaxFlicks ||
        !(unbounded(iv.max()) || in_limit(iv.max())) || iv.max() == kMinFlicks)
      return invalid(who + ": a bound beyond +-2^48 Flicks; leave it unbounded instead", where);
    if (iv.preferred() < 0 || iv.preferred() > kLimit)
      return invalid(who + ": the preferred duration is outside [0, 2^48] Flicks", where);
    if (iv.min() > iv.preferred() || iv.preferred() > iv.max())
      return invalid(who + ": the bounds do not satisfy min <= preferred <= max", where);
    // Weights are exact: 0, or a whole number of 1/65536 up to 256 (the SDK's contract).
    const double units = iv.weight() * kWeightUnit;
    if (!(units >= 0.0 && units <= kMaxWeight * kWeightUnit && units == std::floor(units)))
      return invalid(who + ": the weight is not 0 or a whole multiple of 1/65536 in (0, 256]", where);
    const auto* children = iv.children();
    if (iv.group() == S::IntervalGroup::Leaf && children && children->size() > 0)
      return invalid(who + " is a leaf with children", where);
    if (iv.group() != S::IntervalGroup::Leaf && iv.group() != S::IntervalGroup::Sequential &&
        iv.group() != S::IntervalGroup::Parallel)
      return invalid(who + ": unknown group kind", where);
    if (children)
      for (std::uint32_t c : *children) {
        if (c >= n) return invalid(who + ": child " + std::to_string(c) + " does not exist", where);
        if (parent[c] >= 0 || c == timing()->root() || c == i)
          return invalid(name_interval(c) + " has two parents, is the root's child or its own", where);
        parent[c] = i;
      }
  }
  // Each interval has at most one parent and the root none: a cycle would never reach a parentless one.
  for (std::uint32_t i = 0; i < n; ++i) {
    std::int64_t v = i;
    for (std::uint32_t steps = 0; v >= 0; ++steps, v = parent[v])
      if (steps > n) return invalid("the groups of " + name_interval(i) + " contain each other", interval(i).provenance());
  }
  if (const auto* cs = timing() ? timing()->constraints() : nullptr)
    for (const S::Constraint* c : *cs) {
      if (!c->a() || !c->b()) return invalid("a constraint lacks one of its two time anchors", c->provenance());
      if (!(unbounded(c->lo()) || in_limit(c->lo())) || c->lo() == kMaxFlicks ||
          !(unbounded(c->hi()) || in_limit(c->hi())) || c->hi() == kMinFlicks)
        return invalid("a constraint bound beyond +-2^48 Flicks; leave it unbounded instead", c->provenance());
    }
  return true;
}

std::optional<std::uint32_t> Solver::anchor(const S::TimeAnchor& a, bool bounded, const S::Constraint& c) {
  switch (a.kind()) {
    case S::TimeAnchorKind::SceneStart: return 0u;
    case S::TimeAnchorKind::IntervalStart:
    case S::TimeAnchorKind::IntervalEnd:
      if (a.index() >= interval_count()) break;
      return a.kind() == S::TimeAnchorKind::IntervalStart ? start_of(a.index()) : end_of(a.index());
    case S::TimeAnchorKind::Cue: {
      const auto* cues = pkg_.composition()->cues();
      if (!cues || a.index() >= cues->size()) break;
      const std::int64_t t = cues->Get(a.index())->time();
      if (bounded && !in_limit(t)) {
        invalid("cue '" + (cues->Get(a.index())->name() ? cues->Get(a.index())->name()->str() : "") +
                    "' is beyond +-2^48 Flicks and a bounded constraint reads it",
                c.provenance());
        return std::nullopt;
      }
      return 1 + 2 * interval_count() + a.index();
    }
    default: break;
  }
  invalid("a constraint names a time anchor that does not exist", c.provenance());
  return std::nullopt;
}

void Solver::build() {
  const std::uint32_t n = interval_count();
  const std::uint32_t cues = pkg_.composition()->cues() ? pkg_.composition()->cues()->size() : 0;
  anchors_ = 1 + 2 * n + cues;
  const std::int64_t num = grid_.num(), den = grid_.den();
  const std::int64_t g = std::gcd(kFlicksPerSecond * den, num);
  q_ = kFlicksPerSecond * den / g;
  r_ = num / g;

  // Which cues a bounded constraint reads: only those become variables.
  std::vector<char> cue_used(cues, 0);
  struct Ends {
    std::uint32_t a, b;
  };
  std::vector<std::optional<Ends>> ends;
  if (const auto* cs = timing()->constraints())
    for (const S::Constraint* c : *cs) {
      const bool bounded = c->lo() != kMinFlicks || c->hi() != kMaxFlicks;
      const auto a = anchor(*c->a(), bounded, *c), b = anchor(*c->b(), bounded, *c);
      ends.push_back(a && b ? std::optional<Ends>(Ends{*a, *b}) : std::nullopt);
      for (const S::TimeAnchor* t : {c->a(), c->b()})
        if (bounded && a && b && t->kind() == S::TimeAnchorKind::Cue) cue_used[t->index()] = 1;
    }

  // Anchors the structure makes equal share one variable.
  UnionFind uf(anchors_);
  if (n > 0) uf.unite(0, start_of(timing()->root()));
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::Interval& iv = interval(i);
    const auto* ch = iv.children();
    if (!ch) continue;
    if (iv.group() == S::IntervalGroup::Sequential) {
      std::uint32_t at = start_of(i);
      for (std::uint32_t c : *ch) {
        uf.unite(at, start_of(c));
        at = end_of(c);
      }
    } else if (iv.group() == S::IntervalGroup::Parallel) {
      for (std::uint32_t c : *ch) uf.unite(start_of(i), start_of(c));
    }
  }
  var_.assign(anchors_, 0);
  std::vector<std::int64_t> number(anchors_, -1);
  variables_ = 0;
  for (std::uint32_t a = 0; a < anchors_; ++a) {
    if (a > 2 * n && !cue_used[a - 1 - 2 * n]) continue;  // an unused cue
    const std::uint32_t root = uf.find(a);
    if (number[root] < 0) number[root] = variables_++;
    var_[a] = std::uint32_t(number[root]);
  }

  auto add = [&](std::uint32_t a, std::uint32_t b, Int128 ticks, std::int64_t frames, Why why, std::uint32_t index,
                 std::uint32_t group = 0) { arcs_.push_back({var_[a], var_[b], ticks, frames, why, index, group}); };
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::Interval& iv = interval(i);
    const std::int64_t lo = std::max<std::int64_t>(iv.min(), 0);
    // Hard like every bound: exact in continuous time, rounded inward on the grid.
    add(end_of(i), start_of(i), -Int128(lo) * r_, -grid_.frames_ceil(lo), Why::IntervalMin, i);
    if (iv.max() != kMaxFlicks)
      add(start_of(i), end_of(i), Int128(iv.max()) * r_, grid_.frames_floor(iv.max()), Why::IntervalMax, i);
    add(start_of(i), 0, 0, 0, Why::AfterStart, i);
    const auto* ch = iv.children();
    if (iv.group() == S::IntervalGroup::Parallel && ch)
      for (std::uint32_t c : *ch) add(end_of(i), end_of(c), 0, 0, Why::GroupEnd, c, i);
    if (iv.group() == S::IntervalGroup::Sequential && ch && ch->size())
      add(end_of(i), end_of(ch->Get(ch->size() - 1)), 0, 0, Why::GroupEnd, ch->Get(ch->size() - 1), i);
  }
  if (const auto* cs = timing()->constraints())
    for (std::uint32_t k = 0; k < cs->size(); ++k) {
      if (!ends[k]) continue;
      const S::Constraint& c = *cs->Get(k);
      const auto [a, b] = *ends[k];
      if (c.lo() != kMinFlicks) add(b, a, -Int128(c.lo()) * r_, -grid_.frames_ceil(c.lo()), Why::ConstraintLo, k);
      if (c.hi() != kMaxFlicks) add(a, b, Int128(c.hi()) * r_, grid_.frames_floor(c.hi()), Why::ConstraintHi, k);
    }
  cue_frame_.assign(cues, 0);
  for (std::uint32_t j = 0; j < cues; ++j) {
    if (!cue_used[j]) continue;
    const std::int64_t f = grid_.nearest_frame(pkg_.composition()->cues()->Get(j)->time());
    cue_frame_[j] = f;
    const std::uint32_t at = 1 + 2 * n + j;
    add(0, at, Int128(f) * q_, f, Why::CueAt, j);
    add(at, 0, -Int128(f) * q_, -f, Why::CueAt, j);
  }

  problem_.variables = variables_;
  problem_.scale = q_;
  for (const Arc& arc : arcs_) problem_.bounds.push_back({arc.a, arc.b, arc.frames});
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::Interval& iv = interval(i);
    const auto w = std::int64_t(iv.weight() * kWeightUnit);  // exact: check() admits only whole units
    if (w == 0 || var_[start_of(i)] == var_[end_of(i)]) continue;
    problem_.terms.push_back({var_[start_of(i)], var_[end_of(i)], w, Int128(iv.preferred()) * r_});
  }
  // A group with children holds from its named child's end. An empty group (its
  // children absent or empty, alike) is a wait, measured below, and no hold.
  const std::vector<std::int64_t> named = named_children();
  // An empty group is also a wait, from the end of the content before it: the item
  // its branch follows in the nearest Sequential ancestor in which it has a previous
  // sibling, down that item's named children; or, with none, the start it shares with
  // its ancestors. A group before the wait that holds into it does not shorten it.
  // `before` is, per interval, the item its start follows that way (-1 for none),
  // parents first; `content` the leaf or empty group down an interval's named children.
  std::vector<std::int64_t> before(n, -1);
  std::vector<std::uint32_t> content(n), order;
  std::vector<char> child(n, 0);
  for (std::uint32_t i = 0; i < n; ++i)
    if (const auto* ch = interval(i).children())
      for (std::uint32_t c : *ch) child[c] = 1;
  for (std::uint32_t i = 0; i < n; ++i)
    if (!child[i]) order.push_back(i);
  for (std::size_t k = 0; k < order.size(); ++k) {  // parents before children
    const S::Interval& iv = interval(order[k]);
    const auto* ch = iv.children();
    for (std::uint32_t j = 0; ch && j < ch->size(); ++j) {
      const std::uint32_t c = ch->Get(j);
      before[c] = iv.group() == S::IntervalGroup::Sequential && j > 0 ? std::int64_t(ch->Get(j - 1)) : before[order[k]];
      order.push_back(c);
    }
  }
  for (auto it = order.rbegin(); it != order.rend(); ++it)  // children before parents
    content[*it] = named[*it] >= 0 ? content[std::uint32_t(named[*it])] : *it;
  for (std::uint32_t i = 0; i < n; ++i) {
    if (interval(i).group() == S::IntervalGroup::Leaf) continue;
    if (named[i] >= 0) {
      const std::uint32_t from = var_[end_of(std::uint32_t(named[i]))];
      if (from != var_[end_of(i)]) problem_.holds.push_back({from, var_[end_of(i)]});
      continue;
    }
    const std::uint32_t at = before[i] >= 0 ? end_of(content[std::uint32_t(before[i])]) : start_of(i);
    if (var_[at] != var_[end_of(i)]) problem_.waits.push_back({var_[at], var_[end_of(i)]});
  }
}

std::vector<std::int64_t> Solver::named_children() const {
  const std::uint32_t n = interval_count();
  // Preferred lengths, children before parents (check() made the groups a forest).
  std::vector<std::int64_t> parent(n, -1);
  for (std::uint32_t i = 0; i < n; ++i)
    if (const auto* ch = interval(i).children())
      for (std::uint32_t c : *ch) parent[c] = i;
  std::vector<std::uint32_t> order, stack;
  for (std::uint32_t i = 0; i < n; ++i)
    if (parent[i] < 0) stack.push_back(i);
  while (!stack.empty()) {  // parents first; reversed below
    const std::uint32_t i = stack.back();
    stack.pop_back();
    order.push_back(i);
    if (const auto* ch = interval(i).children())
      for (std::uint32_t c : *ch) stack.push_back(c);
  }
  std::vector<Int128> length(n, 0);
  std::vector<std::int64_t> named(n, -1);
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    const S::Interval& iv = interval(*it);
    const auto* ch = iv.children();
    if (iv.group() == S::IntervalGroup::Leaf || !ch || ch->size() == 0) {
      length[*it] = iv.preferred();
      continue;
    }
    if (iv.group() == S::IntervalGroup::Sequential) {
      for (std::uint32_t c : *ch) length[*it] += length[c];
      named[*it] = ch->Get(ch->size() - 1);
    } else {
      std::int64_t best = -1;
      for (std::uint32_t c : *ch)
        if (best < 0 || length[c] > length[std::uint32_t(best)]) best = c;
      named[*it] = best;
      length[*it] = length[std::uint32_t(best)];
    }
  }
  return named;
}

void Solver::canonical_order() {
  auto text = [](const flatbuffers::String* s) { return s ? s->str() : std::string(); };
  auto where = [&](const S::Provenance* p) {
    return std::make_pair(p ? text(p->file()) : std::string(), p ? p->line() : 0u);
  };
  auto ranks = [](std::size_t n, auto less) {  // rank of each element in the sorted order
    std::vector<std::uint32_t> order(n), rank(n);
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), less);
    for (std::uint32_t k = 0; k < n; ++k) rank[order[k]] = k;
    return rank;
  };
  const std::uint32_t n = interval_count();
  const auto* nodes = pkg_.composition()->nodes();
  auto interval_key = [&](std::uint32_t i) {
    const S::Interval& iv = interval(i);
    const std::uint64_t node =
        iv.node() >= 0 && nodes && std::uint32_t(iv.node()) < nodes->size() ? nodes->Get(iv.node())->id() : 0;
    return std::make_tuple(where(iv.provenance()), text(iv.label()), iv.min(), iv.preferred(), iv.max(),
                           iv.weight(), int(iv.group()), iv.children() ? iv.children()->size() : 0u, node);
  };
  const std::vector<std::uint32_t> interval_rank =
      ranks(n, [&](std::uint32_t a, std::uint32_t b) { return interval_key(a) < interval_key(b); });
  const auto* cues = pkg_.composition()->cues();
  const std::uint32_t cue_count = cues ? cues->size() : 0;
  auto cue_key = [&](std::uint32_t j) { return std::make_pair(text(cues->Get(j)->name()), cues->Get(j)->time()); };
  const std::vector<std::uint32_t> cue_rank =
      ranks(cue_count, [&](std::uint32_t a, std::uint32_t b) { return cue_key(a) < cue_key(b); });
  auto anchor_key = [&](const S::TimeAnchor& a) {
    const bool interval_kind =
        a.kind() == S::TimeAnchorKind::IntervalStart || a.kind() == S::TimeAnchorKind::IntervalEnd;
    const std::uint32_t r = interval_kind && a.index() < n                       ? interval_rank[a.index()]
                            : a.kind() == S::TimeAnchorKind::Cue && a.index() < cue_count ? cue_rank[a.index()]
                                                                                           : 0u;
    return std::make_pair(int(a.kind()), r);
  };
  const auto* cs = timing()->constraints();
  const std::uint32_t constraint_count = cs ? cs->size() : 0;
  auto constraint_key = [&](std::uint32_t k) {
    const S::Constraint& c = *cs->Get(k);
    return std::make_tuple(where(c.provenance()), text(c.label()), c.lo(), c.hi(), anchor_key(*c.a()),
                           anchor_key(*c.b()));
  };
  const std::vector<std::uint32_t> constraint_rank =
      ranks(constraint_count, [&](std::uint32_t a, std::uint32_t b) { return constraint_key(a) < constraint_key(b); });
  auto arc_key = [&](const Arc& arc) {
    std::uint32_t first = 0, second = 0;
    switch (arc.why) {
      case Why::ConstraintLo:
      case Why::ConstraintHi: first = constraint_rank[arc.index]; break;
      case Why::CueAt: first = cue_rank[arc.index]; second = arc.a == 0 ? 0u : 1u; break;  // from, to the start
      case Why::GroupEnd: first = interval_rank[arc.group]; second = interval_rank[arc.index]; break;
      default: first = interval_rank[arc.index]; break;
    }
    return std::make_tuple(int(arc.why), first, second);
  };
  std::stable_sort(arcs_.begin(), arcs_.end(), [&](const Arc& a, const Arc& b) { return arc_key(a) < arc_key(b); });
}

std::optional<std::vector<Int128>> Solver::paths(bool on_grid, std::vector<std::uint32_t>& cycle) const {
  // y = -x: x[b] - x[a] <= w is y[a] <= y[b] + w, an arc b -> a.
  const std::uint32_t n = variables_;
  std::vector<Int128> y(n, kInf);
  std::vector<std::uint32_t> pred(n, 0);
  y[0] = 0;
  std::int64_t last = -1;
  for (std::uint32_t pass = 0; pass <= n; ++pass) {
    last = -1;
    for (std::uint32_t k = 0; k < arcs_.size(); ++k) {
      const Arc& arc = arcs_[k];
      const Int128 w = on_grid ? Int128(arc.frames) : arc.ticks;
      if (y[arc.b] != kInf && y[arc.b] + w < y[arc.a]) {
        y[arc.a] = y[arc.b] + w;
        pred[arc.a] = k;
        last = arc.a;
      }
    }
    if (last < 0) return y;
  }
  // Still relaxing after n passes: walk back n steps into the cycle, then around it.
  std::uint32_t v = std::uint32_t(last);
  for (std::uint32_t i = 0; i < n; ++i) v = arcs_[pred[v]].b;
  const std::uint32_t start = v;
  do {
    cycle.push_back(pred[v]);
    v = arcs_[pred[v]].b;
  } while (v != start);
  std::reverse(cycle.begin(), cycle.end());  // in the direction the requirements chain
  return std::nullopt;
}

std::string where_text(const S::Provenance* p) {
  return p && p->file() ? " (" + p->file()->str() + ":" + std::to_string(p->line()) + ")" : "";
}

std::string Solver::name_interval(std::uint32_t i) const {
  // What the author wrote (label, line, node), never a table index, so the text
  // does not depend on input order.
  const S::Interval& iv = interval(i);
  const std::string at = where_text(iv.provenance());
  if (iv.label() && iv.label()->size()) return "interval '" + iv.label()->str() + "'" + at;
  if (!at.empty()) return "the interval" + at;
  const auto* nodes = pkg_.composition()->nodes();
  if (iv.node() >= 0 && nodes && std::uint32_t(iv.node()) < nodes->size()) {
    char id[32];
    std::snprintf(id, sizeof id, "%016" PRIx64, nodes->Get(iv.node())->id());
    return std::string("the interval of node ") + id;
  }
  return "an unlabelled interval";
}

std::string Solver::name_anchor(const S::TimeAnchor& a) const {
  switch (a.kind()) {
    case S::TimeAnchorKind::SceneStart: return "the scene start";
    case S::TimeAnchorKind::IntervalStart: return "the start of " + name_interval(a.index());
    case S::TimeAnchorKind::IntervalEnd: return "the end of " + name_interval(a.index());
    case S::TimeAnchorKind::Cue: {
      const auto* c = pkg_.composition()->cues()->Get(a.index());
      return "cue '" + (c->name() ? c->name()->str() : "") + "'";
    }
    default: return "?";
  }
}

std::string Solver::describe(const Arc& arc) const {
  switch (arc.why) {
    case Why::IntervalMin: {
      const S::Interval& iv = interval(arc.index);
      return iv.min() > 0 ? name_interval(arc.index) + " lasts at least " + seconds(iv.min())
                          : name_interval(arc.index) + " ends no earlier than it starts";
    }
    case Why::IntervalMax: return name_interval(arc.index) + " lasts at most " + seconds(interval(arc.index).max());
    case Why::GroupEnd:
      return (interval(arc.group).group() == S::IntervalGroup::Parallel ? "parallel group " : "sequential group ") +
             name_interval(arc.group) + " ends no earlier than its child " + name_interval(arc.index);
    case Why::AfterStart: return name_interval(arc.index) + " starts at or after the scene start";
    case Why::CueAt: {
      const auto* c = pkg_.composition()->cues()->Get(arc.index);
      return "cue '" + (c->name() ? c->name()->str() : "") + "' is at frame " + std::to_string(cue_frame_[arc.index]) +
             " (" + seconds(c->time()) + ", to the nearest frame)";
    }
    case Why::ConstraintLo:
    case Why::ConstraintHi: {
      const S::Constraint& c = *timing()->constraints()->Get(arc.index);
      std::string s = (c.label() && c.label()->size() ? "constraint '" + c.label()->str() + "'" : "the constraint") +
                      where_text(c.provenance());
      s += ": " + name_anchor(*c.b()) + " minus " + name_anchor(*c.a());
      s += arc.why == Why::ConstraintLo ? " is at least " + seconds(c.lo()) : " is at most " + seconds(c.hi());
      return s;
    }
  }
  return "?";
}

const S::Provenance* Solver::provenance(const Arc& arc, std::int32_t& node) const {
  node = -1;
  switch (arc.why) {
    case Why::ConstraintLo:
    case Why::ConstraintHi: return timing()->constraints()->Get(arc.index)->provenance();
    case Why::CueAt: return nullptr;
    default: {
      const S::Interval& iv = interval(arc.why == Why::GroupEnd ? arc.group : arc.index);
      node = iv.node();
      return iv.provenance();
    }
  }
}

void Solver::report(const std::vector<std::uint32_t>& cycle, bool grid) {
  // Point at a constraint of the cycle if it has one (on the grid, a rounded one).
  auto rounded = [&](const Arc& arc) { return Int128(arc.frames) * q_ != arc.ticks; };
  std::int64_t at = -1;
  for (int pass = 0; pass < 2 && at < 0; ++pass)
    for (std::uint32_t k : cycle) {
      const Arc& arc = arcs_[k];
      const bool constraint = arc.why == Why::ConstraintLo || arc.why == Why::ConstraintHi;
      if ((!grid || rounded(arc)) && (constraint || pass == 1)) {
        at = k;
        break;
      }
    }
  if (at < 0) at = cycle.front();
  std::string message;
  if (grid) {
    char rate[64];
    std::snprintf(rate, sizeof rate, "%" PRId64 "/%" PRId64, grid_.num(), grid_.den());
    message = std::string("on the frame grid of ") + rate +
              " fps these requirements cannot all hold, though they can in continuous time, because a hard "
              "bound rounds inward to whole frames:";
  } else {
    message = "these timing requirements contradict each other:";
  }
  for (std::uint32_t k : cycle) {
    message += "\n  - " + describe(arcs_[k]);
    if (grid && rounded(arcs_[k])) message += " [not a whole number of frames]";
  }
  ir::Diagnostic& diag = d_.add(grid ? ir::code("GRID_INFEASIBLE") : ir::code("TIMING_CONFLICT"), message);
  std::int32_t node = -1;
  const S::Provenance* where = provenance(arcs_[at], node);
  locate(diag, where, node);
}

std::optional<SolvedTiming> Solver::run() {
  if (!pkg_.composition()) return SolvedTiming{};
  if (!check()) return std::nullopt;
  const std::uint32_t n = interval_count();
  if (n == 0 && !(timing() && timing()->constraints() && timing()->constraints()->size()))
    return SolvedTiming{};  // nothing to place, and nothing relating the cues
  const std::size_t before = d_.items().size();
  build();
  if (d_.items().size() != before) return std::nullopt;

  // A placement on the grid is one in continuous time too, since every bound rounds inward. Only
  // where there is none are the requirements put in order and a cycle of them looked for.
  std::optional<std::vector<std::int64_t>> earliest = timing::earliest(problem_);
  if (!earliest) {
    canonical_order();
    std::vector<std::uint32_t> cycle;
    const bool on_grid = paths(false, cycle).has_value();
    if (on_grid && paths(true, cycle)) {
      invalid("internal: no placement was found, and no requirements that contradict each other");
      return std::nullopt;
    }
    report(cycle, on_grid);
    return std::nullopt;
  }
  const std::vector<std::int64_t> x = timing::optimize(problem_, std::move(*earliest));
  const std::int64_t last = grid_.frames_floor(kLimit);
  for (std::int64_t v : x)
    if (v > last) {
      invalid("the solved timeline reaches beyond 2^48 Flicks (about 4.6 days)");
      return std::nullopt;
    }

  SolvedTiming out;
  out.intervals.reserve(n);
  for (std::uint32_t i = 0; i < n; ++i) out.intervals.emplace_back(x[var_[start_of(i)]], x[var_[end_of(i)]]);
  out.duration = n > 0 ? out.intervals[timing()->root()].end() : 0;
  return out;
}

}  // namespace

std::optional<SolvedTiming> solve_timing(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) {
  return Solver(package, diagnostics).run();
}

std::vector<schema::SolvedInterval> timeline_items(const schema::ScenePackage& package) {
  std::vector<schema::SolvedInterval> out;
  const auto* timing = package.composition() ? package.composition()->timing() : nullptr;
  const auto* all = timing ? timing->intervals() : nullptr;
  const auto* at = package.baked() ? package.baked()->solved() : nullptr;
  if (!all || !at || all->size() != at->size()) return out;
  std::vector<std::uint32_t> open{timing->root()};
  while (!open.empty()) {
    const std::uint32_t i = open.back();
    open.pop_back();
    if (i >= all->size()) continue;
    const auto* children = all->Get(i)->children();
    if (all->Get(i)->group() == S::IntervalGroup::Sequential && children && children->size())
      open.insert(open.end(), std::make_reverse_iterator(children->end()), std::make_reverse_iterator(children->begin()));
    else if (at->Get(i)->end() > at->Get(i)->start())
      out.push_back(*at->Get(i));
  }
  return out;
}

}  // namespace palladion::eval
