// Time of its own for a node and all below it (package.fbs Node.shown_frame and Node.own_time): a package's domains, where
// each stands in an evaluated scene, and what a domain sees of the scene outside it.
//
// An evaluated scene is the scene as the nodes of one domain see it at one instant of that domain's time (EvaluatedScene
// `domain`, `time`): for a frame the scene's own domain, 0. That domain and those around it stand at that instant, and
// every other domain at the time that the two expressions of it, and of those between, carry the instant to
// (DomainState). A step of evaluation runs at its own node's time and takes that domain's reads (Impl::seen_by).
//
// Most of what a node reads lies in its own domain, or is the same at all times: then the value is there in the scene
// already. Any other read is of the scene as the reader's domain sees it, at that domain's time: another evaluated scene,
// a *view* (DomainViews), in which only the steps that the read waits for run. A view is of the outermost domain from which
// the read looks the same, so nodes of different domains that stand at one time share it. Where that domain and time are
// the scene's own, as for a drawing on twos on every other frame, the scene serves and no view is made.
//
// What a clip takes once (captures.h) is taken in its node's own domain at the clip's instant, whatever shows the clip:
// one value for each clip, as without domains. A computation of one can need another at any earlier or later instant,
// across domains, so they are made one at a time (Impl::own_memos) and one that needs itself is found then.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"
#include "scene_impl.h"

namespace palladion::eval {

/// The domains of a composition by its nodes alone; empty where no node has time of its own.
struct TimeDomains {
  std::vector<std::int32_t> node;     // that opens it; -1 of the scene, [0]
  std::vector<std::uint32_t> parent;  // the domain around it, an earlier one
  std::vector<std::uint32_t> of;      // per node, its domain
  bool empty() const { return node.empty(); }
  /// Whether `d` is `of_which` or a domain around it.
  bool holds(std::uint32_t d, std::uint32_t of_which) const {
    while (of_which > d) of_which = parent[of_which];
    return of_which == d;
  }
  static TimeDomains of_composition(const schema::Composition& comp);
  /// Appends the expressions that say at which time node `node` is, by the domains that hold it (none of them for a node of
  /// the scene's own).
  void add_times(const schema::Composition& comp, std::uint32_t node, std::vector<std::uint32_t>& outputs) const;
  /// The same of an evaluator's domains; true without any.
  static bool holds(const SceneEvaluator::Impl& e, std::uint32_t d, std::uint32_t of_which) {
    while (of_which > d) of_which = e.domains[of_which].parent;
    return of_which == d;
  }
};

/// The views of one evaluated scene, made as they are asked for and kept while it stands at its instant.
class DomainViews {
 public:
  explicit DomainViews(const SceneEvaluator::Impl& e) : e_(e) {}
  DomainViews(const DomainViews&) = delete;
  DomainViews& operator=(const DomainViews&) = delete;
  /// The scene as domain `d` sees it at `at`, with the steps at `positions` (of the read graph's order), and all they wait
  /// for, run. It stays where it is until `clear`.
  EvaluatedScene& scene(std::uint32_t d, const DomainState& at, std::span<const std::uint32_t> positions = {});
  /// Read `r` in it.
  double read(std::uint32_t d, const DomainState& at, std::uint32_t r);
  void clear();  // their scenes back to the evaluator's
  /// Where it is there: whether a read that says a domain's time has its value yet (step_bake.cpp). A time said by one that
  /// has none is not known.
  std::function<bool(std::uint32_t d, const DomainState& at, std::uint32_t r)> has;
  double told = 1;  // EvaluatedScene::told of all of them

 private:
  struct View {
    std::uint32_t domain = 0;
    DomainState at;
    std::unique_ptr<EvaluatedScene> scene;
    std::vector<char> done;  // per position of the read graph's order: whether it has run, or is running
    std::vector<std::uint32_t> met;  // per position, the last request of the scene that came by it
    std::uint32_t asked = 0;         // how many there were
    std::vector<std::uint32_t> touched;
  };
  const SceneEvaluator::Impl& e_;
  std::vector<std::unique_ptr<View>> views_;
};

/// The stretch of its own time that a domain shows over a stretch of the scene's: every instant of the one lies in the
/// other. All time where it isn't known.
struct TimeSpan {
  std::int64_t first = std::numeric_limits<std::int64_t>::min(), last = std::numeric_limits<std::int64_t>::max();
  bool all() const {
    return first == std::numeric_limits<std::int64_t>::min() && last == std::numeric_limits<std::int64_t>::max();
  }
  bool point() const { return first == last; }
};

/// Whether what node `source` and all below it draw, and where it lies in `above` (a node over it, or -1), can't differ from
/// one time to another.
bool same_at_all_times(const SceneEvaluator::Impl& e, std::uint32_t source, std::int32_t above);

/// Refuses time of its own that cannot be meant: expressions of another number of outputs than one, a read of what the
/// time itself decides (EXPR_READ_CYCLE), and a use from outside that is not drawn yet (OWN_TIME_UNSUPPORTED). `order`:
/// the composition's read graph.
bool check_own_times(const schema::ScenePackage& package, const Graph& graph, const ReadGraph& order,
                     ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
