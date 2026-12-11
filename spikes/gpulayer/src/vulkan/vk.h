// The Vulkan 1.4 backend of palladion/gpu/gpu.h: the objects device_vk.cpp (device, memory, table, submission,
// completion) and record_vk.cpp (recorders, lists, passes, the legacy binder) share. Internal to spikes/gpulayer.
//
// Where Vulkan meets the interface:
//  * Memory: an Arena is one VkBuffer (storage, transfer, indirect, index, uniform, device address) on its own
//    VkDeviceMemory, mapped for life when its class is. Stream goes to a device-local host-visible type when the device
//    maps all of its VRAM (resizable BAR: Caps::deviceLocalMapped), else to coherent host memory; PGL_VK_STREAM=bar|host
//    overrides. Readback is host-visible, coherent and (where offered) cached, so no flush or invalidate is needed.
//  * Binding: every pipeline shares one VkPipelineLayout: kMaxPushBytes of push constants visible to every stage, and
//    set 0, the global table, as Slang's DescriptorHandle lowers it by default (BindlessDescriptorOptions.VkMutable):
//    samplers at binding 0, sampled and storage images at binding 2, a VK_EXT_mutable_descriptor_type binding of
//    {SAMPLED_IMAGE, STORAGE_IMAGE} (one index space for both, so a handle is its slot). Both bindings are
//    update-after-bind, partially bound and updatable while unused-pending, so a texture made while lists are in flight
//    needs no rebinding. Slot 0 of each is never written: a handle of 0 is "none".
//  * Images live in VK_IMAGE_LAYOUT_GENERAL from creation on: the UNDEFINED -> GENERAL transition is recorded at the
//    head of the next submission (a texture is created before any list that uses it is submitted), and nothing changes
//    a layout afterwards (VK_KHR_unified_image_layouts makes GENERAL optimal where the device has it).
//  * Synchronisation: detail::ListSync per list (one vkCmdPipelineBarrier2 with one global VkMemoryBarrier2 per derived
//    barrier, never a buffer or image barrier: the derivation counts on a barrier covering every earlier write of its
//    source stages), joined at submit by a small command buffer placed immediately ahead of the list in the same
//    vkQueueSubmit2. A list's pins (Resident, SharedDerived) are released when the list is recycled after its
//    submission completed; destroying a pinned Region or Texture waits for its pins as well as for its serial.
//  * Completion: one timeline semaphore whose value is the serial; a lost device fails every submission not yet seen
//    complete. A watchdog aborts after kStallBound with work outstanding and no progress, naming the oldest serial.
#pragma once

#include <vulkan/vulkan.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "common/base.h"

namespace palladion::gpu::vk {

using detail::Dep;
using detail::ListSync;
using detail::RegionBase;
using detail::TextureBase;
using detail::UseRec;

class Dev;
class VList;
class VRecorder;

// ---------------------------------------------------------------------------------------------------------------------
// Resources
// ---------------------------------------------------------------------------------------------------------------------

struct VArena final : Arena {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint32_t memoryType = 0;
};

struct VRegion final : RegionBase {};

struct VTexture final : TextureBase {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    uint32_t sampledSlot = 0, storageSlot = 0;
};

struct VSampler final : Sampler {
    VkSampler sampler = VK_NULL_HANDLE;
    uint32_t slot = 0;
};

struct VCompute final : ComputePipeline {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;  // the device's (not owned), or a legacy pipeline's own
    bool legacy = false;
    std::vector<VkDescriptorSetLayout> setLayouts;      // legacy: group g's
    std::vector<std::vector<legacy::Kind>> groups;      // legacy: group g's kinds
    std::string label;
};

struct VRender final : RenderPipeline {
    VkPipeline pipeline = VK_NULL_HANDLE;
    std::string label;
};

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

struct VComputePass final : ComputePass {
    VList* list = nullptr;
    void dispatch(ComputePipeline*, const void* push, uint32_t pushBytes, uint32_t x, uint32_t y, uint32_t z) override;
    void dispatchIndirect(ComputePipeline*, const void* push, uint32_t pushBytes, Region* args, uint64_t offset) override;
    void end() override;
};

struct VRenderPass final : RenderPass {
    VList* list = nullptr;
    VkPipeline bound = VK_NULL_HANDLE;
    void draw(RenderPipeline*, const void* push, uint32_t pushBytes, uint32_t vertexCount, uint32_t instanceCount,
              uint32_t firstVertex, uint32_t firstInstance) override;
    void drawIndexed(RenderPipeline*, const void* push, uint32_t pushBytes, Arena* index, uint64_t offset,
                     uint32_t indexCount, uint32_t instanceCount, int32_t baseVertex, uint32_t firstInstance) override;
    void drawIndirect(RenderPipeline*, const void* push, uint32_t pushBytes, Region* args, uint64_t offset) override;
    void end() override;
    bool bind(RenderPipeline*, const void* push, uint32_t pushBytes);
};

struct VNativePass final : NativePass {
    VList* list = nullptr;
    void* encoder() override;
    void end() override;
};

class VList final : public CommandList {
public:
    VList(Dev& d, VRecorder& r, VkCommandBuffer c) : dev(d), rec(r), cmd(c) {}
    enum State : uint8_t { Idle, Recording, Ended, Submitted };

    Dev& dev;
    VRecorder& rec;
    VkCommandBuffer cmd;
    ListSync sync;
    std::atomic<SubmitSerial> serial{0};
    std::atomic<uint8_t> state{Idle};
    std::string label;

    // Recording state.
    enum Open : uint8_t { None, Compute, Render, Native };
    Open open = None;
    VkPipeline boundCompute = VK_NULL_HANDLE;
    bool tableCompute = false, tableGraphics = false;  // the global table bound at that bind point
    uint32_t hostStages = 0, hostAccess = 0;           // GPU writes the host reads after the list (Readback regions)
    std::vector<UseRec> recs;
    std::vector<std::pair<VkDescriptorPool, VkDescriptorSet>> legacySets;  // freed when the list is recycled
    VComputePass compute;
    VRenderPass render;
    VNativePass native;

    void start(const char* label);
    void recycle();
    // Derives and records the barrier before a pass with these uses (the derived path), and notes readback writes.
    void beginPass(std::span<const Use> uses, const char* label);
    void barrier(const Dep&);
    void bindTable(VkPipelineBindPoint);
    void push(const void* data, uint32_t bytes);
    bool closed(const char* what);

    ComputePass* beginCompute(const PassDesc&) override;
    RenderPass* beginRender(const RenderPassDesc&) override;
    NativePass* beginNative(const PassDesc&) override;
    void copy(Arena* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) override;
    void copy(Region* src, uint64_t srcOffset, Region* dst, uint64_t dstOffset, uint64_t size) override;
    void copy(Texture* src, Region* dst, uint64_t dstOffset, uint32_t bytesPerRow) override;
    void fill(Region*, uint64_t offset, uint64_t size, uint32_t value) override;
    void handOff(Texture*) override;
    void takeBack(Texture*) override;
    void end() override;

    // The copies, after their pass's barrier.
    void recordCopy(VArena* src, uint64_t srcOffset, VArena* dst, uint64_t dstOffset, uint64_t size);
    bool recordCopy(VTexture* src, VArena* dst, uint64_t dstOffset, uint32_t bytesPerRow, uint64_t room);
};

class VRecorder final : public Recorder {
public:
    VRecorder(Dev& d, VkCommandPool p) : dev(d), pool(p) {}
    ~VRecorder() override;
    CommandList* begin(const char* label) override;
    // Legacy groups (legacy.h): sets from the recorder's own pools, freed set by set when their list is recycled.
    VkDescriptorSet allocate(VkDescriptorSetLayout, VkDescriptorPool& from);

    Dev& dev;
    VkCommandPool pool;
    std::vector<std::unique_ptr<VList>> lists;
    std::vector<VkDescriptorPool> descPools;
};

// ---------------------------------------------------------------------------------------------------------------------
// The watchdog's clock (cpp/rhi/src/common.h, copied: the spike links nothing of production)
// ---------------------------------------------------------------------------------------------------------------------

constexpr std::chrono::seconds kStallBound{20};
class StallClock {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr Clock::duration kObservedGap = std::chrono::seconds(2);
    bool observe(uint64_t progress, bool outstanding, Clock::time_point now, Clock::duration bound = kStallBound) {
        const Clock::duration gap = seen_ ? now - last_ : Clock::duration{};
        const bool wasOutstanding = outstanding_;
        seen_ = true;
        last_ = now;
        outstanding_ = outstanding;
        if (!outstanding || !wasOutstanding || progress != progress_) {
            progress_ = progress;
            stalled_ = {};
            return false;
        }
        if (gap <= kObservedGap) stalled_ += gap;
        return stalled_ >= bound;
    }
    Clock::duration stalled() const { return stalled_; }

private:
    bool seen_ = false, outstanding_ = false;
    uint64_t progress_ = 0;
    Clock::time_point last_{};
    Clock::duration stalled_{};
};

// ---------------------------------------------------------------------------------------------------------------------
// The device
// ---------------------------------------------------------------------------------------------------------------------

// Gpu stage and access bits (src/common/sync.h) as Vulkan's.
VkPipelineStageFlags2 vkStages(uint32_t stages);
VkAccessFlags2 vkAccess(uint32_t access);

class Dev final : public detail::DeviceBase, public legacy::Binder {
public:
    Dev() = default;
    ~Dev() override;
    bool init(const DeviceOptions&);

    // Errors: every validation message and every refusal, counted and sent to DeviceOptions::onError.
    std::function<void(const char*)> onError;
    std::atomic<uint32_t> errors{0};
    void report(const char* format, ...) __attribute__((format(printf, 2, 3)));

    Caps caps_;
    SyncMode mode = SyncMode::Derived;
    bool validation = false;

    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    PFN_vkSetDebugUtilsObjectNameEXT setObjectName = nullptr;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceMemoryProperties memProps{};
    VkDeviceSize maxAllocation = 0, maxBuffer = 0;
    void name(VkObjectType, uint64_t handle, const char* label);

    // Memory classes: the memory type each uses, and whether it is mapped.
    struct Placement {
        uint32_t type = 0;
        bool mapped = false;
    };
    Placement placement[4];  // by Memory

    // The global table (descriptor indexing).
    VkDescriptorSetLayout tableLayout = VK_NULL_HANDLE;
    VkDescriptorPool tablePool = VK_NULL_HANDLE;
    VkDescriptorSet tableSet = VK_NULL_HANDLE;
    VkPipelineLayout pipeLayout = VK_NULL_HANDLE;
    uint32_t imageSlots = 0, samplerSlots = 0;
    std::mutex tableMutex;
    std::vector<uint32_t> freeImages, freeSamplers;
    uint32_t nextImage = 1, nextSampler = 1;
    uint32_t takeSlot(bool image);
    void writeImage(uint32_t slot, VkImageView, VkDescriptorType);
    void releaseSlot(bool image, uint32_t slot);

    VkPipelineCache pipelineCache = VK_NULL_HANDLE;
    std::string cachePath;

    // Submission (one submitter; the mutex keeps it safe should two threads submit anyway).
    std::mutex submitMutex;
    VkCommandPool auxPool = VK_NULL_HANDLE;  // small command buffers: joins, timestamps, initial layouts
    std::vector<VkCommandBuffer> auxFree;    // guarded by auxMutex
    std::mutex auxMutex;
    std::atomic<bool> publishPending{false};
    struct InFlight {
        SubmitSerial serial = 0;
        std::vector<VkCommandBuffer> aux;
        uint32_t query = ~0u;  // the first of its two timestamps
    };
    std::mutex collectMutex;
    std::deque<InFlight> inflight;  // guarded by collectMutex

    // Images made since the last submission: their UNDEFINED -> GENERAL transition leads the next one.
    struct ImageInit {
        VTexture* texture;
        VkImage image;
        VkImageAspectFlags aspect;
    };
    std::mutex pendingMutex;
    std::vector<ImageInit> pendingImages;

    // Serials.
    VkSemaphore timeline = VK_NULL_HANDLE;
    mutable std::mutex serialMutex;
    SubmitSerial lastSerial = 0;  // guarded by serialMutex
    std::atomic<SubmitSerial> completedSerial{0};
    std::atomic<bool> lost{false};
    std::atomic<SubmitSerial> lostAfter{0};  // with lost: every submission after it failed
    void markLost(const char* where);
    SubmitSerial refresh();  // reads the timeline (a host observation validation counts as a wait)
    void advance(SubmitSerial);
    void collect();
    bool waitValue(SubmitSerial, uint64_t timeoutNs);

    // Timestamps: two per submission, read when the submission is collected.
    VkQueryPool queryPool = VK_NULL_HANDLE;
    static constexpr uint32_t kTimedSlots = 1024;
    double tsPeriod = 1.0;
    uint64_t tsMask = ~0ull;
    struct Timed {
        SubmitSerial serial = 0;
        uint64_t start = 0, end = 0;
        bool ok = false;
    };
    std::vector<Timed> timed;  // by serial % kTimedSlots; guarded by collectMutex

    // Deferred destruction: released once every submission made before the destroy call has completed.
    struct Garbage {
        SubmitSerial serial;
        std::function<void()> release;
        const std::atomic<uint32_t>* pins = nullptr;  // also waits for these to reach 0 (a pinned Region or Texture)
    };
    std::mutex garbageMutex;
    std::deque<Garbage> garbage;
    void later(std::function<void()> fn, const std::atomic<uint32_t>* pins = nullptr);

    // Live objects, released at device destruction (validation reports objects a device outlives).
    std::mutex liveMutex;
    std::unordered_set<VArena*> arenas;
    std::unordered_set<VRegion*> regions;
    std::unordered_set<VTexture*> textures;
    std::unordered_set<VSampler*> samplers;
    std::unordered_set<VCompute*> computes;
    std::unordered_set<VRender*> renders;
    void release(VArena*);
    void release(VTexture*);
    void release(VSampler*);
    void release(VCompute*);
    void release(VRender*);

    // notifyCompleted
    std::mutex notifyMutex;
    std::condition_variable notifyCv;
    std::multimap<SubmitSerial, std::function<void(SubmitOutcome)>> callbacks;
    bool stopping = false;
    std::thread notifier;
    void notifyLoop();

    // The watchdog.
    std::mutex stallMutex;
    StallClock stall;
    void noteProgress(SubmitSerial done);

    // Counters.
    std::atomic<uint64_t> nPasses{0}, nPassBarriers{0}, nJoins{0}, nLists{0}, nSubmissions{0}, nHostBarriers{0};

    VkShaderModule module(std::span<const uint8_t> spirv, const char* label);
    VkPipeline computePipeline(VkShaderModule, const char* entry, VkPipelineLayout, const char* label);

    // Device
    const Caps& caps() const override { return caps_; }
    Arena* createArena(const ArenaDesc&) override;
    Region* createRegion(Arena*, uint64_t offset, uint64_t size, const char* label) override;
    Texture* createTexture(const TextureDesc&) override;
    Sampler* createSampler(const SamplerDesc&) override;
    ComputePipeline* createComputePipeline(const ComputePipelineDesc&) override;
    RenderPipeline* createRenderPipeline(const RenderPipelineDesc&) override;
    std::unique_ptr<Recorder> createRecorder() override;
    void destroy(Arena*) override;
    void destroy(Region*) override;
    void destroy(Texture*) override;
    void destroy(Sampler*) override;
    void destroy(ComputePipeline*) override;
    void destroy(RenderPipeline*) override;
    SubmitSerial submit(std::span<CommandList* const> lists) override;
    void publish() override { publishPending = true; }
    bool completed(SubmitSerial) override;
    void wait(SubmitSerial) override;
    void settle(SubmitSerial) override;
    bool failedBetween(SubmitSerial after, SubmitSerial through) override;
    void notifyCompleted(SubmitSerial, std::function<void(SubmitOutcome)> fn) override;
    SubmitSerial lastSubmitted() const override;
    bool gpuTime(SubmitSerial, uint64_t& startNs, uint64_t& endNs) override;
    uint32_t errorCount() override { return errors.load(); }
    SyncCounters syncCounters() const override;
    legacy::Binder& binder() override { return *this; }
    bool failed(SubmitSerial s) const { return lost.load() && s > lostAfter.load(); }

    // legacy::Binder
    ComputePipeline* createComputePipeline(const legacy::PipelineDesc&) override;
    void dispatch(ComputePass&, ComputePipeline*, std::span<const std::span<const legacy::Entry>> groups,
                  uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) override;

private:
    bool selectMemory();
    bool createTable();
    void manifest(const char* name, std::string value) { caps_.manifest.emplace_back(name, std::move(value)); }
    VkCommandBuffer takeAux();
};

}  // namespace palladion::gpu::vk
