// graph-calibrate-refit <artifact>: the CPU refit of a filter calibration sitting (calibrate_filter.h) from its
// artifact (calibrate_io.h; the job's calibrate-filter-points.txt). No device: it reads the points, rebuilds the
// sitting's specs through calibrate_filter_specs for the artifact's run and class, and prints the fits' lines as the
// sitting does (calibrate_filter_fit.h). Exit 0 when the fits ran (a fit the solver refuses is a result, printed), 1
// when a rebuilt spec is not the recorded one (refused by name), 2 when the artifact does not read, 3 when it is a
// refused run's (version 2's `refused` line: the GPU-quiet guard found another program on the GPU after it measured),
// naming the rule and what was found; nothing is fitted. A pending, chain-owed or failed row still fits for
// diagnosis. --status instead reports the checked standing of the artifact, with the codes in calibrate_io.h.
#include <cstdio>
#include <string>

#include "calibrate_filter_fit.h"
#include "palladion/gpu/device_class.h"

int main(int argc, char** argv) {
  using namespace palladion::graph::check;
  if (argc == 3 && std::string_view(argv[1]) == "--status") {
    const auto status = calibration_status(argv[2]);
    std::puts(status.line().c_str());
    return static_cast<int>(status.state);
  }
  const bool refusal_only = argc == 4 && std::string_view(argv[2]) == "--refusal-only";
  if ((argc == 3 || refusal_only) &&
      (std::string_view(argv[1]) == "--guard-clear" || std::string_view(argv[1]) == "--guard-clear-chain")) {
    std::string error;
    if (clear_calibration_guard(argv[argc - 1], std::string_view(argv[1]) == "--guard-clear-chain", &error, refusal_only))
      return 0;
    std::fprintf(stderr, "graph-calibrate-refit: refused: %s\n", error.c_str());
    return 2;
  }
  if (argc != 2) {
    std::fprintf(stderr, "usage: graph-calibrate-refit [--status|(--guard-clear|--guard-clear-chain) [--refusal-only]] <artifact>\n");
    return 2;
  }
  std::string error;
  const std::optional<CalibrationArtifact> a = read_calibration_artifact(argv[1], &error);
  if (!a) {
    std::fprintf(stderr, "graph-calibrate-refit: %s: %s\n", argv[1], error.c_str());
    return 2;
  }
  if (a->refused) {
    std::fprintf(stderr, "graph-calibrate-refit: %s: refused when=%s rule=%s found=%s: the run is no measurement; nothing is fitted\n",
                 argv[1], a->refused->when.c_str(), a->refused->rule.c_str(), a->refused->found.c_str());
    return 3;
  }
  std::printf("calibrate-filter refit run=%s class=%s points=%zu specs=%zu\n", a->run_id.c_str(),
              a->device_class ? palladion::gpu::className(*a->device_class) : "na", a->points.size(), a->specs.size());
  // The sitting's notes (its warm-up's rounds, its cold arm's figure), as it printed them; never fitted.
  for (const std::string& n : a->notes) std::printf("calibrate-filter refit note %s\n", n.c_str());
  int rc = 0;
  for (const auto& [name, c] : refit_filter_artifact(*a))
    if (c.refusal.rfind("refit refused: ", 0) == 0) rc = 1;
  return rc;
}
