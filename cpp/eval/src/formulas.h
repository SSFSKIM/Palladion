// The formulas of a scene, evaluated many instants at a time (cpp/eval, internal).
//
// A formula step is a step whose values are expressions of time and of properties read from other nodes
// alone: a property with no track whose base value is an expression, and an ExprPath's points. A film
// whose shapes are formulas of its clock runs thousands of them a frame, each through the interpreter
// (expr_program.h), over inputs that are nearly all the same clock. Formulas writes them out as flat
// programs over lanes (formula_program.h), a program for the formulas that read the same inputs and are
// needed at the same times; a FormulaTable holds one worker's values of them at up to kLanes instants.
//
// What an instant's value is does not depend on how it was asked: a table gives run_step the bits the
// interpreter gives, whichever instants were evaluated beside it, and a step it does not hold is run as
// ever. So `expect` is a hint: a caller that will ask for some instants next says so, and one that says
// nothing pays for nothing.
//
// A step runs at its node's time (own_time.h), so each domain has instants of its own: every `t` below is one of the
// step's domain. A formula is taken here where all it reads lies in its own domain or in the scene's, both seen at that
// same instant; one that reads a node of a third domain, or something of the scene's that takes anything of a node with
// time of its own, is the interpreter's.
#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

#include "formula_program.h"
#include "scene_impl.h"

namespace palladion::eval {

/// The formula steps of a package. Immutable but for each group's program, made at its first use; shared
/// by every worker's table.
class Formulas {
 public:
  /// `part`: per step of `e.order`, 0 for one that never varies (its value is `base`'s), else a label:
  /// steps of one label are needed at the same times, and only they share a program. `base`: every
  /// node evaluated at some instant (the resident scene's), which outlives this.
  Formulas(const SceneEvaluator::Impl& e, std::span<const EvaluatedNode> base, std::span<const std::uint64_t> part);

  bool empty() const { return groups_.empty(); }
  /// Counts, once every group's program is made (measurement: it makes them).
  struct Counts {
    std::size_t groups = 0, formulas = 0, ops = 0, runs = 0, bytes = 0, refused = 0, nodes = 0;
  };
  Counts counts() const;

 private:
  friend class FormulaTable;
  static constexpr std::uint32_t kNone = 0xffffffffu;
  /// Instants asked alone that the interpreter answers before a program is written down for the next:
  /// about what writing it costs, so a preview or a seek pays for none of it, and a caller that goes on
  /// asking one instant at a time pays at most twice.
  static constexpr std::uint32_t kAlone = 8;

  struct Group {
    std::uint32_t domain = 0;
    std::vector<std::uint32_t> steps;    // its formulas, in the order of evaluation
    std::vector<std::uint32_t> prelude;  // into prelude_steps_: the steps its inputs are read from, dependencies first
    std::vector<std::uint32_t> inputs;   // the reads it takes as inputs; input 0 is time, input k + 1 inputs[k]
    mutable std::once_flag once;
    mutable std::atomic<std::uint32_t> alone{0};  // instants asked alone of it before it was made
    mutable std::atomic<bool> made{false};
    mutable FormulaProgram program;
    mutable std::vector<std::uint32_t> formula;  // per step, its formula in `program`, or kNone (refused: too long)
  };
  struct Place {
    std::uint32_t group = kNone, at = 0;
  };
  const Program* program_of(std::uint32_t step) const;
  void make(const Group& g) const;
  struct Resolve;

  const SceneEvaluator::Impl& e_;
  std::span<const EvaluatedNode> base_;
  std::vector<std::uint64_t> part_;
  std::vector<std::uint32_t> source_;  // per read: the step that gives the property it reads, or kNone
  std::vector<char> wired_;            // per step: a formula whose value a reader takes from its program
  std::vector<Place> place_;           // per step
  std::vector<std::unique_ptr<Group>> groups_;
  std::vector<std::uint32_t> in_domain_;  // per domain, its groups
  std::vector<std::uint32_t> prelude_steps_;  // the steps some group's inputs are read from, ascending
  std::vector<std::int32_t> prelude_place_;  // per node: its place among prelude_nodes_, or -1
  std::vector<std::uint32_t> prelude_nodes_;
};

/// One worker's values of a scene's formulas at the instants it works on.
class FormulaTable {
 public:
  FormulaTable() = default;

  /// Uses `f` (null: none) from here on.
  void use(std::shared_ptr<const Formulas> f);
  bool used() const { return f_ != nullptr; }
  /// The instants of domain `d` asked next, in the order they will be. What the table holds stays while it is of use.
  void expect(std::uint32_t d, std::span<const std::int64_t> times);
  /// Whether a node of domain `d` has a formula here.
  bool of(std::uint32_t d) const { return f_ && f_->in_domain_[d] != 0; }

  /// Step `s`'s value at `t`, a property's components written to `out`; false where the table does not
  /// give it: no formula, or one of the first instants asked alone of a program nobody made (kAlone).
  bool property(std::uint32_t s, std::int64_t t, Vec4& out);
  /// The same for a path's points, or null: the path (the table's: a holder keeps it as it is) and its box.
  const std::shared_ptr<EvaluatedPath>* path(std::uint32_t s, std::int64_t t, Bounds& box);
  /// Whether path() gives step `s` at `t`.
  bool holds_path(std::uint32_t s, std::int64_t t);

  std::size_t bytes() const;

 private:
  static constexpr std::size_t kLanes = lanes::kLanes;
  struct Values {  // of one group
    std::uint64_t window = 0;  // the window they are of
    std::uint64_t left = 0;    // the window whose instant was left to the interpreter
    std::uint32_t turn = 0;    // of its domain's windows
    std::vector<std::uint32_t> at;  // per formula: its rows in `rows` (a path's box)
    Rows rows;
    std::vector<std::shared_ptr<EvaluatedPath>> paths;  // kLanes a formula
  };
  struct Window {  // of one domain
    std::vector<std::int64_t> expected;
    std::vector<std::int64_t> at;  // up to kLanes instants
    std::uint64_t id = 0;          // no two of a table's are one
    std::uint32_t turn = 0;        // how many the domain has had
    std::uint32_t lane = 0;        // of the instant asked last
    std::size_t lanes() const { return at.size() > 1 ? kLanes : 1; }
  };
  struct Found {
    Values* values;
    const Window* window;
    std::uint32_t formula;
  };
  bool find(std::uint32_t s, std::int64_t t, Found& out);
  void place_window(std::uint32_t d, std::int64_t t);
  /// Where the path of a formula at a lane is kept. An instant alone takes two in turn: the scene still
  /// holds the last one's when the next is written.
  static std::size_t path_at(const Window& w, std::uint32_t formula, std::size_t lane) {
    return std::size_t(formula) * kLanes + (w.at.size() > 1 ? lane : w.turn & 1);
  }
  void evaluate(const Formulas::Group& g, const Window& w, Values& v);

  std::shared_ptr<const Formulas> f_;
  std::vector<Window> windows_;       // per domain
  std::uint64_t last_ = 0;            // window id given
  std::vector<Values> values_;        // per group
  Rows scratch_;
  std::vector<double> inputs_;
  std::vector<double> nowhere_;       // where a lane no instant fills goes
  // The inputs' own scenes: the nodes of the prelude steps, at each lane's instant, as the domain asking sees them.
  struct Prelude {
    EvaluatedScene scene;
    std::unique_ptr<StepScene> view;
    std::uint64_t window = 0;
    std::vector<std::uint64_t> ran;   // per step of prelude_steps_: the window it last ran in
  };
  std::vector<std::unique_ptr<Prelude>> preludes_;  // per lane
};

}  // namespace palladion::eval
