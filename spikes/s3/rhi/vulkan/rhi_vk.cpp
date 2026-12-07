// Palladion S3 spike — hand-written Vulkan 1.3 backend for rhi.h.
// Runs on the NVIDIA L4 (Linux reference machine) and, as a pre-flight, on the Mac through KosmicKrisp.
//
// Where Vulkan differs from the interface's WebGPU shape, and what this file does about it:
//  * clip-space y: negative-height viewport (core since 1.1), so the same matrices and winding work everywhere.
//  * image layouts: every texture has a "rest" layout it holds between passes (shader-read-only for sampled
//    textures, read-only depth for sampled depth, transfer-src for copy-only targets). beginRenderPass moves
//    attachments rest -> attachment, end() moves them back. No per-bind-group tracking is needed.
//  * synchronisation: a full memory barrier at every pass boundary and around every copy implements
//    "everything a pass wrote is visible to every later pass".
//  * command allocators: one VkCommandPool per encoder, recycled when its submission has completed.
//  * completion: one timeline semaphore; SubmitSerial is its value.
//  * uploads: staging buffers and a pre-pass command buffer submitted ahead of the encoder's.
//  * video encode (DeviceOptions::exportMemory / videoEncode): kBufExport buffers are dedicated allocations exported as
//    opaque fds; handOff/takeBack are queue-family ownership transfers to and from VK_QUEUE_FAMILY_EXTERNAL; the
//    timeline is created exportable; the encode queue and the Vulkan Video encoder live in rhi_vk_video.cpp.
#include "../rhi.h"
#include "rhi_vk_internal.h"
#include "sync_vk.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace rhi {
void printVulkanManifest(VkPhysicalDevice phys);
void enableVulkanCapsFeatures(VkPhysicalDevice, VkPhysicalDeviceFeatures2&, VkPhysicalDeviceVulkan11Features&, VkPhysicalDeviceVulkan12Features&,
                              VkPhysicalDeviceVulkan13Features&, std::vector<const char*>&);
namespace {

#define VK_CHECK(x)                                                                    \
    do {                                                                               \
        VkResult _r = (x);                                                             \
        if (_r != VK_SUCCESS) {                                                        \
            fprintf(stderr, "[vulkan] %s failed: %d (%s:%d)\n", #x, int(_r), __FILE__, __LINE__); \
            abort();                                                                   \
        }                                                                              \
    } while (0)

VkFormat toVk(Format f) {
    switch (f) {
        case Format::R8Unorm: return VK_FORMAT_R8_UNORM;
        case Format::RGBA8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
        case Format::RGBA8UnormSrgb: return VK_FORMAT_R8G8B8A8_SRGB;
        case Format::RGBA8Uint: return VK_FORMAT_R8G8B8A8_UINT;
        case Format::R16Uint: return VK_FORMAT_R16_UINT;
        case Format::RG16Uint: return VK_FORMAT_R16G16_UINT;
        case Format::R16Float: return VK_FORMAT_R16_SFLOAT;
        case Format::RG16Float: return VK_FORMAT_R16G16_SFLOAT;
        case Format::RGBA16Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case Format::R32Uint: return VK_FORMAT_R32_UINT;
        case Format::R32Float: return VK_FORMAT_R32_SFLOAT;
        case Format::RG32Float: return VK_FORMAT_R32G32_SFLOAT;
        case Format::RGBA32Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
        case Format::Depth32Float: return VK_FORMAT_D32_SFLOAT;
        default: return VK_FORMAT_UNDEFINED;
    }
}
VkCompareOp toVk(CompareOp c) {
    switch (c) {
        case CompareOp::Never: return VK_COMPARE_OP_NEVER;
        case CompareOp::Less: return VK_COMPARE_OP_LESS;
        case CompareOp::Equal: return VK_COMPARE_OP_EQUAL;
        case CompareOp::LessEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
        case CompareOp::Greater: return VK_COMPARE_OP_GREATER;
        case CompareOp::NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
        case CompareOp::GreaterEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
        default: return VK_COMPARE_OP_ALWAYS;
    }
}
VkBlendFactor toVk(BlendFactor f) {
    switch (f) {
        case BlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
        case BlendFactor::One: return VK_BLEND_FACTOR_ONE;
        case BlendFactor::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
        case BlendFactor::OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case BlendFactor::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
        default: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    }
}
VkBlendOp toVk(BlendOp o) { return o == BlendOp::Add ? VK_BLEND_OP_ADD : o == BlendOp::Min ? VK_BLEND_OP_MIN : VK_BLEND_OP_MAX; }

struct StageAccess { VkPipelineStageFlags2 stage; VkAccessFlags2 access; };
StageAccess layoutScope(VkImageLayout l) {
    switch (l) {
        case VK_IMAGE_LAYOUT_UNDEFINED: return {VK_PIPELINE_STAGE_2_NONE, 0};
        case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
            return {VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT};
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            return {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL:
            return {VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
            return {VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT};
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: return {VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: return {VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT};
        default: return {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
    }
}

class VkDeviceImpl;

struct VkTextureImpl : Texture {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageLayout rest = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    uint64_t bytes = 0;
    vksync::State sync;   // SyncMode::Derived
};
struct VkBufferImpl : Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    uint64_t allocationSize = 0;
    vksync::State sync;   // SyncMode::Derived
};
struct VkSamplerImpl : Sampler { VkSampler sampler = VK_NULL_HANDLE; };
struct VkBindGroupLayoutImpl : BindGroupLayout { VkDescriptorSetLayout layout = VK_NULL_HANDLE; };
// res: what the group lets a shader touch, for SyncMode::Derived (texture or buffer, binding type, visibility).
// Resource tables (BindGroupLayoutEntry::count > 1) are read-only and left out (draws workstream's rule).
struct VkBindGroupImpl : BindGroup {
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    struct Res { VkTextureImpl* texture; VkBufferImpl* buffer; BindingType type; uint32_t visibility; };
    std::vector<Res> res;
};
struct VkShaderModuleImpl : ShaderModule { VkShaderModule module = VK_NULL_HANDLE; std::string entry; ShaderStage stage; };
struct VkRenderPipelineImpl : RenderPipeline { VkPipeline pipeline = VK_NULL_HANDLE; VkPipelineLayout layout = VK_NULL_HANDLE; };
struct VkComputePipelineImpl : ComputePipeline { VkPipeline pipeline = VK_NULL_HANDLE; VkPipelineLayout layout = VK_NULL_HANDLE; };

struct VkEncoderImpl;

struct VkRenderPassImpl final : RenderPass {
    VkEncoderImpl* enc = nullptr;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::vector<VkTextureImpl*> attachments;
    std::vector<BindGroup*> declared;     // SyncMode::Derived
    uint32_t width = 0, height = 0;
    void setPipeline(RenderPipeline* p) override {
        auto* pi = static_cast<VkRenderPipelineImpl*>(p);
        layout = pi->layout;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pi->pipeline);
    }
    void setBindGroup(uint32_t index, BindGroup* g) override;
    void setVertexBuffer(uint32_t slot, Buffer* b, uint64_t offset) override {
        VkDeviceSize off = offset;
        vkCmdBindVertexBuffers(cmd, slot, 1, &static_cast<VkBufferImpl*>(b)->buffer, &off);
    }
    void setIndexBuffer(Buffer* b, IndexType t, uint64_t offset) override {
        vkCmdBindIndexBuffer(cmd, static_cast<VkBufferImpl*>(b)->buffer, offset, t == IndexType::Uint16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
    }
    void setViewport(float x, float y, float w, float h, float minDepth, float maxDepth) override {
        // Flip: Vulkan's clip-space y points down; the interface's points up.
        VkViewport vp{x, y + h, w, -h, minDepth, maxDepth};
        vkCmdSetViewport(cmd, 0, 1, &vp);
    }
    void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) override {
        VkRect2D r{{int32_t(x), int32_t(y)}, {w, h}};
        vkCmdSetScissor(cmd, 0, 1, &r);
    }
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override {
        vkCmdDraw(cmd, vertexCount, instanceCount, firstVertex, firstInstance);
    }
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex, uint32_t firstInstance) override {
        vkCmdDrawIndexed(cmd, indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
    }
    void setPushConstants(const void* data, uint32_t bytes) override {   // draws workstream
        vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, bytes, data);
    }
    void end() override;
};

struct VkComputePassImpl final : ComputePass {
    VkEncoderImpl* enc = nullptr;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    std::vector<BindGroup*> declared;     // SyncMode::Derived
    void setPipeline(ComputePipeline* p) override {
        auto* pi = static_cast<VkComputePipelineImpl*>(p);
        layout = pi->layout;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pi->pipeline);
    }
    void setBindGroup(uint32_t index, BindGroup* g) override;
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override { vkCmdDispatch(cmd, x, y, z); }
    void end() override;
};

struct VkEncoderImpl final : CommandEncoder {
    VkDeviceImpl* dev = nullptr;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkRenderPassImpl rp;
    VkComputePassImpl cp;
    bool derived = false;        // SyncMode::Derived (or Fences, which Vulkan implements the same way)
    int queue = 0;               // 0 main, 1 copy, 2 compute (rhi-caps: extra queues)
    bool hostReadPending = false;   // a readback buffer was written: needs a host-read barrier before submission
    vksync::Batch batch;

    // SyncMode::Derived: the uses of one resource by a pass or copy.
    static VkPipelineStageFlags2 shaderStages(uint32_t vis) {
        VkPipelineStageFlags2 s = 0;
        if (vis & kStageVertex) s |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
        if (vis & kStageFragment) s |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        if (vis & kStageCompute) s |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        return s;
    }
    void useTexture(VkTextureImpl* t, VkImageLayout want, VkPipelineStageFlags2 stages, VkAccessFlags2 access, bool write, bool discard) {
        vksync::Use u;
        u.st = &t->sync; u.image = t->image; u.aspect = t->aspect; u.layout = &t->layout; u.want = want;
        u.stages = stages; u.access = access; u.write = write; u.discard = discard;
        batch.add(u);
    }
    void useBuffer(VkBufferImpl* b, VkPipelineStageFlags2 stages, VkAccessFlags2 access, bool write) {
        vksync::Use u;
        u.st = &b->sync; u.stages = stages; u.access = access; u.write = write;
        batch.add(u);
        if (write && b->mapped) hostReadPending = true;
    }
    void useGroups(std::span<BindGroup* const> groups, uint32_t stageMask) {
        for (BindGroup* g : groups) {
            for (const auto& r : static_cast<VkBindGroupImpl*>(g)->res) {
                VkPipelineStageFlags2 st = shaderStages(r.visibility & stageMask);
                if (!st) continue;
                switch (r.type) {
                    case BindingType::Texture: useTexture(r.texture, r.texture->rest, st, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, false, false); break;
                    case BindingType::UniformBuffer: useBuffer(r.buffer, st, VK_ACCESS_2_UNIFORM_READ_BIT, false); break;
                    case BindingType::StorageBufferReadOnly: useBuffer(r.buffer, st, VK_ACCESS_2_SHADER_STORAGE_READ_BIT, false); break;
                    case BindingType::StorageBuffer: useBuffer(r.buffer, st, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true); break;
                    // integ: storage textures rest in GENERAL (createTexture), the only layout storage access allows.
                    case BindingType::StorageTexture:
                        useTexture(r.texture, VK_IMAGE_LAYOUT_GENERAL, st, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true, false);
                        break;
                    default: break;
                }
            }
        }
    }
    void emitBatch();
    void finish();   // before vkEndCommandBuffer

    void fullBarrier() {
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1;
        di.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &di);
    }
    void transition(VkTextureImpl* t, VkImageLayout to, bool discard = false) {
        VkImageLayout from = discard ? VK_IMAGE_LAYOUT_UNDEFINED : t->layout;
        if (from == to) return;
        StageAccess s = layoutScope(t->layout), d = layoutScope(to);   // wait on the real previous users even when discarding
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = s.stage;
        b.srcAccessMask = s.access;
        b.dstStageMask = d.stage;
        b.dstAccessMask = d.access;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = t->image;
        b.subresourceRange = {t->aspect, 0, 1, 0, 1};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &di);
        t->layout = to;
    }

    RenderPass* beginRenderPass(const RenderPassDesc& d) override;
    ComputePass* beginComputePass(const char*) override {
        ComputePassDesc d;
        return beginComputePass(d);
    }
    ComputePass* beginComputePass(const ComputePassDesc& d) override {
        cp.declared.assign(d.bindGroups.begin(), d.bindGroups.end());
        if (derived) {
            useGroups(d.bindGroups, kStageCompute);
            emitBatch();
        } else {
            fullBarrier();
        }
        cp.enc = this;
        cp.cmd = cmd;
        return &cp;
    }
    void copyTextureToBuffer(Texture* src, Buffer* dst, uint64_t dstOffset, uint32_t bytesPerRow) override {
        auto* t = static_cast<VkTextureImpl*>(src);
        if (derived) {
            useTexture(t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, false, false);
            useBuffer(static_cast<VkBufferImpl*>(dst), VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
            emitBatch();
            VkBufferImageCopy r{};
            r.bufferOffset = dstOffset;
            r.bufferRowLength = bytesPerRow / formatInfo(t->desc.format).bytesPerTexel;
            r.imageSubresource = {t->aspect, 0, 0, 1};
            r.imageExtent = {t->desc.width, t->desc.height, 1};
            vkCmdCopyImageToBuffer(cmd, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, static_cast<VkBufferImpl*>(dst)->buffer, 1, &r);
            return;
        }
        fullBarrier();
        transition(t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy r{};
        r.bufferOffset = dstOffset;
        r.bufferRowLength = bytesPerRow / formatInfo(t->desc.format).bytesPerTexel;
        r.imageSubresource = {t->aspect, 0, 0, 1};
        r.imageExtent = {t->desc.width, t->desc.height, 1};
        vkCmdCopyImageToBuffer(cmd, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, static_cast<VkBufferImpl*>(dst)->buffer, 1, &r);
        transition(t, t->rest);
        fullBarrier();
    }
    void copyBufferToBuffer(Buffer* src, uint64_t srcOffset, Buffer* dst, uint64_t dstOffset, uint64_t size) override {
        if (derived) {
            useBuffer(static_cast<VkBufferImpl*>(src), VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, false);
            useBuffer(static_cast<VkBufferImpl*>(dst), VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
            emitBatch();
        } else {
            fullBarrier();
        }
        VkBufferCopy r{srcOffset, dstOffset, size};
        vkCmdCopyBuffer(cmd, static_cast<VkBufferImpl*>(src)->buffer, static_cast<VkBufferImpl*>(dst)->buffer, 1, &r);
        if (!derived) fullBarrier();
    }
    void clearBuffer(Buffer* buf, uint64_t offset, uint64_t size) override {
        if (derived) {
            useBuffer(static_cast<VkBufferImpl*>(buf), VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
            emitBatch();
        } else {
            fullBarrier();
        }
        vkCmdFillBuffer(cmd, static_cast<VkBufferImpl*>(buf)->buffer, offset, size, 0);
        if (!derived) fullBarrier();
    }
    void writeTimestamp(uint32_t index) override;
    void ownership(Buffer* b, bool release);
    void handOff(Buffer* b) override { ownership(b, true); }
    void takeBack(Buffer* b) override { ownership(b, false); }
};

constexpr uint32_t kMaxTimestamps = Device::kMaxTimestampIndex;

class VkDeviceImpl final : public Device {
public:
    Caps caps_;
    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    VkPhysicalDeviceMemoryProperties memProps{};
    VkDescriptorPool descPool = VK_NULL_HANDLE;
    VkSemaphore timeline = VK_NULL_HANDLE;
    SubmitSerial lastSerial = 0;
    std::atomic<SubmitSerial> completedSerial{0};   // wait() may run on another thread than recording
    bool exportOn = false, videoOn = false;
    uint32_t encodeFamily = ~0u;
    // Every queue of the encode family (up to 4), handed to video encoders round-robin, each with its own submit mutex:
    // the driver runs one queue's encodes on one engine (observed on the L4), so sessions on one queue never overlap.
    std::vector<VkQueue> encodeQueues;
    std::unique_ptr<std::mutex[]> encodeQueueMutexes;
    uint32_t nextEncodeQueue = 0;
    VkQueryPool tsPool = VK_NULL_HANDLE;
    double tsPeriodNs = 1.0;
    bool hasMemoryBudget = false;
    bool pipeStats = false;
    std::atomic<uint32_t> errors{0};   // the validation callback can run on the encoder threads too
    MemoryStats stats;
    bool derived = false;              // DeviceOptions::sync != Full
    vksync::Counters syncCounters;

    // rhi-caps: extra queues (index 1 copy, 2 compute; 0 is the main queue above). Serials are one counter across
    // queues; each queue's timeline semaphore is signalled with the serials of its own submissions.
    struct Extra {
        bool on = false;
        uint32_t family = 0, index = 0;
        VkQueue queue = VK_NULL_HANDLE;
        VkSemaphore timeline = VK_NULL_HANDLE;
        SubmitSerial last = 0, completed = 0;
        std::deque<std::pair<VkCommandPool, SubmitSerial>> busy;
        std::vector<VkCommandPool> free;
        std::deque<SubmitSerial> serials;   // submitted, not yet known complete
    } extra[3];
    std::vector<uint32_t> sharingFamilies;   // non-empty: resources are created VK_SHARING_MODE_CONCURRENT over these
    SubmitSerial lastMain = 0;
    int queueOf(SubmitSerial s) const {
        for (int q = 1; q < 3; ++q)
            for (SubmitSerial x : extra[q].serials) if (x == s) return q;
        return 0;
    }
    // Every submission with a serial <= s, on every queue, has completed.
    bool doneAll(SubmitSerial s) const {
        if (completedSerial < s && completedSerial < lastMain) return false;
        for (int q = 1; q < 3; ++q)
            if (extra[q].on && extra[q].completed < s && extra[q].completed < extra[q].last) return false;
        return true;
    }

    struct PendingPool { VkCommandPool pool; SubmitSerial serial; };
    std::deque<PendingPool> busyPools;
    std::vector<VkCommandPool> freePools;

    // upload pre-pass
    VkCommandPool uploadPool = VK_NULL_HANDLE;
    VkCommandBuffer uploadCmd = VK_NULL_HANDLE;
    bool uploadOpen = false;
    std::vector<VkBuffer> uploadDsts;   // buffers the open upload pre-pass already copies into
    struct Garbage { SubmitSerial serial; VkBuffer buffer; VkDeviceMemory memory; VkImage image; VkImageView view; void* mapped = nullptr; uint64_t poolSize = 0; };
    std::deque<Garbage> garbage;
    // integ (S3_VK_STAGING_POOL=1): writeBuffer's staging buffers are kept and reused once their submission completed,
    // instead of one vkAllocateMemory + vkFreeMemory per upload (on the L4 each is a GSP round trip; spikes/s3/notes/integ.md).
    struct Staging { VkBuffer buffer; VkDeviceMemory memory; void* mapped; uint64_t size; };
    std::vector<Staging> stagingFree;
    const bool stagingPool = getenv("S3_VK_STAGING_POOL") != nullptr;

    static VKAPI_ATTR VkBool32 VKAPI_CALL debugCb(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
        auto* self = static_cast<VkDeviceImpl*>(user);
        if (sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
            if (++self->errors <= 20) fprintf(stderr, "[vulkan][validation error] %s\n", data->pMessage);
        } else if (getenv("S3_VK_WARNINGS")) {
            fprintf(stderr, "[vulkan][validation warning] %s\n", data->pMessage);
        }
        return VK_FALSE;
    }

    explicit VkDeviceImpl(const DeviceOptions& opt) {
        derived = opt.sync != SyncMode::Full;
        // ---- instance
        uint32_t n = 0;
        vkEnumerateInstanceLayerProperties(&n, nullptr);
        std::vector<VkLayerProperties> layers(n);
        vkEnumerateInstanceLayerProperties(&n, layers.data());
        bool haveValidation = false;
        for (auto& l : layers) haveValidation |= !strcmp(l.layerName, "VK_LAYER_KHRONOS_validation");
        vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
        std::vector<VkExtensionProperties> iexts(n);
        vkEnumerateInstanceExtensionProperties(nullptr, &n, iexts.data());
        auto hasIExt = [&](const char* e) { for (auto& x : iexts) if (!strcmp(x.extensionName, e)) return true; return false; };

        std::vector<const char*> ilayers, iext;
        bool validation = opt.validation && haveValidation;
        if (opt.validation && !haveValidation) fprintf(stderr, "[vulkan] validation requested but VK_LAYER_KHRONOS_validation is not installed\n");
        if (validation) ilayers.push_back("VK_LAYER_KHRONOS_validation");
        bool debugUtils = hasIExt(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        if (debugUtils) iext.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        VkInstanceCreateFlags iflags = 0;
        if (hasIExt("VK_KHR_portability_enumeration")) { iext.push_back("VK_KHR_portability_enumeration"); iflags |= 0x00000001; /* ENUMERATE_PORTABILITY */ }

        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "palladion-s3";
        app.apiVersion = VK_API_VERSION_1_3;
        VkValidationFeatureEnableEXT enables[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
        VkValidationFeaturesEXT vf{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
        vf.enabledValidationFeatureCount = 1;
        vf.pEnabledValidationFeatures = enables;
        VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ici.flags = iflags;
        ici.pApplicationInfo = &app;
        ici.enabledLayerCount = uint32_t(ilayers.size());
        ici.ppEnabledLayerNames = ilayers.data();
        ici.enabledExtensionCount = uint32_t(iext.size());
        ici.ppEnabledExtensionNames = iext.data();
        if (validation) ici.pNext = &vf;
        VK_CHECK(vkCreateInstance(&ici, nullptr, &instance));
        if (debugUtils) {
            VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
            mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
            mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
            mi.pfnUserCallback = debugCb;
            mi.pUserData = this;
            auto create = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT");
            if (create) create(instance, &mi, nullptr, &messenger);
        }

        // ---- physical device
        vkEnumeratePhysicalDevices(instance, &n, nullptr);
        std::vector<VkPhysicalDevice> devs(n);
        vkEnumeratePhysicalDevices(instance, &n, devs.data());
        if (devs.empty()) { fprintf(stderr, "[vulkan] no physical devices\n"); abort(); }
        const char* hint = opt.adapterHint && *opt.adapterHint ? opt.adapterHint : getenv("S3_VK_DEVICE");
        int best = -1, bestScore = -1;
        for (size_t i = 0; i < devs.size(); ++i) {
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(devs[i], &p);
            int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 2 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 1 : 0;
            if (hint && *hint) score = strstr(p.deviceName, hint) ? 10 : -1;
            fprintf(stderr, "[vulkan] device %zu: %s (api %u.%u.%u)\n", i, p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
            if (score > bestScore) { bestScore = score; best = int(i); }
        }
        if (best < 0) { fprintf(stderr, "[vulkan] no device matches '%s'\n", hint ? hint : ""); abort(); }
        phys = devs[best];
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(phys, &props);
        vkGetPhysicalDeviceMemoryProperties(phys, &memProps);
        tsPeriodNs = props.limits.timestampPeriod;

        vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, nullptr);
        std::vector<VkExtensionProperties> dexts(n);
        vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, dexts.data());
        auto hasDExt = [&](const char* e) { for (auto& x : dexts) if (!strcmp(x.extensionName, e)) return true; return false; };
        std::vector<const char*> dext;
        if (hasDExt("VK_KHR_portability_subset")) dext.push_back("VK_KHR_portability_subset");
        hasMemoryBudget = hasDExt(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
        if (hasMemoryBudget) dext.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
        exportOn = opt.exportMemory && hasDExt(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME) && hasDExt(VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME);
        if (opt.exportMemory && !exportOn) fprintf(stderr, "[vulkan] memory export requested but the fd extensions are missing\n");
        if (exportOn) { dext.push_back(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME); dext.push_back(VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME); }
        bool encAV1 = false, encHEVC = false;
        if (opt.videoEncode && hasDExt(VK_KHR_VIDEO_QUEUE_EXTENSION_NAME) && hasDExt(VK_KHR_VIDEO_ENCODE_QUEUE_EXTENSION_NAME)) {
            uint32_t nq = 0;
            vkGetPhysicalDeviceQueueFamilyProperties2(phys, &nq, nullptr);
            std::vector<VkQueueFamilyProperties2> qp(nq, {VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2});
            std::vector<VkQueueFamilyVideoPropertiesKHR> vp(nq, {VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR});
            for (uint32_t i = 0; i < nq; ++i) qp[i].pNext = &vp[i];
            vkGetPhysicalDeviceQueueFamilyProperties2(phys, &nq, qp.data());
            for (uint32_t i = 0; i < nq && encodeFamily == ~0u; ++i)
                if (qp[i].queueFamilyProperties.queueFlags & VK_QUEUE_VIDEO_ENCODE_BIT_KHR) {
                    encodeFamily = i;
                    encHEVC = (vp[i].videoCodecOperations & VK_VIDEO_CODEC_OPERATION_ENCODE_H265_BIT_KHR) && hasDExt(VK_KHR_VIDEO_ENCODE_H265_EXTENSION_NAME);
                    encAV1 = (vp[i].videoCodecOperations & VK_VIDEO_CODEC_OPERATION_ENCODE_AV1_BIT_KHR) && hasDExt(VK_KHR_VIDEO_ENCODE_AV1_EXTENSION_NAME);
                }
            videoOn = encodeFamily != ~0u && (encHEVC || encAV1);
        }
        if (opt.videoEncode && !videoOn) fprintf(stderr, "[vulkan] video encode requested but no encode queue / extensions\n");
        if (videoOn) {
            dext.push_back(VK_KHR_VIDEO_QUEUE_EXTENSION_NAME);
            dext.push_back(VK_KHR_VIDEO_ENCODE_QUEUE_EXTENSION_NAME);
            if (encHEVC) dext.push_back(VK_KHR_VIDEO_ENCODE_H265_EXTENSION_NAME);
            if (encAV1) dext.push_back(VK_KHR_VIDEO_ENCODE_AV1_EXTENSION_NAME);
            if (hasDExt(VK_KHR_VIDEO_MAINTENANCE_1_EXTENSION_NAME)) dext.push_back(VK_KHR_VIDEO_MAINTENANCE_1_EXTENSION_NAME);
        }
        videoMaint1 = videoOn && hasDExt(VK_KHR_VIDEO_MAINTENANCE_1_EXTENSION_NAME);
        caps_.memoryExport = exportOn;
        caps_.videoEncodeHEVC = videoOn && encHEVC;
        caps_.videoEncodeAV1 = videoOn && encAV1;
        // Follow-up transparency variants: enabled when present, reported through caps().
        const bool hasPdc = hasDExt(VK_EXT_POST_DEPTH_COVERAGE_EXTENSION_NAME), hasIlk = hasDExt(VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME);
        if (hasPdc) dext.push_back(VK_EXT_POST_DEPTH_COVERAGE_EXTENSION_NAME);
        if (hasIlk) dext.push_back(VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME);
        // S3_VK_PIPESTATS=1: print the driver's statistics (registers, local memory, ...) for every pipeline created.
        pipeStats = getenv("S3_VK_PIPESTATS") && hasDExt(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME);
        if (pipeStats) dext.push_back(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME);

        // ---- features: the capability manifest of what the Tier-1 prototype needs
        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        f12.pNext = &f13;
        VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        f2.pNext = &f12;
        vkGetPhysicalDeviceFeatures2(phys, &f2);
        struct Need { const char* name; VkBool32 have; };
        VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
        f13.pNext = &f11;
        VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT fIlk{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT};
        if (hasIlk) f11.pNext = &fIlk;
        vkGetPhysicalDeviceFeatures2(phys, &f2);
        Need needs[] = {{"dynamicRendering (1.3)", f13.dynamicRendering}, {"synchronization2 (1.3)", f13.synchronization2}, {"timelineSemaphore (1.2)", f12.timelineSemaphore},
                        {"sampleRateShading", f2.features.sampleRateShading}, {"independentBlend", f2.features.independentBlend},
                        {"fragmentStoresAndAtomics", f2.features.fragmentStoresAndAtomics},
                        // Slang lowers SV_VertexID to VertexIndex - BaseVertex on SPIR-V, which declares DrawParameters.
                        {"shaderDrawParameters (1.1)", f11.shaderDrawParameters},
                        // Slang lowers f32tof16 / f16tof32 to conversions through 16-bit float and integer types on SPIR-V.
                        {"shaderFloat16 (1.2)", f12.shaderFloat16}, {"shaderInt16", f2.features.shaderInt16}};
        bool ok = true;
        for (auto& nd : needs) {
            if (getenv("S3_VK_MANIFEST")) fprintf(stderr, "[vulkan][manifest] feature %-28s %s\n", nd.name, nd.have ? "yes" : "NO");
            ok &= nd.have == VK_TRUE;
        }
        if (!ok) { fprintf(stderr, "[vulkan] device lacks a required feature (run with S3_VK_MANIFEST=1)\n"); abort(); }
        VkPhysicalDeviceVulkan13Features e13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        e13.dynamicRendering = e13.synchronization2 = VK_TRUE;
        VkPhysicalDeviceVulkan12Features e12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        e12.timelineSemaphore = e12.shaderFloat16 = VK_TRUE;
        e12.pNext = &e13;
        VkPhysicalDeviceVulkan11Features e11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
        e11.shaderDrawParameters = VK_TRUE;
        e13.pNext = &e11;
        VkPhysicalDeviceFeatures2 e2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        e2.features.sampleRateShading = e2.features.independentBlend = e2.features.fragmentStoresAndAtomics = e2.features.shaderInt16 = VK_TRUE;
        e2.pNext = &e12;
        VkPhysicalDeviceVideoEncodeAV1FeaturesKHR eav1{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_ENCODE_AV1_FEATURES_KHR};
        VkPhysicalDeviceVideoMaintenance1FeaturesKHR evm1{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VIDEO_MAINTENANCE_1_FEATURES_KHR};
        if (caps_.videoEncodeAV1) { eav1.videoEncodeAV1 = VK_TRUE; eav1.pNext = e11.pNext; e11.pNext = &eav1; }
        if (videoMaint1) { evm1.videoMaintenance1 = VK_TRUE; evm1.pNext = e11.pNext; e11.pNext = &evm1; }

        // ---- draws workstream: array bindings (descriptor indexing), enabled only when DeviceOptions::bindingArrays.
        // A binding with BindGroupLayoutEntry::count > 1 is a sized descriptor array indexed by a dynamically uniform
        // value (shaderSampledImageArrayDynamicIndexing) and partially bound (descriptorBindingPartiallyBound).
        bool bindingArrays = opt.bindingArrays && f12.descriptorBindingPartiallyBound && f2.features.shaderSampledImageArrayDynamicIndexing;
        if (opt.bindingArrays && !bindingArrays) fprintf(stderr, "[vulkan] binding arrays requested but descriptorBindingPartiallyBound / shaderSampledImageArrayDynamicIndexing is missing\n");
        if (bindingArrays) {
            e12.descriptorBindingPartiallyBound = VK_TRUE;
            e2.features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
        }
        if (getenv("S3_VK_MANIFEST")) {
            VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
            VkPhysicalDeviceProperties2 pp2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            pp2.pNext = &p12;
            vkGetPhysicalDeviceProperties2(phys, &pp2);
            fprintf(stderr, "[vulkan][manifest] draws: maxPushConstantsSize=%u descriptorIndexing=%d runtimeDescriptorArray=%d partiallyBound=%d variableCount=%d "
                            "sampledImageUpdateAfterBind=%d sampledImageArrayDynamicIndexing=%d sampledImageArrayNonUniformIndexing=%d(native %d) maxPerStageDescriptorSampledImages=%u "
                            "maxDescriptorSetSampledImages=%u maxPerStageDescriptorUpdateAfterBindSampledImages=%u maxDescriptorSetUpdateAfterBindSampledImages=%u "
                            "maxBoundDescriptorSets=%u minUniformBufferOffsetAlignment=%llu\n",
                    props.limits.maxPushConstantsSize, f12.descriptorIndexing, f12.runtimeDescriptorArray, f12.descriptorBindingPartiallyBound, f12.descriptorBindingVariableDescriptorCount,
                    f12.descriptorBindingSampledImageUpdateAfterBind, f2.features.shaderSampledImageArrayDynamicIndexing, f12.shaderSampledImageArrayNonUniformIndexing,
                    p12.shaderSampledImageArrayNonUniformIndexingNative, props.limits.maxPerStageDescriptorSampledImages, props.limits.maxDescriptorSetSampledImages,
                    p12.maxPerStageDescriptorUpdateAfterBindSampledImages, p12.maxDescriptorSetUpdateAfterBindSampledImages, props.limits.maxBoundDescriptorSets,
                    (unsigned long long)props.limits.minUniformBufferOffsetAlignment);
        }
        // ---- end draws workstream
        VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT eIlk{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT};
        eIlk.fragmentShaderPixelInterlock = fIlk.fragmentShaderPixelInterlock;
        eIlk.fragmentShaderSampleInterlock = fIlk.fragmentShaderSampleInterlock;
        if (hasIlk) { eIlk.pNext = e11.pNext; e11.pNext = &eIlk; }
        VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR ePes{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR};
        ePes.pipelineExecutableInfo = VK_TRUE;
        if (pipeStats) { ePes.pNext = e11.pNext; e11.pNext = &ePes; }
        e12.shaderBufferInt64Atomics = f12.shaderBufferInt64Atomics;
        e2.features.shaderInt64 = f2.features.shaderInt64;
        VkPhysicalDeviceSubgroupProperties sgp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
        {
            VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            p2.pNext = &sgp;
            vkGetPhysicalDeviceProperties2(phys, &p2);
        }
        const VkSubgroupFeatureFlags sgNeed = VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT | VK_SUBGROUP_FEATURE_SHUFFLE_BIT | VK_SUBGROUP_FEATURE_ARITHMETIC_BIT;
        caps_.postDepthCoverage = hasPdc;
        caps_.interlockPixel = hasIlk && fIlk.fragmentShaderPixelInterlock;
        caps_.interlockSample = hasIlk && fIlk.fragmentShaderSampleInterlock;
        caps_.subgroupFragment = (sgp.supportedStages & VK_SHADER_STAGE_FRAGMENT_BIT) && (sgp.supportedOperations & sgNeed) == sgNeed;
        caps_.int64Atomics = f12.shaderBufferInt64Atomics && f2.features.shaderInt64;
        if (getenv("S3_VK_MANIFEST"))
            fprintf(stderr, "[vulkan][manifest] native: postDepthCoverage=%d interlockPixel=%d interlockSample=%d subgroupFragment=%d (size %u) int64Atomics=%d\n", caps_.postDepthCoverage,
                    caps_.interlockPixel, caps_.interlockSample, caps_.subgroupFragment, sgp.subgroupSize, caps_.int64Atomics);

        vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, nullptr);
        std::vector<VkQueueFamilyProperties> qf(n);
        vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, qf.data());
        for (uint32_t i = 0; i < n; ++i)
            if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) { queueFamily = i; break; }
        // rhi-caps: a copy queue from a transfer-only family, a compute queue from a compute-only family; with
        // S3_VK_EXTRA_SAME_FAMILY=1 both come from the main family instead (then no concurrent sharing is needed).
        const bool sameFamily = getenv("S3_VK_EXTRA_SAME_FAMILY") != nullptr;
        uint32_t perFamily[32] = {};
        perFamily[queueFamily] = 1;
        for (int q = 1; q < 3; ++q) {
            if (!(q == 1 ? opt.copyQueue : opt.computeQueue)) continue;
            for (uint32_t i = 0; i < n && i < 32; ++i) {
                VkQueueFlags f = qf[i].queueFlags;
                bool fits = sameFamily ? i == queueFamily
                          : q == 1 ? ((f & VK_QUEUE_TRANSFER_BIT) && !(f & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)))
                                   : ((f & VK_QUEUE_COMPUTE_BIT) && !(f & VK_QUEUE_GRAPHICS_BIT));
                if (fits && perFamily[i] < qf[i].queueCount) {
                    extra[q].on = true;
                    extra[q].family = i;
                    extra[q].index = perFamily[i]++;
                    break;
                }
            }
            if (!extra[q].on) fprintf(stderr, "[vulkan] no queue family for the %s queue\n", q == 1 ? "copy" : "compute");
        }
        // video encode: every queue of the encode family (up to 4), beyond any this family already gives above
        const uint32_t nEncodeQueues = videoOn ? std::min(4u, qf[encodeFamily].queueCount) : 0;
        const uint32_t encodeBase = videoOn && encodeFamily < 32 ? perFamily[encodeFamily] : 0;
        if (videoOn) perFamily[encodeFamily] = std::min(qf[encodeFamily].queueCount, encodeBase + nEncodeQueues);
        float prio[8] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
        std::vector<VkDeviceQueueCreateInfo> qcis;
        for (uint32_t i = 0; i < n && i < 32; ++i) {
            if (!perFamily[i]) continue;
            VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
            qci.queueFamilyIndex = i;
            qci.queueCount = perFamily[i];
            qci.pQueuePriorities = prio;
            qcis.push_back(qci);
            if ((i != queueFamily || perFamily[i] > 1) && !(videoOn && i == encodeFamily && encodeBase == 0)) sharingFamilies.push_back(i);
        }
        if (sharingFamilies.size() == 1 && sharingFamilies[0] == queueFamily) sharingFamilies.clear();   // extra queues share the main family
        else if (!sharingFamilies.empty() && std::find(sharingFamilies.begin(), sharingFamilies.end(), queueFamily) == sharingFamilies.end()) sharingFamilies.push_back(queueFamily);
        enableVulkanCapsFeatures(phys, e2, e11, e12, e13, dext);   // S3_VK_CAPS_FEATURES only (manifest_vk.cpp)
        VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dci.pNext = &e2;
        dci.queueCreateInfoCount = uint32_t(qcis.size());
        dci.pQueueCreateInfos = qcis.data();
        dci.enabledExtensionCount = uint32_t(dext.size());
        dci.ppEnabledExtensionNames = dext.data();
        VK_CHECK(vkCreateDevice(phys, &dci, nullptr, &dev));
        vkGetDeviceQueue(dev, queueFamily, 0, &queue);
        encodeQueues.resize(nEncodeQueues);
        for (uint32_t i = 0; i < nEncodeQueues; ++i) vkGetDeviceQueue(dev, encodeFamily, std::min(encodeBase + i, perFamily[encodeFamily] - 1), &encodeQueues[i]);
        encodeQueueMutexes.reset(new std::mutex[std::max(1u, nEncodeQueues)]);

        // ---- shared objects
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 512}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1024}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2048}, {VK_DESCRIPTOR_TYPE_SAMPLER, 256}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 256}};
        VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        dpi.maxSets = 1024;
        dpi.poolSizeCount = 5;
        dpi.pPoolSizes = sizes;
        VK_CHECK(vkCreateDescriptorPool(dev, &dpi, nullptr, &descPool));

        VkSemaphoreTypeCreateInfo sti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        sti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkExportSemaphoreCreateInfo esi{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO};
        esi.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT;
        if (exportOn) sti.pNext = &esi;
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        sci.pNext = &sti;
        VK_CHECK(vkCreateSemaphore(dev, &sci, nullptr, &timeline));
        for (int q = 1; q < 3; ++q) {
            if (!extra[q].on) continue;
            vkGetDeviceQueue(dev, extra[q].family, extra[q].index, &extra[q].queue);
            VK_CHECK(vkCreateSemaphore(dev, &sci, nullptr, &extra[q].timeline));
            fprintf(stderr, "[vulkan] %s queue: family %u index %u%s\n", q == 1 ? "copy" : "compute", extra[q].family, extra[q].index,
                    sharingFamilies.empty() ? "" : " (resources shared concurrently)");
        }

        bool tsOk = props.limits.timestampComputeAndGraphics && qf[queueFamily].timestampValidBits > 0;
        if (tsOk) {
            VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qpi.queryCount = kMaxTimestamps;
            VK_CHECK(vkCreateQueryPool(dev, &qpi, nullptr, &tsPool));
        }

        VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        cpi.queueFamilyIndex = queueFamily;
        VK_CHECK(vkCreateCommandPool(dev, &cpi, nullptr, &uploadPool));

        // ---- caps
        auto fmtHas = [&](VkFormat f, VkFormatFeatureFlags bits) {
            VkFormatProperties fp;
            vkGetPhysicalDeviceFormatProperties(phys, f, &fp);
            return (fp.optimalTilingFeatures & bits) == bits;
        };
        auto msaa4 = [&](VkFormat f) {
            VkImageFormatProperties ip;
            if (vkGetPhysicalDeviceImageFormatProperties(phys, f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0, &ip) != VK_SUCCESS) return false;
            return (ip.sampleCounts & VK_SAMPLE_COUNT_4_BIT) != 0;
        };
        caps_.backend = "vulkan";
        char buf[512];
        uint32_t dv = props.driverVersion;
        uint32_t dmaj = VK_API_VERSION_MAJOR(dv), dmin = VK_API_VERSION_MINOR(dv), dpat = VK_API_VERSION_PATCH(dv);
        if (props.vendorID == 0x10de) { dmaj = dv >> 22; dmin = (dv >> 14) & 0xff; dpat = (dv >> 6) & 0xff; }   // NVIDIA's own packing
        snprintf(buf, sizeof buf, "%s (driver %u.%u.%u, api %u.%u.%u)%s", props.deviceName, dmaj, dmin,
                 dpat, VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion),
                 validation ? " +validation+sync" : "");
        caps_.adapter = buf;
        caps_.timestamps = tsOk;
        VkPhysicalDeviceIDProperties idp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        p2.pNext = &idp;
        vkGetPhysicalDeviceProperties2(phys, &p2);
        memcpy(caps_.deviceUUID, idp.deviceUUID, 16);
        caps_.float32Blend = fmtHas(VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT);
        caps_.rg32FloatMsaa = msaa4(VK_FORMAT_R32G32_SFLOAT);
        caps_.maxStorageBufferBindingSize = props.limits.maxStorageBufferRange;
        caps_.maxColorAttachmentBytesPerSample = 0;
        caps_.copyQueue = extra[1].on;
        caps_.computeQueue = extra[2].on;
        {   // Multisample counts: the device limits for colour, integer colour and depth attachments and loads, and the
            // image-format sample counts of every forward-target format (attachment + sampled usage).
            VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
            VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
            p2.pNext = &p12;
            vkGetPhysicalDeviceProperties2(phys, &p2);
            const VkPhysicalDeviceLimits& L = props.limits;
            uint32_t mask = L.framebufferColorSampleCounts & L.framebufferDepthSampleCounts & p12.framebufferIntegerColorSampleCounts &
                            L.sampledImageColorSampleCounts & L.sampledImageIntegerSampleCounts & L.sampledImageDepthSampleCounts;
            const bool manifest = getenv("S3_VK_MANIFEST") != nullptr;
            if (manifest)
                fprintf(stderr, "[vulkan][manifest] samples limits: framebufferColor=0x%x framebufferIntegerColor=0x%x framebufferDepth=0x%x sampledColor=0x%x sampledInteger=0x%x sampledDepth=0x%x storageImage=0x%x (bit value = count)\n",
                        L.framebufferColorSampleCounts, p12.framebufferIntegerColorSampleCounts, L.framebufferDepthSampleCounts, L.sampledImageColorSampleCounts,
                        L.sampledImageIntegerSampleCounts, L.sampledImageDepthSampleCounts, L.storageImageSampleCounts);
            const VkImageUsageFlags CA = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, DA = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            const struct { const char* name; VkFormat f; VkImageUsageFlags u; bool forward; } sf[] = {
                {"rgba16float", VK_FORMAT_R16G16B16A16_SFLOAT, CA, true}, {"rg16uint", VK_FORMAT_R16G16_UINT, CA, true}, {"r8unorm", VK_FORMAT_R8_UNORM, CA, true},
                {"depth32float", VK_FORMAT_D32_SFLOAT, DA, true}, {"rg32float", VK_FORMAT_R32G32_SFLOAT, CA, false}, {"r32uint", VK_FORMAT_R32_UINT, CA, false},
                {"rgba8unorm", VK_FORMAT_R8G8B8A8_UNORM, CA, false}, {"rgba32float", VK_FORMAT_R32G32B32A32_SFLOAT, CA, false}};
            for (auto& f : sf) {
                VkImageFormatProperties ip{};
                const uint32_t c = vkGetPhysicalDeviceImageFormatProperties(phys, f.f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, f.u, 0, &ip) == VK_SUCCESS ? uint32_t(ip.sampleCounts) : 0u;
                if (f.forward) mask &= c;
                if (manifest) fprintf(stderr, "[vulkan][manifest] samples format %-12s sampleCounts=0x%x (2x=%d 4x=%d 8x=%d 16x=%d)%s\n", f.name, c, (c & 2) != 0, (c & 4) != 0, (c & 8) != 0,
                                      (c & 16) != 0, f.forward ? " forward target" : "");
            }
            caps_.sampleCounts = mask & (1 | 4 | 8);   // the counts the renderer has shader variants for
            if (manifest) fprintf(stderr, "[vulkan][manifest] samples caps.sampleCounts=0x%x (8x %s)\n", caps_.sampleCounts, (caps_.sampleCounts & 8) ? "available" : "absent");
        }
        caps_.maxPushConstantBytes = props.limits.maxPushConstantsSize;   // draws workstream
        caps_.maxBindingArrayCount = bindingArrays ? std::min(props.limits.maxPerStageDescriptorSampledImages, props.limits.maxDescriptorSetSampledImages) : 0;
        if (getenv("S3_VK_MANIFEST")) printVulkanManifest(phys);   // rhi/vulkan/manifest_vk.cpp
    }

    ~VkDeviceImpl() override {
        vkDeviceWaitIdle(dev);
        if (getenv("S3_SYNC_STATS"))
            fprintf(stderr, "[vulkan][sync] mode=%s passes=%llu without-barrier=%llu barrier-calls=%llu memory-barriers=%llu image-barriers=%llu\n", derived ? "derived" : "full",
                    (unsigned long long)syncCounters.passes, (unsigned long long)syncCounters.passesWithoutBarrier, (unsigned long long)syncCounters.calls,
                    (unsigned long long)syncCounters.memoryBarriers, (unsigned long long)syncCounters.imageBarriers);
        // Spike: the process exits right after; objects are reclaimed with the device.
    }

    const Caps& caps() const override { return caps_; }

    uint32_t findMemory(uint32_t typeBits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags fallback) {
        for (VkMemoryPropertyFlags flags : {want, fallback})
            for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i)
                if ((typeBits & (1u << i)) && (memProps.memoryTypes[i].propertyFlags & flags) == flags) return i;
        fprintf(stderr, "[vulkan] no memory type\n");
        abort();
    }

    Texture* createTexture(const TextureDesc& d) override {
        auto* t = new VkTextureImpl;
        t->desc = d;
        const FormatInfo& fi = formatInfo(d.format);
        t->aspect = fi.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = toVk(d.format);
        ci.extent = {d.width, d.height, 1};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = VkSampleCountFlagBits(d.sampleCount);   // 1, 4 or 8: the flag bit values are the counts
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        if (d.usage & kTexRenderAttachment) ci.usage |= fi.depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (d.usage & kTexSampled) ci.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        if (d.usage & kTexStorage) ci.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        if (d.usage & kTexCopySrc) ci.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (d.usage & kTexCopyDst) ci.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!sharingFamilies.empty()) {   // rhi-caps: extra queues of other families touch it without ownership transfers
            ci.sharingMode = VK_SHARING_MODE_CONCURRENT;
            ci.queueFamilyIndexCount = uint32_t(sharingFamilies.size());
            ci.pQueueFamilyIndices = sharingFamilies.data();
        }
        VK_CHECK(vkCreateImage(dev, &ci, nullptr, &t->image));
        VkMemoryRequirements mr;
        vkGetImageMemoryRequirements(dev, t->image, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = findMemory(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        VK_CHECK(vkAllocateMemory(dev, &ai, nullptr, &t->memory));
        VK_CHECK(vkBindImageMemory(dev, t->image, t->memory, 0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = t->image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = ci.format;
        vi.subresourceRange = {t->aspect, 0, 1, 0, 1};
        VK_CHECK(vkCreateImageView(dev, &vi, nullptr, &t->view));
        if (d.usage & kTexSampled) t->rest = fi.depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        else if (d.usage & kTexCopySrc) t->rest = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        else t->rest = fi.depth ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        if (d.usage & kTexStorage) {
            // Storage writes need GENERAL (sampling and copies accept it). A storage texture may be first touched through a
            // binding, which moves no layout, so it enters GENERAL now, ahead of the next submission.
            t->rest = VK_IMAGE_LAYOUT_GENERAL;
            ensureUpload();
            VkEncoderImpl tmp;
            tmp.dev = this;
            tmp.cmd = uploadCmd;
            tmp.transition(t, VK_IMAGE_LAYOUT_GENERAL, true);
        }
        t->bytes = uint64_t(d.width) * d.height * d.sampleCount * fi.bytesPerTexel;
        stats.textureBytes += t->bytes;
        stats.peakTextureBytes = std::max(stats.peakTextureBytes, stats.textureBytes);
        return t;
    }

    VkBufferImpl* makeBuffer(uint64_t size, VkBufferUsageFlags usage, bool hostVisible, bool exported = false, bool videoSrc = false) {
        auto* b = new VkBufferImpl;
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size = size;
        ci.usage = usage;
        VkExternalMemoryBufferCreateInfo ebi{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO};
        ebi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
        if (exported) ci.pNext = &ebi;
        uint32_t families[2] = {queueFamily, encodeFamily};
        if (videoSrc) {   // read by the encode queue's copy and written by the graphics queue: no ownership transfers
            ci.sharingMode = VK_SHARING_MODE_CONCURRENT;
            ci.queueFamilyIndexCount = 2;
            ci.pQueueFamilyIndices = families;
        } else if (!sharingFamilies.empty()) {
            ci.sharingMode = VK_SHARING_MODE_CONCURRENT;
            ci.queueFamilyIndexCount = uint32_t(sharingFamilies.size());
            ci.pQueueFamilyIndices = sharingFamilies.data();
        }
        VK_CHECK(vkCreateBuffer(dev, &ci, nullptr, &b->buffer));
        VkMemoryRequirements mr;
        vkGetBufferMemoryRequirements(dev, b->buffer, &mr);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = mr.size;
        VkExportMemoryAllocateInfo emi{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO};
        VkMemoryDedicatedAllocateInfo dai{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        if (exported) {
            emi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
            dai.buffer = b->buffer;
            emi.pNext = &dai;
            ai.pNext = &emi;
        }
        b->allocationSize = mr.size;
        ai.memoryTypeIndex = hostVisible ? findMemory(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT,
                                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
                                         : findMemory(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
        VK_CHECK(vkAllocateMemory(dev, &ai, nullptr, &b->memory));
        VK_CHECK(vkBindBufferMemory(dev, b->buffer, b->memory, 0));
        if (hostVisible) VK_CHECK(vkMapMemory(dev, b->memory, 0, VK_WHOLE_SIZE, 0, &b->mapped));
        return b;
    }

    Buffer* createBuffer(const BufferDesc& d) override {
        VkBufferUsageFlags u = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (d.usage & kBufVertex) u |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        if (d.usage & kBufIndex) u |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        if (d.usage & kBufUniform) u |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        if (d.usage & kBufStorage) u |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        bool exported = (d.usage & kBufExport) && exportOn, videoSrc = (d.usage & kBufVideoSrc) && videoOn;
        if ((d.usage & kBufExport) && !exportOn) fprintf(stderr, "[vulkan] kBufExport needs DeviceOptions::exportMemory\n");
        auto* b = makeBuffer(d.size, u, (d.usage & kBufReadback) != 0, exported, videoSrc);
        b->desc = d;
        stats.bufferBytes += d.size;
        stats.peakBufferBytes = std::max(stats.peakBufferBytes, stats.bufferBytes);
        return b;
    }

    Sampler* createSampler(const SamplerDesc& d) override {
        auto* s = new VkSamplerImpl;
        VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        ci.minFilter = d.minFilter == Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        ci.magFilter = d.magFilter == Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        ci.addressModeU = d.addressU == AddressMode::Repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        ci.addressModeV = d.addressV == AddressMode::Repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        ci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        ci.maxLod = VK_LOD_CLAMP_NONE;
        VK_CHECK(vkCreateSampler(dev, &ci, nullptr, &s->sampler));
        return s;
    }

    static VkDescriptorType descType(BindingType t) {
        switch (t) {
            case BindingType::UniformBuffer: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            case BindingType::StorageBufferReadOnly:
            case BindingType::StorageBuffer: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            case BindingType::Texture: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            case BindingType::StorageTexture: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            default: return VK_DESCRIPTOR_TYPE_SAMPLER;
        }
    }
    static VkShaderStageFlags stageFlags(uint32_t vis) {
        VkShaderStageFlags f = 0;
        if (vis & kStageVertex) f |= VK_SHADER_STAGE_VERTEX_BIT;
        if (vis & kStageFragment) f |= VK_SHADER_STAGE_FRAGMENT_BIT;
        if (vis & kStageCompute) f |= VK_SHADER_STAGE_COMPUTE_BIT;
        return f;
    }

    BindGroupLayout* createBindGroupLayout(const BindGroupLayoutDesc& d) override {
        auto* l = new VkBindGroupLayoutImpl;
        l->entries.assign(d.entries.begin(), d.entries.end());
        std::vector<VkDescriptorSetLayoutBinding> bs;
        std::vector<VkDescriptorBindingFlags> flags;   // draws workstream: array bindings are partially bound
        bool anyArray = false;
        for (auto& e : d.entries) {
            bs.push_back({e.binding, descType(e.type), e.count, stageFlags(e.visibility), nullptr});
            flags.push_back(e.count > 1 ? VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT : 0);
            anyArray |= e.count > 1;
        }
        VkDescriptorSetLayoutBindingFlagsCreateInfo fi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
        fi.bindingCount = uint32_t(flags.size());
        fi.pBindingFlags = flags.data();
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        if (anyArray) ci.pNext = &fi;
        ci.bindingCount = uint32_t(bs.size());
        ci.pBindings = bs.data();
        VK_CHECK(vkCreateDescriptorSetLayout(dev, &ci, nullptr, &l->layout));
        return l;
    }

    BindGroup* createBindGroup(const BindGroupDesc& d) override {
        auto* g = new VkBindGroupImpl;
        auto* l = static_cast<VkBindGroupLayoutImpl*>(d.layout);
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = descPool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &l->layout;
        g->pool = descPool;
        VkResult ar = vkAllocateDescriptorSets(dev, &ai, &g->set);
        if (ar == VK_ERROR_OUT_OF_POOL_MEMORY || ar == VK_ERROR_FRAGMENTED_POOL) {   // draws workstream: grow by another pool
            g->pool = ai.descriptorPool = growPool(l->entries);
            ar = vkAllocateDescriptorSets(dev, &ai, &g->set);
        }
        VK_CHECK(ar);
        std::vector<VkWriteDescriptorSet> writes(d.entries.size());
        std::vector<VkDescriptorBufferInfo> bi(d.entries.size());
        std::vector<VkDescriptorImageInfo> ii(d.entries.size());
        for (size_t i = 0; i < d.entries.size(); ++i) {
            const auto& e = d.entries[i];
            const BindGroupLayoutEntry* le = nullptr;
            for (auto& x : l->entries) if (x.binding == e.binding) le = &x;
            assert(le && "bind group entry not in layout");
            auto& w = writes[i];
            w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = g->set;
            w.dstBinding = e.binding;
            w.dstArrayElement = e.arrayElement;
            w.descriptorCount = 1;
            w.descriptorType = descType(le->type);
            if ((e.buffer || e.texture) && le->count <= 1) g->res.push_back({static_cast<VkTextureImpl*>(e.texture), static_cast<VkBufferImpl*>(e.buffer), le->type, le->visibility});
            if (e.buffer) {
                bi[i] = {static_cast<VkBufferImpl*>(e.buffer)->buffer, e.offset, e.size ? e.size : VK_WHOLE_SIZE};
                w.pBufferInfo = &bi[i];
            } else if (e.texture) {
                auto* t = static_cast<VkTextureImpl*>(e.texture);
                ii[i] = {VK_NULL_HANDLE, t->view, t->rest};
                w.pImageInfo = &ii[i];
            } else {
                ii[i] = {static_cast<VkSamplerImpl*>(e.sampler)->sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
                w.pImageInfo = &ii[i];
            }
        }
        vkUpdateDescriptorSets(dev, uint32_t(writes.size()), writes.data(), 0, nullptr);
        return g;
    }

    ShaderModule* createShaderModule(const ShaderModuleDesc& d) override {
        auto* m = new VkShaderModuleImpl;
        m->entry = d.entryPoint;
        m->stage = d.stage;
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = d.code.size();
        ci.pCode = reinterpret_cast<const uint32_t*>(d.code.data());
        VK_CHECK(vkCreateShaderModule(dev, &ci, nullptr, &m->module));
        return m;
    }

    // draws workstream: when the descriptor pool runs out, bind groups come from further pools, each sized for at
    // least 16384 sets and for the layout that did not fit (a resource table can hold 10^5 descriptors).
    VkDescriptorPool growPool(const std::vector<BindGroupLayoutEntry>& entries) {
        uint32_t need[4] = {};
        for (auto& e : entries) {
            VkDescriptorType t = descType(e.type);
            need[t == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ? 0 : t == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ? 1 : t == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ? 2 : 3] += e.count;
        }
        const uint32_t kSets = 16384;
        VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, std::max(kSets, need[0])}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, std::max(kSets, need[1])},
                                        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, std::max(kSets, need[2])}, {VK_DESCRIPTOR_TYPE_SAMPLER, std::max(kSets, need[3])}};
        VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        dpi.maxSets = kSets;
        dpi.poolSizeCount = 4;
        dpi.pPoolSizes = sizes;
        VK_CHECK(vkCreateDescriptorPool(dev, &dpi, nullptr, &descPool));
        return descPool;
    }

    VkPipelineLayout makeLayout(std::span<BindGroupLayout* const> ls, uint32_t pushConstantBytes = 0) {
        std::vector<VkDescriptorSetLayout> sl;
        for (auto* l : ls) sl.push_back(static_cast<VkBindGroupLayoutImpl*>(l)->layout);
        VkPipelineLayoutCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        ci.setLayoutCount = uint32_t(sl.size());
        ci.pSetLayouts = sl.data();
        VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, pushConstantBytes};   // draws workstream
        if (pushConstantBytes) {
            ci.pushConstantRangeCount = 1;
            ci.pPushConstantRanges = &pcr;
        }
        VkPipelineLayout pl;
        VK_CHECK(vkCreatePipelineLayout(dev, &ci, nullptr, &pl));
        return pl;
    }

    RenderPipeline* createRenderPipeline(const RenderPipelineDesc& d) override {
        auto* p = new VkRenderPipelineImpl;
        p->layout = makeLayout(d.bindGroupLayouts, d.pushConstantBytes);
        auto* vs = static_cast<VkShaderModuleImpl*>(d.vertex);
        auto* fs = static_cast<VkShaderModuleImpl*>(d.fragment);
        VkPipelineShaderStageCreateInfo stages[2] = {};
        stages[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs->module, vs->entry.c_str(), nullptr};
        stages[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs->module, fs->entry.c_str(), nullptr};

        std::vector<VkVertexInputBindingDescription> vb;
        std::vector<VkVertexInputAttributeDescription> va;
        for (uint32_t i = 0; i < d.vertexBuffers.size(); ++i) {
            const auto& l = d.vertexBuffers[i];
            vb.push_back({i, l.stride, l.stepMode == StepMode::Instance ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX});
            for (auto& a : l.attributes) {
                VkFormat f = a.format == VertexFormat::Float2 ? VK_FORMAT_R32G32_SFLOAT : a.format == VertexFormat::Float3 ? VK_FORMAT_R32G32B32_SFLOAT
                           : a.format == VertexFormat::Float4 ? VK_FORMAT_R32G32B32A32_SFLOAT : VK_FORMAT_R32_UINT;
                va.push_back({a.location, i, f, a.offset});
            }
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = uint32_t(vb.size());
        vi.pVertexBindingDescriptions = vb.data();
        vi.vertexAttributeDescriptionCount = uint32_t(va.size());
        vi.pVertexAttributeDescriptions = va.data();
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = d.cullMode == CullMode::None ? VK_CULL_MODE_NONE : d.cullMode == CullMode::Back ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT;
        rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;   // with the flipped viewport, CCW in the interface's clip space
        rs.lineWidth = 1.0f;
        if (d.depth.biasConstant != 0.0f || d.depth.biasSlope != 0.0f) {
            rs.depthBiasEnable = VK_TRUE;
            rs.depthBiasConstantFactor = d.depth.biasConstant;
            rs.depthBiasSlopeFactor = d.depth.biasSlope;
            rs.depthBiasClamp = d.depth.biasClamp;
        }
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VkSampleCountFlagBits(d.sampleCount);
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        if (d.depth.format != Format::Undefined) {
            ds.depthTestEnable = VK_TRUE;
            ds.depthWriteEnable = d.depth.writeEnabled;
            ds.depthCompareOp = toVk(d.depth.compare);
        }
        std::vector<VkPipelineColorBlendAttachmentState> ba;
        std::vector<VkFormat> cf;
        for (auto& c : d.colorTargets) {
            VkPipelineColorBlendAttachmentState a{};
            a.blendEnable = c.blendEnabled;
            a.srcColorBlendFactor = toVk(c.color.src);
            a.dstColorBlendFactor = toVk(c.color.dst);
            a.colorBlendOp = toVk(c.color.op);
            a.srcAlphaBlendFactor = toVk(c.alpha.src);
            a.dstAlphaBlendFactor = toVk(c.alpha.dst);
            a.alphaBlendOp = toVk(c.alpha.op);
            a.colorWriteMask = c.writeMask;
            ba.push_back(a);
            cf.push_back(toVk(c.format));
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = uint32_t(ba.size());
        cb.pAttachments = ba.data();
        VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 2;
        dy.pDynamicStates = dyn;
        VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        ri.colorAttachmentCount = uint32_t(cf.size());
        ri.pColorAttachmentFormats = cf.data();
        ri.depthAttachmentFormat = toVk(d.depth.format);
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        ci.pNext = &ri;
        if (pipeStats) ci.flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
        ci.stageCount = 2;
        ci.pStages = stages;
        ci.pVertexInputState = &vi;
        ci.pInputAssemblyState = &ia;
        ci.pViewportState = &vp;
        ci.pRasterizationState = &rs;
        ci.pMultisampleState = &ms;
        ci.pDepthStencilState = &ds;
        ci.pColorBlendState = &cb;
        ci.pDynamicState = &dy;
        ci.layout = p->layout;
        uint32_t before = errors;
        VkResult r = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p->pipeline);
        if (r != VK_SUCCESS || errors != before) {
            fprintf(stderr, "[vulkan] render pipeline '%s' rejected (result %d, %u validation errors)\n", d.label, int(r), errors.load() - before);
            if (r != VK_SUCCESS) { delete p; return nullptr; }
        }
        if (pipeStats) printPipelineStats(p->pipeline, d.label);
        return p;
    }
    void printPipelineStats(VkPipeline pl, const char* label) {
        auto getExe = (PFN_vkGetPipelineExecutablePropertiesKHR)vkGetDeviceProcAddr(dev, "vkGetPipelineExecutablePropertiesKHR");
        auto getStats = (PFN_vkGetPipelineExecutableStatisticsKHR)vkGetDeviceProcAddr(dev, "vkGetPipelineExecutableStatisticsKHR");
        VkPipelineInfoKHR pi{VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR};
        pi.pipeline = pl;
        uint32_t n = 0;
        getExe(dev, &pi, &n, nullptr);
        std::vector<VkPipelineExecutablePropertiesKHR> ex(n, {VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR});
        getExe(dev, &pi, &n, ex.data());
        for (uint32_t i = 0; i < n; ++i) {
            if (!(ex[i].stages & VK_SHADER_STAGE_FRAGMENT_BIT) && !(ex[i].stages & VK_SHADER_STAGE_COMPUTE_BIT)) continue;
            VkPipelineExecutableInfoKHR ei{VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR};
            ei.pipeline = pl;
            ei.executableIndex = i;
            uint32_t m = 0;
            getStats(dev, &ei, &m, nullptr);
            std::vector<VkPipelineExecutableStatisticKHR> st(m, {VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR});
            getStats(dev, &ei, &m, st.data());
            std::string line;
            for (auto& x : st) {
                char b[160];
                if (x.format == VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR) snprintf(b, sizeof b, " %s=%llu", x.name, (unsigned long long)x.value.u64);
                else if (x.format == VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR) snprintf(b, sizeof b, " %s=%lld", x.name, (long long)x.value.i64);
                else if (x.format == VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_FLOAT64_KHR) snprintf(b, sizeof b, " %s=%.2f", x.name, x.value.f64);
                else snprintf(b, sizeof b, " %s=%d", x.name, int(x.value.b32));
                line += b;
            }
            fprintf(stderr, "[vulkan][pipestats] %s (%s):%s\n", label, ex[i].name, line.c_str());
        }
    }

    ComputePipeline* createComputePipeline(const ComputePipelineDesc& d) override {
        auto* p = new VkComputePipelineImpl;
        p->layout = makeLayout(d.bindGroupLayouts);
        auto* cs = static_cast<VkShaderModuleImpl*>(d.compute);
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, cs->module, cs->entry.c_str(), nullptr};
        ci.layout = p->layout;
        VkResult r = vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p->pipeline);
        if (r != VK_SUCCESS) { fprintf(stderr, "[vulkan] compute pipeline '%s' rejected (%d)\n", d.label, int(r)); delete p; return nullptr; }
        return p;
    }

    void destroy(Texture* t) override {
        auto* x = static_cast<VkTextureImpl*>(t);
        stats.textureBytes -= x->bytes;
        garbage.push_back({lastSerial, VK_NULL_HANDLE, x->memory, x->image, x->view});
        delete x;
    }
    void destroy(Buffer* b) override {
        auto* x = static_cast<VkBufferImpl*>(b);
        stats.bufferBytes -= x->desc.size;
        garbage.push_back({lastSerial, x->buffer, x->memory, VK_NULL_HANDLE, VK_NULL_HANDLE});
        delete x;
    }
    void destroy(BindGroup* g) override {
        // Descriptor sets may still be referenced by pending commands; the spike frees them only when idle.
        wait(lastMain);
        for (int q = 1; q < 3; ++q) if (extra[q].on) wait(extra[q].last);
        auto* x = static_cast<VkBindGroupImpl*>(g);
        vkFreeDescriptorSets(dev, x->pool, 1, &x->set);
        delete x;
    }

    void ensureUpload() {
        if (uploadOpen) return;
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = uploadPool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VK_CHECK(vkAllocateCommandBuffers(dev, &ai, &uploadCmd));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(uploadCmd, &bi));
        uploadOpen = true;
        // Derived: the uploads overwrite what earlier submissions may still read or write.
        if (derived) vksync::memoryBarrier(uploadCmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    }

    void writeBuffer(Buffer* b, uint64_t offset, const void* data, uint64_t size) override {
        auto* x = static_cast<VkBufferImpl*>(b);
        if (x->mapped) { memcpy(static_cast<uint8_t*>(x->mapped) + offset, data, size); return; }
        ensureUpload();
        // Two uploads to one buffer before a submit: the second copy must wait for the first (write after write).
        if (std::find(uploadDsts.begin(), uploadDsts.end(), x->buffer) != uploadDsts.end())
            vksync::memoryBarrier(uploadCmd, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        else uploadDsts.push_back(x->buffer);
        if (stagingPool) {
            uint64_t want = 65536;
            while (want < size) want *= 2;
            Staging st{};
            auto it = std::find_if(stagingFree.begin(), stagingFree.end(), [&](const Staging& f) { return f.size == want; });
            if (it != stagingFree.end()) { st = *it; stagingFree.erase(it); }
            else {
                auto* nb = makeBuffer(want, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
                st = {nb->buffer, nb->memory, nb->mapped, want};
                delete nb;
            }
            memcpy(st.mapped, data, size);
            VkBufferCopy r{0, offset, size};
            vkCmdCopyBuffer(uploadCmd, st.buffer, x->buffer, 1, &r);
            garbage.push_back({lastSerial + 1, st.buffer, st.memory, VK_NULL_HANDLE, VK_NULL_HANDLE, st.mapped, want});
            return;
        }
        auto* staging = makeBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        memcpy(staging->mapped, data, size);
        VkBufferCopy r{0, offset, size};
        vkCmdCopyBuffer(uploadCmd, staging->buffer, x->buffer, 1, &r);
        garbage.push_back({lastSerial + 1, staging->buffer, staging->memory, VK_NULL_HANDLE, VK_NULL_HANDLE});
        delete staging;
    }

    void writeTexture(Texture* t, const void* data, uint32_t bytesPerRow) override {
        auto* x = static_cast<VkTextureImpl*>(t);
        ensureUpload();
        uint64_t size = uint64_t(bytesPerRow) * x->desc.height;
        auto* staging = makeBuffer(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
        memcpy(staging->mapped, data, size);
        VkEncoderImpl tmp;
        tmp.dev = this;
        tmp.cmd = uploadCmd;
        tmp.transition(x, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, true);
        VkBufferImageCopy r{};
        r.bufferRowLength = bytesPerRow / formatInfo(x->desc.format).bytesPerTexel;
        r.imageSubresource = {x->aspect, 0, 0, 1};
        r.imageExtent = {x->desc.width, x->desc.height, 1};
        vkCmdCopyBufferToImage(uploadCmd, staging->buffer, x->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        tmp.transition(x, x->rest);
        garbage.push_back({lastSerial + 1, staging->buffer, staging->memory, VK_NULL_HANDLE, VK_NULL_HANDLE});
        delete staging;
    }

    CommandEncoder* beginCommands(QueueKind k) override {
        int q = k == QueueKind::Copy ? 1 : k == QueueKind::Compute ? 2 : 0;
        if (q == 0) return beginCommands();
        if (!extra[q].on) return nullptr;
        collect();
        auto* e = new VkEncoderImpl;
        e->dev = this;
        e->derived = derived;
        e->queue = q;
        Extra& x = extra[q];
        if (!x.free.empty()) {
            e->pool = x.free.back();
            x.free.pop_back();
            VK_CHECK(vkResetCommandPool(dev, e->pool, 0));
        } else {
            VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            cpi.queueFamilyIndex = x.family;
            VK_CHECK(vkCreateCommandPool(dev, &cpi, nullptr, &e->pool));
        }
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = e->pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VK_CHECK(vkAllocateCommandBuffers(dev, &ai, &e->cmd));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(e->cmd, &bi));
        return e;
    }

    CommandEncoder* beginCommands() override {
        collect();
        auto* e = new VkEncoderImpl;
        e->dev = this;
        e->derived = derived;
        if (!freePools.empty()) {
            e->pool = freePools.back();
            freePools.pop_back();
            VK_CHECK(vkResetCommandPool(dev, e->pool, 0));
        } else {
            VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            cpi.queueFamilyIndex = queueFamily;
            VK_CHECK(vkCreateCommandPool(dev, &cpi, nullptr, &e->pool));
        }
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = e->pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VK_CHECK(vkAllocateCommandBuffers(dev, &ai, &e->cmd));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(e->cmd, &bi));
        return e;
    }

    SubmitSerial submit(CommandEncoder* ce) override { return submit(ce, {}); }
    SubmitSerial submit(CommandEncoder* ce, std::span<const SubmitSerial> waitFor) override {
        auto* e = static_cast<VkEncoderImpl*>(ce);
        e->finish();
        VK_CHECK(vkEndCommandBuffer(e->cmd));
        // Waits on other queues' timelines (same-queue order needs none).
        std::vector<VkSemaphore> waitSems;
        std::vector<uint64_t> waitValues;
        std::vector<VkPipelineStageFlags> waitStages;
        for (SubmitSerial w : waitFor) {
            int q = queueOf(w);
            if (q == e->queue) continue;
            waitSems.push_back(q == 0 ? timeline : extra[q].timeline);
            waitValues.push_back(w);
            waitStages.push_back(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        }
        if (e->queue != 0) {   // extra queue: no uploads ride along
            SubmitSerial serial = ++lastSerial;
            Extra& x = extra[e->queue];
            VkTimelineSemaphoreSubmitInfo ts{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
            ts.waitSemaphoreValueCount = uint32_t(waitValues.size());
            ts.pWaitSemaphoreValues = waitValues.data();
            ts.signalSemaphoreValueCount = 1;
            ts.pSignalSemaphoreValues = &serial;
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            si.pNext = &ts;
            si.waitSemaphoreCount = uint32_t(waitSems.size());
            si.pWaitSemaphores = waitSems.data();
            si.pWaitDstStageMask = waitStages.data();
            si.commandBufferCount = 1;
            si.pCommandBuffers = &e->cmd;
            si.signalSemaphoreCount = 1;
            si.pSignalSemaphores = &x.timeline;
            VK_CHECK(vkQueueSubmit(x.queue, 1, &si, VK_NULL_HANDLE));
            x.busy.push_back({e->pool, serial});
            x.serials.push_back(serial);
            x.last = serial;
            delete e;
            return serial;
        }
        VkCommandBuffer cmds[2];
        uint32_t count = 0;
        if (uploadOpen) {
            // Derived: what the uploads wrote is visible to everything after them (the encoder's passes declare
            // nothing about uploads).
            if (derived) vksync::memoryBarrier(uploadCmd, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
            VK_CHECK(vkEndCommandBuffer(uploadCmd));
            cmds[count++] = uploadCmd;
        }
        cmds[count++] = e->cmd;
        SubmitSerial serial = ++lastSerial;
        lastMain = serial;
        VkTimelineSemaphoreSubmitInfo ts{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
        ts.waitSemaphoreValueCount = uint32_t(waitValues.size());
        ts.pWaitSemaphoreValues = waitValues.data();
        ts.signalSemaphoreValueCount = 1;
        ts.pSignalSemaphoreValues = &serial;
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.pNext = &ts;
        si.waitSemaphoreCount = uint32_t(waitSems.size());
        si.pWaitSemaphores = waitSems.data();
        si.pWaitDstStageMask = waitStages.data();
        si.commandBufferCount = count;
        si.pCommandBuffers = cmds;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &timeline;
        VK_CHECK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
        busyPools.push_back({e->pool, serial});
        if (uploadOpen) {
            // The upload command buffer lives in its own pool, reset once that submission is done.
            uploadSerial = serial;
            uploadOpen = false;
            uploadDsts.clear();
        }
        delete e;
        return serial;
    }
    SubmitSerial uploadSerial = 0;

    // Any thread: only waits. Resources are recycled by collect(), on the recording thread (beginCommands).
    void wait(SubmitSerial s) override {
        // Extra queues (rhi-caps) are driven from the recording thread only, so this branch may recycle.
        if (int q = (extra[1].on || extra[2].on) ? queueOf(s) : 0) {
            Extra& x = extra[q];
            if (s > x.completed) {
                VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
                wi.semaphoreCount = 1;
                wi.pSemaphores = &x.timeline;
                wi.pValues = &s;
                VK_CHECK(vkWaitSemaphores(dev, &wi, UINT64_MAX));
                x.completed = s;
            }
            collect();
            return;
        }
        if ((extra[1].on || extra[2].on) && s > lastMain) { collect(); return; }   // an extra queue's serial, already complete (and forgotten)
        if (s > completedSerial.load()) {
            VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
            wi.semaphoreCount = 1;
            wi.pSemaphores = &timeline;
            wi.pValues = &s;
            VK_CHECK(vkWaitSemaphores(dev, &wi, UINT64_MAX));
            SubmitSerial c = completedSerial.load();
            while (c < s && !completedSerial.compare_exchange_weak(c, s)) {}
        }
    }

    void collect() {
        uint64_t done = 0;
        vkGetSemaphoreCounterValue(dev, timeline, &done);
        SubmitSerial c = completedSerial.load();
        while (c < done && !completedSerial.compare_exchange_weak(c, done)) {}
        while (!busyPools.empty() && busyPools.front().serial <= completedSerial) {
            freePools.push_back(busyPools.front().pool);
            busyPools.pop_front();
        }
        if (!uploadOpen && uploadSerial && uploadSerial <= completedSerial) {
            VK_CHECK(vkResetCommandPool(dev, uploadPool, 0));
            uploadSerial = 0;
        }
        for (int q = 1; q < 3; ++q) {
            Extra& x = extra[q];
            if (!x.on) continue;
            uint64_t v = 0;
            vkGetSemaphoreCounterValue(dev, x.timeline, &v);
            x.completed = std::max(x.completed, v);
            while (!x.busy.empty() && x.busy.front().second <= x.completed) { x.free.push_back(x.busy.front().first); x.busy.pop_front(); }
            while (!x.serials.empty() && x.serials.front() <= x.completed) x.serials.pop_front();
        }
        while (!garbage.empty() && doneAll(garbage.front().serial) && !(uploadOpen && garbage.front().serial > lastMain)) {
            auto& g = garbage.front();
            if (g.poolSize) { stagingFree.push_back({g.buffer, g.memory, g.mapped, g.poolSize}); garbage.pop_front(); continue; }
            if (g.view) vkDestroyImageView(dev, g.view, nullptr);
            if (g.image) vkDestroyImage(dev, g.image, nullptr);
            if (g.buffer) vkDestroyBuffer(dev, g.buffer, nullptr);
            if (g.memory) vkFreeMemory(dev, g.memory, nullptr);
            garbage.pop_front();
        }
    }

    const void* mapRead(Buffer* b) override { return static_cast<VkBufferImpl*>(b)->mapped; }
    void unmap(Buffer*) override {}

    bool readTimestamps(std::span<uint64_t> out) override { return readTimestamps(0, out); }
    bool readTimestamps(uint32_t first, std::span<uint64_t> out) override {
        if (!tsPool || first + out.size() > kMaxTimestamps) return false;
        std::vector<uint64_t> raw(out.size() * 2);
        VkResult r = vkGetQueryPoolResults(dev, tsPool, first, uint32_t(out.size()), raw.size() * 8, raw.data(), 16, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
        if (r != VK_SUCCESS && r != VK_NOT_READY) return false;
        for (size_t i = 0; i < out.size(); ++i) out[i] = raw[2 * i + 1] ? uint64_t(double(raw[2 * i]) * tsPeriodNs) : 0;
        return true;
    }

    MemoryStats memoryStats() override {
        MemoryStats s = stats;
        if (hasMemoryBudget) {
            VkPhysicalDeviceMemoryBudgetPropertiesEXT b{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
            VkPhysicalDeviceMemoryProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
            p.pNext = &b;
            vkGetPhysicalDeviceMemoryProperties2(phys, &p);
            for (uint32_t i = 0; i < p.memoryProperties.memoryHeapCount; ++i) s.driverBytes += b.heapUsage[i];
        }
        return s;
    }
    uint32_t errorCount() override { return errors; }

    bool videoMaint1 = false;
    bool exportMemory(Buffer* b, ExportedMemory& out) override {
        auto* x = static_cast<VkBufferImpl*>(b);
        if (!exportOn || !(x->desc.usage & kBufExport)) return false;
        VkMemoryGetFdInfoKHR gi{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR};
        gi.memory = x->memory;
        gi.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
        auto getFd = (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(dev, "vkGetMemoryFdKHR");
        if (!getFd || getFd(dev, &gi, &out.fd) != VK_SUCCESS) return false;
        out.size = x->allocationSize;
        out.dedicated = true;
        return true;
    }
    int exportTimeline() override {
        if (!exportOn) return -1;
        VkSemaphoreGetFdInfoKHR gi{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR};
        gi.semaphore = timeline;
        gi.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT;
        auto getFd = (PFN_vkGetSemaphoreFdKHR)vkGetDeviceProcAddr(dev, "vkGetSemaphoreFdKHR");
        int fd = -1;
        if (!getFd || getFd(dev, &gi, &fd) != VK_SUCCESS) return -1;
        return fd;
    }
    static VkBuffer nativeBuffer(Buffer* b) { return static_cast<VkBufferImpl*>(b)->buffer; }
    VideoEncoder* createVideoEncoder(const VideoEncoderDesc& d) override {
        if (!videoOn) return nullptr;
        vkx::VideoContext c;
        c.instance = instance;
        c.phys = phys;
        c.dev = dev;
        c.graphicsFamily = queueFamily;
        c.encodeFamily = encodeFamily;
        const uint32_t q = nextEncodeQueue++ % uint32_t(encodeQueues.size());
        c.encodeQueue = encodeQueues[q];
        c.timeline = timeline;
        c.queueMutex = &encodeQueueMutexes[q];
        c.memProps = &memProps;
        c.nativeBuffer = &VkDeviceImpl::nativeBuffer;
        return vkx::createVideoEncoder(c, d);
    }
};

// S3_SYNC_DROP=1 (negative control): states advance but no barrier is recorded; synchronization validation must object.
void VkEncoderImpl::emitBatch() {
    static const bool drop = getenv("S3_SYNC_DROP") != nullptr;
    if (!drop) {
        // On an extra queue, earlier uses by other queues are ordered by the semaphore the submission waits on; a
        // barrier here may only name this queue's stages, so foreign source stages become ALL_COMMANDS (this queue's
        // earlier work) and their attachment accesses are dropped.
        if (queue == 1) batch.emit(cmd, dev->syncCounters, VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        else if (queue == 2)
            batch.emit(cmd, dev->syncCounters, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT,
                       VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_UNIFORM_READ_BIT |
                           VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        else batch.emit(cmd, dev->syncCounters);
        return;
    }
    vksync::Counters ignored;
    batch.emitDry(ignored);
}

void VkEncoderImpl::finish() {
    if (derived && hostReadPending) {   // copies into CPU-readable buffers are read after wait()
        vksync::memoryBarrier(cmd, VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
        hostReadPending = false;
    }
}

void VkRenderPassImpl::setBindGroup(uint32_t index, BindGroup* g) {
    if (enc->derived && std::find(declared.begin(), declared.end(), g) == declared.end()) {
        enc->dev->errors++;
        fprintf(stderr, "[vulkan][sync] render pass sets a bind group it did not declare (RenderPassDesc::bindGroups)\n");
    }
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, index, 1, &static_cast<VkBindGroupImpl*>(g)->set, 0, nullptr);
}
void VkComputePassImpl::setBindGroup(uint32_t index, BindGroup* g) {
    if (enc->derived && std::find(declared.begin(), declared.end(), g) == declared.end()) {
        enc->dev->errors++;
        fprintf(stderr, "[vulkan][sync] compute pass sets a bind group it did not declare (ComputePassDesc::bindGroups)\n");
    }
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, index, 1, &static_cast<VkBindGroupImpl*>(g)->set, 0, nullptr);
}

RenderPass* VkEncoderImpl::beginRenderPass(const RenderPassDesc& d) {
    if (derived) {
        // Attachments and declared bind groups -> one batched barrier; layouts move only when a use needs another.
        constexpr VkPipelineStageFlags2 kColor = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        constexpr VkPipelineStageFlags2 kDepth = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        for (const auto& c : d.color) {
            bool load = c.load == LoadOp::Load;
            useTexture(static_cast<VkTextureImpl*>(c.texture), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kColor,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | (load ? VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT : 0), true, !load);
            if (c.resolveTarget)
                useTexture(static_cast<VkTextureImpl*>(c.resolveTarget), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kColor, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, true, true);
        }
        if (d.depth.texture) {
            auto* t = static_cast<VkTextureImpl*>(d.depth.texture);
            if (d.depth.readOnly) useTexture(t, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, kDepth, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, false, false);
            else {
                bool load = d.depth.load == LoadOp::Load;
                useTexture(t, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepth, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, true, !load);
            }
        }
        useGroups(d.bindGroups, kStageVertex | kStageFragment);
        emitBatch();
    } else {
        fullBarrier();
    }
    rp = VkRenderPassImpl{};
    rp.enc = this;
    rp.cmd = cmd;
    rp.declared.assign(d.bindGroups.begin(), d.bindGroups.end());
    VkRenderingAttachmentInfo colors[8] = {};
    uint32_t w = 0, h = 0;
    for (size_t i = 0; i < d.color.size(); ++i) {
        const auto& c = d.color[i];
        auto* t = static_cast<VkTextureImpl*>(c.texture);
        if (!derived) transition(t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, c.load != LoadOp::Load);
        rp.attachments.push_back(t);
        auto& a = colors[i];
        a.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        a.imageView = t->view;
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = c.load == LoadOp::Clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : c.load == LoadOp::Load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        a.storeOp = c.store == StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        if (formatInfo(t->desc.format).integer) {
            for (int k = 0; k < 4; ++k) a.clearValue.color.uint32[k] = uint32_t(c.clear[k]);
        } else {
            for (int k = 0; k < 4; ++k) a.clearValue.color.float32[k] = float(c.clear[k]);
        }
        if (c.resolveTarget) {
            auto* r = static_cast<VkTextureImpl*>(c.resolveTarget);
            if (!derived) transition(r, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, true);
            rp.attachments.push_back(r);
            a.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            a.resolveImageView = r->view;
            a.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        w = t->desc.width;
        h = t->desc.height;
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (d.depth.texture) {
        auto* t = static_cast<VkTextureImpl*>(d.depth.texture);
        VkImageLayout l = d.depth.readOnly ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        if (!derived) transition(t, l, !d.depth.readOnly && d.depth.load != LoadOp::Load);
        rp.attachments.push_back(t);
        depth.imageView = t->view;
        depth.imageLayout = l;
        depth.loadOp = d.depth.readOnly ? VK_ATTACHMENT_LOAD_OP_LOAD
                     : d.depth.load == LoadOp::Clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : d.depth.load == LoadOp::Load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        depth.storeOp = d.depth.readOnly ? VK_ATTACHMENT_STORE_OP_NONE : d.depth.store == StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth.clearValue.depthStencil = {d.depth.clear, 0};
        w = t->desc.width;
        h = t->desc.height;
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {w, h}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = uint32_t(d.color.size());
    ri.pColorAttachments = colors;
    ri.pDepthAttachment = d.depth.texture ? &depth : nullptr;
    vkCmdBeginRendering(cmd, &ri);
    rp.width = w;
    rp.height = h;
    rp.setViewport(0, 0, float(w), float(h), 0, 1);
    rp.setScissor(0, 0, w, h);
    return &rp;
}

void VkRenderPassImpl::end() {
    vkCmdEndRendering(cmd);
    if (enc->derived) return;   // the next user's declaration decides the barrier and the layout
    for (auto* t : attachments) enc->transition(t, t->rest);
    enc->fullBarrier();
}
void VkComputePassImpl::end() { if (!enc->derived) enc->fullBarrier(); }

// Queue-family ownership transfer of an exported buffer to / from the importing API (VK_KHR_external_memory, issue 4:
// the special queue family VK_QUEUE_FAMILY_EXTERNAL carries the cache maintenance a hand-off between APIs needs).
void VkEncoderImpl::ownership(Buffer* b, bool release) {
    VkBufferMemoryBarrier2 bb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    if (release) {
        bb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        bb.srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        bb.srcQueueFamilyIndex = dev->queueFamily;
        bb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
    } else {
        bb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        bb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        bb.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        bb.dstQueueFamilyIndex = dev->queueFamily;
    }
    bb.buffer = static_cast<VkBufferImpl*>(b)->buffer;
    bb.size = VK_WHOLE_SIZE;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.bufferMemoryBarrierCount = 1;
    di.pBufferMemoryBarriers = &bb;
    vkCmdPipelineBarrier2(cmd, &di);
}

void VkEncoderImpl::writeTimestamp(uint32_t index) {
    if (!dev->tsPool || index >= kMaxTimestamps) return;
    // Each query is reset just before it is written, so frames in flight can own disjoint ranges of the pool.
    vkCmdResetQueryPool(cmd, dev->tsPool, index, 1);
    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, dev->tsPool, index);
}

} // namespace

std::unique_ptr<Device> createVulkanDevice(const DeviceOptions& opt) { return std::make_unique<VkDeviceImpl>(opt); }

} // namespace rhi
