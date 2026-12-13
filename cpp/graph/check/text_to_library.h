// The text-to-library step alone (graph-cost's direct launch, and its validated meeting in graph-check), macOS only:
// each module's Metal text compiled into a library, serially, through an MTL4Compiler and a device of this file's own,
// with the options the layer's MtlBackend::library passes (cpp/gpu/metal/device_mtl.mm: MTLCompileOptions mathMode
// MTLMathModeSafe and preserveInvariance YES, each library named by its module id, the compiler's descriptor carrying
// no serializer as the layer's does with its cache off). Nothing of the layer's is used: no device, no memo, no
// pipeline is made. The time is the compiles' alone, the device and compiler made before it starts.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::graph::check {

struct TextToLibrary {
  std::size_t libraries = 0;  // libraries made, one per module
  double ms = 0;              // the compiles' wall time
  std::string error;          // the first module that did not compile, and why
};
/// `while_open`, when given, runs after the compiles while the compiler and every library made are still alive (so the
/// cache files the step opened are still open), outside the timing.
TextToLibrary text_to_library(const std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules,
                              const std::function<void()>& while_open = {});

}  // namespace palladion::graph::check
