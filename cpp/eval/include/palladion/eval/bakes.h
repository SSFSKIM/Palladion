// Simulations (package.fbs Bake, Wind, Pin): what a package may state of them. What a run is made of and how it is worked out:
// cpp/sim, which knows no package, and cpp/daemon/jobs, which reads one for it.
#pragma once
#include <limits>

#include "palladion/eval/reads.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Every Bake names nodes that are there and are what it takes them for, by numbers that can be; each thing that it gives is given
/// by it alone, stands on its step, and holds nothing back that it needs itself (BAKE_INVALID). What its resources hold is seen
/// where a run is made of them.
bool check_bakes(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// Of a package that check_bakes finds nothing wrong with: nothing that a run reads of the scene hangs on where the points are that
/// a run makes, its own (BAKE_INVALID) or another (BAKE_NOT_DONE_YET), by whatever reads lie between. A run is named by what the
/// scene says before anything of it is there, so such a value would be another one each time. `order`: the package's read graph.
/// But the way a stiff thing is led may go by where that thing is, or another of the run that may be held, as that is known while it is
/// held: led_by_others. And no track that takes steps goes by a run, all of which are worked out after it (BAKE_NOT_DONE_YET).
bool check_bake_reads(const schema::ScenePackage& package, const Graph& graph, const ReadGraph& order, ir::Diagnostics& diagnostics);

/// Another thing of the same run by which the way goes that one is led: right as long as that is held. `until`, Flicks: nothing later of
/// it is asked, as a clip took it once, when it started.
struct LedBy {
  static constexpr std::int64_t kAlways = std::numeric_limits<std::int64_t>::max();
  std::uint32_t within = 0;  // its StiffThing.within
  std::int64_t until = kAlways;
};
/// Of each thing of the run of stiff bodies that node `run` is.
std::vector<std::vector<LedBy>> led_by_others(const SceneEvaluator& scene, std::uint32_t run);

/// Whether what is evaluated goes by what a run gives.
class RunReach {
 public:
  static constexpr const char* kSay = "have it follow without them, as what is placed by .live does";
  RunReach(const schema::Composition& composition, const Graph& graph, const ReadGraph& order);
  ~RunReach();
  /// The steps at `positions` of the order, and all that they wait for: the first thing of a run among these, in words that follow a name.
  std::optional<std::string> from(std::span<const std::uint32_t> positions) const;
  /// The same of what a read that the composition declares comes from.
  std::optional<std::string> of_read(std::uint32_t read) const;
  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::eval
