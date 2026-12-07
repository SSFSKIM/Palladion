// gpu-smoke on Metal: device, run-time compiled compute pipeline, one dispatch, readback.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>

static const char* kSource = R"(
#include <metal_stdlib>
using namespace metal;
kernel void double_it(device float* data [[buffer(0)]], uint i [[thread_position_in_grid]]) {
  data[i] = data[i] * 2.0f + float(i);
}
)";

TEST(GpuSmoke, MetalComputeReadback) {
  @autoreleasepool {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    if (!dev) {
      const char* req = std::getenv("PALLADION_REQUIRE_GPU");
      if (req && std::strcmp(req, "1") == 0)
        FAIL() << "no Metal device in this session (MTLCreateSystemDefaultDevice returned nil)";
      GTEST_SKIP() << "no Metal device";
    }
    std::printf("metal device: %s\n", dev.name.UTF8String);
    NSError* err = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:@(kSource) options:[MTLCompileOptions new] error:&err];
    ASSERT_TRUE(lib) << err.localizedDescription.UTF8String;
    id<MTLComputePipelineState> pso =
        [dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"double_it"] error:&err];
    ASSERT_TRUE(pso) << err.localizedDescription.UTF8String;
    constexpr NSUInteger n = 4096;
    id<MTLBuffer> buf = [dev newBufferWithLength:n * sizeof(float) options:MTLResourceStorageModeShared];
    auto* p = static_cast<float*>(buf.contents);
    for (NSUInteger i = 0; i < n; ++i) p[i] = float(i % 17);
    id<MTLCommandQueue> q = [dev newCommandQueue];
    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
    [enc setComputePipelineState:pso];
    [enc setBuffer:buf offset:0 atIndex:0];
    [enc dispatchThreads:MTLSizeMake(n, 1, 1) threadsPerThreadgroup:MTLSizeMake(64, 1, 1)];
    [enc endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    ASSERT_EQ(cb.status, MTLCommandBufferStatusCompleted)
        << (cb.error ? cb.error.localizedDescription.UTF8String : "");
    for (NSUInteger i = 0; i < n; ++i) ASSERT_EQ(p[i], float(i % 17) * 2.0f + float(i)) << "at " << i;
  }
}
