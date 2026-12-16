// Fixture registries exercise the same lowering contract as installed rows. These are synthetic
// declarations, not GPU measurements; keep the typed artifacts private to this test process.
#pragma once
#include <filesystem>
#include <stdexcept>
#include <unistd.h>

#include "palladion/graph/check/calibrate_io.h"

namespace palladion::graph::test {

inline CalibrationRegistration fixture_registration(const std::string& name, gpu::DeviceClass cls, const Cost& cost) {
  struct Scratch {
    std::string directory;
    Scratch() {
      directory = (std::filesystem::temp_directory_path() / "graph-fixture-XXXXXX").string();
      if (!::mkdtemp(directory.data())) throw std::runtime_error("cannot create calibration fixture directory");
    }
    ~Scratch() { std::filesystem::remove_all(directory); }
  };
  static Scratch files;
  const auto digest = check::calibration_row_digest(cost);
  const auto path = files.directory + "/" + name + "." + std::to_string(int(cls)) + "." + digest.substr(7) + ".txt";
  check::NamedSpec spec{"fixture", {}};
  spec.spec.run_id = "synthetic";
  spec.spec.device_class = cls;
  spec.spec.terms = {"fixed"};
  if (cost.unit.value()) spec.spec.terms.emplace_back("unit");
  for (const auto& count : cost.counts) spec.spec.terms.push_back(count.name);
  spec.spec.dispatches = cost.dispatches;
  check::CalibrationArtifactWriter w;
  std::string error;
  // This private lowering-only registry has no measured prices. Never mint a passing verdict for a fixture.
  if (!w.open(path, {&spec, 1}, &error) || !w.close(&error))
    throw std::runtime_error(error);
  return {name, cls, cost, spec.spec.run_id, path, digest, {}, check::calibration_range_digest(cost)};
}

}  // namespace palladion::graph::test
