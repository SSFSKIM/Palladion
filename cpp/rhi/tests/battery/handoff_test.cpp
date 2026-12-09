// The hand-off to a hardware encoder (K2.c, C1 FD7 rule 3 and FD12), with a test consumer on each platform: on Metal
// the CPU reads an IOSurface once the submission that handed it off has completed, as VideoToolbox would; on Vulkan a
// second device on the same GPU (CUDA's place) imports the exported buffer and timeline and copies the frame after
// waiting on the timeline for the serial. Each producer frame runs a deliberately long chain before it writes. The
// negative controls (an early hand-off and a surface reused early on Metal; a dropped wait and a buffer taken back
// early on Vulkan) are ordered so that their faulty read precedes, or follows, the producer's frame by program order,
// not by the scheduler: each reads a wrong frame every time, on any load.
#include "battery.h"
#include "gate.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <chrono>
#include <mutex>
#include <thread>
#include <unistd.h>

#ifdef __APPLE__
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#include <mach/mach.h>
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
    std::vector<std::pair<const void*, std::function<void()>>> cleanup;
    BindGroupLayout* layouts[3] = {};
    ShaderModule* mod = nullptr;
    ComputePipeline *spin = nullptr, *writeSurface = nullptr, *writeBuffer = nullptr;
    Buffer *u = nullptr, *acc = nullptr;
    BindGroup* spinGroup = nullptr;
    bool timed = false;

    explicit Producer(Device& dev) : d(dev) {
        mod = keep(createShaderModule(d, sh::handoff()));
        for (uint32_t g = 0; g < 3; ++g) layouts[g] = keep(createBindGroupLayout(d, sh::handoff(), g));
        spin = keep(pipeline("csSpin"));
        writeSurface = keep(pipeline("csWriteSurface"));
        writeBuffer = keep(pipeline("csWriteBuffer"));
        u = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "handoff u"}));
        acc = keep(d.createBuffer({16, kBufStorage, "handoff acc"}));
        const BindGroupEntry se[] = {bindBuffer(0, u), bindBuffer(1, acc)};
        spinGroup = keep(d.createBindGroup({layouts[0], se, "spin"}));
    }
    ~Producer() {
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) it->second();
    }
    template <class T>
    T* keep(T* x) {
        if (x) cleanup.emplace_back(x, [this, x] { d.destroy(x); });
        return x;
    }
    // Destroys a kept object now.
    void drop(const void* x) {
        for (auto it = cleanup.begin(); it != cleanup.end(); ++it)
            if (it->first == x) {
                it->second();
                cleanup.erase(it);
                return;
            }
    }
    // Every pipeline takes all three groups: every entry point's Metal code declares them.
    ComputePipeline* pipeline(const char* entry) {
        ComputePipelineDesc cd;
        cd.compute = {mod, entry};
        cd.bindGroupLayouts = layouts;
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
    // Records frame f into what `g` writes (index 1: a surface, 2: a buffer). False when the encoder refuses a pass.
    bool record(CommandEncoder* enc, uint32_t f, uint32_t index, BindGroup* g) {
        const uint32_t p[4] = {f, spinSteps(d), kW, kH};
        d.writeBuffer(u, 0, p, 16);
        const uint32_t t0 = enc->writeTimestamp();
        BindGroup* sg[] = {spinGroup};
        ComputePass* c = enc->beginComputePass({sg, "spin"});
        if (!c) return false;
        c->setPipeline(spin);
        c->setBindGroup(0, spinGroup);
        c->dispatch(1);
        c->end();
        const uint32_t t1 = enc->writeTimestamp();
        firstTimestamp = t0;
        spinTimestamp = t1;
        BindGroup* wg[] = {g};
        c = enc->beginComputePass({wg, "write frame"});
        if (!c) return false;
        c->setPipeline(index == 1 ? writeSurface : writeBuffer);
        c->setBindGroup(index, g);
        if (index == 1)
            c->dispatch(kW / 8, kH / 8);
        else
            c->dispatch((kNv12 / 4 + 63) / 64);
        c->end();
        return true;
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
        // The luma plane is also sampled, a copy source and an upload target, for the round trip and the rules.
        luma = p.keep(p.d.importTexture(
            {Format::R8Unorm, kW, kH, 1, kTexStorage | kTexSampled | kTexCopySrc | kTexCopyDst, "luma"}, {io, 0}));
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
// timeline, and reads a frame with a copy that waits on the timeline for the serial that handed it off. Under the
// battery's validation it runs under the Khronos layer too, and its errors count into the run's (zero-error rule).
class Consumer {
public:
    ~Consumer() {
        if (dev_) {
            vkDeviceWaitIdle(dev_);
            for (auto& b : imported_) {
                vkDestroyBuffer(dev_, b.buffer, nullptr);
                vkFreeMemory(dev_, b.memory, nullptr);
            }
            if (readback_) vkDestroyBuffer(dev_, readback_, nullptr);
            if (readbackMemory_) vkFreeMemory(dev_, readbackMemory_, nullptr);
            if (timeline_) vkDestroySemaphore(dev_, timeline_, nullptr);
            if (fence_) vkDestroyFence(dev_, fence_, nullptr);
            if (pool_) vkDestroyCommandPool(dev_, pool_, nullptr);
            vkDestroyDevice(dev_, nullptr);
        }
        if (messenger_) {
            auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
            destroy(instance_, messenger_, nullptr);
        }
        if (instance_) vkDestroyInstance(instance_, nullptr);
        recordConsumerErrors(errors_);
    }
    // The consumer's validation errors so far (0 without validation).
    uint32_t errors() const { return errors_; }
    bool validated() const { return messenger_ != VK_NULL_HANDLE; }

    bool init(const uint8_t (&uuid)[16]) {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "palladion-consumer", 0, nullptr, 0,
                              VK_API_VERSION_1_3};
        const char* layer = "VK_LAYER_KHRONOS_validation";
        const char* iexts[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME};
        VkValidationFeatureEnableEXT enables[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
        VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
        mi.pfnUserCallback = onMessage;
        mi.pUserData = this;
        // As the backend's devices (device_vk.cpp): synchronisation validation that sees shader accesses through
        // descriptors, by the layer's own extension, which the pinned layer has.
        const VkBool32 heuristic = VK_TRUE;
        VkLayerSettingEXT setting{layer, "syncval_shader_accesses_heuristic", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1,
                                  &heuristic};
        VkLayerSettingsCreateInfoEXT ls{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT, &mi, 1, &setting};
        VkValidationFeaturesEXT vf{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT, &ls, 1, enables, 0, nullptr};
        const bool validate = validating();
        VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, validate ? &vf : nullptr, 0, &app,
                                validate ? 1u : 0u, &layer, validate ? 2u : 0u, iexts};
        if (vkCreateInstance(&ii, nullptr, &instance_) != VK_SUCCESS) {
            ADD_FAILURE() << "the consumer's instance" << (validate ? " (with the validation layer)" : "");
            return false;
        }
        if (validate) {
            auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
            if (!create || create(instance_, &mi, nullptr, &messenger_) != VK_SUCCESS) return false;
        }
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
        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        f13.synchronization2 = VK_TRUE;  // vkCmdPipelineBarrier2
        VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        f12.timelineSemaphore = VK_TRUE;
        f12.pNext = &f13;
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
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
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, VK_NULL_HANDLE,
                                       VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
        if (vkCreateCommandPool(dev_, &pi, nullptr, &pool_) != VK_SUCCESS) return false;
        ai.commandPool = pool_;
        if (vkAllocateCommandBuffers(dev_, &ai, &cmd_) != VK_SUCCESS ||
            vkCreateFence(dev_, &fi, nullptr, &fence_) != VK_SUCCESS)
            return false;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, kNv12, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                              VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
        if (vkCreateBuffer(dev_, &bi, nullptr, &readback_) != VK_SUCCESS) return false;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(dev_, readback_, &req);
        VkPhysicalDeviceMemoryProperties mp;
        vkGetPhysicalDeviceMemoryProperties(phys_, &mp);
        const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        uint32_t type = UINT32_MAX;
        for (uint32_t t = 0; t < mp.memoryTypeCount && type == UINT32_MAX; ++t)
            if ((req.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & host) == host) type = t;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size, type};
        if (type == UINT32_MAX || vkAllocateMemory(dev_, &mai, nullptr, &readbackMemory_) != VK_SUCCESS ||
            vkBindBufferMemory(dev_, readback_, readbackMemory_, 0) != VK_SUCCESS ||
            vkMapMemory(dev_, readbackMemory_, 0, VK_WHOLE_SIZE, 0, &mapped_) != VK_SUCCESS)
            return false;
        return importSemaphoreFd_ != nullptr;
    }
    // Takes ownership of the descriptor.
    bool importTimeline(int fd) {
        VkSemaphoreTypeCreateInfo ti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr, VK_SEMAPHORE_TYPE_TIMELINE, 0};
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &ti, 0};
        if (fd < 0 || vkCreateSemaphore(dev_, &si, nullptr, &timeline_) != VK_SUCCESS) {
            if (fd >= 0) close(fd);
            return false;
        }
        VkImportSemaphoreFdInfoKHR ii{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR, nullptr, timeline_, 0,
                                      VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT, fd};
        if (importSemaphoreFd_(dev_, &ii) == VK_SUCCESS) return true;
        close(fd);
        return false;
    }
    // Blocks until the imported timeline reaches `value` (ten seconds at most).
    bool waitTimeline(uint64_t value) {
        VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &timeline_, &value};
        return vkWaitSemaphores(dev_, &wi, 10'000'000'000ull) == VK_SUCCESS;
    }
    // Takes ownership of the memory's descriptor. The importing buffer matches the exporter's (size, usage, exclusive
    // sharing, the opaque fd handle type) and the allocation its size and memory type, as a dedicated import requires.
    // Returns the buffer's index.
    int importBuffer(const ExportedMemory& m, uint64_t size) {
        if (m.fd < 0) return -1;
        Imported b;
        VkExternalMemoryBufferCreateInfo ei{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, nullptr,
                                            VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &ei, 0, size, m.vulkanUsage,
                              VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
        if (vkCreateBuffer(dev_, &bi, nullptr, &b.buffer) != VK_SUCCESS) {
            close(m.fd);
            return -1;
        }
        VkMemoryDedicatedAllocateInfo da{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, VK_NULL_HANDLE,
                                         b.buffer};
        VkImportMemoryFdInfoKHR mi{VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, m.dedicated ? &da : nullptr,
                                   VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, m.fd};
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &mi, m.size, m.memoryTypeIndex};
        if (vkAllocateMemory(dev_, &ai, nullptr, &b.memory) != VK_SUCCESS) {  // the descriptor stays ours
            close(m.fd);
            vkDestroyBuffer(dev_, b.buffer, nullptr);
            return -1;
        }
        imported_.push_back(b);
        if (vkBindBufferMemory(dev_, b.buffer, b.memory, 0) != VK_SUCCESS) return -1;
        return int(imported_.size() - 1);
    }
    // The frame in imported buffer i: a copy that waits on the timeline for `serial` (or, the control, does not).
    // Empty (and a test failure) when the consumer's submission fails or its fence is not signalled within ten
    // seconds. That bounds this read only: teardown's vkDeviceWaitIdle can still block, and the gate's job timeout is
    // the backstop for a hung GPU.
    Nv12 read(int i, uint64_t serial, bool wait) {
        Nv12 v;
        return submitCopy(i, serial, wait) && finishCopy(v) ? v : Nv12{};
    }
    // read() in two halves: the copy is submitted (waiting for `serial` even if no submission will signal it yet: a
    // timeline wait may come before its signal), then waited for.
    bool submitCopy(int i, uint64_t serial, bool wait) {
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        if (vkBeginCommandBuffer(cmd_, &bi) != VK_SUCCESS) return failed("vkBeginCommandBuffer");
        VkBufferMemoryBarrier2 acquire{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
        acquire.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        acquire.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        acquire.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        acquire.dstQueueFamilyIndex = family_;
        acquire.buffer = imported_[i].buffer;
        acquire.size = VK_WHOLE_SIZE;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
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
        VkMemoryBarrier2 host{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        dep.pBufferMemoryBarriers = &release;
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &host;
        vkCmdPipelineBarrier2(cmd_, &dep);
        if (vkEndCommandBuffer(cmd_) != VK_SUCCESS) return failed("vkEndCommandBuffer");
        // ALL_COMMANDS: the wait must cover the acquire, a queue-family ownership transfer, which is not a
        // transfer-stage operation.
        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        VkTimelineSemaphoreSubmitInfo ts{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO, nullptr, 1, &serial, 0, nullptr};
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO, wait ? &ts : nullptr, wait ? 1u : 0u, &timeline_, &stage, 1, &cmd_,
                        0, nullptr};
        if (vkQueueSubmit(queue_, 1, &si, fence_) != VK_SUCCESS) return failed("vkQueueSubmit");
        return true;
    }
    // Whether the submitted copy has completed (without waiting).
    bool copied() { return vkGetFenceStatus(dev_, fence_) == VK_SUCCESS; }
    // False (and a test failure) when the copy has not completed within ten seconds: its command buffer and fence
    // are then still pending and must not be reused.
    bool finishCopy(Nv12& out) {
        const VkResult r = vkWaitForFences(dev_, 1, &fence_, VK_TRUE, 10'000'000'000ull);
        if (r == VK_TIMEOUT) return failed("the copy did not complete within 10 s");
        if (r != VK_SUCCESS) return failed("vkWaitForFences");
        if (vkResetFences(dev_, 1, &fence_) != VK_SUCCESS) return failed("vkResetFences");
        const auto* p = static_cast<const uint8_t*>(mapped_);
        out.assign(p, p + kNv12);
        return true;
    }

private:
    struct Imported {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };
    Nv12 fail(const char* what) {
        ADD_FAILURE() << "the consumer: " << what;
        return {};
    }
    bool failed(const char* what) {
        ADD_FAILURE() << "the consumer: " << what;
        return false;
    }
    static VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT,
                                                    VkDebugUtilsMessageTypeFlagsEXT,
                                                    const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
        auto* c = static_cast<Consumer*>(user);
        if (c->errors_++ < 20) std::fprintf(stderr, "[consumer] vulkan validation: %s\n", data->pMessage);
        return VK_FALSE;
    }
    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    std::atomic<uint32_t> errors_{0};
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

// The oracle's device for the identity comparison (FD7): every case under derived synchronisation also runs there.
std::unique_ptr<Device> oracleDevice() {
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    return makeDevice(o);
}

#ifdef __APPLE__

// The protocol: the consumer reads a surface once the submission that handed it off has completed (observed on the
// CPU), and the renderer takes it back only after the consumer released it. Two surfaces in rotation, six frames.
// Returns the frames the consumer read.
std::vector<Nv12> surfaceProtocol(Device& d) {
    Producer p(d);
    Surface s[2];
    if (!p.ok() || !s[0].create(p) || !s[1].create(p)) {
        ADD_FAILURE() << "the producer or its surfaces";
        return {};
    }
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
        CommandEncoder* enc = d.beginCommands();
        if (f >= 2) {
            enc->takeBack(x.luma);
            enc->takeBack(x.chroma);
        }
        EXPECT_TRUE(p.record(enc, f, 1, x.group));
        enc->handOff(x.luma);
        enc->handOff(x.chroma);
        const SubmitSerial serial = d.submit(enc);
        // The consumer, as an encoder's completion-driven input would be: reads on the notification thread.
        d.notifyCompleted(serial, [&, f, k = f % 2](SubmitOutcome o) {
            EXPECT_EQ(o, SubmitOutcome::Completed);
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
    // Each surface is taken back once more, so the case ends holding them.
    CommandEncoder* enc = d.beginCommands();
    for (Surface& x : s) {
        enc->takeBack(x.luma);
        enc->takeBack(x.chroma);
    }
    d.wait(d.submit(enc));
    return got;
}

TEST_F(HandOff, ASurfaceReachesTheConsumerOnlyAfterCompletion) {
    if (!dev().caps().externalImages) GTEST_SKIP() << "Metal only";
    const std::vector<Nv12> got = surfaceProtocol(dev());
    ASSERT_EQ(got.size(), 6u);
    EXPECT_EQ(wrongFrames(got), 0u) << "frames the consumer read differ from what the producer wrote";
    auto oracle = oracleDevice();
    ASSERT_TRUE(oracle);
    EXPECT_EQ(surfaceProtocol(*oracle), got) << "derived synchronisation differs from the oracle";
    EXPECT_EQ(oracle->errorCount(), 0u);
}

// The round trip in the supported reuse order: a frame handed off and read, the surface taken back and that
// submitted, then an upload into it, a copy out of it and the next frame written into it, handed off and read.
// Returns the first frame, the copy of the upload (luma rows of 256 bytes) and the second frame.
std::vector<uint8_t> surfaceRoundTrip(Device& d) {
    Producer p(d);
    Surface s;
    Buffer* rb = p.keep(d.createBuffer({256 * kH, kBufReadback | kBufCopyDst, "luma readback"}));
    if (!p.ok() || !s.create(p) || !rb) {
        ADD_FAILURE() << "the producer, its surface or the readback";
        return {};
    }
    std::vector<uint8_t> out;
    auto handOff = [&](CommandEncoder* e) { e->handOff(s.luma), e->handOff(s.chroma); };
    auto takeBack = [&](CommandEncoder* e) { e->takeBack(s.luma), e->takeBack(s.chroma); };
    CommandEncoder* enc = d.beginCommands();
    EXPECT_TRUE(p.record(enc, 0, 1, s.group));
    handOff(enc);
    d.wait(d.submit(enc));
    Nv12 f0 = s.read();
    enc = d.beginCommands();
    takeBack(enc);
    d.wait(d.submit(enc));
    std::vector<uint8_t> upload(kW * kH);
    for (uint32_t i = 0; i < upload.size(); ++i) upload[i] = uint8_t(i * 13 + 7);
    d.writeTexture(s.luma, upload.data(), kW);
    enc = d.beginCommands();
    enc->copyTextureToBuffer(s.luma, rb, 0, 256);
    EXPECT_TRUE(p.record(enc, 1, 1, s.group));
    handOff(enc);
    d.wait(d.submit(enc));
    Nv12 f1 = s.read();
    const auto* rows = static_cast<const uint8_t*>(d.mapRead(rb));
    out.insert(out.end(), f0.begin(), f0.end());
    for (uint32_t y = 0; rows && y < kH; ++y) out.insert(out.end(), rows + y * 256, rows + y * 256 + kW);
    out.insert(out.end(), f1.begin(), f1.end());
    EXPECT_EQ(f0, expected(0));
    EXPECT_TRUE(rows && std::equal(upload.begin(), upload.end(), out.begin() + kNv12)) << "the upload after take-back";
    EXPECT_EQ(f1, expected(1));
    enc = d.beginCommands();
    takeBack(enc);
    d.wait(d.submit(enc));
    return out;
}

TEST_F(HandOff, ASurfaceTakenBackIsUploadedIntoAndHandedOffAgain) {
    if (!dev().caps().externalImages) GTEST_SKIP() << "Metal only";
    const std::vector<uint8_t> got = surfaceRoundTrip(dev());
    ASSERT_EQ(got.size(), 2 * kNv12 + kW * kH);
    auto oracle = oracleDevice();
    ASSERT_TRUE(oracle);
    EXPECT_EQ(surfaceRoundTrip(*oracle), got) << "derived synchronisation differs from the oracle";
    EXPECT_EQ(oracle->errorCount(), 0u);
}

// One texture per surface plane at a time: a second live import of a plane is refused (two handles would track the
// same bytes apart), another plane is not, and a plane can be imported again once its texture is destroyed, the new
// texture knowing what the old one's work left pending (a read of its write waits).
TEST(HandOffRules, APlaneIsImportedOnceAtATime) {
    NegativeDevice n;
    if (!n.create()) GTEST_SKIP() << "no device";
    Device& d = *n.dev;
    if (!d.caps().externalImages) GTEST_SKIP() << "Metal only";
    Producer p(d);
    Surface s;
    ASSERT_TRUE(p.ok() && s.create(p));
    const uint32_t before = d.errorCount();
    EXPECT_EQ(d.importTexture({Format::R8Unorm, kW, kH, 1, kTexSampled, "luma again"}, {s.io, 0}), nullptr);
    // Another IOSurfaceRef of the same surface, as a process receiving it through its Mach port holds.
    const mach_port_t port = IOSurfaceCreateMachPort(s.io);
    IOSurfaceRef other = IOSurfaceLookupFromMachPort(port);
    mach_port_deallocate(mach_task_self(), port);
    ASSERT_TRUE(other);
    EXPECT_NE(other, s.io) << "the lookup returned the same reference: the case would not test a distinct one";
    EXPECT_EQ(d.importTexture({Format::R8Unorm, kW, kH, 1, kTexSampled, "luma by another ref"}, {other, 0}), nullptr)
        << "the same plane through another reference to the surface";
    CFRelease(other);
    EXPECT_EQ(d.errorCount() - before, 2u);
    // A frame written into the planes, then the luma texture destroyed and the plane imported anew.
    CommandEncoder* enc = d.beginCommands();
    ASSERT_TRUE(p.record(enc, 0, 1, s.group));
    p.drop(s.group);
    p.drop(s.luma);
    Texture* again = d.importTexture({Format::R8Unorm, kW, kH, 1, kTexSampled | kTexCopySrc, "luma again"}, {s.io, 0});
    ASSERT_TRUE(again);
    EXPECT_EQ(d.errorCount() - before, 2u);
    Buffer* rb = d.createBuffer({256 * kH, kBufReadback | kBufCopyDst, "luma readback"});
    const uint64_t barriers = d.syncCounters().barriers;
    enc->copyTextureToBuffer(again, rb, 0, 256);
    EXPECT_GT(d.syncCounters().barriers, barriers) << "the new import's read did not wait for the old one's write";
    d.wait(d.submit(enc));
    const auto* rows = static_cast<const uint8_t*>(d.mapRead(rb));
    const Nv12 want = expected(0);
    uint32_t wrong = 0;
    for (uint32_t y = 0; y < kH; ++y) wrong += std::memcmp(rows + y * 256, want.data() + y * kW, kW) != 0;
    EXPECT_EQ(wrong, 0u) << "rows of the frame the re-imported plane read back wrong";
    d.destroy(rb);
    d.destroy(again);
}

// Controls: reading at submit (an early hand-off), and reusing a surface the consumer has not yet read (taken back
// after completion but before the consumer released it). Both read a wrong frame, every frame. The early read is
// made while a gate closed on the queue holds the frame's submission, and the gate opens only after it: the read
// precedes the producer's writes by program order. The reused surface is read after the frame that overwrote it
// completed.
TEST_F(HandOff, AnEarlyHandOffAndASurfaceReusedEarlyAreCaught) {
    if (!dev().caps().externalImages) GTEST_SKIP() << "Metal only";
    Producer p(dev());
    Surface s;
    ASSERT_TRUE(p.ok() && s.create(p));
    QueueGate gate(dev());
    constexpr uint32_t kFrames = 3;
    std::vector<Nv12> early, reused;
    uint32_t waitedWrong = 0;
    for (uint32_t f = 0; f < kFrames + 1; ++f) {
        CommandEncoder* enc = dev().beginCommands();
        if (f) {
            enc->takeBack(s.luma);  // as soon as the producer finished: the consumer has not read frame f - 1 yet
            enc->takeBack(s.chroma);
        }
        EXPECT_TRUE(p.record(enc, f, 1, s.group));
        enc->handOff(s.luma);
        enc->handOff(s.chroma);
        gate.close();
        const SubmitSerial serial = dev().submit(enc);
        if (f < kFrames) early.push_back(s.read());  // the consumer at submit time, before the frame can start
        gate.open();
        dev().wait(serial);
        const Nv12 after = s.read();  // after the completion: frame f, which the slow consumer of f - 1 sees too
        waitedWrong += after != expected(f);
        if (f) reused.push_back(after);
    }
    CommandEncoder* enc = dev().beginCommands();
    enc->takeBack(s.luma);
    enc->takeBack(s.chroma);
    dev().wait(dev().submit(enc));
    const uint32_t earlyWrong = wrongFrames(early), reusedWrong = wrongFrames(reused);
    recordObservation("handoff.early_hand_off_frames_wrong", std::to_string(earlyWrong) + " of " + std::to_string(kFrames));
    recordObservation("handoff.surface_reused_early_frames_wrong",
                      std::to_string(reusedWrong) + " of " + std::to_string(kFrames));
    recordObservation("handoff.read_after_completion_frames_wrong",
                      std::to_string(waitedWrong) + " of " + std::to_string(kFrames + 1));
    EXPECT_EQ(waitedWrong, 0u) << "a read after the gated submission completed did not see its frame";
    EXPECT_EQ(earlyWrong, kFrames) << "a read at submit saw the frame: the control did not see the early hand-off";
    EXPECT_EQ(reusedWrong, kFrames) << "the reused surface still held its frame: the control saw nothing";
}

#endif

// The protocol on Vulkan: the consumer's copy waits on the exported timeline for the serial that handed the buffer
// off, submitted right after the producer's submission; the renderer takes the buffer back once the copy is done.
// Returns the frames the consumer copied.
std::vector<Nv12> timelineProtocol(Device& d) {
    Producer p(d);
    Consumer c;
    if (!p.ok() || !c.init(d.caps().deviceUuid) || !c.importTimeline(d.exportTimeline())) {
        ADD_FAILURE() << "the producer, or the consumer and its timeline";
        return {};
    }
    Buffer* buf[2];
    BindGroup* g[2];
    int imported[2];
    for (int i = 0; i < 2; ++i) {
        buf[i] = p.keep(d.createBuffer({kNv12, kBufExport | kBufStorage, "nv12"}));
        g[i] = buf[i] ? p.bufferGroup(buf[i]) : nullptr;
        imported[i] = g[i] ? c.importBuffer(d.exportMemory(buf[i]), kNv12) : -1;
        if (imported[i] < 0) {
            ADD_FAILURE() << "the exported buffer or the consumer's import";
            return {};
        }
    }
    constexpr uint32_t kFrames = 6;
    std::vector<Nv12> got;
    for (uint32_t f = 0; f < kFrames; ++f) {
        const int k = int(f % 2);
        CommandEncoder* enc = d.beginCommands();
        if (f >= 2) enc->takeBack(buf[k]);  // the consumer's copy of frame f - 2 has returned
        EXPECT_TRUE(p.record(enc, f, 2, g[k]));
        enc->handOff(buf[k]);
        const SubmitSerial serial = d.submit(enc);
        got.push_back(c.read(imported[k], serial, true));
        d.wait(serial);  // the copy waited for it on the GPU; the renderer learns it here before taking it back
        if (f == 0) p.noteSpinTime(serial);
    }
    CommandEncoder* enc = d.beginCommands();
    enc->takeBack(buf[0]);
    enc->takeBack(buf[1]);
    d.wait(d.submit(enc));
    EXPECT_EQ(c.errors(), 0u) << "the consumer's validation errors";
    return got;
}

TEST_F(HandOff, ABufferReachesTheConsumerThroughTheTimeline) {
    if (!dev().caps().externalMemory) GTEST_SKIP() << "Vulkan with external memory only";
    const std::vector<Nv12> got = timelineProtocol(dev());
    ASSERT_EQ(got.size(), 6u);
    EXPECT_EQ(wrongFrames(got), 0u) << "frames the consumer copied differ from what the producer wrote";
    auto oracle = oracleDevice();
    ASSERT_TRUE(oracle);
    EXPECT_EQ(timelineProtocol(*oracle), got) << "derived synchronisation differs from the oracle";
    EXPECT_EQ(oracle->errorCount(), 0u);
}

// The round trip in the supported reuse order: a frame handed off and copied by the consumer, the buffer taken back
// and that submitted, then an upload into it, a copy out of it and the next frame written into it, handed off and
// copied. Returns the first frame, the copy of the upload and the second frame.
std::vector<uint8_t> bufferRoundTrip(Device& d) {
    Producer p(d);
    Consumer c;
    Buffer* buf = p.keep(d.createBuffer({kNv12, kBufExport | kBufStorage | kBufCopySrc | kBufCopyDst, "nv12"}));
    Buffer* rb = p.keep(d.createBuffer({kNv12, kBufReadback | kBufCopyDst, "nv12 readback"}));
    BindGroup* g = buf ? p.bufferGroup(buf) : nullptr;
    if (!p.ok() || !g || !rb || !c.init(d.caps().deviceUuid) || !c.importTimeline(d.exportTimeline())) {
        ADD_FAILURE() << "the producer, its buffers, or the consumer and its timeline";
        return {};
    }
    const int imported = c.importBuffer(d.exportMemory(buf), kNv12);
    if (imported < 0) {
        ADD_FAILURE() << "the consumer's import";
        return {};
    }
    CommandEncoder* enc = d.beginCommands();
    EXPECT_TRUE(p.record(enc, 0, 2, g));
    enc->handOff(buf);
    SubmitSerial serial = d.submit(enc);
    const Nv12 f0 = c.read(imported, serial, true);
    d.wait(serial);
    enc = d.beginCommands();
    enc->takeBack(buf);
    d.wait(d.submit(enc));
    std::vector<uint8_t> upload(kNv12);
    for (uint32_t i = 0; i < kNv12; ++i) upload[i] = uint8_t(i * 13 + 7);
    d.writeBuffer(buf, 0, upload.data(), kNv12);
    enc = d.beginCommands();
    enc->copyBufferToBuffer(buf, 0, rb, 0, kNv12);
    EXPECT_TRUE(p.record(enc, 1, 2, g));
    enc->handOff(buf);
    serial = d.submit(enc);
    const Nv12 f1 = c.read(imported, serial, true);
    d.wait(serial);
    const auto* copied = static_cast<const uint8_t*>(d.mapRead(rb));
    std::vector<uint8_t> out(f0.begin(), f0.end());
    if (copied) out.insert(out.end(), copied, copied + kNv12);
    out.insert(out.end(), f1.begin(), f1.end());
    EXPECT_EQ(f0, expected(0));
    EXPECT_TRUE(copied && std::equal(upload.begin(), upload.end(), copied)) << "the upload after take-back";
    EXPECT_EQ(f1, expected(1));
    enc = d.beginCommands();
    enc->takeBack(buf);
    d.wait(d.submit(enc));
    EXPECT_EQ(c.errors(), 0u) << "the consumer's validation errors";
    return out;
}

TEST_F(HandOff, ABufferTakenBackIsUploadedIntoAndHandedOffAgain) {
    if (!dev().caps().externalMemory) GTEST_SKIP() << "Vulkan with external memory only";
    const std::vector<uint8_t> got = bufferRoundTrip(dev());
    ASSERT_EQ(got.size(), 3u * kNv12);
    auto oracle = oracleDevice();
    ASSERT_TRUE(oracle);
    EXPECT_EQ(bufferRoundTrip(*oracle), got) << "derived synchronisation differs from the oracle";
    EXPECT_EQ(oracle->errorCount(), 0u);
}

// The hand-off's completion is the main queue's: a long copy-queue submission made just before it does not hold back
// taking the buffer back once the main queue's submission has completed (seen on the exported main timeline).
TEST_F(HandOff, ATakeBackWaitsForTheMainQueueOnly) {
    if (!dev().caps().externalMemory) GTEST_SKIP() << "Vulkan with external memory only";
    DeviceOptions o;
    o.copyQueue = true;
    std::unique_ptr<Device> d = makeDevice(o);
    ASSERT_TRUE(d);
    if (!d->caps().copyQueue) {
        if (requireCopyQueue()) FAIL() << "no copy queue, and PALLADION_REQUIRE_COPY_QUEUE=1";
        GTEST_SKIP() << "no copy queue";
    }
    Consumer c;
    ASSERT_TRUE(c.init(d->caps().deviceUuid) && c.importTimeline(d->exportTimeline()));
    constexpr uint64_t kBig = 256ull << 20;
    Buffer* buf = d->createBuffer({kNv12, kBufExport | kBufStorage, "nv12"});
    Buffer* big = d->createBuffer({kBig, kBufCopySrc, "big"});
    Buffer* big2 = d->createBuffer({kBig, kBufCopyDst, "big copy"});
    ASSERT_TRUE(buf && big && big2);
    CommandEncoder* copy = d->beginCommands(Queue::Copy);
    for (int i = 0; i < 16; ++i) copy->copyBufferToBuffer(big, 0, big2, 0, kBig);
    const SubmitSerial copySerial = d->submit(copy);
    CommandEncoder* enc = d->beginCommands();
    enc->handOff(buf);
    const SubmitSerial serial = d->submit(enc);
    ASSERT_TRUE(c.waitTimeline(serial)) << "the main queue's submission";
    const bool copyRunning = !d->completed(copySerial);
    recordObservation("handoff.take_back_while_copy_queue_busy", copyRunning ? "yes" : "no (the copy finished first)");
    const uint32_t before = d->errorCount();
    enc = d->beginCommands();
    enc->takeBack(buf);
    EXPECT_EQ(d->errorCount(), before) << "takeBack refused while only the copy queue was busy";
    d->wait(d->submit(enc));
    EXPECT_TRUE(copyRunning) << "the copy finished before the hand-off did: the case saw nothing";
    d->destroy(buf);
    d->destroy(big);
    d->destroy(big2);
    EXPECT_EQ(d->errorCount(), 0u);
    EXPECT_EQ(c.errors(), 0u) << "the consumer's validation errors";
}

// The consumer's copy of frames 0..2 in a protocol that leaves nothing to the scheduler: the buffer starts handed off
// with a frame of its own (kPrimer), and each frame's copy is submitted first, waiting on the timeline for the serial
// the frame's hand-off will signal (a wait before its signal), or, the control, not waiting. Without the wait the copy
// completes, and releases the buffer, before the producer's frame (its take-back included) is submitted: it reads
// the frame before, by program order. With the wait it cannot start until the hand-off signals. In both runs the copy's
// fence is watched for kHeld before the producer's frame is submitted: the unwaited copy must then complete (within
// finishCopy's ten seconds) before that frame, and a waited copy that completes within kHeld cannot have waited.
// Returns the frames copied; empty, with a failure, when a run cannot go on (a copy not completed, or completed too
// early): nothing is then taken back or reused after it.
constexpr uint32_t kPrimer = 200;
constexpr auto kHeld = std::chrono::seconds(1);
std::vector<Nv12> consumerFirst(Device& d, bool wait) {
    Producer p(d);
    Consumer c;
    Buffer* buf = p.keep(d.createBuffer({kNv12, kBufExport | kBufStorage, "nv12"}));
    BindGroup* g = buf ? p.bufferGroup(buf) : nullptr;
    if (!p.ok() || !g || !c.init(d.caps().deviceUuid) || !c.importTimeline(d.exportTimeline())) {
        ADD_FAILURE() << "the producer, its buffer, or the consumer and its timeline";
        return {};
    }
    const int imported = c.importBuffer(d.exportMemory(buf), kNv12);
    if (imported < 0) {
        ADD_FAILURE() << "the consumer's import";
        return {};
    }
    CommandEncoder* enc = d.beginCommands();
    EXPECT_TRUE(p.record(enc, kPrimer, 2, g));
    enc->handOff(buf);
    SubmitSerial serial = d.submit(enc);
    Nv12 primer;
    if (!c.submitCopy(imported, serial, true) || !c.finishCopy(primer)) return {};  // the buffer is the consumer's
    EXPECT_EQ(primer, expected(kPrimer)) << "the primer";
    d.wait(serial);
    std::vector<Nv12> got;
    for (uint32_t f = 0; f < 3; ++f) {
        const SubmitSerial next = serial + 1;  // the producer's next submission (it alone submits here)
        if (!c.submitCopy(imported, next, wait)) return {};
        const auto until = std::chrono::steady_clock::now() + kHeld;
        while (!c.copied() && std::chrono::steady_clock::now() < until) std::this_thread::yield();
        Nv12 copy;
        if (!wait) {
            // Nothing holds the unwaited copy back, so it is given finishCopy's full ten seconds rather than kHeld: a
            // loaded host may be slow, and only the waited run needs the window.
            if (!c.finishCopy(copy)) return {};  // released: the producer may take the buffer back
        } else if (c.copied()) {
            ADD_FAILURE() << "frame " << f << ": the waited copy completed before the producer's frame was submitted";
            return {};
        }
        enc = d.beginCommands();
        enc->takeBack(buf);  // the consumer has released it (waited copy: it acquires only after the hand-off below)
        EXPECT_TRUE(p.record(enc, f, 2, g));
        enc->handOff(buf);
        serial = d.submit(enc);
        EXPECT_EQ(serial, next) << "another submission came between: the copy waited for the wrong serial";
        if (wait && !c.finishCopy(copy)) return {};
        got.push_back(copy);
        d.wait(serial);
    }
    enc = d.beginCommands();
    enc->takeBack(buf);
    d.wait(d.submit(enc));
    EXPECT_EQ(c.errors(), 0u) << "the consumer's validation errors";
    return got;
}

// Controls: the consumer's copy without its wait on the timeline (a dropped CUDA wait), and the buffer taken back as
// soon as the producer finished and rewritten before the consumer copied it. Both read a wrong frame, every frame:
// the dropped wait by consumerFirst's ordering, whose waited run (the same protocol with the wait) reads every frame
// right; the early take-back because the consumer's copy follows the completion of the frame that overwrote it.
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
    const int imported = c.importBuffer(dev().exportMemory(buf), kNv12);
    ASSERT_GE(imported, 0);
    constexpr uint32_t kFrames = 3;
    std::vector<Nv12> early;
    SubmitSerial previous = 0;
    for (uint32_t f = 0; f < kFrames + 1; ++f) {
        CommandEncoder* enc = dev().beginCommands();
        if (f) enc->takeBack(buf);  // as soon as the producer finished: the consumer has not copied frame f - 1 yet
        EXPECT_TRUE(p.record(enc, f, 2, g));
        enc->handOff(buf);
        const SubmitSerial serial = dev().submit(enc);
        dev().wait(serial);
        if (f) early.push_back(c.read(imported, previous, true));  // the slow consumer's copy of frame f - 1
        previous = serial;
    }
    CommandEncoder* enc = dev().beginCommands();
    enc->takeBack(buf);
    dev().wait(dev().submit(enc));
    EXPECT_EQ(c.errors(), 0u) << "the consumer's validation errors";
    const std::vector<Nv12> dropped = consumerFirst(dev(), false), waited = consumerFirst(dev(), true);
    ASSERT_EQ(dropped.size(), kFrames);
    ASSERT_EQ(waited.size(), kFrames);
    const uint32_t droppedWrong = wrongFrames(dropped), earlyWrong = wrongFrames(early), waitedWrong = wrongFrames(waited);
    recordObservation("handoff.waited_copy_frames_wrong", std::to_string(waitedWrong) + " of " + std::to_string(kFrames));
    EXPECT_EQ(waitedWrong, 0u) << "the same protocol with the wait read a wrong frame";
    recordObservation("handoff.dropped_wait_frames_wrong", std::to_string(droppedWrong) + " of " + std::to_string(kFrames));
    recordObservation("handoff.taken_back_early_frames_wrong", std::to_string(earlyWrong) + " of " + std::to_string(kFrames));
    EXPECT_EQ(droppedWrong, kFrames) << "a copy without the wait saw the frame: the control did not see the dropped wait";
    EXPECT_EQ(earlyWrong, kFrames) << "the buffer taken back early still held its frame: the control saw nothing";
}

// The RHI's side of the rules, on a device of their own. Each wrong call is refused: it reports one error and
// changes nothing, which the calls after it observe. A resource that cannot be handed off is not; one that can is not
// a table element; one handed off cannot be used, uploaded into or destroyed, nor taken back before the submission
// that handed it off completed; one taken back cannot be uploaded into or destroyed until the encoder that took it
// back is submitted.
TEST(HandOffRules, AHandedOffResourceIsTheConsumersUntilTakenBack) {
    NegativeDevice n;
    if (!n.create()) GTEST_SKIP() << "no device";
    Device& d = *n.dev;
    const Caps& caps = d.caps();
    if (!caps.externalImages && !caps.externalMemory) GTEST_SKIP() << "this device hands nothing off";
    Producer p(d);
    ASSERT_TRUE(p.ok());
    Texture* plain = p.keep(d.createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexSampled | kTexCopyDst, "plain"}));
    Buffer* plainBuf = p.keep(d.createBuffer({16, kBufStorage, "plain buffer"}));
    Buffer* tableOut = p.keep(d.createBuffer({16, kBufStorage, "table out"}));
    Sampler* sampler = p.keep(d.createSampler({}));
    BindGroupLayout* tableLayout = p.keep(createBindGroupLayout(d, palladion::rhi::battery::resources(), 3));
    ASSERT_TRUE(plain && plainBuf && tableOut && sampler && tableLayout);
#ifdef __APPLE__
    Surface s;
    ASSERT_TRUE(caps.externalImages && s.create(p));
    BindGroup* g = s.group;
    auto handOff = [&](CommandEncoder* e) { e->handOff(s.luma), e->handOff(s.chroma); };
    auto takeBack = [&](CommandEncoder* e) { e->takeBack(s.luma), e->takeBack(s.chroma); };
    const uint32_t index = 1, perCall = 2;  // two planes, each refused
    Texture* tableTexture = s.luma;
    Buffer* tableBuffer = plainBuf;
    std::vector<uint8_t> px(kW * kH, 0xAB);
    auto upload = [&] { d.writeTexture(s.luma, px.data(), kW); };
    auto destroy = [&] { d.destroy(s.luma); };
    const Nv12 frame0 = expected(0);
    const std::vector<uint8_t> written(frame0.begin(), frame0.begin() + kW * kH);
    auto contents = [&] {  // the luma plane as the CPU sees it, once the uploads so far have run
        d.wait(d.submit(d.beginCommands()));
        Nv12 v = s.read();
        return std::vector<uint8_t>(v.begin(), v.begin() + kW * kH);
    };
#else
    Buffer* buf = p.keep(d.createBuffer({kNv12, kBufExport | kBufStorage | kBufCopySrc | kBufCopyDst, "nv12"}));
    Buffer* rb = p.keep(d.createBuffer({kNv12, kBufReadback | kBufCopyDst, "readback"}));
    ASSERT_TRUE(buf && rb);
    BindGroup* g = p.bufferGroup(buf);
    auto handOff = [&](CommandEncoder* e) { e->handOff(buf); };
    auto takeBack = [&](CommandEncoder* e) { e->takeBack(buf); };
    const uint32_t index = 2, perCall = 1;
    Texture* tableTexture = plain;
    Buffer* tableBuffer = buf;
    std::vector<uint8_t> px(kNv12, 0xAB);
    auto upload = [&] { d.writeBuffer(buf, 0, px.data(), kNv12); };
    auto destroy = [&] { d.destroy(buf); };
    const std::vector<uint8_t> written = expected(0);
    auto contents = [&] {
        CommandEncoder* e = d.beginCommands();
        e->copyBufferToBuffer(buf, 0, rb, 0, kNv12);
        d.wait(d.submit(e));
        const auto* q = static_cast<const uint8_t*>(d.mapRead(rb));
        return q ? std::vector<uint8_t>(q, q + kNv12) : std::vector<uint8_t>{};
    };
#endif
    ASSERT_TRUE(g);
    auto errorsSince = [&](uint32_t before) { return d.errorCount() - before; };
#ifndef __APPLE__
    {
        // An exported buffer is the main queue's: a copy-only encoder refuses it whichever queue runs that encoder
        // (this device has no copy queue, so the main queue would).
        const uint32_t before = d.errorCount();
        CommandEncoder* copy = d.beginCommands(Queue::Copy);
        copy->copyBufferToBuffer(buf, 0, rb, 0, kNv12);
        d.wait(d.submit(copy));
        EXPECT_EQ(errorsSince(before), 1u) << "an exported buffer in a copy-only encoder";
    }
#endif
    // A table holding a resource that can be handed off is refused; the same table of plain resources is not.
    auto tableOf = [&](Texture* t, Buffer* b) {
        std::vector<BindGroupEntry> e;
        for (uint32_t i = 0; i < 256; ++i) {
            e.push_back(bindTexture(0, i ? plain : t));
            e.back().arrayElement = i;
        }
        for (uint32_t i = 0; i < 3; ++i) {
            e.push_back(bindBuffer(1, i ? plainBuf : b));
            e.back().arrayElement = i;
        }
        for (uint32_t i = 0; i < 2; ++i) {
            e.push_back(bindSampler(2, sampler));
            e.back().arrayElement = i;
        }
        e.push_back(bindBuffer(3, tableOut));
        return d.createBindGroup({tableLayout, e, "table"});
    };
    uint32_t before = d.errorCount();
    EXPECT_EQ(tableOf(tableTexture, tableBuffer), nullptr) << "a table element that can be handed off";
    EXPECT_EQ(errorsSince(before), 1u);
    BindGroup* plainTable = p.keep(tableOf(plain, plainBuf));
    EXPECT_TRUE(plainTable) << "the same table of plain resources";
    EXPECT_EQ(errorsSince(before), 1u);

    before = d.errorCount();
    CommandEncoder* enc = d.beginCommands();
    enc->handOff(plain);  // not an imported surface or an exported buffer
    EXPECT_EQ(errorsSince(before), 1u) << "handOff of a plain texture";
    ASSERT_TRUE(p.record(enc, 0, index, g));
    handOff(enc);
    const SubmitSerial serial = d.submit(enc);
    enc = d.beginCommands();
    before = d.errorCount();
    takeBack(enc);  // the chain is still running: not completed
    EXPECT_EQ(errorsSince(before), perCall) << "takeBack before completion";
    before = d.errorCount();
    BindGroup* gs[] = {g};
    EXPECT_EQ(enc->beginComputePass({gs, "use while handed off"}), nullptr) << "a pass using it, still handed off";
    EXPECT_EQ(errorsSince(before), perCall);  // one per handed-off resource it declares
    before = d.errorCount();
    upload();
    destroy();
    EXPECT_EQ(errorsSince(before), 2u) << "an upload into it and its destruction while handed off";
    d.submit(enc);
    d.wait(serial);
    // Now completed: taken back, but uploads and destruction wait for the encoder's submission.
    enc = d.beginCommands();
    before = d.errorCount();
    takeBack(enc);
    EXPECT_EQ(errorsSince(before), 0u) << "takeBack after completion";
    upload();
    destroy();
    EXPECT_EQ(errorsSince(before), 2u) << "an upload into it and its destruction before the take-back is submitted";
    d.wait(d.submit(enc));
    EXPECT_EQ(contents(), written) << "a refused upload changed the resource, or the frame did not reach it";
    before = d.errorCount();
    upload();  // the supported order: after the encoder that took it back was submitted
    EXPECT_EQ(contents(), px) << "the upload after the take-back's submission";
    EXPECT_EQ(errorsSince(before), 0u);
}

}  // namespace
}  // namespace battery
