// The Vulkan backend of the GPU layer (gpu.h): Vulkan 1.3 or later with the vulkan_core feature list below, on the L4,
// on KosmicKrisp (the Vulkan-on-Metal pre-flight) and on a CPU driver. Written from vulkan_core.h of the locked Vulkan
// SDK (1.4.363, VK_HEADER_VERSION 363); each API fact this file rests on is cited at its use.
//
// How the layer's nouns meet Vulkan:
//  * Memory. Every allocation is one VkBuffer over one VkDeviceMemory, created with VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS
//    _BIT and memory allocated with VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT (VkMemoryAllocateFlagsInfo), so its address is
//    vkGetBufferDeviceAddress (VkBufferDeviceAddressInfo) and an allocation's (buffer, offset) gives address + offset.
//    Memory type by kind: frame scratch, resident ranges and products prefer device-local memory the host can map (the
//    L4's resizable BAR covers its whole device memory; unified drivers map all of it), stream memory the same, readback
//    memory host-visible, host-coherent and preferably cached (HOST_COHERENT: no flush or invalidate; the checker's V7
//    takes it as given), staging host-visible and coherent. The backend keeps nothing back: the core's pools recycle
//    memory (the frame pool, the staging pool), and only its reclaim step frees.
//    Where the driver lets memory come to an address of our choice, it all lies in the middle of a wide range of addresses
//    that has empty buffers everywhere else, so that a wrong index finds nothing instead of holding the card (Moat;
//    PALLADION_GPU_MOAT=0 leaves it out, to measure it).
//  * Textures. Optimal tiling, always in VK_IMAGE_LAYOUT_GENERAL (residue 12): an image is created in UNDEFINED and
//    moved to GENERAL by an image barrier at the head of the first submission after its creation (its contents are dead
//    then: rule 3), and never changes layout again; one in the queue's memory instead leaves UNDEFINED in every recording
//    that uses it, in the dependency that recording begins with (recordBarrier). A frame's texture is placed in its texture arena
//    (vkBindImageMemory at an offset; size and alignment from vkGetDeviceImageMemoryRequirements, core in 1.3 through
//    maintenance4). A texture's handle (the DescriptorHandle<T> value) is its slot in the global table: set 0, binding
//    0 samplers, binding 2 one VK_EXT_mutable_descriptor_type binding of {sampled image, storage image} (where Slang
//    2026.23.1 puts its DescriptorHandle heaps, tools/shaders' gpu mode), update-after-bind, partially bound, updatable
//    while unused and pending. A texture has a sampled slot and, when it is storage, a storage slot. Slot 0 is never
//    written: a handle of 0 is none.
//  * Binding. One pipeline layout for every pipeline: the table's set and one push-constant range of 128 bytes for every
//    stage (gpu.h, kPushBytes: Vulkan's guaranteed maxPushConstantsSize).
//  * Recording. A list is one primary command buffer from a command pool of its own (pools are externally synchronised;
//    a list is recorded by one thread), recycled after its submission completed. A dependency is one vkCmdPipelineBarrier2
//    with one VkMemoryBarrier2, recorded before the pass it guards and outside any render pass instance. A render pass is
//    one dynamic rendering instance (vkCmdBeginRendering) over the whole of its targets' level and layer, its area a
//    scissor (a target Write clears or discards the whole level and layer: NX4). The viewport has a negative height, so
//    that clip space has y up as on Metal and pixel rows match.
//  * Submission. One vkQueueSubmit2 a submission, outside the core's lock, one submitter at a time and in serial order:
//    the head (image layouts; the staged copies, each recorded into a command buffer of its own at commit, attached),
//    then per segment its lists and its end (the host dependency for its Readback slots), and a signal of the
//    completion timeline semaphore with the serial. A completion thread waits on the timeline and reports each serial in
//    order. A lost device (a failed wait, a refused batch, the observer's error) ends the process (gpu.h).
//  * Validation (DeviceOptions::validation): VK_LAYER_KHRONOS_validation with synchronisation validation and its
//    shader-access heuristic, without its message limit (cpp/rhi's settings, carried); every error message is raised
//    against what is in scope (Core::raise).
#include "../src/backends.h"
#include "../src/guard_layer.h"
#include "../src/one_entry.h"
#include "../src/pools.h"
#include "../src/structures.h"
#include "../src/watchdog.h"
#include "palladion/gpu/kept_pipeline.h"

#include <vulkan/vulkan.h>

#include <fnmatch.h>
#include <sys/resource.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace palladion::gpu::detail {
namespace {

constexpr uint32_t kMarksPerPool = 1024;  // Marks: a pool's queries; a longer list takes more pools

// A driver call refused for want of memory (device or host): physical, as the core reports it (noteRefusal).
bool outOfMemory(VkResult r) { return r == VK_ERROR_OUT_OF_DEVICE_MEMORY || r == VK_ERROR_OUT_OF_HOST_MEMORY; }

// A VkResult by name, for the loss line (gpu.h, kDeviceLostExit).
const char* vkResultName(VkResult r) {
    switch (r) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_NOT_READY: return "VK_NOT_READY";
        case VK_TIMEOUT: return "VK_TIMEOUT";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_UNKNOWN: return "VK_ERROR_UNKNOWN";
        default: return "VkResult";
    }
}
// The process ends on the detecting thread (gpu.h, kDeviceLostExit): no lock, no callback, nothing of the layer.
[[noreturn]] void vkLost(VkResult r, Serial serial, const char* detail) {
    deviceLost("vulkan", vkResultName(r), "VkResult", long(r), serial, detail);
}
// The one check of a result from a call that can report a lost device outside a wait or a submission (a counter read,
// a query's results, the close's idle wait): an error ends the process here, on the detecting thread, before the
// caller's fallback or anything of the core (gpu.h, kDeviceLostExit, a device fault). A status (VK_SUCCESS,
// VK_NOT_READY) is returned for the caller to read.
VkResult lostOnError(VkResult r, Serial serial, const char* detail) {
    if (r < 0) vkLost(r, serial, detail);
    return r;
}

// A driver call that must be made under a backend lock (vkUpdateDescriptorSets: the table's set is externally
// synchronised) may raise a validation message on this thread, and a message reaches the core, which takes the
// device's lock: a lock of the layer taken under a backend leaf (the threading model forbids it). While one of these is
// alive, this thread's messages wait in it, and its destructor raises them, so it is declared before the lock it covers
// and goes after that lock is let go.
struct HeldMessages;
thread_local HeldMessages* tlHeld = nullptr;

// ---------------------------------------------------------------------------------------------------------------------
// The vulkan_core feature list (NX8, residue 13). `core`: in the class, so required to open and enabled on every device
// of it; the rest are read into the capability manifest only.
// ---------------------------------------------------------------------------------------------------------------------

struct Feats {
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT mut{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT};
    VkPhysicalDeviceUnifiedImageLayoutsFeaturesKHR uni{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFIED_IMAGE_LAYOUTS_FEATURES_KHR};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR structures{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceRayQueryFeaturesKHR rayQuery{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    void chain(bool mutExt, bool uniExt, bool rayExts) {
        f2.pNext = &f11;
        f11.pNext = &f12;
        f12.pNext = &f13;
        void** tail = &f13.pNext;
        if (mutExt) *tail = &mut, tail = &mut.pNext;
        if (uniExt) *tail = &uni, tail = &uni.pNext;
        if (rayExts) *tail = &structures, structures.pNext = &rayQuery, tail = &rayQuery.pNext;
        *tail = nullptr;
    }
};

// core: in the class, required to open and enabled on every device of it. enable: enabled where present, so the
// battery can use it and the manifest shows which executors have it, before it is fixed in or out of the class.
// Neither: read into the manifest only.
struct Feature {
    const char* name;
    VkBool32* (*at)(Feats&);
    bool core;
    bool enable = false;
};
#define PLD_F(part, field, core) {#field, [](Feats& f) -> VkBool32* { return &f.part.field; }, core}
#define PLD_F0(field, core) {#field, [](Feats& f) -> VkBool32* { return &f.f2.features.field; }, core}
#define PLD_FE2(part, field) {#field, [](Feats& f) -> VkBool32* { return &f.part.field; }, false, true}
#define PLD_FE(field) {#field, [](Feats& f) -> VkBool32* { return &f.f2.features.field; }, false, true}
const Feature kFeatures[] = {
    // What the layer itself needs: pointers, the table, timelines, synchronization2 and dynamic rendering.
    PLD_F(f12, bufferDeviceAddress, true),
    PLD_F(f12, timelineSemaphore, true),
    PLD_F(f13, synchronization2, true),
    PLD_F(f13, dynamicRendering, true),
    PLD_F(f13, maintenance4, true),
    PLD_F(f12, descriptorIndexing, true),
    PLD_F(f12, runtimeDescriptorArray, true),
    PLD_F(f12, descriptorBindingPartiallyBound, true),
    PLD_F(f12, descriptorBindingSampledImageUpdateAfterBind, true),
    PLD_F(f12, descriptorBindingStorageImageUpdateAfterBind, true),
    PLD_F(f12, descriptorBindingUpdateUnusedWhilePending, true),
    PLD_F(f12, shaderSampledImageArrayNonUniformIndexing, true),
    PLD_F(f12, shaderStorageImageArrayNonUniformIndexing, true),
    PLD_F(f12, scalarBlockLayout, true),
    PLD_F0(shaderStorageImageReadWithoutFormat, true),
    PLD_F0(shaderStorageImageWriteWithoutFormat, true),
    PLD_F0(shaderInt64, true),
    PLD_F0(fragmentStoresAndAtomics, true),
    PLD_F(mut, mutableDescriptorType, true),
    // What every vertex shader Slang makes declares (SV_VertexID gives SPIR-V the DrawParameters capability; core in
    // Vulkan 1.1, VkPhysicalDeviceVulkan11Features). The plan's residue 13.
    PLD_F(f11, shaderDrawParameters, true),
    // Read into the manifest; which of these join the class is fixed from what every vulkan_core executor has.
    PLD_FE(vertexPipelineStoresAndAtomics),  // the differential generator's vertex-stage writes
    PLD_FE(fullDrawIndexUint32),  // index values up to kMaxDrawIndexValue (DeviceLimits::maxDrawIndexValue)
    PLD_FE(samplerAnisotropy),  // SamplerDesc
    PLD_F0(independentBlend, false),
    PLD_F0(sampleRateShading, false),
    PLD_F0(multiDrawIndirect, false),
    PLD_F0(drawIndirectFirstInstance, false),
    PLD_FE(shaderInt16),  // halves and their bits in the kernels of the lamps' shadows and of the light from all round,
    PLD_FE2(f12, shaderFloat16),  // which declare both
    PLD_F0(shaderFloat64, false),
    PLD_F0(imageCubeArray, false),
    PLD_F0(depthClamp, false),
    PLD_F(f11, storageBuffer16BitAccess, false),
    PLD_F(f12, storageBuffer8BitAccess, false),
    PLD_F(f12, shaderInt8, false),
    PLD_F(f12, shaderBufferInt64Atomics, false),  // read for the record: the bump helper uses 32-bit atomics only
    PLD_F(f12, vulkanMemoryModel, false),
    PLD_F(f12, vulkanMemoryModelDeviceScope, false),
    PLD_F(f12, drawIndirectCount, false),
    PLD_F(f12, hostQueryReset, false),
    PLD_F(f12, shaderOutputLayer, false),
    PLD_F(f12, samplerFilterMinmax, false),
    PLD_F(f13, subgroupSizeControl, false),
    PLD_F(f13, computeFullSubgroups, false),
    PLD_F(f13, shaderDemoteToHelperInvocation, false),
    PLD_F(f13, shaderIntegerDotProduct, false),
};
#undef PLD_F
#undef PLD_F0
#undef PLD_FE
#undef PLD_FE2

VkFormat toVk(Format f) {
    switch (f) {
        case Format::R8Unorm: return VK_FORMAT_R8_UNORM;
        case Format::RG8Unorm: return VK_FORMAT_R8G8_UNORM;
        case Format::RGBA8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
        case Format::RGBA8UnormSrgb: return VK_FORMAT_R8G8B8A8_SRGB;
        case Format::BGRA8Unorm: return VK_FORMAT_B8G8R8A8_UNORM;
        case Format::R16Unorm: return VK_FORMAT_R16_UNORM;
        case Format::RG16Unorm: return VK_FORMAT_R16G16_UNORM;
        case Format::R16Float: return VK_FORMAT_R16_SFLOAT;
        case Format::RG16Float: return VK_FORMAT_R16G16_SFLOAT;
        case Format::RGBA16Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case Format::R32Uint: return VK_FORMAT_R32_UINT;
        case Format::RG32Uint: return VK_FORMAT_R32G32_UINT;
        case Format::RGBA32Uint: return VK_FORMAT_R32G32B32A32_UINT;
        case Format::R32Float: return VK_FORMAT_R32_SFLOAT;
        case Format::RG32Float: return VK_FORMAT_R32G32_SFLOAT;
        case Format::RGBA32Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
        case Format::Depth32Float: return VK_FORMAT_D32_SFLOAT;
        case Format::Undefined: break;
    }
    return VK_FORMAT_UNDEFINED;
}
bool isDepth(Format f) { return f == Format::Depth32Float; }
bool isUint(Format f) { return f == Format::R32Uint || f == Format::RG32Uint || f == Format::RGBA32Uint; }

VkImageUsageFlags imageUsage(const TextureDesc& d) {
    VkImageUsageFlags u = 0;
    if (d.usage & kTexSampled) u |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if (d.usage & kTexStorage) u |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (d.usage & kTexColorTarget) u |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (d.usage & kTexDepthTarget) u |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (d.usage & kTexCopySrc) u |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (d.usage & kTexCopyDst) u |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    // A transient texture lives within one pass; on vulkan_core it is ordinary memory (NX4's table of cases), and the
    // poison mode may clear it, which needs no transfer usage (a load-op clear).
    return u ? u : VK_IMAGE_USAGE_SAMPLED_BIT;
}

VkImageCreateInfo imageInfo(const TextureDesc& d) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = toVk(d.format);
    ci.extent = {std::max(1u, d.width), std::max(1u, d.height), 1};
    ci.mipLevels = std::max(1u, d.levels);
    ci.arrayLayers = std::max(1u, d.layers);
    ci.samples = VkSampleCountFlagBits(std::max(1u, d.samples));
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = imageUsage(d);
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    return ci;
}

VkImageAspectFlags aspectOf(Format f) { return isDepth(f) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT; }

// The layer's stages and access types (derive.h) as synchronization2's (vulkan_core.h: VkPipelineStageFlagBits2,
// VkAccessFlagBits2). A copy runs at COPY and a fill (vkCmdFillBuffer) at CLEAR, so the layer's copy stage is both;
// indirect arguments are DRAW_INDIRECT with INDIRECT_COMMAND_READ; an index fetch is INDEX_INPUT with INDEX_READ; a
// shader read names sampled and storage reads.
VkPipelineStageFlags2 vkStages(uint32_t s) {
    VkPipelineStageFlags2 v = 0;
    if (s & kStageCompute) v |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    if (s & kStageVertex) v |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    if (s & kStageFragment) v |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    if (s & kStageColorTarget) v |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (s & kStageDepthTarget) v |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    if (s & kStageCopy) v |= VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
    if (s & kStageIndirect) v |= VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
    if (s & kStageHost) v |= VK_PIPELINE_STAGE_2_HOST_BIT;
    if (s & kStageIndex) v |= VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT;
    // Builds, refits and, without VK_KHR_ray_tracing_maintenance1's own stage for them, structure copies.
    if (s & kStageStructure) v |= VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR;
    return v;
}
VkAccessFlags2 vkAccess(uint32_t a) {
    VkAccessFlags2 v = 0;
    if (a & kAccShaderRead) v |= VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    if (a & kAccShaderWrite) v |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    if (a & kAccColorRead) v |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    if (a & kAccColorWrite) v |= VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    if (a & kAccDepthRead) v |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    if (a & kAccDepthWrite) v |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if (a & kAccCopyRead) v |= VK_ACCESS_2_TRANSFER_READ_BIT;
    if (a & kAccCopyWrite) v |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
    if (a & kAccIndirectRead) v |= VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
    if (a & kAccHostRead) v |= VK_ACCESS_2_HOST_READ_BIT;
    if (a & kAccIndexRead) v |= VK_ACCESS_2_INDEX_READ_BIT;
    if (a & kAccStructureRead) v |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    if (a & kAccStructureWrite) v |= VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
    return v;
}
// Every access a stage mask can make, so that no access bit names a stage the mask lacks (VUID-VkMemoryBarrier2-*).
VkAccessFlags2 accessesOf(uint32_t stages, VkAccessFlags2 want) {
    VkAccessFlags2 ok = 0;
    if (stages & (kStageCompute | kStageVertex | kStageFragment))
        ok |= VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    if (stages & kStageColorTarget) ok |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    if (stages & kStageDepthTarget)
        ok |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if (stages & kStageCopy) ok |= VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    if (stages & kStageIndirect) ok |= VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT;
    if (stages & kStageHost) ok |= VK_ACCESS_2_HOST_READ_BIT;
    if (stages & kStageIndex) ok |= VK_ACCESS_2_INDEX_READ_BIT;
    if (stages & kStageCompute) ok |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    if (stages & kStageStructure) {
        ok |= VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        // A build's vertices, indices, transforms and records are read as SHADER_READ, the only shader read its stage has.
        if (want & VK_ACCESS_2_SHADER_STORAGE_READ_BIT) want |= VK_ACCESS_2_SHADER_READ_BIT, ok |= VK_ACCESS_2_SHADER_READ_BIT;
    }
    return want & ok;
}

// A poison clear (DeviceOptions::poison): the 32-bit pattern as the attachment's clear value.
VkClearValue poisonClear(Format f, uint32_t pattern) {
    VkClearValue c{};
    if (isDepth(f)) {
        // A depth in [0, 1] that differs between two patterns.
        c.depthStencil.depth = float(pattern & 0xFFFFu) / 65535.0f;
        return c;
    }
    if (isUint(f)) {
        for (auto& x : c.color.uint32) x = pattern;
        return c;
    }
    if (f == Format::R32Float || f == Format::RG32Float || f == Format::RGBA32Float) {
        float v;
        std::memcpy(&v, &pattern, 4);
        if (v != v) v = 0.5f;  // not a NaN, which a clear may canonicalise
        for (auto& x : c.color.float32) x = v;
        return c;
    }
    for (int i = 0; i < 4; ++i) c.color.float32[i] = float((pattern >> (8 * i)) & 0xFFu) / 255.0f;
    return c;
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char ch : s) {
        if (ch == '"' || ch == '\\') o += '\\', o += ch;
        else if (uint8_t(ch) < 0x20) o += ' ';
        else o += ch;
    }
    return o;
}

// The drivers stay loaded between devices (cpp/rhi's driver pin, carried): an instance made once and never destroyed,
// so that a device's destruction never unloads a driver another device of the process may open next.
void pinDrivers(VkInstanceCreateFlags flags, const std::vector<const char*>& exts) {
    static std::mutex m;
    static VkInstance pin = VK_NULL_HANDLE;
    std::lock_guard<std::mutex> lock(m);
    if (pin) return;
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "palladion";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.flags = flags;
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = uint32_t(exts.size());
    ici.ppEnabledExtensionNames = exts.data();
    if (vkCreateInstance(&ici, nullptr, &pin) != VK_SUCCESS) pin = VK_NULL_HANDLE;
}

// Every buffer's usage (a ResidentIndex one adds the index usage).
constexpr VkBufferUsageFlags kBufferUsage =
    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
    VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

// On a device opened for rays (gpu.h, "Rays"), added to the buffers of the kinds that may hold a structure or feed a
// build. Nothing of today's has them otherwise.
VkBufferUsageFlags rayUsage(MemKind k) {
    constexpr VkBufferUsageFlags kFeeds = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
                                 kHolds = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
    switch (k) {
        case MemKind::Scratch:
        case MemKind::Product: return kFeeds | kHolds;
        case MemKind::Stream:
        case MemKind::Resident:
        case MemKind::ResidentIndex: return kFeeds;
        default: return 0;
    }
}

// The entry points of VK_KHR_acceleration_structure, which the loader does not export: null on a device not opened for
// rays.
struct RayCalls {
    PFN_vkCreateAccelerationStructureKHR create = nullptr;
    PFN_vkDestroyAccelerationStructureKHR destroy = nullptr;
    PFN_vkGetAccelerationStructureBuildSizesKHR sizes = nullptr;
    PFN_vkGetAccelerationStructureDeviceAddressKHR address = nullptr;
    PFN_vkCmdBuildAccelerationStructuresKHR build = nullptr;
    PFN_vkCmdCopyAccelerationStructureKHR copy = nullptr;
    PFN_vkCmdWriteAccelerationStructuresPropertiesKHR properties = nullptr;
    bool load(VkDevice dev) {
        const auto get = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(vkGetDeviceProcAddr(dev, name));
            return f != nullptr;
        };
        return get(create, "vkCreateAccelerationStructureKHR") && get(destroy, "vkDestroyAccelerationStructureKHR") &&
               get(sizes, "vkGetAccelerationStructureBuildSizesKHR") &&
               get(address, "vkGetAccelerationStructureDeviceAddressKHR") &&
               get(build, "vkCmdBuildAccelerationStructuresKHR") && get(copy, "vkCmdCopyAccelerationStructureKHR") &&
               get(properties, "vkCmdWriteAccelerationStructuresPropertiesKHR");
    }
};

// A VkAccelerationStructureKHR: a handle over a range of a buffer, with no memory of its own (src/structures.h).
struct VkStructure {
    ~VkStructure() {
        countDriver(DriverOp::Released, DriverClass::Structure);
        destroy(dev, object, nullptr);
    }
    VkDevice dev = VK_NULL_HANDLE;
    PFN_vkDestroyAccelerationStructureKHR destroy = nullptr;
    VkAccelerationStructureKHR object = VK_NULL_HANDLE;
    VkDeviceAddress address = 0;
};
class VkBackend;

// A part of the process's addresses in which nothing is unmapped: the memory of buffers lies in the middle of it, and the rest is
// buffers that no memory is bound to, where a read gives 0 and a write is dropped (residencyNonResidentStrict). On an NVIDIA GPU an
// address outside of any is no error of its own: it holds the card, and every process on it, for seconds, and ends the one that
// asked (Xid 109). A kernel that goes by a wrong index stays inside this part instead (DeviceFacts::strayReach).
//
// Memory comes to a place of our choice as a capture's replay asks for one, so it is what it would be anywhere, mapped or not. The
// empty buffer that covers the place goes just before and what is left of it comes back just after: for that long, some tenths of a
// millisecond, a stray access there is as bad as ever. Beside the middle the empty ones stay.
struct Moat {
    uint64_t from = 0, to = 0;                               // the middle
    // The middle's that no memory lies in: address -> bytes, and the buffer that covers them, or none where the driver refused it.
    std::map<uint64_t, std::pair<uint64_t, VkBuffer>> empty;
    static inline std::mutex m;  // of `empty`, and of who makes or frees memory in the middle; the process's, as its addresses are
    std::vector<VkBuffer> beside;
};

struct VkBuf {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* map = nullptr;
    uint64_t size = 0, address = 0;
    uint64_t allocated = 0;  // an exportable buffer's allocation (its requirement's size); 0: not exportable
    uint64_t placeAt = 0, placeBytes = 0;  // of the moat's middle; 0: elsewhere
    MemKind kind = MemKind::Scratch;
    bool images = false;  // an arena of MemKind::Textures: memory only, in `pieces`
    // Such an arena's memories, each of `pieceBytes` but the last: one, or with a border no texture may lie across
    // (DeviceLimits::textureBorder) one for each stretch between two of its multiples. The image at offset o of the arena
    // is bound to pieces[o / pieceBytes], at o % pieceBytes.
    std::vector<VkDeviceMemory> pieces;
    uint64_t pieceBytes = 0;
};

// Memory that products' textures lie in side by side. The driver takes a third of a millisecond to allocate and as long to
// free, whatever the size, and one at a time for the whole process (an L4), and a film with a lens makes a handful of
// textures a frame. A block goes back with the last of its textures, so nothing is held for later.
struct TexBlock {
    static constexpr uint64_t kBytes = 32ull << 20, kLargest = kBytes / 4;  // larger textures have memory of their own
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint32_t type = 0;
    uint64_t left = kBytes;
    std::map<uint64_t, uint64_t> gaps{{0, kBytes}};  // from where, how many bytes
};

struct VkTex {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory own = VK_NULL_HANDLE;    // a texture of its own memory
    TexBlock* block = nullptr;              // or of a share of this one's:
    uint64_t at = 0, bytes = 0;             // from where, how much
    VkDeviceMemory bound = VK_NULL_HANDLE;  // the memory it is bound to: its own, its block's, or its arena's
    VkImageView view = VK_NULL_HANDLE;      // every level and layer
    std::map<std::pair<uint32_t, uint32_t>, VkImageView> attachViews;  // (level, layer)
    uint32_t sampledSlot = 0, storageSlot = 0;
    TextureDesc desc;
};

class VkPipe final : public Pipeline {
public:
    VkPipe(std::shared_ptr<const ShaderModule> m, std::string label, VkPipeline p, bool compute, VkDevice dev,
           uint32_t threads = 0)
        : module_(std::move(m)), label_(std::move(label)), pipe(p), compute(compute), dev_(dev), threads_(threads) {}
    ~VkPipe() override { vkDestroyPipeline(dev_, pipe, nullptr); }
    const std::string& label() const override { return label_; }
    const ShaderModule& module() const override { return *module_; }
    uint32_t groupThreads() const override { return threads_; }
    std::shared_ptr<const ShaderModule> module_;
    std::string label_;
    VkPipeline pipe;
    bool compute;
    VkDevice dev_;
    uint32_t threads_ = 0;
};

// PALLADION_MARKS=1 (watchdog.h, marksAsked): a command buffer's marks. Mark i is a timestamp written once all work
// recorded before it has completed; what the watchdog reads is whether it was written.
struct Marks {
    std::vector<VkQueryPool> pools;  // kMarksPerPool each
    std::vector<std::string> names;  // mark i's work; its size, the marks recorded
    uint64_t leftOut = 0;            // work after the driver refused a further pool
};

// A command pool with one primary command buffer and a small timestamp pool: a list's, or a submission's glue.
struct CmdSet {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkQueryPool queries = VK_NULL_HANDLE;
    VkQueryPool sizes = VK_NULL_HANDLE;  // compacted sizes, made by the first list that asks for one
    Marks* marks = nullptr;  // the set's own, kept with it (~VkBackend frees it); null unless marks are on
};

class VkList final : public NativeList {
public:
    VkList(VkBackend& b, const ListContext& ctx);
    ~VkList() override;
    // Its command set back to the pool, once the device has ended the submission that ran it (VkBackend::complete):
    // its destruction then gives nothing back.
    void giveBack();
    void open(const PassOpen&) override;
    void record(const PassOpen&);
    void fillLives(std::span<const PassOpen::Filled>);
    std::vector<PassOpen::Filled> fillAfter;  // the open pass's (PassOpen)
    void dispatch(Pipeline&, const void*, uint32_t, uint32_t, uint32_t, uint32_t) override;
    void dispatchIndirect(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t) override;
    void draw(Pipeline&, const void*, uint32_t, uint32_t, uint32_t) override;
    void drawIndirect(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t) override;
    void cull(CullFaces) override;
    void drawIndexed(Pipeline&, const void*, uint32_t, const SlotView&, uint64_t, uint32_t, uint32_t) override;
    void buildBottom(std::span<const BottomView>) override;
    void buildTop(const TopView&) override;
    void references(std::span<const StructureView>, std::byte* to) override;
    void compactedSizes(std::span<const StructureView>, const BuildBytes& to) override;
    void compact(const StructureView& from, const StructureView& into) override;
    uint64_t structureHandle(const StructureView&) override;
    // The object over a structure's range, held by the list; null (noted) when the driver refuses one.
    VkStructure* structure(const StructureView&);
    void* native() override { return nativeOpen ? reinterpret_cast<void*>(set.cb) : nullptr; }
    void close() override;
    void end() override;

    void barriers(std::span<const Command>, std::span<const uint64_t> dead, std::span<const uint64_t> begins);
    void bind(VkPipe&, const void* push, uint32_t bytes);
    void mark(const VkPipe&);
    void markIndexed();

    VkBackend& b;
    CmdSet set;
    bool rendering = false, nativeOpen = false, ended = false;
    bool built = false;  // the open pass made or copied structures
    bool tableBound[2] = {false, false};
    VkPipeline bound = VK_NULL_HANDLE;
    std::vector<std::pair<uint32_t, uint32_t>> timestamps;  // (pass, query)
    uint32_t queries = 0;
    uint32_t sizesAsked = 0;                            // of set.sizes
    ListStructures<VkStructure> structures;  // the objects its commands name
    // Marks on only: the open pass, and its indexed draws since the last mark, all of one pipeline (markIndexed).
    uint32_t pass = 0, indexedDraws = 0;
    const VkPipe* indexedPipe = nullptr;
};

class VkBackend final : public BackendImpl {
public:
    ~VkBackend() override;
    bool init(const DeviceOptions&, std::string* error);

    DeviceFacts facts() const override { return facts_; }
    bool guards() const override { return guard; }
    // Of the heap scratch memory comes from. The kinds beside it on the heap are those whose first choice of memory type
    // is there: on a discrete GPU not the staging and readback memory, which is the host's.
    bool tellsMemoryBudget() const override { return tellsBudget; }
    std::optional<MemoryBudget> memoryBudget() override {
        if (!tellsBudget) return std::nullopt;
        const auto heapOf = [&](MemKind k) {
            const uint32_t t = bufferType(k, ~0u);
            return t == ~0u ? ~0u : memProps.memoryTypes[t].heapIndex;
        };
        const uint32_t heap = heapOf(MemKind::Scratch);
        if (heap == ~0u) return std::nullopt;
        VkPhysicalDeviceMemoryBudgetPropertiesEXT bp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        VkPhysicalDeviceMemoryProperties2 mp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
        mp.pNext = &bp;
        vkGetPhysicalDeviceMemoryProperties2(phys, &mp);
        MemoryBudget b{bp.heapBudget[heap], bp.heapUsage[heap], 0, memProps.memoryHeaps[heap].size};
        for (size_t k = 0; k < kMemKinds; ++k) b.kinds |= heapOf(MemKind(k)) == heap ? 1u << k : 0;
        return b;
    }
    bool allocate(MemKind, uint64_t bytes, Allocation& out) override;
    bool allocateTexture(MemKind, const TextureDesc&, Allocation& out) override;
    Serial free(const Allocation&) override;
    ExportFacts exportFacts() const override { return exportFacts_; }
    ExportedPlane exportMemory(const Allocation&) override;
    bool countsReleases() const override { return true; }  // its free releases at once (vkFreeMemory, vkDestroy*)
    void reuseTexture(uint64_t) override;
    std::shared_ptr<NativeUpload> recordUpload(const UploadRec&, std::span<const Command> lowered) override;
    // The head's copies and dependencies (Command::Upload, Command::Barrier) into `cb`.
    void recordCopies(VkCommandBuffer cb, std::span<const Command> cmds, std::span<const UploadRec> ups);
    TextureFootprint footprint(const TextureDesc&) override;
    TextureDesc placedDesc(TextureDesc) const;
    uint64_t placeTexture(const Allocation& arena, uint64_t offset, const TextureDesc&) override;
    uint64_t placeInQueue(const Allocation& arena, uint64_t offset, const TextureDesc&) override;
    void becomesQueue(const Allocation&) override;
    Serial unplaceTexture(uint64_t) override;
    TableIndex tableEntry(const Allocation&) override;
    void releaseTableEntry(TableIndex) override {}  // the texture's own slot, freed with it
    std::unique_ptr<NativeList> list(const ListContext& c) override { return std::make_unique<VkList>(*this, c); }
    StructureSizes structureSizes(const StructureDesc&) const override;
    std::shared_ptr<VkStructure> structureOver(const StructureView&);
    bool suspendsRenderPasses() const override { return true; }  // dynamic rendering's suspending and resuming flags
    void submit(const std::shared_ptr<const SubmissionRec>&) override;
    void drain(Serial) override;
    std::shared_ptr<Pipeline> computePipeline(const ComputePipelineDesc&, std::string& error) override;
    std::shared_ptr<Pipeline> renderPipeline(const RenderPipelineDesc&, std::string& error) override;
    uint64_t textureHandle(uint64_t texture, bool storage) override;
    uint64_t timestamp(const StampKey&) override;
    void shutdown() override;
    void observeDeviceEnds() override;
    bool armNext(Hook h) override {
        std::lock_guard<std::mutex> l(m);
        switch (h) {
            // No driver result reaches the Failed-without-loss path on Vulkan any more (a queue's refusal is a loss): this
            // models Metal's per-command-buffer failure, for the core's path. RefuseSubmission tests Vulkan's own.
            case Hook::FailSubmission: armFail = true; return true;
            case Hook::LoseCompletionSignal: armLose = true; return true;
            case Hook::LoseDevice: armLoseDevice = VK_ERROR_DEVICE_LOST; return true;
            case Hook::LoseDeviceUnknownResult: armLoseDevice = VK_ERROR_UNKNOWN; return true;
            case Hook::RefuseSubmission: armRefuse = true; return true;
            case Hook::LoseObservedEnd:  // only with the observer on: it is the one that would see it
                if (!observerOn.load()) return false;
                armObservedLoss = true;
                return true;
            case Hook::LoseCounterRead: armCounterLoss = true; return true;
            case Hook::FailTextureView: armViewFail = true; return true;
            case Hook::FailStructure:
                if (!facts_.rays.enabled) return false;
                armStructureFail = true;
                return true;
            case Hook::DropFeedback: return false;  // Metal's: Vulkan has no commit feedback
            case Hook::ThrowSubmission: armThrow = true; return true;
            case Hook::DropSubmission: return false;  // the trace device's
            case Hook::ThrowSubmissionAfterCommit: return false;  // Metal's
            case Hook::PoolAllocatorBeforeItsCommandBuffers: return false;  // Metal's
        }
        return false;
    }
    uint64_t fullBarriers() const override { return full.load(); }
    uint64_t bufferAddress(uint64_t buffer) override {
        VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
        ai.buffer = reinterpret_cast<VkBuffer>(buffer);
        return buffer ? vkGetBufferDeviceAddress(dev, &ai) : 0;
    }
    std::string manifest() const override { return manifest_; }
    ValidationState validationState() const override { return validationRead; }
    CacheStats cacheStats() const override {
        CacheStats c;
        c.hits = cacheHits.load(), c.misses = cacheMisses.load(), c.offeredMisses = offeredMisses.load();
        c.frontEnds = frontEnds.load(), c.frontEndNs = frontEndNs.load();
        c.hitBuilds = hitBuilds.load(), c.hitBuildNs = hitBuildNs.load();
        c.missBuilds = missBuilds.load(), c.missBuildNs = missBuildNs.load();
        c.driverNs = driverNs.load();
        c.initialReported = true, c.initialBytes = cacheOffered.load(), c.initialHeldBytes = cacheHeld.load();
        c.initialAccepted = c.initialBytes && !cacheRefused.load();
        return c;
    }
    uint64_t submissionTimingWork() const override { return timingWork.load(); }
    const void* nativeHandles() const override { return &handles_; }

    // Shared with the lists. A texture's id is its VkTex's address, so a list finds it without a lock (NX3); the core
    // names a texture only while it lives.
    static VkTex* tex(uint64_t id) { return reinterpret_cast<VkTex*>(id); }
    VkImageView attachView(VkTex&, uint32_t level, uint32_t layer);
    CmdSet takeSet();
    void giveSet(CmdSet);
    // PALLADION_GPU_FIGURES=1 (watchdog.h, figuresAsked), where the driver has VK_KHR_pipeline_executable_properties.
    bool figuresOn = false;
    void printFigures(VkPipeline, const ShaderModule&, size_t bytes, const std::string& what, uint64_t ns) const;
    bool marksOn = false;  // PALLADION_MARKS=1, on a device that can (init)
    // Marks the work recorded into `s` so far. Only where marksOn: a caller asks first, so that no name is made for
    // nothing.
    void mark(const CmdSet& s, std::string name);
    void recordBarrier(VkCommandBuffer, const Barrier&, std::span<const uint64_t> dead = {});
    // A validation message. One raised while the device opens, before the core exists, is counted against the first
    // submission; one raised as it closes, after the core has gone (what vkDestroyDevice finds), has nothing to count
    // it and goes to stderr.
    // A validation error as the core counts it (Incident: domain Validation, its message id's number and name).
    struct Message {
        std::string text, idName;
        int32_t id = 0;
    };
    void message(Message msg);
    // A validation error's message id, kept beside its text (validationErrorIds), before the text is raised.
    void keepErrorId(const char* id) {
        std::lock_guard<std::mutex> l(idsM);
        if (errorIds.size() < 16) errorIds.emplace_back(id);
    }
    std::vector<std::string> validationErrorIds() const override {
        std::lock_guard<std::mutex> l(idsM);
        return errorIds;
    }
    mutable std::mutex idsM;
    std::vector<std::string> errorIds;  // under idsM
    static Incident incidentOf(const Message& msg) {
        Incident e;
        e.source = IncidentSource::Validation, e.domain = IncidentDomain::Validation;
        e.code = msg.id, e.codeName = msg.idName, e.text = msg.text;
        return e;
    }
    void raiseNow(Message msg) {
        if (core) return core->raise(incidentOf(msg));
        std::lock_guard<std::mutex> l(m);
        if (stopping) {
            std::fprintf(stderr, "palladion gpu: after the device closed: %s\n", msg.text.c_str());
            return;
        }
        early.push_back(std::move(msg));
    }
    std::vector<Message> early;

    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkPhysicalDeviceProperties props{};
    VkPhysicalDeviceMemoryProperties memProps{};
    bool tellsBudget = false;  // VK_EXT_memory_budget
    VkDescriptorSetLayout tableLayout = VK_NULL_HANDLE;
    VkDescriptorPool tablePool = VK_NULL_HANDLE;
    std::array<VkSampler, kSamplers> samplers{};
    VkDescriptorSet tableSet = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipelineCache cache = VK_NULL_HANDLE;
    VkSemaphore timeline = VK_NULL_HANDLE;
    ExportFacts exportFacts_;                    // whether MemKind::Surface buffers are exportable
    PFN_vkGetMemoryFdKHR getMemoryFd = nullptr;  // set exactly when they are
    std::string cacheDir;  // where each pipeline's file is; empty: none is kept
    std::atomic<uint64_t> cacheHits{0}, cacheMisses{0}, offeredMisses{0}, full{0};
    // testkit::CacheStats' costs. A shader module is made for each pipeline and destroyed once it is made (it is not
    // kept), so the front end counts per pipeline here, per module on Metal. The creation feedback is read only when its
    // valid bit is set: without it a pipeline counts as a miss and adds nothing to driverNs, so a driver that reports
    // none reads as 0, not reported, never as free. The hit bit is the application's pipeline cache; a driver's own
    // disk cache shows as a miss with a small duration, and driverNs is the figure that exposes it.
    std::atomic<uint64_t> frontEnds{0}, frontEndNs{0}, hitBuilds{0}, hitBuildNs{0}, missBuilds{0}, missBuildNs{0};
    std::atomic<uint64_t> driverNs{0};
    // testkit::CacheStats' initial fields: the files' bytes offered to the driver, their caches' sizes once made, and
    // how many it did not take.
    std::atomic<uint64_t> cacheOffered{0}, cacheHeld{0}, cacheRefused{0};
    // One pipeline's own cache, while it is made (DeviceOptions::pipelineCache). Without such a directory it is the device's,
    // which lasts as long as that and is written nowhere.
    void countKept(const KeptPipeline& k) { cacheOffered += k.offered(), cacheHeld += k.held(), cacheRefused += k.refused(); }
    // Times the module's creation, the pipeline's and the driver's own figure for it.
    VkShaderModule timedModule(std::span<const uint8_t> code);
    void countBuild(uint64_t t0, const VkPipelineCreationFeedback& fb);
    // Whether the pipeline cache had it, as far as the driver says.
    void countLookup(const VkPipelineCreationFeedback& fb, const KeptPipeline& k) {
        const bool said = fb.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT;
        const bool hit = said && (fb.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT);
        if (said && !cacheDir.empty()) ++(hit ? cacheHits : cacheMisses), offeredMisses += !hit && k.offered();
    }
    RayCalls ray;
    Moat moat;
    VkBuffer emptyAt(uint64_t at, uint64_t bytes, uint64_t* got = nullptr);  // at: 0 for where the driver likes
    void coverPlace(uint64_t from, uint64_t to);                             // these three under moat.m
    uint64_t takePlace(uint64_t bytes);
    void givePlace(uint64_t at, uint64_t bytes);
    void openMoat(uint64_t held, uint64_t largest);
    double tsPeriod = 1.0;
    bool validation = false;
    bool guard = false;                      // DeviceOptions::guard: exact buffers, a gap past each (makeBuffer)
    bool guardCounted = false;               // among guardedDevices, whose fences the limit on open files holds
    std::string allowGuardFiles();
    bool submissionTiming = false;           // DeviceOptions::submissionTiming
    uint32_t queriesPerList = 0;             // DeviceOptions::timestampsPerList
    bool poison = false;                     // DeviceOptions::poison: GPU-only buffers keep a host view (makeBuffer)
    bool fillsLives = false;                 // DeviceOptions::fillLives
    std::atomic<uint64_t> timingWork{0};     // submissions recorded with timing work of their own
    ValidationState validationRead;

private:
    uint32_t memoryType(uint32_t bits, std::initializer_list<VkMemoryPropertyFlags> prefs) const;
    uint32_t bufferType(MemKind, uint32_t bits) const;  // the memory type a buffer of the kind takes among `bits`
    bool makeBuffer(MemKind, uint64_t bytes, VkBuf& out);
    void destroyBuffer(VkBuf&);
    uint32_t takeSlot();
    void writeSlot(uint32_t slot, VkDescriptorType, VkImageView);
    bool makeTexture(const TextureDesc&, VkDeviceMemory mem, uint64_t offset, VkTex& t, bool shares = false);
    bool takeShare(const VkMemoryRequirements&, uint32_t type, VkTex& t);
    void giveShare(VkTex& t);  // its image is destroyed
    std::mutex footprintsM;    // no other lock is taken under it
    std::map<std::array<uint32_t, 7>, TextureFootprint> footprints;
    std::mutex blocksM;        // no other lock is taken under it
    std::list<TexBlock> blocks;
    // A texture makeTexture made and then refused (its view, or the table full): undone at once, or, when the caller
    // holds a lock of the layer's (a placement inside the core's record), kept and undone at the backend's next free or
    // at the close: no driver call is made under a layer lock that need not be, and its image goes before any memory
    // is freed (the arena it is bound to among them).
    void undoMade(VkTex& t);
    void undoKept();  // without `m`: what undoMade and undoPieces kept
    std::vector<VkTex> undoLater;  // under m
    // A refused arena's pieces that were made: freed, or under the core's lock kept until the next free or make outside it.
    void undoPieces(std::vector<VkDeviceMemory>& pieces);
    std::vector<VkDeviceMemory> piecesLater;  // under m
    void destroyTexture(VkTex&);
    void complete();  // the completion thread
    void watch();     // the watchdog thread
    void reportMarks();
    void readMarks(const std::function<void(std::string)>& say);

    DeviceFacts facts_;
    std::string manifest_;
    VulkanHandles handles_;
    // `m` guards the backend's maps and flights, and is held only for their own operations: never across a driver call
    // that makes or frees memory, a queue submission or a call into the core. setsM (the free command sets), tableM
    // (the table's slots and descriptor writes) and viewsM (attachment views) are leaves of their own, so that a list
    // recorded on any thread takes no lock a submission, an allocation or the completion thread holds while it works.
    // structuresM (the structures' objects) is another.
    mutable std::mutex m, setsM, tableM, viewsM, structuresM;
    std::unordered_map<VkBuffer, BufferStructures<VkStructure>> structures;  // under structuresM
    uint64_t structureUses = 0;                                 // under structuresM: BufferStructures::Entry::used
    std::atomic<uint64_t> nextId{0};
    std::unordered_map<uint64_t, VkBuf> buffers;  // by allocation id
    std::unordered_map<uint64_t, std::unique_ptr<VkTex>> textures;  // by texture id (its address)
    // Images created (or kept and bound again) since the last submission, moved to GENERAL at its head, whoever's that
    // submission is. Each entry carries the memory the image is bound to, published with the image's `textures` entry
    // under one hold of `m`, so a submission that takes it knows what its head names.
    struct InitEntry {
        VkImage image = VK_NULL_HANDLE;
        VkImageAspectFlags aspect = 0;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };
    std::vector<InitEntry> pendingInit;
    // What the heads of submissions not yet ended initialise, by serial: taken from pendingInit at the swap. No record
    // of the core's holds these images (they were new when the submission was made), so the backend does: a free that
    // names one, its memory, or an arena with one in it, answers the serial instead (BackendImpl::free). Dropped once
    // the timeline shows the submission ended, before the core is told.
    struct InitPin {
        Serial serial = 0;
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
    };
    std::vector<InitPin> initPins;
    // Under m: the last outstanding submission whose head initialises `img`, or an image in `memory` (0: none).
    Serial pinnedImage(VkImage img) const {
        Serial s = 0;
        for (const InitPin& p : initPins)
            if (p.image == img) s = std::max(s, p.serial);
        return s;
    }
    Serial pinnedMemory(VkDeviceMemory memory) const {
        Serial s = 0;
        if (memory)
            for (const InitPin& p : initPins)
                if (p.memory == memory) s = std::max(s, p.serial);
        return s;
    }
    void unpin(Serial through) {  // under m
        std::erase_if(initPins, [&](const InitPin& p) { return p.serial <= through; });
    }
    uint32_t slotCap = 0;
    IndexPool freeSlots{"vulkan descriptor slots"};  // under tableM; slot 0 is none (src/pools.h)
    uint32_t imageTypeBits = ~0u;
    struct SetKey {  // a set by its command pool, which it never changes
        uint64_t operator()(const CmdSet& s) const {
            if constexpr (std::is_pointer_v<VkCommandPool>) return uint64_t(reinterpret_cast<uintptr_t>(s.pool));
            else return uint64_t(s.pool);
        }
    };
    HandlePool<CmdSet, SetKey> freeSets{"vulkan command sets"};  // under setsM (src/pools.h)
    struct Flight {
        Serial serial = 0;
        std::shared_ptr<const SubmissionRec> rec;
        std::vector<CmdSet> glue;
        VkQueryPool timing = VK_NULL_HANDLE;  // the submission's GPU interval: queries 0 (its start) and 1 (its end)
        bool fail = false, lose = false;
        VkResult loseDevice = VK_SUCCESS;  // testing (LoseDevice): the wait's result taken as this one completes
        std::string what;  // a failure's verdict
    };
    std::deque<Flight> flights;
    std::map<StampKey, uint64_t> stampsDone;
    bool armFail = false, armLose = false, armRefuse = false;
    bool armThrow = false;  // testing (Hook::ThrowSubmission): submit throws before its batch reaches the queue
    VkResult armLoseDevice = VK_SUCCESS;
    std::atomic<Serial> doneSerial{0};
    std::condition_variable cv;
    bool stopping = false;
    std::thread completer, watchdog;
    // The watchdog's own: it waits on these, never on `m`, so the path that decides to abort takes no lock the completion
    // thread or a submitter can hold.
    std::mutex watchM;
    std::condition_variable watchCv;
    bool watchStop = false;
    // The observer of device ends (observeDeviceEnds; the instrumented arm): a thread that only waits on the timeline
    // and stamps the host clock as each serial's value arrives. It takes no lock of the layer's and calls nothing of
    // the core, so a submission's end is known while the completion thread runs a hook; the completion thread reads
    // the stamp. Off unless asked, so a timed arm carries no extra wake per submission.
    // Its stamps (EndStamps: a missing, overwritten or half-written stamp reads as no host end). 4,096 serials: far
    // above what is outstanding at once (frames in flight times their submissions, with marks).
    EndStamps<4096> endStamps;
    // It waits on the timeline alone (level-triggered: no wake can be lost between a submit and its wait), so submit
    // carries nothing of it.
    std::atomic<bool> observerOn{false}, obsStop{false};
    std::atomic<bool> armObservedLoss{false};  // testing (Hook::LoseObservedEnd): the observer's next wait fails
    std::atomic<bool> armViewFail{false};  // testing (Hook::FailTextureView): the next view creation fails (a texture's
                                           // or an attachment's)
    std::atomic<bool> armStructureFail{false};  // testing (Hook::FailStructure): the next structure's object
    std::atomic<bool> armCounterLoss{false};   // testing (Hook::LoseCounterRead): the watchdog's next read fails
    std::mutex obsM;  // starting and joining it
    std::thread observer;
    void observe();
    uint64_t endedOnHost(Serial serial) const { return endStamps.get(serial); }
};

// ---------------------------------------------------------------------------------------------------------------------
// Validation messages
// ---------------------------------------------------------------------------------------------------------------------

struct HeldMessages {
    explicit HeldMessages(VkBackend& b) : b_(b), prev_(tlHeld) { tlHeld = this; }
    ~HeldMessages() {
        tlHeld = prev_;
        for (auto& t : held) b_.message(std::move(t));  // to an outer hold, or to the core
    }
    HeldMessages(const HeldMessages&) = delete;
    HeldMessages& operator=(const HeldMessages&) = delete;
    std::vector<VkBackend::Message> held;

private:
    VkBackend& b_;
    HeldMessages* prev_;
};

void VkBackend::message(Message msg) {
    if (tlHeld) return tlHeld->held.push_back(std::move(msg)), void();
    raiseNow(std::move(msg));
}

VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT,
                                         const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    if (!(sev & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) || !data || !data->pMessage) return VK_FALSE;
    std::string text = "vulkan validation: ";
    text += data->pMessage;
    auto* b = static_cast<VkBackend*>(user);
    b->keepErrorId(data->pMessageIdName ? data->pMessageIdName : "");
    b->message({std::move(text), data->pMessageIdName ? data->pMessageIdName : "", data->messageIdNumber});
    return VK_FALSE;
}

// ---------------------------------------------------------------------------------------------------------------------
// Opening
// ---------------------------------------------------------------------------------------------------------------------

// The guarded devices alive in the process, and the hold under which one is counted and the limit raised for it.
std::mutex guardFilesM;
uint64_t guardedDevices = 0;

// Lets the process open what the layer will for this device and the guarded ones beside it (guard_layer.h), or says why
// it may not.
std::string VkBackend::allowGuardFiles() {
    std::lock_guard<std::mutex> l(guardFilesM);
    rlimit now{};
    if (getrlimit(RLIMIT_NOFILE, &now) != 0) return "DeviceOptions::guard: the limit on open files cannot be read";
#ifdef __APPLE__
    const char* const files = "/dev/fd";
#else
    const char* const files = "/proc/self/fd";
#endif
    std::error_code ec;
    uint64_t open = 0;
    for (auto it = std::filesystem::directory_iterator(files, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        ++open;
    const uint64_t need = guardFiles(open, guardedDevices + 1);
    const FileLimit to = guardFileLimit(need, now.rlim_cur, now.rlim_max);
    if (!to.refusal.empty()) return to.refusal;
    if (to.soft != now.rlim_cur) {
        now.rlim_cur = rlim_t(to.soft);
        if (setrlimit(RLIMIT_NOFILE, &now) != 0)
            return "DeviceOptions::guard: the limit on open files cannot be raised to " + std::to_string(need);
    }
    ++guardedDevices, guardCounted = true;
    return {};
}

bool VkBackend::init(const DeviceOptions& opt, std::string* error) {
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    uint32_t n = 0;
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> layers(n);
    vkEnumerateInstanceLayerProperties(&n, layers.data());
    bool haveValidation = false;
    uint32_t layerVersion = 0;
    for (auto& l : layers)
        if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) haveValidation = true, layerVersion = l.specVersion;
    if (opt.validation && !haveValidation) return fail("validation asked for, and VK_LAYER_KHRONOS_validation is not found");
    // The guard is the layer's: it checks each address a shader uses against the buffers there are.
    if (opt.guard && !opt.validation) return fail("DeviceOptions::guard needs DeviceOptions::validation on Vulkan: the layer makes the checks");
    validation = opt.validation, guard = opt.guard;
    submissionTiming = opt.submissionTiming, queriesPerList = std::max(2u, opt.timestampsPerList);
    poison = opt.poison;
    fillsLives = opt.fillLives.has_value();
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> iexts(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, iexts.data());
    auto hasInstanceExt = [&](const char* e) {
        for (auto& x : iexts)
            if (std::strcmp(x.extensionName, e) == 0) return true;
        return false;
    };
    std::vector<const char*> ilayers, iext, portability;
    if (validation) {
        ilayers.push_back("VK_LAYER_KHRONOS_validation");
        iext.push_back(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);  // the layer's own: carries its settings (below)
    }
    const bool debugUtils = hasInstanceExt(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (guard) {
        vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &n, nullptr);
        std::vector<VkExtensionProperties> own(n);
        vkEnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation", &n, own.data());
        const bool settings = std::ranges::any_of(
            own, [](const auto& x) { return std::strcmp(x.extensionName, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME) == 0; });
        if (const std::string why = guardLayerRefusal(layerVersion, settings, debugUtils); !why.empty()) return fail(why);
    }
    if (debugUtils) iext.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    VkInstanceCreateFlags iflags = 0;
    if (hasInstanceExt(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        iext.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        portability.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        iflags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    pinDrivers(iflags, portability);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "palladion";
    app.apiVersion = VK_API_VERSION_1_3;
    VkValidationFeatureEnableEXT enables[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
    VkValidationFeaturesEXT vf{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
    vf.enabledValidationFeatureCount = 1;
    vf.pEnabledValidationFeatures = enables;
    // Synchronisation validation sees a shader's access through a classic descriptor only with its shader-access
    // heuristic on (C1's ruling: on wherever synchronisation validation is), and its per-id message limit is off, so a
    // run whose later reports were dropped cannot look clean.
    const VkBool32 on = VK_TRUE, off = VK_FALSE;
    const VkLayerSettingEXT settings[] = {
        {"VK_LAYER_KHRONOS_validation", "syncval_shader_accesses_heuristic", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on},
        {"VK_LAYER_KHRONOS_validation", "enable_message_limit", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &off},
        // The guard (the first two settings only without it). Of what the layer instruments, the addresses are the
        // guard's, and with them the counts and indices a buffer gives an indirect or an indexed draw. The rest is off:
        // it costs time in every shader and answers other questions.
        {"VK_LAYER_KHRONOS_validation", "gpuav_enable", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on},
        // An access that fails its check is not made: it is reported, where a CPU driver's would end the process first.
        {"VK_LAYER_KHRONOS_validation", "gpuav_safe_mode", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on},
        {"VK_LAYER_KHRONOS_validation", "gpuav_buffer_address_oob", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on},
        {"VK_LAYER_KHRONOS_validation", "gpuav_descriptor_checks", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &off},
        {"VK_LAYER_KHRONOS_validation", "gpuav_post_process_descriptor_indexing", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &off},
        {"VK_LAYER_KHRONOS_validation", "gpuav_shader_sanitizer", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &off},
        {"VK_LAYER_KHRONOS_validation", "gpuav_shared_memory_data_race", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &off}};
    VkLayerSettingsCreateInfoEXT ls{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT};
    ls.settingCount = guard ? uint32_t(std::size(settings)) : 2;
    ls.pSettings = settings;
    VkDebugUtilsMessengerCreateInfoEXT mi{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
    mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
    mi.pfnUserCallback = onMessage;
    mi.pUserData = this;
    if (validation) {
        vf.pNext = &ls;
        ls.pNext = debugUtils ? &mi : nullptr;
    }
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.flags = iflags;
    ici.pApplicationInfo = &app;
    ici.enabledLayerCount = uint32_t(ilayers.size());
    ici.ppEnabledLayerNames = ilayers.data();
    ici.enabledExtensionCount = uint32_t(iext.size());
    ici.ppEnabledExtensionNames = iext.data();
    ici.pNext = validation ? static_cast<void*>(&vf) : (debugUtils ? static_cast<void*>(&mi) : nullptr);
    if (vkCreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) return fail("no Vulkan instance");
    {
        // What validation the instance has: the layers it was created with, and any the loader adds from the
        // environment (it enables those without the application naming them). The loader exposes no query of an
        // instance's enabled layers, so the environment is read as the loader reads it: VK_INSTANCE_LAYERS is a list
        // of names, VK_LOADER_LAYERS_ENABLE a list of globs ("*", "VK_LAYER_KHRONOS_*", "*validation"), each matched
        // against the Khronos layer's name. A layer an implicit-layer manifest enables is not read.
        std::string layers;
        for (const char* l : ilayers) layers += std::string(layers.empty() ? "" : ",") + l;
        bool fromEnv = false;
        std::string env;
        const auto names = [](const std::string& v) {
            std::vector<std::string> out;
            size_t a = 0;
            while (a <= v.size()) {
                const size_t b = v.find_first_of(",:;", a);
                out.push_back(v.substr(a, b == std::string::npos ? std::string::npos : b - a));
                if (b == std::string::npos) break;
                a = b + 1;
            }
            return out;
        };
        if (const char* v = std::getenv("VK_INSTANCE_LAYERS"); v && *v) {
            env += std::string("VK_INSTANCE_LAYERS=") + v;
            for (const std::string& n : names(v)) fromEnv |= n == "VK_LAYER_KHRONOS_validation";
        }
        if (const char* v = std::getenv("VK_LOADER_LAYERS_ENABLE"); v && *v) {
            env += std::string(env.empty() ? "" : "; ") + "VK_LOADER_LAYERS_ENABLE=" + v;
            for (const std::string& n : names(v))
                fromEnv |= !n.empty() && fnmatch(n.c_str(), "VK_LAYER_KHRONOS_validation", 0) == 0;
        }
        validationRead.api = validation || fromEnv;
        validationRead.detail = "instance layers [" + layers + "]" + (env.empty() ? "" : "; " + env);
    }
    if (debugUtils) {
        auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT"));
        if (create) create(instance, &mi, nullptr, &messenger);
    }

    // The device: the adapter named, or the best of Vulkan 1.3 or later (a discrete GPU first). A CPU device is taken
    // only by name (residue 15: the layer never falls to one).
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    vkEnumeratePhysicalDevices(instance, &n, devices.data());
    int best = -1, bestScore = -1;
    for (uint32_t i = 0; i < n; ++i) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devices[i], &p);
        int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                    : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                    : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0
                                                                  : 1;
        if (p.apiVersion < VK_API_VERSION_1_3) score = -1;
        if (!opt.adapter.empty()) score = std::strstr(p.deviceName, opt.adapter.c_str()) ? 1 : -1;
        else if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) score = -1;
        if (score > bestScore) bestScore = score, best = int(i);
    }
    if (best < 0)
        return fail(opt.adapter.empty() ? "no Vulkan 1.3 GPU" : "no Vulkan 1.3 device named '" + opt.adapter + "'");
    phys = devices[size_t(best)];

    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> dexts(n);
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, dexts.data());
    auto hasExt = [&](const char* e) {
        for (auto& x : dexts)
            if (std::strcmp(x.extensionName, e) == 0) return true;
        return false;
    };
    const bool mutableExt = hasExt(VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME);
    const bool unifiedExt = hasExt(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
    const bool budgetExt = hasExt(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    const bool portabilitySubset = hasExt("VK_KHR_portability_subset");
    // Rays (RayFacts): the extensions; VK_KHR_deferred_host_operations is only what the first of them requires.
    const char* const rayExts[] = {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
                                   VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};
    const bool haveRayExts = hasExt(rayExts[0]) && hasExt(rayExts[1]) && hasExt(rayExts[2]);

    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceVulkan11Properties p11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceVulkan13Properties p13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES};
    VkPhysicalDeviceProperties2 props2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props2.pNext = &driver;
    driver.pNext = &p11;
    p11.pNext = &p12;
    p12.pNext = &p13;
    VkPhysicalDeviceAccelerationStructurePropertiesKHR pRay{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
    if (haveRayExts) p13.pNext = &pRay;
    vkGetPhysicalDeviceProperties2(phys, &props2);
    props = props2.properties;
    vkGetPhysicalDeviceMemoryProperties(phys, &memProps);

    Feats have;
    have.chain(mutableExt, unifiedExt, haveRayExts);
    vkGetPhysicalDeviceFeatures2(phys, &have.f2);
    Feats want;
    const bool canRay = haveRayExts && have.structures.accelerationStructure && have.rayQuery.rayQuery;
    const bool rays = canRay && opt.rays;
    want.chain(mutableExt, unifiedExt && have.uni.unifiedImageLayouts, rays);
    if (rays) want.structures.accelerationStructure = want.rayQuery.rayQuery = VK_TRUE;
    std::string missing;
    bool all = true;
    for (const Feature& f : kFeatures) {
        const bool present = (std::strcmp(f.name, "mutableDescriptorType") != 0 || mutableExt) && *f.at(have) == VK_TRUE;
        if (f.core && !present) missing += std::string(missing.empty() ? "" : ", ") + f.name, all = false;
        if (f.core || (f.enable && present)) *f.at(want) = VK_TRUE;
    }
    if (unifiedExt && have.uni.unifiedImageLayouts) want.uni.unifiedImageLayouts = VK_TRUE;

    // The queue: one family with graphics and compute (one queue in M2; the transfer queue is M4's).
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, nullptr);
    std::vector<VkQueueFamilyProperties> qf(n);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &n, qf.data());
    family = n;
    bool transferFamily = false;
    for (uint32_t i = 0; i < n; ++i) {
        if (family == n && (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) family = i;
        if ((qf[i].queueFlags & VK_QUEUE_TRANSFER_BIT) && !(qf[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)))
            transferFamily = true;
    }
    if (family == n) return fail(std::string("no graphics and compute queue on ") + props.deviceName);
    // The facts (NX8), and the manifest.
    DeviceFacts& F = facts_;
    F.backend = Backend::Vulkan;
    F.adapter = props.deviceName;
    F.driver = std::string(driver.driverName) + " " + driver.driverInfo;
    F.apiVersion = props.apiVersion;
    F.vendorId = props.vendorID;
    // An Apple GPU underneath, where the hang rule binds: Apple's vendor id, or KosmicKrisp (Metal underneath) whatever
    // vendor id it reports, or an adapter named as Apple's.
    F.appleGpu = props.vendorID == kAppleVendorId || driver.driverID == VK_DRIVER_ID_MESA_KOSMICKRISP ||
                 std::strncmp(props.deviceName, "Apple", 5) == 0;
    F.requiredFeatures = all && mutableExt;
    F.executor = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? Executor::Cpu
                 : driver.driverID == VK_DRIVER_ID_MESA_KOSMICKRISP ? Executor::Translated
                                                                    : Executor::Hardware;
    uint64_t localHeap = 0, mappedLocal = 0;
    bool allLocal = true;
    for (uint32_t h = 0; h < memProps.memoryHeapCount; ++h) {
        if (memProps.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            localHeap = std::max<uint64_t>(localHeap, memProps.memoryHeaps[h].size);
        else
            allLocal = false;
    }
    for (uint32_t t = 0; t < memProps.memoryTypeCount; ++t) {
        const auto fl = memProps.memoryTypes[t].propertyFlags;
        if ((fl & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && (fl & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
            mappedLocal = std::max<uint64_t>(mappedLocal, memProps.memoryHeaps[memProps.memoryTypes[t].heapIndex].size);
    }
    F.unifiedMemory = allLocal || props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ||
                      props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    F.deviceLocalMapped = mappedLocal >= localHeap && localHeap > 0;
    F.deviceLocalMappedBytes = mappedLocal;
    F.transferQueue = transferFamily;
    F.subgroupSize = p11.subgroupSize;
    F.sampleCounts = 0;
    for (uint32_t b = 0; b < 7; ++b)
        if (props.limits.framebufferColorSampleCounts & (1u << b)) F.sampleCounts |= 1u << b;
    {
        // MsaaFacts: one query each, of exactly the image imageInfo makes for that use (VkSampleCountFlagBits are the
        // masks' bits). A query the driver refuses states nothing.
        const auto counts = [&](Format f, uint32_t usage) -> uint32_t {
            TextureDesc d;
            d.format = f, d.width = d.height = 1, d.usage = usage;
            const VkImageCreateInfo ci = imageInfo(d);
            VkImageFormatProperties ip{};
            if (vkGetPhysicalDeviceImageFormatProperties(phys, ci.format, ci.imageType, ci.tiling, ci.usage, ci.flags,
                                                         &ip) != VK_SUCCESS)
                return 0;
            return uint32_t(ip.sampleCounts) & 0x7Fu;
        };
        F.msaa.targetDepth32Float = counts(Format::Depth32Float, kTexDepthTarget);
        F.msaa.sampledTargetRGBA16Float = counts(Format::RGBA16Float, kTexColorTarget | kTexSampled);
        F.msaa.sampledTargetR32Uint = counts(Format::R32Uint, kTexColorTarget | kTexSampled);
        F.msaa.sampledTargetDepth32Float = counts(Format::Depth32Float, kTexDepthTarget | kTexSampled);
        F.msaa.standardSampleLocations = props.limits.standardSampleLocations == VK_TRUE;
    }
    F.rays.supported = canRay;
    if (rays) {
        F.rays.enabled = true;
        // A structure's offset in its buffer (VkAccelerationStructureCreateInfoKHR::offset); slots are placed so
        // (kAlign) and components start a buffer. A scratch's alignment is at most as much (the limit's bound).
        F.rays.structureAlign = 256;
        F.rays.scratchAlign = std::max(4u, pRay.minAccelerationStructureScratchOffsetAlignment);
        F.rays.instanceBytes = sizeof(VkAccelerationStructureInstanceKHR);
        // lavapipe (Mesa 25.3) loses other instances beside one that has no structure, or no bit in its mask.
        F.rays.absentInstances = driver.driverID != VK_DRIVER_ID_MESA_LLVMPIPE;
        F.rays.maxGeometries = uint32_t(std::min<uint64_t>(pRay.maxGeometryCount, ~0u));
        F.rays.maxTriangles = pRay.maxPrimitiveCount;
        F.rays.maxInstances = pRay.maxInstanceCount;
        F.rays.setTransforms = true;
    }
    // Surfaces another API reads (export.h): the buffers makeBuffer makes for them, exportable as opaque descriptors.
    if (hasExt(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME)) {
        VkPhysicalDeviceExternalBufferInfo bi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO};
        bi.usage = kBufferUsage;
        bi.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
        VkExternalBufferProperties bp{VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES};
        vkGetPhysicalDeviceExternalBufferProperties(phys, &bi, &bp);
        exportFacts_.surfaces =
            bp.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT;
        std::copy(p11.deviceUUID, p11.deviceUUID + VK_UUID_SIZE, exportFacts_.deviceUuid.begin());
    }
    F.encoderInterop = props.vendorID == 0x10DE && exportFacts_.surfaces ? kInteropNvenc : 0;
    // KosmicKrisp's timestamps do not bracket the work (cpp/rhi measured it): a device of an Apple GPU reports none.
    F.timestamps = props.limits.timestampComputeAndGraphics && qf[family].timestampValidBits > 0 && !F.appleGpu;
    if (marksAsked()) {
        // A mark's query is reset on the host: a reset recorded in the command buffer would not have run where the
        // device stalled before it, and the query would still read as its last use left it, written.
        marksOn = F.timestamps && have.f12.hostQueryReset;
        if (marksOn) want.f12.hostQueryReset = VK_TRUE;
        else std::fprintf(stderr, "[gpu][vulkan] marks: PALLADION_MARKS is ignored: %s has no timestamps that tell what "
                                  "has ended, or no hostQueryReset\n", props.deviceName);
    }
    tsPeriod = props.limits.timestampPeriod;
    F.shaderFloat16 = have.f12.shaderFloat16 == VK_TRUE;
    F.roundingModeRTEFloat16 = p12.shaderRoundingModeRTEFloat16 == VK_TRUE;
    F.denormPreserveFloat16 = p12.shaderDenormPreserveFloat16 == VK_TRUE;
    F.limits.maxSlotBytes = std::min<uint64_t>(p11.maxMemoryAllocationSize, p13.maxBufferSize);
    F.limits.textureBorder = opt.textureBorder.value_or(props.vendorID == 0x10DE ? uint64_t(1) << 32 : 0);
    F.limits.maxTextureExtent = props.limits.maxImageDimension2D;
    for (int i = 0; i < 3; ++i) F.limits.maxDispatch[i] = props.limits.maxComputeWorkGroupCount[i];
    F.limits.maxDrawIndexValue = want.f2.features.fullDrawIndexUint32
                                     ? kMaxDrawIndexValue
                                     : std::min(props.limits.maxDrawIndexedIndexValue, kMaxDrawIndexValue);
    F.limits.timestampsPerSubmission = F.timestamps ? queriesPerList : 0;
    F.limits.timestampsInFlight = F.timestamps ? 1024 : 0;
    F.limits.memoryBudget = localHeap;  // never the budget extension's reading: it is of one moment (memoryBudget())
    uint64_t budgetNow = 0;
    if (budgetExt) {
        tellsBudget = true;
        VkPhysicalDeviceMemoryBudgetPropertiesEXT bp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        VkPhysicalDeviceMemoryProperties2 mp2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2};
        mp2.pNext = &bp;
        vkGetPhysicalDeviceMemoryProperties2(phys, &mp2);
        for (uint32_t h = 0; h < memProps.memoryHeapCount; ++h)
            if (memProps.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                budgetNow = std::max<uint64_t>(budgetNow, bp.heapBudget[h]);
    }
    {
        std::ostringstream o;
        o << "{\"backend\":\"vulkan\",\"adapter\":\"" << jsonEscape(F.adapter) << "\",\"driver\":\""
          << jsonEscape(F.driver) << "\",\"api\":\"" << VK_API_VERSION_MAJOR(props.apiVersion) << "."
          << VK_API_VERSION_MINOR(props.apiVersion) << "." << VK_API_VERSION_PATCH(props.apiVersion)
          << "\",\"vendor\":" << props.vendorID << ",\"executor\":\""
          << (F.executor == Executor::Cpu ? "cpu" : F.executor == Executor::Translated ? "translated" : "hardware")
          << "\",\"features\":{";
        bool first = true;
        for (const Feature& f : kFeatures) {
            const bool present = (std::strcmp(f.name, "mutableDescriptorType") != 0 || mutableExt) && *f.at(have) == VK_TRUE;
            o << (first ? "" : ",") << "\"" << f.name << "\":" << (present ? "true" : "false");
            first = false;
        }
        o << "},\"vulkan_core\":[";
        first = true;
        for (const Feature& f : kFeatures)
            if (f.core) o << (first ? "" : ",") << "\"" << f.name << "\"", first = false;
        o << "],\"extensions\":{";
        const char* exts[] = {VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME, VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME,
                              VK_EXT_MEMORY_BUDGET_EXTENSION_NAME, VK_EXT_EXTERNAL_MEMORY_HOST_EXTENSION_NAME,
                              VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
                              "VK_EXT_descriptor_heap", "VK_KHR_portability_subset", rayExts[0], rayExts[1]};
        first = true;
        for (const char* e : exts) o << (first ? "" : ",") << "\"" << e << "\":" << (hasExt(e) ? "true" : "false"), first = false;
        o << "},\"limits\":{\"maxPushConstantsSize\":" << props.limits.maxPushConstantsSize
          << ",\"subgroupSize\":" << p11.subgroupSize << ",\"maxMemoryAllocationSize\":" << p11.maxMemoryAllocationSize
          << ",\"maxBufferSize\":" << p13.maxBufferSize << ",\"textureBorder\":" << F.limits.textureBorder
          << ",\"maxDrawIndexValue\":" << F.limits.maxDrawIndexValue
          << ",\"maxDrawIndexedIndexValue\":" << props.limits.maxDrawIndexedIndexValue
          << ",\"timestampPeriod\":" << props.limits.timestampPeriod
          << ",\"timestampValidBits\":" << qf[family].timestampValidBits << "},\"memory\":{\"deviceLocalHeap\":" << localHeap
          << ",\"deviceLocalMapped\":" << mappedLocal << ",\"budgetAtOpen\":" << budgetNow << "}"
          << ",\"floatControls\":{\"shaderRoundingModeRTEFloat16\":" << (F.roundingModeRTEFloat16 ? "true" : "false")
          << ",\"shaderDenormPreserveFloat16\":" << (F.denormPreserveFloat16 ? "true" : "false") << "}"
          << ",\"sampleCounts\":" << F.sampleCounts << ",\"msaa\":{\"targetDepth32Float\":" << F.msaa.targetDepth32Float
          << ",\"sampledTargetRGBA16Float\":" << F.msaa.sampledTargetRGBA16Float
          << ",\"sampledTargetR32Uint\":" << F.msaa.sampledTargetR32Uint
          << ",\"sampledTargetDepth32Float\":" << F.msaa.sampledTargetDepth32Float
          << ",\"standardSampleLocations\":" << (F.msaa.standardSampleLocations ? "true" : "false") << "}"
          << ",\"rays\":{\"supported\":" << (F.rays.supported ? "true" : "false")
          << ",\"enabled\":" << (F.rays.enabled ? "true" : "false") << ",\"scratchAlign\":" << F.rays.scratchAlign << "}"
          << ",\"class\":\"" << (F.requiredFeatures && props.apiVersion >= VK_API_VERSION_1_3 ? "vulkan_core" : "none")
          << "\",\"missing\":\"" << missing << "\",\"exclusions\":{";
        // What this executor cannot do that the battery would otherwise test, each with its reason: the cases that
        // need it skip naming this list (the plan's pre-flight: "each exclusion named in the manifest").
        first = true;
        const auto exclude = [&](const char* what, const char* why) {
            o << (first ? "" : ",") << "\"" << what << "\":\"" << why << "\"";
            first = false;
        };
        if (!F.timestamps && props.limits.timestampComputeAndGraphics && qf[family].timestampValidBits > 0)
            exclude("timestamps", "a Vulkan driver on an Apple GPU (KosmicKrisp): its timestamps do not bracket the "
                                  "work between them (cpp/rhi measured it), so the device reports none");
        if (!F.rays.supported) exclude("rays", "no VK_KHR_acceleration_structure and VK_KHR_ray_query with their features");
        if (!F.transferQueue) exclude("transferQueue", "one queue family: no transfer queue (M4's cases)");
        if (driver.driverID == VK_DRIVER_ID_MESA_LLVMPIPE) {
            // Its driverVersion is 1 whatever the release; the release is in driverInfo ("Mesa 23.2.1 (LLVM ...)"),
            // and one that does not read so is taken as affected.
            unsigned major = 0, minor = 0;
            const bool read = std::sscanf(driver.driverInfo, "Mesa %u.%u", &major, &minor) == 2;
            // A barrier that is a command buffer's first command is skipped (lvp_execute.c, "skip flushes since every
            // cmdbuf does a flush"), while the queue flushes once a submission without waiting and llvmpipe defers
            // its rasterisation: a dependency on an earlier list's work is lost. Mesa 24.0 skips only after a flush.
            if (!read || major < 24)
                exclude("leadingBarrier", "lavapipe < 24.0 drops a command buffer's leading barrier (Mesa "
                                          "lvp_execute.c): a dependency on an earlier list's work is lost, so the "
                                          "cases with more than one list run their one-list forms");
            exclude("pipelineCache", "lavapipe keeps no pipeline cache: vkGetPipelineCacheData gives its 32-byte "
                                     "header alone and creation feedback reports no hit (Mesa lvp_pipeline_cache.c, "
                                     "23.2 through 25.1)");
        }
        o << "},\"validation\":{\"api\":" << (validationRead.api ? "true" : "false")
          << ",\"shader\":false,\"detail\":\"" << jsonEscape(validationRead.detail) << "\"}}";
        manifest_ = o.str();
    }
    if (!F.requiredFeatures)
        return fail(std::string(props.deviceName) + " lacks vulkan_core feature(s): " +
                    (missing.empty() ? std::string("mutableDescriptorType (VK_EXT_mutable_descriptor_type)") : missing));

    std::vector<const char*> dext = {VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME};
    if (portabilitySubset) dext.push_back("VK_KHR_portability_subset");
    if (budgetExt) dext.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (exportFacts_.surfaces) dext.push_back(VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME);
    if (want.uni.unifiedImageLayouts) dext.push_back(VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME);
    if (F.rays.enabled) dext.insert(dext.end(), std::begin(rayExts), std::end(rayExts));
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    // Not where a test looks for what it forgives. The variable is there to measure it.
    const char* const moatAsked = std::getenv("PALLADION_GPU_MOAT");
    const bool moated = !guard && F.executor == Executor::Hardware && !(moatAsked && std::string_view(moatAsked) == "0") &&
                        have.f12.bufferDeviceAddressCaptureReplay && have.f2.features.sparseBinding && have.f2.features.sparseResidencyBuffer &&
                        props.sparseProperties.residencyNonResidentStrict;
    if (moated) want.f12.bufferDeviceAddressCaptureReplay = want.f2.features.sparseBinding = want.f2.features.sparseResidencyBuffer = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &want.f2;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR figures{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR};
    if (figuresAsked()) {
        VkPhysicalDeviceFeatures2 ask{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &figures};
        if (hasExt(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME)) vkGetPhysicalDeviceFeatures2(phys, &ask);
        figuresOn = figures.pipelineExecutableInfo == VK_TRUE;
        if (figuresOn) {
            dext.push_back(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME);
            figures.pNext = &want.f2;
            dci.pNext = &figures;
        }
        if (!figuresOn) std::fprintf(stderr, "[gpu][vulkan] figures: PALLADION_GPU_FIGURES is ignored: the driver gives none\n");
    }
    dci.enabledExtensionCount = uint32_t(dext.size());
    dci.ppEnabledExtensionNames = dext.data();
    if (guard && props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU)  // a CPU driver's fences are memory
        if (const std::string why = allowGuardFiles(); !why.empty()) return fail(why);
    if (const VkResult r = vkCreateDevice(phys, &dci, nullptr, &dev); r != VK_SUCCESS)
        return fail("vkCreateDevice failed (" + std::to_string(int(r)) + ")");
    if (guard) {  // a layer that cannot check on this device says so as it is made, and checks nothing from then on
        std::lock_guard<std::mutex> l(m);
        for (const Message& x : early)
            if (x.idName == "UNASSIGNED-GPU-Assisted-Validation") return fail("DeviceOptions::guard: " + x.text);
    }
    vkGetDeviceQueue(dev, family, 0, &queue);
    if (moated) openMoat(localHeap, p13.maxBufferSize);
    if (exportFacts_.surfaces) {
        getMemoryFd = reinterpret_cast<PFN_vkGetMemoryFdKHR>(vkGetDeviceProcAddr(dev, "vkGetMemoryFdKHR"));
        if (!getMemoryFd) return fail("no vkGetMemoryFdKHR on a device that exports memory");
    }
    if (F.rays.enabled && !ray.load(dev)) return fail("a device with VK_KHR_acceleration_structure lacks its entry points");
    handles_ = {instance, phys, dev, family};

    // The global table (set 0: samplers at binding 0, the mutable image binding at 2).
    slotCap = std::min<uint32_t>({65536u, p12.maxDescriptorSetUpdateAfterBindSampledImages,
                                  p12.maxDescriptorSetUpdateAfterBindStorageImages,
                                  p12.maxPerStageDescriptorUpdateAfterBindSampledImages,
                                  p12.maxPerStageDescriptorUpdateAfterBindStorageImages,
                                  p12.maxPerStageUpdateAfterBindResources / 2});
    uint32_t samplerCap = std::min<uint32_t>({256u, p12.maxDescriptorSetUpdateAfterBindSamplers,
                                              p12.maxPerStageDescriptorUpdateAfterBindSamplers});
    static const VkDescriptorType kMutableTypes[] = {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE};
    const VkMutableDescriptorTypeListEXT lists[2] = {{0, nullptr}, {2, kMutableTypes}};
    VkMutableDescriptorTypeCreateInfoEXT mutInfo{VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT};
    mutInfo.mutableDescriptorTypeListCount = 2;
    mutInfo.pMutableDescriptorTypeLists = lists;
    const VkDescriptorBindingFlags bflag = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                                           VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                           VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    const VkDescriptorBindingFlags flags[2] = {bflag, bflag};
    VkDescriptorSetLayoutBindingFlagsCreateInfo bf{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    bf.pNext = &mutInfo;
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
        b[0].descriptorCount = samplerCap;
        b[1].descriptorCount = slotCap;
        VkDescriptorSetLayoutSupport support{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_SUPPORT};
        vkGetDescriptorSetLayoutSupport(dev, &lci, &support);
        if (support.supported) break;
        if (slotCap <= 1024) return fail(std::string(props.deviceName) + " refuses the global table");
        slotCap /= 2;
    }
    if (vkCreateDescriptorSetLayout(dev, &lci, nullptr, &tableLayout) != VK_SUCCESS) return fail("no table layout");
    const VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_SAMPLER, samplerCap}, {VK_DESCRIPTOR_TYPE_MUTABLE_EXT, slotCap}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.pNext = &mutInfo;  // pool size i takes list i: none for the samplers, {sampled, storage} for the images
    dpi.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    dpi.maxSets = 1;
    dpi.poolSizeCount = 2;
    dpi.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(dev, &dpi, nullptr, &tablePool) != VK_SUCCESS) return fail("no table pool");
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = tablePool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &tableLayout;
    if (vkAllocateDescriptorSets(dev, &ai, &tableSet) != VK_SUCCESS) return fail("no table set");
    freeSlots.limit(1, slotCap);
    const VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, kPushBytes};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &tableLayout;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(dev, &pli, nullptr, &layout) != VK_SUCCESS) return fail("no pipeline layout");

    // The samplers there are, for good, each at its index (samplerIndex).
    if (samplerCap < kSamplers) return fail(std::string(props.deviceName) + " has too few samplers");
    for (uint32_t i = 0; i < kSamplers; ++i) {
        const SamplerDesc d = samplerAt(i);
        const auto wrap = [](Wrap w) {
            return w == Wrap::Clamp ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
                                    : w == Wrap::Repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        };
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = d.squares ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        si.minFilter = VK_FILTER_LINEAR;
        si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        si.addressModeU = wrap(d.u), si.addressModeV = wrap(d.v), si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.anisotropyEnable = want.f2.features.samplerAnisotropy;
        si.maxAnisotropy = si.anisotropyEnable ? std::min(16.0f, props.limits.maxSamplerAnisotropy) : 1.0f;
        si.maxLod = VK_LOD_CLAMP_NONE;
        if (vkCreateSampler(dev, &si, nullptr, &samplers[i]) != VK_SUCCESS) return fail("no sampler");
        const VkDescriptorImageInfo ii{samplers[i], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = tableSet, w.dstBinding = 0, w.dstArrayElement = i;
        w.descriptorCount = 1, w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER, w.pImageInfo = &ii;
        vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
    }

    // The memory types an optimal image of the layer's formats may take (a frame's texture arena is one of them).
    for (Format f : {Format::R8Unorm, Format::RG8Unorm, Format::RGBA8Unorm, Format::RGBA16Float, Format::R32Uint,
                     Format::R32Float, Format::RGBA32Float, Format::Depth32Float, Format::RGBA8UnormSrgb}) {
        TextureDesc d;
        d.format = f, d.width = d.height = 64;
        d.usage = isDepth(f) ? kTexDepthTarget | kTexSampled | kTexCopySrc
                             : kTexSampled | kTexColorTarget | kTexCopySrc | kTexCopyDst |
                                   (f == Format::R8Unorm || f == Format::RG8Unorm || f == Format::RGBA8UnormSrgb ? 0 : kTexStorage);
        const VkImageCreateInfo ci = imageInfo(d);
        VkDeviceImageMemoryRequirements q{VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS};
        q.pCreateInfo = &ci;
        VkMemoryRequirements2 r{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
        vkGetDeviceImageMemoryRequirements(dev, &q, &r);
        imageTypeBits &= r.memoryRequirements.memoryTypeBits;
    }
    if (!imageTypeBits) return fail("no memory type holds every texture format");

    // The completion timeline (VkSemaphoreTypeCreateInfo, VK_SEMAPHORE_TYPE_TIMELINE).
    VkSemaphoreTypeCreateInfo st{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    st.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    sci.pNext = &st;
    if (vkCreateSemaphore(dev, &sci, nullptr, &timeline) != VK_SUCCESS) return fail("no timeline semaphore");

    // Pipelines are kept in a file each (DeviceOptions::pipelineCache, KeptPipeline), in this device and driver's folder. One
    // cache object of all of them would have to be written whole to keep one more, by one process at a time.
    if (!opt.pipelineCache.empty()) cacheDir = keptFolder(opt.pipelineCache, props);
    if (cacheDir.empty()) {
        const VkPipelineCacheCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        vkCreatePipelineCache(dev, &pci, nullptr, &cache);
    }

    completer = std::thread([this] { complete(); });
    watchdog = std::thread([this] { watch(); });
    return true;
}

VkBackend::~VkBackend() {
    shutdown();
    // Counted until its files are closed, below.
    struct Uncount {
        bool counted;
        ~Uncount() {
            if (!counted) return;
            std::lock_guard<std::mutex> l(guardFilesM);
            --guardedDevices;
        }
    } uncount{guardCounted};
    if (!dev) {
        if (messenger) {
            auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
            if (destroy) destroy(instance, messenger, nullptr);
        }
        if (instance) vkDestroyInstance(instance, nullptr);
        return;
    }
    lostOnError(vkDeviceWaitIdle(dev), 0, "the close's wait for the device to go idle failed");
    for (CmdSet& s : freeSets) {
        if (s.queries) vkDestroyQueryPool(dev, s.queries, nullptr);
        if (s.sizes) vkDestroyQueryPool(dev, s.sizes, nullptr);
        if (s.marks)
            for (VkQueryPool q : s.marks->pools) vkDestroyQueryPool(dev, q, nullptr);
        delete s.marks;
        vkDestroyCommandPool(dev, s.pool, nullptr);
    }
    for (auto& [id, t] : textures) destroyTexture(*t);
    for (auto& [id, b] : buffers) destroyBuffer(b);
    for (const auto& [at, x] : moat.empty) vkDestroyBuffer(dev, x.second, nullptr);
    for (VkBuffer x : moat.beside) vkDestroyBuffer(dev, x, nullptr);
    vkDestroyPipelineCache(dev, cache, nullptr);
    vkDestroySemaphore(dev, timeline, nullptr);
    vkDestroyPipelineLayout(dev, layout, nullptr);
    vkDestroyDescriptorPool(dev, tablePool, nullptr);
    vkDestroyDescriptorSetLayout(dev, tableLayout, nullptr);
    for (VkSampler s : samplers) vkDestroySampler(dev, s, nullptr);
    vkDestroyDevice(dev, nullptr);
    if (messenger) {
        auto destroy = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy) destroy(instance, messenger, nullptr);
    }
    vkDestroyInstance(instance, nullptr);
}

void VkBackend::shutdown() {
    {
        std::unique_lock<std::mutex> l(m);
        if (stopping) return;
        // Every submission made finishes and is reported before the core's state goes.
        cv.wait(l, [&] { return flights.empty(); });
        stopping = true;
    }
    cv.notify_all();
    undoKept();  // a refused placement's image, before any memory goes
    if (completer.joinable()) completer.join();
    {
        std::lock_guard<std::mutex> wl(watchM);
        watchStop = true;
    }
    watchCv.notify_all();
    if (watchdog.joinable()) watchdog.join();
    obsStop = true;  // the observer's wait is bounded at 100 ms
    {
        std::lock_guard<std::mutex> ol(obsM);
        if (observer.joinable()) observer.join();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------------------------------------------------

uint32_t VkBackend::memoryType(uint32_t bits, std::initializer_list<VkMemoryPropertyFlags> prefs) const {
    for (VkMemoryPropertyFlags want : prefs)
        for (uint32_t i = 0; i < memProps.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (memProps.memoryTypes[i].propertyFlags & want) == want) return i;
    return ~0u;
}

uint32_t VkBackend::bufferType(MemKind kind, uint32_t bits) const {
    constexpr VkMemoryPropertyFlags L = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, V = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                                    C = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, H = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    switch (kind) {
        case MemKind::Readback: return memoryType(bits, {V | C | H, V | C});
        case MemKind::Staging: return memoryType(bits, {V | C});
        case MemKind::Stream: return memoryType(bits, {L | V | C, V | C});
        // What the host writes (Resident: ResidentRange::cpu, a staged copy's target) keeps the host-visible
        // device-local type. What only the GPU touches (scratch, products, surfaces) takes plain device-local memory:
        // the driver gives the host-visible device-local type about 10.5 GB of a 24.15 GB heap on the L4 (driver
        // 615.71.10), reported by neither the heap size nor the budget extension, so a frame budget of half the heap
        // was refused inside it. Under poison they keep a host view, which the binding's fill writes. On unified
        // memory (lavapipe, KosmicKrisp) every device-local type is host-visible, so nothing changes there.
        case MemKind::Resident:
        case MemKind::ResidentIndex: return memoryType(bits, {L | V | C, L});
        default:
            return poison ? memoryType(bits, {L | V | C, L}) : memoryType(bits, {L});
    }
}

constexpr uint64_t kGuardGap = uint64_t(64) << 10;

constexpr uint64_t kPlace = uint64_t(64) << 10;  // a place is whole ones of these, as what an NVIDIA GPU maps is
constexpr uint64_t kPage = uint64_t(2) << 20;    // its largest page: memory of one or more begins at one

// A buffer without memory at these addresses. None where the driver gives none, or others.
VkBuffer VkBackend::emptyAt(uint64_t at, uint64_t bytes, uint64_t* got) {
    VkBufferOpaqueCaptureAddressCreateInfo place{VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO};
    place.opaqueCaptureAddress = at;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.pNext = &place;
    bci.flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT | VK_BUFFER_CREATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT;
    bci.size = bytes, bci.usage = kBufferUsage, bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkBuffer out = VK_NULL_HANDLE;
    if (vkCreateBuffer(dev, &bci, nullptr, &out) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    ai.buffer = out;
    const uint64_t is = vkGetBufferDeviceAddress(dev, &ai);
    if (got) *got = is;
    if (is && (!at || is == at)) return out;
    vkDestroyBuffer(dev, out, nullptr);
    return VK_NULL_HANDLE;
}

// Empty from one address to the other. Where the driver says no, a stray access there is what it was without any of this, until a
// place beside is taken or given back.
void VkBackend::coverPlace(uint64_t from, uint64_t to) {
    if (from >= to) return;
    const VkBuffer b = emptyAt(from, to - from);
    moat.empty[from] = {to - from, b};
    if (!b)
        std::fprintf(stderr, "palladion gpu: %llu KiB at 0x%llx stay uncovered beside a buffer's memory\n", (unsigned long long)(to - from) >> 10,
                     (unsigned long long)from);
}

// An address for so many bytes, uncovered: the first there is. 0 where there is none.
uint64_t VkBackend::takePlace(uint64_t bytes) {
    const uint64_t align = bytes < kPage ? kPlace : kPage;
    for (const auto& [at, hole] : moat.empty) {
        const uint64_t place = (at + align - 1) / align * align, end = at + hole.first;
        if (place + bytes > end) continue;
        const uint64_t from = at;
        vkDestroyBuffer(dev, hole.second, nullptr), moat.empty.erase(from);
        coverPlace(from, place), coverPlace(place + bytes, end);
        return place;
    }
    return 0;
}

// Its memory is gone: empty again, and one with what is empty beside it.
void VkBackend::givePlace(uint64_t at, uint64_t bytes) {
    uint64_t from = at, to = at + bytes;
    const auto join = [&](auto it) { vkDestroyBuffer(dev, it->second.second, nullptr), moat.empty.erase(it); };
    if (const auto after = moat.empty.find(to); after != moat.empty.end()) to += after->second.first, join(after);
    if (auto before = moat.empty.lower_bound(at); before != moat.empty.begin())
        if (--before; before->first + before->second.first == at) from = before->first, join(before);
    coverPlace(from, to);
}

// `held`: the card's memory. `largest`: the device's largest buffer. Leaves the device as one without where the driver has no room
// for it, as beside another device of this process.
void VkBackend::openMoat(uint64_t held, uint64_t largest) {
    // The part of its addresses that a driver has for replay is its own secret, so it is asked for the largest piece it gives, and
    // then for the pieces below that.
    const std::lock_guard<std::mutex> l(moat.m);
    std::vector<VkBuffer> found;
    uint64_t low = 0, high = 0, piece = std::bit_floor(std::min<uint64_t>(props.limits.sparseAddressSpaceSize / 16, largest));
    for (; !low && piece >= uint64_t(1) << 33; piece /= 2)
        if (const VkBuffer b = emptyAt(0, piece, &low)) found.push_back(b), high = low + piece;
        else low = 0;
    for (; low && piece >= uint64_t(1) << 30; piece /= 2)
        if (const VkBuffer b = low > piece ? emptyAt(low - piece, piece) : VK_NULL_HANDLE) found.push_back(b), low -= piece;
    for (VkBuffer b : found) vkDestroyBuffer(dev, b, nullptr);
    // The middle has room for all of the card's memory, for some of the machine's, and for what places leave between them.
    const uint64_t middle = (held + (uint64_t(8) << 30)) / kPage * kPage;
    if (high < low + 2 * middle) return;
    const uint64_t reach = (high - low - middle) / 2;
    moat.from = (low + reach) / kPage * kPage, moat.to = moat.from + middle;
    for (const auto& [from, to] : {std::pair{low, moat.from}, std::pair{moat.to, high}})
        if (const VkBuffer b = emptyAt(from, to - from)) moat.beside.push_back(b);
    if (moat.beside.size() == 2) coverPlace(moat.from, moat.to);
    if (!moat.empty.empty() && moat.empty.begin()->second.second) {
        facts_.strayReach = std::min(moat.from - low, high - moat.to);
        return;
    }
    for (VkBuffer b : moat.beside) vkDestroyBuffer(dev, b, nullptr);
    moat.beside.clear(), moat.empty.clear();
}

bool VkBackend::makeBuffer(MemKind kind, uint64_t bytes, VkBuf& out) {
    const uint64_t size = guard && kind != MemKind::Textures ? bytes : std::max<uint64_t>(bytes, 256);
    out.kind = kind, out.size = size;
    constexpr VkMemoryPropertyFlags L = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, V = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    VkMemoryRequirements req;
    if (kind == MemKind::Textures) {
        out.images = true;
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.memoryTypeIndex = memoryType(imageTypeBits, {L, 0});
        if (mai.memoryTypeIndex == ~0u) return false;
        out.pieceBytes = facts_.limits.textureBorder ? facts_.limits.textureBorder : size;
        for (uint64_t at = 0; at < size; at += out.pieceBytes) {
            mai.allocationSize = std::min(out.pieceBytes, size - at);
            VkDeviceMemory piece = VK_NULL_HANDLE;
            countDriver(DriverOp::Made, DriverClass::Memory);
            if (vkAllocateMemory(dev, &mai, nullptr, &piece) != VK_SUCCESS) {  // the arena refused whole
                undoPieces(out.pieces);
                return false;
            }
            out.pieces.push_back(piece);
        }
        return true;
    }
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = kBufferUsage;
    // An Index range (ResidentUsage::Index) is a buffer of its own, so the usage lands on no memory another range uses.
    if (kind == MemKind::ResidentIndex) bci.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    if (facts_.rays.enabled) bci.usage |= rayUsage(kind);
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    // A surface's: exportable where the device can, in the dedicated allocation an export needs (export.h).
    const bool exported = kind == MemKind::Surface && exportFacts_.surfaces;
    VkExternalMemoryBufferCreateInfo ebi{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO};
    ebi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    if (exported) bci.pNext = &ebi;
    countDriver(DriverOp::Made, DriverClass::Buffer);
    if (vkCreateBuffer(dev, &bci, nullptr, &out.buffer) != VK_SUCCESS) return false;
    vkGetBufferMemoryRequirements(dev, out.buffer, &req);
    const uint32_t type = bufferType(kind, req.memoryTypeBits);
    if (type == ~0u) {
        vkDestroyBuffer(dev, out.buffer, nullptr);
        out.buffer = VK_NULL_HANDLE;
        return false;
    }
    VkMemoryAllocateFlagsInfo fi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    fi.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.pNext = &fi;
    VkMemoryDedicatedAllocateInfo di{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    di.buffer = out.buffer;
    VkExportMemoryAllocateInfo emi{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO};
    emi.pNext = &di;
    emi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    if (exported) fi.pNext = &emi, out.allocated = req.size;
    mai.allocationSize = req.size;
    // Memory no buffer covers, so that an access past this one's end is not inside the next. A dedicated allocation (a
    // surface's, exported) is its buffer's size by rule.
    if (guard && !exported) mai.allocationSize += kGuardGap;
    mai.memoryTypeIndex = type;
    countDriver(DriverOp::Made, DriverClass::Memory);
    const auto allocated = [&] {
        if (facts_.strayReach && !exported) {
            VkMemoryOpaqueCaptureAddressAllocateInfo place{VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO};
            VkMemoryAllocateFlagsInfo there = fi;
            there.flags |= VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT, there.pNext = &place;
            VkMemoryAllocateInfo whole = mai;
            whole.pNext = &there, whole.allocationSize = (mai.allocationSize + kPlace - 1) / kPlace * kPlace;
            std::lock_guard<std::mutex> l(moat.m);
            place.opaqueCaptureAddress = takePlace(whole.allocationSize);
            if (place.opaqueCaptureAddress) {
                const VkResult r = vkAllocateMemory(dev, &whole, nullptr, &out.memory);
                if (r == VK_SUCCESS) {
                    out.placeAt = place.opaqueCaptureAddress, out.placeBytes = whole.allocationSize;
                    return true;
                }
                givePlace(place.opaqueCaptureAddress, whole.allocationSize);
                if (r != VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS) return false;
            }
            std::fprintf(stderr, "palladion gpu: %llu KiB of a buffer lie outside the moat: %s\n", (unsigned long long)whole.allocationSize >> 10,
                         place.opaqueCaptureAddress ? "the driver refused the place" : "it is full");
        }
        return vkAllocateMemory(dev, &mai, nullptr, &out.memory) == VK_SUCCESS;
    };
    if (!allocated()) {
        vkDestroyBuffer(dev, out.buffer, nullptr);
        out.buffer = VK_NULL_HANDLE;
        return false;
    }
    vkBindBufferMemory(dev, out.buffer, out.memory, 0);
    if (memProps.memoryTypes[type].propertyFlags & V) vkMapMemory(dev, out.memory, 0, VK_WHOLE_SIZE, 0, &out.map);
    VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    ai.buffer = out.buffer;
    out.address = vkGetBufferDeviceAddress(dev, &ai);
    if (out.placeBytes && out.address != out.placeAt)
        std::fprintf(stderr, "palladion gpu: a buffer lies at 0x%llx, not at its place 0x%llx\n", (unsigned long long)out.address,
                     (unsigned long long)out.placeAt);
    // What gpu.h ("Rays", Buffers) says of every slot and component rests on it: a build's scratch and its instances'
    // records are aligned by their addresses, and a slot's place is aligned in its buffer.
    // Memory of its own starts at a page on every driver met, so another answer is a driver to look at.
    if (facts_.rays.enabled && rayUsage(kind) && out.address % facts_.rays.structureAlign) {
        std::fprintf(stderr, "palladion gpu: a buffer for acceleration structures starts at 0x%llx, no multiple of %u\n",
                     (unsigned long long)out.address, facts_.rays.structureAlign);
        std::abort();
    }
    return true;
}

void VkBackend::destroyBuffer(VkBuf& b) {
    if (facts_.rays.enabled && b.buffer) {  // its structures' objects first: nothing in flight names them any more
        BufferStructures<VkStructure> gone;
        std::lock_guard<std::mutex> l(structuresM);
        if (auto it = structures.find(b.buffer); it != structures.end()) gone = std::move(it->second), structures.erase(it);
    }
    countDriver(DriverOp::Released, DriverClass::Buffer, b.buffer != VK_NULL_HANDLE);
    // Unmapped and freed: both the memory's.
    countDriver(DriverOp::Released, DriverClass::Memory,
                uint64_t(b.map != nullptr) + (b.memory != VK_NULL_HANDLE) + b.pieces.size());
    if (b.map) vkUnmapMemory(dev, b.memory);
    if (b.buffer) vkDestroyBuffer(dev, b.buffer, nullptr);
    if (b.placeBytes) {
        std::lock_guard<std::mutex> l(moat.m);
        vkFreeMemory(dev, b.memory, nullptr), givePlace(b.placeAt, b.placeBytes);
    } else if (b.memory) {
        vkFreeMemory(dev, b.memory, nullptr);
    }
    for (VkDeviceMemory piece : b.pieces) vkFreeMemory(dev, piece, nullptr);
    b = {};
}

ExportedPlane VkBackend::exportMemory(const Allocation& a) {
    ExportedPlane out;
    VkMemoryGetFdInfoKHR gi{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR};
    gi.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
    uint64_t allocated = 0;
    {
        std::lock_guard<std::mutex> l(m);
        auto it = buffers.find(a.id);
        if (it == buffers.end() || !it->second.allocated) return out;
        gi.memory = it->second.memory, allocated = it->second.allocated;
    }
    if (getMemoryFd(dev, &gi, &out.fd) != VK_SUCCESS) out.fd = -1;
    out.allocationBytes = allocated;
    return out;
}

bool VkBackend::allocate(MemKind kind, uint64_t bytes, Allocation& out) {
    if (!layerLocksHeld()) undoKept();  // memory a refused arena still has is not held against this one
    VkBuf b;
    if (!makeBuffer(kind, bytes, b)) return false;  // the driver's calls, outside the lock
    out.id = ++nextId;
    out.buffer = reinterpret_cast<uint64_t>(b.buffer);
    out.address = b.address;
    out.cpu = static_cast<std::byte*>(b.map);
    out.bytes = bytes;
    std::lock_guard<std::mutex> l(m);
    buffers[out.id] = b;
    return true;
}

// Deciding and taking it out of the maps are one hold of `m`: no submission can swap an image named here in between.
// What is still named stays in the maps (its serial answered).
Serial VkBackend::free(const Allocation& a) {
    undoKept();  // first: a refused placement's image goes before the memory it is bound to
    if (a.texture) {
        std::unique_ptr<VkTex> t;
        {
            std::lock_guard<std::mutex> l(m);
            auto it = textures.find(a.texture);
            if (it == textures.end()) return 0;
            // Pinned: nothing released. The core asks again with the same Allocation (its speculative bit with it)
            // after the serial is delivered, so the bit is not stored here.
            if (const Serial s = std::max(pinnedImage(it->second->image), pinnedMemory(it->second->own))) return s;
            t = std::move(it->second);
            textures.erase(it);
            std::erase_if(pendingInit, [&](const InitEntry& e) { return e.image == t->image; });
        }
        destroyTexture(*t);
        releasedHere(a.bytes, a.speculative);
        return 0;
    }
    VkBuf b;
    {
        std::lock_guard<std::mutex> l(m);
        auto it = buffers.find(a.id);
        if (it == buffers.end()) return 0;
        if (it->second.images) {  // an arena: no image in it may be one a submission's head still initialises
            const std::vector<VkDeviceMemory>& pieces = it->second.pieces;
            Serial s = 0;
            for (VkDeviceMemory piece : pieces) s = std::max(s, pinnedMemory(piece));
            if (s) return s;
            // Nor will one: an image still waiting to be initialised (one the core has not unplaced yet, a kept image
            // evicted past its chunk's cap among them) loses its entry with its memory, in this same hold.
            std::erase_if(pendingInit, [&](const InitEntry& e) { return std::ranges::find(pieces, e.memory) != pieces.end(); });
        }
        b = it->second;
        buffers.erase(it);
    }
    destroyBuffer(b);
    releasedHere(a.bytes, a.speculative);
    return 0;
}

// An image from UNDEFINED to GENERAL, behind the work at `stages` and its `access`.
static VkImageMemoryBarrier2 firstUse(VkImage image, VkImageAspectFlags aspect, VkPipelineStageFlags2 stages, VkAccessFlags2 access) {
    VkImageMemoryBarrier2 x{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    x.srcStageMask = stages, x.srcAccessMask = access;
    x.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    x.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    x.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    x.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    x.srcQueueFamilyIndex = x.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    x.image = image;
    x.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    return x;
}

// A kept image bound again: its contents are dead, so its first use in the frame starts from UNDEFINED (a transition
// to GENERAL at the head of the next submission, as for a new image; NX4 rule 3).
void VkBackend::reuseTexture(uint64_t id) {
    VkTex* t = tex(id);
    if (!t || !t->image) return;
    std::lock_guard<std::mutex> l(m);
    pendingInit.push_back({t->image, aspectOf(t->desc.format), t->bound});
}

// A staged copy's command buffer, recorded at commit (NX3); its set goes back once the submission carrying it has ended
// (the record's last reference), or at once if none did.
class VkUpload final : public NativeUpload {
public:
    VkUpload(VkBackend& b, CmdSet s) : b(b), set(s) {}
    ~VkUpload() override { b.giveSet(set); }
    void giveBack() { b.giveSet(std::exchange(set, CmdSet{})); }  // as VkList::giveBack
    VkBackend& b;
    CmdSet set;
};

std::shared_ptr<NativeUpload> VkBackend::recordUpload(const UploadRec& up, std::span<const Command> lowered) {
    CmdSet s = takeSet();
    recordCopies(s.cb, lowered, {&up, 1});
    if (marksOn) mark(s, "upload, " + up.label);
    vkEndCommandBuffer(s.cb);
    return std::make_shared<VkUpload>(*this, s);
}

void VkBackend::recordCopies(VkCommandBuffer cb, std::span<const Command> cmds, std::span<const UploadRec> ups) {
    for (const Command& c : cmds) {
        if (c.kind == Command::Barrier) {
            recordBarrier(cb, c.barrier);
        } else if (c.kind == Command::Upload) {
            const UploadRec& u = ups[c.pass];
            VkBuffer src = reinterpret_cast<VkBuffer>(u.staging.buffer);
            if (u.texture) {
                VkTex* t = tex(u.target.texture);
                if (!t) continue;
                std::vector<VkBufferImageCopy> levels(std::max(1u, u.desc.levels));
                TextureDesc one = u.desc;  // a level by itself
                one.levels = 1;
                VkDeviceSize at = 0;
                for (uint32_t l = 0; l < levels.size(); ++l) {
                    one.width = std::max(1u, u.desc.width >> l), one.height = std::max(1u, u.desc.height >> l);
                    levels[l].bufferOffset = at;
                    levels[l].imageSubresource = {aspectOf(one.format), l, 0, std::max(1u, one.layers)};
                    levels[l].imageExtent = {one.width, one.height, 1};
                    at += textureBytes(one);
                }
                vkCmdCopyBufferToImage(cb, src, t->image, VK_IMAGE_LAYOUT_GENERAL, uint32_t(levels.size()), levels.data());
            } else {
                const VkBufferCopy r{0, u.offset, u.bytes};
                vkCmdCopyBuffer(cb, src, reinterpret_cast<VkBuffer>(u.target.buffer), 1, &r);
            }
        }
    }
}

// Under tableM.
uint32_t VkBackend::takeSlot() {
    return freeSlots.take(0);
}

// Under tableM (the table's set is externally synchronised: vkUpdateDescriptorSets).
void VkBackend::writeSlot(uint32_t slot, VkDescriptorType type, VkImageView view) {
    VkDescriptorImageInfo ii{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = tableSet;
    w.dstBinding = 2;
    w.dstArrayElement = slot;
    w.descriptorCount = 1;
    w.descriptorType = type;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
}

// Without `m`: the driver's calls; tableM for the table, `m` for the image's first-use list.
bool VkBackend::takeShare(const VkMemoryRequirements& req, uint32_t type, VkTex& t) {
    if (type == ~0u || req.size > TexBlock::kLargest) return false;
    HeldMessages held(*this);  // raised after blocksM is let go
    std::lock_guard<std::mutex> l(blocksM);
    const auto from = [&](TexBlock& b) {
        for (auto it = b.gaps.begin(); b.type == type && it != b.gaps.end(); ++it) {
            const auto [start, bytes] = *it;
            const uint64_t at = (start + req.alignment - 1) / req.alignment * req.alignment;
            if (at + req.size > start + bytes) continue;
            b.gaps.erase(it);
            if (at > start) b.gaps[start] = at - start;
            if (at + req.size < start + bytes) b.gaps[at + req.size] = start + bytes - (at + req.size);
            b.left -= req.size;
            t.block = &b, t.at = at, t.bytes = req.size;
            return true;
        }
        return false;
    };
    for (TexBlock& b : blocks)  // the oldest first, so that the younger ones empty
        if (from(b)) return true;
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = TexBlock::kBytes;
    mai.memoryTypeIndex = type;
    TexBlock made;
    made.type = type;
    countDriver(DriverOp::Made, DriverClass::Memory);
    if (vkAllocateMemory(dev, &mai, nullptr, &made.memory) != VK_SUCCESS) return false;  // one of its own may still fit
    return from(blocks.emplace_back(std::move(made)));
}

void VkBackend::giveShare(VkTex& t) {
    TexBlock* const b = std::exchange(t.block, nullptr);
    if (!b) return;
    VkDeviceMemory empty = VK_NULL_HANDLE;
    {
        std::lock_guard<std::mutex> l(blocksM);
        const auto it = b->gaps.emplace(t.at, t.bytes).first;
        b->left += t.bytes;
        if (const auto next = std::next(it); next != b->gaps.end() && it->first + it->second == next->first) it->second += next->second, b->gaps.erase(next);
        if (it != b->gaps.begin())
            if (const auto last = std::prev(it); last->first + last->second == it->first) last->second += it->second, b->gaps.erase(it);
        if (b->left == TexBlock::kBytes) empty = b->memory, blocks.remove_if([&](const TexBlock& x) { return &x == b; });
    }
    if (!empty) return;
    countDriver(DriverOp::Released, DriverClass::Memory);
    vkFreeMemory(dev, empty, nullptr);
}

bool VkBackend::makeTexture(const TextureDesc& d, VkDeviceMemory mem, uint64_t offset, VkTex& t, bool shares) {
    t.desc = d;
    VkImageCreateInfo ci = imageInfo(d);
    countDriver(DriverOp::Made, DriverClass::Texture);
    if (ci.format == VK_FORMAT_UNDEFINED || vkCreateImage(dev, &ci, nullptr, &t.image) != VK_SUCCESS) return false;
    if (mem) {
        t.bound = mem;
    } else {
        VkMemoryDedicatedRequirements alone{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
        VkMemoryRequirements2 req2{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &alone};
        const VkImageMemoryRequirementsInfo2 which{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, nullptr, t.image};
        vkGetImageMemoryRequirements2(dev, &which, &req2);
        const VkMemoryRequirements& req = req2.memoryRequirements;
        const bool wantsOwn = alone.requiresDedicatedAllocation || alone.prefersDedicatedAllocation;
        shares = shares && !wantsOwn;
        const VkMemoryDedicatedAllocateInfo forIt{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, t.image, VK_NULL_HANDLE};
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, wantsOwn ? &forIt : nullptr};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = memoryType(req.memoryTypeBits, {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0});
        if (!shares || !takeShare(req, mai.memoryTypeIndex, t)) {
            countDriver(DriverOp::Made, DriverClass::Memory);
            if (mai.memoryTypeIndex == ~0u || vkAllocateMemory(dev, &mai, nullptr, &t.own) != VK_SUCCESS) {
                vkDestroyImage(dev, t.image, nullptr);
                t.image = VK_NULL_HANDLE;
                return false;
            }
        }
        t.bound = t.block ? t.block->memory : t.own;
    }
    if (const VkResult br = vkBindImageMemory(dev, t.image, t.bound, mem ? offset : t.at); br != VK_SUCCESS) {
        if (br == VK_ERROR_DEVICE_LOST) lostOnError(br, 0, "binding a texture's memory failed");
        noteRefusal(std::string("its memory (vkBindImageMemory returned ") + vkResultName(br) + ")", outOfMemory(br));
        undoMade(t);
        return false;
    }
    // The whole-image view the descriptors name, made only for a usage that has one: a view of an image whose usage
    // allows none (a copy-only texture) is invalid (VUID-VkImageViewCreateInfo-image-04441). Attachments have their
    // own views (attachViews).
    if (d.usage & (kTexSampled | kTexStorage)) {
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = t.image;
        vi.viewType = d.layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        vi.format = ci.format;
        vi.subresourceRange = {aspectOf(d.format), 0, ci.mipLevels, 0, ci.arrayLayers};
        countDriver(DriverOp::Made, DriverClass::TextureView);
        // testing (FailTextureView): refused as a driver out of memory would be; the driver is not called.
        const VkResult vr =
            armViewFail.exchange(false) ? VK_ERROR_OUT_OF_DEVICE_MEMORY : vkCreateImageView(dev, &vi, nullptr, &t.view);
        // A lost device ends the process here (as at the backend's other driver calls); any other failure refuses the
        // texture by name.
        if (vr == VK_ERROR_DEVICE_LOST) lostOnError(vr, 0, "a texture view's creation failed");
        if (vr != VK_SUCCESS) {  // refused before any descriptor names it: the image and its own memory undone
            t.view = VK_NULL_HANDLE;  // never the failed call's output
            noteRefusal(std::string("its view (vkCreateImageView returned ") + vkResultName(vr) + ")",
                        outOfMemory(vr));
            countDriver(DriverOp::Released, DriverClass::TextureView);  // the view counted made above, never made
            undoMade(t);
            return false;
        }
    }
    bool slots = true;
    {
        HeldMessages held(*this);  // raised after tableM is let go
        std::lock_guard<std::mutex> l(tableM);
        // Each descriptor its usage needs, or none: a texture missing one would be named through the other (a storage
        // write through the sampled descriptor), so a table with too few free slots refuses the texture whole.
        const bool sampled = d.usage & kTexSampled, storage = d.usage & kTexStorage;
        if (sampled) t.sampledSlot = takeSlot();
        if (storage) t.storageSlot = takeSlot();
        if ((sampled && !t.sampledSlot) || (storage && !t.storageSlot)) {
            if (t.sampledSlot) freeSlots.give(t.sampledSlot), t.sampledSlot = 0;
            if (t.storageSlot) freeSlots.give(t.storageSlot), t.storageSlot = 0;
            slots = false;
        } else {
            if (sampled) writeSlot(t.sampledSlot, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, t.view);
            if (storage) writeSlot(t.storageSlot, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, t.view);
        }
    }
    if (!slots) {  // made by nothing else yet: undone, as the failures above undo theirs
        undoMade(t);
        return false;
    }
    return true;  // its initialisation is published by the caller, with its map entry (pendingInit)
}

void VkBackend::undoMade(VkTex& t) {
    if (layerLocksHeld()) {  // a placement under the core's lock: kept until a free or the close, made outside it
        std::lock_guard<std::mutex> l(m);
        undoLater.push_back(std::exchange(t, VkTex{}));
        return;
    }
    countDriver(DriverOp::Released, DriverClass::TextureView, t.view != VK_NULL_HANDLE);
    countDriver(DriverOp::Released, DriverClass::Texture);
    countDriver(DriverOp::Released, DriverClass::Memory, t.own != VK_NULL_HANDLE);
    if (t.view) vkDestroyImageView(dev, t.view, nullptr), t.view = VK_NULL_HANDLE;
    vkDestroyImage(dev, t.image, nullptr), t.image = VK_NULL_HANDLE;
    if (t.own) vkFreeMemory(dev, t.own, nullptr), t.own = VK_NULL_HANDLE;
    giveShare(t);
    t.bound = VK_NULL_HANDLE;
}

void VkBackend::undoPieces(std::vector<VkDeviceMemory>& pieces) {
    if (layerLocksHeld()) {  // as undoMade's
        std::lock_guard<std::mutex> l(m);
        piecesLater.insert(piecesLater.end(), pieces.begin(), pieces.end());
    } else {
        countDriver(DriverOp::Released, DriverClass::Memory, pieces.size());
        for (VkDeviceMemory piece : pieces) vkFreeMemory(dev, piece, nullptr);
    }
    pieces.clear();
}

void VkBackend::undoKept() {
    std::vector<VkTex> kept;
    std::vector<VkDeviceMemory> pieces;
    {
        std::lock_guard<std::mutex> l(m);
        if (undoLater.empty() && piecesLater.empty()) return;
        kept.swap(undoLater), pieces.swap(piecesLater);
    }
    for (VkTex& t : kept) undoMade(t);  // named by nothing: no submission can hold it
    undoPieces(pieces);
}

// Without `m`, once nothing in flight uses it (the core's rule for freeing memory) and it has left `textures`.
void VkBackend::destroyTexture(VkTex& t) {
    countDriver(DriverOp::Released, DriverClass::TextureView, t.attachViews.size() + (t.view != VK_NULL_HANDLE));
    countDriver(DriverOp::Released, DriverClass::Texture, t.image != VK_NULL_HANDLE);
    countDriver(DriverOp::Released, DriverClass::Memory, t.own != VK_NULL_HANDLE);
    for (auto& [k, v] : t.attachViews) vkDestroyImageView(dev, v, nullptr);
    if (t.view) vkDestroyImageView(dev, t.view, nullptr);
    {
        std::lock_guard<std::mutex> l(tableM);
        if (t.sampledSlot) freeSlots.give(t.sampledSlot);
        if (t.storageSlot) freeSlots.give(t.storageSlot);
    }
    {
        std::lock_guard<std::mutex> l(m);
        std::erase_if(pendingInit, [&](const InitEntry& e) { return e.image == t.image; });
    }
    if (t.image) vkDestroyImage(dev, t.image, nullptr);
    if (t.own) vkFreeMemory(dev, t.own, nullptr);
    giveShare(t);
    t = {};
}

TextureFootprint VkBackend::footprint(const TextureDesc& d) {
    // A multisampled description the facts deny never reaches the driver (it is invalid usage there): its plain bytes,
    // and the recording that binds it is refused by name (msaaRefusal).
    if (!msaaRefusal(facts_, d).empty()) return {textureBytes(d), 1};
    // Asked once of each description: the core asks for every texture of every frame, which with a hundred of them took the
    // driver milliseconds.
    HeldMessages held(*this);  // raised after footprintsM is let go
    std::lock_guard<std::mutex> l(footprintsM);
    const auto [known, isNew] = footprints.try_emplace({uint32_t(d.format), d.width, d.height, d.layers, d.levels, d.samples, d.usage});
    if (!isNew) return known->second;
    const VkImageCreateInfo ci = imageInfo(placedDesc(d));
    VkDeviceImageMemoryRequirements q{VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS};
    q.pCreateInfo = &ci;
    VkMemoryRequirements2 r{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
    vkGetDeviceImageMemoryRequirements(dev, &q, &r);
    return known->second = {r.memoryRequirements.size, r.memoryRequirements.alignment};
}

// A frame's or a product's texture as its image is made: under DeviceOptions::fillLives it takes clears too.
TextureDesc VkBackend::placedDesc(TextureDesc d) const {
    if (fillsLives) d.usage |= kTexCopyDst;
    return d;
}

uint64_t VkBackend::placeTexture(const Allocation& arena, uint64_t offset, const TextureDesc& d) {
    const uint64_t id = placeInQueue(arena, offset, d);
    if (id) reuseTexture(id);  // its first use starts as a kept image's does
    return id;
}

void VkBackend::becomesQueue(const Allocation& arena) {
    std::lock_guard<std::mutex> l(m);
    const auto it = buffers.find(arena.id);
    if (it == buffers.end() || !it->second.images) return;
    // A recording that never went to the queue left its images waiting for the next head, which would now run beside
    // the work that uses the chunk.
    const std::vector<VkDeviceMemory>& pieces = it->second.pieces;
    std::erase_if(pendingInit, [&](const InitEntry& e) { return std::ranges::find(pieces, e.memory) != pieces.end(); });
}

uint64_t VkBackend::placeInQueue(const Allocation& arena, uint64_t offset, const TextureDesc& asked) {
    auto t = std::make_unique<VkTex>();
    VkDeviceMemory mem = VK_NULL_HANDLE;
    const TextureDesc d = placedDesc(asked);
    if (arena.id) {
        std::lock_guard<std::mutex> l(m);
        auto it = buffers.find(arena.id);
        if (it == buffers.end() || !it->second.images) return 0;
        const VkBuf& b = it->second;
        if (offset / b.pieceBytes >= b.pieces.size()) return 0;
        mem = b.pieces[offset / b.pieceBytes], offset %= b.pieceBytes;
    }
    // The core's to keep (clearOfBorder), and not to be seen in a picture where it does not: a card is lost by some such
    // images and not by others.
    if (const uint64_t border = facts_.limits.textureBorder; mem && border && offset + std::max<uint64_t>(footprint(asked).bytes, 1) > border) {
        noteRefusal("it would lie across the border of its memory (DeviceLimits::textureBorder)", false);
        return 0;
    }
    if (!makeTexture(d, mem, offset, *t)) return 0;
    const uint64_t id = reinterpret_cast<uint64_t>(t.get());
    std::lock_guard<std::mutex> l(m);
    textures[id] = std::move(t);
    return id;
}

Serial VkBackend::unplaceTexture(uint64_t id) {
    std::unique_ptr<VkTex> t;
    {
        std::lock_guard<std::mutex> l(m);
        auto it = textures.find(id);
        if (it == textures.end()) return 0;
        if (const Serial s = pinnedImage(it->second->image)) return s;
        t = std::move(it->second);
        textures.erase(it);
        std::erase_if(pendingInit, [&](const InitEntry& e) { return e.image == t->image; });
    }
    destroyTexture(*t);
    return 0;
}

bool VkBackend::allocateTexture(MemKind kind, const TextureDesc& d, Allocation& out) {
    auto t = std::make_unique<VkTex>();
    if (!makeTexture(placedDesc(d), VK_NULL_HANDLE, 0, *t, kind == MemKind::Product)) return false;
    out.id = ++nextId;
    out.texture = reinterpret_cast<uint64_t>(t.get());
    out.buffer = reinterpret_cast<uint64_t>(t->image);
    out.bytes = textureBytes(d);
    std::lock_guard<std::mutex> l(m);
    pendingInit.push_back({t->image, aspectOf(d.format), t->bound});
    textures[out.texture] = std::move(t);
    return true;
}

TableIndex VkBackend::tableEntry(const Allocation& a) {
    // On Vulkan a table index is the descriptor index of the texture's sampled slot.
    VkTex* t = tex(a.texture);
    return t && t->sampledSlot ? t->sampledSlot : kNoTableIndex;
}

uint64_t VkBackend::textureHandle(uint64_t texture, bool storage) {
    // DescriptorHandle<T> is a uint2 whose .x indexes the heap (Slang 2026.23.1's SPIR-V).
    VkTex* t = tex(texture);
    if (!t) return 0;
    return storage ? (t->storageSlot ? t->storageSlot : t->sampledSlot) : (t->sampledSlot ? t->sampledSlot : t->storageSlot);
}

// The view is made with no lock of the backend's held (the driver may raise a validation message, which reaches the
// core), then published under viewsM; a thread that lost the race destroys its own. A view the driver refused is
// neither cached nor returned: a lost device ends the process here; any other failure is noted (noteRefusal) and
// answered with no view, and the core refuses the recording.
VkImageView VkBackend::attachView(VkTex& t, uint32_t level, uint32_t layer) {
    {
        std::lock_guard<std::mutex> l(viewsM);
        if (auto it = t.attachViews.find({level, layer}); it != t.attachViews.end()) return it->second;
    }
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = t.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = toVk(t.desc.format);
    vi.subresourceRange = {aspectOf(t.desc.format), level, 1, layer, 1};
    VkImageView made = VK_NULL_HANDLE;
    countDriver(DriverOp::Made, DriverClass::TextureView);
    // testing (FailTextureView): refused as a driver out of memory would be; the driver is not called.
    const VkResult vr =
        armViewFail.exchange(false) ? VK_ERROR_OUT_OF_DEVICE_MEMORY : vkCreateImageView(dev, &vi, nullptr, &made);
    if (vr == VK_ERROR_DEVICE_LOST) lostOnError(vr, 0, "an attachment view's creation failed");
    if (vr != VK_SUCCESS) {
        countDriver(DriverOp::Released, DriverClass::TextureView);  // the view counted made above, never made
        noteRefusal("the view of level " + std::to_string(level) + ", layer " + std::to_string(layer) +
                        " it renders to (vkCreateImageView returned " + vkResultName(vr) + ")",
                    outOfMemory(vr));
        return VK_NULL_HANDLE;  // never the failed call's output
    }
    VkImageView kept;
    {
        std::lock_guard<std::mutex> l(viewsM);
        kept = t.attachViews.emplace(std::pair{level, layer}, made).first->second;
    }
    if (kept != made && made) {
        countDriver(DriverOp::Released, DriverClass::TextureView);
        vkDestroyImageView(dev, made, nullptr);
    }
    return kept;
}

// ---------------------------------------------------------------------------------------------------------------------
// Pipelines
// ---------------------------------------------------------------------------------------------------------------------

uint64_t nowNs() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}

// What a pipeline of these entries is made of.
std::vector<uint8_t> codeOf(const ShaderModule& m, std::span<const std::string_view> entries) {
    std::vector<uint8_t> own = withEntries(m.spirv, entries);
    return own.empty() ? m.spirv : own;
}

VkShaderModule shaderModule(VkDevice dev, std::span<const uint8_t> code) {
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = code.size();
    ci.pCode = reinterpret_cast<const uint32_t*>(code.data());
    VkShaderModule s = VK_NULL_HANDLE;
    if (code.empty() || vkCreateShaderModule(dev, &ci, nullptr, &s) != VK_SUCCESS) return VK_NULL_HANDLE;
    return s;
}

VkShaderModule VkBackend::timedModule(std::span<const uint8_t> code) {
    const uint64_t t0 = nowNs();
    VkShaderModule sm = shaderModule(dev, code);
    ++frontEnds, frontEndNs += nowNs() - t0;
    return sm;
}

// A pipeline's constants as the driver takes them, and what its file is called for them (KeptPipeline). Stays where it is made.
struct Specialised {
    std::vector<VkSpecializationMapEntry> entries;
    std::vector<uint32_t> values;
    VkSpecializationInfo info{};
    std::string name;
    Specialised(const ShaderModule& m, const Constants& of) {
        for (const ConstantValue& c : of) {
            const auto it = std::ranges::find(m.constants, c.name, &ShaderConstant::name);
            if (it == m.constants.end()) continue;  // the core has refused it
            entries.push_back({it->id, uint32_t(values.size() * sizeof(uint32_t)), sizeof(uint32_t)});
            values.push_back(c.value), name += " " + c.name + "=" + std::to_string(c.value);
        }
        info = {uint32_t(entries.size()), entries.data(), values.size() * sizeof(uint32_t), values.data()};
    }
    Specialised(const Specialised&) = delete;
    const VkSpecializationInfo* get() const { return entries.empty() ? nullptr : &info; }
};

void VkBackend::countBuild(uint64_t t0, const VkPipelineCreationFeedback& fb) {
    const uint64_t ns = nowNs() - t0;
    const bool valid = fb.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT;
    const bool hit = valid && (fb.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT);
    ++(hit ? hitBuilds : missBuilds), (hit ? hitBuildNs : missBuildNs) += ns;
    if (valid) driverNs += fb.duration;
}

void VkBackend::printFigures(VkPipeline p, const ShaderModule& m, size_t bytes, const std::string& what, uint64_t ns) const {
    const auto parts = reinterpret_cast<PFN_vkGetPipelineExecutablePropertiesKHR>(vkGetDeviceProcAddr(dev, "vkGetPipelineExecutablePropertiesKHR"));
    const auto read = reinterpret_cast<PFN_vkGetPipelineExecutableStatisticsKHR>(vkGetDeviceProcAddr(dev, "vkGetPipelineExecutableStatisticsKHR"));
    if (!parts || !read) return;
    const VkPipelineInfoKHR of{VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR, nullptr, p};
    uint32_t n = 0;
    parts(dev, &of, &n, nullptr);
    std::vector<VkPipelineExecutablePropertiesKHR> part(n, {VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR});
    parts(dev, &of, &n, part.data());
    for (uint32_t e = 0; e < n; ++e) {
        const VkPipelineExecutableInfoKHR one{VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR, nullptr, p, e};
        uint32_t k = 0;
        read(dev, &one, &k, nullptr);
        std::vector<VkPipelineExecutableStatisticKHR> all(k, {VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR});
        read(dev, &one, &k, all.data());
        std::ostringstream line;
        line << "[gpu][vulkan] figures " << m.id << " " << what;
        if (n > 1) line << " (" << part[e].name << ")";
        line << ": made in " << (ns + 500000) / 1000000 << " ms of " << bytes << " bytes;";
        for (const auto& x : all) {
            line << " " << x.name << "=";
            switch (x.format) {
                case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_BOOL32_KHR: line << (x.value.b32 ? "yes" : "no"); break;
                case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR: line << x.value.i64; break;
                case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR: line << x.value.u64; break;
                default: line << x.value.f64; break;
            }
            line << ";";
        }
        std::fprintf(stderr, "%s\n", line.str().c_str());
    }
}

std::shared_ptr<Pipeline> VkBackend::computePipeline(const ComputePipelineDesc& d, std::string& error) {
    const ShaderModule& m = *d.module;
    if (std::none_of(m.entries.begin(), m.entries.end(),
                     [&](const ShaderEntry& e) { return e.name == d.entry && e.stage == EntryStage::Compute; })) {
        error = "compute pipeline '" + d.label + "': module '" + m.id + "' has no compute entry '" + d.entry + "'";
        return nullptr;
    }
    const std::vector<uint8_t> code = codeOf(m, std::array{std::string_view(d.entry)});
    VkShaderModule sm = timedModule(code);
    if (!sm) {
        error = "compute pipeline '" + d.label + "': module '" + m.id + "' has no valid SPIR-V";
        return nullptr;
    }
    VkPipelineCreationFeedback fb{};
    VkPipelineCreationFeedbackCreateInfo fci{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
    fci.pPipelineCreationFeedback = &fb;
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.pNext = &fci;
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = sm;
    ci.stage.pName = d.entry.c_str();
    const Specialised special(m, d.constants);
    ci.stage.pSpecializationInfo = special.get();
    ci.layout = layout;
    if (figuresOn) ci.flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
    VkPipeline p = VK_NULL_HANDLE;
    const std::string what = "compute " + d.entry + special.name;
    const KeptPipeline kept(dev, cacheDir, code, what, cache);
    countKept(kept);
    const uint64_t t0 = nowNs();
    const VkResult r = vkCreateComputePipelines(dev, kept.cache(), 1, &ci, nullptr, &p);
    countBuild(t0, fb);
    vkDestroyShaderModule(dev, sm, nullptr);
    if (r != VK_SUCCESS) {
        error = "compute pipeline '" + d.label + "': vkCreateComputePipelines failed (" + std::to_string(int(r)) + ")";
        return nullptr;
    }
    if (figuresOn) printFigures(p, m, code.size(), what, nowNs() - t0);
    countLookup(fb, kept);
    kept.made();
    return std::make_shared<VkPipe>(d.module, d.label, p, true, dev, groupThreadsOf(*d.module, d.entry));
}

std::shared_ptr<Pipeline> VkBackend::renderPipeline(const RenderPipelineDesc& d, std::string& error) {
    const ShaderModule& m = *d.module;
    auto has = [&](const std::string& n, EntryStage s) {
        return std::any_of(m.entries.begin(), m.entries.end(), [&](const ShaderEntry& e) { return e.name == n && e.stage == s; });
    };
    if (!has(d.vertex, EntryStage::Vertex) || (!d.fragment.empty() && !has(d.fragment, EntryStage::Fragment))) {
        error = "render pipeline '" + d.label + "': module '" + m.id + "' lacks its entry points";
        return nullptr;
    }
    const std::array<std::string_view, 2> entries{d.vertex, d.fragment};
    const std::vector<uint8_t> code = codeOf(m, std::span(entries).first(d.fragment.empty() ? 1 : 2));
    VkShaderModule sm = timedModule(code);
    if (!sm) {
        error = "render pipeline '" + d.label + "': module '" + m.id + "' has no valid SPIR-V";
        return nullptr;
    }
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = sm;
    stages[0].pName = d.vertex.c_str();
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = sm;
    stages[1].pName = d.fragment.c_str();
    const Specialised special(m, d.constants);
    stages[0].pSpecializationInfo = stages[1].pSpecializationInfo = special.get();
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    ia.primitiveRestartEnable = VK_FALSE;  // an indexed draw's 0xFFFFFFFF is no restart (gpu.h, drawIndexed)
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    rs.depthBiasEnable = d.depthBias != 0 || d.depthSlope != 0;
    rs.depthBiasConstantFactor = d.depthBias, rs.depthBiasSlopeFactor = d.depthSlope;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VkSampleCountFlagBits(std::max(1u, d.samples));
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    static const VkCompareOp cmp[] = {VK_COMPARE_OP_ALWAYS, VK_COMPARE_OP_LESS, VK_COMPARE_OP_LESS_OR_EQUAL,
                                      VK_COMPARE_OP_GREATER, VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_EQUAL};
    ds.depthTestEnable = d.depth != Format::Undefined;
    ds.depthWriteEnable = d.depthWrite;
    ds.depthCompareOp = cmp[size_t(d.depthCompare)];
    static const VkBlendFactor bfac[] = {VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_ALPHA,
                                         VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA};
    std::vector<VkPipelineColorBlendAttachmentState> blends;
    std::vector<VkFormat> formats;
    for (const ColorTargetDesc& c : d.colors) {
        VkPipelineColorBlendAttachmentState b{};
        b.blendEnable = c.blend;
        b.srcColorBlendFactor = b.srcAlphaBlendFactor = bfac[size_t(c.src)];
        b.dstColorBlendFactor = b.dstAlphaBlendFactor = bfac[size_t(c.dst)];
        b.colorBlendOp = b.alphaBlendOp = VK_BLEND_OP_ADD;
        b.colorWriteMask = c.writeMask;
        blends.push_back(b);
        formats.push_back(toVk(c.format));
    }
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = uint32_t(blends.size());
    cb.pAttachments = blends.data();
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = uint32_t(std::size(dyn));
    dy.pDynamicStates = dyn;
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ri.colorAttachmentCount = uint32_t(formats.size());
    ri.pColorAttachmentFormats = formats.data();
    ri.depthAttachmentFormat = toVk(d.depth);
    VkPipelineCreationFeedback fb{};
    VkPipelineCreationFeedbackCreateInfo fci{VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO};
    fci.pPipelineCreationFeedback = &fb;
    fci.pNext = &ri;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.pNext = &fci;
    ci.stageCount = d.fragment.empty() ? 1 : 2;
    ci.pStages = stages;
    ci.pVertexInputState = &vin;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dy;
    ci.layout = layout;
    if (figuresOn) ci.flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
    VkPipeline p = VK_NULL_HANDLE;
    std::string what = "render " + d.vertex + " " + d.fragment + " " + std::to_string(uint32_t(d.depth)) + " " +
                       std::to_string(uint32_t(d.depthCompare)) + " " + std::to_string(d.depthWrite) + " " + std::to_string(d.samples) + " " +
                       std::to_string(d.depthBias) + " " + std::to_string(d.depthSlope);
    for (const ColorTargetDesc& c : d.colors)
        what += " " + std::to_string(uint32_t(c.format)) + (c.blend ? " blend " : " over ") + std::to_string(uint32_t(c.src)) + " " +
                std::to_string(uint32_t(c.dst)) + " " + std::to_string(c.writeMask);
    what += special.name;
    const KeptPipeline kept(dev, cacheDir, code, what, cache);
    countKept(kept);
    const uint64_t t0 = nowNs();
    const VkResult r = vkCreateGraphicsPipelines(dev, kept.cache(), 1, &ci, nullptr, &p);
    countBuild(t0, fb);
    vkDestroyShaderModule(dev, sm, nullptr);
    if (r != VK_SUCCESS) {
        error = "render pipeline '" + d.label + "': vkCreateGraphicsPipelines failed (" + std::to_string(int(r)) + ")";
        return nullptr;
    }
    if (figuresOn) printFigures(p, m, code.size(), what, nowNs() - t0);
    countLookup(fb, kept);
    kept.made();
    return std::make_shared<VkPipe>(d.module, d.label, p, false, dev);
}

// ---------------------------------------------------------------------------------------------------------------------
// Recording
// ---------------------------------------------------------------------------------------------------------------------

CmdSet VkBackend::takeSet() {
    CmdSet s;
    {
        std::lock_guard<std::mutex> l(setsM);
        s = freeSets.take();
    }
    if (!s.pool) {
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pci.queueFamilyIndex = family;
        countDriver(DriverOp::Made, DriverClass::CommandPool);
        countDriver(DriverOp::Made, DriverClass::CommandBuffer);  // the pool's one
        vkCreateCommandPool(dev, &pci, nullptr, &s.pool);
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = s.pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        vkAllocateCommandBuffers(dev, &ai, &s.cb);
    } else {
        vkResetCommandPool(dev, s.pool, 0);
    }
    if (marksOn && !s.marks) s.marks = new Marks;
    if (s.marks) {  // the device has ended their last use, as it has the command buffer's
        for (size_t at = 0; at < s.marks->names.size(); at += kMarksPerPool)
            vkResetQueryPool(dev, s.marks->pools[at / kMarksPerPool], 0,
                             uint32_t(std::min<size_t>(kMarksPerPool, s.marks->names.size() - at)));
        s.marks->names.clear(), s.marks->leftOut = 0;
    }
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(s.cb, &bi);
    return s;
}

void VkBackend::giveSet(CmdSet s) {
    if (!s.pool) return;
    std::lock_guard<std::mutex> l(setsM);
    freeSets.give(s);
}

void VkBackend::mark(const CmdSet& s, std::string name) {
    Marks& k = *s.marks;
    const size_t i = k.names.size();
    if (i == k.pools.size() * kMarksPerPool) {
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = kMarksPerPool;
        VkQueryPool q = VK_NULL_HANDLE;
        countDriver(DriverOp::Made, DriverClass::QueryPool);
        if (k.leftOut || vkCreateQueryPool(dev, &qi, nullptr, &q) != VK_SUCCESS) {
            ++k.leftOut;
            return;
        }
        vkResetQueryPool(dev, q, 0, kMarksPerPool);
        k.pools.push_back(q);
    }
    vkCmdWriteTimestamp2(s.cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, k.pools[i / kMarksPerPool],
                         uint32_t(i % kMarksPerPool));
    k.names.push_back(std::move(name));
}

// `dead`: textures whose contents end here (of a barrier that begins a recording's use of the queue's memory, or one after
// which textures begin in memory that other slots had: Barrier::queue, ::begins). Each leaves
// UNDEFINED behind what the barrier waits for: a transition writes, and earlier work may be using the memory still, so a
// source stage of NONE would let it run beside that work whatever barrier is recorded before it.
void VkBackend::recordBarrier(VkCommandBuffer cb, const Barrier& br, std::span<const uint64_t> dead) {
    const Dep& d = br.dep;
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    if (br.full) full.fetch_add(1);  // the Oracle's, by its mark (a merged list head as wide is not one)
    if (d == kFullDep) {
        mb.srcStageMask = mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        mb.srcAccessMask = mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    } else {
        mb.srcStageMask = vkStages(d.srcStages);
        mb.srcAccessMask = accessesOf(d.srcStages, vkAccess(d.srcAccess));
        mb.dstStageMask = vkStages(d.dstStages);
        mb.dstAccessMask = accessesOf(d.dstStages, vkAccess(d.dstAccess));
        if ((!mb.srcStageMask || !mb.dstStageMask) && dead.empty()) return;  // stages Vulkan has none of (the tile stage)
    }
    std::vector<VkImageMemoryBarrier2> images;
    for (uint64_t id : dead)
        if (const VkTex* t = tex(id)) images.push_back(firstUse(t->image, aspectOf(t->desc.format), mb.srcStageMask, mb.srcAccessMask));
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = mb.srcStageMask && mb.dstStageMask;
    di.pMemoryBarriers = &mb;
    di.imageMemoryBarrierCount = uint32_t(images.size());
    di.pImageMemoryBarriers = images.data();
    vkCmdPipelineBarrier2(cb, &di);
}

VkList::VkList(VkBackend& backend, const ListContext&) : b(backend) { set = b.takeSet(); }

VkList::~VkList() {
    if (!ended) {
        if (rendering) vkCmdEndRendering(set.cb);
        vkEndCommandBuffer(set.cb);
    }
    b.giveSet(set);
}

void VkList::giveBack() {
    if (!ended) return;
    b.giveSet(std::exchange(set, CmdSet{}));
    structures.clear();
}

void VkList::barriers(std::span<const Command> cmds, std::span<const uint64_t> dead, std::span<const uint64_t> begins) {
    for (const Command& c : cmds) {
        if (c.kind != Command::Barrier) continue;
        std::vector<uint64_t> here;
        if (c.barrier.queue) here.assign(dead.begin(), dead.end());
        if (c.barrier.begins) here.insert(here.end(), begins.begin(), begins.end());
        b.recordBarrier(set.cb, c.barrier, here);
    }
}

void VkList::bind(VkPipe& p, const void* push, uint32_t bytes) {
    const VkPipelineBindPoint bp = p.compute ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS;
    if (!tableBound[p.compute ? 0 : 1]) {
        vkCmdBindDescriptorSets(set.cb, bp, b.layout, 0, 1, &b.tableSet, 0, nullptr);
        tableBound[p.compute ? 0 : 1] = true;
    }
    if (bound != p.pipe) {
        vkCmdBindPipeline(set.cb, bp, p.pipe);
        bound = p.pipe;
    }
    if (bytes) vkCmdPushConstants(set.cb, b.layout, VK_SHADER_STAGE_ALL, 0, bytes, push);
}

void VkList::mark(const VkPipe& p) {
    if (b.marksOn) b.mark(set, p.label());
}
// Indexed draws take one mark for each run of one pipeline's in a pass, not one each: a pass has hundreds of them, one
// an object, and a stall in one is told by its pipeline.
void VkList::markIndexed() {
    if (!indexedDraws) return;
    b.mark(set, indexedPipe->label() + " (" + std::to_string(indexedDraws) + " indexed draws)");
    indexedDraws = 0;
}

// DeviceOptions::fillLives.
void VkList::fillLives(std::span<const PassOpen::Filled> slots) {
    if (slots.empty()) return;
    b.recordBarrier(set.cb, {Barrier::Pipeline, kFullDep});
    for (const auto& [s, pattern] : slots) {
        VkTex* t = s.isTexture() ? b.tex(s.texture) : nullptr;
        if (t) {
            const VkClearValue v = poisonClear(t->desc.format, pattern);
            const VkImageSubresourceRange all{aspectOf(t->desc.format), 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
            if (isDepth(t->desc.format)) vkCmdClearDepthStencilImage(set.cb, t->image, VK_IMAGE_LAYOUT_GENERAL, &v.depthStencil, 1, &all);
            else vkCmdClearColorImage(set.cb, t->image, VK_IMAGE_LAYOUT_GENERAL, &v.color, 1, &all);
        } else if (const uint64_t size = (s.bytes + 3) / 4 * 4; size && s.buffer) {  // a slot's memory is a multiple of kAlign (the core fills none that isn't)
            vkCmdFillBuffer(set.cb, reinterpret_cast<VkBuffer>(s.buffer), s.offset, size, pattern);
        }
    }
    b.recordBarrier(set.cb, {Barrier::Pipeline, kFullDep});
}

void VkList::open(const PassOpen& po) {
    pass = po.pass;
    barriers(po.lowered, po.dead, po.begins);
    fillLives(po.fillBefore);
    record(po);
    const bool whole = po.kind == PassKind::Copy || po.kind == PassKind::Fill || po.kind == PassKind::HandOff || po.kind == PassKind::Timestamp;
    if (whole) fillLives(po.fillAfter);
    else fillAfter = po.fillAfter;
}

void VkList::record(const PassOpen& po) {
    VkCommandBuffer cb = set.cb;
    switch (po.kind) {
        case PassKind::Compute:
        case PassKind::BuildStructures: break;
        case PassKind::Native: nativeOpen = true; break;
        case PassKind::Render: {
            std::vector<VkRenderingAttachmentInfo> colors;
            VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            bool hasDepth = false;
            uint32_t w = 0, h = 0;
            for (const AttachmentView& a : po.attachments) {
                VkTex* t = b.tex(a.slot.texture);
                if (!t) continue;
                VkRenderingAttachmentInfo ai{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                ai.imageView = b.attachView(*t, a.att.level, a.att.layer);
                if (!ai.imageView) return;  // refused (noted): nothing begun, and the core refuses the recording
                ai.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                if (a.att.load) ai.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
                else if (a.att.discard && !a.poisonClear) ai.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
                else ai.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                ai.storeOp = a.kept ? VK_ATTACHMENT_STORE_OP_NONE : a.att.store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
                if (a.poisonClear) {
                    ai.clearValue = poisonClear(t->desc.format, a.poisonPattern);
                } else if (a.depth) {
                    ai.clearValue.depthStencil.depth = a.att.clearDepth;
                } else if (isUint(t->desc.format)) {
                    for (int i = 0; i < 4; ++i) ai.clearValue.color.uint32[i] = uint32_t(a.att.clear[i]);
                } else {
                    for (int i = 0; i < 4; ++i) ai.clearValue.color.float32[i] = a.att.clear[i];
                }
                w = std::max(1u, t->desc.width >> a.att.level), h = std::max(1u, t->desc.height >> a.att.level);
                if (a.depth) depth = ai, hasDepth = true;
                else colors.push_back(ai);
            }
            // The whole level and layer: its load and store act on all of it (NX4); the area is a scissor.
            VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
            if (po.suspending) ri.flags |= VK_RENDERING_SUSPENDING_BIT;
            if (po.resuming) ri.flags |= VK_RENDERING_RESUMING_BIT;
            ri.renderArea = {{0, 0}, {w, h}};
            ri.layerCount = 1;
            ri.colorAttachmentCount = uint32_t(colors.size());
            ri.pColorAttachments = colors.data();
            ri.pDepthAttachment = hasDepth ? &depth : nullptr;
            vkCmdBeginRendering(cb, &ri);
            rendering = true;
            const VkViewport vp{0, float(h), float(w), -float(h), 0.0f, 1.0f};  // clip-space y up, as on Metal
            vkCmdSetViewport(cb, 0, 1, &vp);
            VkRect2D sc{{0, 0}, {w, h}};
            if (po.area.width) sc = {{int32_t(po.area.x), int32_t(po.area.y)}, {po.area.width, po.area.height}};
            vkCmdSetScissor(cb, 0, 1, &sc);
            vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
            bound = VK_NULL_HANDLE;
            break;
        }
        case PassKind::Copy: {
            const SlotView &s = po.src, &d = po.dst;
            if (!s.isTexture() && !d.isTexture()) {
                const VkBufferCopy r{s.offset + po.srcOffset, d.offset + po.dstOffset, po.size};
                vkCmdCopyBuffer(cb, reinterpret_cast<VkBuffer>(s.buffer), reinterpret_cast<VkBuffer>(d.buffer), 1, &r);
            } else {
                const SlotView& tv = s.isTexture() ? s : d;
                const SlotView& bv = s.isTexture() ? d : s;
                VkTex* t = b.tex(tv.texture);
                if (!t) break;
                TextureDesc one = t->desc;
                one.width = one.height = 1, one.levels = one.layers = one.samples = 1;
                const uint64_t texel = textureBytes(one);
                VkBufferImageCopy r{};
                r.bufferOffset = bv.offset + (s.isTexture() ? po.dstOffset : po.srcOffset);
                r.bufferRowLength = uint32_t(po.bytesPerRow / texel);
                r.imageSubresource = {aspectOf(t->desc.format), po.level, 0, 1};
                r.imageExtent = {std::max(1u, t->desc.width >> po.level), std::max(1u, t->desc.height >> po.level), 1};
                if (s.isTexture())
                    vkCmdCopyImageToBuffer(cb, t->image, VK_IMAGE_LAYOUT_GENERAL, reinterpret_cast<VkBuffer>(bv.buffer), 1, &r);
                else
                    vkCmdCopyBufferToImage(cb, reinterpret_cast<VkBuffer>(bv.buffer), t->image, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
            }
            if (b.marksOn) b.mark(set, "copy, pass " + std::to_string(pass));
            break;
        }
        case PassKind::Fill:
            vkCmdFillBuffer(cb, reinterpret_cast<VkBuffer>(po.dst.buffer), po.dst.offset + po.dstOffset, po.size, po.value);
            if (b.marksOn) b.mark(set, "fill, pass " + std::to_string(pass));
            break;
        case PassKind::HandOff: {
            // The linear planes leave for the API that imported them (export.h): released to it, their writes made
            // available. They are never taken back: the next graph to hold them writes them whole, contents discarded.
            if (!b.exportFacts_.surfaces) break;
            std::vector<VkBufferMemoryBarrier2> out;
            for (const SlotView& s : po.surfaces) {
                if (s.isTexture()) continue;
                VkBufferMemoryBarrier2 r{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
                r.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                r.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
                r.srcQueueFamilyIndex = b.family;
                r.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
                r.buffer = reinterpret_cast<VkBuffer>(s.buffer);
                r.offset = s.offset;
                r.size = s.bytes;
                out.push_back(r);
            }
            if (out.empty()) break;
            VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            d.bufferMemoryBarrierCount = uint32_t(out.size());
            d.pBufferMemoryBarriers = out.data();
            vkCmdPipelineBarrier2(cb, &d);
            break;
        }
        case PassKind::Timestamp: {
            if (b.facts().timestamps && queries < b.queriesPerList) {
                if (!set.queries) {
                    VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
                    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
                    qi.queryCount = b.queriesPerList;
                    countDriver(DriverOp::Made, DriverClass::QueryPool);
                    vkCreateQueryPool(b.dev, &qi, nullptr, &set.queries);
                }
                if (queries == 0) vkCmdResetQueryPool(cb, set.queries, 0, b.queriesPerList);
                // A timestamp at ALL_COMMANDS is written once every command before it has completed
                // (vkCmdWriteTimestamp2).
                vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, set.queries, queries);
                timestamps.push_back({po.pass, queries++});
            }
            // A Timestamp pass orders the queue (pass_graph.h, PassKind::Timestamp): the timestamp waits for every
            // earlier command, but a later one may start before it is written, and an independent pass after it would
            // run partly outside the pair. Every later command waits for the earlier ones here. This is the pass's own
            // execution order, not a dependency the derivation made, so it is recorded here and not by recordBarrier:
            // fullBarriers() counts only the derivation's, and stays 0 under Derived.
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1;
            di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
            break;
        }
    }
}

void VkList::dispatch(Pipeline& p, const void* push, uint32_t bytes, uint32_t x, uint32_t y, uint32_t z) {
    bind(static_cast<VkPipe&>(p), push, bytes);
    vkCmdDispatch(set.cb, x, y, z);
    mark(static_cast<VkPipe&>(p));
}
void VkList::dispatchIndirect(Pipeline& p, const void* push, uint32_t bytes, const SlotView& a, uint64_t offset) {
    bind(static_cast<VkPipe&>(p), push, bytes);
    vkCmdDispatchIndirect(set.cb, reinterpret_cast<VkBuffer>(a.buffer), a.offset + offset);
    mark(static_cast<VkPipe&>(p));
}
void VkList::draw(Pipeline& p, const void* push, uint32_t bytes, uint32_t vertices, uint32_t instances) {
    markIndexed();
    bind(static_cast<VkPipe&>(p), push, bytes);
    vkCmdDraw(set.cb, vertices, instances, 0, 0);
    mark(static_cast<VkPipe&>(p));
}
void VkList::drawIndirect(Pipeline& p, const void* push, uint32_t bytes, const SlotView& a, uint64_t offset) {
    markIndexed();
    bind(static_cast<VkPipe&>(p), push, bytes);
    vkCmdDrawIndirect(set.cb, reinterpret_cast<VkBuffer>(a.buffer), a.offset + offset, 1, 16);
    mark(static_cast<VkPipe&>(p));
}
void VkList::cull(CullFaces faces) {
    vkCmdSetCullMode(set.cb, faces == CullFaces::Front  ? VK_CULL_MODE_FRONT_BIT
                             : faces == CullFaces::Back ? VK_CULL_MODE_BACK_BIT
                                                        : VK_CULL_MODE_NONE);
}
// The offset is a multiple of 4 and the indices lie inside the buffer (the core's checks): VUID-vkCmdBindIndexBuffer-
// offset-08783 and -08784. No vertex offset, first index or first instance; the pipeline has no primitive restart.
void VkList::drawIndexed(Pipeline& p, const void* push, uint32_t bytes, const SlotView& indices, uint64_t offset,
                         uint32_t count, uint32_t instances) {
    if (indexedPipe != &p) markIndexed();
    bind(static_cast<VkPipe&>(p), push, bytes);
    vkCmdBindIndexBuffer(set.cb, reinterpret_cast<VkBuffer>(indices.buffer), indices.offset + offset,
                         VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(set.cb, count, instances, 0, 0, 0);
    if (b.marksOn) indexedPipe = &static_cast<VkPipe&>(p), ++indexedDraws;
}

// ---- Rays (gpu.h, "Rays") -------------------------------------------------------------------------------------------

namespace {
VkBuildAccelerationStructureFlagsKHR buildFlags(const StructureDesc& d) {
    VkBuildAccelerationStructureFlagsKHR f = d.fastBuild ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR
                                                         : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    if (d.refit) f |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;
    if (d.compact) f |= VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
    return f;
}
// The geometry a description says, with no data (its sizes' question), which a build then points at some.
VkAccelerationStructureGeometryKHR triangleGeometry(const TriangleDesc& t) {
    VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    g.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    // A query is offered a triangle that is not opaque once a ray at most: a kernel that multiplies what each layer lets
    // through counts none twice.
    g.flags = t.opaque ? VK_GEOMETRY_OPAQUE_BIT_KHR : VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
    auto& x = g.geometry.triangles = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR};
    x.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    x.vertexStride = t.stride;
    x.maxVertex = t.vertices - 1;
    x.indexType = t.indexed ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_NONE_KHR;
    // Whether there is a transform is part of the sizes' question; which is not.
    x.transformData.deviceAddress = t.transformed ? 16 : 0;
    return g;
}
VkAccelerationStructureGeometryKHR instanceGeometry(VkDeviceAddress records) {
    VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    g.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    g.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR};
    g.geometry.instances.data.deviceAddress = records;
    return g;
}
VkAccelerationStructureBuildGeometryInfoKHR buildInfo(const StructureDesc& d, const VkAccelerationStructureGeometryKHR* g,
                                                      uint32_t n) {
    VkAccelerationStructureBuildGeometryInfoKHR i{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    i.type = d.top ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    i.flags = buildFlags(d);
    i.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    i.geometryCount = n;
    i.pGeometries = g;
    return i;
}
}  // namespace

StructureSizes VkBackend::structureSizes(const StructureDesc& d) const {
    std::vector<VkAccelerationStructureGeometryKHR> g;
    std::vector<uint32_t> counts;
    if (d.top) {
        g.push_back(instanceGeometry(0)), counts.push_back(d.instances);
    } else {
        for (const TriangleDesc& t : d.triangles) g.push_back(triangleGeometry(t)), counts.push_back(t.triangles);
    }
    const VkAccelerationStructureBuildGeometryInfoKHR info = buildInfo(d, g.data(), uint32_t(g.size()));
    VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    ray.sizes(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, counts.data(), &z);
    return {z.accelerationStructureSize, z.buildScratchSize, d.refit ? z.updateScratchSize : 0, {}};
}

// Made with no lock held (the driver may raise a validation message, which reaches the core), then published; a thread
// that lost the race lets its own go.
std::shared_ptr<VkStructure> VkBackend::structureOver(const StructureView& v) {
    const VkBuffer buffer = reinterpret_cast<VkBuffer>(v.slot.buffer);
    const StructureKey key{v.slot.offset + v.offset, v.bytes, v.top};
    {
        std::lock_guard<std::mutex> l(structuresM);
        auto& of = structures[buffer].of;
        if (auto it = of.find(key); it != of.end()) {
            it->second.used = ++structureUses;
            return it->second.s;
        }
    }
    VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    ci.buffer = buffer;
    ci.offset = key.offset;
    ci.size = key.bytes;
    ci.type = v.top ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    VkAccelerationStructureKHR object = VK_NULL_HANDLE;
    // testing (FailStructure): refused as a driver out of memory would be; the driver is not called.
    const VkResult r = armStructureFail.exchange(false) ? VK_ERROR_OUT_OF_DEVICE_MEMORY : ray.create(dev, &ci, nullptr, &object);
    if (r == VK_ERROR_DEVICE_LOST) lostOnError(r, 0, "an acceleration structure's creation failed");
    if (r != VK_SUCCESS) {
        noteRefusal(std::string("an acceleration structure (vkCreateAccelerationStructureKHR returned ") + vkResultName(r) + ")",
                    outOfMemory(r));
        return nullptr;
    }
    countDriver(DriverOp::Made, DriverClass::Structure);
    auto made = std::make_shared<VkStructure>();
    made->dev = dev, made->destroy = ray.destroy, made->object = object;
    VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
    ai.accelerationStructure = object;
    made->address = ray.address(dev, &ai);
    std::vector<std::shared_ptr<VkStructure>> gone;  // let go of after the lock
    std::lock_guard<std::mutex> l(structuresM);
    BufferStructures<VkStructure>& bs = structures[buffer];
    auto& e = bs.of.emplace(key, BufferStructures<VkStructure>::Entry{made, 0}).first->second;
    e.used = ++structureUses;
    const std::shared_ptr<VkStructure> s = e.s;
    if (bs.of.size() >= bs.sweepAt) bs.sweep(gone);
    return s;
}

VkStructure* VkList::structure(const StructureView& v) {
    return structures.find(v, [&] { return b.structureOver(v); });
}

uint64_t VkList::structureHandle(const StructureView& v) {
    // Slang 2026.23.1's DescriptorHandle<RaytracingAccelerationStructure> is, in SPIR-V, the structure's device address
    // (OpConvertUToAccelerationStructureKHR): no descriptor names one, and the table has none.
    const VkStructure* s = structure(v);
    return s ? s->address : 0;
}

void VkList::buildBottom(std::span<const BottomView> builds) {
    std::vector<std::vector<VkAccelerationStructureGeometryKHR>> geometry(builds.size());
    std::vector<std::vector<VkAccelerationStructureBuildRangeInfoKHR>> ranges(builds.size());
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> infos;
    std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> rangesOf;
    for (size_t i = 0; i < builds.size(); ++i) {
        const BottomView& v = builds[i];
        for (size_t k = 0; k < v.triangles.size(); ++k) {
            const TriangleDesc& t = v.desc->triangles[k];
            VkAccelerationStructureGeometryKHR g = triangleGeometry(t);
            auto& x = g.geometry.triangles;
            x.vertexData.deviceAddress = v.triangles[k].vertices.address();
            x.indexData.deviceAddress = t.indexed ? v.triangles[k].indices.address() : 0;
            x.transformData.deviceAddress = t.transformed ? v.triangles[k].transform.address() : 0;
            geometry[i].push_back(g);
            ranges[i].push_back({t.triangles, 0, 0, 0});
        }
        VkAccelerationStructureBuildGeometryInfoKHR info = buildInfo(*v.desc, geometry[i].data(), uint32_t(geometry[i].size()));
        const VkStructure *into = structure(v.into), *from = v.from ? structure(*v.from) : nullptr;
        if (!into || (v.from && !from)) return;  // noted: the core refuses the recording
        if (from) info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR, info.srcAccelerationStructure = from->object;
        info.dstAccelerationStructure = into->object;
        info.scratchData.deviceAddress = v.scratch.address();
        infos.push_back(info), rangesOf.push_back(ranges[i].data());
    }
    b.ray.build(set.cb, uint32_t(infos.size()), infos.data(), rangesOf.data());
    built = true;
}

void VkList::buildTop(const TopView& v) {
    static_assert(sizeof(VkAccelerationStructureInstanceKHR) == sizeof(InstanceRecord) &&
                  offsetof(VkAccelerationStructureInstanceKHR, accelerationStructureReference) ==
                      offsetof(InstanceRecord, structure) &&
                  VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR == 1 &&
                  VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR == 4 && VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR == 8);
    const VkStructure* s = nullptr;
    for (size_t i = 0; i < v.instances.size(); ++i) {
        const Instance& in = v.instances[i];
        // Instances of one mesh mostly follow one another.
        if (!s || !samePlace(v.structures[i], v.structures[i - 1])) s = structure(v.structures[i]);
        if (!s) return;  // noted
        InstanceRecord r;
        std::memcpy(r.transform, in.transform, sizeof r.transform);
        r.index = in.index | uint32_t(in.mask) << 24;
        r.flags = instanceFlags(in.opacity) << 24;
        r.structure = s->address;
        std::memcpy(v.recordsCpu + i * sizeof r, &r, sizeof r);
    }
    if (!v.recordsCpu)
        for (const StructureView& x : v.structures)
            if (!structure(x)) return;  // noted; the list keeps each until its submission has ended
    const VkStructure* into = structure(v.into);
    if (!into) return;
    const VkAccelerationStructureGeometryKHR g = instanceGeometry(v.records.address());
    VkAccelerationStructureBuildGeometryInfoKHR info = buildInfo(*v.desc, &g, 1);
    info.dstAccelerationStructure = into->object;
    info.scratchData.deviceAddress = v.scratch.address();
    const VkAccelerationStructureBuildRangeInfoKHR range{v.count, 0, 0, 0};
    const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
    b.ray.build(set.cb, 1, &info, &ranges);
    built = true;
}

void VkList::references(std::span<const StructureView> from, std::byte* to) {
    for (const StructureView& v : from) {
        const VkStructure* s = structure(v);
        if (!s) return;
        std::memcpy(to, &s->address, 8), to += 8;
    }
}

void VkList::compactedSizes(std::span<const StructureView> from, const BuildBytes& to) {
    std::vector<VkAccelerationStructureKHR> objects;
    for (const StructureView& v : from) {
        const VkStructure* s = structure(v);
        if (!s) return;
        objects.push_back(s->object);
    }
    if (!set.sizes) {
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR;
        qi.queryCount = kCompactedSizesPerList;
        countDriver(DriverOp::Made, DriverClass::QueryPool);
        if (const VkResult r = vkCreateQueryPool(b.dev, &qi, nullptr, &set.sizes); r != VK_SUCCESS) {
            set.sizes = VK_NULL_HANDLE;
            return noteRefusal(std::string("the query of compacted sizes (vkCreateQueryPool returned ") + vkResultName(r) + ")",
                               outOfMemory(r));
        }
    }
    const uint32_t first = sizesAsked, n = uint32_t(from.size());
    sizesAsked += n;
    vkCmdResetQueryPool(set.cb, set.sizes, first, n);
    b.ray.properties(set.cb, n, objects.data(), VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, set.sizes, first);
    // The copy waits for the queries itself (WAIT), a transfer whose write the pass declares at the copy stage.
    vkCmdCopyQueryPoolResults(set.cb, set.sizes, first, n, reinterpret_cast<VkBuffer>(to.slot.buffer),
                              to.slot.offset + to.offset, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
}

void VkList::compact(const StructureView& from, const StructureView& into) {
    const VkStructure *s = structure(from), *d = structure(into);
    if (!s || !d) return;
    VkCopyAccelerationStructureInfoKHR ci{VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR};
    ci.src = s->object, ci.dst = d->object;
    ci.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
    b.ray.copy(set.cb, &ci);
    built = true;
}

void VkList::close() {
    markIndexed();  // inside the render pass: nothing may be recorded after one that suspends
    if (b.marksOn && nativeOpen) b.mark(set, "native, pass " + std::to_string(pass));
    if (rendering) vkCmdEndRendering(set.cb);
    rendering = nativeOpen = false;
    // A device rule on its evidence, as #343's (src/derive.cpp, computeSrc), and as valid on every driver. On an L4 with
    // NVIDIA's 615.71.10 the wait for a build is lost where a dispatch comes between the build and the barrier that names it:
    // rays asked behind that barrier met nothing, or what the memory held before, until the build was done. No masks of that
    // barrier cured it but all commands and all memory in its second half; any barrier at once after the build does,
    // whatever its second half names (this one, the least). Rays.WaitForABuildThatAnotherDispatchFollowed shows it.
    if (std::exchange(built, false))
        b.recordBarrier(set.cb, {Barrier::Pipeline, {kStageStructure, kAccStructureWrite, kStageStructure, kAccStructureRead}, false});
    fillLives(std::exchange(fillAfter, {}));
    bound = VK_NULL_HANDLE;
    tableBound[0] = tableBound[1] = false;  // a native pass may have bound its own sets
}

void VkList::end() {
    if (rendering) close();
    vkEndCommandBuffer(set.cb);
    ended = true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Submission and completion
// ---------------------------------------------------------------------------------------------------------------------

void VkBackend::submit(const std::shared_ptr<const SubmissionRec>& rec) {
    std::vector<Message> before;
    {
        std::lock_guard<std::mutex> l(m);
        before.swap(early);
    }
    for (const Message& e : before) core->raise(incidentOf(e));
    Flight f;
    f.serial = rec->serial;
    f.rec = rec;
    std::vector<VkCommandBufferSubmitInfo> cbs;
    auto add = [&](VkCommandBuffer cb) {
        VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        ci.commandBuffer = cb;
        cbs.push_back(ci);
    };
    // A submission with no work (its segments all empty: gpu.h, Outcome; no copies at its head) gets no command buffer
    // of a segment and no timing pair: a batch with its serial's signal, which signals after every earlier batch's
    // work, and the initialisation of new images when there are any (the layer's own, as at any submission's head).
    const bool noWork = rec->segments.empty() && rec->head.empty() && rec->uploads.empty() && rec->nativeUploads.empty();
    // The head: new images to GENERAL, then the upload batch and its dependency.
    std::vector<InitEntry> init;
    {
        std::lock_guard<std::mutex> l(m);
        init.swap(pendingInit);
        for (const InitEntry& e : init) initPins.push_back({rec->serial, e.image, e.memory});  // until it ends
    }
    // Its GPU interval (Completion::gpuStartNs, gpuEndNs), where submission timing is on: a timestamp before everything
    // and one after. Off, nothing of it is recorded (DeviceOptions::submissionTiming).
    CmdSet timingSet;
    if (facts_.timestamps && submissionTiming && !noWork) {
        ++timingWork;
        timingSet = takeSet();
        if (!timingSet.queries) {
            VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            qi.queryCount = queriesPerList;
            countDriver(DriverOp::Made, DriverClass::QueryPool);
            vkCreateQueryPool(dev, &qi, nullptr, &timingSet.queries);
        }
        vkCmdResetQueryPool(timingSet.cb, timingSet.queries, 0, 2);
        vkCmdWriteTimestamp2(timingSet.cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, timingSet.queries, 0);
        vkEndCommandBuffer(timingSet.cb);
        add(timingSet.cb);
        f.glue.push_back(timingSet);
        f.timing = timingSet.queries;
    }
    const bool uploadsRecorded = !rec->nativeUploads.empty();
    if (!init.empty() || (!rec->head.empty() && !uploadsRecorded)) {
        CmdSet g = takeSet();
        if (!init.empty()) {
            std::vector<VkImageMemoryBarrier2> ib;
            for (const InitEntry& e : init) ib.push_back(firstUse(e.image, e.aspect, VK_PIPELINE_STAGE_2_NONE, 0));
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.imageMemoryBarrierCount = uint32_t(ib.size());
            di.pImageMemoryBarriers = ib.data();
            vkCmdPipelineBarrier2(g.cb, &di);
        }
        if (!uploadsRecorded) recordCopies(g.cb, rec->head, rec->uploads);
        if (marksOn) mark(g, "the submission's head");
        vkEndCommandBuffer(g.cb);
        add(g.cb);
        f.glue.push_back(g);
    }
    // The copies recorded at commit, attached in order ahead of every segment (NX3).
    for (const auto& n : rec->nativeUploads) add(static_cast<VkUpload&>(*n).set.cb);
    for (const SegmentRec& s : rec->segments) {
        for (const auto& n : s.native)
            if (n) add(static_cast<VkList&>(*n).set.cb);
        if (!s.end.empty()) {
            CmdSet g = takeSet();
            for (const Command& c : s.end)
                if (c.kind == Command::Barrier) recordBarrier(g.cb, c.barrier);
            vkEndCommandBuffer(g.cb);
            add(g.cb);
            f.glue.push_back(g);
        }
    }
    if (f.timing) {
        CmdSet e = takeSet();
        vkCmdWriteTimestamp2(e.cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, f.timing, 1);
        vkEndCommandBuffer(e.cb);
        add(e.cb);
        f.glue.push_back(e);
    }
    bool refuse = false, throwNow = false;
    {
        std::lock_guard<std::mutex> l(m);
        throwNow = std::exchange(armThrow, false);
        f.fail = std::exchange(armFail, false);
        f.lose = std::exchange(armLose, false);
        f.loseDevice = std::exchange(armLoseDevice, VK_SUCCESS);
        refuse = std::exchange(armRefuse, false);
        if (f.fail) f.what = "the device failed the submission (testing::failSubmission)";
    }
    VkSemaphoreSubmitInfo sig{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    sig.semaphore = timeline;
    sig.value = rec->serial;
    sig.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = uint32_t(cbs.size());
    si.pCommandBufferInfos = cbs.data();
    si.signalSemaphoreInfoCount = f.lose ? 0 : 1;  // testing: a lost completion signal (the watchdog's case)
    si.pSignalSemaphoreInfos = &sig;
    if (throwNow) throw std::runtime_error("the Vulkan submit threw before its batch (testing: ThrowSubmission)");
    // testing (RefuseSubmission): the queue refuses this batch, as a driver out of memory would; it is not called.
    const VkResult r = refuse ? VK_ERROR_OUT_OF_DEVICE_MEMORY : vkQueueSubmit2(queue, 1, &si, VK_NULL_HANDLE);
    // A refused batch is a lost device: the process ends here, on the submitting thread (gpu.h).
    if (r != VK_SUCCESS) vkLost(r, rec->serial, "the queue refused the batch (vkQueueSubmit2)");
    {
        std::lock_guard<std::mutex> l(m);
        lastSubmitted.store(rec->serial, std::memory_order_relaxed);
        flights.push_back(std::move(f));
    }
    cv.notify_all();
}

void VkBackend::drain(Serial serial) {
    std::unique_lock<std::mutex> l(m);
    cv.wait(l, [&] { return doneSerial.load() >= serial || stopping; });
}

uint64_t VkBackend::timestamp(const StampKey& k) {
    std::lock_guard<std::mutex> l(m);
    auto it = stampsDone.find(k);
    return it == stampsDone.end() ? 0 : it->second;
}

void VkBackend::complete() {
    // Delivered as it leaves: its record, and the native lists and copies in it, go with no lock of the backend's held
    // (a list's and a copy's destructor give their command buffers back through it).
    const auto popFront = [this](Serial serial) {
        std::vector<CmdSet> glue;
        std::shared_ptr<const SubmissionRec> keep;
        {
            std::lock_guard<std::mutex> l(m);
            glue = std::move(flights.front().glue);
            keep = std::move(flights.front().rec);
            flights.pop_front();
            doneSerial = serial;
        }
        for (CmdSet& g : glue) giveSet(g);
        keep.reset();
        cv.notify_all();
    };
    for (;;) {
        Flight* f = nullptr;
        {
            std::unique_lock<std::mutex> l(m);
            cv.wait(l, [&] { return stopping || !flights.empty(); });
            if (flights.empty()) return;
            f = &flights.front();
        }
        const Serial serial = f->serial;
        VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
        wi.semaphoreCount = 1;
        wi.pSemaphores = &timeline;
        wi.pValues = &serial;
        VkResult r;
        do r = vkWaitSemaphores(dev, &wi, 100'000'000);  // 100 ms, then look again
        while (r == VK_TIMEOUT);
        // When this thread first saw it ended: no earlier than the device's end, and late by however long this thread
        // was elsewhere (a hook). With the observer on, the earlier of this and the observer's stamp is the host end.
        const uint64_t sight = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                            std::chrono::steady_clock::now().time_since_epoch())
                                            .count());
        if (r == VK_SUCCESS && f->loseDevice != VK_SUCCESS) r = f->loseDevice;  // testing: lost as it completes
        // Any result but success (and timeout) is a lost device: the process ends here (gpu.h).
        if (r != VK_SUCCESS) vkLost(r, serial, "the completion's wait on the timeline failed");
        {
            std::lock_guard<std::mutex> l(m);
            unpin(serial);  // it ended: what its head initialises is no longer named by it
        }
        // Its timestamps (ns), read before the core reads them at delivery.
        std::map<StampKey, uint64_t> stamps;
        if (facts_.timestamps)
            for (const SegmentRec& s : f->rec->segments)
                for (const auto& n : s.native) {
                    if (!n) continue;
                    auto& vl = static_cast<VkList&>(*n);
                    for (auto [pass, q] : vl.timestamps) {
                        uint64_t v = 0;
                        if (lostOnError(vkGetQueryPoolResults(dev, vl.set.queries, q, 1, sizeof v, &v, sizeof v,
                                                              VK_QUERY_RESULT_64_BIT),
                                        serial, "reading a pass's timestamp failed") == VK_SUCCESS)
                            stamps[{serial, s.recording, pass}] = uint64_t(double(v) * tsPeriod);
                    }
                }
        const bool failed = f->fail;
        {
            std::lock_guard<std::mutex> l(m);
            for (auto& x : stamps) stampsDone.insert(x);
            while (stampsDone.size() > 64 * size_t(queriesPerList)) stampsDone.erase(stampsDone.begin());
        }
        uint64_t start = 0, end = 0;
        if (f->timing && !failed) {
            uint64_t v[2] = {};
            if (lostOnError(vkGetQueryPoolResults(dev, f->timing, 0, 2, sizeof v, v, sizeof v[0], VK_QUERY_RESULT_64_BIT),
                            serial, "reading the submission's timestamps failed") == VK_SUCCESS)
                start = uint64_t(double(v[0]) * tsPeriod), end = uint64_t(double(v[1]) * tsPeriod);
        }
        uint64_t hostEnd = 0;
        if (observerOn.load(std::memory_order_relaxed)) {
            const uint64_t stamp = endedOnHost(serial);
            hostEnd = stamp && stamp < sight ? stamp : sight;
        }
        // Its command sets go back to the pool before the core is told it ended (backendFinished delivers it): the
        // device has ended them (the timeline passed its serial) and their timestamps are read. A loop whose slot
        // comes back with the delivery then holds at most its depth's sets, never one frame's more, so a depth the
        // pool has served makes none (gpu.h, "A steady frame frees nothing and creates nothing"). The lists and
        // copies, which go with the last reference to the record, then give nothing back.
        {
            std::vector<CmdSet> glue;
            {
                std::lock_guard<std::mutex> l(m);
                glue = std::move(f->glue);
            }
            for (CmdSet& g : glue) giveSet(g);
            if (f->rec) {
                for (const auto& n : f->rec->nativeUploads) static_cast<VkUpload&>(*n).giveBack();
                for (const SegmentRec& s : f->rec->segments)
                    for (const auto& n : s.native)
                        if (n) static_cast<VkList&>(*n).giveBack();
            }
        }
        std::vector<Incident> errs;
        if (failed) {  // the test hook's verdict (testing::failSubmission): no native code
            Incident e;
            e.source = IncidentSource::Injected, e.domain = IncidentDomain::Layer;
            e.code = int64_t(LayerRule::Injected), e.codeName = layerRuleName(LayerRule::Injected);
            e.text = f->what;
            errs.push_back(std::move(e));
        }
        core->backendFinished(serial, errs, start, end, hostEnd);
        popFront(serial);
    }
}

void VkBackend::observeDeviceEnds() {
    std::lock_guard<std::mutex> ol(obsM);
    if (observer.joinable() || obsStop) return;
    observerOn = true;
    observer = std::thread([this] { observe(); });
}

// It waits on the timeline for the next serial, made or not, 100 ms at a time, and looks at the stop flag between
// waits, so it never blocks the close; shutdown joins it before the timeline is destroyed. A failed wait is a lost
// device: the process ends on this thread (gpu.h). A jump of the counter stamps every serial it passed with
// one time, which keeps each a lower bound on the hold; a submission that failed at the queue is stamped when a later
// value passes it, or not at all, and then its host end is the completion thread's first sight.
void VkBackend::observe() {
    Serial next = doneSerial.load() + 1;
    while (!obsStop.load()) {
        VkSemaphoreWaitInfo wi{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
        wi.semaphoreCount = 1;
        wi.pSemaphores = &timeline;
        wi.pValues = &next;
        VkResult r = vkWaitSemaphores(dev, &wi, 100'000'000);  // 100 ms, then look at the stop flag again
        if (armObservedLoss.exchange(false)) r = VK_ERROR_DEVICE_LOST;  // testing: Hook::LoseObservedEnd
        if (r == VK_TIMEOUT) continue;
        if (r != VK_SUCCESS) vkLost(r, 0, "the end-time observer's wait on the timeline failed");
        const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
        uint64_t value = next;
        lostOnError(vkGetSemaphoreCounterValue(dev, timeline, &value), 0,
                    "the end-time observer's read of the completion counter failed");
        if (value < next) value = next;
        for (Serial s = next; s <= value; ++s) endStamps.put(s, now);
        next = value + 1;
    }
}

// The marks of what is outstanding, on the watchdog's way to its abort. They are read on a thread of their own, given two
// seconds: that thread takes `m` and calls the driver, and either may be held by whatever is stuck, while this one must
// go on to abort whatever they do. It alone writes, what the other has read by then: two writers would race for the mode
// of fd 2 (watchdogWrite), and one of them could then wait on a full pipe.
void VkBackend::reportMarks() {
    struct Read {
        std::mutex m;  // held for an append or a move only
        std::string text;
        bool done = false;
    };
    const auto read = std::make_shared<Read>();
    try {
        std::thread([this, read] {
            readMarks([&](std::string s) {
                std::lock_guard<std::mutex> l(read->m);
                read->text += s;
            });
            std::lock_guard<std::mutex> l(read->m);
            read->done = true;
        }).detach();
    } catch (const std::system_error&) {
        return;  // no thread to be had: the abort's own line alone
    }
    std::string text;
    bool done = false;
    for (int i = 0; i < 40 && !done; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        std::lock_guard<std::mutex> l(read->m);
        done = read->done;
        if (done || i == 39) text = std::move(read->text);
    }
    if (!done) text += "[gpu][vulkan] marks: not read within 2 s (the backend's lock or the driver)\n";
    watchdogWrite(text.data(), text.size());
}

void VkBackend::readMarks(const std::function<void(std::string)>& say) {
    // Under `m` a flight whose serial the timeline has not reached still has its command sets: the completion thread
    // takes `m` between its wait and their return (complete()). One it has reached is left out: its sets may be another
    // list's by now.
    std::lock_guard<std::mutex> l(m);
    uint64_t ended = 0;
    if (vkGetSemaphoreCounterValue(dev, timeline, &ended) != VK_SUCCESS)
        return say("[gpu][vulkan] marks: not read: the device is lost\n");
    size_t outstanding = 0;
    for (const Flight& f : flights) {
        if (f.serial <= ended) continue;
        ++outstanding;
        std::vector<MarkState> marks;
        uint64_t leftOut = 0;
        VkResult r = VK_SUCCESS;
        const auto add = [&](const CmdSet& s) {
            if (!s.marks) return;
            const Marks& k = *s.marks;
            leftOut += k.leftOut;
            for (size_t at = 0; at < k.names.size(); at += kMarksPerPool) {
                const size_t n = std::min<size_t>(kMarksPerPool, k.names.size() - at);
                std::vector<std::array<uint64_t, 2>> v(n);  // the timestamp, and whether it was written
                const VkResult q = vkGetQueryPoolResults(
                    dev, k.pools[at / kMarksPerPool], 0, uint32_t(n), n * sizeof v[0], v.data(), sizeof v[0],
                    VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
                if (q < 0) r = q;
                for (size_t i = 0; i < n; ++i) marks.push_back({&k.names[at + i], v[i][1] != 0});
            }
        };
        // In the order the submission runs them (submit()); of its glue only the head's has marks.
        for (const CmdSet& g : f.glue) add(g);
        for (const auto& n : f.rec->nativeUploads) add(static_cast<VkUpload&>(*n).set);
        for (const SegmentRec& s : f.rec->segments)
            for (const auto& n : s.native)
                if (n) add(static_cast<VkList&>(*n).set);
        say(r == VK_SUCCESS ? marksReport("vulkan", f.serial, marks, leftOut)
                            : "[gpu][vulkan] marks: submission " + std::to_string(f.serial) + ": not read: " +
                                  vkResultName(r) + "\n");
    }
    if (!outstanding) say("[gpu][vulkan] marks: no submission is outstanding on the device\n");
}

void VkBackend::watch() {
    // The bound is on delivery (DeliveryWatch). What the device has ended is the timeline semaphore's value, read with
    // no lock.
    DeliveryWatch watch;
    const auto bound = facts_.executor == Executor::Cpu ? processorStallBound() : guard ? kGuardedStallBound : kStallBound;
    const bool lines = deliveryLinesAsked();
    std::unique_lock<std::mutex> l(watchM);
    while (!watchCv.wait_for(l, std::chrono::milliseconds(250), [&] { return watchStop; })) {
        uint64_t ended = 0;
        VkResult r = vkGetSemaphoreCounterValue(dev, timeline, &ended);
        if (armCounterLoss.exchange(false)) r = VK_ERROR_DEVICE_LOST;  // testing: Hook::LoseCounterRead
        // A loss here ends the process now: on an idle device nothing outstanding would ever trip the stall bound.
        lostOnError(r, 0, "the watchdog's read of the completion counter failed");
        ended = std::max<uint64_t>(ended, doneSerial.load());
        char line[1024];
        const auto now = DeliveryWatch::Clock::now();
        if (watch.observe(delivery, ended, now, line, sizeof line, "vulkan", bound)) {
            if (marksOn) reportMarks();
            stallAbort("%s", line);
        }
        if (lines && watch.periodic(delivery, now, line, sizeof line, "vulkan")) watchdogWrite(line, std::strlen(line));
    }
}

}  // namespace

std::unique_ptr<BackendImpl> makeVulkanBackend(const DeviceOptions& opt, std::string* error) {
    auto b = std::make_unique<VkBackend>();
    if (!b->init(opt, error)) return nullptr;
    return b;
}

}  // namespace palladion::gpu::detail
