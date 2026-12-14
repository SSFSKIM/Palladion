// A copy read too early on one Vulkan driver (issue #343), in bare Vulkan: this file creates its own instance, device,
// buffers, pools and command buffers and uses nothing of the layer (cpp/gpu's device or core), so that what it shows is
// the driver's and can go to its vendor as it stands.
//
// The base, the calls of seed 670's failing submission as the device recorded them (usages, sizes, offsets, the fill
// word, one TRANSIENT pool and one ONE_TIME_SUBMIT command buffer each, one vkQueueSubmit2 signalling a timeline
// semaphore at ALL_COMMANDS); S is device-local and host-visible where the device has such memory, R host-visible,
// coherent and cached, as the layer picks them:
//   A: vkCmdFillBuffer(S, [0,1024)); barrier; vkCmdCopyBuffer(S [0,1024) -> S [1024,2048))
//   B: vkCmdCopyBuffer(S [0,1024) -> R [0,1024)); barrier; vkCmdCopyBuffer(S [1024,2048) -> R [1024,2048))  (the probe)
//   H: barrier COPY|CLEAR, TRANSFER_WRITE -> HOST, HOST_READ
// where "barrier" is one VkMemoryBarrier2 through vkCmdPipelineBarrier2, COPY|CLEAR with TRANSFER_WRITE to COPY|CLEAR
// with TRANSFER_READ, which by the specification orders A's copy before B's probe. Right means every word of the
// probe's destination kilobyte is the fill's word. Each variant below changes one thing from the base, said in its
// line; each opens a device of its own and runs kRuns times on it (the barrier first in B, kRunsBarrierFirst times),
// each run with fresh buffers, pools, command buffers and semaphore. The fill word differs in every run and execution
// (runWord; the excerpt's word in the base's first run only), so a buffer that gets memory an earlier run freed cannot
// make an early read look right. No host access touches S in any variant but HostPrefill. Each variant's expected verdict on the L4's
// driver is registered beside it before any hardware run, and printed beside what was observed.
//
// On demand only: PALLADION_GPU_DRIVER_CASES=1 (the job gpu-driver-cases), on a Vulkan executor (vulkan, lavapipe,
// kosmickrisp; PALLADION_GPU_EXECUTOR as run_battery.sh sets it). Without validation by default, as a vendor would run
// it; PALLADION_GPU_DRIVER_CASES_VALIDATION=1 enables the Khronos layer with synchronisation validation. Every wait is
// bounded (kWaitNs), and a wait that fails is a named failure.
#include <gtest/gtest.h>
#include <vulkan/vulkan.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

namespace palladion::gpu::battery::vk_copy_order {
namespace {

constexpr int kRuns = 4;              // runs of each variant
constexpr int kRunsBarrierFirst = 8;  // the barrier first in B: the shape of the ruled fix
constexpr uint32_t kWord = 0xB988B988u;   // the excerpt's fill word (3112745352)
constexpr uint32_t kOther = 0x0BADF00Du;  // fills of the unrelated buffer U
constexpr uint32_t kSentinelX = 0x5E7A5E7Au;  // the sentinels variant: S [0,1024) before A
constexpr uint32_t kSentinelY = 0x5E7B5E7Bu;  // and S [1024,2048) (any prefilled buffer: its low and high slot)
constexpr VkDeviceSize kSlot = 1024, kBufferBytes = 2048;
constexpr uint64_t kWaitNs = 5'000'000'000ull;

constexpr VkPipelineStageFlags2 kCopyClear = VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
constexpr VkAccessFlags2 kMemRW = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;

struct Bar {
    VkPipelineStageFlags2 srcStage, dstStage;
    VkAccessFlags2 srcAccess, dstAccess;
};
constexpr Bar kLayerBar{kCopyClear, kCopyClear, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
constexpr Bar kHostBar{kCopyClear, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_ACCESS_2_HOST_READ_BIT};

// S, R: the base's scratch and readback buffers. S2: a second scratch buffer, R2 a second readback buffer, U an unrelated
// scratch buffer, created only for a variant that names them.
// T: a staging buffer (host-visible and coherent, the layer's staging memory) the host writes the run's word into, for
// the head forms only. S3: a third scratch buffer (as S), the probe's destination when the probe writes scratch.
enum Buf : uint8_t { S, R, S2, R2, U, T, S3, kBufCount };

// ImageToBuffer reads image 0 (the source image, cleared in an earlier waited submission) or image 1 (the target image);
// BufferToImage writes the target image; ImageInit moves the target image from UNDEFINED to GENERAL as the layer's head
// does (srcStage NONE, dstStage ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE).
enum class Op { Fill, Copy, Barrier2, BufferBarrier2, Barrier1, ImageToBuffer, BufferToImage, ImageInit };

struct Cmd {
    Op op;
    Buf src = S;
    VkDeviceSize srcOff = 0;
    Buf dst = S;
    VkDeviceSize dstOff = 0;
    VkDeviceSize size = kSlot;
    uint32_t word = 0;  // a fill's word: 0 is the run's word (the one the probe must read)
    Bar bar = kLayerBar;
    bool probe = false;  // the copy whose destination is read and judged
    int img = 0;         // ImageToBuffer: 0 the source image, 1 the target image
};

Cmd fill(Buf b, VkDeviceSize off, uint32_t word = 0) { return {Op::Fill, S, 0, b, off, kSlot, word}; }
Cmd copy(Buf s, VkDeviceSize so, Buf d, VkDeviceSize dOff, VkDeviceSize size = kSlot) {
    return {Op::Copy, s, so, d, dOff, size};
}
Cmd probe(Buf s, VkDeviceSize so, Buf d, VkDeviceSize dOff) {
    Cmd c = copy(s, so, d, dOff);
    c.probe = true;
    return c;
}
Cmd barrier(Bar b = kLayerBar) {
    Cmd c{Op::Barrier2};
    c.bar = b;
    return c;
}
Cmd bufferBarrier(Buf b, VkDeviceSize off, VkDeviceSize size) { return {Op::BufferBarrier2, S, 0, b, off, size}; }
Cmd barrier1() { return {Op::Barrier1}; }  // vkCmdPipelineBarrier, TRANSFER/TRANSFER_WRITE -> TRANSFER/TRANSFER_READ
Cmd imageToBuffer(Buf d, VkDeviceSize off) { return {Op::ImageToBuffer, S, 0, d, off}; }
Cmd targetToBuffer(Buf d, VkDeviceSize off) {  // the target image into d at off: the image-target probe
    Cmd c{Op::ImageToBuffer, S, 0, d, off};
    c.img = 1;
    c.probe = true;
    return c;
}
Cmd bufferToTarget(Buf s, VkDeviceSize off) { return {Op::BufferToImage, s, off, S, 0}; }
Cmd imageInit() { return {Op::ImageInit}; }

using CB = std::vector<Cmd>;
struct Plan {
    std::vector<CB> cbs;
    std::vector<std::vector<int>> submits;  // one vkQueueSubmit2 each, the last signalling the timeline
    int runs = kRuns;
    bool twice = false;            // each run executes the plan twice on the same buffers, the second word the first's ~
    bool sNotHostVisible = false;  // S in device-local memory that is not host-visible
    // An earlier submission, waited unless prefillNotWaited, fills each listed buffer's two slots with kSentinelX and
    // kSentinelY (the Sentinels variant: {S}).
    std::vector<Buf> prefill;
    bool prefillNotWaited = false;
    bool hostPrefillS = false;     // the host writes the sentinels into S through its mapping before any GPU work
    // RecycledMemory: S's memory first bound to another VkBuffer that an earlier waited submission fills with the
    // sentinels and that is then destroyed, the memory kept and bound to S. FreedMemory: the same, the earlier buffer
    // and its memory both freed before S is created.
    enum class Earlier { None, RecycledMemory, FreedMemory } earlier = Earlier::None;
    VkDeviceSize scale = 1;        // every offset and size times this (the slot kSlot * scale bytes)
    bool stagingT = false;         // the host writes the execution's word into T [0, slot) before the submission
    // The probe writes a scratch buffer: after the plan's waited submission, a later submission [barrier; copy of the
    // probe's destination slot into R at the same offset; host barrier], waited, and R is what is judged.
    bool readbackAfter = false;
    // Command buffers recorded with the run's word into an earlier submission, waited, before the plan's (the
    // write-after-read rows: X's old bytes written before the plan).
    std::vector<CB> before;
    bool imageOther = false;  // the source image cleared to kOther, not the run's word
    uint32_t imageDim = 16;   // the images' side in texels (R32_UINT): imageDim^2 * 4 bytes must be one slot
    bool layerDevice = false;      // the device opened with the layer's features and extensions
    bool devicePerRun = false;     // a device opened for each run, as the layer's triage did
};

// The fill word of a run's execution: the excerpt's word in the base's first run, otherwise a word of the variant's
// name, the run and the execution, never zero, a sentinel or the unrelated fill's word.
uint32_t runWord(const char* variant, int run) {
    if (std::strcmp(variant, "Base") == 0 && run == 0) return kWord;
    uint32_t h = 2166136261u;
    for (const char* c = variant; *c; ++c) h = (h ^ uint8_t(*c)) * 16777619u;
    h ^= uint32_t(run + 1) * 0x9E3779B9u;
    h ^= h >> 16, h *= 0x85EBCA6Bu, h ^= h >> 13;
    if (h == 0 || h == kOther || h == kSentinelX || h == kSentinelY || h == kWord) h = 0x1234ABCDu ^ uint32_t(run);
    return h;
}

constexpr int kA = 0, kB = 1;

Plan base() {
    Plan p;
    p.cbs = {
        {fill(S, 0), barrier(), copy(S, 0, S, kSlot)},
        {copy(S, 0, R, 0), barrier(), probe(S, kSlot, R, kSlot)},
        {barrier(kHostBar)},
    };
    p.submits = {{0, 1, 2}};
    return p;
}

// ---- The environment ------------------------------------------------------------------------------------------------

bool envOn(const char* name) {
    const char* v = std::getenv(name);
    return v && std::strcmp(v, "1") == 0;
}

std::string executor() {
    if (const char* e = std::getenv("PALLADION_GPU_EXECUTOR"); e && *e) return e;
#ifdef __APPLE__
    return "metal";
#else
    return "vulkan";
#endif
}

// Why the case does not run here, or empty.
std::string skipReason() {
    if (!envOn("PALLADION_GPU_DRIVER_CASES")) return "on demand: PALLADION_GPU_DRIVER_CASES=1 (the job gpu-driver-cases)";
    const std::string e = executor();
    if (e != "vulkan" && e != "lavapipe" && e != "kosmickrisp") return "a bare-Vulkan case, and executor " + e + " is not Vulkan";
    return {};
}

struct VkFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct NotAvailable : std::runtime_error {
    using std::runtime_error::runtime_error;
};
// A wait that did not end in time or ended in a lost device: the device's work may still be pending, so nothing of
// that device is destroyed after it.
struct WaitFailed : std::runtime_error {
    using std::runtime_error::runtime_error;
};

#define VKC(call)                                                                                                    \
    do {                                                                                                             \
        const VkResult r_ = (call);                                                                                  \
        if (r_ != VK_SUCCESS) throw VkFailure(std::string(#call) + " returned VkResult " + std::to_string(int(r_))); \
    } while (0)

std::atomic<uint32_t> gValidationErrors{0};

VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT,
                                         const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    if (sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) gValidationErrors.fetch_add(1);
    std::printf("[vk-copy-order] validation: %s\n", data && data->pMessage ? data->pMessage : "?");
    std::fflush(stdout);
    return VK_FALSE;
}

// One instance for the process, never destroyed, so that a device's destruction never unloads a driver the next
// variant's device opens again.
struct Instance {
    VkInstance inst = VK_NULL_HANDLE;
    bool validation = false;
    bool unlimited = false;  // the validation layer's message limit turned off
    std::string error;
};

const Instance& instance() {
    static Instance I = [] {
        Instance in;
        in.validation = envOn("PALLADION_GPU_DRIVER_CASES_VALIDATION");
        uint32_t n = 0;
        vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
        std::vector<VkExtensionProperties> ext(n);
        vkEnumerateInstanceExtensionProperties(nullptr, &n, ext.data());
        auto has = [&](const char* e) {
            for (auto& x : ext)
                if (std::strcmp(x.extensionName, e) == 0) return true;
            return false;
        };
        std::vector<const char*> exts, layers;
        VkInstanceCreateFlags flags = 0;
        if (has(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
            exts.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
            flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
        }
        VkValidationFeatureEnableEXT enables[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
        VkValidationFeaturesEXT vf{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
        vf.enabledValidationFeatureCount = 1;
        vf.pEnabledValidationFeatures = enables;
        VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
        mi.pfnUserCallback = onMessage;
        // The layer's limit of 10 reports a message id would hide a later variant's hazard behind the by-design
        // hazards of the no-barrier variants: turned off, through VK_EXT_layer_settings where the layer has it.
        const VkBool32 off = VK_FALSE;
        VkLayerSettingEXT limit{"VK_LAYER_KHRONOS_validation", "enable_message_limit", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &off};
        VkLayerSettingsCreateInfoEXT ls{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT};
        ls.settingCount = 1;
        ls.pSettings = &limit;
        if (in.validation) {
            layers.push_back("VK_LAYER_KHRONOS_validation");
            if (!has(VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
                in.error = "validation asked for and VK_EXT_debug_utils is absent";
                return in;
            }
            exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            vf.pNext = &mi;
            uint32_t ln = 0;
            vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &ln, nullptr);
            std::vector<VkExtensionProperties> lext(ln);
            vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &ln, lext.data());
            for (auto& x : lext)
                if (std::strcmp(x.extensionName, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME) == 0) {
                    exts.push_back(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);
                    mi.pNext = &ls;
                    in.unlimited = true;
                }
        }
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "vk-copy-order";
        app.apiVersion = VK_API_VERSION_1_3;
        VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ici.pNext = in.validation ? &vf : nullptr;
        ici.flags = flags;
        ici.pApplicationInfo = &app;
        ici.enabledLayerCount = uint32_t(layers.size());
        ici.ppEnabledLayerNames = layers.data();
        ici.enabledExtensionCount = uint32_t(exts.size());
        ici.ppEnabledExtensionNames = exts.data();
        if (const VkResult r = vkCreateInstance(&ici, nullptr, &in.inst); r != VK_SUCCESS) {
            in.error = "vkCreateInstance returned VkResult " + std::to_string(int(r));
            in.inst = VK_NULL_HANDLE;
            return in;
        }
        if (in.validation) {
            auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(in.inst, "vkCreateDebugUtilsMessengerEXT"));
            VkDebugUtilsMessengerEXT m = VK_NULL_HANDLE;
            if (create) create(in.inst, &mi, nullptr, &m);
        }
        return in;
    }();
    return I;
}

// The features the layer's device enables (the excerpt's vkCreateDevice), each only where the device has it.
struct Feats {
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT mut{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT};
    VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR uni{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR};
    Feats() = default;
    Feats(const Feats&) = delete;
    void chain(bool withMut, bool withUni) {
        f2.pNext = &v11;
        v11.pNext = &v12;
        v12.pNext = &v13;
        void** tail = &v13.pNext;
        if (withMut) *tail = &mut, tail = &mut.pNext;
        if (withUni) *tail = &uni, tail = &uni.pNext;
        *tail = nullptr;
    }
};

struct Device {
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceMemoryProperties mem{};
    std::string driver;
    VkDriverId driverId = VkDriverId(0);
    std::string enabled;  // the extensions and features the device was opened with
    bool broken = false;  // a run failed: its work may be pending, so the device is left as it is
    ~Device() {
        if (dev && !broken) vkDestroyDevice(dev, nullptr);  // every submission's wait has returned
    }
};

std::string memFlags(VkMemoryPropertyFlags f) {
    std::string s;
    auto add = [&](VkMemoryPropertyFlags bit, const char* n) {
        if (f & bit) s += std::string(s.empty() ? "" : "|") + n;
    };
    add(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, "DEVICE_LOCAL");
    add(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, "HOST_VISIBLE");
    add(VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, "HOST_COHERENT");
    add(VK_MEMORY_PROPERTY_HOST_CACHED_BIT, "HOST_CACHED");
    return s.empty() ? "0" : s;
}

void openDevice(Device& d, bool layerDevice) {
    const Instance& in = instance();
    if (!in.inst) throw VkFailure("no instance: " + in.error);
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(in.inst, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(in.inst, &n, all.data());
    // Lavapipe by its adapter's name; otherwise the best non-CPU device of Vulkan 1.3, a discrete GPU first.
    const bool cpu = executor() == "lavapipe";
    int best = -1, bestScore = -1;
    for (uint32_t i = 0; i < n; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(all[i], &p);
        int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                    : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                                                                             : 1;
        if (cpu) score = std::strstr(p.deviceName, "llvmpipe") ? 1 : -1;
        else if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) score = -1;
        if (p.apiVersion < VK_API_VERSION_1_3) score = -1;
        if (score > bestScore) bestScore = score, best = int(i);
    }
    if (best < 0) throw VkFailure(cpu ? "no Vulkan 1.3 device named llvmpipe" : "no Vulkan 1.3 GPU");
    d.phys = all[size_t(best)];
    VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &drv;
    vkGetPhysicalDeviceProperties2(d.phys, &p2);
    d.props = p2.properties;
    d.driver = std::string(drv.driverName) + " " + drv.driverInfo;
    d.driverId = drv.driverID;
    vkGetPhysicalDeviceMemoryProperties(d.phys, &d.mem);

    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(d.phys, &qn, qf.data());
    d.family = qn;
    for (uint32_t i = 0; i < qn && d.family == qn; ++i)
        if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) d.family = i;
    if (d.family == qn) throw VkFailure(std::string("no graphics and compute queue on ") + d.props.deviceName);

    vkEnumerateDeviceExtensionProperties(d.phys, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> dext(n);
    vkEnumerateDeviceExtensionProperties(d.phys, nullptr, &n, dext.data());
    auto has = [&](const char* e) {
        for (auto& x : dext)
            if (std::strcmp(x.extensionName, e) == 0) return true;
        return false;
    };
    std::vector<const char*> exts;
    if (has("VK_KHR_portability_subset")) exts.push_back("VK_KHR_portability_subset");

    Feats want;
    if (!layerDevice) {
        // The base: only what its calls need.
        want.chain(false, false);
        want.v12.timelineSemaphore = VK_TRUE;
        want.v12.bufferDeviceAddress = VK_TRUE;
        want.v13.synchronization2 = VK_TRUE;
        d.enabled = "features timelineSemaphore, bufferDeviceAddress, synchronization2";
    } else {
        const bool mutExt = has(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME);
        const bool uniExt = has(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
        if (mutExt) exts.push_back(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME);
        if (has(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) exts.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
        if (uniExt) exts.push_back(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
        Feats have;
        have.chain(mutExt, uniExt);
        vkGetPhysicalDeviceFeatures2(d.phys, &have.f2);
        want.chain(mutExt, uniExt);
        d.enabled = "features";
#define PLD_TAKE(s, f) \
    if ((want.s.f = have.s.f)) d.enabled += std::string(" ") + #f
        PLD_TAKE(f2.features, vertexPipelineStoresAndAtomics);
        PLD_TAKE(f2.features, fragmentStoresAndAtomics);
        PLD_TAKE(f2.features, shaderStorageImageReadWithoutFormat);
        PLD_TAKE(f2.features, shaderStorageImageWriteWithoutFormat);
        PLD_TAKE(f2.features, shaderInt64);
        PLD_TAKE(v11, shaderDrawParameters);
        PLD_TAKE(v12, descriptorIndexing);
        PLD_TAKE(v12, shaderSampledImageArrayNonUniformIndexing);
        PLD_TAKE(v12, shaderStorageImageArrayNonUniformIndexing);
        PLD_TAKE(v12, descriptorBindingSampledImageUpdateAfterBind);
        PLD_TAKE(v12, descriptorBindingStorageImageUpdateAfterBind);
        PLD_TAKE(v12, descriptorBindingUpdateUnusedWhilePending);
        PLD_TAKE(v12, descriptorBindingPartiallyBound);
        PLD_TAKE(v12, runtimeDescriptorArray);
        PLD_TAKE(v12, scalarBlockLayout);
        PLD_TAKE(v12, timelineSemaphore);
        PLD_TAKE(v12, bufferDeviceAddress);
        PLD_TAKE(v13, synchronization2);
        PLD_TAKE(v13, dynamicRendering);
        PLD_TAKE(v13, maintenance4);
        if (mutExt) PLD_TAKE(mut, mutableDescriptorType);
        if (uniExt) PLD_TAKE(uni, unifiedImageLayouts);
#undef PLD_TAKE
    }
    d.enabled = "extensions" + std::string(exts.empty() ? " none" : "") + [&] {
        std::string e;
        for (const char* x : exts) e += std::string(" ") + x;
        return e;
    }() + "; " + d.enabled;
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = d.family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &want.f2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = uint32_t(exts.size());
    dci.ppEnabledExtensionNames = exts.data();
    VKC(vkCreateDevice(d.phys, &dci, nullptr, &d.dev));
    vkGetDeviceQueue(d.dev, d.family, 0, &d.queue);
}

// ---- One run --------------------------------------------------------------------------------------------------------

struct Buffer {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    void* map = nullptr;
    VkMemoryPropertyFlags flags = 0;
    uint32_t type = ~0u;
    uint64_t addr = 0;  // its device address: compared, never printed
};

enum class Kind { Scratch, Readback, ScratchNotHostVisible, Staging };

constexpr VkMemoryPropertyFlags kL = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, kV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                kC = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, kH = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;

uint32_t pickType(const Device& d, uint32_t bits, std::initializer_list<VkMemoryPropertyFlags> prefs, bool noHost = false) {
    for (VkMemoryPropertyFlags want : prefs)
        for (uint32_t i = 0; i < d.mem.memoryTypeCount; ++i) {
            const VkMemoryPropertyFlags f = d.mem.memoryTypes[i].propertyFlags;
            if ((bits & (1u << i)) && (f & want) == want && !(noHost && (f & kV))) return i;
        }
    return ~0u;
}

// As the layer's makeBuffer: its usages, a dedicated allocation with the device-address flag, mapped when host-visible,
// its device address taken.
VkBuffer createBuffer(const Device& d, VkDeviceSize bytes) {
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer buf = VK_NULL_HANDLE;
    VKC(vkCreateBuffer(d.dev, &bci, nullptr, &buf));
    return buf;
}

uint64_t addressOf(const Device& d, VkBuffer buf) {
    VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    ai.buffer = buf;
    return uint64_t(vkGetBufferDeviceAddress(d.dev, &ai));
}

Buffer makeBuffer(const Device& d, Kind kind, VkDeviceSize bytes = kBufferBytes) {
    Buffer b;
    b.buf = createBuffer(d, bytes);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(d.dev, b.buf, &req);
    switch (kind) {
        case Kind::Readback: b.type = pickType(d, req.memoryTypeBits, {kV | kC | kH, kV | kC}); break;
        case Kind::Scratch: b.type = pickType(d, req.memoryTypeBits, {kL | kV | kC, kL}); break;
        case Kind::ScratchNotHostVisible: b.type = pickType(d, req.memoryTypeBits, {kL}, true); break;
        case Kind::Staging: b.type = pickType(d, req.memoryTypeBits, {kV | kC}); break;
    }
    if (b.type == ~0u) {
        vkDestroyBuffer(d.dev, b.buf, nullptr);
        if (kind == Kind::ScratchNotHostVisible) throw NotAvailable("the device has no device-local memory type without HOST_VISIBLE");
        throw VkFailure("no memory type for a buffer");
    }
    b.flags = d.mem.memoryTypes[b.type].propertyFlags;
    VkMemoryAllocateFlagsInfo fi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.pNext = &fi;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = b.type;
    VKC(vkAllocateMemory(d.dev, &mai, nullptr, &b.mem));
    VKC(vkBindBufferMemory(d.dev, b.buf, b.mem, 0));
    if (b.flags & kV) VKC(vkMapMemory(d.dev, b.mem, 0, VK_WHOLE_SIZE, 0, &b.map));
    b.addr = addressOf(d, b.buf);
    return b;
}

// The image writer's source: a 16 x 16 R32_UINT image (one kilobyte), in GENERAL layout.
struct Image {
    VkImage img = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
};

Image makeImage(const Device& d, uint32_t dim = 16) {
    Image im;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = VK_FORMAT_R32_UINT;
    ici.extent = {dim, dim, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VKC(vkCreateImage(d.dev, &ici, nullptr, &im.img));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(d.dev, im.img, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = pickType(d, req.memoryTypeBits, {kL, 0});
    VKC(vkAllocateMemory(d.dev, &mai, nullptr, &im.mem));
    VKC(vkBindImageMemory(d.dev, im.img, im.mem, 0));
    return im;
}

const VkImageSubresourceRange kColor{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

struct Run {
    const Device& d;
    Buffer bufs[kBufCount];
    bool used[kBufCount] = {};
    Image image;           // the source image (ImageWriter's)
    Image target;          // the target image (ImageTarget's)
    bool usesImage = false, usesTarget = false;
    VkDeviceSize scale = 1;
    uint32_t imageDim = 16;
    VkSemaphore timeline = VK_NULL_HANDLE;
    uint64_t signalled = 0;
    std::vector<VkCommandPool> pools;
    bool keep = false;     // a wait failed: leave every object as it is
    bool pending = false;  // work submitted whose wait has not returned (a failure between the two)

    explicit Run(const Device& dev) : d(dev) {}
    ~Run() {
        if (keep || pending) return;
        for (VkCommandPool p : pools) vkDestroyCommandPool(d.dev, p, nullptr);
        for (Buffer& b : bufs) {
            if (b.buf) vkDestroyBuffer(d.dev, b.buf, nullptr);
            if (b.mem) vkFreeMemory(d.dev, b.mem, nullptr);
        }
        for (Image* im : {&image, &target}) {
            if (im->img) vkDestroyImage(d.dev, im->img, nullptr);
            if (im->mem) vkFreeMemory(d.dev, im->mem, nullptr);
        }
        if (timeline) vkDestroySemaphore(d.dev, timeline, nullptr);
    }

    VkCommandBuffer begin() {
        // One TRANSIENT pool and one command buffer each, ONE_TIME_SUBMIT, as the layer's command sets.
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pci.queueFamilyIndex = d.family;
        VkCommandPool pool = VK_NULL_HANDLE;
        VKC(vkCreateCommandPool(d.dev, &pci, nullptr, &pool));
        pools.push_back(pool);
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VkCommandBuffer cb = VK_NULL_HANDLE;
        VKC(vkAllocateCommandBuffers(d.dev, &ai, &cb));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VKC(vkBeginCommandBuffer(cb, &bi));
        return cb;
    }

    void record(VkCommandBuffer cb, const Cmd& c, uint32_t word) {
        const VkDeviceSize k = scale;  // offsets and sizes of buffer commands scaled (image commands run unscaled)
        switch (c.op) {
            case Op::Fill: vkCmdFillBuffer(cb, bufs[c.dst].buf, c.dstOff * k, c.size * k, c.word ? c.word : word); break;
            case Op::Copy: {
                const VkBufferCopy rg{c.srcOff * k, c.dstOff * k, c.size * k};
                vkCmdCopyBuffer(cb, bufs[c.src].buf, bufs[c.dst].buf, 1, &rg);
                break;
            }
            case Op::Barrier2: {
                VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                mb.srcStageMask = c.bar.srcStage, mb.srcAccessMask = c.bar.srcAccess;
                mb.dstStageMask = c.bar.dstStage, mb.dstAccessMask = c.bar.dstAccess;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.memoryBarrierCount = 1;
                di.pMemoryBarriers = &mb;
                vkCmdPipelineBarrier2(cb, &di);
                break;
            }
            case Op::BufferBarrier2: {
                VkBufferMemoryBarrier2 bb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
                bb.srcStageMask = c.bar.srcStage, bb.srcAccessMask = c.bar.srcAccess;
                bb.dstStageMask = c.bar.dstStage, bb.dstAccessMask = c.bar.dstAccess;
                bb.srcQueueFamilyIndex = bb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                bb.buffer = bufs[c.dst].buf;
                bb.offset = c.dstOff * k;
                bb.size = c.size * k;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.bufferMemoryBarrierCount = 1;
                di.pBufferMemoryBarriers = &bb;
                vkCmdPipelineBarrier2(cb, &di);
                break;
            }
            case Op::Barrier1: {
                VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                mb.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0,
                                     nullptr, 0, nullptr);
                break;
            }
            case Op::ImageToBuffer: {
                VkBufferImageCopy rg{};
                rg.bufferOffset = c.dstOff * k;
                rg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                rg.imageExtent = {imageDim, imageDim, 1};
                vkCmdCopyImageToBuffer(cb, c.img ? target.img : image.img, VK_IMAGE_LAYOUT_GENERAL, bufs[c.dst].buf, 1,
                                       &rg);
                break;
            }
            case Op::BufferToImage: {
                VkBufferImageCopy rg{};
                rg.bufferOffset = c.srcOff * k;
                rg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                rg.imageExtent = {imageDim, imageDim, 1};
                vkCmdCopyBufferToImage(cb, bufs[c.src].buf, c.img == 2 ? image.img : target.img, VK_IMAGE_LAYOUT_GENERAL, 1,
                                       &rg);
                break;
            }
            case Op::ImageInit: {
                VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                ib.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
                ib.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                ib.dstAccessMask = kMemRW;
                ib.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                ib.newLayout = VK_IMAGE_LAYOUT_GENERAL;
                ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                ib.image = target.img;
                ib.subresourceRange = kColor;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.imageMemoryBarrierCount = 1;
                di.pImageMemoryBarriers = &ib;
                vkCmdPipelineBarrier2(cb, &di);
                break;
            }
        }
    }

    // One vkQueueSubmit2 of `cbs`, signalling the timeline's next value when `signal`.
    void submit(const std::vector<VkCommandBuffer>& cbs, bool signal) {
        std::vector<VkCommandBufferSubmitInfo> infos;
        for (VkCommandBuffer cb : cbs) {
            VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
            ci.commandBuffer = cb;
            infos.push_back(ci);
        }
        VkSemaphoreSubmitInfo sig{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        sig.semaphore = timeline;
        sig.value = signalled + 1;
        sig.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        si.commandBufferInfoCount = uint32_t(infos.size());
        si.pCommandBufferInfos = infos.data();
        si.signalSemaphoreInfoCount = signal ? 1 : 0;
        si.pSignalSemaphoreInfos = &sig;
        pending = true;
        VKC(vkQueueSubmit2(d.queue, 1, &si, VK_NULL_HANDLE));
        if (signal) ++signalled;
    }

    void waitSignalled() {
        VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
        wi.semaphoreCount = 1;
        wi.pSemaphores = &timeline;
        wi.pValues = &signalled;
        const VkResult r = vkWaitSemaphores(d.dev, &wi, kWaitNs);
        if (r == VK_SUCCESS) {
            pending = false;
            return;
        }
        keep = true;
        throw WaitFailed(r == VK_TIMEOUT ? "the wait for the timeline's value " + std::to_string(signalled) +
                                               " timed out after " + std::to_string(kWaitNs / 1'000'000'000ull) + " s"
                                         : "the wait for the timeline's value " + std::to_string(signalled) +
                                               " returned VkResult " + std::to_string(int(r)));
    }

    // The image writer's source content: cleared to `word` in a submission of its own, waited, ending with a barrier
    // that makes the clear visible to later copies.
    void prepareImage(uint32_t word) {
        VkCommandBuffer cb = begin();
        VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        ib.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
        ib.dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
        ib.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        ib.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        ib.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.image = image.img;
        ib.subresourceRange = kColor;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &ib;
        vkCmdPipelineBarrier2(cb, &di);
        VkClearColorValue v{};
        for (uint32_t& u : v.uint32) u = word;
        vkCmdClearColorImage(cb, image.img, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &kColor);
        record(cb, barrier({VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                            VK_ACCESS_2_TRANSFER_READ_BIT}),
               word);
        VKC(vkEndCommandBuffer(cb));
        submit({cb}, true);
        waitSignalled();
    }

    // The prefill: an earlier submission filling each buffer's low slot with kSentinelX and its high slot with
    // kSentinelY, ending with a barrier that orders the fills before every later copy and fill (by submission order, so
    // also when it is not waited), waited unless `wait` is false.
    void prefill(const std::vector<VkBuffer>& which, bool wait) {
        VkCommandBuffer cb = begin();
        for (VkBuffer b : which) {
            vkCmdFillBuffer(cb, b, 0, kSlot * scale, kSentinelX);
            vkCmdFillBuffer(cb, b, kSlot * scale, kSlot * scale, kSentinelY);
        }
        record(cb, barrier({VK_PIPELINE_STAGE_2_CLEAR_BIT, kCopyClear, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                            VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT}),
               0);
        VKC(vkEndCommandBuffer(cb));
        submit({cb}, true);
        if (wait) waitSignalled();
    }

    void makeTimeline() {
        VkSemaphoreTypeCreateInfo tci{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
        tci.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
        VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        sci.pNext = &tci;
        VKC(vkCreateSemaphore(d.dev, &sci, nullptr, &timeline));
    }
};

struct RunResult {
    std::string tokens;  // per execution: the probe kilobyte's first word read, and the word expected
    bool right = true;   // every execution's kilobyte is its word throughout
    uint64_t sAddr = 0;  // S's device address: compared across runs, never printed
};

std::string hex(uint32_t v) {
    char s[16];
    std::snprintf(s, sizeof s, "0x%08x", v);
    return s;
}

RunResult runOnce(const Device& d, const Plan& p, uint32_t firstWord) {
    Run r(d);
    r.scale = p.scale;
    const VkDeviceSize slotBytes = kSlot * p.scale, bufferBytes = kBufferBytes * p.scale;
    std::string earlierToken;  // the earlier-buffer variants: whether S's device address is the earlier buffer's
    // S and R first, in that order (as the excerpt creates them), then whatever else the plan names.
    r.used[S] = r.used[R] = true;
    const Cmd* probeCmd = nullptr;
    for (const std::vector<CB>* list : {&p.cbs, &p.before})
        for (const CB& cb : *list)
            for (const Cmd& c : cb) {
                if (c.op == Op::Fill || c.op == Op::Copy || c.op == Op::BufferBarrier2 || c.op == Op::ImageToBuffer)
                    r.used[c.dst] = true;
                if (c.op == Op::Copy) r.used[c.src] = true;
                if (c.op == Op::ImageToBuffer) (c.img ? r.usesTarget : r.usesImage) = true;
                if (c.op == Op::BufferToImage) r.used[c.src] = true, (c.img == 2 ? r.usesImage : r.usesTarget) = true;
                if (c.probe && list == &p.cbs) probeCmd = &c;
            }
    for (Buf b : p.prefill) r.used[b] = true;
    if (p.stagingT) r.used[T] = true;
    if (!probeCmd) throw VkFailure("the plan has no probe");
    if ((r.usesImage || r.usesTarget) && VkDeviceSize(p.imageDim) * p.imageDim * 4 != slotBytes)
        throw VkFailure("the image is not one slot");
    r.imageDim = p.imageDim;
    if (p.earlier == Plan::Earlier::FreedMemory) {
        // The earlier buffer, filled by a waited submission, then destroyed and its memory freed, before S exists.
        r.makeTimeline();
        Buffer e = makeBuffer(d, Kind::Scratch, bufferBytes);
        const uint64_t eAddr = e.addr;
        r.prefill({e.buf}, true);
        vkDestroyBuffer(d.dev, e.buf, nullptr);
        vkFreeMemory(d.dev, e.mem, nullptr);
        r.bufs[S] = makeBuffer(d, Kind::Scratch, bufferBytes);
        earlierToken = std::string(" (S's address the freed buffer's: ") + (r.bufs[S].addr == eAddr ? "yes" : "no") + ")";
    }
    for (int b = 0; b < kBufCount; ++b) {
        if (!r.used[b] || r.bufs[b].buf) continue;
        const Kind k = (b == R || b == R2) ? Kind::Readback
                       : b == T                        ? Kind::Staging
                       : (b == S && p.sNotHostVisible) ? Kind::ScratchNotHostVisible
                                                       : Kind::Scratch;
        r.bufs[b] = makeBuffer(d, k, bufferBytes);
    }
    if (r.usesImage) r.image = makeImage(d, p.imageDim);
    if (r.usesTarget) r.target = makeImage(d, p.imageDim);
    if (!r.timeline) r.makeTimeline();
    if (p.earlier == Plan::Earlier::RecycledMemory) {
        // S's memory first bound to an earlier VkBuffer that a waited submission fills; that buffer destroyed, the
        // memory kept, and S a new VkBuffer bound to it at offset 0.
        Buffer& s = r.bufs[S];
        const uint64_t eAddr = s.addr;
        r.prefill({s.buf}, true);
        vkDestroyBuffer(d.dev, s.buf, nullptr);
        s.buf = createBuffer(d, bufferBytes);
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(d.dev, s.buf, &req);
        if (!(req.memoryTypeBits & (1u << s.type))) throw VkFailure("the new buffer cannot take the kept memory's type");
        VKC(vkBindBufferMemory(d.dev, s.buf, s.mem, 0));
        s.addr = addressOf(d, s.buf);
        earlierToken = std::string(" (S's address the destroyed buffer's: ") + (s.addr == eAddr ? "yes" : "no") + ")";
    }
    if (p.hostPrefillS) {
        // The host writes the sentinels into S through its mapping; no GPU work has touched S.
        Buffer& s = r.bufs[S];
        if (!s.map) throw NotAvailable("S is not host-visible on this device");
        auto* w = static_cast<uint32_t*>(s.map);
        for (VkDeviceSize i = 0; i < slotBytes / 4; ++i) w[i] = kSentinelX, w[slotBytes / 4 + i] = kSentinelY;
        if (!(s.flags & kC)) {
            const VkMappedMemoryRange mr{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, s.mem, 0, VK_WHOLE_SIZE};
            VKC(vkFlushMappedMemoryRanges(d.dev, 1, &mr));
        }
    }

    RunResult out;
    const int executions = p.twice ? 2 : 1;
    for (int e = 0; e < executions; ++e) {
        const uint32_t word = e == 0 ? firstWord : ~firstWord;
        if (r.usesImage) r.prepareImage(p.imageOther ? kOther : word);
        if (!p.before.empty()) {
            std::vector<VkCommandBuffer> ecbs;
            for (const CB& cmds : p.before) {
                VkCommandBuffer cb = r.begin();
                for (const Cmd& c : cmds) r.record(cb, c, word);
                VKC(vkEndCommandBuffer(cb));
                ecbs.push_back(cb);
            }
            r.submit(ecbs, true);
            r.waitSignalled();
        }
        if (!p.prefill.empty()) {
            std::vector<VkBuffer> which;
            for (Buf b : p.prefill) which.push_back(r.bufs[b].buf);
            r.prefill(which, !p.prefillNotWaited);
        }
        if (p.stagingT) {
            // The head forms' staging buffer: the host writes the execution's word into T [0, slot).
            Buffer& t = r.bufs[T];
            if (!t.map) throw VkFailure("T is not host-visible");
            auto* w = static_cast<uint32_t*>(t.map);
            for (VkDeviceSize i = 0; i < slotBytes / 4; ++i) w[i] = word;
            if (!(t.flags & kC)) {
                const VkMappedMemoryRange mr{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, t.mem, 0, VK_WHOLE_SIZE};
                VKC(vkFlushMappedMemoryRanges(d.dev, 1, &mr));
            }
        }
        std::vector<VkCommandBuffer> cbs;
        for (const CB& cmds : p.cbs) {
            VkCommandBuffer cb = r.begin();
            for (const Cmd& c : cmds) r.record(cb, c, word);
            VKC(vkEndCommandBuffer(cb));
            cbs.push_back(cb);
        }
        for (size_t s = 0; s < p.submits.size(); ++s) {
            std::vector<VkCommandBuffer> these;
            for (int i : p.submits[s]) these.push_back(cbs[size_t(i)]);
            r.submit(these, s + 1 == p.submits.size());
        }
        r.waitSignalled();
        if (p.readbackAfter) {
            VkCommandBuffer cb = r.begin();
            r.record(cb, barrier(), word);
            r.record(cb, copy(probeCmd->dst, probeCmd->dstOff, R, probeCmd->dstOff), word);
            r.record(cb, barrier(kHostBar), word);
            VKC(vkEndCommandBuffer(cb));
            r.submit({cb}, true);
            r.waitSignalled();
        }
        const Buffer& dst = r.bufs[p.readbackAfter ? R : probeCmd->dst];
        if (!dst.map) throw VkFailure("the probe's destination is not host-visible");
        if (!(dst.flags & kC)) {
            const VkMappedMemoryRange mr{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, nullptr, dst.mem, 0, VK_WHOLE_SIZE};
            VKC(vkInvalidateMappedMemoryRanges(d.dev, 1, &mr));
        }
        const VkDeviceSize probeOff = probeCmd->dstOff * p.scale;
        const auto* w = static_cast<const uint32_t*>(dst.map) + probeOff / 4;
        uint32_t bad = 0;
        for (VkDeviceSize i = 0; i < slotBytes / 4; ++i) bad += w[i] == word ? 0 : 1;
        out.tokens += std::string(e ? "/" : "") + hex(w[0]) + (bad ? "!=" : "=") + hex(word) +
                      (bad ? "*(" + std::to_string(bad) + " words)" : "");
        out.right = out.right && bad == 0;
    }
    out.tokens += earlierToken;
    out.sAddr = r.bufs[S].addr;
    return out;
}

// ---- The variants' lines and the table -------------------------------------------------------------------------------

enum class Expect { Right, Wrong, Unknown };
const char* expectName(Expect e) { return e == Expect::Right ? "right" : e == Expect::Wrong ? "wrong" : "?"; }

struct Row {
    std::string name, change, verdict;
};
std::vector<Row>& rows() {
    static std::vector<Row> r;
    return r;
}

class Table : public ::testing::Environment {
public:
    void TearDown() override {
        if (rows().empty()) return;
        std::printf("[vk-copy-order] %s: the table (wrong k/n: k of n runs read wrong bytes; expected is on this driver)\n",
                    executor().c_str());
        for (const Row& r : rows())
            std::printf("[vk-copy-order]   %-36s %-44s %s\n", r.name.c_str(), r.verdict.c_str(), r.change.c_str());
        std::fflush(stdout);
    }
};
[[maybe_unused]] ::testing::Environment* const kTable = ::testing::AddGlobalTestEnvironment(new Table);

void printDevice(const Device& d) {
    static bool once = false;
    if (once) return;
    once = true;
    const char* il = std::getenv("VK_INSTANCE_LAYERS");
    const char* le = std::getenv("VK_LOADER_LAYERS_ENABLE");
    std::printf("[vk-copy-order] %s: device %s, driver %s (driver id %d, version 0x%08x), Vulkan %u.%u.%u; validation %s"
                " %s (VK_INSTANCE_LAYERS=%s, VK_LOADER_LAYERS_ENABLE=%s); %d runs a variant\n",
                executor().c_str(), d.props.deviceName, d.driver.c_str(), int(d.driverId), d.props.driverVersion,
                VK_API_VERSION_MAJOR(d.props.apiVersion), VK_API_VERSION_MINOR(d.props.apiVersion),
                VK_API_VERSION_PATCH(d.props.apiVersion), instance().validation ? "on" : "off",
                instance().validation ? (instance().unlimited ? ", message limit off" : ", message limit ON (no VK_EXT_layer_settings)") : "",
                il ? il : "",
                le ? le : "", kRuns);
    for (uint32_t i = 0; i < d.mem.memoryTypeCount; ++i)
        std::printf("[vk-copy-order]   memory type %u: heap %u, %s\n", i, d.mem.memoryTypes[i].heapIndex,
                    memFlags(d.mem.memoryTypes[i].propertyFlags).c_str());
    for (const Kind k : {Kind::Scratch, Kind::Readback}) {
        Buffer b = makeBuffer(d, k);
        std::printf("[vk-copy-order]   %s: memory type %u, %s\n", k == Kind::Scratch ? "S (and S2, U)" : "R (and R2)",
                    b.type, memFlags(b.flags).c_str());
        vkDestroyBuffer(d.dev, b.buf, nullptr);
        vkFreeMemory(d.dev, b.mem, nullptr);
    }
    std::printf("[vk-copy-order]   device: %s\n", d.enabled.c_str());
    std::fflush(stdout);
}

// NVIDIA's driver version's major number (its driverVersion packs it in bits 22 to 31).
uint32_t nvidiaMajor(const Device& d) { return (d.props.driverVersion >> 22) & 0x3ffu; }

// Opens a device for the variant (one a run under devicePerRun), runs it p.runs times, prints its one line beside the
// verdict expected on this driver (lavapipe and KosmicKrisp: right; NVIDIA's 615 driver, the L4's: `onL4`; NVIDIA's 570
// driver, l40s's: `on570`, unknown where a row registered none; any other: unknown), and records its row. Wrong bytes
// fail the case, naming the variant; every variant runs whatever the others' verdicts.
void runVariant(const char* name, const std::string& change, const Plan& p, Expect onL4, Expect on570 = Expect::Unknown) {
    if (const std::string why = skipReason(); !why.empty()) GTEST_SKIP() << why;
    std::string words, error, enabled, sameAddr;
    int wrong = 0, done = 0;
    uint64_t firstAddr = 0;
    bool na = false;
    Expect expected = Expect::Unknown;
    const uint32_t errorsBefore = gValidationErrors.load();
    for (int dev = 0; dev < (p.devicePerRun ? p.runs : 1) && error.empty(); ++dev) {
        Device d;
        try {
            openDevice(d, p.layerDevice);
            printDevice(d);
            enabled = d.enabled;
            const std::string e = executor();
            expected = (e == "lavapipe" || e == "kosmickrisp")             ? Expect::Right
                       : d.driverId != VK_DRIVER_ID_NVIDIA_PROPRIETARY ? Expect::Unknown
                       : nvidiaMajor(d) == 615                         ? onL4
                       : nvidiaMajor(d) == 570                         ? on570
                                                                         : Expect::Unknown;
            for (int i = p.devicePerRun ? dev : 0; i < (p.devicePerRun ? dev + 1 : p.runs); ++i) {
                const RunResult rr = runOnce(d, p, runWord(name, i));
                words += " " + rr.tokens;
                wrong += rr.right ? 0 : 1;
                if (done == 0) firstAddr = rr.sAddr;
                else sameAddr += rr.sAddr == firstAddr ? " yes" : " no";
                ++done;
            }
        } catch (const NotAvailable& e) {
            na = true;
            error = e.what();
        } catch (const WaitFailed& e) {
            d.broken = true;
            error = std::string("WAIT FAILED: ") + e.what();
        } catch (const std::exception& e) {
            d.broken = true;
            error = std::string("ERROR: ") + e.what();
        }
    }
    const uint32_t vErrors = gValidationErrors.load() - errorsBefore;
    const char* observed = na ? "n/a" : !error.empty() ? "error" : wrong ? "wrong" : "right";
    const bool match = expected != Expect::Unknown && std::string(observed) == expectName(expected);
    const std::string verdict = std::string(observed) + " " + std::to_string(wrong) + "/" + std::to_string(done) +
                                ", expected " + expectName(expected) +
                                (expected == Expect::Unknown || na ? "" : match ? ": match" : ": MISS");
    const std::string fullChange = change + (p.layerDevice ? " [" + enabled + "]" : "");
    std::string line = "[vk-copy-order] " + executor() + " " + name + ": runs " + std::to_string(p.runs) + ":" + words +
                       " -> " + verdict + (instance().validation ? ", validation errors " + std::to_string(vErrors) : "") +
                       (error.empty() ? "" : " (" + error + ")") +
                       (sameAddr.empty() ? "" : "; S's device address run 1's, runs 2 on:" + sameAddr) + " | " +
                       fullChange;
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
    rows().push_back({name, fullChange, verdict});
    if (na) GTEST_SKIP() << name << ": " << error;
    EXPECT_TRUE(error.empty()) << name << ": " << error;
    EXPECT_EQ(wrong, 0) << name << ": the probe read wrong bytes in " << wrong << " of " << done
                        << " runs (* marks them):" << words;
}

// ---- The variants: each one change from base() ----------------------------------------------------------------------
// The last argument is the verdict expected on the L4's driver, registered before any run there: from issue #343
// where it says (the base, one command buffer, two submits, the barrier first in B, the barrier first in A, a command
// buffer between, empty or not, B's first copy between another pair), otherwise a guess, marked "guess".
using E = Expect;

TEST(VkCopyOrder, Base) { runVariant("Base", "the base", base(), E::Wrong); }
TEST(VkCopyOrder, BaseDevicePerRun) {
    Plan p = base();
    p.devicePerRun = true;
    runVariant("BaseDevicePerRun", "the base, a device opened for each run (as the layer's triage)", p, E::Wrong);
}

// B's reader side.
TEST(VkCopyOrder, BProbeIntoOtherBuffer) {
    Plan p = base();
    p.cbs[kB][2] = probe(S, kSlot, R2, kSlot);
    runVariant("BProbeIntoOtherBuffer", "B's second copy into another readback buffer R2 (at 1024)", p,
               E::Right);  // guess: B's copies no longer one pair
}
TEST(VkCopyOrder, BFirstCopyFromOtherBuffer) {
    Plan p = base();
    p.cbs[kB][0] = copy(S2, 0, R, 0);
    runVariant("BFirstCopyFromOtherBuffer", "B's first copy from another scratch buffer S2 (S2 -> R at 0)", p, E::Right);
}
TEST(VkCopyOrder, BFillBeforeBarrier) {
    Plan p = base();
    p.cbs[kB].insert(p.cbs[kB].begin() + 1, fill(U, 0, kOther));
    runVariant("BFillBeforeBarrier", "a fill of an unrelated buffer U between B's first copy and its barrier", p,
               E::Right);  // guess
}
TEST(VkCopyOrder, BFillInsteadOfFirstCopy) {
    Plan p = base();
    p.cbs[kB][0] = fill(U, 0, kOther);
    runVariant("BFillInsteadOfFirstCopy", "a fill of an unrelated buffer U as B's first command instead of its copy", p,
               E::Right);  // guess
}

// A's writer side.
TEST(VkCopyOrder, AWriterFromOtherBuffer) {
    Plan p = base();
    p.cbs[kA][0] = fill(S2, 0);
    p.cbs[kA][2] = copy(S2, 0, S, kSlot);
    runVariant("AWriterFromOtherBuffer", "A fills another scratch buffer S2 and its writer copies S2 [0,1024) into S [1024,2048); B untouched", p,
               E::Wrong);  // guess
}
TEST(VkCopyOrder, AWriterIntoOtherBuffer) {
    Plan p = base();
    p.cbs[kA][2] = copy(S, 0, S2, kSlot);
    p.cbs[kB][2] = probe(S2, kSlot, R, kSlot);
    runVariant("AWriterIntoOtherBuffer", "A's writer copies S into another scratch buffer S2 at 1024, so B's probe reads S2 (this also changes B's pair)", p,
               E::Right);  // guess: B's copies no longer one pair
}
TEST(VkCopyOrder, ACommandAfterWriter) {
    Plan p = base();
    p.cbs[kA].push_back(fill(U, 0, kOther));
    runVariant("ACommandAfterWriter", "one more command (a fill of an unrelated buffer U) after the writer copy in A", p,
               E::Right);  // guess: the writer last in its command buffer matters
}
TEST(VkCopyOrder, ABarrierFirst) {
    Plan p = base();
    p.cbs = {{fill(S, 0)}, {barrier(), copy(S, 0, S, kSlot)}, p.cbs[kB], p.cbs[2]};
    p.submits = {{0, 1, 2, 3}};
    runVariant("ABarrierFirst", "A's barrier as A's first command (the fill in its own command buffer before A)", p, E::Right);
}

// B's barrier.
TEST(VkCopyOrder, BBufferBarrier) {
    Plan p = base();
    p.cbs[kB][1] = bufferBarrier(S, kSlot, kSlot);
    runVariant("BBufferBarrier", "B's barrier as a VkBufferMemoryBarrier2 on S [1024, 2048), same stages and accesses", p,
               E::Wrong);  // guess
}
TEST(VkCopyOrder, BBarrierAllTransfer) {
    Plan p = base();
    p.cbs[kB][1] = barrier({VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                            VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT});
    runVariant("BBarrierAllTransfer", "B's barrier with ALL_TRANSFER for COPY|CLEAR on both sides", p, E::Wrong);  // guess
}
TEST(VkCopyOrder, BBarrierAllCommands) {
    Plan p = base();
    p.cbs[kB][1] = barrier({VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, kMemRW, kMemRW});
    runVariant("BBarrierAllCommands", "B's barrier ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE on both sides", p,
               E::Right);  // guess
}
TEST(VkCopyOrder, BBarrierSourceWidened) {
    Plan p = base();
    p.cbs[kB][1] = barrier({VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, kCopyClear, kMemRW, VK_ACCESS_2_TRANSFER_READ_BIT});
    runVariant("BBarrierSourceWidened", "B's barrier source only widened to ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE", p,
               E::Right);  // guess
}
TEST(VkCopyOrder, BBarrierDestinationWidened) {
    Plan p = base();
    p.cbs[kB][1] = barrier({kCopyClear, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, kMemRW});
    runVariant("BBarrierDestinationWidened",
               "B's barrier destination only widened to ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE", p, E::Wrong);  // guess
}
TEST(VkCopyOrder, BBarrierLegacy) {
    Plan p = base();
    p.cbs[kB][1] = barrier1();
    runVariant("BBarrierLegacy",
               "B's barrier through vkCmdPipelineBarrier: TRANSFER, TRANSFER_WRITE -> TRANSFER, TRANSFER_READ", p,
               E::Wrong);  // guess
}

// Where B's barrier stands.
TEST(VkCopyOrder, BBarrierFirst) {
    Plan p = base();
    p.cbs[kB] = {barrier(), copy(S, 0, R, 0), probe(S, kSlot, R, kSlot)};
    p.runs = kRunsBarrierFirst;
    runVariant("BBarrierFirst", "B's barrier as B's first command, before its first copy (8 runs: the ruled fix's shape)", p, E::Right);
}
TEST(VkCopyOrder, BNoBarrier) {
    Plan p = base();
    p.cbs[kB].erase(p.cbs[kB].begin() + 1);
    runVariant("BNoBarrier", "no barrier in B", p, E::Wrong);  // guess: no dependency at all
}
TEST(VkCopyOrder, BNoBarrierProbeFirst) {
    Plan p = base();
    p.cbs[kB] = {probe(S, kSlot, R, kSlot), copy(S, 0, R, 0)};
    runVariant("BNoBarrierProbeFirst", "no barrier in B, and its probe as B's first command", p, E::Wrong);  // guess
}

// The submission's shape.
TEST(VkCopyOrder, BThreeCopies) {
    Plan p = base();
    p.cbs[kB] = {copy(S, 0, R, 0, 512), copy(S, 512, R, 512, 512), barrier(), probe(S, kSlot, R, kSlot)};
    runVariant("BThreeCopies", "B's first copy split in two halves (S -> R, 512 bytes each): three copies, the barrier before the third", p,
               E::Wrong);  // guess
}
TEST(VkCopyOrder, EmptyCommandBufferBetween) {
    Plan p = base();
    p.cbs.insert(p.cbs.begin() + 1, CB{});
    p.submits = {{0, 1, 2, 3}};
    runVariant("EmptyCommandBufferBetween", "an empty command buffer between A and B", p, E::Right);
}
TEST(VkCopyOrder, BusyCommandBufferBetween) {
    Plan p = base();
    p.cbs.insert(p.cbs.begin() + 1, CB{fill(U, 0, kOther)});
    p.submits = {{0, 1, 2, 3}};
    runVariant("BusyCommandBufferBetween", "a command buffer holding one fill of an unrelated buffer U between A and B (a driver may drop an empty one)", p,
               E::Right);  // seed 391's graph 4 had work between
}
TEST(VkCopyOrder, TwoSubmits) {
    Plan p = base();
    p.submits = {{0}, {1, 2}};
    runVariant("TwoSubmits", "A in one vkQueueSubmit2 and B, H in the next (only the second signals)", p, E::Right);
}
TEST(VkCopyOrder, TwiceOnSameBuffers) {
    Plan p = base();
    p.twice = true;
    runVariant("TwiceOnSameBuffers", "each run executes the base twice on the same S and R, waited between, the second word the first's complement; both judged", p,
               E::Wrong);  // guess
}
TEST(VkCopyOrder, SNotHostVisible) {
    Plan p = base();
    p.sNotHostVisible = true;
    runVariant("SNotHostVisible", "S in device-local memory that is not host-visible", p, E::Wrong);  // guess
}

// Added to the brief's list.
TEST(VkCopyOrder, OneCommandBuffer) {
    Plan p = base();
    CB ab = p.cbs[kA];
    ab.insert(ab.end(), p.cbs[kB].begin(), p.cbs[kB].end());
    p.cbs = {ab, p.cbs[2]};
    p.submits = {{0, 1}};
    runVariant("OneCommandBuffer", "(added) A's commands then B's in one command buffer", p, E::Right);
}
TEST(VkCopyOrder, ImageWriter) {
    Plan p = base();
    p.cbs[kA][2] = imageToBuffer(S, kSlot);
    runVariant("ImageWriter", "(added) A's writer a vkCmdCopyImageToBuffer from an R32_UINT image cleared to the run's word in an earlier waited submission", p,
               E::Wrong);  // guess: seed 796's writer
}
TEST(VkCopyOrder, Sentinels) {
    Plan p = base();
    p.prefill = {S};
    runVariant("Sentinels", "(added) an earlier waited submission fills S [0,1024) with 0x5e7a5e7a and S [1024,2048) with 0x5e7b5e7b (S only: R is untouched before the base, so this is the base with only S prefilled): a wrong read of 0x5e7b5e7b means the probe ran before the writer copy, of 0x5e7a5e7a the writer copy before the fill", p,
               E::Wrong);  // guess
}
TEST(VkCopyOrder, LayerDevice) {
    Plan p = base();
    p.layerDevice = true;
    runVariant("LayerDevice", "(added) the device opened with the layer's extensions and features (the excerpt's), where present", p, E::Wrong);
}

// ---- Round 2: registered before its first run (2026-12-13), the coordinator's list with the additions marked ----------
// "The fix shape" is BBarrierFirst's plan: B = [barrier; copy S low -> R low; probe S high -> R high]. Expectations
// marked "low" are guesses held with low confidence; each is the verdict on the L4's driver.

Plan fixShape() {
    Plan p = base();
    p.cbs[kB] = {barrier(), copy(S, 0, R, 0), probe(S, kSlot, R, kSlot)};
    return p;
}

// What counts as a first use (the prefill not waited is what pipelined frames do).
TEST(VkCopyOrder, PrefillNotWaited) {
    Plan p = base();
    p.prefill = {S};
    p.prefillNotWaited = true;
    runVariant("PrefillNotWaited", "Sentinels' prefill of S submitted and not waited before the base's submission (ordered by its barrier and submission order only)", p,
               E::Right);
}

// The writer into an image: the target image made per run, moved UNDEFINED -> GENERAL by an image barrier in a head
// command buffer of its own first in the same submission, as the layer's head does (cpp/gpu/vulkan/device_vk.cpp).
Plan imageTarget(bool fix) {
    Plan p;
    p.cbs = {
        {imageInit()},
        {fill(S, 0), barrier(), bufferToTarget(S, 0)},
        fix ? CB{barrier(), copy(S, 0, R, 0), targetToBuffer(R, kSlot)} : CB{copy(S, 0, R, 0), barrier(), targetToBuffer(R, kSlot)},
        {barrier(kHostBar)},
    };
    p.submits = {{0, 1, 2, 3}};
    return p;
}
TEST(VkCopyOrder, ImageTarget) {
    runVariant("ImageTarget", "A's writer a vkCmdCopyBufferToImage of S [0,1024) into a new 16x16 R32_UINT image in GENERAL (moved from UNDEFINED in a head command buffer before A, as the layer); B's probe a vkCmdCopyImageToBuffer of it into R at 1024; B = [copy; barrier; probe]",
               imageTarget(false), E::Wrong);
}
TEST(VkCopyOrder, BaseWithLeadingCommandBuffer) {
    // ImageTarget's control: its head command buffer without the image (a global barrier with the image barrier's
    // stages and accesses: NONE -> ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE).
    Plan p = base();
    p.cbs.insert(p.cbs.begin(), CB{barrier({VK_PIPELINE_STAGE_2_NONE, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, kMemRW})});
    p.submits = {{0, 1, 2, 3}};
    runVariant("BaseWithLeadingCommandBuffer", "one command buffer before A in the same submit holding one global barrier NONE -> ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE (ImageTarget's head without the image)", p,
               E::Wrong);
}
TEST(VkCopyOrder, FixImageTarget) {
    runVariant("FixImageTarget", "ImageTarget with B's barrier first: B = [barrier; copy; probe from the image]", imageTarget(true), E::Right);
}

// The head forms: the layer's first command buffer of a submission ends with the barrier for what follows.
TEST(VkCopyOrder, HeadForm) {
    Plan p = base();
    p.stagingT = true;
    p.cbs[kA] = {copy(T, 0, S, 0), copy(T, 0, S, kSlot), barrier()};
    p.cbs[kB] = {copy(S, 0, R, 0), probe(S, kSlot, R, kSlot)};
    runVariant("HeadForm", "A = [copy staging T -> S low; copy T -> S high (the writer); B's barrier as A's last command], B = [copy S low -> R low; probe], no barrier in B; the host writes the word into T", p,
               E::Right);
}
TEST(VkCopyOrder, HeadFormMidBarrier) {
    Plan p = base();
    p.cbs[kA].push_back(barrier());
    p.cbs[kB].erase(p.cbs[kB].begin() + 1);
    runVariant("HeadFormMidBarrier", "B's barrier moved to A's end: A = [fill; barrier; writer; barrier], B = [copy; probe]", p,
               E::Right);  // low
}

// The fix shape over other forms.
TEST(VkCopyOrder, FixSecondBarrierInB) {
    Plan p = fixShape();
    p.cbs[kB].insert(p.cbs[kB].begin() + 2, barrier());
    runVariant("FixSecondBarrierInB", "the fix shape and a second, identical barrier between B's copy and its probe", p, E::Right);
}
TEST(VkCopyOrder, FixImageWriter) {
    Plan p = fixShape();
    p.cbs[kA][2] = imageToBuffer(S, kSlot);
    runVariant("FixImageWriter", "the fix shape with ImageWriter's A (writer a vkCmdCopyImageToBuffer)", p, E::Right);
}
TEST(VkCopyOrder, FixWriterFromOtherBuffer) {
    Plan p = fixShape();
    p.cbs[kA][0] = fill(S2, 0);
    p.cbs[kA][2] = copy(S2, 0, S, kSlot);
    runVariant("FixWriterFromOtherBuffer", "the fix shape with AWriterFromOtherBuffer's A (fill S2, writer S2 -> S high)", p, E::Right);
}
TEST(VkCopyOrder, FixWriterIntoOtherBuffer) {
    Plan p = fixShape();
    p.cbs[kA][2] = copy(S, 0, S2, kSlot);
    p.cbs[kB][2] = probe(S2, kSlot, R, kSlot);
    runVariant("FixWriterIntoOtherBuffer", "the fix shape with AWriterIntoOtherBuffer's A and probe (writer S -> S2 high, probe S2 high -> R)", p, E::Right);
}
TEST(VkCopyOrder, FixLarge) {
    Plan p = fixShape();
    p.scale = 4096;
    runVariant("FixLarge", "(added) the fix shape with 4 MiB slots (every offset and size times 4096)", p, E::Right);
}

// Three command buffers: does a list that begins with the hoisted barrier act as the A of the next one?
Plan chained(bool fix) {
    Plan p = base();
    p.cbs = {
        p.cbs[kA],
        {barrier(), copy(S, 0, R, 0), barrier(), copy(S, kSlot, S2, kSlot)},
        fix ? CB{barrier(), copy(S, 0, R2, 0), probe(S2, kSlot, R, kSlot)} : CB{copy(S, 0, R2, 0), barrier(), probe(S2, kSlot, R, kSlot)},
        {barrier(kHostBar)},
    };
    p.submits = {{0, 1, 2, 3}};
    return p;
}
TEST(VkCopyOrder, Chained) {
    runVariant("Chained", "A as the base; B = [barrier; copy S low -> R low; barrier; writer S high -> S2 high, last]; C = [copy S low -> R2 low; barrier; probe S2 high -> R high]", chained(false),
               E::Wrong);
}
TEST(VkCopyOrder, FixChained) {
    runVariant("FixChained", "Chained with C's barrier first: C = [barrier; copy S low -> R2 low; probe S2 high -> R high]", chained(true), E::Right);
}
TEST(VkCopyOrder, ALeadingBarrier) {
    Plan p = base();
    p.cbs[kA].insert(p.cbs[kA].begin(), barrier());
    runVariant("ALeadingBarrier", "(added) one more barrier as A's first command: A = [barrier; fill; barrier; writer] (A as the fix records it; Chained's B in two command buffers)", p,
               E::Wrong);  // low
}

// Which buffer's first use matters.
TEST(VkCopyOrder, BNoBarrierSentinels) {
    Plan p = base();
    p.cbs[kB].erase(p.cbs[kB].begin() + 1);
    p.prefill = {S};
    runVariant("BNoBarrierSentinels", "BNoBarrier with Sentinels' prefill of S (nothing orders the probe after the writer here: a sentinel read is allowed by the specification)", p,
               E::Right);
}
Plan intoOtherBuffer() {
    Plan p = base();
    p.cbs[kA][2] = copy(S, 0, S2, kSlot);
    p.cbs[kB][2] = probe(S2, kSlot, R, kSlot);
    return p;
}
TEST(VkCopyOrder, OnlySPrefilled) {
    Plan p = intoOtherBuffer();
    p.prefill = {S};
    runVariant("OnlySPrefilled", "AWriterIntoOtherBuffer with S alone prefilled (sentinels, waited); S2, which the probe reads, new", p, E::Wrong);  // low
}
TEST(VkCopyOrder, OnlyS2Prefilled) {
    Plan p = intoOtherBuffer();
    p.prefill = {S2};
    runVariant("OnlyS2Prefilled", "AWriterIntoOtherBuffer with S2 alone prefilled (sentinels, waited); S new", p, E::Right);  // low
}
TEST(VkCopyOrder, OnlyRPrefilled) {
    Plan p = base();
    p.prefill = {R};
    runVariant("OnlyRPrefilled", "the base with R alone prefilled (sentinels, waited); S new", p, E::Wrong);  // low
}

// What counts as a first use.
TEST(VkCopyOrder, RecycledMemoryNewBuffer) {
    Plan p = base();
    p.earlier = Plan::Earlier::RecycledMemory;
    runVariant("RecycledMemoryNewBuffer", "S's memory first bound to an earlier VkBuffer that a waited submission fills with the sentinels; that buffer destroyed, the memory kept, S a new VkBuffer bound to it", p,
               E::Right);  // low
}
TEST(VkCopyOrder, FreedMemoryNewBuffer) {
    Plan p = base();
    p.earlier = Plan::Earlier::FreedMemory;
    runVariant("FreedMemoryNewBuffer", "an earlier buffer filled with the sentinels by a waited submission, then it and its memory freed, before S is made anew", p,
               E::Wrong);
}
TEST(VkCopyOrder, HostPrefill) {
    Plan p = base();
    p.hostPrefillS = true;
    runVariant("HostPrefill", "the host writes the sentinels into S through its mapping before the base; no GPU work on S before", p, E::Wrong);
}
TEST(VkCopyOrder, Large) {
    Plan p = base();
    p.scale = 4096;
    runVariant("Large", "the base with 4 MiB slots (every offset and size times 4096)", p, E::Wrong);
}

// ---- Round 3: registered before its first run (2026-12-13) ----------------------------------------------------------
// Of the layer's look-alikes on new memory, 822/2 passed with the whole structural shape; it differs from the three
// failing graphs in B's first copy (from an image, not between buffers) and in the probe's destination (a scratch buffer
// that later passes overwrite, not a readback buffer). These separate the two.

Plan probeIntoScratch(Plan p) {
    p.cbs[kB].back() = probe(S, kSlot, S3, kSlot);
    p.readbackAfter = true;
    return p;
}
TEST(VkCopyOrder, BFirstCopyFromImage) {
    Plan p = base();
    p.cbs[kB][0] = imageToBuffer(R, 0);
    runVariant("BFirstCopyFromImage", "B's first command a vkCmdCopyImageToBuffer of an image (cleared to the word in an earlier waited submission) into R [0,1024), not a buffer copy: separates B's first copy's kind (822/2's first difference)", p,
               E::Right);  // low
}
TEST(VkCopyOrder, BProbeIntoScratch) {
    runVariant("BProbeIntoScratch", "the probe copies S [1024,2048) into a new scratch buffer S3 (as S), and a later waited submission [barrier; copy S3 -> R; host barrier] makes R what is judged: separates the probe's destination memory (822/2's second difference)", probeIntoScratch(base()),
               E::Wrong);  // low
}
TEST(VkCopyOrder, BFirstCopyFromImageProbeIntoScratch) {
    Plan p = base();
    p.cbs[kB][0] = imageToBuffer(R, 0);
    runVariant("BFirstCopyFromImageProbeIntoScratch", "both: B's first command the image copy into R and the probe into scratch S3, read back later (822/2's form)", probeIntoScratch(p),
               E::Right);  // low
}

// ---- Round 4, the image writer: registered before its first run (2026-12-13), a verdict for each NVIDIA driver ---------
// On the 570 driver the base reads right and only ImageWriter reads wrong; the layer's fuzz window there failed a graph
// of ONE command buffer: the target buffer filled, an image copied into it (the writer), one unrelated buffer copy with
// no barrier, the barrier, then the copy out of it, which read the fill's bytes. The rows separate three candidate
// rules: (a) the barrier for a write recorded directly after the writing command; (b) a stage-mask rule (never COPY
// alone, or always wide masks); (c) nothing but first use. IW is ImageWriter's writer: vkCmdCopyImageToBuffer of a
// 16x16 R32_UINT image, cleared to the run's word in an earlier waited submission, into S [1024,2048). The fill of the
// target writes kSentinelY, so an early read shows which write it saw: 0x5e7b5e7b the fill's, zero neither.
// Arguments: the verdict on 615 (the L4), then on 570 (l40s).

// The barrier between the fill of the target and the writer: a write-after-write, so its destination access is
// TRANSFER_READ|TRANSFER_WRITE (the spec's memory dependency for it; the layer's own masks for it are not reproduced).
constexpr Bar kFillToWriter{kCopyClear, kCopyClear, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                            VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT};
constexpr Bar kAllTransferBar{VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                              VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
constexpr Bar kWideBar{VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, kMemRW, kMemRW};
constexpr Bar kWideSrcBar{VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, kCopyClear, kMemRW, VK_ACCESS_2_TRANSFER_READ_BIT};
constexpr Bar kWideDstBar{kCopyClear, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, kMemRW};
constexpr Bar kCopyOnlyBar{VK_PIPELINE_STAGE_2_COPY_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                           VK_ACCESS_2_TRANSFER_READ_BIT};

// The graph's form: an earlier command buffer of the same submission writes U [0,1024) (the graph's slot 0, which a
// compute pass of its first list writes), and the command buffer under test begins with a barrier (the graph's pass 2
// has one) and then `cmds`; H last; one submit. "One command buffer" in the rows below names that second one.
Plan oneCB(CB cmds) {
    Plan p;
    cmds.insert(cmds.begin(), barrier());
    p.cbs = {{fill(U, 0, kOther)}, std::move(cmds), {barrier(kHostBar)}};
    p.submits = {{0, 1, 2}};
    return p;
}
// If IWOneCopyBetween reads RIGHT on 570, the reduction lost something of the graph. The registered next step then:
// the image written in the same command buffer (a clear or a copy into it, with its layout barrier, as the bare program
// has no compute pipeline) and a reader of the target between its fill and the writer (the graph's pass 5).
// Shape 1, the graph's: [fill S high; barrier; IW -> S high; copy U low -> R low (unrelated, no barrier); barrier;
// probe S high -> R high]. `bar` is the barrier before the probe.
CB iwCopyBetween(Bar bar = kLayerBar) {
    return {fill(S, kSlot, kSentinelY), barrier(kFillToWriter), imageToBuffer(S, kSlot), copy(U, 0, R, 0), barrier(bar),
            probe(S, kSlot, R, kSlot)};
}
// The two-command-buffer ImageWriter with B's barrier `bar`.
Plan imageWriter(Bar bar = kLayerBar) {
    Plan p = base();
    p.cbs[kA][2] = imageToBuffer(S, kSlot);
    p.cbs[kB][1] = barrier(bar);
    return p;
}

TEST(VkCopyOrder, IWOneCopyBetween) {
    runVariant("IWOneCopyBetween", "the 570 graph's shape: [fill U] then one command buffer [barrier; fill S high; barrier; IW -> S high; copy U -> R low; barrier; probe S high -> R high]", oneCB(iwCopyBetween()),
               E::Right, E::Wrong);
}
TEST(VkCopyOrder, IWOneCopyBetweenNoFill) {
    runVariant("IWOneCopyBetweenNoFill", "IWOneCopyBetween without the fill of the target and its barrier: [barrier; IW; copy U -> R low; barrier; probe] (whether the fill is needed)", oneCB({imageToBuffer(S, kSlot), copy(U, 0, R, 0), barrier(), probe(S, kSlot, R, kSlot)}),
               E::Right, E::Wrong);  // 570: low
}
TEST(VkCopyOrder, IWOneBarrierAfterWriter) {
    runVariant("IWOneBarrierAfterWriter", "IWOneCopyBetween with the barrier directly after the writer: [fill; barrier; IW; barrier; copy U -> R low; probe] (rule a)",
               oneCB({fill(S, kSlot, kSentinelY), barrier(kFillToWriter), imageToBuffer(S, kSlot), barrier(), copy(U, 0, R, 0), probe(S, kSlot, R, kSlot)}),
               E::Right, E::Right);
}
TEST(VkCopyOrder, IWOneNothingBetween) {
    runVariant("IWOneNothingBetween", "IWOneCopyBetween with nothing between the writer and the barrier: [fill; barrier; IW; barrier; probe]",
               oneCB({fill(S, kSlot, kSentinelY), barrier(kFillToWriter), imageToBuffer(S, kSlot), barrier(), probe(S, kSlot, R, kSlot)}),
               E::Right, E::Right);
}
TEST(VkCopyOrder, IWOneFillBetween) {
    runVariant("IWOneFillBetween", "IWOneCopyBetween with a fill of an unrelated new buffer S2 in place of the copy between the writer and the barrier (is it a copy that matters, or any command)",
               oneCB({fill(S, kSlot, kSentinelY), barrier(kFillToWriter), imageToBuffer(S, kSlot), fill(S2, 0, kOther), barrier(), probe(S, kSlot, R, kSlot)}),
               E::Right, E::Right);
}
TEST(VkCopyOrder, IWOneCopyBetweenCopyOnly) {
    runVariant("IWOneCopyBetweenCopyOnly", "IWOneCopyBetween with the barrier before the probe COPY alone (not COPY|CLEAR), as the graph's", oneCB(iwCopyBetween(kCopyOnlyBar)),
               E::Right, E::Wrong);
}
TEST(VkCopyOrder, IWOneCopyBetweenAllTransfer) {
    runVariant("IWOneCopyBetweenAllTransfer", "IWOneCopyBetween with the barrier before the probe ALL_TRANSFER on both sides (rule b, never COPY alone)", oneCB(iwCopyBetween(kAllTransferBar)),
               E::Right, E::Wrong);
}
TEST(VkCopyOrder, IWOneCopyBetweenWide) {
    runVariant("IWOneCopyBetweenWide", "IWOneCopyBetween with the barrier before the probe ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE on both sides (rule b, wide masks)", oneCB(iwCopyBetween(kWideBar)),
               E::Right, E::Right);
}
TEST(VkCopyOrder, IWOneCopyBetweenWideSrc) {
    runVariant("IWOneCopyBetweenWideSrc", "IWOneCopyBetween with only the barrier's source widened to ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE", oneCB(iwCopyBetween(kWideSrcBar)),
               E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, IWOneCopyBetweenWideDst) {
    runVariant("IWOneCopyBetweenWideDst", "IWOneCopyBetween with only the barrier's destination widened to ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE", oneCB(iwCopyBetween(kWideDstBar)),
               E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, IWOneCopyBetweenPrefilled) {
    Plan p = oneCB(iwCopyBetween());
    p.prefill = {S};
    runVariant("IWOneCopyBetweenPrefilled", "IWOneCopyBetween with S filled by an earlier waited submission (rule c)", p, E::Right, E::Right);
}

TEST(VkCopyOrder, IWHeadForm) {
    Plan p = imageWriter();
    p.cbs[kA].push_back(barrier());
    p.cbs[kB].erase(p.cbs[kB].begin() + 1);
    runVariant("IWHeadForm", "ImageWriter with B's barrier moved to A's end, directly after the writer: A = [fill S low; barrier; IW; barrier], B = [copy; probe] (rule a)", p,
               E::Right, E::Right);
}
TEST(VkCopyOrder, ImageWriterAllTransfer) {
    runVariant("ImageWriterAllTransfer", "ImageWriter with B's barrier ALL_TRANSFER on both sides", imageWriter(kAllTransferBar), E::Wrong, E::Wrong);
}
TEST(VkCopyOrder, ImageWriterWide) {
    runVariant("ImageWriterWide", "ImageWriter with B's barrier ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE on both sides", imageWriter(kWideBar), E::Right, E::Right);
}
TEST(VkCopyOrder, ImageWriterWideSrc) {
    runVariant("ImageWriterWideSrc", "ImageWriter with only B's barrier's source widened", imageWriter(kWideSrcBar), E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, ImageWriterWideDst) {
    runVariant("ImageWriterWideDst", "ImageWriter with only B's barrier's destination widened", imageWriter(kWideDstBar), E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, ImageWriterPrefilled) {
    Plan p = imageWriter();
    p.prefill = {S};
    runVariant("ImageWriterPrefilled", "ImageWriter with S filled by an earlier waited submission (rule c)", p, E::Right, E::Right);
}
TEST(VkCopyOrder, ImageWriterBFillFirst) {
    Plan p = imageWriter();
    p.cbs[kB][0] = fill(U, 0, kOther);
    runVariant("ImageWriterBFillFirst", "ImageWriter with a fill of U in place of B's first copy: nothing but a fill between the writer and B's barrier", p,
               E::Right, E::Right);
}

// Controls: the one-command-buffer shapes with a buffer writer: S low (its source) and S high (its target, as the image
// writer's) filled, then copy S low -> S high.
TEST(VkCopyOrder, BufOneCopyBetween) {
    runVariant("BufOneCopyBetween", "control: IWOneCopyBetween with a buffer writer: [fill S low; fill S high; barrier; copy S low -> S high; copy U -> R low; barrier; probe]",
               oneCB({fill(S, 0), fill(S, kSlot, kSentinelY), barrier(kFillToWriter), copy(S, 0, S, kSlot), copy(U, 0, R, 0), barrier(), probe(S, kSlot, R, kSlot)}), E::Right, E::Right);
}
TEST(VkCopyOrder, BufOneBarrierAfterWriter) {
    runVariant("BufOneBarrierAfterWriter", "control: IWOneBarrierAfterWriter with a buffer writer: [fill S low; fill S high; barrier; copy S low -> S high; barrier; copy U -> R low; probe]",
               oneCB({fill(S, 0), fill(S, kSlot, kSentinelY), barrier(kFillToWriter), copy(S, 0, S, kSlot), barrier(), copy(U, 0, R, 0), probe(S, kSlot, R, kSlot)}), E::Right, E::Right);
}
TEST(VkCopyOrder, BufOneNothingBetween) {
    runVariant("BufOneNothingBetween", "control: IWOneNothingBetween with a buffer writer: [fill S low; fill S high; barrier; copy S low -> S high; barrier; probe]",
               oneCB({fill(S, 0), fill(S, kSlot, kSentinelY), barrier(kFillToWriter), copy(S, 0, S, kSlot), barrier(), probe(S, kSlot, R, kSlot)}), E::Right, E::Right);
}

// Two shapes from the 570 driver's nine failing graphs, registered before any run.
TEST(VkCopyOrder, IWOneTwoBetween) {
    // 993/0's shape: two things between the writer and the probe's barrier, a barrier among them.
    runVariant("IWOneTwoBetween", "the graph's second shape on 570: [fill U] then [barrier; IW -> S high; copy U -> R low; barrier COPY; copy S2 -> R2 low; barrier COPY; probe S high -> R high]: a barrier after the intervening copy but not directly after the writer (rule a)",
               oneCB({imageToBuffer(S, kSlot), copy(U, 0, R, 0), barrier(kCopyOnlyBar), copy(S2, 0, R2, 0), barrier(kCopyOnlyBar), probe(S, kSlot, R, kSlot)}),
               E::Right, E::Wrong);
}
// 975/4's shape: the 615 base (a buffer writer last in A; B = [copy; barrier; probe]) with two differences: B's first
// copy reads U, which an image-to-buffer copy wrote in A; and A has a buffer-to-image copy (U into a second image) just
// before its writer's barrier. B's barrier is COPY alone, as the graph's. `imageSource`: U low written by the
// image-to-buffer copy (else by a fill); `toImage`: the buffer-to-image copy present (its image moved to GENERAL in a
// head command buffer, as the layer).
Plan twoImageCopies(bool imageSource, bool toImage, Bar bBar = kCopyOnlyBar) {
    CB a = {fill(S, 0), imageSource ? imageToBuffer(U, 0) : fill(U, 0, kOther)};
    if (toImage) a.push_back(barrier()), a.push_back(bufferToTarget(U, 0));
    a.push_back(barrier());
    a.push_back(copy(S, 0, S, kSlot));
    Plan p;
    p.cbs = {a, {copy(U, 0, R, 0), barrier(bBar), probe(S, kSlot, R, kSlot)}, {barrier(kHostBar)}};
    if (toImage) p.cbs.insert(p.cbs.begin(), CB{imageInit()});
    p.submits = {{}};
    for (int i = 0; i < int(p.cbs.size()); ++i) p.submits[0].push_back(i);
    return p;
}
TEST(VkCopyOrder, TwoImageCopies) {
    runVariant("TwoImageCopies", "the graph's third shape on 570: A = [fill S low; IW -> U low; barrier; copy U low -> image 2; barrier; copy S low -> S high, last], B = [copy U low -> R low; barrier COPY; probe S high -> R high]",
               twoImageCopies(true, true), E::Wrong, E::Wrong);
}
TEST(VkCopyOrder, TwoImageCopiesSourceOnly) {
    runVariant("TwoImageCopiesSourceOnly", "TwoImageCopies without the buffer-to-image copy: only B's first copy reads a buffer an image-to-buffer copy wrote in A", twoImageCopies(true, false),
               E::Wrong, E::Right);  // 570: low
}
TEST(VkCopyOrder, TwoImageCopiesToImageOnly) {
    runVariant("TwoImageCopiesToImageOnly", "TwoImageCopies with U low filled instead of written from the image: only the buffer-to-image copy before A's writer", twoImageCopies(false, true),
               E::Wrong, E::Wrong);  // 570: low
}

// Rule a' (a barrier directly after an image-to-buffer copy, before the next transfer command): an EXTRA barrier, owed by
// nothing, with the probe's own barrier kept where it is; and the intervening copy reading the written buffer itself.
constexpr Bar kUnrelatedBar{VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT};
CB iwExtra(std::initializer_list<Cmd> between) {
    CB c = {fill(S, kSlot, kSentinelY), barrier(kFillToWriter), imageToBuffer(S, kSlot)};
    c.insert(c.end(), between.begin(), between.end());
    c.push_back(barrier());
    c.push_back(probe(S, kSlot, R, kSlot));
    return c;
}
TEST(VkCopyOrder, IWOneExtraBarrier) {
    runVariant("IWOneExtraBarrier", "IWOneCopyBetween with an extra barrier (COPY, TRANSFER_WRITE -> COPY, TRANSFER_READ) directly after the writer, before the intervening copy; the probe's barrier kept (rule a')",
               oneCB(iwExtra({barrier(kCopyOnlyBar), copy(U, 0, R, 0)})), E::Right, E::Right);
}
TEST(VkCopyOrder, IWOneExtraBarrierUnrelated) {
    runVariant("IWOneExtraBarrierUnrelated", "IWOneExtraBarrier with the extra barrier's masks naming no transfer stage (COMPUTE_SHADER, SHADER_STORAGE_WRITE -> COMPUTE_SHADER, SHADER_STORAGE_READ): the barrier command itself, or its masks",
               oneCB(iwExtra({barrier(kUnrelatedBar), copy(U, 0, R, 0)})), E::Right, E::Wrong);  // 570: low
}
TEST(VkCopyOrder, IWOneExtraBarrierBeforeCopy) {
    runVariant("IWOneExtraBarrierBeforeCopy", "the extra barrier directly before the intervening copy but not directly after the writer: [...; IW; fill S2; barrier; copy U -> R low; barrier; probe]",
               oneCB(iwExtra({fill(S2, 0, kOther), barrier(kCopyOnlyBar), copy(U, 0, R, 0)})), E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, IWOneExtraBarrierAfterWriterOnly) {
    runVariant("IWOneExtraBarrierAfterWriterOnly", "the extra barrier directly after the writer but not directly before the intervening copy: [...; IW; barrier; fill S2; copy U -> R low; barrier; probe]",
               oneCB(iwExtra({barrier(kCopyOnlyBar), fill(S2, 0, kOther), copy(U, 0, R, 0)})), E::Right, E::Right);
}
TEST(VkCopyOrder, IWOneCopyOfTarget) {
    runVariant("IWOneCopyOfTarget", "the intervening copy reads the writer's own target, so its barrier is owed: [fill S high; barrier; IW -> S high; barrier COPY; copy S high -> R low; probe S high -> R high] (no further barrier is owed)",
               oneCB({fill(S, kSlot, kSentinelY), barrier(kFillToWriter), imageToBuffer(S, kSlot), barrier(kCopyOnlyBar), copy(S, kSlot, R, 0), probe(S, kSlot, R, kSlot)}),
               E::Right, E::Right);
}

// ---- Round 5, write-after-read: registered before its first run (2026-12-13), a verdict for 615 then for 570 ----------
// A copy reads X's old bytes (the run's word) into R, which is judged; then a barrier with a transfer-only source, as
// the layer derives for a write after reads (cpp/gpu/src/derive.cpp: source the earlier uses' stages, source access the
// earlier WRITES' access only, so none when only reads precede; destination the writer's stage and TRANSFER_WRITE); then
// a fill or copy writes X's new bytes (kOther). Wrong means the new write overtook the read: R holds 0x0badf00d.
// "compute-src" adds the compute stage and shader-write access to the barrier's source, as the carried-forward
// lowering records it. The no-barrier controls are designed hazards with no prediction on a GPU (a race).
constexpr Bar kWarBar{kCopyClear, kCopyClear, 0, VK_ACCESS_2_TRANSFER_WRITE_BIT};  // only reads before
constexpr Bar kWarBarW{kCopyClear, kCopyClear, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                       VK_ACCESS_2_TRANSFER_WRITE_BIT};  // X written earlier in the same uses' group
constexpr Bar computeSrc(Bar b) {
    b.srcStage |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    b.srcAccess |= VK_ACCESS_2_SHADER_WRITE_BIT;
    return b;
}
Cmd bufferToSourceImage(Buf s, VkDeviceSize off) {  // a write into the source image (the image as the reused slot)
    Cmd c = bufferToTarget(s, off);
    c.img = 2;
    return c;
}
Cmd probeImage(Buf d, VkDeviceSize off) {  // the source image read into d: the image as the reader's old lifetime
    Cmd c = imageToBuffer(d, off);
    c.probe = true;
    return c;
}
// The plan: `cbs` in one submit with H; `earlierX`: an earlier waited submission fills X = S [0,1024) with the word.
Plan war(std::vector<CB> cbs, bool earlierX) {
    Plan p;
    if (earlierX) p.before = {{fill(S, 0), barrier(kFillToWriter)}};
    p.cbs = std::move(cbs);
    p.cbs.push_back({barrier(kHostBar)});
    p.submits = {{}};
    for (int i = 0; i < int(p.cbs.size()); ++i) p.submits[0].push_back(i);
    return p;
}
// The four base forms, each with the barrier `b` (or none when `none`).
CB maybe(std::initializer_list<Cmd> before, const Bar* b, std::initializer_list<Cmd> after) {
    CB c(before);
    if (b) c.push_back(barrier(*b));
    c.insert(c.end(), after.begin(), after.end());
    return c;
}
Plan warOneWaited(const Bar* b) { return war({maybe({probe(S, 0, R, 0)}, b, {fill(S, 0, kOther)})}, true); }
Plan warOneSameCB(const Bar* b) {
    return war({maybe({fill(S, 0), barrier(), probe(S, 0, R, 0)}, b, {fill(S, 0, kOther)})}, false);
}
Plan warTwoSameCB(const Bar* b) {
    return war({{fill(S, 0), barrier(), probe(S, 0, R, 0)}, maybe({copy(S2, 0, R2, 0)}, b, {fill(S, 0, kOther)})}, false);
}
Plan warTwoWaited(const Bar* b) {
    return war({{fill(U, 0, kOther), barrier(), probe(S, 0, R, 0)}, maybe({copy(S2, 0, R2, 0)}, b, {fill(S, 0, kOther)})}, true);
}
Plan warOneImage(const Bar* b) {
    return war({maybe({fill(U, 0, kOther), barrier(), probeImage(R, 0)}, b, {bufferToSourceImage(U, 0)})}, false);
}
Plan warTwoImage(const Bar* b) {
    return war({{fill(U, 0, kOther), barrier(), probeImage(R, 0)}, maybe({copy(S2, 0, R2, 0)}, b, {bufferToSourceImage(U, 0)})}, false);
}
constexpr Bar kWarC = computeSrc(kWarBar), kWarWC = computeSrc(kWarBarW);

// (i) one command buffer.
TEST(VkCopyOrder, WarOneWaited) {
    runVariant("WarOneWaited", "X's old bytes from an earlier waited submission; one command buffer [copy X -> R; barrier COPY|CLEAR, none -> COPY|CLEAR, TRANSFER_WRITE; fill X new]", warOneWaited(&kWarBar),
               E::Right, E::Right);
}
TEST(VkCopyOrder, WarOneSameCB) {
    runVariant("WarOneSameCB", "X's old bytes from a fill earlier in the same command buffer: [fill X; barrier; copy X -> R; barrier COPY|CLEAR, TRANSFER_WRITE -> COPY|CLEAR, TRANSFER_WRITE; fill X new]", warOneSameCB(&kWarBarW),
               E::Right, E::Right);
}
TEST(VkCopyOrder, WarOneWaitedCopyWriter) {
    Plan p = war({{probe(S, 0, R, 0), barrier(kWarBar), copy(U, 0, S, 0)}}, false);
    p.before = {{fill(S, 0), fill(U, 0, kOther), barrier(kFillToWriter)}};
    runVariant("WarOneWaitedCopyWriter", "WarOneWaited with the new lifetime begun by a copy U -> X (U written in the earlier submission) instead of a fill", p, E::Right, E::Right);
}
// (ii) two command buffers in one submit, 615's shape: the read last in A; B = [unrelated copy; barrier; write X].
TEST(VkCopyOrder, WarTwoSameCB) {
    runVariant("WarTwoSameCB", "A = [fill X; barrier; copy X -> R, last], B = [copy S2 -> R2; barrier COPY|CLEAR, TRANSFER_WRITE -> COPY|CLEAR, TRANSFER_WRITE; fill X new]", warTwoSameCB(&kWarBarW),
               E::Wrong, E::Right);  // low on both
}
TEST(VkCopyOrder, WarTwoWaited) {
    runVariant("WarTwoWaited", "X's old bytes from an earlier waited submission; A = [fill U; barrier; copy X -> R, last], B = [copy S2 -> R2; barrier COPY|CLEAR, none -> COPY|CLEAR, TRANSFER_WRITE; fill X new]", warTwoWaited(&kWarBar),
               E::Right, E::Right);  // 615: low (X used before, as Sentinels)
}
// (iii) compute-src.
TEST(VkCopyOrder, WarOneWaitedComputeSrc) {
    runVariant("WarOneWaitedComputeSrc", "WarOneWaited with COMPUTE_SHADER and SHADER_WRITE added to the barrier's source (compute-src)", warOneWaited(&kWarC), E::Right, E::Right);
}
TEST(VkCopyOrder, WarOneSameCBComputeSrc) {
    runVariant("WarOneSameCBComputeSrc", "WarOneSameCB with compute-src", warOneSameCB(&kWarWC), E::Right, E::Right);
}
TEST(VkCopyOrder, WarTwoSameCBComputeSrc) {
    runVariant("WarTwoSameCBComputeSrc", "WarTwoSameCB with compute-src", warTwoSameCB(&kWarWC), E::Right, E::Right);
}
TEST(VkCopyOrder, WarTwoWaitedComputeSrc) {
    runVariant("WarTwoWaitedComputeSrc", "WarTwoWaited with compute-src", warTwoWaited(&kWarC), E::Right, E::Right);
}
// (iv) the image as the reused slot: its old bytes (the source image, cleared to the word in an earlier waited
// submission) read by an image-to-buffer copy, its new lifetime begun by a buffer-to-image copy from U (kOther).
TEST(VkCopyOrder, WarOneImage) {
    runVariant("WarOneImage", "one command buffer [fill U; barrier; copy image -> R; barrier COPY|CLEAR, none -> COPY|CLEAR, TRANSFER_WRITE; copy U -> image]", warOneImage(&kWarBar),
               E::Right, E::Right);
}
TEST(VkCopyOrder, WarTwoImage) {
    runVariant("WarTwoImage", "A = [fill U; barrier; copy image -> R, last], B = [copy S2 -> R2; barrier COPY|CLEAR, none -> COPY|CLEAR, TRANSFER_WRITE; copy U -> image]", warTwoImage(&kWarBar),
               E::Right, E::Right);  // low on both
}
TEST(VkCopyOrder, WarOneImageWriter) {
    Plan p = war({{probe(S, 0, R, 0), barrier(kWarBar), imageToBuffer(S, 0)}}, true);
    p.imageOther = true;
    runVariant("WarOneImageWriter", "WarOneWaited with the new lifetime begun by an image-to-buffer copy (the image cleared to 0x0badf00d)", p, E::Right, E::Right);  // 570: low
}
// Controls: no barrier (a designed hazard: no prediction on a GPU), and a full ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE one.
TEST(VkCopyOrder, WarOneWaitedNoBarrier) {
    runVariant("WarOneWaitedNoBarrier", "control: WarOneWaited with no barrier (a designed hazard)", warOneWaited(nullptr), E::Unknown, E::Unknown);
}
TEST(VkCopyOrder, WarTwoSameCBNoBarrier) {
    runVariant("WarTwoSameCBNoBarrier", "control: WarTwoSameCB with no barrier (a designed hazard)", warTwoSameCB(nullptr), E::Unknown, E::Unknown);
}
TEST(VkCopyOrder, WarOneImageNoBarrier) {
    runVariant("WarOneImageNoBarrier", "control: WarOneImage with no barrier (a designed hazard)", warOneImage(nullptr), E::Unknown, E::Unknown);
}
TEST(VkCopyOrder, WarTwoImageNoBarrier) {
    runVariant("WarTwoImageNoBarrier", "control: WarTwoImage with no barrier (a designed hazard)", warTwoImage(nullptr), E::Unknown, E::Unknown);
}
TEST(VkCopyOrder, WarOneWaitedFull) {
    runVariant("WarOneWaitedFull", "control: WarOneWaited with the barrier ALL_COMMANDS, MEMORY_READ|MEMORY_WRITE on both sides", warOneWaited(&kWideBar), E::Right, E::Right);
}
TEST(VkCopyOrder, WarTwoSameCBFull) {
    runVariant("WarTwoSameCBFull", "control: WarTwoSameCB with the full barrier", warTwoSameCB(&kWideBar), E::Right, E::Right);
}
TEST(VkCopyOrder, WarOneImageFull) {
    runVariant("WarOneImageFull", "control: WarOneImage with the full barrier", warOneImage(&kWideBar), E::Right, E::Right);
}
TEST(VkCopyOrder, WarTwoImageFull) {
    runVariant("WarTwoImageFull", "control: WarTwoImage with the full barrier", warTwoImage(&kWideBar), E::Right, E::Right);
}

// ---- Round 6, a long reader of the old lifetime: registered before its first run (2026-12-14), 615 then 570 ----------
// At 1 KiB no write overtook its read even with no barrier, on either driver, so those rows had no power. Here X is
// 16 MiB and read five times before the write (into S low, S high, S2 low, S2 high, then the judged read into R low,
// last, so it is the read most likely still in flight), then an unbarriered buffer copy of another buffer, then the
// write-after-read barrier (the layer's form: only reads precede it) and the write of X's new bytes (kOther). In the
// image form X is a 2048 x 2048 R32_UINT image (the old bytes cleared in an earlier waited submission) read by
// image-to-buffer copies, as #343 shows reading late, and written by a copy from U. Each row has its no-barrier
// control beside it (a designed hazard: no prediction on a GPU), so its power is read from its own control.
constexpr uint32_t kLongDim = 2048;
constexpr VkDeviceSize kLongScale = VkDeviceSize(kLongDim) * kLongDim * 4 / kSlot;  // 16 MiB slots
Plan warLong(bool image, bool two, const Bar* b) {
    CB reads = image ? CB{imageToBuffer(S, 0), imageToBuffer(S, kSlot), imageToBuffer(S2, 0), imageToBuffer(S2, kSlot), probeImage(R, 0)}
                     : CB{copy(S3, 0, S, 0), copy(S3, 0, S, kSlot), copy(S3, 0, S2, 0), copy(S3, 0, S2, kSlot), probe(S3, 0, R, 0)};
    const Cmd other = image ? copy(S3, 0, R2, 0) : copy(U, kSlot, R2, 0);  // the unbarriered copy of another buffer
    const Cmd write = image ? bufferToSourceImage(U, 0) : copy(U, 0, S3, 0);
    CB tail = {other};
    if (b) tail.push_back(barrier(*b));
    tail.push_back(write);
    Plan p;
    if (two) {
        CB a = {image ? fill(S3, 0, kOther) : fill(U, kSlot, kOther), barrier()};  // 615's A: [fill; barrier; ...; read last]
        a.insert(a.end(), reads.begin(), reads.end());
        p.cbs = {a, tail};
    } else {
        reads.insert(reads.end(), tail.begin(), tail.end());
        p.cbs = {reads};
    }
    p.cbs.push_back({barrier(kHostBar)});
    p.submits = {{}};
    for (int i = 0; i < int(p.cbs.size()); ++i) p.submits[0].push_back(i);
    p.before = image ? std::vector<CB>{{fill(U, 0, kOther), barrier(kFillToWriter)}}
                     : std::vector<CB>{{fill(S3, 0), fill(U, 0, kOther), barrier(kFillToWriter)}};
    p.scale = kLongScale;
    if (image) p.imageDim = kLongDim;
    return p;
}
TEST(VkCopyOrder, WarLongImageOne) {
    runVariant("WarLongImageOne", "one command buffer: [image X -> S, S, S2, S2, R (judged, last), 16 MiB each; copy S3 -> R2 (no barrier); barrier COPY|CLEAR, none -> COPY|CLEAR, TRANSFER_WRITE; copy U -> X]", warLong(true, false, &kWarBar),
               E::Right, E::Wrong);  // 570: low
}
TEST(VkCopyOrder, WarLongImageOneNoBarrier) {
    runVariant("WarLongImageOneNoBarrier", "control: WarLongImageOne with no barrier (a designed hazard)", warLong(true, false, nullptr), E::Unknown, E::Unknown);
}
TEST(VkCopyOrder, WarLongImageOneComputeSrc) {
    runVariant("WarLongImageOneComputeSrc", "WarLongImageOne with compute-src", warLong(true, false, &kWarC), E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, WarLongImageTwo) {
    runVariant("WarLongImageTwo", "615's split: A = [fill S3; barrier; the five image reads, the judged one last], B = [copy S3 -> R2; barrier COPY|CLEAR, none -> COPY|CLEAR, TRANSFER_WRITE; copy U -> X]", warLong(true, true, &kWarBar),
               E::Wrong, E::Wrong);  // low on both
}
TEST(VkCopyOrder, WarLongImageTwoNoBarrier) {
    runVariant("WarLongImageTwoNoBarrier", "control: WarLongImageTwo with no barrier (a designed hazard)", warLong(true, true, nullptr), E::Unknown, E::Unknown);
}
TEST(VkCopyOrder, WarLongImageTwoComputeSrc) {
    runVariant("WarLongImageTwoComputeSrc", "WarLongImageTwo with compute-src", warLong(true, true, &kWarC), E::Right, E::Right);  // low on both
}
TEST(VkCopyOrder, WarLongBufOne) {
    runVariant("WarLongBufOne", "the buffer form: X = S3 low (16 MiB, old bytes from an earlier waited submission); one command buffer [copy X -> S, S, S2, S2, R (judged, last); copy U high -> R2 (no barrier); barrier; copy U low -> X]", warLong(false, false, &kWarBar),
               E::Right, E::Right);
}
TEST(VkCopyOrder, WarLongBufOneNoBarrier) {
    runVariant("WarLongBufOneNoBarrier", "control: WarLongBufOne with no barrier (a designed hazard)", warLong(false, false, nullptr), E::Unknown, E::Unknown);
}
TEST(VkCopyOrder, WarLongBufTwo) {
    runVariant("WarLongBufTwo", "the buffer form split as 615's: A = [fill U high; barrier; the five reads of X, the judged one last], B = [copy U high -> R2; barrier; copy U low -> X]", warLong(false, true, &kWarBar),
               E::Wrong, E::Right);  // low on both
}
TEST(VkCopyOrder, WarLongBufTwoNoBarrier) {
    runVariant("WarLongBufTwoNoBarrier", "control: WarLongBufTwo with no barrier (a designed hazard)", warLong(false, true, nullptr), E::Unknown, E::Unknown);
}

// The TwoImageCopies confound: those rows differ from the base also in B's barrier, COPY alone, not COPY|CLEAR. The same
// rows with COPY|CLEAR, and the base with COPY alone, otherwise identical.
TEST(VkCopyOrder, TwoImageCopiesCopyClear) {
    runVariant("TwoImageCopiesCopyClear", "TwoImageCopies with B's barrier COPY|CLEAR (the base's) instead of COPY alone", twoImageCopies(true, true, kLayerBar), E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, TwoImageCopiesSourceOnlyCopyClear) {
    runVariant("TwoImageCopiesSourceOnlyCopyClear", "TwoImageCopiesSourceOnly with B's barrier COPY|CLEAR", twoImageCopies(true, false, kLayerBar), E::Wrong, E::Right);  // 570: low
}
TEST(VkCopyOrder, TwoImageCopiesToImageOnlyCopyClear) {
    runVariant("TwoImageCopiesToImageOnlyCopyClear", "TwoImageCopiesToImageOnly with B's barrier COPY|CLEAR", twoImageCopies(false, true, kLayerBar), E::Right, E::Right);  // 570: low
}
TEST(VkCopyOrder, BaseBarrierCopyOnly) {
    Plan p = base();
    p.cbs[kB][1] = barrier(kCopyOnlyBar);
    runVariant("BaseBarrierCopyOnly", "the base with B's barrier COPY alone (COPY, TRANSFER_WRITE -> COPY, TRANSFER_READ) instead of COPY|CLEAR", p, E::Wrong, E::Wrong);  // 570: low
}

}  // namespace
}  // namespace palladion::gpu::battery::vk_copy_order
