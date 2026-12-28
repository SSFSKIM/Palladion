// engine.rows: the values of every row of a table at the steps of a frame's shutter, worked out on the GPU (eval/tables.h
// says what they are; package.fbs Copies who asks). A Data-stage node of its own. A cross-lane contract: its terms enter the
// kind's hash.
//
//   One parameter, a value: `rows`, RowWork::hash, all that decides the result. No input port, no ids.
//   Output, form rows.v1, 32-bit words, in layout_of's places: where copies are to be placed, for each step a matrix of 3
//   rows of 4 for every row of the table (from the copied thing's space to the Copies', counted from Placing::origin), then
//   for each step a word a row, which child it is, kNoCopy for none; else the values that were asked for, one after another,
//   each step after step and row after row.
//
// Passes: `rows.mix` brings what is stored to each step's moment, `rows.formula.N` works formulas out, those that read
// others after them, by one kernel for each structure in the package (expr's rows.h), `rows.place` puts the result together.
// Every one is one line of workgroups that the time rule may cut anywhere.
//
// The samples and constants are residents, 32-bit floats less a place's origin: requests() names a frame's, and the frame's
// one resident set holds them (loop/residency.h).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/tables.h"
#include "palladion/graph/registry.h"
#include "palladion/ir/hash.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/expr/lowering.h"
#include "palladion/render/loop/residency.h"
#include "palladion/scene/description.h"

namespace palladion::render::rows {

inline constexpr char kKind[] = "engine.rows", kForm[] = "rows.v1", kImplementation[] = "rows", kGroup[] = "rows";
inline constexpr std::uint32_t kNoCopy = 0xFFFFFFFFu, kMatrixWords = 12;

/// Where a result lies in its product, in words.
struct Layout {
  std::uint32_t steps = 1, rows = 0;
  std::uint64_t matrices = 0, which = 0;  // of placed copies
  std::vector<std::uint64_t> kept;        // of each value that was asked for
  std::uint64_t words = 0;
  std::uint64_t matrices_of(std::uint32_t step) const { return matrices + std::uint64_t(step < steps ? step : steps - 1) * rows * kMatrixWords; }
  std::uint64_t which_of(std::uint32_t step) const { return which + std::uint64_t(step < steps ? step : steps - 1) * rows; }
};
Layout layout_of(const eval::RowWork& work);

/// The formulas of a package's tables that its copies read, each lowered once as it is opened.
class Package {
 public:
  struct Kernel {
    std::shared_ptr<const expr::Lowered> lowered;
    std::uint32_t structure = 0;  // its place in this package's structures(), which orders what is dispatched together
    std::uint64_t operations = 0;
    std::string error;            // it cannot be lowered: a node that needs it refuses by this
  };
  static std::shared_ptr<const Package> open(std::span<const std::shared_ptr<const eval::RowAsk>> asks);
  static std::shared_ptr<const Package> join(std::span<const std::shared_ptr<const Package>> packages);
  const Kernel* find(const ir::Hash& formula) const;  // RowPlan::Value::name
  const std::vector<std::shared_ptr<const expr::Lowered>>& structures() const { return structures_; }
  std::uint32_t levels() const { return levels_; }  // how many formulas stand one behind the other at most

 private:
  std::map<ir::Hash, Kernel> kernels_;
  std::vector<std::shared_ptr<const expr::Lowered>> structures_;
  std::map<ir::Hash, std::uint32_t> places_;
  std::uint32_t levels_ = 0;
};

/// What the works of one frame read of the device's kept memory: `requests` for the frame's set, after whatever else it
/// asks for, and then where each lies in it. `owner` keeps the bytes that the tables look at.
class Residents {
 public:
  Residents(std::span<const std::shared_ptr<const eval::RowWork>> works, std::shared_ptr<const void> owner);
  const std::vector<loop::ResidentRequest>& requests() const { return requests_; }
  std::size_t count() const;  // of contents, over all of them
  /// `first`: how many contents the set was asked for before these.
  void found(std::shared_ptr<const loop::ResidentSet> set, std::size_t first);
  const std::shared_ptr<const loop::ResidentSet>& set() const { return set_; }
  /// The place in the set of a sample `k` of a column (0 of constants), of which rows it has, of a table's numbers.
  std::uint32_t part(const eval::RowTable&, std::uint32_t column, std::uint32_t k) const;
  std::uint32_t places(const eval::RowTable&, std::uint32_t k) const;
  std::uint32_t numbers(const eval::RowTable&) const;

 private:
  std::uint32_t at(const ir::Hash& content) const { return set_->place(first_ + index_.at(content)); }
  std::vector<loop::ResidentRequest> requests_;
  std::map<ir::Hash, std::size_t> index_;
  std::shared_ptr<const loop::ResidentSet> set_;
  std::size_t first_ = 0;
};

/// Where the copies of some rows stand, on the processor and a row at a time: for who has to know about how far they go before the
/// device works all of them out. Of works that place copies.
class Stands {
 public:
  explicit Stands(std::shared_ptr<const eval::RowWork>);
  struct Copy {
    std::array<double, kMatrixWords> matrix;  // the product's
    std::uint32_t child;
  };
  /// None where the row shows no copy at that step.
  std::optional<Copy> at(std::uint32_t step, std::uint32_t row) const;
  /// Whether a formula has a part in it, so that a row takes some microseconds.
  bool formulas() const { return !programs_.empty(); }

 private:
  // What was worked out for one copy: formulas may read one another many times over.
  using Known = std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<double>>;  // by value and row
  bool value(std::uint32_t value, std::uint32_t step, std::uint32_t row, std::span<double> out, Known&) const;
  std::shared_ptr<const eval::RowWork> work_;
  std::map<std::uint32_t, eval::Program> programs_;  // of the plan's values that are formulas, whose reads are their leaves
  std::vector<std::size_t> leaves_;                  // where each value's leaves begin among a step's
};

/// What the nodes of a frame read: the frame context's `rows` (regions/context.h).
struct FrameData {
  std::shared_ptr<const Package> package;
  std::vector<std::shared_ptr<const eval::RowWork>> works;
  std::shared_ptr<const Residents> residents;
  const eval::RowWork* find(const ir::Hash& rows) const;
};

/// What a frame's copies and lines need worked out, each once, in the order of their draws; and what its copied draws alone do.
std::vector<std::shared_ptr<const eval::RowWork>> works_of(const scene::Scene3& s);
std::vector<std::shared_ptr<const eval::RowWork>> copies_works_of(const scene::Scene3& s);

/// Declares the kind and its form. Throws std::logic_error when the registry refuses.
void register_kind(graph::Registry& r);
/// The form alone, for kinds that read it, where it is not declared yet.
void ensure_form(graph::Registry& r);
/// Its implementation for a package, by the package hook: every package, also one without tables, has one. The number of
/// kernels added.
std::size_t add_rows(graph::Registry& r, std::shared_ptr<const Package> package);

}  // namespace palladion::render::rows
