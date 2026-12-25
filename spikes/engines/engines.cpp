// Which NVENC engine the driver gives each session, and what a video costs that is partly in strips and partly in whole
// pictures (docs/doperpowers/plans/2026-12-22-c12-n4-strips.md, "At 1080p"). Needs a card with NVENC and nothing of the
// engine's: g++ -std=c++20 -O2 -I<nv-codec-headers>/include -I<vulkan>/include engines.cpp -L<vulkan>/lib -lvulkan -ldl -lpthread
//
//   engines pairs <list>           opens the sessions of <list> in its order (w: whole, s: strip) and codes each pair at once
//   engines mix <order> <a> <b>    two streams, <order> as above with capitals for the second one's sessions
//                                  (w s*8 W S*8), <a> and <b>: runs of pictures, e.g. w200,k3x400 (400 pictures of 3 strips)
#include <ffnvcodec/dynlink_loader.h>

#include <dlfcn.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

using Clock = std::chrono::steady_clock;
static double ms(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

#ifndef HIGH_PICTURE
#define HIGH_PICTURE 1080
#endif
#ifndef BYTES
#define BYTES 2  // of a sample: 1 for 8 bits
#endif
constexpr uint32_t H = HIGH_PICTURE, W = H / 9 * 16, PITCH = BYTES * W, SURFACES = 32;
constexpr uint32_t ROWS[8] = {160, 160, 128, 128, 128, 128, 128, 120};

CudaFunctions* cu;
NvencFunctions* nvf;
CUcontext ctx;
NV_ENCODE_API_FUNCTION_LIST nv{NV_ENCODE_API_FUNCTION_LIST_VER};
CUdeviceptr surfaces[SURFACES];

// What NVENC asks of the card's shaders, by what the sessions are told (all off: as the sink has it).
//   KEEP=1    an input stays mapped from its first picture on      ARRAY=1  inputs are CUDA arrays
//   ONE=1     of one plane, with the colour under the picture from a multiple of ALIGN rows on (128); else NVENC's own two
//   VULKAN=1  as COPY=1 with ARRAY=1, the copy by a Vulkan device's transfer queue; WAIT=1: the submitting thread waits for it
//   BATCH=1   as COPY=1 with ARRAY=1, by CUDA's batch copy, which may use a copy engine (2: told not to)
//   SYNC=n    what orders the batch copy before the encoder's reading: 0 the streams that NVENC is told, 1 the default
//             stream waits for an event of the copy's, 2 this thread waits, 3 nothing. WINDOW=1 leaves the encoder idle,
//             so that it reads at once: only then does a hash say whether that held.
//   HALVES=1  two strips are the picture's halves
//   COLS=n    strips are n columns wide, from column 128 on; WIDE=1: their arrays as wide as the picture
//   HIGH=n    arrays are n rows high at least
//   FILL=n    arrays are full of bytes n before their first picture: beside the picture they stay so (needs COPY=1)
//   FINE=n    every EVERY-th picture (30) is quantised n finer, by QPMAP=1 a map of differences that is given with it, or by
//             setting the session's constant quantiser before and after it. SIZES=1: each picture's bytes, the parameter sets
//   HASH=1    a hash of each session's stream
//   COPY=1    each session has inputs of its own, and the card copies its part of the surface there for each picture
//   PLAIN=1   everything that the guide says runs in CUDA is switched off by name, whatever the preset says
//   AQ=1      spatial adaptive quantisation                        MAPS=1   maps and unmaps, codes nothing
static bool told(const char* name) { const char* v = std::getenv(name); return v && *v != '0'; }
static const bool BATCH = told("BATCH"), WIDE = told("WIDE"), ONE = told("ONE") || told("VULKAN"), KEEP = told("KEEP"), ARRAY = told("ARRAY") || told("VULKAN") || told("BATCH"), PLAIN = told("PLAIN"), AQ = told("AQ"), MAPS = told("MAPS"), COPY = told("COPY") || told("VULKAN") || told("BATCH"), VULKAN = told("VULKAN"), WAIT = told("WAIT"), HASH = told("HASH");

static const int SYNC = std::getenv("SYNC") ? std::atoi(std::getenv("SYNC")) : 1;

#define NV(x) do { if (const int nv_ = int(x); nv_) { std::fprintf(stderr, "%s: %d\n", #x, nv_); std::fflush(stdout); std::_Exit(1); } } while (0)

// What nv-codec-headers leave out of CUDA's (cuda.h, 13.1 on): a copy that may run beside the shaders, on a copy engine.
struct Beside {
    struct Operand {
        int type = 0;  // 1: a pointer, 2: an array
        union {
            struct { CUdeviceptr at; size_t row, layer; int hint[2]; } ptr;
            struct { CUarray array; size_t x, y, z; } array;
        };
        Operand() : ptr{} {}
    };
    struct Op {
        Operand from, to;
        size_t width, height, depth = 1;  // in elements
        int order = 1;                    // the source as the stream has it by then
        unsigned flags = 0;               // 1: beside the shaders if it can
    };
    CUresult (*copy)(size_t, Op*, unsigned long long, CUstream) = nullptr;
    void open() {
        copy = reinterpret_cast<decltype(copy)>(dlsym(dlopen("libcuda.so.1", RTLD_NOW), "cuMemcpy3DBatchAsync_v2"));
        if (!copy) std::printf("this driver has no such copy\n"), std::exit(1);
    }
} beside;

// A device of its own on the same card, with its copy engine's queue and nothing else.
struct Copier {
    // How the encoder's images are made, by number in USE (1: a shader may write them too).
    static uint32_t number(const char* name, uint32_t none) { const char* v = std::getenv(name); return v ? uint32_t(std::strtoul(v, nullptr, 0)) : none; }
    const uint32_t use = number("USE", 0);
    VkInstance instance;
    VkPhysicalDevice phys;
    VkDevice dev;
    VkQueue queue;
    uint32_t family = 0;
    VkCommandPool pool;
    VkSemaphore done;  // a timeline: the copies so far
    CUexternalSemaphore cudaDone;
    uint64_t n = 0;
    std::mutex m;
    VkBuffer from[SURFACES];
    PFN_vkGetMemoryFdKHR memoryFd;

    uint32_t type(uint32_t bits) const {
        VkPhysicalDeviceMemoryProperties p;
        vkGetPhysicalDeviceMemoryProperties(phys, &p);
        for (uint32_t i = 0; i < p.memoryTypeCount; ++i)
            if (bits >> i & 1 && p.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) return i;
        std::exit(1);
    }
    // Memory of one buffer's or image's own, and CUDA's view of it.
    CUexternalMemory memory(const VkMemoryRequirements& need, VkBuffer b, VkImage i) {
        VkMemoryDedicatedAllocateInfo di{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, i, b};
        VkExportMemoryAllocateInfo ei{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &di, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &ei, need.size, type(need.memoryTypeBits)};
        VkDeviceMemory at;
        NV(vkAllocateMemory(dev, &ai, nullptr, &at));
        if (b) NV(vkBindBufferMemory(dev, b, at, 0));
        else NV(vkBindImageMemory(dev, i, at, 0));
        VkMemoryGetFdInfoKHR gi{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, nullptr, at, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
        CUDA_EXTERNAL_MEMORY_HANDLE_DESC h{};
        h.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD, h.size = need.size, h.flags = 1;  // CUDA_EXTERNAL_MEMORY_DEDICATED
        NV(memoryFd(dev, &gi, &h.handle.fd));
        CUexternalMemory out;
        NV(cu->cuImportExternalMemory(&out, &h));
        return out;
    }
    void open() {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion = VK_API_VERSION_1_3;
        VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ici.pApplicationInfo = &app;
        NV(vkCreateInstance(&ici, nullptr, &instance));
        uint32_t c = 8;
        VkPhysicalDevice ps[8];
        vkEnumeratePhysicalDevices(instance, &c, ps);
        phys = VK_NULL_HANDLE;
        for (uint32_t i = 0; i < c; ++i) {
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(ps[i], &p);
            if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) phys = ps[i];
        }
        VkQueueFamilyProperties q[16];
        c = 16;
        vkGetPhysicalDeviceQueueFamilyProperties(phys, &c, q);
        for (family = 0; family < c; ++family)
            if (q[family].queueFlags & VK_QUEUE_TRANSFER_BIT && !(q[family].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))) break;
        const float one = 1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &one};
        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        f13.synchronization2 = 1;
        VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
        f12.timelineSemaphore = 1;
        const char* ext[] = {VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME};
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f12};
        di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi, di.enabledExtensionCount = 2, di.ppEnabledExtensionNames = ext;
        NV(vkCreateDevice(phys, &di, nullptr, &dev));
        vkGetDeviceQueue(dev, family, 0, &queue);
        memoryFd = PFN_vkGetMemoryFdKHR(vkGetDeviceProcAddr(dev, "vkGetMemoryFdKHR"));
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, family};
        NV(vkCreateCommandPool(dev, &pi, nullptr, &pool));
        VkExportSemaphoreCreateInfo xi{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, nullptr, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT};
        VkSemaphoreTypeCreateInfo ti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, &xi, VK_SEMAPHORE_TYPE_TIMELINE, 0};
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &ti};
        NV(vkCreateSemaphore(dev, &si, nullptr, &done));
        VkSemaphoreGetFdInfoKHR gi{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, nullptr, done, VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT};
        CUDA_EXTERNAL_SEMAPHORE_HANDLE_DESC h{};
        h.type = CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_TIMELINE_SEMAPHORE_FD;
        NV(PFN_vkGetSemaphoreFdKHR(vkGetDeviceProcAddr(dev, "vkGetSemaphoreFdKHR"))(dev, &gi, &h.handle.fd));
        NV(cu->cuImportExternalSemaphore(&cudaDone, &h));
        for (uint32_t i = 0; i < SURFACES; ++i) {  // the surfaces, as the renderer's are: Vulkan buffers that CUDA sees
            VkExternalMemoryBufferCreateInfo ebi{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, nullptr, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
            VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &ebi, 0, size_t(PITCH) * H * 3 / 2, VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
            NV(vkCreateBuffer(dev, &bi, nullptr, &from[i]));
            VkMemoryRequirements need;
            vkGetBufferMemoryRequirements(dev, from[i], &need);
            CUDA_EXTERNAL_MEMORY_BUFFER_DESC bd{};
            bd.size = bi.size;
            NV(cu->cuExternalMemoryGetMappedBuffer(&surfaces[i], memory(need, from[i], VK_NULL_HANDLE), &bd));
        }
    }
    VkCommandBuffer begin() {
        VkCommandBufferAllocateInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        VkCommandBuffer cb;
        NV(vkAllocateCommandBuffers(dev, &ci, &cb));
        VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT};
        NV(vkBeginCommandBuffer(cb, &b));
        return cb;
    }
    uint64_t submit(VkCommandBuffer cb) {
        VkCommandBufferSubmitInfo c{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, cb};
        std::lock_guard l(m);
        VkSemaphoreSubmitInfo s{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, nullptr, done, ++n, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT};
        VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        si.commandBufferInfoCount = 1, si.pCommandBufferInfos = &c, si.signalSemaphoreInfoCount = 1, si.pSignalSemaphoreInfos = &s;
        NV(vkQueueSubmit2(queue, 1, &si, VK_NULL_HANDLE));
        return n;
    }
    void wait(uint64_t v) {
        VkSemaphoreWaitInfo w{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1, &done, &v};
        NV(vkWaitSemaphores(dev, &w, UINT64_MAX));
    }
    // An array of one plane, w x h, over an image of Vulkan's, and the commands that fill it from surface i at (left, top):
    // the colour lies under the picture, from row `under` on.
    void image(uint32_t w, uint32_t h, uint32_t under, uint32_t i, uint32_t left, uint32_t top, CUarray* array, VkCommandBuffer* fill) {
        VkExternalMemoryImageCreateInfo ei{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, nullptr, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT};
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &ei};
        ii.imageType = VK_IMAGE_TYPE_2D, ii.format = VK_FORMAT_R16_UNORM;
        ii.extent = {w, under * 3 / 2, 1}, ii.mipLevels = ii.arrayLayers = 1, ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL, ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | (use & 1 ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
        VkImage image;
        NV(vkCreateImage(dev, &ii, nullptr, &image));
        VkMemoryRequirements need;
        vkGetImageMemoryRequirements(dev, image, &need);
        const CUexternalMemory at = memory(need, VK_NULL_HANDLE, image);
        CUDA_EXTERNAL_MEMORY_MIPMAPPED_ARRAY_DESC md{};
        md.numLevels = 1;
        md.arrayDesc.Width = w, md.arrayDesc.Height = under * 3 / 2, md.arrayDesc.Format = CU_AD_FORMAT_UNSIGNED_INT16, md.arrayDesc.NumChannels = 1;
        md.arrayDesc.Flags = CUDA_ARRAY3D_SURFACE_LDST;
        CUmipmappedArray mips;
        NV(cu->cuExternalMemoryGetMappedMipmappedArray(&mips, at, &md));
        NV(cu->cuMipmappedArrayGetLevel(array, mips, 0));
        const VkCommandBuffer first = begin();
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT, b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.imageMemoryBarrierCount = 1, d.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(first, &d);
        NV(vkEndCommandBuffer(first));
        wait(submit(first));
        *fill = begin();
        VkBufferImageCopy c[2]{};
        for (uint32_t p = 0; p < 2; ++p) {
            c[p].bufferOffset = uint64_t(p ? H + top / 2 : top) * PITCH + BYTES * left;
            c[p].bufferRowLength = W;
            c[p].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c[p].imageOffset = {0, p ? int32_t(under) : 0, 0};
            c[p].imageExtent = {w, h >> p, 1};
        }
        vkCmdCopyBufferToImage(*fill, from[i], image, VK_IMAGE_LAYOUT_GENERAL, 2, c);
        NV(vkEndCommandBuffer(*fill));
    }
} copier;

struct Session {
    void* enc = nullptr;
    uint32_t top = 0, rows = H, left = 0, columns = W;
    bool strip = false;
    NV_ENC_PRESET_CONFIG config{};
    NV_ENC_INITIALIZE_PARAMS init{NV_ENC_INITIALIZE_PARAMS_VER};
    NV_ENC_REGISTERED_PTR reg[SURFACES]{};
    NV_ENC_INPUT_PTR kept[SURFACES]{};
    CUarray arrays[SURFACES]{};
    CUdeviceptr own[SURFACES]{};
    // The session's part of surface i to its own input, both planes.
    VkCommandBuffer fill[SURFACES]{};
    CUstream stream = nullptr;
    CUevent event = nullptr;
    // How many bytes of its input i differ from its part of the surface.
    size_t wrong(uint32_t i) {
        size_t out = 0;
        for (uint32_t plane = 0; plane < 2; ++plane) {
            const uint32_t h = plane ? rows / 2 : rows;
            std::vector<uint8_t> a(size_t(PITCH) * h), b(a.size());
            CUDA_MEMCPY2D c{};
            c.dstMemoryType = CU_MEMORYTYPE_HOST, c.dstPitch = PITCH, c.dstHost = a.data(), c.WidthInBytes = BYTES * columns, c.Height = h;
            c.srcMemoryType = CU_MEMORYTYPE_DEVICE, c.srcPitch = PITCH, c.srcDevice = surfaces[i] + uint64_t(plane ? H + top / 2 : top) * PITCH + BYTES * left;
            NV(cu->cuMemcpy2D(&c));
            c.srcMemoryType = CU_MEMORYTYPE_ARRAY, c.dstHost = b.data();
            uint32_t y;
            std::tie(c.srcArray, y) = this->plane(i, plane);
            c.srcY = y;
            NV(cu->cuMemcpy2D(&c));
            for (size_t j = 0; j < a.size(); ++j) {
                if (a[j] != b[j] && !out) std::printf("plane %u, from row %zu, byte %zu: ", plane, j / PITCH, j % PITCH);
                out += a[j] != b[j];
            }
        }
        return out;
    }
    uint64_t hash = 14695981039346656037ull;
    uint32_t under() const {
        static const uint32_t align = Copier::number("ALIGN", 128);
        static const uint32_t high = Copier::number("HIGH", 0);
        return ONE ? (rows + align - 1) / align * align : std::max(rows, high);
    }
    uint32_t across() const { return WIDE ? W : columns; }
    // A plane's array, and the row where the plane begins there.
    std::pair<CUarray, uint32_t> plane(uint32_t i, uint32_t p) const {
        if (ONE) return {arrays[i], p * under()};
        CUarray a;
        NV(cu->cuArrayGetPlane(&a, arrays[i], p));
        return {a, 0};
    }
    uint32_t copies = 0;
    std::vector<int8_t> delta;
    uint32_t told2 = 0;
    bool finer = false;
    // Surface i's part to input `to`. Inputs are used in turn, 16 of them, so that one read too early shows in the hash.
    void copy(uint32_t i, uint32_t to) {
        if (VULKAN) {
            const uint64_t v = copier.submit(fill[i]);
            if (WAIT) return copier.wait(v);
            CUDA_EXTERNAL_SEMAPHORE_WAIT_PARAMS w{};
            w.params.fence.value = v;
            NV(cu->cuWaitExternalSemaphoresAsync(&copier.cudaDone, &w, 1, nullptr));
            return;
        }
        if (BATCH) {
            static const bool shaders = Copier::number("BATCH", 0) == 2;
            Beside::Op o[2];
            for (uint32_t p = 0; p < 2; ++p) {
                o[p].from.type = 1, o[p].from.ptr.at = surfaces[i] + uint64_t(p ? H + top / 2 : top) * PITCH + BYTES * left;
                o[p].from.ptr.row = W >> p, o[p].from.ptr.layer = 0;
                o[p].to.type = 2, o[p].to.array = {plane(to, p).first, 0, 0, 0};
                o[p].width = columns >> p, o[p].height = rows >> p, o[p].flags = shaders ? 0 : 1;
            }
            NV(beside.copy(2, o, 0, stream));
            if (SYNC == 1) {
                if (!event) NV(cu->cuEventCreate(&event, 2));  // no timing
                NV(cu->cuEventRecord(event, stream));
                NV(cu->cuStreamWaitEvent(nullptr, event, 0));
            }
            if (SYNC == 2) NV(cu->cuStreamSynchronize(stream));
            return;
        }
        for (uint32_t plane = 0; plane < 2; ++plane) {
            CUDA_MEMCPY2D c{};
            c.srcMemoryType = CU_MEMORYTYPE_DEVICE, c.srcPitch = PITCH;
            c.srcDevice = surfaces[i] + uint64_t(plane ? H + top / 2 : top) * PITCH + BYTES * left;
            if (ARRAY) {
                uint32_t y;
                c.dstMemoryType = CU_MEMORYTYPE_ARRAY;
                std::tie(c.dstArray, y) = this->plane(to, plane);
                c.dstY = y;
            } else
                c.dstMemoryType = CU_MEMORYTYPE_DEVICE, c.dstPitch = PITCH, c.dstDevice = own[to] + uint64_t(plane * rows) * PITCH;
            c.WidthInBytes = BYTES * columns, c.Height = plane ? rows / 2 : rows;
            NV(cu->cuMemcpy2DAsync(&c, nullptr));
        }
    }
    std::mutex m;
    std::vector<NV_ENC_OUTPUT_PTR> free;
    struct Pic { NV_ENC_OUTPUT_PTR out; NV_ENC_INPUT_PTR in; };
    std::deque<Pic> with;
    uint32_t n = 0;

    void open() {
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS op{NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
        op.device = ctx, op.deviceType = NV_ENC_DEVICE_TYPE_CUDA, op.apiVersion = NVENCAPI_VERSION;
        NV(nv.nvEncOpenEncodeSessionEx(&op, &enc));
        config.version = NV_ENC_PRESET_CONFIG_VER, config.presetCfg.version = NV_ENC_CONFIG_VER;
        NV(nv.nvEncGetEncodePresetConfigEx(enc, NV_ENC_CODEC_HEVC_GUID, NV_ENC_PRESET_P1_GUID, NV_ENC_TUNING_INFO_HIGH_QUALITY, &config));
        NV_ENC_CONFIG& c = config.presetCfg;
        c.profileGUID = BYTES == 2 ? NV_ENC_HEVC_PROFILE_MAIN10_GUID : NV_ENC_HEVC_PROFILE_MAIN_GUID;
        c.gopLength = 120, c.frameIntervalP = 1;
        c.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CONSTQP;
        c.rcParams.constQP = {21, 21, 21};
        c.rcParams.enableLookahead = 0;
        static std::once_flag said;
        std::call_once(said, [&] {
            const auto& r = c.rcParams;
            std::fprintf(stderr, "the preset: aq %u temporal aq %u passes %u lookahead %u temporal filter %u weighted %u\n", r.enableAQ, r.enableTemporalAQ, r.multiPass,
                         r.enableLookahead, c.encodeCodecConfig.hevcConfig.tfLevel, init.enableWeightedPrediction);
        });
        if (PLAIN) {
            c.rcParams.enableAQ = c.rcParams.enableTemporalAQ = 0, c.rcParams.multiPass = NV_ENC_MULTI_PASS_DISABLED;
            c.encodeCodecConfig.hevcConfig.tfLevel = NV_ENC_TEMPORAL_FILTER_LEVEL_0;
        }
        if (AQ) c.rcParams.enableAQ = 1;
        if (told("QPMAP")) c.rcParams.qpMapMode = NV_ENC_QP_MAP_DELTA;
        auto& h = c.encodeCodecConfig.hevcConfig;
        h.idrPeriod = 120, h.repeatSPSPPS = 1, h.chromaFormatIDC = 1;
        h.inputBitDepth = h.outputBitDepth = BYTES == 2 ? NV_ENC_BIT_DEPTH_10 : NV_ENC_BIT_DEPTH_8;
        if (strip) h.enableConstrainedEncoding = h.disableDeblockAcrossSliceBoundary = 1;
        init.encodeGUID = NV_ENC_CODEC_HEVC_GUID, init.presetGUID = NV_ENC_PRESET_P1_GUID, init.tuningInfo = NV_ENC_TUNING_INFO_HIGH_QUALITY;
        init.encodeWidth = init.maxEncodeWidth = init.darWidth = columns;
        init.encodeHeight = init.maxEncodeHeight = init.darHeight = rows;
        init.frameRateNum = 60, init.frameRateDen = 1, init.enablePTD = 1, init.encodeConfig = &c;
        if (!strip && std::getenv("SPLIT")) init.splitEncodeMode = NV_ENC_SPLIT_TWO_FORCED_MODE;
        NV(nv.nvEncInitializeEncoder(enc, &init));
        if (BATCH) {  // no copy of this kind on the default stream; the encoder waits for the stream that it is told
            NV(cu->cuStreamCreate(&stream, 0));
            if (!SYNC) NV(nv.nvEncSetIOCudaStreams(enc, &stream, &stream));
        }
        place();
    }
    // Another cell of the surfaces for the same session: a key frame must follow.
    void move(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
        NV_ENC_RECONFIGURE_PARAMS r{NV_ENC_RECONFIGURE_PARAMS_VER};
        init.encodeWidth = init.darWidth = columns = w, init.encodeHeight = init.darHeight = rows = h;
        r.reInitEncodeParams = init, r.resetEncoder = 1, r.forceIDR = 1;
        NV(nv.nvEncReconfigureEncoder(enc, &r));
        left = x, top = y;
    }
    void unplace() {
        for (auto& k : kept)
            if (k) NV(nv.nvEncUnmapInputResource(enc, std::exchange(k, nullptr)));
        for (auto& r : reg)
            if (r) NV(nv.nvEncUnregisterResource(enc, std::exchange(r, nullptr)));
    }
    void place() {
        for (uint32_t i = 0; i < SURFACES; ++i) {
            NV_ENC_REGISTER_RESOURCE r{NV_ENC_REGISTER_RESOURCE_VER};
            r.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_CUDADEVICEPTR;
            r.resourceToRegister = reinterpret_cast<void*>(surfaces[i] + uint64_t(top) * PITCH + BYTES * left);
            r.width = columns, r.height = H - top / 2, r.pitch = PITCH;
            r.bufferFormat = (BYTES == 2 ? NV_ENC_BUFFER_FORMAT_YUV420_10BIT : NV_ENC_BUFFER_FORMAT_NV12), r.bufferUsage = NV_ENC_INPUT_IMAGE;
            if (ARRAY && !arrays[i]) {  // an array's place cannot begin inside it: each session has its own
                CUDA_ARRAY3D_DESCRIPTOR a{};
                a.Width = across(), a.Height = under(), a.Format = (BYTES == 2 ? CU_AD_FORMAT_P016 : CU_AD_FORMAT_NV12), a.NumChannels = 3;
                if (ONE) a.Height = under() * 3 / 2, a.Format = CU_AD_FORMAT_UNSIGNED_INT16, a.NumChannels = 1;
                a.Flags = CUDA_ARRAY3D_SURFACE_LDST | (ONE ? 0 : CUDA_ARRAY3D_VIDEO_ENCODE_DECODE);
                if (VULKAN) copier.image(columns, rows, under(), i, left, top, &arrays[i], &fill[i]);
                else NV(cu->cuArray3DCreate(&arrays[i], &a));
                if (std::getenv("FILL") && !ONE) {
                    const std::vector<uint8_t> all(size_t(BYTES) * across() * under(), uint8_t(Copier::number("FILL", 0)));
                    for (uint32_t p = 0; p < 2; ++p) {
                        CUDA_MEMCPY2D c{};
                        c.srcMemoryType = CU_MEMORYTYPE_HOST, c.srcHost = all.data(), c.srcPitch = c.WidthInBytes = BYTES * across();
                        c.dstMemoryType = CU_MEMORYTYPE_ARRAY, c.dstArray = plane(i, p).first, c.Height = under() >> p;
                        NV(cu->cuMemcpy2D(&c));
                    }
                }
                copy(i, i);
            } else if (COPY && !ARRAY && !own[i])
                NV(cu->cuMemAlloc(&own[i], size_t(PITCH) * rows * 3 / 2));
            if (HASH && ARRAY && i < 2) std::printf("input %u of %u rows: %zu bytes wrong\n", i, rows, wrong(i));
            if (ARRAY) r.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_CUDAARRAY, r.resourceToRegister = arrays[i], r.width = across(), r.height = under(), r.pitch = across() * BYTES;
            else if (COPY) r.resourceToRegister = reinterpret_cast<void*>(own[i]), r.height = rows;
            NV(nv.nvEncRegisterResource(enc, &r));
            reg[i] = r.registeredResource;
        }
    }
    void submit(uint32_t surface, bool key) {
        Pic p{};
        {
            std::lock_guard l(m);
            if (!free.empty()) p.out = free.back(), free.pop_back();
        }
        if (!p.out) {
            NV_ENC_CREATE_BITSTREAM_BUFFER b{NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
            NV(nv.nvEncCreateBitstreamBuffer(enc, &b));
            p.out = b.bitstreamBuffer;
        }
        if (COPY) {
            const uint32_t to = VULKAN ? surface : copies++ % 16;
            copy(surface, to), surface = to;
        }
        if (KEEP && kept[surface]) p.in = kept[surface];
        else {
            NV_ENC_MAP_INPUT_RESOURCE map{NV_ENC_MAP_INPUT_RESOURCE_VER};
            map.registeredResource = reg[surface];
            NV(nv.nvEncMapInputResource(enc, &map));
            p.in = map.mappedResource;
            if (KEEP) kept[surface] = p.in;
        }
        NV_ENC_PIC_PARAMS q{NV_ENC_PIC_PARAMS_VER};
        q.inputBuffer = p.in, q.bufferFmt = (BYTES == 2 ? NV_ENC_BUFFER_FORMAT_YUV420_10BIT : NV_ENC_BUFFER_FORMAT_NV12);
        q.inputWidth = columns, q.inputHeight = rows, q.inputPitch = ARRAY ? across() * BYTES : PITCH;
        q.outputBitstream = p.out, q.pictureStruct = NV_ENC_PIC_STRUCT_FRAME, q.inputTimeStamp = n++;
        if (key) q.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR | NV_ENC_PIC_FLAG_OUTPUT_SPSPPS;
        if (strip) q.codecPicParams.hevcPicParams.constrainedFrame = 1;
        static const int FINE = int(Copier::number("FINE", 0)), EVERY = int(Copier::number("EVERY", 30));
        const bool fine = FINE && int(n - 1) % EVERY == EVERY - 1;
        if (fine && told("QPMAP")) {
            delta.assign(size_t((columns + 31) / 32) * ((rows + 31) / 32), int8_t(-FINE));
            q.qpDeltaMap = delta.data(), q.qpDeltaMapSize = uint32_t(delta.size());
        } else if (FINE && !told("QPMAP") && fine != finer) {
            finer = fine;
            const uint32_t to = uint32_t(21 - (fine ? FINE : 0));
            NV_ENC_RECONFIGURE_PARAMS r{NV_ENC_RECONFIGURE_PARAMS_VER};
            config.presetCfg.rcParams.constQP = {to, to, to};
            r.reInitEncodeParams = init;
            NV(nv.nvEncReconfigureEncoder(enc, &r));
        }
        if (!MAPS) NV(nv.nvEncEncodePicture(enc, &q));
        else usleep(rows == H ? 1070 : 100);
        std::lock_guard l(m);
        with.push_back(p);
    }
    // OUT=path: the stream of the first session.
    FILE* file() const {
        static FILE* out = std::getenv("OUT") ? std::fopen(std::getenv("OUT"), "wb") : nullptr;
        static const Session* first = this;
        return this == first ? out : nullptr;
    }
    void collect() {
        Pic p;
        {
            std::lock_guard l(m);
            p = with.front(), with.pop_front();
        }
        NV_ENC_LOCK_BITSTREAM b{NV_ENC_LOCK_BITSTREAM_VER};
        b.outputBitstream = p.out;
        if (!MAPS) {
            NV(nv.nvEncLockBitstream(enc, &b));
            if (FILE* out = file()) std::fwrite(b.bitstreamBufferPtr, 1, b.bitstreamSizeInBytes, out);
            if (told("SIZES") && told2++ < 95) {
                std::printf("%u ", b.bitstreamSizeInBytes);
                const uint8_t* d = static_cast<const uint8_t*>(b.bitstreamBufferPtr);
                for (uint32_t i = 0; b.pictureType == NV_ENC_PIC_TYPE_IDR && i < 160; ++i) std::printf("%s%02x", i + 3 < 160 && !d[i] && !d[i + 1] && (d[i + 2] == 1) ? "\n  " : "", d[i]);
            }
            if (HASH)
                for (uint32_t i = 0; i < b.bitstreamSizeInBytes; ++i) hash = (hash ^ static_cast<uint8_t*>(b.bitstreamBufferPtr)[i]) * 1099511628211ull;
            NV(nv.nvEncUnlockBitstream(enc, p.out));
        }
        if (!KEEP) NV(nv.nvEncUnmapInputResource(enc, p.in));
        std::lock_guard l(m);
        free.push_back(p.out);
    }
};

static void close(std::deque<Session>& all) {  // the driver hangs at exit over sessions left open
    for (Session& s : all) {
        if (HASH) std::printf("%016llx\n", static_cast<unsigned long long>(s.hash));
        s.unplace();
        for (void* b : s.free) nv.nvEncDestroyBitstreamBuffer(s.enc, b);
        nv.nvEncDestroyEncoder(s.enc);
    }
    if (VULKAN) std::fflush(stdout), std::_Exit(0);
    for (CUdeviceptr p : surfaces) cu->cuMemFree(p);
    cu->cuCtxDestroy(ctx);
}

struct Push {
    Push() { cu->cuCtxPushCurrent(ctx); }
    ~Push() { CUcontext c; cu->cuCtxPopCurrent(&c); }
};

// A stream as the sink runs it: one thread submits, one collects, `window` pictures under way.
struct Stream {
    std::vector<Session*> sessions;  // the whole picture's, then eight strips'
    std::vector<uint32_t> pictures;  // a bit for each session
    uint32_t window = std::getenv("WINDOW") ? uint32_t(std::atoi(std::getenv("WINDOW"))) : 14;
    uint32_t wholes = std::getenv("WHOLES") ? uint32_t(std::atoi(std::getenv("WHOLES"))) : window;  // whole pictures under way
    double ended = 0;
    void run(Clock::time_point t0) {
        std::mutex m;
        std::condition_variable cv;
        std::deque<uint32_t> with;
        std::thread collector([&] {
            Push push;
            for (size_t i = 0; i < pictures.size(); ++i) {
                uint32_t which;
                {
                    std::unique_lock l(m);
                    cv.wait(l, [&] { return !with.empty(); });
                    which = with.front();
                }
                for (size_t s = 0; s < sessions.size(); ++s)
                    if (which >> s & 1) sessions[s]->collect();
                {
                    std::lock_guard l(m);
                    with.pop_front();
                }
                cv.notify_all();
            }
        });
        Push push;
        for (size_t i = 0; i < pictures.size(); ++i) {
            {
                std::unique_lock l(m);
                cv.wait(l, [&] { return with.size() < (pictures[i] & 1 ? wholes : window); });
            }
            const uint32_t which = pictures[i];
            const bool key = !i || ((which & 1) != (pictures[i - 1] & 1));
            const uint32_t all = key && !(which & 1) ? 0x1FE : which;
            for (size_t s = 0; s < sessions.size(); ++s)
                if (all >> s & 1) sessions[s]->submit(uint32_t(i % SURFACES), key);
            {
                std::lock_guard l(m);
                with.push_back(all);
            }
            cv.notify_all();
        }
        collector.join();
        ended = ms(t0);
    }
};

static double both(std::vector<Stream*> s) {
    const auto t = Clock::now();
    std::vector<std::thread> ts;
    for (Stream* x : s) ts.emplace_back([x, t] { x->run(t); });
    for (auto& x : ts) x.join();
    return ms(t);
}

// "w200,k3x400": whole pictures, then pictures of k changed strips, a place that moves down with the stream.
static std::vector<uint32_t> runs(const char* text) {
    std::vector<uint32_t> out;
    std::string s = text;
    for (size_t at = 0; at < s.size();) {
        const size_t end = std::min(s.find(',', at), s.size());
        const std::string one = s.substr(at, end - at);
        if (one[0] == 'w')
            out.insert(out.end(), size_t(std::atoi(one.c_str() + 1)), 1u);
        else {
            const uint32_t k = uint32_t(std::atoi(one.c_str() + 1));
            const uint32_t n = uint32_t(std::atoi(one.c_str() + one.find('x') + 1));
            for (uint32_t i = 0; i < n; ++i) {
                uint32_t bits = 0;
                for (uint32_t j = 0; j < k; ++j) bits |= 2u << (told("HALVES") ? j : (i / 60 + j) % 8);
                out.push_back(bits);
            }
        }
        at = end + 1;
    }
    return out;
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc < 3) return 2;
    if (cuda_load_functions(&cu, nullptr) < 0 || nvenc_load_functions(&nvf, nullptr) < 0) return 1;
    CUdevice d;
    NV(cu->cuInit(0));
    NV(cu->cuDeviceGet(&d, 0));
    NV(cu->cuCtxCreate(&ctx, CU_CTX_SCHED_BLOCKING_SYNC, d));
    NV(nvf->NvEncodeAPICreateInstance(&nv));
    if (VULKAN) copier.open();
    if (BATCH) beside.open();
    if (std::getenv("DRY")) std::atexit([] { std::_Exit(0); });
    std::vector<uint16_t> pic(size_t(W) * H * 3 / 2);
    for (uint32_t i = 0; i < SURFACES; ++i) {
        for (uint32_t y = 0; y < H * 3 / 2; ++y)
            for (uint32_t x = 0; x < W; ++x)
                pic[size_t(y) * W + x] = uint16_t((y < H ? 200 + ((x + i * 3) / 7 * 13 + y / 5 * 29) % 500 : 512) << 6);
        if (!VULKAN) NV(cu->cuMemAlloc(&surfaces[i], pic.size() * BYTES));
        std::vector<uint8_t> high;
        if (BYTES == 1)
            for (const uint16_t v : pic) high.push_back(uint8_t(v >> 8));
        NV(cu->cuMemcpyHtoD(surfaces[i], BYTES == 1 ? static_cast<const void*>(high.data()) : pic.data(), pic.size() * BYTES));
    }
    const std::string mode = argv[1], order = argv[2];
    std::deque<Session> all;
    std::vector<Session*> first, second;
    uint32_t strips[2] = {0, 0}, tops[2] = {0, 0};
    for (char c : order) {
        const bool cap = c == 'W' || c == 'S', strip = c == 's' || c == 'S';
        Session& s = all.emplace_back();
        if (strip) {
            s.strip = true, s.top = tops[cap], s.rows = ROWS[strips[cap]++ % 8];
            if (told("HALVES")) s.rows = s.top ? H - s.top : (H / 2 + 31) / 32 * 32;
            tops[cap] = (tops[cap] + s.rows) % H;
            if (const uint32_t c = Copier::number("COLS", 0)) s.left = 128, s.columns = c;
        }
        s.open();
        if (c == 'x') continue;  // takes a place and nothing else
        auto& of = cap ? second : first;
        if (strip) of.push_back(&s);
        else of.insert(of.begin(), &s);
    }
    if (std::getenv("DRY")) return 0;  // the inputs' contents are all that was asked
    if (mode == "cells") {  // engines cells s: what a session costs that changes its cell
        const auto held = [] {  // MB of the card, by the driver
            const std::string ask = "nvidia-smi --query-compute-apps=pid,used_memory --format=csv,noheader,nounits | grep ^" + std::to_string(getpid());
            FILE* p = popen(ask.c_str(), "r");
            int pid = 0, mb = 0;
            if (std::fscanf(p, "%d, %d", &pid, &mb) != 2) mb = 0;
            pclose(p);
            return mb;
        };
        const int before = held();
        std::deque<Session> more;
        const auto t = Clock::now();
        for (int i = 0; i < 16; ++i) more.emplace_back().strip = true, more.back().open();
        const double opened = ms(t);
        for (Session& s : more) { Stream x; x.sessions = {&s}; x.pictures.assign(20, 1); both({&x}); }
        const int after = held();
        std::printf("16 sessions of the largest size: %.1f ms and %.1f MB each\n", opened / 16, double(after - before) / 16);
        for (Session& s : more) s.unplace();
        double moved = 0, placed = 0, unplaced = 0;
        int n = 0;
        std::printf("ms a picture of a cell, by its size; by 0.0765 + pixels / 2.09M in brackets\n");
        for (uint32_t w : {256u, 512u, 960u, 1408u, 1920u}) {
            for (uint32_t h : {64u, 128u, 256u, 512u, 1080u}) {
                std::vector<Stream> xs(8);
                for (int i = 0; i < 8; ++i) {
                    Session& s = more[size_t(i)];
                    auto a = Clock::now();
                    s.move(w < W ? 128 : 0, h < H ? 32 : 0, w, h);
                    moved += ms(a), a = Clock::now();
                    s.place();
                    placed += ms(a), ++n;
                    xs[size_t(i)].sessions = {&s}, xs[size_t(i)].pictures.assign(200, 1);
                }
                std::vector<Stream*> ps;
                for (auto& x : xs) ps.push_back(&x);
                both(ps);
                const double took = both(ps);
                std::printf(" %4ux%-4u %.3f (%.3f)", w, h, 2 * took / 1600, .0765 + w * h / 2.09e6);
                const auto a = Clock::now();
                for (int i = 0; i < 8; ++i) more[size_t(i)].unplace();
                unplaced += ms(a);
            }
            std::printf("\n");
        }
        std::printf("a change of cell %.3f ms, a surface's place there %.4f ms, taking it back %.4f ms\n", moved / n, placed / n / SURFACES, unplaced / n / SURFACES);
        for (Session& s : more) {
            for (void* b : s.free) nv.nvEncDestroyBitstreamBuffer(s.enc, b);
            nv.nvEncDestroyEncoder(s.enc);
        }
        close(all);
        return 0;
    }
    if (mode == "pairs") {
        const uint32_t n = argc > 3 ? uint32_t(std::atoi(argv[3])) : 150;
        const auto one = [&](Session* s) { Stream x; x.sessions = {s}; x.pictures.assign(n, 1); return x; };
        std::vector<double> alone;
        for (Session& s : all) {
            Stream x = one(&s);
            both({&x});
            alone.push_back(both({&x}));
        }
        std::printf("alone, ms a picture:");
        for (double a : alone) std::printf(" %.3f", a / n);
        std::printf("\nof both one after another, the share of the time that a pair takes at once (1: one engine, about .5: two)\n");
        for (size_t i = 0; i < all.size(); ++i) {
            for (size_t j = 0; j < all.size(); ++j) {
                if (j <= i) { std::printf("  .  "); continue; }
                Stream a = one(&all[i]), b = one(&all[j]);
                std::printf(" %.2f", both({&a, &b}) / (alone[i] + alone[j]));
            }
            std::printf("  %c\n", order[i]);
        }
        close(all);
        return 0;
    }
    Stream a, b;
    a.sessions = first, b.sessions = second;
    a.pictures = runs(argv[3]), b.pictures = argc > 4 ? runs(argv[4]) : std::vector<uint32_t>{};
    std::vector<double> t, ta, tb;
    for (int i = 0; i < 6; ++i) {
        std::vector<Stream*> s{&a};
        if (!b.pictures.empty()) s.push_back(&b);
        const double x = both(s);
        if (i) t.push_back(x), ta.push_back(a.ended), tb.push_back(b.ended);
    }
    std::ranges::sort(t), std::ranges::sort(ta), std::ranges::sort(tb);
    std::printf("%s | %s | %s: %.1f ms (first stream %.1f, second %.1f)\n", argv[2], argv[3], argc > 4 ? argv[4] : "-", t[2], ta[2], tb[2]);
    close(all);
}
