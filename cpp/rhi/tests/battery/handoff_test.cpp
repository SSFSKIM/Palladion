// The hand-off to a hardware encoder (K2.c, C1 FD7 rule 3 and FD12), with a test consumer on each platform: on Metal
// the CPU reads an IOSurface once the submission that handed it off has completed, as VideoToolbox would; on Vulkan a
// second device on the same GPU (CUDA's place) imports the exported buffer and timeline and copies the frame after
// waiting on the timeline for the serial. Each producer frame runs a deliberately long chain before it writes, so the
// negative controls (an early hand-off and a surface reused early on Metal; a dropped wait and a buffer taken back
// early on Vulkan) read a wrong frame every time.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unistd.h>

#ifdef __APPLE__
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#endif

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

constexpr uint32_t kW = 64, kH = 64, kNv12 = kW * kH * 3 / 2;
using Nv12 = std::vector<uint8_t>;  // luma rows, then interleaved chroma rows, tightly packed

uint8_t lumaAt(uint32_t x, uint32_t y, uint32_t f) { return uint8_t(x * 3 + y * 5 + f * 17); }
uint8_t chromaAt(uint32_t x, uint32_t y, uint32_t f, uint32_t c) { return uint8_t(x * 7 + y * 11 + f * 29 + c * 101); }
Nv12 expected(uint32_t f) {
    Nv12 v(kNv12);
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x = 0; x < kW; ++x) v[y * kW + x] = lumaAt(x, y, f);
    for (uint32_t y = 0; y < kH / 2; ++y)
        for (uint32_t x = 0; x < kW / 2; ++x)
            for (uint32_t c = 0; c < 2; ++c) v[kW * kH + y * kW + x * 2 + c] = chromaAt(x, y, f, c);
    return v;
}

// Steps of the chain before each frame's writes: long enough (tens of milliseconds) that a read at submit time lands
// before the writes on every device the battery runs on.
uint32_t spinSteps(const Device& d) { return d.caps().backend == Backend::Metal ? 3u << 20 : 15u << 20; }

// The producer: the chain, then the frame, into an imported surface's planes (Metal) or an exported buffer (Vulkan).
struct Producer {
    Device& d;
    std::vector<std::function<void()>> cleanup;
    BindGroupLayout* layouts[3] = {};
    ShaderModule* mod = nullptr;
    ComputePipeline *spin = nullptr, *writeSurface = nullptr, *writeBuffer = nullptr;
    Buffer *u = nullptr, *acc = nullptr;
    BindGroup* spinGroup = nullptr;
    bool timed = false;

    explicit Producer(Device& dev) : d(dev) {
        mod = keep(createShaderModule(d, sh::handoff()));
        for (uint32_t g = 0; g < 3; ++g) layouts[g] = keep(createBindGroupLayout(d, sh::handoff(), g));
        spin = keep(pipeline("csSpin", 1));
        writeSurface = keep(pipeline("csWriteSurface", 2));
        writeBuffer = keep(pipeline("csWriteBuffer", 3));
        u = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "handoff u"}));
        acc = keep(d.createBuffer({16, kBufStorage, "handoff acc"}));
        const BindGroupEntry se[] = {bindBuffer(0, u), bindBuffer(1, acc)};
        spinGroup = keep(d.createBindGroup({layouts[0], se, "spin"}));
    }
    ~Producer() {
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    }
    template <class T>
    T* keep(T* x) {
        if (x) cleanup.push_back([this, x] { d.destroy(x); });
        return x;
    }
    ComputePipeline* pipeline(const char* entry, uint32_t groups) {
        ComputePipelineDesc cd;
        cd.compute = {mod, entry};
        cd.bindGroupLayouts = std::span<BindGroupLayout* const>(layouts, groups);
        cd.label = entry;
        return d.createComputePipeline(cd);
    }
    bool ok() const { return spin && writeSurface && writeBuffer && spinGroup; }
    BindGroup* surfaceGroup(Texture* luma, Texture* chroma) {
        const BindGroupEntry e[] = {bindBuffer(0, u), bindBuffer(1, acc), bindTexture(2, luma), bindTexture(3, chroma)};
        return keep(d.createBindGroup({layouts[1], e, "surface"}));
    }
    BindGroup* bufferGroup(Buffer* nv12) {
        const BindGroupEntry e[] = {bindBuffer(0, u), bindBuffer(1, acc), bindBuffer(2, nv12)};
        return keep(d.createBindGroup({layouts[2], e, "nv12 buffer"}));
    }
    // Records frame f into what `g` writes (index 1: a surface, 2: a buffer).
    void record(CommandEncoder* enc, uint32_t f, uint32_t index, BindGroup* g) {
        const uint32_t p[4] = {f, spinSteps(d), kW, kH};
        d.writeBuffer(u, 0, p, 16);
        const uint32_t t0 = enc->writeTimestamp();
        BindGroup* sg[] = {spinGroup};
        ComputePass* c = enc->beginComputePass({sg, "spin"});
        c->setPipeline(spin);
        c->setBindGroup(0, spinGroup);
        c->dispatch(1);
        c->end();
        const uint32_t t1 = enc->writeTimestamp();
        firstTimestamp = t0;
        spinTimestamp = t1;
        BindGroup* wg[] = {g};
        c = enc->beginComputePass({wg, "write frame"});
        c->setPipeline(index == 1 ? writeSurface : writeBuffer);
        c->setBindGroup(index, g);
        if (index == 1)
            c->dispatch(kW / 8, kH / 8);
        else
            c->dispatch((kNv12 / 4 + 63) / 64);
        c->end();
    }
    uint32_t firstTimestamp = ~0u, spinTimestamp = ~0u;
    // Records the chain's GPU time once (the delay the controls rely on).
    void noteSpinTime(SubmitSerial s) {
        if (timed || !d.caps().timestamps || firstTimestamp == ~0u) return;
        std::vector<uint64_t> ts(spinTimestamp + 1);
        d.wait(s);
        if (d.readTimestamps(s, ts)) {
            recordGpuTime("handoff.spin", ts[spinTimestamp] - ts[firstTimestamp]);
            EXPECT_GE(ts[spinTimestamp] - ts[firstTimestamp], 10'000'000u) << "the chain is too short to delay the writes";
        }
        timed = true;
    }
};

uint32_t wrongFrames(const std::vector<Nv12>& got, uint32_t first = 0) {
    uint32_t n = 0;
    for (uint32_t f = 0; f < got.size(); ++f) n += got[f] != expected(first + f);
    return n;
}

#ifdef __APPLE__

// An NV12 surface of the kind an encoder's pool hands out, and the RHI textures over its two planes.
struct Surface {
    CVPixelBufferRef pb = nullptr;
    IOSurfaceRef io = nullptr;
    Texture *luma = nullptr, *chroma = nullptr;
    BindGroup* group = nullptr;
    bool create(Producer& p) {
        const void* keys[] = {kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey};
        CFDictionaryRef empty = CFDictionaryCreate(nullptr, nullptr, nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                   &kCFTypeDictionaryValueCallBacks);
        const void* values[] = {empty, kCFBooleanTrue};
        CFDictionaryRef attrs = CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks,
                                                   &kCFTypeDictionaryValueCallBacks);
        CVPixelBufferCreate(nullptr, kW, kH, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, attrs, &pb);
        CFRelease(attrs);
        CFRelease(empty);
        if (!pb) return false;
        io = CVPixelBufferGetIOSurface(pb);
        luma = p.keep(p.d.importTexture({Format::R8Unorm, kW, kH, 1, kTexStorage, "luma"}, {io, 0}));
        chroma = p.keep(p.d.importTexture({Format::RG8Unorm, kW / 2, kH / 2, 1, kTexStorage, "chroma"}, {io, 1}));
        if (luma && chroma) group = p.surfaceGroup(luma, chroma);
        return group != nullptr;
    }
    ~Surface() {
        if (pb) CVPixelBufferRelease(pb);
    }
    // The consumer's read: the planes as the CPU sees them now.
    Nv12 read() const {
        Nv12 v(kNv12);
        IOSurfaceLock(io, kIOSurfaceLockReadOnly, nullptr);
        for (uint32_t p = 0; p < 2; ++p) {
            const auto* base = static_cast<const uint8_t*>(IOSurfaceGetBaseAddressOfPlane(io, p));
            const size_t bpr = IOSurfaceGetBytesPerRowOfPlane(io, p);
            for (uint32_t y = 0; y < (p ? kH / 2 : kH); ++y)
                std::memcpy(v.data() + (p ? kW * kH : 0) + y * kW, base + y * bpr, kW);
        }
        IOSurfaceUnlock(io, kIOSurfaceLockReadOnly, nullptr);
        return v;
    }
};

#endif

// A second Vulkan device on the renderer's GPU, standing in for CUDA: it imports the exported buffers and the
// timeline, and reads a frame with a copy that waits on the timeline for the serial that handed it off.
class Consumer {
public:
    ~Consumer() {
        if (dev_) {
            vkDeviceWaitIdle(dev_);
            for (auto& b : imported_) {
                vkDestroyBuffer(dev_, b.buffer, nullptr);
                vkFreeMemory(dev_, b.memory, nullptr);
            }
            vkDestroyBuffer(dev_, readback_, nullptr);
            vkFreeMemory(dev_, readbackMemory_, nullptr);
            vkDestroySemaphore(dev_, timeline_, nullptr);
            vkDestroyFence(dev_, fence_, nullptr);
            vkDestroyCommandPool(dev_, pool_, nullptr);
            vkDestroyDevice(dev_, nullptr);
        }
        if (instance_) vkDestroyInstance(instance_, nullptr);
    }
    bool init(const uint8_t (&uuid)[16]) {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "palladion-consumer", 0, nullptr, 0,
                              VK_API_VERSION_1_3};
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, 0, nullptr, 0, nullptr};
        if (vkCreateInstance(&ii, nullptr, &instance_) != VK_SUCCESS) return false;
        uint32_t n = 0;
        vkEnumeratePhysicalDevices(instance_, &n, nullptr);
        std::vector<VkPhysicalDevice> pds(n);
        vkEnumeratePhysicalDevices(instance_, &n, pds.data());
        for (VkPhysicalDevice pd : pds) {
            VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES, nullptr, {}, {}, {}, 0, 0};
            VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id, {}};
            vkGetPhysicalDeviceProperties2(pd, &p2);
            if (std::memcmp(id.deviceUUID, uuid, VK_UUID_SIZE) == 0) phys_ = pd;
        }
        if (!phys_) return false;
        vkGetPhysicalDeviceQueueFamilyProperties(phys_, &n, nullptr);
        std::vector<VkQueueFamilyProperties> fams(n);
        vkGetPhysicalDeviceQueueFamilyProperties(phys_, &n, fams.data());
        family_ = UINT32_MAX;
        for (uint32_t i = 0; i < n; ++i) {  // a copy engine, as CUDA's copies would use, else any queue
            const VkQueueFlags f = fams[i].queueFlags;
            if ((f & VK_QUEUE_TRANSFER_BIT) && !(f & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))) family_ = i;
        }
        if (family_ == UINT32_MAX) family_ = 0;
        const float prio = 1.0f;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family_, 1, &prio};
        const char* exts[] = {VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME};
        VkPhysicalDeviceVulkan12Features f12{};
        f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        f12.timelineSemaphore = VK_TRUE;
        VkDeviceCreateInfo di{};
        di.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        di.pNext = &f12;
        di.queueCreateInfoCount = 1;
        di.pQueueCreateInfos = &qi;
        di.enabledExtensionCount = 2;
        di.ppEnabledExtensionNames = exts;
        if (vkCreateDevice(phys_, &di, nullptr, &dev_) != VK_SUCCESS) return false;
        vkGetDeviceQueue(dev_, family_, 0, &queue_);
        importSemaphoreFd_ =
            reinterpret_cast<PFN_vkImportSemaphoreFdKHR>(vkGetDeviceProcAddr(dev_, "vkImportSemaphoreFdKHR"));
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                   VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family_};
        vkCreateCommandPool(dev_, &pi, nullptr, &pool_);
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool_,
                                       VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        vkAllocateCommandBuffers(dev_, &ai, &cmd_);
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
        vkCreateFence(dev_, &fi, nullptr, &fence_);
        readback_ = makeBuffer(kNv12, VK_BUFFER_USAGE_TRANSFER_DST_BIT, nullptr, false, 0, &readbackMemory_,
                               VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (!readback_ || !importSemaphoreFd_) return false;
        vkMapMemory(dev_, readbackMemory_, 0, VK_WHOLE_SIZE, 0, &mapped_);
        return true;
    }
    // Takes ownership of the descriptor.
    bool importTimeline(int fd) {
        VkSemaphoreTypeCreateInfo ti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr, VK_SEMAPHORE_TYPE_TIMELINE, 0};
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &ti, 0};
        if (vkCreateSemaphore(dev_, &si, nullptr, &timeline_) != VK_SUCCESS) return false;
        VkImportSemaphoreFdInfoKHR ii{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR, nullptr, timeline_, 0,
                                      VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT, fd};
        return importSemaphoreFd_(dev_, &ii) == VK_SUCCESS;
    }
    // Takes ownership of the memory's descriptor. Returns the buffer's index.
    int importBuffer(const ExportedMemory& m) {
        Imported b;
        VkImportMemoryFdInfoKHR mi{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, nullptr,
                                   VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, m.fd};
        b.buffer = makeBuffer(kNv12, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &mi, m.dedicated, m.size, &b.memory,
                              VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (!b.buffer) return -1;
        imported_.push_back(b);
        return int(imported_.size() - 1);
    }
    // The frame in imported buffer i: a copy that waits on the timeline for `serial` (or, the control, does not).
    Nv12 read(int i, uint64_t serial, bool wait) {
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        vkBeginCommandBuffer(cmd_, &bi);
        VkBufferMemoryBarrier2 acquire{};
        acquire.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
        acquire.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        acquire.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        acquire.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        acquire.dstQueueFamilyIndex = family_;
        acquire.buffer = imported_[i].buffer;
        acquire.size = VK_WHOLE_SIZE;
        VkDependencyInfo dep{};
        dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dep.bufferMemoryBarrierCount = 1;
        dep.pBufferMemoryBarriers = &acquire;
        vkCmdPipelineBarrier2(cmd_, &dep);
        const VkBufferCopy region{0, 0, kNv12};
        vkCmdCopyBuffer(cmd_, imported_[i].buffer, readback_, 1, &region);
        VkBufferMemoryBarrier2 release = acquire;  // back to the renderer
        release.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        release.srcAccessMask = 0;
        release.dstStageMask = 0;
        release.dstAccessMask = 0;
        release.srcQueueFamilyIndex = family_;
        release.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        VkMemoryBarrier2 host{};
        host.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        dep.pBufferMemoryBarriers = &release;
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &host;
        vkCmdPipelineBarrier2(cmd_, &dep);
        vkEndCommandBuffer(cmd_);
        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        VkTimelineSemaphoreSubmitInfo ts{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO, nullptr, 1, &serial, 0, nullptr};
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, wait ? &ts : nullptr, wait ? 1u : 0u, &timeline_, &stage, 1, &cmd_,
                        0, nullptr};
        vkQueueSubmit(queue_, 1, &si, fence_);
        vkWaitForFences(dev_, 1, &fence_, VK_TRUE, UINT64_MAX);
        vkResetFences(dev_, 1, &fence_);
        const auto* p = static_cast<const uint8_t*>(mapped_);
        return Nv12(p, p + kNv12);
    }

private:
    struct Imported {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };
    VkBuffer makeBuffer(uint64_t size, VkBufferUsageFlags usage, const VkImportMemoryFdInfoKHR* import, bool dedicated,
                        uint64_t allocationSize, VkDeviceMemory* memory, VkMemoryPropertyFlags want) {
        VkExternalMemoryBufferCreateInfo ei{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, nullptr,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, import ? &ei : nullptr, 0, size, usage,
                              VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
        VkBuffer b = VK_NULL_HANDLE;
        if (vkCreateBuffer(dev_, &bi, nullptr, &b) != VK_SUCCESS) return VK_NULL_HANDLE;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(dev_, b, &req);
        VkPhysicalDeviceMemoryProperties mp;
        vkGetPhysicalDeviceMemoryProperties(phys_, &mp);
        uint32_t type = UINT32_MAX;
        for (uint32_t t = 0; t < mp.memoryTypeCount && type == UINT32_MAX; ++t)
            if ((req.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & want) == want) type = t;
        VkMemoryDedicatedAllocateInfo da{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, VK_NULL_HANDLE, b};
        VkImportMemoryFdInfoKHR mi = import ? *import : VkImportMemoryFdInfoKHR{};
        if (import) mi.pNext = dedicated ? &da : nullptr;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, import ? &mi : nullptr,
                                import ? allocationSize : req.size, type};
        if (type == UINT32_MAX || vkAllocateMemory(dev_, &ai, nullptr, memory) != VK_SUCCESS) {
            vkDestroyBuffer(dev_, b, nullptr);
            return VK_NULL_HANDLE;
        }
        vkBindBufferMemory(dev_, b, *memory, 0);
        return b;
    }
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice dev_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t family_ = 0;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkSemaphore timeline_ = VK_NULL_HANDLE;
    PFN_vkImportSemaphoreFdKHR importSemaphoreFd_ = nullptr;
    std::vector<Imported> imported_;
    VkBuffer readback_ = VK_NULL_HANDLE;
    VkDeviceMemory readbackMemory_ = VK_NULL_HANDLE;
    void* mapped_ = nullptr;
};

bool requireHandOff() {
    const char* v = std::getenv("PALLADION_REQUIRE_HANDOFF");
    return v && std::strcmp(v, "1") == 0;
}

class HandOff : public Case {
protected:
    void SetUp() override {
        Case::SetUp();
        if (IsSkipped() || HasFatalFailure()) return;
        const Caps& c = dev().caps();
        if (!c.externalImages && !c.externalMemory) {
            if (requireHandOff()) FAIL() << "no hand-off on this device, and PALLADION_REQUIRE_HANDOFF=1";
            GTEST_SKIP() << "this device hands nothing off (KosmicKrisp exports no memory)";
        }
    }
};

#ifdef __APPLE__

// The protocol: the consumer reads a surface once the submission that handed it off has completed (observed on the
// CPU), and the renderer takes it back only after the consumer released it. Two surfaces in rotation, six frames.
TEST_F(HandOff, ASurfaceReachesTheConsumerOnlyAfterCompletion) {
    if (!dev().caps().externalImages) GTEST_SKIP() << "Metal only";
    Producer p(dev());
    Surface s[2];
    ASSERT_TRUE(p.ok() && s[0].create(p) && s[1].create(p));
    constexpr uint32_t kFrames = 6;
    std::vector<Nv12> got(kFrames);
    std::mutex m;
    std::condition_variable cv;
    bool released[2] = {true, true};
    for (uint32_t f = 0; f < kFrames; ++f) {
        Surface& x = s[f % 2];
        {
            std::unique_lock lock(m);
            cv.wait(lock, [&] { return released[f % 2]; });
            released[f % 2] = false;
        }
        CommandEncoder* enc = dev().beginCommands();
        if (f >= 2) {
            enc->takeBack(x.luma);
            enc->takeBack(x.chroma);
        }
        p.record(enc, f, 1, x.group);
        enc->handOff(x.luma);
        enc->handOff(x.chroma);
        const SubmitSerial serial = dev().submit(enc);
        // The consumer, as an encoder's completion-driven input would be: reads on the notification thread.
        dev().notifyCompleted(serial, [&, f, k = f % 2] {
            got[f] = s[k].read();
            std::lock_guard lock(m);
            released[k] = true;
            cv.notify_all();
        });
        if (f == 0) p.noteSpinTime(serial);
    }
    {
        std::unique_lock lock(m);
        cv.wait(lock, [&] { return released[0] && released[1]; });
    }
    EXPECT_EQ(wrongFrames(got), 0u) << "frames the consumer read differ from what the producer wrote";
    // Each surface is taken back once more, so the case ends holding them.
    CommandEncoder* enc = dev().beginCommands();
    for (Surface& x : s) {
        enc->takeBack(x.luma);
        enc->takeBack(x.chroma);
    }
    dev().wait(dev().submit(enc));
}

// Controls: reading at submit (an early hand-off), and reusing a surface the consumer has not yet read (taken back
// after completion but before the consumer released it). Both read a wrong frame, every frame.
TEST_F(HandOff, AnEarlyHandOffAndASurfaceReusedEarlyAreCaught) {
    if (!dev().caps().externalImages) GTEST_SKIP() << "Metal only";
    Producer p(dev());
    Surface s;
    ASSERT_TRUE(p.ok() && s.create(p));
    constexpr uint32_t kFrames = 3;
    std::vector<Nv12> early, reused;
    for (uint32_t f = 0; f < kFrames + 1; ++f) {
        CommandEncoder* enc = dev().beginCommands();
        if (f) {
            enc->takeBack(s.luma);  // as soon as the producer finished: the consumer has not read frame f - 1 yet
            enc->takeBack(s.chroma);
        }
        p.record(enc, f, 1, s.group);
        enc->handOff(s.luma);
        enc->handOff(s.chroma);
        const SubmitSerial serial = dev().submit(enc);
        if (f < kFrames) early.push_back(s.read());  // the consumer at submit time
        dev().wait(serial);
        if (f) reused.push_back(s.read());  // the slow consumer's read of frame f - 1
    }
    CommandEncoder* enc = dev().beginCommands();
    enc->takeBack(s.luma);
    enc->takeBack(s.chroma);
    dev().wait(dev().submit(enc));
    const uint32_t earlyWrong = wrongFrames(early), reusedWrong = wrongFrames(reused);
    recordObservation("handoff.early_hand_off_frames_wrong", std::to_string(earlyWrong) + " of " + std::to_string(kFrames));
    recordObservation("handoff.surface_reused_early_frames_wrong",
                      std::to_string(reusedWrong) + " of " + std::to_string(kFrames));
    EXPECT_EQ(earlyWrong, kFrames) << "a read at submit saw the frame: the control did not see the early hand-off";
    EXPECT_EQ(reusedWrong, kFrames) << "the reused surface still held its frame: the control saw nothing";
}

#endif

// The protocol on Vulkan: the consumer's copy waits on the exported timeline for the serial that handed the buffer
// off, submitted right after the producer's submission; the renderer takes the buffer back once the copy is done.
TEST_F(HandOff, ABufferReachesTheConsumerThroughTheTimeline) {
    if (!dev().caps().externalMemory) GTEST_SKIP() << "Vulkan with external memory only";
    Producer p(dev());
    ASSERT_TRUE(p.ok());
    Consumer c;
    ASSERT_TRUE(c.init(dev().caps().deviceUuid)) << "the consumer device";
    ASSERT_TRUE(c.importTimeline(dev().exportTimeline()));
    Buffer* buf[2];
    BindGroup* g[2];
    int imported[2];
    for (int i = 0; i < 2; ++i) {
        buf[i] = p.keep(dev().createBuffer({kNv12, kBufExport | kBufStorage, "nv12"}));
        ASSERT_TRUE(buf[i]);
        g[i] = p.bufferGroup(buf[i]);
        imported[i] = c.importBuffer(dev().exportMemory(buf[i]));
        ASSERT_GE(imported[i], 0) << "the consumer's import";
    }
    constexpr uint32_t kFrames = 6;
    std::vector<Nv12> got;
    for (uint32_t f = 0; f < kFrames; ++f) {
        const int k = int(f % 2);
        CommandEncoder* enc = dev().beginCommands();
        if (f >= 2) enc->takeBack(buf[k]);  // the consumer's copy of frame f - 2 has returned
        p.record(enc, f, 2, g[k]);
        enc->handOff(buf[k]);
        const SubmitSerial serial = dev().submit(enc);
        got.push_back(c.read(imported[k], serial, true));
        if (f == 0) p.noteSpinTime(serial);
    }
    EXPECT_EQ(wrongFrames(got), 0u) << "frames the consumer copied differ from what the producer wrote";
    CommandEncoder* enc = dev().beginCommands();
    enc->takeBack(buf[0]);
    enc->takeBack(buf[1]);
    dev().wait(dev().submit(enc));
}

// Controls: the consumer's copy without its wait on the timeline (a dropped CUDA wait), and the buffer taken back as
// soon as the producer finished and rewritten before the consumer copied it. Both read a wrong frame, every frame.
TEST_F(HandOff, ADroppedWaitAndABufferTakenBackEarlyAreCaught) {
    if (!dev().caps().externalMemory) GTEST_SKIP() << "Vulkan with external memory only";
    Producer p(dev());
    ASSERT_TRUE(p.ok());
    Consumer c;
    ASSERT_TRUE(c.init(dev().caps().deviceUuid));
    ASSERT_TRUE(c.importTimeline(dev().exportTimeline()));
    Buffer* buf = p.keep(dev().createBuffer({kNv12, kBufExport | kBufStorage, "nv12"}));
    ASSERT_TRUE(buf);
    BindGroup* g = p.bufferGroup(buf);
    const int imported = c.importBuffer(dev().exportMemory(buf));
    ASSERT_GE(imported, 0);
    constexpr uint32_t kFrames = 3;
    std::vector<Nv12> dropped, early;
    SubmitSerial previous = 0;
    for (uint32_t f = 0; f < kFrames + 1; ++f) {
        CommandEncoder* enc = dev().beginCommands();
        if (f) enc->takeBack(buf);  // as soon as the producer finished: the consumer has not copied frame f - 1 yet
        p.record(enc, f, 2, g);
        enc->handOff(buf);
        const SubmitSerial serial = dev().submit(enc);
        if (f < kFrames) dropped.push_back(c.read(imported, serial, false));  // no wait on the timeline
        dev().wait(serial);
        if (f) early.push_back(c.read(imported, previous, true));  // the slow consumer's copy of frame f - 1
        previous = serial;
    }
    CommandEncoder* enc = dev().beginCommands();
    enc->takeBack(buf);
    dev().wait(dev().submit(enc));
    const uint32_t droppedWrong = wrongFrames(dropped), earlyWrong = wrongFrames(early);
    recordObservation("handoff.dropped_wait_frames_wrong", std::to_string(droppedWrong) + " of " + std::to_string(kFrames));
    recordObservation("handoff.taken_back_early_frames_wrong", std::to_string(earlyWrong) + " of " + std::to_string(kFrames));
    EXPECT_EQ(droppedWrong, kFrames) << "a copy without the wait saw the frame: the control did not see the dropped wait";
    EXPECT_EQ(earlyWrong, kFrames) << "the buffer taken back early still held its frame: the control saw nothing";
}

// The RHI's side of the rules, each refused on its own device: a resource that cannot be handed off, a use while
// handed off, an upload into it, and taking it back before the submission that handed it off has completed.
TEST(HandOffRules, AHandedOffResourceIsTheConsumersUntilTakenBack) {
    NegativeDevice n;
    if (!n.create()) GTEST_SKIP() << "no device";
    Device& d = *n.dev;
    const Caps& caps = d.caps();
    if (!caps.externalImages && !caps.externalMemory) GTEST_SKIP() << "this device hands nothing off";
    Producer p(d);
    ASSERT_TRUE(p.ok());
#ifdef __APPLE__
    Surface s;
    ASSERT_TRUE(caps.externalImages && s.create(p));
    Texture* held = s.luma;
    BindGroup* g = s.group;
    auto handOff = [&](CommandEncoder* e) { e->handOff(s.luma), e->handOff(s.chroma); };
    auto takeBack = [&](CommandEncoder* e) { e->takeBack(s.luma), e->takeBack(s.chroma); };
    const uint32_t index = 1;
#else
    Buffer* buf = p.keep(d.createBuffer({kNv12, kBufExport | kBufStorage, "nv12"}));
    BindGroup* g = p.bufferGroup(buf);
    auto handOff = [&](CommandEncoder* e) { e->handOff(buf); };
    auto takeBack = [&](CommandEncoder* e) { e->takeBack(buf); };
    const uint32_t index = 2;
#endif
    Texture* plain = p.keep(d.createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexSampled | kTexCopyDst, "plain"}));
    const uint32_t before = d.errorCount();
    CommandEncoder* enc = d.beginCommands();
    enc->handOff(plain);  // not an imported surface or an exported buffer
    p.record(enc, 0, index, g);
    handOff(enc);
    const SubmitSerial serial = d.submit(enc);
    enc = d.beginCommands();
    takeBack(enc);                  // the chain is still running: not completed
    p.record(enc, 1, index, g);     // a use while handed off
    d.submit(enc);
#ifdef __APPLE__
    const uint8_t px[kW] = {};
    d.writeTexture(held, px, kW);  // an upload into it
#endif
    d.wait(serial);
    const uint32_t errors = d.errorCount() - before;
    EXPECT_GE(errors, 3u);
    for (const char* what : {"handOff: texture 'plain'", "takeBack", "is handed off"})
        EXPECT_TRUE(std::any_of(n.messages.begin(), n.messages.end(),
                                [&](const std::string& m) { return m.find(what) != std::string::npos; }))
            << "no error naming " << what;
    enc = d.beginCommands();
    takeBack(enc);
    d.wait(d.submit(enc));
}

}  // namespace
}  // namespace battery
