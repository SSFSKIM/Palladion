// Palladion S3 spike — hand-written core-WebGPU backend for rhi.h, on Dawn's native C API (webgpu.h).
// Written against the headers of the Dawn prebuilt in use (include/dawn/webgpu.h; WGPUStringView, callback-info
// structs and WGPUFuture + wgpuInstanceWaitAny for every asynchronous call).
//
// The point of this backend is a validity proof: the device requests no optional features and no limits, so it
// runs with the spec's default limits, and Dawn's validation (always on in Dawn native) judges every object.
//  * errors: an uncaptured-error callback and a device-lost callback print Dawn's message and bump errorCount().
//    Shader-module, bind-group and pipeline creation run inside a validation + internal error scope that is
//    popped and waited on synchronously; on error the message is printed, the count bumped, and null returned.
//  * synchronous waits: the instance is created with the TimedWaitAny instance feature (an instance capability,
//    not a device feature), so wgpuInstanceWaitAny can block on a future with an unbounded timeout. Every
//    asynchronous call (adapter, device, error-scope pop, submitted-work-done, map) uses WaitAnyOnly callbacks.
//  * completion: one OnSubmittedWorkDone future per submit; SubmitSerial is its index.
//  * destruction: WebGPU objects are reference counted and Dawn keeps everything an in-flight command buffer
//    references alive, so destroy() releases the handle at once; the GPU memory goes when the work completes.
//  * synchronisation: none to do — WebGPU tracks usage itself, which is where the interface's pass rules come from.
//  * timestamps: timestamp-query is an optional feature, so it is off; writeTimestamp is a no-op.
#include "../rhi.h"

#include <webgpu/webgpu.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace rhi {
namespace {

WGPUStringView sv(const char* s) { return WGPUStringView{s, WGPU_STRLEN}; }
std::string str(WGPUStringView v) {
    if (!v.data) return {};
    return v.length == WGPU_STRLEN ? std::string(v.data) : std::string(v.data, v.length);
}

WGPUTextureFormat toWgpu(Format f) {
    switch (f) {
        case Format::R8Unorm: return WGPUTextureFormat_R8Unorm;
        case Format::RGBA8Unorm: return WGPUTextureFormat_RGBA8Unorm;
        case Format::RGBA8UnormSrgb: return WGPUTextureFormat_RGBA8UnormSrgb;
        case Format::RGBA8Uint: return WGPUTextureFormat_RGBA8Uint;
        case Format::R16Uint: return WGPUTextureFormat_R16Uint;
        case Format::RG16Uint: return WGPUTextureFormat_RG16Uint;
        case Format::R16Float: return WGPUTextureFormat_R16Float;
        case Format::RG16Float: return WGPUTextureFormat_RG16Float;
        case Format::RGBA16Float: return WGPUTextureFormat_RGBA16Float;
        case Format::R32Uint: return WGPUTextureFormat_R32Uint;
        case Format::R32Float: return WGPUTextureFormat_R32Float;
        case Format::RG32Float: return WGPUTextureFormat_RG32Float;
        case Format::RGBA32Float: return WGPUTextureFormat_RGBA32Float;
        case Format::Depth32Float: return WGPUTextureFormat_Depth32Float;
        default: return WGPUTextureFormat_Undefined;
    }
}
WGPUCompareFunction toWgpu(CompareOp c) {
    switch (c) {
        case CompareOp::Never: return WGPUCompareFunction_Never;
        case CompareOp::Less: return WGPUCompareFunction_Less;
        case CompareOp::Equal: return WGPUCompareFunction_Equal;
        case CompareOp::LessEqual: return WGPUCompareFunction_LessEqual;
        case CompareOp::Greater: return WGPUCompareFunction_Greater;
        case CompareOp::NotEqual: return WGPUCompareFunction_NotEqual;
        case CompareOp::GreaterEqual: return WGPUCompareFunction_GreaterEqual;
        default: return WGPUCompareFunction_Always;
    }
}
WGPUBlendFactor toWgpu(BlendFactor f) {
    switch (f) {
        case BlendFactor::Zero: return WGPUBlendFactor_Zero;
        case BlendFactor::One: return WGPUBlendFactor_One;
        case BlendFactor::SrcAlpha: return WGPUBlendFactor_SrcAlpha;
        case BlendFactor::OneMinusSrcAlpha: return WGPUBlendFactor_OneMinusSrcAlpha;
        case BlendFactor::DstAlpha: return WGPUBlendFactor_DstAlpha;
        default: return WGPUBlendFactor_OneMinusDstAlpha;
    }
}
WGPUBlendComponent toWgpu(const BlendComponent& b) {
    // Min/Max require factors One/One in WebGPU (the other APIs ignore them).
    if (b.op != BlendOp::Add) return {b.op == BlendOp::Min ? WGPUBlendOperation_Min : WGPUBlendOperation_Max, WGPUBlendFactor_One, WGPUBlendFactor_One};
    return {WGPUBlendOperation_Add, toWgpu(b.src), toWgpu(b.dst)};
}
WGPUVertexFormat toWgpu(VertexFormat f) {
    switch (f) {
        case VertexFormat::Float2: return WGPUVertexFormat_Float32x2;
        case VertexFormat::Float3: return WGPUVertexFormat_Float32x3;
        case VertexFormat::Float4: return WGPUVertexFormat_Float32x4;
        default: return WGPUVertexFormat_Uint32;
    }
}
WGPUShaderStage toWgpuStages(uint32_t s) {
    WGPUShaderStage r = WGPUShaderStage_None;
    if (s & kStageVertex) r |= WGPUShaderStage_Vertex;
    if (s & kStageFragment) r |= WGPUShaderStage_Fragment;
    if (s & kStageCompute) r |= WGPUShaderStage_Compute;
    return r;
}
const char* errorTypeName(WGPUErrorType t) {
    switch (t) {
        case WGPUErrorType_NoError: return "no-error";
        case WGPUErrorType_Validation: return "validation";
        case WGPUErrorType_OutOfMemory: return "out-of-memory";
        case WGPUErrorType_Internal: return "internal";
        default: return "unknown";
    }
}
const char* backendName(WGPUBackendType b) {
    switch (b) {
        case WGPUBackendType_Null: return "null";
        case WGPUBackendType_WebGPU: return "webgpu";
        case WGPUBackendType_D3D11: return "d3d11";
        case WGPUBackendType_D3D12: return "d3d12";
        case WGPUBackendType_Metal: return "metal";
        case WGPUBackendType_Vulkan: return "vulkan";
        case WGPUBackendType_OpenGL: return "opengl";
        case WGPUBackendType_OpenGLES: return "opengles";
        default: return "undefined";
    }
}
const char* featureName(WGPUFeatureName f) {
    switch (f) {
        case WGPUFeatureName_CoreFeaturesAndLimits: return "core-features-and-limits";
        case WGPUFeatureName_DepthClipControl: return "depth-clip-control";
        case WGPUFeatureName_Depth32FloatStencil8: return "depth32float-stencil8";
        case WGPUFeatureName_TextureCompressionBC: return "texture-compression-bc";
        case WGPUFeatureName_TextureCompressionBCSliced3D: return "texture-compression-bc-sliced-3d";
        case WGPUFeatureName_TextureCompressionETC2: return "texture-compression-etc2";
        case WGPUFeatureName_TextureCompressionASTC: return "texture-compression-astc";
        case WGPUFeatureName_TextureCompressionASTCSliced3D: return "texture-compression-astc-sliced-3d";
        case WGPUFeatureName_TimestampQuery: return "timestamp-query";
        case WGPUFeatureName_IndirectFirstInstance: return "indirect-first-instance";
        case WGPUFeatureName_ShaderF16: return "shader-f16";
        case WGPUFeatureName_RG11B10UfloatRenderable: return "rg11b10ufloat-renderable";
        case WGPUFeatureName_BGRA8UnormStorage: return "bgra8unorm-storage";
        case WGPUFeatureName_Float32Filterable: return "float32-filterable";
        case WGPUFeatureName_Float32Blendable: return "float32-blendable";
        case WGPUFeatureName_ClipDistances: return "clip-distances";
        case WGPUFeatureName_DualSourceBlending: return "dual-source-blending";
        case WGPUFeatureName_Subgroups: return "subgroups";
        case WGPUFeatureName_TextureFormatsTier1: return "texture-formats-tier1";
        case WGPUFeatureName_TextureFormatsTier2: return "texture-formats-tier2";
        case WGPUFeatureName_PrimitiveIndex: return "primitive-index";
        case WGPUFeatureName_DawnInternalUsages: return "dawn-internal-usages";
        case WGPUFeatureName_DawnNative: return "dawn-native";
        case WGPUFeatureName_ImplicitDeviceSynchronization: return "implicit-device-synchronization";
        default: return nullptr;
    }
}

struct WgpuTextureImpl : Texture { WGPUTexture tex = nullptr; WGPUTextureView view = nullptr; uint64_t bytes = 0; };
struct WgpuBufferImpl : Buffer { WGPUBuffer buf = nullptr; };
struct WgpuSamplerImpl : Sampler { WGPUSampler sampler = nullptr; };
struct WgpuBindGroupLayoutImpl : BindGroupLayout { WGPUBindGroupLayout layout = nullptr; };
struct WgpuBindGroupImpl : BindGroup { WGPUBindGroup group = nullptr; };
struct WgpuShaderModuleImpl : ShaderModule { WGPUShaderModule module = nullptr; std::string entry; };
struct WgpuRenderPipelineImpl : RenderPipeline { WGPURenderPipeline pipeline = nullptr; };
struct WgpuComputePipelineImpl : ComputePipeline { WGPUComputePipeline pipeline = nullptr; };

struct WgpuRenderPassImpl final : RenderPass {
    WGPURenderPassEncoder pe = nullptr;
    void setPipeline(RenderPipeline* p) override { wgpuRenderPassEncoderSetPipeline(pe, static_cast<WgpuRenderPipelineImpl*>(p)->pipeline); }
    void setBindGroup(uint32_t index, BindGroup* g) override { wgpuRenderPassEncoderSetBindGroup(pe, index, static_cast<WgpuBindGroupImpl*>(g)->group, 0, nullptr); }
    void setVertexBuffer(uint32_t slot, Buffer* b, uint64_t offset) override {
        wgpuRenderPassEncoderSetVertexBuffer(pe, slot, static_cast<WgpuBufferImpl*>(b)->buf, offset, WGPU_WHOLE_SIZE);
    }
    void setIndexBuffer(Buffer* b, IndexType t, uint64_t offset) override {
        wgpuRenderPassEncoderSetIndexBuffer(pe, static_cast<WgpuBufferImpl*>(b)->buf, t == IndexType::Uint16 ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32, offset, WGPU_WHOLE_SIZE);
    }
    void setViewport(float x, float y, float w, float h, float minDepth, float maxDepth) override { wgpuRenderPassEncoderSetViewport(pe, x, y, w, h, minDepth, maxDepth); }
    void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) override { wgpuRenderPassEncoderSetScissorRect(pe, x, y, w, h); }
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override {
        wgpuRenderPassEncoderDraw(pe, vertexCount, instanceCount, firstVertex, firstInstance);
    }
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance) override {
        wgpuRenderPassEncoderDrawIndexed(pe, indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
    }
    void end() override {
        wgpuRenderPassEncoderEnd(pe);
        wgpuRenderPassEncoderRelease(pe);
        pe = nullptr;
    }
};

struct WgpuComputePassImpl final : ComputePass {
    WGPUComputePassEncoder ce = nullptr;
    void setPipeline(ComputePipeline* p) override { wgpuComputePassEncoderSetPipeline(ce, static_cast<WgpuComputePipelineImpl*>(p)->pipeline); }
    void setBindGroup(uint32_t index, BindGroup* g) override { wgpuComputePassEncoderSetBindGroup(ce, index, static_cast<WgpuBindGroupImpl*>(g)->group, 0, nullptr); }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override { wgpuComputePassEncoderDispatchWorkgroups(ce, x, y, z); }
    void end() override {
        wgpuComputePassEncoderEnd(ce);
        wgpuComputePassEncoderRelease(ce);
        ce = nullptr;
    }
};

struct WgpuEncoderImpl final : CommandEncoder {
    WGPUCommandEncoder enc = nullptr;
    WgpuRenderPassImpl rp;
    WgpuComputePassImpl cp;

    RenderPass* beginRenderPass(const RenderPassDesc& d) override {
        WGPURenderPassColorAttachment ca[8];
        for (size_t i = 0; i < d.color.size(); ++i) {
            const auto& c = d.color[i];
            ca[i] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            ca[i].view = static_cast<WgpuTextureImpl*>(c.texture)->view;
            if (c.resolveTarget) ca[i].resolveTarget = static_cast<WgpuTextureImpl*>(c.resolveTarget)->view;
            // WebGPU has no don't-care load: DontCare clears to zero, the cheapest defined choice on tilers.
            ca[i].loadOp = c.load == LoadOp::Load ? WGPULoadOp_Load : WGPULoadOp_Clear;
            ca[i].storeOp = c.store == StoreOp::Store ? WGPUStoreOp_Store : WGPUStoreOp_Discard;
            ca[i].clearValue = c.load == LoadOp::Clear ? WGPUColor{c.clear[0], c.clear[1], c.clear[2], c.clear[3]} : WGPUColor{0, 0, 0, 0};
        }
        WGPURenderPassDepthStencilAttachment da = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
        WGPURenderPassDescriptor pd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
        pd.label = sv(d.label);
        pd.colorAttachmentCount = d.color.size();
        pd.colorAttachments = ca;
        if (d.depth.texture) {
            da.view = static_cast<WgpuTextureImpl*>(d.depth.texture)->view;
            if (d.depth.readOnly) {
                da.depthReadOnly = WGPU_TRUE;   // load/store ops must stay undefined
            } else {
                da.depthLoadOp = d.depth.load == LoadOp::Load ? WGPULoadOp_Load : WGPULoadOp_Clear;
                da.depthStoreOp = d.depth.store == StoreOp::Store ? WGPUStoreOp_Store : WGPUStoreOp_Discard;
                da.depthClearValue = d.depth.load == LoadOp::Clear ? d.depth.clear : 0.0f;
            }
            pd.depthStencilAttachment = &da;
        }
        rp.pe = wgpuCommandEncoderBeginRenderPass(enc, &pd);
        return &rp;
    }
    ComputePass* beginComputePass(const char* label) override {
        WGPUComputePassDescriptor pd = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
        pd.label = sv(label);
        cp.ce = wgpuCommandEncoderBeginComputePass(enc, &pd);
        return &cp;
    }
    void copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) override {
        auto* t = static_cast<WgpuTextureImpl*>(src);
        WGPUTexelCopyTextureInfo s = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        s.texture = t->tex;
        WGPUTexelCopyBufferInfo b = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
        b.buffer = static_cast<WgpuBufferImpl*>(dst)->buf;
        b.layout.offset = dstOffset;
        b.layout.bytesPerRow = bytesPerRow;
        b.layout.rowsPerImage = t->desc.height;
        WGPUExtent3D size = {t->desc.width, t->desc.height, 1};
        wgpuCommandEncoderCopyTextureToBuffer(enc, &s, &b, &size);
    }
    void copyBufferToBuffer(Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size) override {
        wgpuCommandEncoderCopyBufferToBuffer(enc, static_cast<WgpuBufferImpl*>(src)->buf, srcOffset, static_cast<WgpuBufferImpl*>(dst)->buf, dstOffset, size);
    }
    void clearBuffer(Buffer* buf, uint64_t offset, uint64_t size) override { wgpuCommandEncoderClearBuffer(enc, static_cast<WgpuBufferImpl*>(buf)->buf, offset, size); }
    void writeTimestamp(uint32_t) override {}   // timestamp-query is an optional feature; a core device has none
};

class WgpuDeviceImpl final : public Device {
public:
    Caps caps_;
    WGPUInstance instance = nullptr;
    WGPUAdapter adapter = nullptr;
    WGPUDevice device = nullptr;
    WGPUQueue queue = nullptr;
    SubmitSerial lastSerial = 0, completedSerial = 0;
    struct Pending { SubmitSerial serial; WGPUFuture future; };
    std::deque<Pending> pending;
    uint32_t errors = 0;
    bool destroying = false;
    MemoryStats stats;

    // ---- synchronous waiting on a WGPUFuture (TimedWaitAny instance feature => unbounded timeout allowed)
    void waitFuture(WGPUFuture f, const char* what) {
        WGPUFutureWaitInfo wi = WGPU_FUTURE_WAIT_INFO_INIT;
        wi.future = f;
        WGPUWaitStatus st = wgpuInstanceWaitAny(instance, 1, &wi, UINT64_MAX);
        if (st != WGPUWaitStatus_Success || !wi.completed) {
            fprintf(stderr, "[webgpu] wgpuInstanceWaitAny(%s) failed: status %d completed %d\n", what, int(st), int(wi.completed));
            abort();
        }
    }

    static void onUncapturedError(WGPUDevice const*, WGPUErrorType type, WGPUStringView message, void* ud1, void*) {
        auto* self = static_cast<WgpuDeviceImpl*>(ud1);
        __atomic_add_fetch(&self->errors, 1, __ATOMIC_RELAXED);
        fprintf(stderr, "[webgpu][uncaptured %s error] %s\n", errorTypeName(type), str(message).c_str());
    }
    static void onDeviceLost(WGPUDevice const*, WGPUDeviceLostReason reason, WGPUStringView message, void* ud1, void*) {
        auto* self = static_cast<WgpuDeviceImpl*>(ud1);
        if (self->destroying && (reason == WGPUDeviceLostReason_Destroyed || reason == WGPUDeviceLostReason_CallbackCancelled)) return;
        __atomic_add_fetch(&self->errors, 1, __ATOMIC_RELAXED);
        fprintf(stderr, "[webgpu][device lost, reason %d] %s\n", int(reason), str(message).c_str());
    }

    // ---- error scopes around creation calls: validation inside internal, popped and resolved synchronously
    void pushScopes() {
        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Internal);
        wgpuDevicePushErrorScope(device, WGPUErrorFilter_Validation);
    }
    // Returns true when neither scope caught an error; otherwise prints Dawn's messages and counts one error per message.
    bool popScopes(const char* what, const char* label) {
        bool ok = true;
        for (int i = 0; i < 2; ++i) {
            struct R { WGPUPopErrorScopeStatus status; WGPUErrorType type; std::string msg; } r{};
            WGPUPopErrorScopeCallbackInfo ci = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
            ci.mode = WGPUCallbackMode_WaitAnyOnly;
            ci.callback = [](WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void* ud1, void*) {
                auto* r = static_cast<R*>(ud1);
                r->status = status;
                r->type = type;
                r->msg = str(message);
            };
            ci.userdata1 = &r;
            waitFuture(wgpuDevicePopErrorScope(device, ci), "popErrorScope");
            if (r.status != WGPUPopErrorScopeStatus_Success) {
                fprintf(stderr, "[webgpu] popErrorScope after %s '%s' failed: status %d %s\n", what, label, int(r.status), r.msg.c_str());
                errors++;
                ok = false;
            } else if (r.type != WGPUErrorType_NoError) {
                fprintf(stderr, "[webgpu] %s '%s' rejected (%s error):\n%s\n", what, label, errorTypeName(r.type), r.msg.c_str());
                errors++;
                ok = false;
            }
        }
        return ok;
    }

    explicit WgpuDeviceImpl(const DeviceOptions&) {
        // Instance: TimedWaitAny lets wgpuInstanceWaitAny block; it is an instance capability, not a device feature.
        WGPUInstanceFeatureName instFeatures[] = {WGPUInstanceFeatureName_TimedWaitAny};
        WGPUInstanceDescriptor id = WGPU_INSTANCE_DESCRIPTOR_INIT;
        id.requiredFeatureCount = 1;
        id.requiredFeatures = instFeatures;
        instance = wgpuCreateInstance(&id);
        if (!instance) { fprintf(stderr, "[webgpu] wgpuCreateInstance failed\n"); abort(); }

        // Adapter: headless (no surface), core feature level, the platform's native backend.
        WGPURequestAdapterOptions ao = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
        ao.featureLevel = WGPUFeatureLevel_Core;
        ao.powerPreference = WGPUPowerPreference_HighPerformance;
#if defined(__APPLE__)
        ao.backendType = WGPUBackendType_Metal;
#else
        ao.backendType = WGPUBackendType_Vulkan;
#endif
        struct AR { WGPURequestAdapterStatus status; WGPUAdapter adapter; std::string msg; } ar{};
        WGPURequestAdapterCallbackInfo aci = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
        aci.mode = WGPUCallbackMode_WaitAnyOnly;
        aci.callback = [](WGPURequestAdapterStatus status, WGPUAdapter a, WGPUStringView message, void* ud1, void*) {
            auto* r = static_cast<AR*>(ud1);
            r->status = status;
            r->adapter = a;
            r->msg = str(message);
        };
        aci.userdata1 = &ar;
        waitFuture(wgpuInstanceRequestAdapter(instance, &ao, aci), "requestAdapter");
        if (ar.status != WGPURequestAdapterStatus_Success || !ar.adapter) {
            fprintf(stderr, "[webgpu] requestAdapter failed: status %d %s\n", int(ar.status), ar.msg.c_str());
            abort();
        }
        adapter = ar.adapter;

        // Device: no required features, no required limits => core WebGPU defaults.
        WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
        dd.label = sv("palladion-s3");
        dd.requiredFeatureCount = 0;
        dd.requiredFeatures = nullptr;
        dd.requiredLimits = nullptr;
        dd.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
        dd.deviceLostCallbackInfo.callback = &WgpuDeviceImpl::onDeviceLost;
        dd.deviceLostCallbackInfo.userdata1 = this;
        dd.uncapturedErrorCallbackInfo.callback = &WgpuDeviceImpl::onUncapturedError;
        dd.uncapturedErrorCallbackInfo.userdata1 = this;
        struct DR { WGPURequestDeviceStatus status; WGPUDevice device; std::string msg; } dr{};
        WGPURequestDeviceCallbackInfo dci = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
        dci.mode = WGPUCallbackMode_WaitAnyOnly;
        dci.callback = [](WGPURequestDeviceStatus status, WGPUDevice d, WGPUStringView message, void* ud1, void*) {
            auto* r = static_cast<DR*>(ud1);
            r->status = status;
            r->device = d;
            r->msg = str(message);
        };
        dci.userdata1 = &dr;
        waitFuture(wgpuAdapterRequestDevice(adapter, &dd, dci), "requestDevice");
        if (dr.status != WGPURequestDeviceStatus_Success || !dr.device) {
            fprintf(stderr, "[webgpu] requestDevice failed: status %d %s\n", int(dr.status), dr.msg.c_str());
            abort();
        }
        device = dr.device;
        queue = wgpuDeviceGetQueue(device);

        WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
        wgpuAdapterGetInfo(adapter, &info);
        WGPULimits lim = WGPU_LIMITS_INIT;
        if (wgpuDeviceGetLimits(device, &lim) != WGPUStatus_Success) { fprintf(stderr, "[webgpu] wgpuDeviceGetLimits failed\n"); abort(); }

        caps_.backend = "webgpu";
        caps_.adapter = "Dawn/" + std::string(backendName(info.backendType)) + " " + str(info.device) + (str(info.description).empty() ? "" : " (" + str(info.description) + ")");
        caps_.timestamps = false;
        caps_.float32Blend = false;
        caps_.rg32FloatMsaa = false;
        caps_.maxStorageBufferBindingSize = lim.maxStorageBufferBindingSize;
        caps_.maxColorAttachmentBytesPerSample = lim.maxColorAttachmentBytesPerSample;

        if (getenv("S3_WGPU_MANIFEST")) {
            fprintf(stderr, "[webgpu][manifest] adapter vendor='%s' architecture='%s' device='%s' description='%s' backend=%s adapterType=%d vendorID=0x%04x deviceID=0x%04x subgroup=[%u,%u]\n",
                    str(info.vendor).c_str(), str(info.architecture).c_str(), str(info.device).c_str(), str(info.description).c_str(), backendName(info.backendType), int(info.adapterType),
                    info.vendorID, info.deviceID, info.subgroupMinSize, info.subgroupMaxSize);
            WGPUSupportedFeatures af = WGPU_SUPPORTED_FEATURES_INIT;
            wgpuAdapterGetFeatures(adapter, &af);
            fprintf(stderr, "[webgpu][manifest] adapter supports %zu features (not requested)\n", af.featureCount);
            wgpuSupportedFeaturesFreeMembers(af);
            WGPUSupportedFeatures df = WGPU_SUPPORTED_FEATURES_INIT;
            wgpuDeviceGetFeatures(device, &df);
            fprintf(stderr, "[webgpu][manifest] device features enabled (%zu):", df.featureCount);
            for (size_t i = 0; i < df.featureCount; ++i) {
                const char* n = featureName(df.features[i]);
                if (n) fprintf(stderr, " %s", n);
                else fprintf(stderr, " 0x%08x", unsigned(df.features[i]));
            }
            fprintf(stderr, "\n");
            wgpuSupportedFeaturesFreeMembers(df);
            fprintf(stderr,
                    "[webgpu][manifest] device limits maxColorAttachments=%u maxColorAttachmentBytesPerSample=%u maxBindGroups=%u maxBindingsPerBindGroup=%u "
                    "maxSampledTexturesPerShaderStage=%u maxStorageBuffersPerShaderStage=%u maxStorageBufferBindingSize=%llu maxBufferSize=%llu maxTextureDimension2D=%u "
                    "maxUniformBufferBindingSize=%llu maxComputeInvocationsPerWorkgroup=%u maxVertexBuffers=%u maxVertexAttributes=%u maxInterStageShaderVariables=%u\n",
                    lim.maxColorAttachments, lim.maxColorAttachmentBytesPerSample, lim.maxBindGroups, lim.maxBindingsPerBindGroup, lim.maxSampledTexturesPerShaderStage,
                    lim.maxStorageBuffersPerShaderStage, (unsigned long long)lim.maxStorageBufferBindingSize, (unsigned long long)lim.maxBufferSize, lim.maxTextureDimension2D,
                    (unsigned long long)lim.maxUniformBufferBindingSize, lim.maxComputeInvocationsPerWorkgroup, lim.maxVertexBuffers, lim.maxVertexAttributes, lim.maxInterStageShaderVariables);
        }
        wgpuAdapterInfoFreeMembers(info);
    }

    ~WgpuDeviceImpl() override {
        wait(lastSerial);
        destroying = true;
        wgpuQueueRelease(queue);
        wgpuDeviceDestroy(device);
        wgpuDeviceRelease(device);
        wgpuAdapterRelease(adapter);
        wgpuInstanceRelease(instance);
    }

    const Caps& caps() const override { return caps_; }

    Texture* createTexture(const TextureDesc& d) override {
        auto* t = new WgpuTextureImpl;
        t->desc = d;
        WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
        td.label = sv(d.label);
        WGPUTextureUsage u = WGPUTextureUsage_None;
        if (d.usage & kTexRenderAttachment) u |= WGPUTextureUsage_RenderAttachment;
        if (d.usage & kTexSampled) u |= WGPUTextureUsage_TextureBinding;
        if (d.usage & kTexStorage) u |= WGPUTextureUsage_StorageBinding;
        if (d.usage & kTexCopySrc) u |= WGPUTextureUsage_CopySrc;
        if (d.usage & kTexCopyDst) u |= WGPUTextureUsage_CopyDst;
        td.usage = u;
        td.dimension = WGPUTextureDimension_2D;
        td.size = {d.width, d.height, 1};
        td.format = toWgpu(d.format);
        td.mipLevelCount = 1;
        td.sampleCount = d.sampleCount;
        t->tex = wgpuDeviceCreateTexture(device, &td);
        WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        vd.label = sv(d.label);
        t->view = wgpuTextureCreateView(t->tex, &vd);
        t->bytes = uint64_t(d.width) * d.height * d.sampleCount * formatInfo(d.format).bytesPerTexel;
        stats.textureBytes += t->bytes;
        stats.peakTextureBytes = std::max(stats.peakTextureBytes, stats.textureBytes);
        return t;
    }

    Buffer* createBuffer(const BufferDesc& d) override {
        auto* b = new WgpuBufferImpl;
        b->desc = d;
        WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
        bd.label = sv(d.label);
        WGPUBufferUsage u = WGPUBufferUsage_None;
        if (d.usage & kBufVertex) u |= WGPUBufferUsage_Vertex;
        if (d.usage & kBufIndex) u |= WGPUBufferUsage_Index;
        if (d.usage & kBufUniform) u |= WGPUBufferUsage_Uniform;
        if (d.usage & kBufStorage) u |= WGPUBufferUsage_Storage;
        if (d.usage & kBufCopySrc) u |= WGPUBufferUsage_CopySrc;
        if (d.usage & kBufCopyDst) u |= WGPUBufferUsage_CopyDst;
        if (d.usage & kBufReadback) u |= WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
        bd.usage = u;
        bd.size = d.size;
        b->buf = wgpuDeviceCreateBuffer(device, &bd);
        if (!b->buf) { fprintf(stderr, "[webgpu] buffer '%s' (%llu bytes) creation failed\n", d.label, (unsigned long long)d.size); abort(); }
        stats.bufferBytes += d.size;
        stats.peakBufferBytes = std::max(stats.peakBufferBytes, stats.bufferBytes);
        return b;
    }

    Sampler* createSampler(const SamplerDesc& d) override {
        auto* s = new WgpuSamplerImpl;
        WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
        sd.label = sv(d.label);
        sd.addressModeU = d.addressU == AddressMode::Repeat ? WGPUAddressMode_Repeat : WGPUAddressMode_ClampToEdge;
        sd.addressModeV = d.addressV == AddressMode::Repeat ? WGPUAddressMode_Repeat : WGPUAddressMode_ClampToEdge;
        sd.addressModeW = WGPUAddressMode_ClampToEdge;
        sd.minFilter = d.minFilter == Filter::Linear ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
        sd.magFilter = d.magFilter == Filter::Linear ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
        sd.mipmapFilter = WGPUMipmapFilterMode_Nearest;
        s->sampler = wgpuDeviceCreateSampler(device, &sd);
        return s;
    }

    BindGroupLayout* createBindGroupLayout(const BindGroupLayoutDesc& d) override {
        auto* l = new WgpuBindGroupLayoutImpl;
        l->entries.assign(d.entries.begin(), d.entries.end());
        std::vector<WGPUBindGroupLayoutEntry> es;
        for (const auto& e : d.entries) {
            WGPUBindGroupLayoutEntry w = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
            w.binding = e.binding;
            w.visibility = toWgpuStages(e.visibility);
            switch (e.type) {
                case BindingType::UniformBuffer: w.buffer.type = WGPUBufferBindingType_Uniform; break;
                case BindingType::StorageBufferReadOnly: w.buffer.type = WGPUBufferBindingType_ReadOnlyStorage; break;
                case BindingType::StorageBuffer: w.buffer.type = WGPUBufferBindingType_Storage; break;
                case BindingType::Sampler: w.sampler.type = WGPUSamplerBindingType_Filtering; break;
                case BindingType::SamplerNonFiltering: w.sampler.type = WGPUSamplerBindingType_NonFiltering; break;
                case BindingType::Texture:
                    w.texture.sampleType = e.sampleType == TextureSampleType::Float ? WGPUTextureSampleType_Float
                                         : e.sampleType == TextureSampleType::UnfilterableFloat ? WGPUTextureSampleType_UnfilterableFloat
                                         : e.sampleType == TextureSampleType::Depth ? WGPUTextureSampleType_Depth : WGPUTextureSampleType_Uint;
                    w.texture.viewDimension = WGPUTextureViewDimension_2D;
                    w.texture.multisampled = e.multisampled ? WGPU_TRUE : WGPU_FALSE;
                    break;
                case BindingType::StorageTexture:   // not used on the core device (frozen backend)
                    w.storageTexture.access = WGPUStorageTextureAccess_WriteOnly;
                    w.storageTexture.viewDimension = WGPUTextureViewDimension_2D;
                    break;
            }
            es.push_back(w);
        }
        WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
        ld.label = sv(d.label);
        ld.entryCount = es.size();
        ld.entries = es.data();
        pushScopes();
        l->layout = wgpuDeviceCreateBindGroupLayout(device, &ld);
        if (!popScopes("bind group layout", d.label)) {
            wgpuBindGroupLayoutRelease(l->layout);
            delete l;
            return nullptr;
        }
        return l;
    }

    BindGroup* createBindGroup(const BindGroupDesc& d) override {
        auto* g = new WgpuBindGroupImpl;
        std::vector<WGPUBindGroupEntry> es;
        for (const auto& e : d.entries) {
            WGPUBindGroupEntry w = WGPU_BIND_GROUP_ENTRY_INIT;
            w.binding = e.binding;
            if (e.buffer) {
                w.buffer = static_cast<WgpuBufferImpl*>(e.buffer)->buf;
                w.offset = e.offset;
                w.size = e.size ? e.size : WGPU_WHOLE_SIZE;
            } else if (e.texture) {
                w.textureView = static_cast<WgpuTextureImpl*>(e.texture)->view;
            } else {
                w.sampler = static_cast<WgpuSamplerImpl*>(e.sampler)->sampler;
            }
            es.push_back(w);
        }
        WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bd.label = sv(d.label);
        bd.layout = static_cast<WgpuBindGroupLayoutImpl*>(d.layout)->layout;
        bd.entryCount = es.size();
        bd.entries = es.data();
        pushScopes();
        g->group = wgpuDeviceCreateBindGroup(device, &bd);
        if (!popScopes("bind group", d.label)) {
            wgpuBindGroupRelease(g->group);
            delete g;
            return nullptr;
        }
        return g;
    }

    ShaderModule* createShaderModule(const ShaderModuleDesc& d) override {
        auto* m = new WgpuShaderModuleImpl;
        WGPUShaderSourceWGSL src = WGPU_SHADER_SOURCE_WGSL_INIT;
        src.code = WGPUStringView{reinterpret_cast<const char*>(d.code.data()), d.code.size()};
        WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
        md.nextInChain = &src.chain;
        md.label = sv(d.label);
        pushScopes();
        m->module = wgpuDeviceCreateShaderModule(device, &md);
        bool ok = popScopes("shader module", d.label);
        // Warnings and infos from Tint (uniformity analysis and the like) are findings too; errors already came through the scope.
        WGPUCompilationInfoCallbackInfo ci = WGPU_COMPILATION_INFO_CALLBACK_INFO_INIT;
        ci.mode = WGPUCallbackMode_WaitAnyOnly;
        ci.callback = [](WGPUCompilationInfoRequestStatus status, WGPUCompilationInfo const* info, void* ud1, void*) {
            if (status != WGPUCompilationInfoRequestStatus_Success || !info) return;
            for (size_t i = 0; i < info->messageCount; ++i) {
                const WGPUCompilationMessage& msg = info->messages[i];
                if (msg.type == WGPUCompilationMessageType_Error) continue;
                fprintf(stderr, "[webgpu] shader '%s' %s %llu:%llu: %s\n", static_cast<const char*>(ud1), msg.type == WGPUCompilationMessageType_Warning ? "warning" : "info",
                        (unsigned long long)msg.lineNum, (unsigned long long)msg.linePos, str(msg.message).c_str());
            }
        };
        ci.userdata1 = const_cast<char*>(d.label);
        waitFuture(wgpuShaderModuleGetCompilationInfo(m->module, ci), "getCompilationInfo");
        if (!ok) {
            wgpuShaderModuleRelease(m->module);
            delete m;
            return nullptr;
        }
        m->entry = d.entryPoint;
        return m;
    }

    WGPUPipelineLayout pipelineLayout(std::span<BindGroupLayout* const> layouts, const char* label) {
        WGPUBindGroupLayout ls[kMaxBindGroups];
        for (size_t i = 0; i < layouts.size(); ++i) ls[i] = static_cast<WgpuBindGroupLayoutImpl*>(layouts[i])->layout;
        WGPUPipelineLayoutDescriptor pd = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        pd.label = sv(label);
        pd.bindGroupLayoutCount = layouts.size();
        pd.bindGroupLayouts = ls;
        return wgpuDeviceCreatePipelineLayout(device, &pd);
    }

    RenderPipeline* createRenderPipeline(const RenderPipelineDesc& d) override {
        auto* vs = static_cast<WgpuShaderModuleImpl*>(d.vertex);
        auto* fs = static_cast<WgpuShaderModuleImpl*>(d.fragment);
        std::vector<std::vector<WGPUVertexAttribute>> attrs(d.vertexBuffers.size());
        std::vector<WGPUVertexBufferLayout> vbs;
        for (size_t i = 0; i < d.vertexBuffers.size(); ++i) {
            const auto& l = d.vertexBuffers[i];
            for (const auto& a : l.attributes) {
                WGPUVertexAttribute w = WGPU_VERTEX_ATTRIBUTE_INIT;
                w.format = toWgpu(a.format);
                w.offset = a.offset;
                w.shaderLocation = a.location;
                attrs[i].push_back(w);
            }
            WGPUVertexBufferLayout w = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
            w.stepMode = l.stepMode == StepMode::Instance ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
            w.arrayStride = l.stride;
            w.attributeCount = attrs[i].size();
            w.attributes = attrs[i].data();
            vbs.push_back(w);
        }
        std::vector<WGPUColorTargetState> targets;
        std::vector<WGPUBlendState> blends(d.colorTargets.size());
        for (size_t i = 0; i < d.colorTargets.size(); ++i) {
            const auto& c = d.colorTargets[i];
            WGPUColorTargetState w = WGPU_COLOR_TARGET_STATE_INIT;
            w.format = toWgpu(c.format);
            if (c.blendEnabled) {
                blends[i] = {toWgpu(c.color), toWgpu(c.alpha)};
                w.blend = &blends[i];
            }
            w.writeMask = c.writeMask & 0xF;
            targets.push_back(w);
        }
        WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
        frag.module = fs->module;
        frag.entryPoint = sv(fs->entry.c_str());
        frag.targetCount = targets.size();
        frag.targets = targets.data();
        WGPUDepthStencilState ds = WGPU_DEPTH_STENCIL_STATE_INIT;

        WGPURenderPipelineDescriptor pd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        pd.label = sv(d.label);
        pd.layout = pipelineLayout(d.bindGroupLayouts, d.label);
        pd.vertex.module = vs->module;
        pd.vertex.entryPoint = sv(vs->entry.c_str());
        pd.vertex.bufferCount = vbs.size();
        pd.vertex.buffers = vbs.data();
        pd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
        pd.primitive.frontFace = WGPUFrontFace_CCW;
        pd.primitive.cullMode = d.cullMode == CullMode::None ? WGPUCullMode_None : d.cullMode == CullMode::Back ? WGPUCullMode_Back : WGPUCullMode_Front;
        if (d.depth.format != Format::Undefined) {
            ds.format = toWgpu(d.depth.format);
            ds.depthWriteEnabled = d.depth.writeEnabled ? WGPUOptionalBool_True : WGPUOptionalBool_False;
            ds.depthCompare = toWgpu(d.depth.compare);
            pd.depthStencil = &ds;
        }
        pd.multisample.count = d.sampleCount;
        pd.fragment = &frag;
        pushScopes();
        WGPURenderPipeline p = wgpuDeviceCreateRenderPipeline(device, &pd);
        bool ok = popScopes("render pipeline", d.label);
        wgpuPipelineLayoutRelease(pd.layout);
        if (!ok) {
            wgpuRenderPipelineRelease(p);
            return nullptr;
        }
        auto* r = new WgpuRenderPipelineImpl;
        r->pipeline = p;
        return r;
    }

    ComputePipeline* createComputePipeline(const ComputePipelineDesc& d) override {
        auto* cs = static_cast<WgpuShaderModuleImpl*>(d.compute);
        WGPUComputePipelineDescriptor pd = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        pd.label = sv(d.label);
        pd.layout = pipelineLayout(d.bindGroupLayouts, d.label);
        pd.compute.module = cs->module;
        pd.compute.entryPoint = sv(cs->entry.c_str());
        pushScopes();
        WGPUComputePipeline p = wgpuDeviceCreateComputePipeline(device, &pd);
        bool ok = popScopes("compute pipeline", d.label);
        wgpuPipelineLayoutRelease(pd.layout);
        if (!ok) {
            wgpuComputePipelineRelease(p);
            return nullptr;
        }
        auto* r = new WgpuComputePipelineImpl;
        r->pipeline = p;
        return r;
    }

    // Dawn keeps whatever submitted command buffers reference alive until they complete, so releasing is deferral.
    void destroy(Texture* t) override {
        auto* x = static_cast<WgpuTextureImpl*>(t);
        stats.textureBytes -= x->bytes;
        wgpuTextureViewRelease(x->view);
        wgpuTextureRelease(x->tex);
        delete x;
    }
    void destroy(Buffer* b) override {
        auto* x = static_cast<WgpuBufferImpl*>(b);
        stats.bufferBytes -= x->desc.size;
        wgpuBufferRelease(x->buf);
        delete x;
    }
    void destroy(BindGroup* g) override {
        auto* x = static_cast<WgpuBindGroupImpl*>(g);
        wgpuBindGroupRelease(x->group);
        delete x;
    }

    void writeBuffer(Buffer* b, uint64_t offset, const void* data, uint64_t size) override {
        wgpuQueueWriteBuffer(queue, static_cast<WgpuBufferImpl*>(b)->buf, offset, data, size_t(size));
    }
    void writeTexture(Texture* t, const void* data, uint32_t bytesPerRow) override {
        auto* x = static_cast<WgpuTextureImpl*>(t);
        WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        dst.texture = x->tex;
        WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
        layout.bytesPerRow = bytesPerRow;
        layout.rowsPerImage = x->desc.height;
        WGPUExtent3D size = {x->desc.width, x->desc.height, 1};
        wgpuQueueWriteTexture(queue, &dst, data, size_t(bytesPerRow) * x->desc.height, &layout, &size);
    }

    CommandEncoder* beginCommands() override {
        auto* e = new WgpuEncoderImpl;
        WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        e->enc = wgpuDeviceCreateCommandEncoder(device, &ed);
        return e;
    }

    SubmitSerial submit(CommandEncoder* ce) override {
        auto* e = static_cast<WgpuEncoderImpl*>(ce);
        WGPUCommandBufferDescriptor cd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        WGPUCommandBuffer cb = wgpuCommandEncoderFinish(e->enc, &cd);
        wgpuQueueSubmit(queue, 1, &cb);
        wgpuCommandBufferRelease(cb);
        wgpuCommandEncoderRelease(e->enc);
        delete e;
        SubmitSerial serial = ++lastSerial;
        WGPUQueueWorkDoneCallbackInfo ci = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
        ci.mode = WGPUCallbackMode_WaitAnyOnly;
        ci.callback = [](WGPUQueueWorkDoneStatus status, WGPUStringView message, void* ud1, void*) {
            if (status == WGPUQueueWorkDoneStatus_Success) return;
            auto* self = static_cast<WgpuDeviceImpl*>(ud1);
            __atomic_add_fetch(&self->errors, 1, __ATOMIC_RELAXED);
            fprintf(stderr, "[webgpu] onSubmittedWorkDone status %d: %s\n", int(status), str(message).c_str());
        };
        ci.userdata1 = this;
        pending.push_back({serial, wgpuQueueOnSubmittedWorkDone(queue, ci)});
        return serial;
    }

    void wait(SubmitSerial s) override {
        while (!pending.empty() && pending.front().serial <= s) {
            waitFuture(pending.front().future, "onSubmittedWorkDone");
            completedSerial = pending.front().serial;
            pending.pop_front();
        }
    }

    const void* mapRead(Buffer* b) override {
        auto* x = static_cast<WgpuBufferImpl*>(b);
        struct R { WGPUMapAsyncStatus status; std::string msg; } r{};
        WGPUBufferMapCallbackInfo ci = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        ci.mode = WGPUCallbackMode_WaitAnyOnly;
        ci.callback = [](WGPUMapAsyncStatus status, WGPUStringView message, void* ud1, void*) {
            auto* r = static_cast<R*>(ud1);
            r->status = status;
            r->msg = str(message);
        };
        ci.userdata1 = &r;
        waitFuture(wgpuBufferMapAsync(x->buf, WGPUMapMode_Read, 0, WGPU_WHOLE_MAP_SIZE, ci), "mapAsync");
        if (r.status != WGPUMapAsyncStatus_Success) {
            fprintf(stderr, "[webgpu] mapAsync '%s' failed: status %d %s\n", x->desc.label, int(r.status), r.msg.c_str());
            errors++;
            return nullptr;
        }
        return wgpuBufferGetConstMappedRange(x->buf, 0, WGPU_WHOLE_MAP_SIZE);
    }
    void unmap(Buffer* b) override { wgpuBufferUnmap(static_cast<WgpuBufferImpl*>(b)->buf); }

    bool readTimestamps(std::span<uint64_t>) override { return false; }

    MemoryStats memoryStats() override { return stats; }
    uint32_t errorCount() override { return __atomic_load_n(&errors, __ATOMIC_RELAXED); }
};

} // namespace

std::unique_ptr<Device> createWebGPUDevice(const DeviceOptions& opt) { return std::make_unique<WgpuDeviceImpl>(opt); }

} // namespace rhi
