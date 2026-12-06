// Metal backend for the S5 harness. Compiles MSL at run time through the Metal 4 compiler
// (MTL4Compiler; `--metal-api legacy` uses MTLDevice newLibraryWithSource for comparison) and
// dispatches through a command queue.
#import <Metal/Metal.h>
#import <Foundation/Foundation.h>
#include "harness.hpp"
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include <map>

using namespace s5;

static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static const size_t AUX_BYTES = 4u << 20;

struct MtlPipeline : GpuPipeline { id<MTLComputePipelineState> pso; };

struct MetalBackend : Backend {
  id<MTLDevice> dev; id<MTLCommandQueue> q; id<MTL4Compiler> compiler = nil;
  id<MTLBuffer> bP, bUV, bOut, bAux;
  bool legacy = false, fastmath = false;
  MTLCompileOptions* opts;

  MetalBackend(bool legacy_, bool fastmath_) : legacy(legacy_), fastmath(fastmath_) {
    dev = MTLCreateSystemDefaultDevice();
    q = [dev newCommandQueue];
    const size_t outFloats = 4 + 8 * (1u << 20) + 64;
    bP = [dev newBufferWithLength:256 options:MTLResourceStorageModeShared];
    bUV = [dev newBufferWithLength:8 * 8192 options:MTLResourceStorageModeShared];
    bOut = [dev newBufferWithLength:4 * outFloats options:MTLResourceStorageModeShared];
    bAux = [dev newBufferWithLength:AUX_BYTES options:MTLResourceStorageModeShared];
    opts = [MTLCompileOptions new];
    if (fastmath) { opts.mathMode = MTLMathModeFast; opts.mathFloatingPointFunctions = MTLMathFloatingPointFunctionsFast; }
    else { opts.mathMode = MTLMathModeSafe; opts.mathFloatingPointFunctions = MTLMathFloatingPointFunctionsPrecise; }
  }
  std::string name() const override { return "metal"; }
  std::string device() const override {
    NSOperatingSystemVersion v = [[NSProcessInfo processInfo] operatingSystemVersion];
    std::ostringstream s; s << [[dev name] UTF8String] << " macOS " << v.majorVersion << "." << v.minorVersion << "." << v.patchVersion
      << (legacy ? " api=legacy" : " api=MTL4Compiler") << (fastmath ? " math=fast" : " math=safe/precise");
    return s.str();
  }
  bool wants_spirv() const override { return false; }

  std::unique_ptr<GpuPipeline> create(const std::string& code, Timing& t, std::string& err) override {
    @autoreleasepool {
      NSError* e = nil;
      NSString* src = [[NSString alloc] initWithBytes:code.data() length:code.size() encoding:NSUTF8StringEncoding];
      double t0 = now_ms();
      id<MTLLibrary> lib = nil;
      if (legacy) {
        lib = [dev newLibraryWithSource:src options:opts error:&e];
      } else {
        if (!compiler) {
          MTL4CompilerDescriptor* cd = [MTL4CompilerDescriptor new];
          compiler = [dev newCompilerWithDescriptor:cd error:&e];
          if (!compiler) { err = "newCompiler failed"; return nullptr; }
        }
        MTL4LibraryDescriptor* ld = [MTL4LibraryDescriptor new];
        ld.source = src; ld.options = opts;
        lib = [compiler newLibraryWithDescriptor:ld error:&e];
      }
      if (!lib) { err = std::string("library: ") + (e ? [[e localizedDescription] UTF8String] : "?"); return nullptr; }
      double t1 = now_ms(); t.back = t1 - t0;
      id<MTLComputePipelineState> pso = nil;
      if (legacy) {
        id<MTLFunction> fn = [lib newFunctionWithName:@"s5_main"];
        if (!fn) { err = "no function s5_main"; return nullptr; }
        pso = [dev newComputePipelineStateWithFunction:fn error:&e];
      } else {
        MTL4LibraryFunctionDescriptor* fd = [MTL4LibraryFunctionDescriptor new];
        fd.name = @"s5_main"; fd.library = lib;
        MTL4ComputePipelineDescriptor* pd = [MTL4ComputePipelineDescriptor new];
        pd.computeFunctionDescriptor = fd;
        pso = [compiler newComputePipelineStateWithDescriptor:pd compilerTaskOptions:nil error:&e];
      }
      if (!pso) { err = std::string("pipeline: ") + (e ? [[e localizedDescription] UTF8String] : "?"); return nullptr; }
      t.pipe = now_ms() - t1;
      auto p = std::make_unique<MtlPipeline>(); p->pso = pso;
      return p;
    }
  }

  void upload(const ParamsGPU& prm, const std::vector<Sample>* uv, const void* aux, size_t aux_bytes) {
    std::memcpy([bP contents], &prm, sizeof prm);
    if (uv) std::memcpy([bUV contents], uv->data(), uv->size() * sizeof(Sample));
    if (aux_bytes > AUX_BYTES) { std::fprintf(stderr, "aux too large\n"); std::abort(); }
    if (aux_bytes) std::memcpy([bAux contents], aux, aux_bytes);
  }
  id<MTLCommandBuffer> encode(MtlPipeline& p, uint32_t count) {
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
    [enc setComputePipelineState:p.pso];
    [enc setBuffer:bP offset:0 atIndex:0]; [enc setBuffer:bUV offset:0 atIndex:1];
    [enc setBuffer:bOut offset:0 atIndex:2]; [enc setBuffer:bAux offset:0 atIndex:3];
    [enc dispatchThreadgroups:MTLSizeMake((count + 63) / 64, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [enc endEncoding];
    return cb;
  }
  bool run(GpuPipeline& gp, const ParamsGPU& prm, const std::vector<Sample>* uv, const void* aux, size_t aux_bytes,
           size_t out_floats, std::vector<float>* readback) override {
    @autoreleasepool {
      auto& p = static_cast<MtlPipeline&>(gp);
      upload(prm, uv, aux, aux_bytes);
      id<MTLCommandBuffer> cb = encode(p, prm.count);
      [cb commit]; [cb waitUntilCompleted];
      if (cb.status != MTLCommandBufferStatusCompleted) return false;
      if (readback) { readback->resize(out_floats); std::memcpy(readback->data(), [bOut contents], out_floats * 4); }
      return true;
    }
  }
  std::vector<double> time_dispatch(GpuPipeline& gp, const ParamsGPU& prm, const void* aux, size_t aux_bytes, int reps) override {
    std::vector<double> r;
    auto& p = static_cast<MtlPipeline&>(gp);
    upload(prm, nullptr, aux, aux_bytes);
    for (int i = 0; i < reps + 2; ++i) @autoreleasepool {
      id<MTLCommandBuffer> cb = encode(p, prm.count);
      [cb commit]; [cb waitUntilCompleted];
      if (i >= 2) r.push_back((cb.GPUEndTime - cb.GPUStartTime) * 1000.0);  // first two: warm-up
    }
    return r;
  }
  std::string interpreter_code(const std::string& dir) override {
    std::ifstream f(dir + "/interp.slang.metal"); std::stringstream s; s << f.rdbuf(); return s.str();
  }
};

int main(int argc, char** argv) {
  std::map<std::string, std::string> a;
  for (int i = 1; i + 1 < argc; i += 2) a[argv[i]] = argv[i + 1];
  double t0 = now_ms();
  MetalBackend b(a.count("--metal-api") && a["--metal-api"] == "legacy", a.count("--fastmath") && a["--fastmath"] == "1");
  std::fprintf(stderr, "device open: %.1f ms\n", now_ms() - t0);
  return harness_main(b, argc, argv);
}
