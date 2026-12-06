// Backend-neutral S5 harness: the three paths, correctness against the registered tolerance,
// cold/warm edit latency and steady-state frame cost.
#pragma once
#include "emit.hpp"
#include "exprs.hpp"
#include <memory>
#include <string>
#include <vector>

namespace s5 {

struct ParamsGPU { uint32_t count, mode, gridW, gridH; float u0, u1, v0, v1, t, surface, p1, p2; };
static_assert(sizeof(ParamsGPU) == 48);

struct Timing { double emit = 0, front = 0, back = 0, pipe = 0, dispatch = 0, total = 0, global_session = 0, session = 0; };

struct GpuPipeline { virtual ~GpuPipeline() = default; };

struct Backend {
  virtual ~Backend() = default;
  virtual std::string name() const = 0;          // "metal" / "vulkan"
  virtual std::string device() const = 0;
  virtual bool wants_spirv() const = 0;          // target code is SPIR-V (Vulkan) or MSL text (Metal)
  // Target code -> library/shader module (t.back) -> compute pipeline (t.pipe).
  virtual std::unique_ptr<GpuPipeline> create(const std::string& code, Timing& t, std::string& err) = 0;
  // Uploads params (+ per-sample parameters in mode 0) and aux, dispatches ceil(count/64) groups of 64,
  // waits, and reads back the first `out_floats` floats of the output buffer when readback != null.
  virtual bool run(GpuPipeline& p, const ParamsGPU& prm, const std::vector<Sample>* uv,
                   const void* aux, size_t aux_bytes, size_t out_floats, std::vector<float>* readback) = 0;
  // GPU-timestamped durations (ms) of `reps` grid-mode dispatches (one per submission).
  virtual std::vector<double> time_dispatch(GpuPipeline& p, const ParamsGPU& prm, const void* aux, size_t aux_bytes, int reps) = 0;
  // Offline-built interpreter target code (AOT, shipped with the daemon).
  virtual std::string interpreter_code(const std::string& dir) = 0;
};

int harness_main(Backend& b, int argc, char** argv);

} // namespace s5
