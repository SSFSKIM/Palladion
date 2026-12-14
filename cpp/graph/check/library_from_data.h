// The offline route's runtime part (graph-cost's offline arm, and its validated meeting in graph-check), macOS only:
// each module's metallib, which run_graph_check.sh compiled from the module's Metal text ahead of the run, loaded with
// newLibraryWithData: on a device of this file's own, serially. Nothing of the layer's is used: no device, no memo, no
// pipeline is made. The time is the loads' alone, the device made before it starts; each library is then checked,
// outside the timing, to hold every entry its module declares by name (the names the layer asks a library for).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::graph::check {

struct DataToLibrary {
  std::size_t libraries = 0;  // libraries loaded, one per module, each holding its module's entries
  double ms = 0;              // the loads' wall time
  std::string error;          // the first module whose bytes did not load or lack an entry, and why
};
/// `metallibs[i]` is `modules[i]`'s compiled library.
DataToLibrary data_to_library(const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
                              const std::vector<std::vector<std::uint8_t>>& metallibs);

}  // namespace palladion::graph::check
