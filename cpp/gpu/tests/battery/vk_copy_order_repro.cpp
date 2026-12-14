// vk_copy_order_repro.cpp: a copy that reads bytes from before a write the specification orders ahead of it.
//
// Build:  c++ -std=c++17 -O1 vk_copy_order_repro.cpp -o vk_copy_order_repro -lvulkan
// Run:    ./vk_copy_order_repro   (exit 0: both reproductions read right; 1: either reads wrong; 2: could not run)
//
// Two reproductions, each followed by neighbours that change one thing: "base" (two command buffers, below) and
// "image-writer" (one command buffer, at the end of this comment).
//
// The base, two command buffers A and B, adjacent in ONE vkQueueSubmit2, on new buffers:
//   A: vkCmdFillBuffer(S, [0,1024), word); BARRIER; vkCmdCopyBuffer(S [0,1024) -> S [1024,2048))     <- the writer, A's last command
//   B: vkCmdCopyBuffer(S [0,1024) -> R [0,1024)); BARRIER; vkCmdCopyBuffer(S [1024,2048) -> R [1024,2048))  <- the probe
//   H: barrier COPY|CLEAR, TRANSFER_WRITE -> HOST, HOST_READ
// BARRIER is one VkMemoryBarrier2 through vkCmdPipelineBarrier2: srcStage COPY|CLEAR, srcAccess TRANSFER_WRITE,
// dstStage COPY|CLEAR, dstAccess TRANSFER_READ. B's barrier orders A's writer copy before B's probe copy (submission
// order across command buffers of one submission), so R [1024,2048) must hold `word` throughout. The submission
// signals a timeline semaphore, the host waits on it, then reads R (host-visible, coherent).
//
// Each case changes one thing from the base and runs kRuns times, each run with new buffers, command pools, command
// buffers and semaphore, and a different fill word. A case prints "wrong k/n" (k runs read wrong bytes) or "right".
// Nothing here touches S from the host. Validation layers are not enabled (set VK_INSTANCE_LAYERS to add them).
//
// "image-writer", one command buffer after one that fills U [0,1024) in the same vkQueueSubmit2:
//   [BARRIER; vkCmdCopyImageToBuffer(image -> S [1024,2048)) <- the writer; vkCmdCopyBuffer(U [0,1024) -> R [0,1024)),
//    with no barrier before it; BARRIER; vkCmdCopyBuffer(S [1024,2048) -> R [1024,2048)) <- the probe]; then H.
// The image is 16 x 16 R32_UINT, optimal tiling, in GENERAL, cleared to `word` in an earlier waited submission. The
// second BARRIER orders the image-to-buffer copy before the probe, so R [1024,2048) must hold `word` throughout. Its
// neighbour widens that barrier's source to ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE.
#include <vulkan/vulkan.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr int kRuns = 4;
constexpr VkDeviceSize kSlot = 1024, kBytes = 2048;
constexpr uint64_t kWaitNs = 5'000'000'000ull;
constexpr uint32_t kSentinelX = 0x5E7A5E7Au, kSentinelY = 0x5E7B5E7Bu, kOther = 0x0BADF00Du;
constexpr VkPipelineStageFlags2 kCopyClear = VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
constexpr VkAccessFlags2 kMemRW = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;

#define VKC(call)                                                                                              \
    do {                                                                                                       \
        VkResult r_ = (call);                                                                                  \
        if (r_ != VK_SUCCESS) throw std::runtime_error(std::string(#call) + " returned " + std::to_string(r_)); \
    } while (0)

struct Bar {
    VkPipelineStageFlags2 srcStage, dstStage;
    VkAccessFlags2 srcAccess, dstAccess;
};
const Bar kBar{kCopyClear, kCopyClear, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
const Bar kHostBar{kCopyClear, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_HOST_READ_BIT};

enum Buf { S, R, U, kBufs };  // scratch, readback, an unrelated scratch buffer
enum class Op { Fill, Copy, Barrier, ImageToBuffer };
struct Cmd {
    Op op;
    Buf src, dst;
    VkDeviceSize srcOff, dstOff;
    uint32_t word;  // a fill's word; 0: the run's word
    Bar bar;
};
Cmd fill(Buf b, VkDeviceSize off, uint32_t w = 0) { return {Op::Fill, S, b, 0, off, w, kBar}; }
Cmd copy(Buf s, VkDeviceSize so, Buf d, VkDeviceSize dOff) { return {Op::Copy, s, d, so, dOff, 0, kBar}; }
Cmd barrier(Bar b = kBar) { return {Op::Barrier, S, S, 0, 0, 0, b}; }
Cmd imageToBuffer(Buf d, VkDeviceSize off) { return {Op::ImageToBuffer, S, d, 0, off, 0, kBar}; }

using CB = std::vector<Cmd>;
struct Case {
    const char* name;
    const char* change;
    std::vector<CB> cbs;
    std::vector<std::vector<int>> submits;  // the last submission signals the timeline
    bool prefillS = false;                  // an earlier, waited submission fills S's two slots
    bool repro = false;                     // one of the two reproductions: its wrong read sets the exit status
    bool image = false;                     // uses the image, cleared to the run's word in an earlier waited submission
};

struct Dev {
    VkInstance inst = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkPhysicalDeviceMemoryProperties mem{};
};

void openDevice(Dev& d) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "vk-copy-order-repro";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VKC(vkCreateInstance(&ici, nullptr, &d.inst));
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(d.inst, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(d.inst, &n, all.data());
    int best = -1, bestScore = -1;
    for (uint32_t i = 0; i < n; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(all[i], &p);
        int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
        if (p.apiVersion < VK_API_VERSION_1_3) score = -1;
        if (score > bestScore) bestScore = score, best = int(i);
    }
    if (best < 0) throw std::runtime_error("no Vulkan 1.3 device");
    d.phys = all[size_t(best)];
    vkGetPhysicalDeviceMemoryProperties(d.phys, &d.mem);
    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &qn, qf.data());
    d.family = qn;
    for (uint32_t i = 0; i < qn && d.family == qn; ++i)
        if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) d.family = i;
    if (d.family == qn) throw std::runtime_error("no graphics and compute queue family");

    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    v13.synchronization2 = VK_TRUE;
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    v12.pNext = &v13;
    v12.timelineSemaphore = VK_TRUE;
    v12.bufferDeviceAddress = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &v12;
    const float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = d.family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &f2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    VKC(vkCreateDevice(d.phys, &dci, nullptr, &d.dev));
    vkGetDeviceQueue(d.dev, d.family, 0, &d.queue);
}

void printDevice(const Dev& d) {
    VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &drv;
    vkGetPhysicalDeviceProperties2(d.phys, &p2);
    const uint32_t v = p2.properties.apiVersion;
    std::printf("device %s, driver %s %s, Vulkan %u.%u.%u\n", p2.properties.deviceName, drv.driverName, drv.driverInfo,
                VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v));
}

struct Buffer {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    void* map = nullptr;
};

uint32_t pickType(const Dev& d, uint32_t bits, std::vector<VkMemoryPropertyFlags> prefs) {
    for (VkMemoryPropertyFlags want : prefs)
        for (uint32_t i = 0; i < d.mem.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (d.mem.memoryTypes[i].propertyFlags & want) == want) return i;
    throw std::runtime_error("no memory type");
}

// S and U: device-local (and host-visible where such a type exists, unmapped use only); R: host-visible, coherent,
// cached where possible. Usages and the device-address allocation as in the application where this was found.
Buffer makeBuffer(const Dev& d, bool readback) {
    constexpr VkMemoryPropertyFlags L = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, V = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                    C = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, H = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    Buffer b;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = kBytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    VKC(vkCreateBuffer(d.dev, &bci, nullptr, &b.buf));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(d.dev, b.buf, &req);
    VkMemoryAllocateFlagsInfo fi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.pNext = &fi;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = readback ? pickType(d, req.memoryTypeBits, {V | C | H, V | C}) : pickType(d, req.memoryTypeBits, {L | V | C, L});
    VKC(vkAllocateMemory(d.dev, &mai, nullptr, &b.mem));
    VKC(vkBindBufferMemory(d.dev, b.buf, b.mem, 0));
    if (readback) VKC(vkMapMemory(d.dev, b.mem, 0, VK_WHOLE_SIZE, 0, &b.map));
    return b;
}

struct Run {
    const Dev& d;
    Buffer bufs[kBufs];
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory imageMem = VK_NULL_HANDLE;
    VkSemaphore timeline = VK_NULL_HANDLE;
    uint64_t value = 0;
    std::vector<VkCommandPool> pools;
    explicit Run(const Dev& dev) : d(dev) {}
    ~Run() {
        for (VkCommandPool p : pools) vkDestroyCommandPool(d.dev, p, nullptr);
        for (Buffer& b : bufs) {
            if (b.buf) vkDestroyBuffer(d.dev, b.buf, nullptr);
            if (b.mem) vkFreeMemory(d.dev, b.mem, nullptr);
        }
        if (image) vkDestroyImage(d.dev, image, nullptr);
        if (imageMem) vkFreeMemory(d.dev, imageMem, nullptr);
        if (timeline) vkDestroySemaphore(d.dev, timeline, nullptr);
    }
    VkCommandBuffer begin() {  // one TRANSIENT pool per command buffer, ONE_TIME_SUBMIT
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pci.queueFamilyIndex = d.family;
        VkCommandPool pool;
        VKC(vkCreateCommandPool(d.dev, &pci, nullptr, &pool));
        pools.push_back(pool);
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VkCommandBuffer cb;
        VKC(vkAllocateCommandBuffers(d.dev, &ai, &cb));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VKC(vkBeginCommandBuffer(cb, &bi));
        return cb;
    }
    void record(VkCommandBuffer cb, const Cmd& c, uint32_t word) {
        if (c.op == Op::Fill) {
            vkCmdFillBuffer(cb, bufs[c.dst].buf, c.dstOff, kSlot, c.word ? c.word : word);
        } else if (c.op == Op::Copy) {
            const VkBufferCopy rg{c.srcOff, c.dstOff, kSlot};
            vkCmdCopyBuffer(cb, bufs[c.src].buf, bufs[c.dst].buf, 1, &rg);
        } else if (c.op == Op::ImageToBuffer) {
            VkBufferImageCopy rg{};
            rg.bufferOffset = c.dstOff;
            rg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            rg.imageExtent = {16, 16, 1};
            vkCmdCopyImageToBuffer(cb, image, VK_IMAGE_LAYOUT_GENERAL, bufs[c.dst].buf, 1, &rg);
        } else {
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = c.bar.srcStage, mb.srcAccessMask = c.bar.srcAccess;
            mb.dstStageMask = c.bar.dstStage, mb.dstAccessMask = c.bar.dstAccess;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1;
            di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
        }
    }
    void submit(const std::vector<VkCommandBuffer>& cbs, bool signal) {
        std::vector<VkCommandBufferSubmitInfo> infos;
        for (VkCommandBuffer cb : cbs) {
            VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
            ci.commandBuffer = cb;
            infos.push_back(ci);
        }
        VkSemaphoreSubmitInfo sig{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        sig.semaphore = timeline;
        sig.value = value + 1;
        sig.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        si.commandBufferInfoCount = uint32_t(infos.size());
        si.pCommandBufferInfos = infos.data();
        si.signalSemaphoreInfoCount = signal ? 1 : 0;
        si.pSignalSemaphoreInfos = &sig;
        VKC(vkQueueSubmit2(d.queue, 1, &si, VK_NULL_HANDLE));
        if (signal) ++value;
    }
    void wait() {
        VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
        wi.semaphoreCount = 1;
        wi.pSemaphores = &timeline;
        wi.pValues = &value;
        const VkResult r = vkWaitSemaphores(d.dev, &wi, kWaitNs);
        if (r != VK_SUCCESS) {
            std::fprintf(stderr, "vkWaitSemaphores returned %d; exiting without cleanup\n", int(r));
            std::_Exit(2);
        }
    }
};

// One run of a case on new objects; returns the number of probe words that are not `word`, and the first word read.
uint32_t runOnce(const Dev& d, const Case& c, uint32_t word, uint32_t& first) {
    Run r(d);
    r.bufs[S] = makeBuffer(d, false);
    r.bufs[R] = makeBuffer(d, true);
    r.bufs[U] = makeBuffer(d, false);
    VkSemaphoreTypeCreateInfo tci{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    tci.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    sci.pNext = &tci;
    VKC(vkCreateSemaphore(d.dev, &sci, nullptr, &r.timeline));
    if (c.image) {
        // A 16 x 16 R32_UINT image (one kilobyte), device-local, moved to GENERAL and cleared to `word` in a waited
        // submission that ends with a barrier making the clear visible to later copies.
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R32_UINT;
        ici.extent = {16, 16, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VKC(vkCreateImage(d.dev, &ici, nullptr, &r.image));
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(d.dev, r.image, &req);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = pickType(d, req.memoryTypeBits, {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0});
        VKC(vkAllocateMemory(d.dev, &mai, nullptr, &r.imageMem));
        VKC(vkBindImageMemory(d.dev, r.image, r.imageMem, 0));
        const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkCommandBuffer cb = r.begin();
        VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        ib.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
        ib.dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
        ib.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        ib.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        ib.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.image = r.image;
        ib.subresourceRange = all;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &ib;
        vkCmdPipelineBarrier2(cb, &di);
        VkClearColorValue v{};
        for (uint32_t& u : v.uint32) u = word;
        vkCmdClearColorImage(cb, r.image, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &all);
        r.record(cb, barrier({VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                              VK_ACCESS_2_TRANSFER_READ_BIT}),
                 0);
        VKC(vkEndCommandBuffer(cb));
        r.submit({cb}, true);
        r.wait();
    }
    if (c.prefillS) {
        VkCommandBuffer cb = r.begin();
        r.record(cb, fill(S, 0, kSentinelX), 0);
        r.record(cb, fill(S, kSlot, kSentinelY), 0);
        r.record(cb, barrier({VK_PIPELINE_STAGE_2_CLEAR_BIT, kCopyClear, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                              VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT}),
                 0);
        VKC(vkEndCommandBuffer(cb));
        r.submit({cb}, true);
        r.wait();
    }
    std::vector<VkCommandBuffer> cbs;
    for (const CB& cmds : c.cbs) {
        VkCommandBuffer cb = r.begin();
        for (const Cmd& x : cmds) r.record(cb, x, word);
        VKC(vkEndCommandBuffer(cb));
        cbs.push_back(cb);
    }
    for (size_t s = 0; s < c.submits.size(); ++s) {
        std::vector<VkCommandBuffer> these;
        for (int i : c.submits[s]) these.push_back(cbs[size_t(i)]);
        r.submit(these, s + 1 == c.submits.size());
    }
    r.wait();
    const auto* w = static_cast<const uint32_t*>(r.bufs[R].map) + kSlot / 4;
    first = w[0];
    uint32_t bad = 0;
    for (VkDeviceSize i = 0; i < kSlot / 4; ++i) bad += w[i] != word;
    return bad;
}

uint32_t wordOf(int c, int run) {  // a different nonzero word in every run of every case
    uint32_t h = 0x9E3779B9u * uint32_t(c * 16 + run + 1);
    h ^= h >> 15, h *= 0x85EBCA6Bu, h ^= h >> 13;
    return (h == 0 || h == kSentinelX || h == kSentinelY || h == kOther) ? 0x1234ABCDu + uint32_t(run) : h;
}

std::vector<Case> cases() {
    const CB A = {fill(S, 0), barrier(), copy(S, 0, S, kSlot)};
    const CB B = {copy(S, 0, R, 0), barrier(), copy(S, kSlot, R, kSlot)};
    const CB H = {barrier(kHostBar)};
    std::vector<Case> v;
    v.push_back({"base", "A and B adjacent in one submission, B = [copy; barrier; probe]", {A, B, H}, {{0, 1, 2}}});
    v.push_back({"barrier-first-in-B", "B = [barrier; copy; probe]", {A, {barrier(), copy(S, 0, R, 0), copy(S, kSlot, R, kSlot)}, H}, {{0, 1, 2}}});
    CB AB = A;
    AB.insert(AB.end(), B.begin(), B.end());
    v.push_back({"one-command-buffer", "A's commands then B's in one command buffer", {AB, H}, {{0, 1}}});
    v.push_back({"two-submits", "A in one vkQueueSubmit2, B and H in the next", {A, B, H}, {{0}, {1, 2}}});
    CB A2 = A;
    A2.push_back(fill(U, 0, kOther));
    v.push_back({"command-after-writer", "one more command (a fill of an unrelated buffer) after A's writer copy", {A2, B, H}, {{0, 1, 2}}});
    v.push_back({"A-barrier-first", "the fill in a command buffer of its own; A = [barrier; writer copy]", {{fill(S, 0)}, {barrier(), copy(S, 0, S, kSlot)}, B, H}, {{0, 1, 2, 3}}});
    Case pre{"buffers-used-before", "an earlier waited submission filled S with other words", {A, B, H}, {{0, 1, 2}}};
    pre.prefillS = true;
    v.push_back(pre);
    v.push_back({"widened-barrier", "B's barrier source widened to ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE",
                 {A, {copy(S, 0, R, 0), barrier({VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, kCopyClear, kMemRW, VK_ACCESS_2_TRANSFER_READ_BIT}), copy(S, kSlot, R, kSlot)}, H},
                 {{0, 1, 2}}});
    v.front().repro = true;
    // The one-command-buffer reproduction and its neighbour.
    const CB U0 = {fill(U, 0, kOther)};
    auto imageWriter = [&](const char* name, const char* change, Bar probeBar) {
        Case c{name, change, {U0, {barrier(), imageToBuffer(S, kSlot), copy(U, 0, R, 0), barrier(probeBar), copy(S, kSlot, R, kSlot)}, H}, {{0, 1, 2}}};
        c.image = true;
        return c;
    };
    v.push_back(imageWriter("image-writer", "one command buffer [barrier; image -> S; copy U -> R; barrier; probe], after one that fills U", kBar));
    v.back().repro = true;
    v.push_back(imageWriter("image-writer-wide-src", "image-writer with the probe's barrier source widened to ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE",
                            {VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, kCopyClear, kMemRW, VK_ACCESS_2_TRANSFER_READ_BIT}));
    return v;
}

}  // namespace

int main() {
    Dev d;
    try {
        openDevice(d);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "could not open a device: %s\n", e.what());
        return 2;
    }
    printDevice(d);
    std::string failed;
    const std::vector<Case> cs = cases();
    for (size_t i = 0; i < cs.size(); ++i) {
        int wrong = 0;
        std::string reads;
        try {
            for (int run = 0; run < kRuns; ++run) {
                const uint32_t word = wordOf(int(i), run);
                uint32_t first = 0;
                const uint32_t bad = runOnce(d, cs[i], word, first);
                char t[64];
                std::snprintf(t, sizeof t, " %08x%s%08x", first, bad ? "!=" : "=", word);
                reads += t;
                wrong += bad ? 1 : 0;
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: %s\n", cs[i].name, e.what());
            return 2;
        }
        if (cs[i].repro && wrong) failed += std::string(failed.empty() ? "" : ", ") + cs[i].name;
        if (wrong) std::printf("%-22s wrong %d/%d  (%s; first word read != expected:%s)\n", cs[i].name, wrong, kRuns, cs[i].change, reads.c_str());
        else std::printf("%-22s right       (%s)\n", cs[i].name, cs[i].change);
    }
    vkDestroyDevice(d.dev, nullptr);
    vkDestroyInstance(d.inst, nullptr);
    if (failed.empty()) std::printf("PASS: both reproductions read right\n");
    else std::printf("FAIL: %s read bytes from before the ordered write\n", failed.c_str());
    return failed.empty() ? 0 : 1;
}
