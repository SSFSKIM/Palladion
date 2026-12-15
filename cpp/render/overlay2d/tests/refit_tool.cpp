// pld-overlay2d-refit <artifact>: the CPU refit of the overlay's calibration sitting (pld-overlay2d-sweep's
// Overlay2dSweep.Timed) from its artifact (graph/check/calibrate_io.h; the n4-2d-sweep job's
// sweep/n4-2d-sweep-points.txt). No device. It reads the points, refuses by name any that is not an unvalidated
// hardware measurement on apple_tile (on top of the reader's and calibrate_cost's own refusals, so a Calibrated row can
// never come from another device), rebuilds the sitting's specs through overlay_calibration_specs for the artifact's run
// and class, refits each through refit_calibration (refused by name where the rebuilt spec is not the recorded one),
// and prints each fit as the sitting does (calibrate_fit.h), with a Calibrated row's initializer for the coordinator's
// read. It writes no file: cost.cpp's row is committed only from this output.
// Exit 0 when the fits ran (a fit the solver refuses is a result, printed), 1 when a rebuilt spec is not the recorded
// one, 2 when the artifact does not read, 3 when a point is not an unvalidated apple_tile hardware measurement, 4 when
// the sitting was refused (check.sh's gpu-quiet read after the timed run found a foreign palladiond or Palladion binary
// alive and appended calibrate_io.h's `refused when=after rule=R<n> found=...` line): such an artifact is never fitted.
#include <cstdio>
#include <fstream>
#include <string>

#include "calibrate_fit.h"
#include "calibrate_plan.h"
#include "palladion/gpu/device_class.h"

int main(int argc, char** argv) {
  using namespace palladion;
  using namespace palladion::render::overlay2d::test;
  namespace check = graph::check;
  if (argc != 2) {
    std::fprintf(stderr, "usage: pld-overlay2d-refit <n4-2d-sweep-points.txt>\n");
    return 2;
  }
  // An artifact a 48fd61a32-era check.sh refused after its timed run carries its refusal beside it, as <artifact>.refused
  // (format 1 has no refused line): refused alike.
  if (std::ifstream marked(std::string(argv[1]) + ".refused"); marked) {
    std::string line, why;
    while (std::getline(marked, line)) why += (why.empty() ? "" : "; ") + line;
    std::printf("refit refused: the sitting was refused (%s.refused: %s); no fit is run\n", argv[1], why.c_str());
    return 4;
  }
  std::string error;
  const std::optional<check::CalibrationArtifact> a = check::read_calibration_artifact(argv[1], &error);
  if (!a) {
    std::fprintf(stderr, "pld-overlay2d-refit: %s: %s\n", argv[1], error.c_str());
    return 2;
  }
  for (const std::string& n : a->notes) std::printf("refit note: %s\n", n.c_str());
  if (a->refused) {
    std::printf("refit refused: the sitting was refused %s it measured (gpu-quiet %s: %s); no fit is run\n",
                a->refused->when.c_str(), a->refused->rule.c_str(), a->refused->found.c_str());
    return 4;
  }
  std::printf("refit run=%s class=%s points=%zu specs=%zu\n", a->run_id.c_str(),
              a->device_class ? gpu::className(*a->device_class) : "na", a->points.size(), a->specs.size());
  std::size_t ineligible = 0;
  for (std::size_t i = 0; i < a->points.size(); ++i) {
    const check::SweepPoint& p = a->points[i];
    std::string why;
    if (p.device_class != gpu::DeviceClass::AppleTile)
      why = std::string("not apple_tile (") + (p.device_class ? gpu::className(*p.device_class) : "no class") + ")";
    else if (p.validated) why = "measured under validation";
    else if (p.executor != "hardware") why = "not a hardware executor (" + p.executor + ")";
    else if (!p.timestamps) why = "no timestamps";
    else if (!p.eligible) why = "not eligible as measured";
    if (why.empty()) continue;
    if (++ineligible <= 8)
      std::printf("refit refused: point %zu (%s, K %u, pass %u): %s\n", i, p.shape.c_str(), p.chunks, p.pass, why.c_str());
  }
  if (ineligible) {
    std::printf("refit refused: %zu of %zu points are not unvalidated apple_tile hardware measurements; no fit is run\n",
                ineligible, a->points.size());
    return 3;
  }
  if (a->device_class != gpu::DeviceClass::AppleTile) {
    std::printf("refit refused: the artifact's class is not apple_tile\n");
    return 3;
  }
  int rc = 0;
  for (const check::NamedSpec& n : overlay_calibration_specs(a->run_id, *a->device_class)) {
    const check::CostCalibration c = check::refit_calibration(*a, n.name, n.spec);
    print_overlay_fit("refit", n.name, c);
    if (c.refusal.rfind("refit refused: ", 0) == 0) rc = 1;
  }
  return rc;
}
