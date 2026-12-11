// The Vulkan 1.4 backend of palladion/gpu/gpu.h: device creation, memory, the global table, submission and completion
// (src/vulkan/vk.h says how Vulkan meets the interface; record_vk.cpp records).
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "vk.h"

namespace palladion::gpu::vk {

VkPipelineStageFlags2 vkStages(uint32_t s) {
    VkPipelineStageFlags2 v = 0;
    if (s & kStageCompute) v |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    if (s & kStageVertex) v |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    if (s & kStageFragment) v |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    if (s & kStageColorTarget) v |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (s & kStageDepthTarget) v |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    if (s & kStageCopy) v |= VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;  // copies and fills
    if (s & kStageIndirect) v |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
    if (s & detail::kUseHost) v |= VK_PIPELINE_STAGE_2_HOST_BIT;
    return v;
}

VkAccessFlags2 vkAccess(uint32_t a) {
    using namespace detail;
    VkAccessFlags2 v = 0;
    if (a & kAccShaderRead)
        v |= VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT;
    if (a & kAccShaderWrite) v |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    if (a & kAccColorRead) v |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    if (a & kAccColorWrite) v |= VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    if (a & kAccDepthRead) v |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    if (a & kAccDepthWrite) v |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if (a & kAccCopyRead) v |= VK_ACCESS_2_TRANSFER_READ_BIT;
    if (a & kAccCopyWrite) v |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
    if (a & kAccIndirect) v |= VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
    if (a & kAccHostRead) v |= VK_ACCESS_2_HOST_READ_BIT;
    return v;
}

namespace {

[[noreturn]] void vkAbort(const char* what, VkResult r) {
    std::fprintf(stderr, "[gpu][vulkan] %s failed: %d\n", what, int(r));
    std::abort();
}
#define VKC(call)                                   \
    do {                                            \
        const VkResult r_ = (call);                 \
        if (r_ != VK_SUCCESS) vkAbort(#call, r_);   \
    } while (0)

// The watchdog's abort: a diagnostic that cannot block on a full pipe (stderr made non-blocking), then abort().
[[noreturn]] void stallAbort(const char* format, ...) __attribute__((format(printf, 1, 2)));
void stallAbort(const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    const int flags = fcntl(2, F_GETFL);
    if (flags >= 0 && fcntl(2, F_SETFL, flags | O_NONBLOCK) == 0 && n > 0)
        (void)!write(2, text, std::min(size_t(n), sizeof text - 1));
    std::abort();
}

// An instance without layers, created by the process's first device and never destroyed, so the loader keeps the drivers
// loaded between devices (cpp/rhi's rhi.h, createDevice: reloading NVIDIA's costs static TLS glibc never returns; the
// 27th device of a process failed without it on driver 615.71). A deliberate leak, held here so leak checkers see it.
VkInstance gDriverPin = VK_NULL_HANDLE;
void pinDrivers(VkInstanceCreateFlags flags, const std::vector<const char*>& portability) {
    static std::mutex m;
    std::lock_guard lock(m);
    if (gDriverPin) return;
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "palladion-gpulayer";
    app.apiVersion = VK_API_VERSION_1_4;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.flags = flags;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = uint32_t(portability.size());
    ici.ppEnabledExtensionNames = portability.data();
    VkInstance pin = VK_NULL_HANDLE;
    if (vkCreateInstance(&ici, nullptr, &pin) == VK_SUCCESS) gDriverPin = pin;
}

VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT type,
                                         const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    auto* self = static_cast<Dev*>(user);
    // Every error, and every warning of the validation layer, is an error of the run (synchronisation hazards are
    // errors); the loader's general warnings are printed only.
    const bool counted = (sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) ||
                         ((sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) &&
                          (type & VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT));
    if (counted)
        self->report("vulkan validation: %s", data->pMessage);
    else
        std::fprintf(stderr, "[gpu][vulkan] %s\n", data->pMessage);
    return VK_FALSE;
}

std::string bytes(uint64_t b) {
    char s[64];
    if (b >= (1ull << 30))
        std::snprintf(s, sizeof s, "%.2f GiB", double(b) / double(1ull << 30));
    else
        std::snprintf(s, sizeof s, "%.1f MiB", double(b) / double(1ull << 20));
    return s;
}

std::string memFlags(VkMemoryPropertyFlags f) {
    std::string s;
    auto add = [&](VkMemoryPropertyFlags bit, const char* n) {
        if (f & bit) s += (s.empty() ? "" : "|") + std::string(n);
    };
    add(VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, "DEVICE_LOCAL");
    add(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, "HOST_VISIBLE");
    add(VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, "HOST_COHERENT");
    add(VK_MEMORY_PROPERTY_HOST_CACHED_BIT, "HOST_CACHED");
    add(VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT, "LAZY");
    add(VK_MEMORY_PROPERTY_PROTECTED_BIT, "PROTECTED");
    return s.empty() ? "0" : s;
}

const char* memoryName(Memory m) {
    switch (m) {
        case Memory::Resident: return "resident";
        case Memory::Stream: return "stream";
        case Memory::Scratch: return "scratch";
        case Memory::Readback: return "readback";
    }
    return "?";
}

VkFormat toVk(Format f) {
    switch (f) {
        case Format::R8Unorm: return VK_FORMAT_R8_UNORM;
        case Format::RG8Unorm: return VK_FORMAT_R8G8_UNORM;
        case Format::RGBA8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
        case Format::BGRA8Unorm: return VK_FORMAT_B8G8R8A8_UNORM;
        case Format::R16Float: return VK_FORMAT_R16_SFLOAT;
        case Format::RG16Float: return VK_FORMAT_R16G16_SFLOAT;
        case Format::RGBA16Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case Format::R32Uint: return VK_FORMAT_R32_UINT;
        case Format::R32Float: return VK_FORMAT_R32_SFLOAT;
        case Format::RG32Float: return VK_FORMAT_R32G32_SFLOAT;
        case Format::RGBA32Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
        case Format::Depth32Float: return VK_FORMAT_D32_SFLOAT;
        case Format::Undefined: return VK_FORMAT_UNDEFINED;
    }
    return VK_FORMAT_UNDEFINED;
}

constexpr VkDescriptorBindingFlags kTableBindingFlags = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                                                        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                                        VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
const VkDescriptorType kMutableTypes[] = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE};

}  // namespace

void Dev::report(const char* format, ...) {
    char text[2048];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    errors.fetch_add(1);
    if (onError)
        onError(text);
    else
        std::fprintf(stderr, "[gpu][vulkan] %s\n", text);
}

void Dev::name(VkObjectType type, uint64_t handle, const char* label) {
    if (!setObjectName || !label || !*label) return;
    VkDebugUtilsObjectNameInfoEXT ni{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT};
    ni.objectType = type;
    ni.objectHandle = handle;
    ni.pObjectName = label;
    setObjectName(dev, &ni);
}

// ---------------------------------------------------------------------------------------------------------------------
// Device creation
// ---------------------------------------------------------------------------------------------------------------------

bool Dev::init(const DeviceOptions& opt) {
    onError = opt.onError;
    mode = opt.sync;
    uint32_t n = 0;
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> layers(n);
    vkEnumerateInstanceLayerProperties(&n, layers.data());
    bool haveValidation = false;
    for (auto& l : layers) haveValidation |= std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> iexts(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, iexts.data());
    auto hasInstanceExt = [&](const char* e) {
        for (auto& x : iexts)
            if (std::strcmp(x.extensionName, e) == 0) return true;
        return false;
    };
    validation = opt.validation && haveValidation;
    if (opt.validation && !haveValidation)
        report("validation requested, but VK_LAYER_KHRONOS_validation is not found");
    std::vector<const char*> ilayers, iext;
    bool layerSettings = false;
    if (validation) {
        ilayers.push_back("VK_LAYER_KHRONOS_validation");
        vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &n, nullptr);
        std::vector<VkExtensionProperties> lexts(n);
        vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &n, lexts.data());
        for (auto& x : lexts)
            if (std::strcmp(x.extensionName, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME) == 0) layerSettings = true;
        if (layerSettings) iext.push_back(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);
    }
    const bool debugUtils = hasInstanceExt(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (debugUtils) iext.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    VkInstanceCreateFlags iflags = 0;
    std::vector<const char*> portability;
    if (hasInstanceExt(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        iext.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        portability.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        iflags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    pinDrivers(iflags, portability);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "palladion-gpulayer";
    app.apiVersion = VK_API_VERSION_1_4;
    // Synchronisation validation, and (as production rules) its shader-access heuristic, which takes a descriptor's
    // whole range as accessed by every shader that uses it; the per-message-id report limit off, so no hazard is lost.
    // PGL_VK_GPUAV=1 (tests: vk_validation_test.cpp) runs GPU-assisted validation instead, with its buffer device
    // address checking: an access through a pointer outside every live buffer is reported.
    const bool gpuav = std::getenv("PGL_VK_GPUAV") && std::strcmp(std::getenv("PGL_VK_GPUAV"), "1") == 0;
    VkValidationFeatureEnableEXT enables[] = {gpuav ? VK_VALIDATION_FEATURE_ENABLE_GPU_ASSISTED_EXT
                                                    : VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
    VkValidationFeaturesEXT vf{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
    vf.enabledValidationFeatureCount = 1;
    vf.pEnabledValidationFeatures = enables;
    const VkBool32 on = VK_TRUE, off = VK_FALSE;
    const bool heuristic = !std::getenv("PGL_VK_SYNCVAL_NO_HEURISTIC");
    const VkLayerSettingEXT settings[] = {
        {"VK_LAYER_KHRONOS_validation", "syncval_shader_accesses_heuristic", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1,
         heuristic ? &on : &off},
        {"VK_LAYER_KHRONOS_validation", "enable_message_limit", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &off},
        {"VK_LAYER_KHRONOS_validation", "gpuav_buffer_address_oob", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on}};
    VkLayerSettingsCreateInfoEXT ls{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT};
    ls.settingCount = gpuav ? 3 : 2;
    ls.pSettings = settings;
    VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
    mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
    mi.pfnUserCallback = onMessage;
    mi.pUserData = this;
    const void* chain = debugUtils ? &mi : nullptr;
    if (validation) {
        if (layerSettings) {
            ls.pNext = chain;
            chain = &ls;
        }
        vf.pNext = chain;
        chain = &vf;
    }
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pNext = chain;
    ici.flags = iflags;
    ici.pApplicationInfo = &app;
    ici.enabledLayerCount = uint32_t(ilayers.size());
    ici.ppEnabledLayerNames = ilayers.data();
    ici.enabledExtensionCount = uint32_t(iext.size());
    ici.ppEnabledExtensionNames = iext.data();
    if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) {
        std::fprintf(stderr, "[gpu][vulkan] no Vulkan instance\n");
        return false;
    }
    if (debugUtils) {
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
        if (create) create(instance, &mi, nullptr, &messenger);
        if (validation)
            setObjectName = reinterpret_cast<PFN_vkSetDebugUtilsObjectNameEXT>(
                vkGetInstanceProcAddr(instance, "vkSetDebugUtilsObjectNameEXT"));
    }

    // The physical device: discrete first, Vulkan 1.3 at least, matching DeviceOptions::adapter.
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    vkEnumeratePhysicalDevices(instance, &n, devices.data());
    int best = -1, bestScore = -1;
    for (size_t i = 0; i < devices.size(); ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devices[i], &p);
        int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                    : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                                                                            : 1;
        if (p.apiVersion < VK_API_VERSION_1_3) score = -1;
        if (opt.adapter && *opt.adapter && !std::strstr(p.deviceName, opt.adapter)) score = -1;
        if (score > bestScore) bestScore = score, best = int(i);
    }
    if (best < 0) {
        std::fprintf(stderr, "[gpu][vulkan] no Vulkan 1.3 device%s%s\n", opt.adapter && *opt.adapter ? " matching " : "",
                     opt.adapter ? opt.adapter : "");
        return false;
    }
    phys = devices[size_t(best)];

    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> dexts(n);
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, dexts.data());
    auto extVersion = [&](const char* e) -> uint32_t {
        for (auto& x : dexts)
            if (std::strcmp(x.extensionName, e) == 0) return x.specVersion ? x.specVersion : 1;
        return 0;
    };
    const uint32_t mutableExt = extVersion(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME);
    const uint32_t unifiedExt = extVersion(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
    const uint32_t heapExt = extVersion(VK_EXT_DESCRIPTOR_HEAP_EXTENSION_NAME);
    const uint32_t untypedExt = extVersion(VK_KHR_SHADER_UNTYPED_POINTERS_EXTENSION_NAME);
    const bool portabilitySubset = extVersion("VK_KHR_portability_subset") != 0;

    // Properties.
    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceVulkan11Properties p11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceVulkan13Properties p13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES};
    VkPhysicalDeviceDescriptorHeapPropertiesEXT heapProps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 props2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props2.pNext = &driver;
    driver.pNext = &p11;
    p11.pNext = &p12;
    p12.pNext = &p13;
    if (heapExt) p13.pNext = &heapProps;
    vkGetPhysicalDeviceProperties2(phys, &props2);
    props = props2.properties;
    maxAllocation = p11.maxMemoryAllocationSize;
    maxBuffer = p13.maxBufferSize;
    vkGetPhysicalDeviceMemoryProperties(phys, &memProps);

    // Features: what the device has, then what we enable.
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT fMut{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT};
    VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR fUni{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR};
    VkPhysicalDeviceDescriptorHeapFeaturesEXT fHeap{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT};
    VkPhysicalDeviceShaderUntypedPointersFeaturesKHR fUnt{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_UNTYPED_POINTERS_FEATURES_KHR};
    f2.pNext = &f11;
    f11.pNext = &f12;
    f12.pNext = &f13;
    void** tail = &f13.pNext;
    if (mutableExt) *tail = &fMut, tail = &fMut.pNext;
    if (unifiedExt) *tail = &fUni, tail = &fUni.pNext;
    if (heapExt) *tail = &fHeap, tail = &fHeap.pNext;
    if (untypedExt) *tail = &fUnt, tail = &fUnt.pNext;
    vkGetPhysicalDeviceFeatures2(phys, &f2);

    {
        const struct {
            const char* name;
            VkBool32 have;
        } needs[] = {
            {"bufferDeviceAddress", f12.bufferDeviceAddress},
            {"timelineSemaphore", f12.timelineSemaphore},
            {"synchronization2", f13.synchronization2},
            {"dynamicRendering", f13.dynamicRendering},
            {"shaderInt64", f2.features.shaderInt64},
            {"runtimeDescriptorArray", f12.runtimeDescriptorArray},
            {"descriptorBindingPartiallyBound", f12.descriptorBindingPartiallyBound},
            {"descriptorBindingSampledImageUpdateAfterBind", f12.descriptorBindingSampledImageUpdateAfterBind},
            {"descriptorBindingStorageImageUpdateAfterBind", f12.descriptorBindingStorageImageUpdateAfterBind},
            {"descriptorBindingUpdateUnusedWhilePending", f12.descriptorBindingUpdateUnusedWhilePending},
            {"shaderStorageImageWriteWithoutFormat", f2.features.shaderStorageImageWriteWithoutFormat},
            {"shaderStorageImageReadWithoutFormat", f2.features.shaderStorageImageReadWithoutFormat},
            {"mutableDescriptorType (VK_EXT_mutable_descriptor_type)", mutableExt ? fMut.mutableDescriptorType : VK_FALSE},
        };
        bool ok = true;
        for (auto& nd : needs)
            if (!nd.have) {
                std::fprintf(stderr, "[gpu][vulkan] %s lacks required feature %s\n", props.deviceName, nd.name);
                ok = false;
            }
        if (!ok) return false;
    }
    VkPhysicalDeviceFeatures2 e2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceVulkan11Features e11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features e12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features e13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT eMut{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT};
    VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR eUni{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR};
    e2.pNext = &e11;
    e11.pNext = &e12;
    e12.pNext = &e13;
    e13.pNext = &eMut;
    auto& F = f2.features;
    auto& E = e2.features;
    E.shaderInt64 = VK_TRUE;
    E.shaderInt16 = F.shaderInt16;
    E.shaderStorageImageWriteWithoutFormat = E.shaderStorageImageReadWithoutFormat = VK_TRUE;
    E.fragmentStoresAndAtomics = F.fragmentStoresAndAtomics;
    E.vertexPipelineStoresAndAtomics = F.vertexPipelineStoresAndAtomics;
    E.independentBlend = F.independentBlend;
    E.sampleRateShading = F.sampleRateShading;
    E.shaderSampledImageArrayDynamicIndexing = F.shaderSampledImageArrayDynamicIndexing;
    E.shaderStorageImageArrayDynamicIndexing = F.shaderStorageImageArrayDynamicIndexing;
    E.shaderStorageBufferArrayDynamicIndexing = F.shaderStorageBufferArrayDynamicIndexing;
    e11.shaderDrawParameters = f11.shaderDrawParameters;
    e11.storageBuffer16BitAccess = f11.storageBuffer16BitAccess;
    e12.bufferDeviceAddress = e12.timelineSemaphore = VK_TRUE;
    e12.hostQueryReset = f12.hostQueryReset;
    e12.descriptorIndexing = f12.descriptorIndexing;
    e12.runtimeDescriptorArray = e12.descriptorBindingPartiallyBound = VK_TRUE;
    e12.descriptorBindingSampledImageUpdateAfterBind = e12.descriptorBindingStorageImageUpdateAfterBind = VK_TRUE;
    e12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    e12.shaderSampledImageArrayNonUniformIndexing = f12.shaderSampledImageArrayNonUniformIndexing;
    e12.shaderStorageImageArrayNonUniformIndexing = f12.shaderStorageImageArrayNonUniformIndexing;
    e12.scalarBlockLayout = f12.scalarBlockLayout;
    e12.storageBuffer8BitAccess = f12.storageBuffer8BitAccess;
    e12.shaderInt8 = f12.shaderInt8;
    e12.shaderFloat16 = f12.shaderFloat16;
    e12.vulkanMemoryModel = f12.vulkanMemoryModel;
    e12.vulkanMemoryModelDeviceScope = f12.vulkanMemoryModelDeviceScope;
    e13.synchronization2 = e13.dynamicRendering = VK_TRUE;
    e13.maintenance4 = f13.maintenance4;
    e13.subgroupSizeControl = f13.subgroupSizeControl;
    e13.computeFullSubgroups = f13.computeFullSubgroups;
    eMut.mutableDescriptorType = VK_TRUE;
    std::vector<const char*> dext = {VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME};
    if (portabilitySubset) dext.push_back("VK_KHR_portability_subset");
    caps_.unifiedImageLayouts = unifiedExt && fUni.unifiedImageLayouts;
    if (caps_.unifiedImageLayouts) {
        dext.push_back(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
        eUni.unifiedImageLayouts = VK_TRUE;
        eMut.pNext = &eUni;
    }

    // Queue: one family that graphics and compute share (one queue: gpu.h).
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, nullptr);
    std::vector<VkQueueFamilyProperties> qf(n);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, qf.data());
    family = n;
    for (uint32_t i = 0; i < n; ++i)
        if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) {
            family = i;
            break;
        }
    if (family == n) {
        std::fprintf(stderr, "[gpu][vulkan] no graphics and compute queue on %s\n", props.deviceName);
        return false;
    }
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &e2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = uint32_t(dext.size());
    dci.ppEnabledExtensionNames = dext.data();
    if (const VkResult r = vkCreateDevice(phys, &dci, nullptr, &dev); r != VK_SUCCESS) {
        std::fprintf(stderr, "[gpu][vulkan] vkCreateDevice failed on %s: %d\n", props.deviceName, int(r));
        return false;
    }
    vkGetDeviceQueue(dev, family, 0, &queue);
    VkSemaphoreTypeCreateInfo sti{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    sti.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    sci.pNext = &sti;
    VKC(vkCreateSemaphore(dev, &sci, nullptr, &timeline));
    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpi.queueFamilyIndex = family;
    VKC(vkCreateCommandPool(dev, &cpi, nullptr, &auxPool));

    // Timestamps: two per submission (the head and the tail), so gpuTime brackets every command of it. KosmicKrisp's do
    // not bracket the work between them (cpp/rhi measured 0.07 ms for 100 ms of work): published as none.
    caps_.timestamps = props.limits.timestampComputeAndGraphics && qf[family].timestampValidBits > 0 &&
                       driver.driverID != VK_DRIVER_ID_MESA_KOSMICKRISP;
    tsPeriod = props.limits.timestampPeriod;
    tsMask = qf[family].timestampValidBits >= 64 ? ~0ull : (1ull << qf[family].timestampValidBits) - 1;
    if (caps_.timestamps) {
        VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qpi.queryCount = 2 * kTimedSlots;
        VKC(vkCreateQueryPool(dev, &qpi, nullptr, &queryPool));
        timed.resize(kTimedSlots);
    }

    if (opt.pipelineCache && *opt.pipelineCache) {
        char uuid[2 * VK_UUID_SIZE + 1];
        for (uint32_t i = 0; i < VK_UUID_SIZE; ++i) std::snprintf(uuid + 2 * i, 3, "%02x", props.pipelineCacheUUID[i]);
        char nm[96];
        std::snprintf(nm, sizeof nm, "/pgl-vulkan-%04x-%04x-%s.bin", props.vendorID, props.deviceID, uuid);
        cachePath = std::string(opt.pipelineCache) + nm;
        std::vector<char> data;
        if (std::ifstream in{cachePath, std::ios::binary}) data.assign(std::istreambuf_iterator<char>(in), {});
        VkPipelineCacheCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        pci.initialDataSize = data.size();
        pci.pInitialData = data.empty() ? nullptr : data.data();
        if (vkCreatePipelineCache(dev, &pci, nullptr, &pipelineCache) != VK_SUCCESS) {
            pci.initialDataSize = 0;
            pci.pInitialData = nullptr;
            VKC(vkCreatePipelineCache(dev, &pci, nullptr, &pipelineCache));
        }
    }

    // Caps.
    caps_.backend = Backend::Vulkan;
    caps_.adapter = props.deviceName;
    char version[64];
    const uint32_t dv = props.driverVersion;
    if (props.vendorID == 0x10de)  // NVIDIA packs 10.8.8.6
        std::snprintf(version, sizeof version, "%u.%u.%u", dv >> 22, (dv >> 14) & 0xff, (dv >> 6) & 0xff);
    else
        std::snprintf(version, sizeof version, "%u.%u.%u", VK_API_VERSION_MAJOR(dv), VK_API_VERSION_MINOR(dv),
                      VK_API_VERSION_PATCH(dv));
    char api[32];
    std::snprintf(api, sizeof api, "%u.%u.%u", VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion),
                  VK_API_VERSION_PATCH(props.apiVersion));
    caps_.driverVersion = std::string(driver.driverName) + " " + version + " (" + driver.driverInfo + "; Vulkan " + api + ")";
    caps_.validation = validation;
    const VkPhysicalDeviceLimits& L = props.limits;
    caps_.sampleCounts = (L.framebufferColorSampleCounts & L.framebufferDepthSampleCounts & L.sampledImageColorSampleCounts &
                          L.sampledImageDepthSampleCounts) &
                         (1u | 2u | 4u | 8u);
    caps_.subgroupSize = p11.subgroupSize;
    caps_.maxPushBytes = kMaxPushBytes;
    caps_.descriptorHeap = false;
    if (!selectMemory()) return false;
    if (!createTable()) return false;

    auto yes = [](bool b) { return std::string(b ? "yes" : "no"); };
    manifest("api", api);
    manifest("driver", caps_.driverVersion);
    manifest("carrier", "descriptor indexing: set 0, samplers at binding 0, a mutable {sampled, storage} image binding 2");
    manifest("table.images", std::to_string(imageSlots));
    manifest("table.samplers", std::to_string(samplerSlots));
    manifest("VK_EXT_mutable_descriptor_type", mutableExt ? "rev " + std::to_string(mutableExt) : "absent");
    manifest("VK_KHR_unified_image_layouts", unifiedExt ? "rev " + std::to_string(unifiedExt) +
                                                              ", unifiedImageLayouts " + yes(fUni.unifiedImageLayouts)
                                                        : "absent");
    manifest("VK_KHR_shader_untyped_pointers", untypedExt ? "rev " + std::to_string(untypedExt) +
                                                                ", shaderUntypedPointers " + yes(fUnt.shaderUntypedPointers)
                                                          : "absent");
    if (heapExt) {
        char h[512];
        std::snprintf(h, sizeof h,
                      "rev %u, descriptorHeap %s, sizes: sampler %" PRIu64 " image %" PRIu64 " buffer %" PRIu64
                      ", maxPushDataSize %" PRIu64 ", heaps max sampler %" PRIu64 " resource %" PRIu64
                      ", reserved sampler %" PRIu64 " (%" PRIu64 " with embedded) resource %" PRIu64,
                      heapExt, fHeap.descriptorHeap ? "yes" : "no", uint64_t(heapProps.samplerDescriptorSize),
                      uint64_t(heapProps.imageDescriptorSize), uint64_t(heapProps.bufferDescriptorSize),
                      uint64_t(heapProps.maxPushDataSize), uint64_t(heapProps.maxSamplerHeapSize),
                      uint64_t(heapProps.maxResourceHeapSize), uint64_t(heapProps.minSamplerHeapReservedRange),
                      uint64_t(heapProps.minSamplerHeapReservedRangeWithEmbedded),
                      uint64_t(heapProps.minResourceHeapReservedRange));
        manifest("VK_EXT_descriptor_heap", h);
    } else {
        manifest("VK_EXT_descriptor_heap", "absent");
    }
    if (opt.descriptorHeap)
        manifest("descriptorHeap.requested", heapExt ? "not built in this backend yet: descriptor indexing carries the table"
                                                     : "the device lacks it: descriptor indexing carries the table");
    manifest("bufferDeviceAddress", yes(f12.bufferDeviceAddress));
    manifest("maxPushConstantsSize", std::to_string(L.maxPushConstantsSize));
    manifest("subgroup.size", std::to_string(p11.subgroupSize) + " (" + std::to_string(p13.minSubgroupSize) + "-" +
                                  std::to_string(p13.maxSubgroupSize) + ")");
    char ts[96];
    std::snprintf(ts, sizeof ts, "%s, period %.4f ns, %u valid bits", caps_.timestamps ? "yes" : "no", double(tsPeriod),
                  qf[family].timestampValidBits);
    manifest("timestamps", ts);
    manifest("minUniformBufferOffsetAlignment", std::to_string(L.minUniformBufferOffsetAlignment));
    manifest("minStorageBufferOffsetAlignment", std::to_string(L.minStorageBufferOffsetAlignment));
    manifest("maxMemoryAllocationSize", bytes(maxAllocation));
    manifest("maxBufferSize", bytes(maxBuffer));
    manifest("maxStorageBufferRange", std::to_string(L.maxStorageBufferRange));
    manifest("samples", std::to_string(caps_.sampleCounts));

    notifier = std::thread([this] { notifyLoop(); });
    return true;
}

// The memory type each class uses (vk.h): truthful Caps::deviceLocalMapped and deviceLocalMappedBytes.
bool Dev::selectMemory() {
    auto find = [&](VkMemoryPropertyFlags need, VkMemoryPropertyFlags avoid) -> int {
        for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
            const VkMemoryPropertyFlags f = memProps.memoryTypes[i].propertyFlags;
            if ((f & need) == need && !(f & avoid)) return int(i);
        }
        return -1;
    };
    constexpr VkMemoryPropertyFlags DL = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                    HC = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, CA = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    VkDeviceSize largestLocal = 0;
    for (uint32_t i = 0; i < memProps.memoryHeapCount; ++i)
        if (memProps.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            largestLocal = std::max(largestLocal, memProps.memoryHeaps[i].size);
    // A device-local, host-visible type: a resizable BAR (or unified memory) when its heap is the whole device-local
    // memory; NVIDIA without a resizable BAR exposes a 256 MiB window instead.
    const int bar = find(DL | HV | HC, 0);
    const VkDeviceSize barHeap = bar >= 0 ? memProps.memoryHeaps[memProps.memoryTypes[bar].heapIndex].size : 0;
    caps_.deviceLocalMappedBytes = barHeap;
    caps_.deviceLocalMapped = bar >= 0 && barHeap >= largestLocal;

    int scratch = find(DL, HV);
    if (scratch < 0) scratch = find(DL, 0);
    if (scratch < 0) scratch = find(0, 0);
    int host = find(HV | HC, DL | CA);  // system memory, write-combined
    if (host < 0) host = find(HV | HC, DL);
    if (host < 0) host = find(HV | HC, 0);
    int readback = find(HV | HC | CA, DL);
    if (readback < 0) readback = find(HV | HC | CA, 0);
    if (readback < 0) readback = find(HV | HC, 0);
    if (scratch < 0 || host < 0 || readback < 0) {
        std::fprintf(stderr, "[gpu][vulkan] %s lacks a memory type the layer needs\n", props.deviceName);
        return false;
    }
    const char* env = std::getenv("PGL_VK_STREAM");
    bool streamBar = caps_.deviceLocalMapped;
    std::string streamWhy = caps_.deviceLocalMapped ? "default: the device maps its device-local memory"
                                                    : "default: no device-local memory the device maps whole";
    if (env && std::strcmp(env, "bar") == 0) {
        if (bar >= 0) {
            streamBar = true;
            streamWhy = "PGL_VK_STREAM=bar";
        } else {
            std::fprintf(stderr, "[gpu][vulkan] PGL_VK_STREAM=bar: %s has no device-local host-visible memory; Stream "
                                 "stays in host memory\n", props.deviceName);
            streamWhy = "PGL_VK_STREAM=bar refused: no device-local host-visible type";
        }
    } else if (env && std::strcmp(env, "host") == 0) {
        streamBar = false;
        streamWhy = "PGL_VK_STREAM=host";
    } else if (env && *env) {
        std::fprintf(stderr, "[gpu][vulkan] PGL_VK_STREAM=%s is neither bar nor host: ignored\n", env);
    }
    placement[size_t(Memory::Scratch)] = {uint32_t(scratch), false};
    placement[size_t(Memory::Resident)] = caps_.deviceLocalMapped ? Placement{uint32_t(bar), true}
                                                                  : Placement{uint32_t(scratch), false};
    placement[size_t(Memory::Stream)] = {uint32_t(streamBar ? bar : host), true};
    placement[size_t(Memory::Readback)] = {uint32_t(readback), true};

    for (uint32_t i = 0; i < memProps.memoryHeapCount; ++i) {
        const VkMemoryHeap& h = memProps.memoryHeaps[i];
        manifest(("memory.heap" + std::to_string(i)).c_str(),
                 bytes(h.size) + ((h.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) ? " DEVICE_LOCAL" : ""));
    }
    for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i) {
        const VkMemoryType& t = memProps.memoryTypes[i];
        manifest(("memory.type" + std::to_string(i)).c_str(),
                 "heap " + std::to_string(t.heapIndex) + " " + memFlags(t.propertyFlags));
    }
    manifest("deviceLocalMapped", std::string(caps_.deviceLocalMapped ? "yes" : "no") + " (" +
                                      (bar >= 0 ? "type " + std::to_string(bar) + ", heap " + bytes(barHeap) : "none") +
                                      "; largest device-local heap " + bytes(largestLocal) + ")");
    for (Memory m : {Memory::Resident, Memory::Stream, Memory::Scratch, Memory::Readback}) {
        const Placement& p = placement[size_t(m)];
        manifest((std::string("memory.") + memoryName(m)).c_str(),
                 "type " + std::to_string(p.type) + " " + memFlags(memProps.memoryTypes[p.type].propertyFlags) +
                     (p.mapped ? ", mapped" : "") + (m == Memory::Stream ? " (" + streamWhy + ")" : ""));
    }
    return true;
}

// The global table (vk.h): set 0 as Slang's DescriptorHandle reads it.
bool Dev::createTable() {
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceProperties2 pp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    pp.pNext = &p12;
    vkGetPhysicalDeviceProperties2(phys, &pp);
    imageSlots = std::min<uint32_t>({65536u, p12.maxDescriptorSetUpdateAfterBindSampledImages,
                                     p12.maxDescriptorSetUpdateAfterBindStorageImages,
                                     p12.maxPerStageDescriptorUpdateAfterBindSampledImages,
                                     p12.maxPerStageDescriptorUpdateAfterBindStorageImages,
                                     p12.maxPerStageUpdateAfterBindResources / 2});
    samplerSlots = std::min<uint32_t>({4096u, p12.maxDescriptorSetUpdateAfterBindSamplers,
                                       p12.maxPerStageDescriptorUpdateAfterBindSamplers,
                                       props.limits.maxSamplerAllocationCount});
    const VkMutableDescriptorTypeListEXT lists[2] = {{0, nullptr}, {2, kMutableTypes}};
    VkMutableDescriptorTypeCreateInfoEXT mut{VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT};
    mut.mutableDescriptorTypeListCount = 2;
    mut.pMutableDescriptorTypeLists = lists;
    const VkDescriptorBindingFlags flags[2] = {kTableBindingFlags, kTableBindingFlags};
    VkDescriptorSetLayoutBindingFlagsCreateInfo bf{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    bf.pNext = &mut;
    bf.bindingCount = 2;
    bf.pBindingFlags = flags;
    VkDescriptorSetLayoutBinding b[2] = {};
    b[0].binding = 0;
    b[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    b[0].stageFlags = VK_SHADER_STAGE_ALL;
    b[1].binding = 2;
    b[1].descriptorType = VK_DESCRIPTOR_TYPE_MUTABLE_EXT;
    b[1].stageFlags = VK_SHADER_STAGE_ALL;
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.pNext = &bf;
    lci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    lci.bindingCount = 2;
    lci.pBindings = b;
    for (;;) {
        b[0].descriptorCount = samplerSlots;
        b[1].descriptorCount = imageSlots;
        VkDescriptorSetLayoutSupport support{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_SUPPORT};
        vkGetDescriptorSetLayoutSupport(dev, &lci, &support);
        if (support.supported) break;
        if (imageSlots <= 1024) {
            std::fprintf(stderr, "[gpu][vulkan] %s refuses the global table (%u images, %u samplers)\n", props.deviceName,
                         imageSlots, samplerSlots);
            return false;
        }
        imageSlots /= 2;
        samplerSlots = std::max(256u, samplerSlots / 2);
    }
    VKC(vkCreateDescriptorSetLayout(dev, &lci, nullptr, &tableLayout));
    const VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_SAMPLER, samplerSlots},
                                           {VK_DESCRIPTOR_TYPE_MUTABLE_EXT, imageSlots}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.pNext = &mut;  // the pool's size i takes list i: none for the samplers, {sampled, storage} for the images
    dpi.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    dpi.maxSets = 1;
    dpi.poolSizeCount = 2;
    dpi.pPoolSizes = sizes;
    VKC(vkCreateDescriptorPool(dev, &dpi, nullptr, &tablePool));
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = tablePool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &tableLayout;
    VKC(vkAllocateDescriptorSets(dev, &ai, &tableSet));
    const VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, kMaxPushBytes};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &tableLayout;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &range;
    VKC(vkCreatePipelineLayout(dev, &pli, nullptr, &pipeLayout));
    return true;
}

uint32_t Dev::takeSlot(bool image) {
    std::lock_guard lock(tableMutex);
    std::vector<uint32_t>& free = image ? freeImages : freeSamplers;
    if (!free.empty()) {
        const uint32_t s = free.back();
        free.pop_back();
        return s;
    }
    uint32_t& next = image ? nextImage : nextSampler;
    if (next >= (image ? imageSlots : samplerSlots)) return 0;
    return next++;
}

void Dev::releaseSlot(bool image, uint32_t slot) {
    if (!slot) return;
    std::lock_guard lock(tableMutex);
    (image ? freeImages : freeSamplers).push_back(slot);
}

void Dev::writeImage(uint32_t slot, VkImageView view, VkDescriptorType type) {
    VkDescriptorImageInfo ii{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = tableSet;
    w.dstBinding = 2;
    w.dstArrayElement = slot;
    w.descriptorCount = 1;
    w.descriptorType = type;
    w.pImageInfo = &ii;
    std::lock_guard lock(tableMutex);  // updates of one set are externally synchronised
    vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
}

Dev::~Dev() {
    if (dev) vkDeviceWaitIdle(dev);
    {
        std::lock_guard lock(notifyMutex);
        stopping = true;
    }
    notifyCv.notify_all();
    if (notifier.joinable()) notifier.join();
    if (dev) {
        refresh();
        collect();
        std::deque<Garbage> rest;
        {
            std::lock_guard lock(garbageMutex);
            rest.swap(garbage);
        }
        for (auto& g : rest) g.release();
        for (VArena* a : std::vector<VArena*>(arenas.begin(), arenas.end())) release(a);
        for (VTexture* t : std::vector<VTexture*>(textures.begin(), textures.end())) release(t);
        for (VSampler* s : std::vector<VSampler*>(samplers.begin(), samplers.end())) release(s);
        for (VCompute* p : std::vector<VCompute*>(computes.begin(), computes.end())) release(p);
        for (VRender* p : std::vector<VRender*>(renders.begin(), renders.end())) release(p);
        for (VRegion* r : regions) delete r;
        regions.clear();
        if (auxPool) vkDestroyCommandPool(dev, auxPool, nullptr);
        if (queryPool) vkDestroyQueryPool(dev, queryPool, nullptr);
        if (pipeLayout) vkDestroyPipelineLayout(dev, pipeLayout, nullptr);
        if (tablePool) vkDestroyDescriptorPool(dev, tablePool, nullptr);
        if (tableLayout) vkDestroyDescriptorSetLayout(dev, tableLayout, nullptr);
        if (timeline) vkDestroySemaphore(dev, timeline, nullptr);
        if (pipelineCache) {
            size_t size = 0;
            if (!cachePath.empty() && vkGetPipelineCacheData(dev, pipelineCache, &size, nullptr) == VK_SUCCESS) {
                std::vector<char> data(size);
                if (vkGetPipelineCacheData(dev, pipelineCache, &size, data.data()) == VK_SUCCESS) {
                    // Written beside, then moved over the old file: a reader never sees half of one.
                    const std::string tmp = cachePath + "." + std::to_string(uintptr_t(this)) + ".tmp";
                    std::ofstream out(tmp, std::ios::binary);
                    out.write(data.data(), std::streamsize(size));
                    out.close();
                    if (!out || std::rename(tmp.c_str(), cachePath.c_str()) != 0) {
                        std::remove(tmp.c_str());
                        std::fprintf(stderr, "[gpu][vulkan] pipeline cache not saved: writing or replacing it failed\n");
                    }
                }
            }
            vkDestroyPipelineCache(dev, pipelineCache, nullptr);
        }
        vkDestroyDevice(dev, nullptr);
    }
    if (messenger) {
        auto destroyMessenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroyMessenger) destroyMessenger(instance, messenger, nullptr);
    }
    if (instance) vkDestroyInstance(instance, nullptr);
}

// ---------------------------------------------------------------------------------------------------------------------
// Resources
// ---------------------------------------------------------------------------------------------------------------------

void Dev::later(std::function<void()> fn, const std::atomic<uint32_t>* pins) {
    std::lock_guard lock(garbageMutex);
    SubmitSerial s;
    {
        std::lock_guard serials(serialMutex);
        s = lastSerial;
    }
    garbage.push_back({s, std::move(fn), pins});
}

Arena* Dev::createArena(const ArenaDesc& d) {
    if (d.size == 0) {
        report("createArena '%s': size 0", d.label);
        return nullptr;
    }
    if (d.size > maxBuffer) {
        report("createArena '%s': %" PRIu64 " bytes is past maxBufferSize (%" PRIu64 ")", d.label, d.size,
               uint64_t(maxBuffer));
        return nullptr;
    }
    const Placement pl = placement[size_t(d.memory)];
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = d.size;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer buffer = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateBuffer(dev, &bci, nullptr, &buffer); r != VK_SUCCESS) {
        report("createArena '%s': vkCreateBuffer failed (%d)", d.label, int(r));
        return nullptr;
    }
    VkMemoryDedicatedRequirements dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
    req.pNext = &dedicated;
    VkBufferMemoryRequirementsInfo2 ri{VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2};
    ri.buffer = buffer;
    vkGetBufferMemoryRequirements2(dev, &ri, &req);
    uint32_t type = pl.type;
    if (!(req.memoryRequirements.memoryTypeBits & (1u << type))) {
        // Another type with the same properties that the buffer accepts.
        const VkMemoryPropertyFlags want = memProps.memoryTypes[type].propertyFlags;
        type = ~0u;
        for (uint32_t i = 0; i < memProps.memoryTypeCount && type == ~0u; ++i)
            if ((req.memoryRequirements.memoryTypeBits & (1u << i)) && memProps.memoryTypes[i].propertyFlags == want) type = i;
        if (type == ~0u) {
            vkDestroyBuffer(dev, buffer, nullptr);
            report("createArena '%s': no memory type of its class accepts the buffer", d.label);
            return nullptr;
        }
    }
    // PGL_VK_GUARD=<bytes> (tests only): each arena's memory runs that far past its buffer, so an access just past an
    // arena's end lands in memory that is mapped on the GPU but inside no buffer (what GPU-assisted validation checks
    // addresses against), instead of in another allocation or an unmapped page.
    const char* guardEnv = std::getenv("PGL_VK_GUARD");
    const VkDeviceSize guard =
        guardEnv && !dedicated.requiresDedicatedAllocation ? VkDeviceSize(std::strtoull(guardEnv, nullptr, 10)) : 0;
    const VkDeviceSize size = req.memoryRequirements.size + guard;
    if (size > maxAllocation || size > memProps.memoryHeaps[memProps.memoryTypes[type].heapIndex].size) {
        vkDestroyBuffer(dev, buffer, nullptr);
        report("createArena '%s': %" PRIu64 " bytes of %s memory is past what the device can allocate", d.label,
               uint64_t(size), memoryName(d.memory));
        return nullptr;
    }
    VkMemoryAllocateFlagsInfo fi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryDedicatedAllocateInfo di{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    di.buffer = buffer;
    if ((dedicated.prefersDedicatedAllocation && !guard) || dedicated.requiresDedicatedAllocation) fi.pNext = &di;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.pNext = &fi;
    mai.allocationSize = size;
    mai.memoryTypeIndex = type;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    if (const VkResult r = vkAllocateMemory(dev, &mai, nullptr, &memory); r != VK_SUCCESS) {
        vkDestroyBuffer(dev, buffer, nullptr);
        report("createArena '%s': vkAllocateMemory of %" PRIu64 " bytes (%s) failed (%d)", d.label, uint64_t(size),
               memoryName(d.memory), int(r));
        return nullptr;
    }
    VKC(vkBindBufferMemory(dev, buffer, memory, 0));
    auto* a = new VArena;
    a->desc = d;
    a->buffer = buffer;
    a->memory = memory;
    a->memoryType = type;
    if (pl.mapped) {
        void* p = nullptr;
        if (const VkResult r = vkMapMemory(dev, memory, 0, VK_WHOLE_SIZE, 0, &p); r != VK_SUCCESS) {
            vkDestroyBuffer(dev, buffer, nullptr);
            vkFreeMemory(dev, memory, nullptr);
            delete a;
            report("createArena '%s': vkMapMemory failed (%d)", d.label, int(r));
            return nullptr;
        }
        a->cpu = static_cast<uint8_t*>(p);
    }
    VkBufferDeviceAddressInfo bai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    bai.buffer = buffer;
    a->gpu = vkGetBufferDeviceAddress(dev, &bai);
    name(VK_OBJECT_TYPE_BUFFER, uint64_t(buffer), d.label);
    std::lock_guard lock(liveMutex);
    arenas.insert(a);
    return a;
}

void Dev::release(VArena* a) {
    vkDestroyBuffer(dev, a->buffer, nullptr);
    vkFreeMemory(dev, a->memory, nullptr);
    {
        std::lock_guard lock(liveMutex);
        arenas.erase(a);
    }
    delete a;
}

void Dev::destroy(Arena* a) {
    if (!a) return;
    auto* x = static_cast<VArena*>(a);
    later([this, x] { release(x); });
}

Region* Dev::createRegion(Arena* a, uint64_t offset, uint64_t size, const char* label) {
    if (!a || size == 0 || offset + size > a->desc.size || offset + size < offset) {
        report("createRegion '%s': [%" PRIu64 ", +%" PRIu64 ") is not inside arena '%s'", label ? label : "", offset, size,
               a ? a->desc.label : "(null)");
        return nullptr;
    }
    auto* r = new VRegion;
    r->arena = a;
    r->offset = offset;
    r->size = size;
    r->label = label ? label : "";
    r->sync.label = r->label;
    r->readback = a->desc.memory == Memory::Readback;
    std::lock_guard lock(liveMutex);
    regions.insert(r);
    return r;
}

void Dev::destroy(Region* r) {
    if (!r) return;
    auto* x = static_cast<VRegion*>(r);
    later(
        [this, x] {
            {
                std::lock_guard lock(liveMutex);
                regions.erase(x);
            }
            delete x;
        },
        &x->sync.pins);
}

Texture* Dev::createTexture(const TextureDesc& d) {
    const VkFormat format = toVk(d.format);
    if (format == VK_FORMAT_UNDEFINED || d.width == 0 || d.height == 0 || d.usage == 0 ||
        (d.samples != 1 && d.samples != 4) || !(caps_.sampleCounts & d.samples)) {
        report("createTexture '%s': format, size, usage or sample count is invalid", d.label);
        return nullptr;
    }
    const bool depth = d.format == Format::Depth32Float;
    VkImageUsageFlags usage = 0;
    if (d.usage & kTexSampled) usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (d.usage & kTexStorage) usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (d.usage & kTexColorTarget) usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (d.usage & kTexDepthTarget) usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (d.usage & kTexCopySrc) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (d.usage & kTexCopyDst) usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkImageFormatProperties ifp{};
    if (vkGetPhysicalDeviceImageFormatProperties(phys, format, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &ifp) !=
            VK_SUCCESS ||
        !(ifp.sampleCounts & d.samples) || d.width > ifp.maxExtent.width || d.height > ifp.maxExtent.height) {
        report("createTexture '%s': the device does not support this format with this usage, size and sample count",
               d.label);
        return nullptr;
    }
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = format;
    ici.extent = {d.width, d.height, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VkSampleCountFlagBits(d.samples);
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage image = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateImage(dev, &ici, nullptr, &image); r != VK_SUCCESS) {
        report("createTexture '%s': vkCreateImage failed (%d)", d.label, int(r));
        return nullptr;
    }
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev, image, &req);
    uint32_t type = ~0u;
    for (VkMemoryPropertyFlags avoid : {VkMemoryPropertyFlags(VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT), VkMemoryPropertyFlags(0)})
        for (uint32_t i = 0; i < memProps.memoryTypeCount && type == ~0u; ++i) {
            const VkMemoryPropertyFlags f = memProps.memoryTypes[i].propertyFlags;
            if ((req.memoryTypeBits & (1u << i)) && (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && !(f & avoid)) type = i;
        }
    if (type == ~0u) {
        vkDestroyImage(dev, image, nullptr);
        report("createTexture '%s': no device-local memory type", d.label);
        return nullptr;
    }
    VkMemoryDedicatedAllocateInfo di{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    di.image = image;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.pNext = &di;
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = type;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    if (const VkResult r = vkAllocateMemory(dev, &mai, nullptr, &memory); r != VK_SUCCESS) {
        vkDestroyImage(dev, image, nullptr);
        report("createTexture '%s': vkAllocateMemory failed (%d)", d.label, int(r));
        return nullptr;
    }
    VKC(vkBindImageMemory(dev, image, memory, 0));
    auto* t = new VTexture;
    t->desc = d;
    t->image = image;
    t->memory = memory;
    t->format = format;
    t->aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    t->sync.label = d.label;
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = format;
    vci.subresourceRange = {t->aspect, 0, 1, 0, 1};
    VKC(vkCreateImageView(dev, &vci, nullptr, &t->view));
    name(VK_OBJECT_TYPE_IMAGE, uint64_t(image), d.label);
    if (d.usage & kTexSampled) {
        if (!(t->sampledSlot = takeSlot(true))) report("createTexture '%s': the table's %u image slots are full", d.label, imageSlots);
        else writeImage(t->sampledSlot, t->view, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);
        t->sampled = t->sampledSlot;
    }
    if (d.usage & kTexStorage) {
        if (!(t->storageSlot = takeSlot(true))) report("createTexture '%s': the table's %u image slots are full", d.label, imageSlots);
        else writeImage(t->storageSlot, t->view, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
        t->storage = t->storageSlot;
    }
    {
        std::lock_guard lock(pendingMutex);
        pendingImages.push_back({t, image, t->aspect});
    }
    std::lock_guard lock(liveMutex);
    textures.insert(t);
    return t;
}

void Dev::release(VTexture* t) {
    releaseSlot(true, t->sampledSlot);
    releaseSlot(true, t->storageSlot);
    vkDestroyImageView(dev, t->view, nullptr);
    vkDestroyImage(dev, t->image, nullptr);
    vkFreeMemory(dev, t->memory, nullptr);
    {
        std::lock_guard lock(liveMutex);
        textures.erase(t);
    }
    delete t;
}

void Dev::destroy(Texture* t) {
    if (!t) return;
    auto* x = static_cast<VTexture*>(t);
    // A texture no submission took yet is dropped from the pending transitions; otherwise the submission that took it
    // has a serial no later than the one this release waits for (pendingMutex orders the two).
    std::lock_guard lock(pendingMutex);
    std::erase_if(pendingImages, [&](const ImageInit& i) { return i.texture == x; });
    later([this, x] { release(x); }, &x->sync.pins);
}

Sampler* Dev::createSampler(const SamplerDesc& d) {
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = d.magFilter == Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.minFilter = d.minFilter == Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    const VkSamplerAddressMode am =
        d.address == AddressMode::Repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = am;
    sci.maxLod = VK_LOD_CLAMP_NONE;
    auto* s = new VSampler;
    if (const VkResult r = vkCreateSampler(dev, &sci, nullptr, &s->sampler); r != VK_SUCCESS) {
        delete s;
        report("createSampler '%s': vkCreateSampler failed (%d)", d.label, int(r));
        return nullptr;
    }
    if (!(s->slot = takeSlot(false))) {
        vkDestroySampler(dev, s->sampler, nullptr);
        delete s;
        report("createSampler '%s': the table's %u sampler slots are full", d.label, samplerSlots);
        return nullptr;
    }
    VkDescriptorImageInfo ii{s->sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = tableSet;
    w.dstBinding = 0;
    w.dstArrayElement = s->slot;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    w.pImageInfo = &ii;
    {
        std::lock_guard lock(tableMutex);
        vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
    }
    s->handle = s->slot;
    name(VK_OBJECT_TYPE_SAMPLER, uint64_t(s->sampler), d.label);
    std::lock_guard lock(liveMutex);
    samplers.insert(s);
    return s;
}

void Dev::release(VSampler* s) {
    releaseSlot(false, s->slot);
    vkDestroySampler(dev, s->sampler, nullptr);
    {
        std::lock_guard lock(liveMutex);
        samplers.erase(s);
    }
    delete s;
}

void Dev::destroy(Sampler* s) {
    if (!s) return;
    auto* x = static_cast<VSampler*>(s);
    later([this, x] { release(x); });
}

VkShaderModule Dev::module(std::span<const uint8_t> spirv, const char* label) {
    if (spirv.empty() || spirv.size() % 4) {
        report("pipeline '%s': no SPIR-V (or not whole words)", label);
        return VK_NULL_HANDLE;
    }
    std::vector<uint32_t> words(spirv.size() / 4);  // the embedded bytes are not word-aligned
    std::memcpy(words.data(), spirv.data(), spirv.size());
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = spirv.size();
    ci.pCode = words.data();
    VkShaderModule m = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateShaderModule(dev, &ci, nullptr, &m); r != VK_SUCCESS) {
        report("pipeline '%s': vkCreateShaderModule failed (%d)", label, int(r));
        return VK_NULL_HANDLE;
    }
    return m;
}

VkPipeline Dev::computePipeline(VkShaderModule m, const char* entry, VkPipelineLayout layout, const char* label) {
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = m;
    ci.stage.pName = entry && *entry ? entry : "main";
    ci.layout = layout;
    VkPipeline p = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateComputePipelines(dev, pipelineCache, 1, &ci, nullptr, &p); r != VK_SUCCESS) {
        report("pipeline '%s': vkCreateComputePipelines failed (%d)", label, int(r));
        return VK_NULL_HANDLE;
    }
    name(VK_OBJECT_TYPE_PIPELINE, uint64_t(p), label);
    return p;
}

ComputePipeline* Dev::createComputePipeline(const ComputePipelineDesc& d) {
    const VkShaderModule m = module(d.code.spirv, d.label);
    if (!m) return nullptr;
    const VkPipeline p = computePipeline(m, d.code.entry, pipeLayout, d.label);
    vkDestroyShaderModule(dev, m, nullptr);
    if (!p) return nullptr;
    auto* c = new VCompute;
    c->pipeline = p;
    c->layout = pipeLayout;
    c->label = d.label;
    std::lock_guard lock(liveMutex);
    computes.insert(c);
    return c;
}

void Dev::release(VCompute* c) {
    vkDestroyPipeline(dev, c->pipeline, nullptr);
    if (c->legacy) {
        vkDestroyPipelineLayout(dev, c->layout, nullptr);
        for (VkDescriptorSetLayout l : c->setLayouts) vkDestroyDescriptorSetLayout(dev, l, nullptr);
    }
    {
        std::lock_guard lock(liveMutex);
        computes.erase(c);
    }
    delete c;
}

void Dev::destroy(ComputePipeline* p) {
    if (!p) return;
    auto* x = static_cast<VCompute*>(p);
    later([this, x] { release(x); });
}

void Dev::release(VRender* p) {
    vkDestroyPipeline(dev, p->pipeline, nullptr);
    {
        std::lock_guard lock(liveMutex);
        renders.erase(p);
    }
    delete p;
}

void Dev::destroy(RenderPipeline* p) {
    if (!p) return;
    auto* x = static_cast<VRender*>(p);
    later([this, x] { release(x); });
}

std::unique_ptr<Recorder> Dev::createRecorder() {
    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpi.queueFamilyIndex = family;
    VkCommandPool pool = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateCommandPool(dev, &cpi, nullptr, &pool); r != VK_SUCCESS) {
        report("createRecorder: vkCreateCommandPool failed (%d)", int(r));
        return nullptr;
    }
    return std::make_unique<VRecorder>(*this, pool);
}

// ---------------------------------------------------------------------------------------------------------------------
// Submission
// ---------------------------------------------------------------------------------------------------------------------

VkCommandBuffer Dev::takeAux() {
    {
        std::lock_guard lock(auxMutex);
        if (!auxFree.empty()) {
            const VkCommandBuffer c = auxFree.back();
            auxFree.pop_back();
            return c;  // vkBeginCommandBuffer resets it (the pool resets buffers one by one)
        }
    }
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = auxPool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer c = VK_NULL_HANDLE;
    VKC(vkAllocateCommandBuffers(dev, &ai, &c));
    return c;
}

namespace {
void recordDep(VkCommandBuffer cb, const Dep& d) {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = vkStages(d.srcStages);
    mb.srcAccessMask = vkAccess(d.srcAccess);
    mb.dstStageMask = vkStages(d.dstStages);
    mb.dstAccessMask = vkAccess(d.dstAccess);
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1;
    di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &di);
}
}  // namespace

SubmitSerial Dev::submit(std::span<CommandList* const> lists) {
    std::unique_lock lock(submitMutex);
    for (CommandList* c : lists) {
        auto* l = static_cast<VList*>(c);
        if (!l || l->state.load() != VList::Ended) {
            report("submit: list '%s' is not ended, or was submitted already", l ? l->label.c_str() : "(null)");
            return 0;
        }
    }
    // What the host has observed complete (a read of the timeline, which validation counts as a host wait): the joins
    // take it as ordering for overwrites (src/common/sync.h).
    const SubmitSerial seen = refresh();
    SubmitSerial serial;
    std::vector<ImageInit> inits;
    {
        std::lock_guard pending(pendingMutex);
        std::lock_guard serials(serialMutex);
        serial = ++lastSerial;
        inits.swap(pendingImages);
    }
    InFlight f;
    f.serial = serial;
    if (queryPool) {
        // The slot's previous submission must have been read before its queries are reset.
        if (serial > kTimedSlots) {
            const SubmitSerial prev = serial - kTimedSlots;
            if (!completed(prev)) settle(prev);
            collect();
        }
        f.query = uint32_t(serial % kTimedSlots) * 2;
    }
    std::vector<VkCommandBufferSubmitInfo> cbs;
    cbs.reserve(2 * lists.size() + 2);
    VkCommandBuffer open = VK_NULL_HANDLE;
    auto aux = [&] {
        if (!open) {
            open = takeAux();
            f.aux.push_back(open);
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            VKC(vkBeginCommandBuffer(open, &bi));
        }
        return open;
    };
    auto flush = [&] {
        if (!open) return;
        VKC(vkEndCommandBuffer(open));
        cbs.push_back({VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, open, 0});
        open = VK_NULL_HANDLE;
    };
    if (queryPool) {
        // Reset on the queue, not the host: the reset orders itself after earlier and before later query commands on
        // those queries (validation refuses a host reset of a pool any pending command buffer uses).
        vkCmdResetQueryPool(aux(), queryPool, f.query, 2);
        vkCmdWriteTimestamp2(aux(), VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, queryPool, f.query);
    }
    if (!inits.empty()) {
        // Every image lives in GENERAL from here on (vk.h).
        std::vector<VkImageMemoryBarrier2> ib(inits.size(), {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2});
        for (size_t i = 0; i < inits.size(); ++i) {
            ib[i].srcStageMask = VK_PIPELINE_STAGE_2_NONE;
            ib[i].dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            ib[i].dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            ib[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            ib[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
            ib[i].srcQueueFamilyIndex = ib[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            ib[i].image = inits[i].image;
            ib[i].subresourceRange = {inits[i].aspect, 0, 1, 0, 1};
        }
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = uint32_t(ib.size());
        di.pImageMemoryBarriers = ib.data();
        vkCmdPipelineBarrier2(aux(), &di);
    }
    if (publishPending.exchange(false)) {
        constexpr uint32_t all = detail::kAccAll & ~detail::kAccHostRead;
        recordDep(aux(), {detail::kUseAllStages, all, detail::kUseAllStages, all});
        nJoins.fetch_add(1);
    }
    for (CommandList* c : lists) {
        auto* l = static_cast<VList*>(c);
        const Dep d = l->sync.join(seen);
        if (d.any()) {
            recordDep(aux(), d);
            nJoins.fetch_add(1);
        }
        l->sync.commit(serial);
        flush();
        cbs.push_back({VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, l->cmd, 0});
    }
    if (queryPool) vkCmdWriteTimestamp2(aux(), VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queryPool, f.query + 1);
    flush();
    {
        std::lock_guard c(collectMutex);
        inflight.push_back(std::move(f));
    }
    for (CommandList* c : lists) {
        auto* l = static_cast<VList*>(c);
        l->serial.store(serial);
        l->state.store(VList::Submitted);
    }
    nSubmissions.fetch_add(1);
    nLists.fetch_add(lists.size());
    if (lost.load()) {
        lock.unlock();
        advance(serial);  // a lost device fails every submission at once
        return serial;
    }
    VkSemaphoreSubmitInfo sig{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    sig.semaphore = timeline;
    sig.value = serial;
    sig.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = uint32_t(cbs.size());
    si.pCommandBufferInfos = cbs.data();
    si.signalSemaphoreInfoCount = 1;
    si.pSignalSemaphoreInfos = &sig;
    const VkResult r = vkQueueSubmit2(queue, 1, &si, VK_NULL_HANDLE);
    lock.unlock();
    if (r != VK_SUCCESS) {
        // The queue refused the work: the device is lost to us (core Vulkan has no per-submission failure).
        char why[96];
        std::snprintf(why, sizeof why, "vkQueueSubmit2 of submission %" PRIu64 " returned %d", serial, int(r));
        markLost(why);
    }
    if (mode == SyncMode::Oracle) settle(serial);
    return serial;
}

// ---------------------------------------------------------------------------------------------------------------------
// Completion
// ---------------------------------------------------------------------------------------------------------------------

SubmitSerial Dev::lastSubmitted() const {
    std::lock_guard lock(serialMutex);
    return lastSerial;
}

void Dev::markLost(const char* where) {
    static std::mutex m;
    std::lock_guard lock(m);
    if (lost.load()) return;
    lostAfter.store(completedSerial.load());
    lost.store(true);
    report("vulkan: the device was lost (%s): every submission after %" PRIu64 " failed", where, lostAfter.load());
    advance(lastSubmitted());
}

void Dev::advance(SubmitSerial v) {
    SubmitSerial c = completedSerial.load();
    while (c < v && !completedSerial.compare_exchange_weak(c, v)) {}
    collect();
}

SubmitSerial Dev::refresh() {
    if (lost.load()) return completedSerial.load();
    uint64_t v = 0;
    const VkResult r = vkGetSemaphoreCounterValue(dev, timeline, &v);
    if (r == VK_SUCCESS) {
        advance(v);
    } else {
        char why[64];
        std::snprintf(why, sizeof why, "vkGetSemaphoreCounterValue returned %d", int(r));
        markLost(why);
    }
    return completedSerial.load();
}

void Dev::collect() {
    const SubmitSerial done = completedSerial.load();
    std::vector<VkCommandBuffer> freed;
    {
        std::lock_guard lock(collectMutex);
        while (!inflight.empty() && inflight.front().serial <= done) {
            InFlight& f = inflight.front();
            if (f.query != ~0u) {
                Timed& t = timed[f.serial % kTimedSlots];
                t = {f.serial, 0, 0, false};
                uint64_t v[2] = {};
                if (!failed(f.serial) && vkGetQueryPoolResults(dev, queryPool, f.query, 2, sizeof v, v, sizeof v[0],
                                                               VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
                    t = {f.serial, v[0] & tsMask, v[1] & tsMask, true};
            }
            freed.insert(freed.end(), f.aux.begin(), f.aux.end());
            inflight.pop_front();
        }
    }
    if (!freed.empty()) {
        std::lock_guard lock(auxMutex);
        auxFree.insert(auxFree.end(), freed.begin(), freed.end());
    }
    std::vector<std::function<void()>> ready;
    {
        std::lock_guard lock(garbageMutex);
        // Released in stamp order once complete; one still pinned by a list not yet recycled waits at the back.
        size_t pinned = 0;
        while (garbage.size() > pinned && garbage.front().serial <= done) {
            Garbage g = std::move(garbage.front());
            garbage.pop_front();
            if (g.pins && g.pins->load(std::memory_order_acquire) != 0) {
                garbage.push_back(std::move(g));
                ++pinned;
                continue;
            }
            ready.push_back(std::move(g.release));
        }
    }
    for (auto& fn : ready) fn();
}

bool Dev::completed(SubmitSerial s) { return s <= completedSerial.load() || s <= refresh(); }

// Whether `s` was reached within the timeout (a lost device counts: everything pending then failed).
bool Dev::waitValue(SubmitSerial s, uint64_t timeoutNs) {
    if (s <= completedSerial.load()) return true;
    if (lost.load()) return true;
    VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
    wi.semaphoreCount = 1;
    wi.pSemaphores = &timeline;
    wi.pValues = &s;
    const VkResult r = vkWaitSemaphores(dev, &wi, timeoutNs);
    if (r == VK_SUCCESS) {
        advance(s);
        return true;
    }
    if (r == VK_TIMEOUT) return false;
    char why[96];
    std::snprintf(why, sizeof why, "vkWaitSemaphores for submission %" PRIu64 " returned %d", s, int(r));
    markLost(why);
    return true;
}

void Dev::noteProgress(SubmitSerial done) {
    const SubmitSerial last = lastSubmitted();
    std::lock_guard lock(stallMutex);
    if (stall.observe(done, done < last, std::chrono::steady_clock::now()))
        stallAbort("[gpu][vulkan] watchdog: submission %" PRIu64 " is outstanding with no progress observed for %.1f s "
                   "(completed through %" PRIu64 ", last submitted %" PRIu64 "; bound %lld s): aborting (crash-only)\n",
                   done + 1, std::chrono::duration<double>(stall.stalled()).count(), done, last,
                   (long long)kStallBound.count());
}

void Dev::settle(SubmitSerial s) {
    if (s == 0 || s <= completedSerial.load()) return;
    if (s > lastSubmitted()) {
        report("settle: submission %" PRIu64 " was never made", s);
        return;
    }
    while (!waitValue(s, 1'000'000'000)) noteProgress(refresh());  // a second at a time, under the watchdog
}

void Dev::wait(SubmitSerial s) {
    settle(s);
    if (failed(s))
        throw SubmissionFailed(s, "vulkan: submission " + std::to_string(s) + " failed: the device was lost");
}

bool Dev::failedBetween(SubmitSerial after, SubmitSerial through) {
    if (through <= after) return false;
    settle(through);
    return failed(through);  // failures are a suffix of the serials
}

void Dev::notifyCompleted(SubmitSerial s, std::function<void(SubmitOutcome)> fn) {
    {
        std::lock_guard lock(notifyMutex);
        callbacks.emplace(s, std::move(fn));
    }
    notifyCv.notify_one();
}

void Dev::notifyLoop() {
    std::unique_lock lock(notifyMutex);
    for (;;) {
        notifyCv.wait(lock, [&] { return stopping || !callbacks.empty(); });
        if (callbacks.empty()) return;  // stopping
        const SubmitSerial s = callbacks.begin()->first;
        lock.unlock();
        // A little at a time: a callback registered meanwhile for an earlier serial is served next round.
        if (!completed(s)) waitValue(s, 2'000'000);
        const SubmitSerial v = refresh();
        noteProgress(v);
        lock.lock();
        while (!callbacks.empty() && callbacks.begin()->first <= v) {
            const SubmitSerial done = callbacks.begin()->first;
            auto fn = std::move(callbacks.begin()->second);
            callbacks.erase(callbacks.begin());
            lock.unlock();
            fn(failed(done) ? SubmitOutcome::Failed : SubmitOutcome::Completed);
            lock.lock();
        }
        if (stopping && callbacks.empty()) return;
    }
}

bool Dev::gpuTime(SubmitSerial s, uint64_t& startNs, uint64_t& endNs) {
    startNs = endNs = 0;
    if (!caps_.timestamps || s == 0 || !completed(s) || failed(s)) return false;
    collect();
    std::lock_guard lock(collectMutex);
    const Timed& t = timed[s % kTimedSlots];
    if (t.serial != s || !t.ok) return false;
    if (tsPeriod == 1.0) {
        startNs = t.start, endNs = t.end;
    } else {
        startNs = uint64_t((long double)t.start * tsPeriod);
        endNs = uint64_t((long double)t.end * tsPeriod);
    }
    return true;
}

SyncCounters Dev::syncCounters() const {
    SyncCounters c;
    c.passes = nPasses.load();
    c.passBarriers = nPassBarriers.load();
    c.joins = nJoins.load();
    c.lists = nLists.load();
    c.submissions = nSubmissions.load();
    c.hostBarriers = nHostBarriers.load();
    return c;
}

RenderPipeline* Dev::createRenderPipeline(const RenderPipelineDesc& d) {
    report("createRenderPipeline '%s': render pipelines are not built in the spike's Vulkan backend yet", d.label);
    return nullptr;
}

}  // namespace palladion::gpu::vk

namespace palladion::gpu::detail {
std::unique_ptr<Device> createVulkanDevice(const DeviceOptions& o) {
    auto d = std::make_unique<vk::Dev>();
    if (!d->init(o)) return nullptr;
    return d;
}
}  // namespace palladion::gpu::detail
