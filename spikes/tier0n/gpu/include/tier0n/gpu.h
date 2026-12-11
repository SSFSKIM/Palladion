// A minimal GPU layer for the tier0n spike (spikes/tier0n/gpu): compute kernels over one global table
// of storage buffers, push constants, indirect dispatch, barriers, fills, copies and timestamps.
// Vulkan (src/vk.cpp: any Linux GPU; the spike's decider is the L4) and Metal (src/mtl.mm: Apple Silicon, macOS only).
//
// Binding model: every kernel of a device shares one table of up to kMaxBindings storage buffers
// (Vulkan: set 0, binding i, pushed as push descriptors when an encoder begins; a kernel declares the
// slots it uses with [[vk::binding(i, 0)]]; Metal: buffer index i, so slots 0..30 only) and up to kMaxPush
// bytes of push constants per dispatch. Kernels are compiled from Slang by tier0n_kernels()
// (gpu/CMakeLists.txt), which also decorates every float operation NoContraction (gpu/spv_tool.py) and, for
// Metal, turns contraction off in the MSL: the spike's kernels reproduce CPU float arithmetic.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace tier0n::gpu {

inline constexpr uint32_t kMaxBindings = 32;
inline constexpr uint32_t kMaxPush = 128;

enum class Mem {
  Device,    // device-local, not mapped
  Upload,    // host-visible, coherent, mapped (written by the CPU, read by the GPU)
  Readback,  // host-visible, cached, mapped (written by the GPU, read by the CPU after wait)
  DeviceMapped,  // device-local and host-visible when the device has such memory (ReBAR); else Upload
};

struct Buffer {
  uint64_t size = 0;
  void* map = nullptr;  // mapped pointer for host-visible kinds, else null
  Mem mem = Mem::Device;
  bool device_local = false;
  void* impl = nullptr;
};

struct Kernel {
  std::string name;
  void* impl = nullptr;
};

// One kernel module as tier0n_kernels() builds it (`tier0n_mod_<module><suffix>()`): SPIR-V for Vulkan and, when
// the module was also built for Metal, its MSL source with each entry point's threadgroup size and the buffer index
// of its push constants (from Slang's reflection).
struct Entry {
  const char* name;
  uint32_t x, y, z;  // threadgroup size
  uint32_t push;     // buffer index of the push constants
};
struct Module {
  std::span<const uint32_t> spirv;
  const char* msl = nullptr;  // null: not built for Metal
  std::span<const Entry> entries;
};

struct Info {
  std::string backend, adapter, driver;
  uint32_t subgroup = 0;
  bool fp64 = false, int64 = false, int64_atomics = false, rebar = false;
  double timestamp_ns = 1;  // ns per timestamp tick
  // float controls (float32, float64): denormals preserved, round to nearest even, signed zero/inf/nan preserved
  bool denorm32 = false, denorm64 = false, rte32 = false, rte64 = false, sz32 = false, sz64 = false;
};

class Encoder {
 public:
  uint32_t dispatches = 0, barriers = 0;  // recorded since begin() (instrumentation)
  virtual ~Encoder() = default;
  virtual void dispatch(Kernel* k, uint32_t x, uint32_t y = 1, uint32_t z = 1, const void* push = nullptr,
                        uint32_t push_bytes = 0) = 0;
  // groups from three uint32 at `off` in `args`, which an earlier dispatch wrote (barrier() between)
  virtual void dispatch_indirect(Kernel* k, Buffer* args, uint64_t off, const void* push = nullptr,
                                 uint32_t push_bytes = 0) = 0;
  // every earlier write (shader, transfer) visible to every later read (shader, transfer, indirect)
  virtual void barrier() = 0;
  virtual void fill(Buffer* b, uint64_t off, uint64_t bytes, uint32_t value) = 0;
  virtual void copy(Buffer* src, uint64_t src_off, Buffer* dst, uint64_t dst_off, uint64_t bytes) = 0;
  // returns the timestamp's index in this encoder; read with Device::timestamps after wait
  virtual uint32_t timestamp() = 0;
  // Re-binds the device's current table (Device::bind since begin()) for the dispatches that follow.
  virtual void rebind() = 0;
};

class Device {
 public:
  virtual ~Device() = default;
  virtual const Info& info() const = 0;
  virtual Buffer* create(uint64_t bytes, Mem mem) = 0;
  virtual void destroy(Buffer* b) = 0;
  // `m`: a module from tier0n_kernels(); `entry`: its entry point's name
  virtual Kernel* kernel(const Module& m, const char* entry) = 0;
  Kernel* kernel(std::span<const uint32_t> spirv, const char* entry) { return kernel(Module{spirv}, entry); }
  // Sets table slot `slot` for encoders begun after this call.
  virtual void bind(uint32_t slot, Buffer* b) = 0;
  virtual Encoder* begin() = 0;
  // Submits the encoder (which ends it); returns a serial for wait().
  virtual uint64_t submit(Encoder* e) = 0;
  virtual void wait(uint64_t serial) = 0;
  // Waits until every submission completed.
  virtual void idle() = 0;
  // Nanoseconds of each timestamp the encoder of `serial` wrote, relative to its first; after wait() (kept for the
  // last 4096 submissions).
  virtual std::vector<double> timestamps(uint64_t serial) = 0;
};

struct Options {
  bool validation = false;
  int device_index = -1;  // -1: the first discrete GPU, else the first
};

std::unique_ptr<Device> vulkan(const Options& o = {});
#ifdef __APPLE__
// Kernels need modules built with tier0n_kernels(... METAL); `validation` adds per-encoder error status to a failed
// submission's error (API validation: MTL_DEBUG_LAYER=1 in the environment).
std::unique_ptr<Device> metal(const Options& o = {});
#endif

}  // namespace tier0n::gpu
