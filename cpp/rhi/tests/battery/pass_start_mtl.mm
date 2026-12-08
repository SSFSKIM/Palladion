// PassStart (pass_start.h) on Metal 4: a render encoder's timestamp written before any draw is taken "before the stage
// you specify begins" (MTL4RenderCommandEncoder.h).
#include "pass_start.h"

#include "palladion/rhi/metal/native.h"

namespace battery {

namespace {
constexpr uint32_t kStarts = 64;
const char* kSource = R"(
#include <metal_stdlib>
using namespace metal;
vertex void pld_pass_start_vs() {}
)";
}  // namespace

struct PassStart::Impl {
    Device& dev;
    id<MTLRenderPipelineState> pso;
    id<MTL4CounterHeap> heap;
    double nsPerTick = 1;
    uint32_t used = 0;
};

PassStart::PassStart(Device& d) : impl_(nullptr) {
    if (d.caps().backend != Backend::Metal) return;
    @autoreleasepool {
        id<MTLDevice> md = metal::device(d);
        NSError* err = nil;
        id<MTLLibrary> lib = [md newLibraryWithSource:@(kSource) options:nil error:&err];
        MTLRenderPipelineDescriptor* rd = [MTLRenderPipelineDescriptor new];
        rd.vertexFunction = [lib newFunctionWithName:@"pld_pass_start_vs"];
        rd.rasterizationEnabled = NO;
        rd.inputPrimitiveTopology = MTLPrimitiveTopologyClassPoint;
        id<MTLRenderPipelineState> pso = rd.vertexFunction ? [md newRenderPipelineStateWithDescriptor:rd error:&err] : nil;
        MTL4CounterHeapDescriptor* hd = [MTL4CounterHeapDescriptor new];
        hd.type = MTL4CounterHeapTypeTimestamp;
        hd.count = kStarts;
        id<MTL4CounterHeap> heap = pso ? [md newCounterHeapWithDescriptor:hd error:&err] : nil;
        if (!pso || !heap) {
            error_ = std::string(!lib ? "its library" : !pso ? "its pipeline" : "its counter heap") + ": " +
                     (err ? err.localizedDescription.UTF8String : "failed");
            return;
        }
        [heap invalidateCounterRange:NSMakeRange(0, kStarts)];
        impl_ = new Impl{d, pso, heap, 1e9 / double([md queryTimestampFrequency])};
    }
}
PassStart::~PassStart() {
    if (!impl_) return;
    @autoreleasepool {
        for (id o : {(id)impl_->pso, (id)impl_->heap}) metal::releaseLater(impl_->dev, nil, o);
    }
    delete impl_;
}
bool PassStart::ok() const { return impl_ != nullptr; }

uint32_t PassStart::record(CommandEncoder* enc) {
    if (!impl_ || impl_->used == kStarts) return ~0u;
    NativePass* np = enc->beginNativePass({{}, "pass start"});
    if (!np) return ~0u;
    @autoreleasepool {
        MTL4RenderPassDescriptor* rp = [MTL4RenderPassDescriptor new];
        rp.renderTargetWidth = 1;
        rp.renderTargetHeight = 1;
        rp.defaultRasterSampleCount = 1;
        id<MTL4RenderCommandEncoder> re = [metal::commandBuffer(np) renderCommandEncoderWithDescriptor:rp];
        metal::beginEncoder(np, re);
        [re writeTimestampWithGranularity:MTL4TimestampGranularityPrecise
                               afterStage:MTLRenderStageVertex
                                 intoHeap:impl_->heap
                                  atIndex:impl_->used];
        [re setRenderPipelineState:impl_->pso];
        [re drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:1];
        [re endEncoding];
    }
    np->end();
    return impl_->used++;
}

std::vector<uint64_t> PassStart::read() {
    std::vector<uint64_t> out;
    if (!impl_) return out;
    @autoreleasepool {
        NSData* d = [impl_->heap resolveCounterRange:NSMakeRange(0, impl_->used)];
        const auto* t = static_cast<const MTL4TimestampHeapEntry*>(d.bytes);
        for (uint32_t i = 0; i < impl_->used; ++i)
            out.push_back(t && i < d.length / sizeof(*t) ? uint64_t(double(t[i].timestamp) * impl_->nsPerTick) : 0);
    }
    return out;
}
void PassStart::reset() {
    if (!impl_) return;
    @autoreleasepool {
        [impl_->heap invalidateCounterRange:NSMakeRange(0, kStarts)];
    }
    impl_->used = 0;
}

}  // namespace battery
