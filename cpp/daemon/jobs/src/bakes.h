// The simulations of a package (package.fbs Bake; docs/doperpowers/specs/2026-12-25-bakes.md): what each is made of, read from the
// scene that holds it, so that the build finds what the store has of it, and the `bake` job (bake.cpp) works out the rest.
#pragma once
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/sim/run.h"

namespace palladion::daemon::jobs::detail {

/// Of a run of stiff bodies, whose samples are thirteen numbers a body: place, turn (x y z w), speed and spin. Which body is each row of each of the
/// tables that it gives, how they stand before anything is worked out, and how many metres one of the tables' units is.
struct BakeRows {
  std::vector<std::uint32_t> tables;  // the nodes
  std::size_t sample = 0;             // which of a moment's samples they are
  std::vector<std::vector<std::uint32_t>> body;
  std::vector<float> start;
  double unit = 1;
};
struct BakeRun {
  BakeState state;  // but for what is done
  std::vector<std::uint32_t> bakes;   // whose run it is: one, or stiff bodies' and that of the cloth that they meet
  std::uint32_t as_of = 0;            // the node in whose time it goes
  std::vector<std::uint32_t> shapes;  // the cloth, the liquid or the smoke that it gives, whose samples come first; of a part of a sea what is dark, then what is thin and clear
  std::uint32_t top = 0xFFFFFFFFu;    // of a part of a sea the field of how high it stands, whose samples are each moment's fifth
  std::unique_ptr<sim::Plan> plan;
  std::unique_ptr<const sim::Names> names;  // of it
  BakeRows rows;                            // of stiff bodies
};

/// Every run of the package, each with what every step of it is given. BAKE_INVALID or BAKE_NOT_DONE_YET at the node whose run
/// cannot be made. `evaluator` is of the package, whose own samples it doesn't ask for; `blobs` has the samples of what a run
/// touches. The runs' plans ask the package, the evaluator and `blobs` for more while they are solved.
bool bake_runs(const schema::ScenePackage& package, const ir::Container& container, const eval::SceneEvaluator& evaluator, const ir::Blobs& blobs,
               ir::Diagnostics& diagnostics, std::vector<BakeRun>& out);

/// How far the time of `node` has come in the scene until `flicks`: that itself, but in a layer with time of its own (package.fbs
/// Node.own_time), which a run goes along with: a cloth in one that goes slowly moves slowly.
std::int64_t own_until(const eval::SceneEvaluator& evaluator, const schema::Composition& composition, std::uint32_t node, std::int64_t flicks);

/// The store's list of a start; none, and BAKE_FAILED at the run's node, where it is there and can't be read.
std::unique_ptr<sim::List> list_of(const std::filesystem::path& blob_root, const ir::Hash& start, const schema::Node& run, const std::string& called, ir::Diagnostics& diagnostics);

/// Puts into the package what the store has of each run, and says so in its Bake. Nothing to do, not even closing the package,
/// without one. A run's name hangs on what the script says and not on what is worked out, so it is the same in every build.
bool bakes_stage(ir::PackageBuild& build, const std::filesystem::path& blob_root, ir::Diagnostics& diagnostics, std::vector<BakeState>* states);

}  // namespace palladion::daemon::jobs::detail
