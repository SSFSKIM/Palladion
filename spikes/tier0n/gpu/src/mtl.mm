// Metal backend of the tier0n GPU layer (gpu.h), for Apple Silicon: the classic Metal API (MTLCommandQueue, one
// concurrent compute encoder per gpu::Encoder). Kernels come from tier0n_kernels(... METAL): Slang's MSL with the
// no-contraction pragmas prepended, compiled here by kernel(), with each entry point's threadgroup size and push-constant
// buffer index from Slang's reflection (Module::entries). vk.cpp is the reference for every semantic below.
//
//  * Memory: Device -> private storage; Upload (write-combined), Readback and DeviceMapped -> shared storage (unified
//    memory: Info::rebar, every buffer device-local). Every buffer is hazard-untracked: order comes only from barrier()
//    and the fence below.
//  * Binding: table slot i is Metal buffer index i (the build checks the rule: spv_tool.py metal_entries). An encoder
//    binds a snapshot of the device's table (begin, rebind; unset slots get a dummy buffer, as in vk.cpp) and, before
//    each dispatch, re-binds whatever index a push constant or a built-in kernel took over. Metal has 31 buffer
//    indices, so slot 31 cannot hold a buffer. Push constants: setBytes at the entry's index; a dispatch that pushes
//    none sees the encoder's last push, as Vulkan's push constants persist.
//  * Order: every compute encoder the device records waits on one MTLFence at its start and updates it at its end, and
//    Metal evaluates fences in submission order (MTLComputeCommandEncoder.h), so an encoder starts after every earlier
//    encoder of every earlier submission finished. Submissions therefore never overlap: free for a caller that puts a
//    barrier between submissions (G1 does), and it is what lets a barrier() before an encoder's first dispatch order it
//    after earlier submissions, as a Vulkan barrier at the start of a command buffer does. barrier() inside an encoder
//    is memoryBarrierWithScope:MTLBarrierScopeBuffers ("all dispatches in the encoder have completed execution and
//    their side effects are visible to subsequent dispatches", indirect arguments included: the selftest's indirect
//    runs depend on it), encoded lazily before the next command of the same Metal encoder and never at an encoder's
//    start, where the fence already orders.
//  * fill/copy: built-in kernels (kBuiltinMsl) in the same compute encoder: a dispatch each, no encoder switch. Like
//    Vulkan's transfers they are unordered against neighbouring dispatches until a barrier().
//  * Timestamps: Apple GPUs sample counters at stage boundaries only, so timestamp() ends the current Metal encoder,
//    and its value is that encoder's end-of-encoder sample: written once the encoder's work (and, by the fence, all
//    work before it) completed. Every Metal encoder a gpu::Encoder records after its first timestamp() carries an end
//    sample; a timestamp() with no such encoder open (the encoder's first stamp, or one right after an earlier stamp
//    with only work since then that ran without a sample) records a one-thread no-op encoder behind the fence and
//    takes its end; two stamps with nothing recorded between them share one sample. End rather than start samples:
//    where Apple's GPU takes an encoder's start sample relative to a fence wait at its start is not documented, while
//    an end sample follows the encoder's own work by definition. Cost per timestamp: one encoder switch (a fence
//    wait and update, which drains the GPU like the barrier G1 puts before each stamp anyway) and one sample; at most
//    one extra no-op dispatch. The selftest reports the timing of a stamped dispatch queued behind a long one, which
//    shows whether the samples hold. Sample buffers: one per pooled gpu::Encoder that ever wrote a timestamp, so as
//    many as such encoders in flight (each 1024 samples).
//  * Errors: a failed command buffer makes wait() throw its error; Options::validation adds Metal's per-encoder
//    execution status to it. API validation is Metal's own: MTL_DEBUG_LAYER=1 in the environment.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <mach/mach_time.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "tier0n/gpu.h"

extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);

namespace tier0n::gpu {
namespace {

// An autorelease pool around one call's work (Metal autoreleases encoders, descriptors, command buffers), released on
// every exit, exceptions included (an @autoreleasepool block is not popped by a C++ exception).
struct Pool {
  void* token = objc_autoreleasePoolPush();
  Pool() = default;
  Pool(const Pool&) = delete;
  Pool& operator=(const Pool&) = delete;
  ~Pool() { objc_autoreleasePoolPop(token); }
};

constexpr uint32_t kMetalBuffers = 31;        // Metal buffer argument indices 0..30
constexpr uint32_t kIdxDst = 30, kIdxSrc = 29, kIdxArgs = 28;  // the built-in kernels' indices
constexpr uint32_t kMaxStamps = 256;          // per encoder, as vk.cpp
constexpr NSUInteger kSamples = 1024;         // per sample buffer: an end sample per Metal encoder (<= 2 per stamp + 1)

// The built-in kernels: fill and copy (in elements of 4 or 16 bytes, or bytes), grid-stride; a no-op for timestamps.
const char* kBuiltinMsl = R"MSL(
#pragma METAL fp math_mode(safe)
#pragma METAL fp contract(off)
#include <metal_stdlib>
using namespace metal;
struct FillArgs { ulong first, end; uint value, pad; };  // words [first, end)
kernel void tier0n_fill(device uint* dst [[buffer(30)]], constant FillArgs& a [[buffer(28)]],
                        uint gid [[thread_position_in_grid]], uint n [[threads_per_grid]]) {
  for (ulong i = (a.first & ~3ul) + 4ul * gid; i < a.end; i += 4ul * n) {
    if (i >= a.first && i + 4ul <= a.end) {
      *(device uint4*)(dst + i) = uint4(a.value);
    } else {
      for (ulong k = max(i, a.first); k < min(i + 4ul, a.end); ++k) dst[k] = a.value;
    }
  }
}
struct CopyArgs { ulong src, dst, n; };  // in elements
kernel void tier0n_copy16(device uint4* dst [[buffer(30)]], device const uint4* src [[buffer(29)]],
                          constant CopyArgs& a [[buffer(28)]], uint gid [[thread_position_in_grid]],
                          uint n [[threads_per_grid]]) {
  for (ulong i = gid; i < a.n; i += n) dst[a.dst + i] = src[a.src + i];
}
kernel void tier0n_copy4(device uint* dst [[buffer(30)]], device const uint* src [[buffer(29)]],
                         constant CopyArgs& a [[buffer(28)]], uint gid [[thread_position_in_grid]],
                         uint n [[threads_per_grid]]) {
  for (ulong i = gid; i < a.n; i += n) dst[a.dst + i] = src[a.src + i];
}
kernel void tier0n_copy1(device uchar* dst [[buffer(30)]], device const uchar* src [[buffer(29)]],
                         constant CopyArgs& a [[buffer(28)]], uint gid [[thread_position_in_grid]],
                         uint n [[threads_per_grid]]) {
  for (ulong i = gid; i < a.n; i += n) dst[a.dst + i] = src[a.src + i];
}
kernel void tier0n_nop(device uint* s [[buffer(30)]]) { s[0] = 0u; }
)MSL";

struct FillArgs {
  uint64_t first, end;
  uint32_t value, pad;
};
struct CopyArgs {
  uint64_t src, dst, n;
};

std::string str(NSError* e) {
  const char* s = e ? e.localizedDescription.UTF8String : nullptr;
  return s ? s : "unknown error";
}

struct MtlBuf {
  id<MTLBuffer> buf;
};

struct MtlKern {
  id<MTLComputePipelineState> pso;
  MTLSize tg;
  uint32_t push = ~0u;  // buffer index of the push constants, ~0u: none
};

id<MTLBuffer> mbuf(Buffer* b) { return static_cast<MtlBuf*>(b->impl)->buf; }

class MtlDev;

class MtlEnc final : public Encoder {
 public:
  MtlDev* dev = nullptr;
  id<MTLCommandBuffer> cb;
  id<MTLComputeCommandEncoder> ce;  // the open Metal encoder, nil if none
  id<MTLCounterSampleBuffer> samples;  // made at this object's first timestamp(), kept while pooled
  uint64_t serial = 0;
  bool open = false;

  // binding state
  id<MTLBuffer> snap[kMetalBuffers];   // the table as begin()/rebind() took it (unset slots: the dummy)
  id<MTLBuffer> bound[kMetalBuffers];  // what `ce` has at each index (nil: push bytes or built-in arguments)
  uint32_t dirty = 0;                  // indices where `bound` may differ from `snap`
  uint32_t push_at = 0;                // indices holding the last push constants
  uint8_t last_push[kMaxPush];
  uint32_t last_push_bytes = 0;
  id<MTLComputePipelineState> ce_pso;
  bool ce_work = false, barrier_pending = false;

  // timestamps
  int32_t ce_end = -1;    // end sample index of `ce`, -1 none
  int32_t last_end = -1;  // end sample of the Metal encoder that ended last (-1: none, or it had none)
  uint32_t nsamples = 0;
  std::vector<uint32_t> stamps;  // per timestamp: its sample index

  void dispatch(Kernel* k, uint32_t x, uint32_t y, uint32_t z, const void* push, uint32_t bytes) override;
  void dispatch_indirect(Kernel* k, Buffer* args, uint64_t off, const void* push, uint32_t bytes) override;
  void barrier() override {
    ++barriers;
    barrier_pending = true;
  }
  void fill(Buffer* b, uint64_t off, uint64_t bytes, uint32_t value) override;
  void copy(Buffer* s, uint64_t so, Buffer* d, uint64_t dof, uint64_t bytes) override;
  uint32_t timestamp() override;
  void rebind() override;

  void take_table();
  void ensure_ce();
  void end_ce();
  void before_command();
  void builtin(id<MTLComputePipelineState> pso, uint64_t units, Buffer* dst, Buffer* src, const void* args,
               uint32_t args_bytes);
  void prepare(MtlKern* k, const void* push, uint32_t bytes);
};

class MtlDev final : public Device {
 public:
  Info inf;
  id<MTLDevice> device;
  id<MTLCommandQueue> queue;
  id<MTLFence> chain;  // every compute encoder waits on it at its start and updates it at its end
  id<MTLCounterSet> ts_set;
  id<MTLComputePipelineState> k_fill, k_copy16, k_copy4, k_copy1, k_nop;
  bool validation = false;
  Buffer* table[kMaxBindings] = {};
  Buffer* dummy = nullptr;
  Buffer* scratch = nullptr;  // written by the no-op kernel
  std::map<const char*, id<MTLLibrary>> libs;  // by Module::msl (static text)
  std::vector<Kernel*> kernels;
  std::deque<MtlEnc*> encs;  // all encoders ever made (reused once complete)
  std::map<uint64_t, std::vector<double>> retired;
  uint64_t next_serial = 1;

  explicit MtlDev(const Options& o) {
    Pool pool;
    validation = o.validation;
    if (o.device_index >= 0) {
      NSArray<id<MTLDevice>>* all = MTLCopyAllDevices();
      if (NSUInteger(o.device_index) < all.count) device = all[NSUInteger(o.device_index)];
    }
    if (!device) device = MTLCreateSystemDefaultDevice();
    if (!device) throw std::runtime_error("metal: no Metal device (logged out of the console?)");
    queue = [device newCommandQueueWithMaxCommandBufferCount:256];
    chain = [device newFence];
    if (!queue || !chain) throw std::runtime_error("metal: no command queue or fence");
    inf.backend = "metal";
    inf.adapter = device.name.UTF8String;
    int family = 0;
    for (int f = 11; f >= 1 && !family; --f)
      if ([device supportsFamily:MTLGPUFamily(int(MTLGPUFamilyApple1) + f - 1)]) family = f;
    inf.driver = std::string("macOS ") + NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String +
                 ", Apple" + std::to_string(family) + " family";
    inf.fp64 = false;  // Metal has no binary64
    inf.int64 = true;
    inf.int64_atomics = false;  // MSL has no 64-bit atomic add
    inf.rebar = device.hasUnifiedMemory;
    // float controls are not queryable on Metal: the selftest decides them
    for (id<MTLCounterSet> s in device.counterSets)
      if ([s.name isEqualToString:MTLCommonCounterSetTimestamp]) ts_set = s;
    if (![device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) ts_set = nil;
    NSError* err = nil;
    MTLCompileOptions* opt = [MTLCompileOptions new];
    opt.mathMode = MTLMathModeSafe;
    id<MTLLibrary> lib = [device newLibraryWithSource:@(kBuiltinMsl) options:opt error:&err];
    if (!lib) throw std::runtime_error("metal: built-in kernels: " + str(err));
    auto pso = [&](const char* name) {
      NSError* e = nil;
      id<MTLComputePipelineState> p =
          [device newComputePipelineStateWithFunction:[lib newFunctionWithName:@(name)] error:&e];
      if (!p) throw std::runtime_error(std::string("metal: built-in ") + name + ": " + str(e));
      return p;
    };
    k_fill = pso("tier0n_fill");
    k_copy16 = pso("tier0n_copy16");
    k_copy4 = pso("tier0n_copy4");
    k_copy1 = pso("tier0n_copy1");
    k_nop = pso("tier0n_nop");
    inf.subgroup = uint32_t(k_fill.threadExecutionWidth);
    if (inf.subgroup != 32)
      throw std::runtime_error("metal: SIMD groups of " + std::to_string(inf.subgroup) +
                               " threads; the spike's kernels need 32");
    inf.timestamp_ns = calibrate();
    dummy = create(256, Mem::Device);
    scratch = create(256, Mem::Device);
  }

  ~MtlDev() override {
    try {
      idle();
    } catch (...) {
    }
    for (MtlEnc* e : encs) delete e;
    for (Kernel* k : kernels) {
      delete static_cast<MtlKern*>(k->impl);
      delete k;
    }
    destroy(dummy);
    destroy(scratch);
  }

  // ns per GPU timestamp tick: the GPU clock (sampleTimestamps) against CLOCK_UPTIME_RAW over 10 ms. Apple GPUs tick in
  // ns or in mach ticks; a ratio within 0.5% of either is taken as exact.
  double calibrate() {
    auto sample = [&](double& cpu_ns, MTLTimestamp& gpu) {
      MTLTimestamp c;
      uint64_t a = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
      [device sampleTimestamps:&c gpuTimestamp:&gpu];
      uint64_t b = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
      cpu_ns = 0.5 * (double(a) + double(b));
    };
    double c0, c1;
    MTLTimestamp g0 = 0, g1 = 0;
    sample(c0, g0);
    usleep(10000);
    sample(c1, g1);
    if (g1 <= g0) return 1;  // no GPU clock: assume ns
    double r = (c1 - c0) / double(g1 - g0);
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    for (double exact : {1.0, double(tb.numer) / double(tb.denom)})
      if (std::fabs(r / exact - 1) < 0.005) return exact;
    return r;
  }

  const Info& info() const override { return inf; }

  Buffer* create(uint64_t bytes, Mem mem) override {
    Pool pool;
    if (!bytes) bytes = 16;
    if (bytes > device.maxBufferLength)
      throw std::runtime_error("metal: buffer of " + std::to_string(bytes) + " bytes exceeds the device's maximum");
    MTLResourceOptions opts = MTLResourceHazardTrackingModeUntracked;
    switch (mem) {
      case Mem::Device: opts |= MTLResourceStorageModePrivate; break;
      case Mem::Upload: opts |= MTLResourceStorageModeShared | MTLResourceCPUCacheModeWriteCombined; break;
      case Mem::Readback:
      case Mem::DeviceMapped: opts |= MTLResourceStorageModeShared | MTLResourceCPUCacheModeDefaultCache; break;
    }
    id<MTLBuffer> mb = [device newBufferWithLength:NSUInteger(bytes) options:opts];
    if (!mb) throw std::runtime_error("metal: newBufferWithLength failed (" + std::to_string(bytes) + " bytes)");
    auto* b = new Buffer;
    b->size = bytes;
    b->mem = mem;
    b->device_local = true;  // unified memory
    b->impl = new MtlBuf{mb};
    if (mem != Mem::Device) b->map = mb.contents;
    return b;
  }

  void destroy(Buffer* b) override {
    if (!b) return;
    for (auto& s : table)
      if (s == b) s = nullptr;
    delete static_cast<MtlBuf*>(b->impl);
    delete b;
  }

  id<MTLLibrary> library(const char* msl) {
    auto it = libs.find(msl);
    if (it != libs.end()) return it->second;
    MTLCompileOptions* opt = [MTLCompileOptions new];
    opt.mathMode = MTLMathModeSafe;  // with the source's pragmas: no fast math, no contraction
    opt.mathFloatingPointFunctions = MTLMathFloatingPointFunctionsPrecise;
    if (std::strstr(msl, "#pragma METAL fp math_mode(fast)")) {  // a measurement variant (spv_tool.py msl-fast)
      opt.mathMode = MTLMathModeFast;
      opt.mathFloatingPointFunctions = MTLMathFloatingPointFunctionsFast;
    }
    NSError* err = nil;
    id<MTLLibrary> lib = [device newLibraryWithSource:@(msl) options:opt error:&err];
    if (!lib) throw std::runtime_error("metal: compiling a module's MSL: " + str(err));
    libs[msl] = lib;
    return lib;
  }

  Kernel* kernel(const Module& m, const char* entry) override {
    Pool pool;
    if (!m.msl)
      throw std::runtime_error(std::string("metal: no MSL for ") + entry +
                               " (its module needs tier0n_kernels(... METAL), built on macOS)");
    const Entry* en = nullptr;
    for (const Entry& e : m.entries)
      if (std::strcmp(e.name, entry) == 0) en = &e;
    if (!en) throw std::runtime_error(std::string("metal: ") + entry + " is not in its module's entry table");
    id<MTLFunction> fn = [library(m.msl) newFunctionWithName:@(entry)];
    if (!fn) throw std::runtime_error(std::string("metal: no kernel ") + entry + " in its module's MSL");
    const uint32_t threads = en->x * en->y * en->z;
    MTLComputePipelineDescriptor* pd = [MTLComputePipelineDescriptor new];
    pd.computeFunction = fn;
    pd.label = @(entry);
    pd.maxTotalThreadsPerThreadgroup = threads;
    pd.threadGroupSizeIsMultipleOfThreadExecutionWidth = threads % 32 == 0;
    NSError* err = nil;
    id<MTLComputePipelineState> p = [device newComputePipelineStateWithDescriptor:pd
                                                                          options:MTLPipelineOptionNone
                                                                       reflection:nil
                                                                            error:&err];
    if (!p) throw std::runtime_error(std::string("metal: pipeline ") + entry + ": " + str(err));
    if (p.threadExecutionWidth != 32)
      throw std::runtime_error(std::string("metal: ") + entry + " runs in SIMD groups of " +
                               std::to_string(p.threadExecutionWidth) + "; the spike's kernels need 32");
    if (p.maxTotalThreadsPerThreadgroup < threads)
      throw std::runtime_error(std::string("metal: ") + entry + " needs " + std::to_string(threads) +
                               " threads per threadgroup; its pipeline allows " +
                               std::to_string(p.maxTotalThreadsPerThreadgroup) + " (registers, threadgroup memory)");
    auto* k = new MtlKern{p, MTLSizeMake(en->x, en->y, en->z), en->push};
    auto* out = new Kernel;
    out->name = entry;
    out->impl = k;
    kernels.push_back(out);
    return out;
  }

  void bind(uint32_t slot, Buffer* b) override {
    if (slot >= kMaxBindings) throw std::runtime_error("metal: binding slot out of range");
    if (slot >= kMetalBuffers && b) throw std::runtime_error("metal: slot 31 does not exist (31 buffer indices)");
    table[slot] = b;
  }

  id<MTLCounterSampleBuffer> new_samples() {
    if (!ts_set) throw std::runtime_error("metal: the device samples no timestamps at stage boundaries");
    MTLCounterSampleBufferDescriptor* d = [MTLCounterSampleBufferDescriptor new];
    d.counterSet = ts_set;
    d.storageMode = MTLStorageModeShared;
    d.sampleCount = kSamples;
    NSError* err = nil;
    id<MTLCounterSampleBuffer> sb = [device newCounterSampleBufferWithDescriptor:d error:&err];
    if (!sb)
      throw std::runtime_error("metal: no counter sample buffer (one per encoder in flight that writes timestamps): " +
                               str(err));
    return sb;
  }

  Encoder* begin() override {
    Pool pool;
    MtlEnc* e = nullptr;
    for (MtlEnc* c : encs)
      if (!c->open && c->cb.status >= MTLCommandBufferStatusCompleted) {
        e = c;
        retire(c);
        break;
      }
    if (!e) {
      e = new MtlEnc;
      e->dev = this;
      encs.push_back(e);
    }
    MTLCommandBufferDescriptor* d = [MTLCommandBufferDescriptor new];
    d.retainedReferences = NO;  // buffers live until destroy(), which the caller orders after their use
    if (validation) d.errorOptions = MTLCommandBufferErrorOptionEncoderExecutionStatus;
    e->cb = [queue commandBufferWithDescriptor:d];
    if (!e->cb) throw std::runtime_error("metal: no command buffer");
    e->open = true;
    e->dispatches = 0;
    e->barriers = 0;
    e->ce = nil;
    e->ce_end = e->last_end = -1;
    e->nsamples = 0;
    e->stamps.clear();
    e->last_push_bytes = 0;
    e->barrier_pending = false;
    e->take_table();
    return e;
  }

  uint64_t submit(Encoder* enc) override {
    Pool pool;
    auto* e = static_cast<MtlEnc*>(enc);
    if (e->ce) e->end_ce();
    [e->cb commit];
    e->serial = next_serial++;
    e->open = false;
    for (uint32_t i = 0; i < kMetalBuffers; ++i) {  // drop the encoder's references (destroy() frees a buffer)
      e->snap[i] = nil;
      e->bound[i] = nil;
    }
    return e->serial;
  }

  MtlEnc* find(uint64_t serial) {
    for (MtlEnc* e : encs)
      if (e->serial == serial && !e->open) return e;
    return nullptr;
  }

  void check(MtlEnc* e) {
    if (e->cb.status == MTLCommandBufferStatusError)
      throw std::runtime_error("metal: submission " + std::to_string(e->serial) + " failed: " + str(e->cb.error));
  }

  void retire(MtlEnc* c) {
    if (!c->serial) return;
    std::vector<double> ns;
    try {
      ns = read_stamps(c);
    } catch (const std::exception&) {  // a failed submission: wait() reported it
    }
    retired[c->serial] = std::move(ns);
    while (retired.size() > 4096) retired.erase(retired.begin());
    c->serial = 0;
  }

  std::vector<double> read_stamps(MtlEnc* e) {
    [e->cb waitUntilCompleted];
    check(e);
    std::vector<double> ns(e->stamps.size());
    if (e->stamps.empty()) return ns;
    NSData* d = [e->samples resolveCounterRange:NSMakeRange(0, e->nsamples)];
    if (!d || d.length < e->nsamples * sizeof(MTLCounterResultTimestamp))
      throw std::runtime_error("metal: timestamps of submission " + std::to_string(e->serial) + " not resolved");
    const auto* t = static_cast<const MTLCounterResultTimestamp*>(d.bytes);
    for (size_t i = 0; i < e->stamps.size(); ++i) {
      uint64_t v = t[e->stamps[i]].timestamp, v0 = t[e->stamps[0]].timestamp;
      if (v == MTLCounterErrorValue || v0 == MTLCounterErrorValue)
        throw std::runtime_error("metal: timestamp " + std::to_string(i) + " of submission " +
                                 std::to_string(e->serial) + " was not written");
      ns[i] = double(int64_t(v - v0)) * inf.timestamp_ns;
    }
    return ns;
  }

  void wait(uint64_t serial) override {
    Pool pool;
    if (MtlEnc* e = find(serial)) {
      [e->cb waitUntilCompleted];
      check(e);
      return;
    }
    if (serial == 0 || serial >= next_serial) throw std::runtime_error("metal: wait on a serial never submitted");
    // its encoder was reused, so it completed
  }

  void idle() override {
    Pool pool;
    for (MtlEnc* e : encs)
      if (!e->open && e->serial) [e->cb waitUntilCompleted];
    for (MtlEnc* e : encs)
      if (!e->open && e->serial) check(e);
  }

  std::vector<double> timestamps(uint64_t serial) override {
    Pool pool;
    if (MtlEnc* e = find(serial)) return read_stamps(e);
    auto it = retired.find(serial);
    if (it == retired.end()) throw std::runtime_error("metal: timestamps of a serial too old or never submitted");
    return it->second;
  }
};

void MtlEnc::take_table() {
  for (uint32_t i = 0; i < kMetalBuffers; ++i) {
    id<MTLBuffer> want = mbuf(dev->table[i] ? dev->table[i] : dev->dummy);
    if (snap[i] != want) {
      snap[i] = want;
      dirty |= 1u << i;
    }
  }
}

void MtlEnc::rebind() { take_table(); }

// Opens a Metal encoder if none is open: concurrent dispatch, an end-of-encoder sample once this object has a sample
// buffer, the fence waited for, the table bound.
void MtlEnc::ensure_ce() {
  if (ce) return;
  Pool pool;
  MTLComputePassDescriptor* pd = [MTLComputePassDescriptor computePassDescriptor];
  pd.dispatchType = MTLDispatchTypeConcurrent;
  ce_end = -1;
  if (samples) {
    if (nsamples >= kSamples) throw std::runtime_error("metal: too many encoder splits in one encoder");
    ce_end = int32_t(nsamples++);
    MTLComputePassSampleBufferAttachmentDescriptor* a = pd.sampleBufferAttachments[0];
    a.sampleBuffer = samples;
    a.startOfEncoderSampleIndex = MTLCounterDontSample;
    a.endOfEncoderSampleIndex = NSUInteger(ce_end);
  }
  ce = [cb computeCommandEncoderWithDescriptor:pd];
  if (!ce) throw std::runtime_error("metal: no compute encoder");
  [ce waitForFence:dev->chain];
  __unsafe_unretained id<MTLBuffer> bufs[kMetalBuffers];
  NSUInteger offs[kMetalBuffers] = {};
  for (uint32_t i = 0; i < kMetalBuffers; ++i) {
    bound[i] = snap[i];
    bufs[i] = snap[i];
  }
  [ce setBuffers:bufs offsets:offs withRange:NSMakeRange(0, kMetalBuffers)];
  dirty = 0;
  push_at = 0;
  ce_pso = nil;
  ce_work = false;
  barrier_pending = false;  // the fence orders this encoder after all earlier work
}

void MtlEnc::end_ce() {
  [ce updateFence:dev->chain];
  [ce endEncoding];
  ce = nil;
  last_end = ce_end;
}

// Before any command: an open encoder, and a pending barrier encoded (none at the encoder's start).
void MtlEnc::before_command() {
  ensure_ce();
  if (barrier_pending && ce_work) [ce memoryBarrierWithScope:MTLBarrierScopeBuffers];
  barrier_pending = false;
  ce_work = true;
}

void MtlEnc::prepare(MtlKern* k, const void* push, uint32_t bytes) {
  if (bytes > kMaxPush) throw std::runtime_error("metal: more than kMaxPush bytes of push constants");
  if (bytes && k->push == ~0u) throw std::runtime_error("metal: push constants for a kernel that takes none");
  before_command();
  if (ce_pso != k->pso) {
    [ce setComputePipelineState:k->pso];
    ce_pso = k->pso;
  }
  uint32_t pbit = k->push < kMetalBuffers ? 1u << k->push : 0u;
  for (uint32_t d = dirty & ~pbit; d; d &= d - 1) {
    uint32_t i = uint32_t(__builtin_ctz(d));
    [ce setBuffer:snap[i] offset:0 atIndex:i];
    bound[i] = snap[i];
    push_at &= ~(1u << i);
  }
  dirty &= pbit;
  if (bytes) {
    std::memcpy(last_push, push, bytes);
    last_push_bytes = bytes;
    push_at = 0;
  }
  if (pbit && !(push_at & pbit) && last_push_bytes) {  // this push, or the last one (Vulkan's persist)
    [ce setBytes:last_push length:last_push_bytes atIndex:k->push];
    bound[k->push] = nil;
    push_at |= pbit;
    dirty |= pbit;
  }
}

void MtlEnc::dispatch(Kernel* k, uint32_t x, uint32_t y, uint32_t z, const void* push, uint32_t bytes) {
  if (!x || !y || !z) return;
  ++dispatches;
  Pool pool;  // Metal's validation layer autoreleases inside dispatches
  auto* mk = static_cast<MtlKern*>(k->impl);
  prepare(mk, push, bytes);
  [ce dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:mk->tg];
}

void MtlEnc::dispatch_indirect(Kernel* k, Buffer* args, uint64_t off, const void* push, uint32_t bytes) {
  ++dispatches;
  auto* mk = static_cast<MtlKern*>(k->impl);
  if (off % 4 || off + 12 > args->size) throw std::runtime_error("metal: indirect arguments out of range");
  Pool pool;
  prepare(mk, push, bytes);
  [ce dispatchThreadgroupsWithIndirectBuffer:mbuf(args) indirectBufferOffset:NSUInteger(off)
                       threadsPerThreadgroup:mk->tg];
}

// A built-in kernel over `units` elements, grid-stride, at most 4096 groups of 256.
void MtlEnc::builtin(id<MTLComputePipelineState> pso, uint64_t units, Buffer* dst, Buffer* src, const void* args,
                     uint32_t args_bytes) {
  Pool pool;
  before_command();
  if (ce_pso != pso) {
    [ce setComputePipelineState:pso];
    ce_pso = pso;
  }
  [ce setBuffer:mbuf(dst) offset:0 atIndex:kIdxDst];
  bound[kIdxDst] = nil;
  if (src) {
    [ce setBuffer:mbuf(src) offset:0 atIndex:kIdxSrc];
    bound[kIdxSrc] = nil;
  }
  [ce setBytes:args length:args_bytes atIndex:kIdxArgs];
  bound[kIdxArgs] = nil;
  const uint32_t taken = (1u << kIdxDst) | (src ? 1u << kIdxSrc : 0u) | (1u << kIdxArgs);
  dirty |= taken;
  push_at &= ~taken;
  uint64_t groups = std::min<uint64_t>((units + 255) / 256, 4096);
  [ce dispatchThreadgroups:MTLSizeMake(NSUInteger(std::max<uint64_t>(groups, 1)), 1, 1)
      threadsPerThreadgroup:MTLSizeMake(256, 1, 1)];
}

void MtlEnc::fill(Buffer* b, uint64_t off, uint64_t bytes, uint32_t value) {
  if (off > b->size) throw std::runtime_error("metal: fill out of range");
  uint64_t n = bytes ? bytes : (b->size - off) & ~uint64_t(3);  // Vulkan's VK_WHOLE_SIZE: to the end, whole words
  if (off % 4 || n % 4 || off + n > b->size) throw std::runtime_error("metal: fill needs whole words in range");
  if (!n) return;
  FillArgs a{off / 4, (off + n) / 4, value, 0};
  builtin(dev->k_fill, (n / 4 + 3) / 4, b, nullptr, &a, sizeof a);
}

void MtlEnc::copy(Buffer* s, uint64_t so, Buffer* d, uint64_t dof, uint64_t bytes) {
  if (so + bytes > s->size || dof + bytes > d->size) throw std::runtime_error("metal: copy out of range");
  if (!bytes) return;
  uint64_t unit = (so | dof | bytes) % 16 == 0 ? 16 : (so | dof | bytes) % 4 == 0 ? 4 : 1;
  CopyArgs a{so / unit, dof / unit, bytes / unit};
  builtin(unit == 16 ? dev->k_copy16 : unit == 4 ? dev->k_copy4 : dev->k_copy1, a.n, d, s, &a, sizeof a);
}

uint32_t MtlEnc::timestamp() {
  if (stamps.size() >= kMaxStamps) throw std::runtime_error("metal: more than 256 timestamps in one encoder");
  Pool pool;
  if (!samples) samples = dev->new_samples();
  int32_t s;
  if (ce && ce_end >= 0) {  // the open encoder ends after all work before this stamp
    s = ce_end;
    end_ce();
  } else if (!ce && last_end >= 0) {  // nothing recorded since the last encoder with a sample ended
    s = last_end;
  } else {  // no sample covers the work before: a no-op encoder behind the fence
    if (ce) end_ce();
    ensure_ce();
    [ce setComputePipelineState:dev->k_nop];
    [ce setBuffer:mbuf(dev->scratch) offset:0 atIndex:kIdxDst];
    [ce dispatchThreadgroups:MTLSizeMake(1, 1, 1) threadsPerThreadgroup:MTLSizeMake(1, 1, 1)];
    s = ce_end;
    end_ce();
  }
  stamps.push_back(uint32_t(s));
  return uint32_t(stamps.size() - 1);
}

}  // namespace

std::unique_ptr<Device> metal(const Options& o) { return std::make_unique<MtlDev>(o); }

}  // namespace tier0n::gpu
