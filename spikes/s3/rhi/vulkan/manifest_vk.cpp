// Palladion S3 spike — the Vulkan backend's capability manifest (S3_VK_MANIFEST=1), and the optional features the
// capability probes need (S3_VK_CAPS_FEATURES=1, set by s3caps). Everything printed here is the device's own report
// (vkGetPhysicalDevice*), one "[vulkan][manifest] ..." line per fact group, for the native-first RHI revision:
// which native capabilities exist on the device and in what form.
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace rhi {
namespace {

#define P(...) fprintf(stderr, "[vulkan][manifest] " __VA_ARGS__)

std::string bits(uint32_t v, std::initializer_list<std::pair<uint32_t, const char*>> names) {
    std::string s;
    for (auto& [b, n] : names)
        if (v & b) { s += s.empty() ? "" : "|"; s += n; v &= ~b; }
    if (v) { char x[24]; snprintf(x, sizeof x, "%s0x%x", s.empty() ? "" : "|", v); s += x; }
    return s.empty() ? "none" : s;
}
std::string stages(uint32_t v) {
    return bits(v, {{VK_SHADER_STAGE_VERTEX_BIT, "vert"}, {VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, "tesc"}, {VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, "tese"},
                    {VK_SHADER_STAGE_GEOMETRY_BIT, "geom"}, {VK_SHADER_STAGE_FRAGMENT_BIT, "frag"}, {VK_SHADER_STAGE_COMPUTE_BIT, "comp"},
                    {VK_SHADER_STAGE_TASK_BIT_EXT, "task"}, {VK_SHADER_STAGE_MESH_BIT_EXT, "mesh"}, {VK_SHADER_STAGE_RAYGEN_BIT_KHR, "rgen"},
                    {VK_SHADER_STAGE_ANY_HIT_BIT_KHR, "ahit"}, {VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR, "chit"}, {VK_SHADER_STAGE_MISS_BIT_KHR, "miss"},
                    {VK_SHADER_STAGE_INTERSECTION_BIT_KHR, "isec"}, {VK_SHADER_STAGE_CALLABLE_BIT_KHR, "call"}});
}
std::string samples(uint32_t v) {
    std::string s;
    for (uint32_t c = 1; c <= 64; c <<= 1)
        if (v & c) s += (s.empty() ? "" : ",") + std::to_string(c);
    return s.empty() ? "none" : s;
}
const char* yn(VkBool32 b) { return b ? "yes" : "NO"; }

struct Exts {
    std::vector<VkExtensionProperties> list;
    bool has(const char* e) const { for (auto& x : list) if (!strcmp(x.extensionName, e)) return true; return false; }
};
Exts deviceExtensions(VkPhysicalDevice phys) {
    Exts e;
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, nullptr);
    e.list.resize(n);
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, e.list.data());
    return e;
}

// Extension feature structs, chained only when the device has the extension.
struct ExtFeatures {
    VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT interlock{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT};
    VkPhysicalDeviceShaderAtomicFloatFeaturesEXT atomicFloat{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT};
    VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT atomicFloat2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_2_FEATURES_EXT};
    VkPhysicalDeviceShaderImageAtomicInt64FeaturesEXT imageInt64{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_IMAGE_ATOMIC_INT64_FEATURES_EXT};
    VkPhysicalDeviceDescriptorBufferFeaturesEXT descBuffer{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_FEATURES_EXT};
    VkPhysicalDeviceShaderTileImageFeaturesEXT tileImage{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_TILE_IMAGE_FEATURES_EXT};
    VkPhysicalDeviceShaderQuadControlFeaturesKHR quadControl{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_QUAD_CONTROL_FEATURES_KHR};
    bool hasInterlock = false, hasAtomicFloat = false, hasAtomicFloat2 = false, hasImageInt64 = false, hasDescBuffer = false, hasTileImage = false, hasQuadControl = false;
    // Links the structs of the extensions present into a chain and returns its head (or `next`).
    void* chain(const Exts& e, void* next) {
        auto link = [&](bool have, auto& s) { if (have) { s.pNext = next; next = &s; } };
        link(hasInterlock = e.has(VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME), interlock);
        link(hasAtomicFloat = e.has(VK_EXT_SHADER_ATOMIC_FLOAT_EXTENSION_NAME), atomicFloat);
        link(hasAtomicFloat2 = e.has(VK_EXT_SHADER_ATOMIC_FLOAT_2_EXTENSION_NAME), atomicFloat2);
        link(hasImageInt64 = e.has(VK_EXT_SHADER_IMAGE_ATOMIC_INT64_EXTENSION_NAME), imageInt64);
        link(hasDescBuffer = e.has(VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME), descBuffer);
        link(hasTileImage = e.has(VK_EXT_SHADER_TILE_IMAGE_EXTENSION_NAME), tileImage);
        link(hasQuadControl = e.has(VK_KHR_SHADER_QUAD_CONTROL_EXTENSION_NAME), quadControl);
        return next;
    }
};

} // namespace

void printVulkanManifest(VkPhysicalDevice phys) {
    const Exts ext = deviceExtensions(phys);

    // ---- properties
    VkPhysicalDeviceVulkan11Properties p11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceVulkan13Properties p13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES};
    VkPhysicalDeviceVulkan14Properties p14{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_PROPERTIES};
    VkPhysicalDeviceDescriptorBufferPropertiesEXT pdb{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    VkPhysicalDeviceProperties base;
    vkGetPhysicalDeviceProperties(phys, &base);
    const bool v14 = VK_API_VERSION_MINOR(base.apiVersion) >= 4;
    p2.pNext = &p11;
    p11.pNext = &p12;
    p12.pNext = &p13;
    void* tail = nullptr;
    if (v14) { p13.pNext = &p14; tail = &p14; } else tail = &p13;
    if (ext.has(VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME)) static_cast<VkBaseOutStructure*>(tail)->pNext = reinterpret_cast<VkBaseOutStructure*>(&pdb);
    vkGetPhysicalDeviceProperties2(phys, &p2);
    const VkPhysicalDeviceLimits& L = p2.properties.limits;

    // ---- features
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan14Features f14{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES};
    ExtFeatures xf;
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f11;
    f11.pNext = &f12;
    f12.pNext = &f13;
    f13.pNext = v14 ? static_cast<void*>(&f14) : nullptr;
    void* xhead = xf.chain(ext, nullptr);
    (v14 ? f14.pNext : f13.pNext) = xhead;
    vkGetPhysicalDeviceFeatures2(phys, &f2);
    const VkPhysicalDeviceFeatures& F = f2.features;

    // The first round's manifest lines (formats the prototype renders to, and three limits), unchanged.
    {
        auto fmtHas = [&](VkFormat f, VkFormatFeatureFlags b) {
            VkFormatProperties fp;
            vkGetPhysicalDeviceFormatProperties(phys, f, &fp);
            return (fp.optimalTilingFeatures & b) == b;
        };
        auto msaa4 = [&](VkFormat f) {
            VkImageFormatProperties ip;
            if (vkGetPhysicalDeviceImageFormatProperties(phys, f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0, &ip) != VK_SUCCESS) return false;
            return (ip.sampleCounts & VK_SAMPLE_COUNT_4_BIT) != 0;
        };
        struct F { const char* name; VkFormat f; bool color; };
        F fs[] = {{"rgba16float", VK_FORMAT_R16G16B16A16_SFLOAT, true}, {"rg16uint", VK_FORMAT_R16G16_UINT, true}, {"rgba8uint", VK_FORMAT_R8G8B8A8_UINT, true},
                  {"r32uint", VK_FORMAT_R32_UINT, true}, {"r32float", VK_FORMAT_R32_SFLOAT, true}, {"rg32float", VK_FORMAT_R32G32_SFLOAT, true},
                  {"rgba32float", VK_FORMAT_R32G32B32A32_SFLOAT, true}, {"r8unorm", VK_FORMAT_R8_UNORM, true}, {"rgba8unorm", VK_FORMAT_R8G8B8A8_UNORM, true}};
        for (auto& f : fs)
            fprintf(stderr, "[vulkan][manifest] format %-12s attach=%d blend=%d msaa4=%d\n", f.name, fmtHas(f.f, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT),
                    fmtHas(f.f, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT), msaa4(f.f));
        VkImageFormatProperties ip;
        vkGetPhysicalDeviceImageFormatProperties(phys, VK_FORMAT_D32_SFLOAT, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 0, &ip);
        fprintf(stderr, "[vulkan][manifest] format depth32float msaa4=%d\n", (ip.sampleCounts & VK_SAMPLE_COUNT_4_BIT) != 0);
        fprintf(stderr, "[vulkan][manifest] limits standardSampleLocations=%d maxStorageBufferRange=%u maxColorAttachments=%u timestampPeriod=%f\n", base.limits.standardSampleLocations,
                base.limits.maxStorageBufferRange, base.limits.maxColorAttachments, base.limits.timestampPeriod);
    }

    P("device %s api %u.%u.%u vendor 0x%04x device 0x%04x driver %s %s\n", p2.properties.deviceName, VK_API_VERSION_MAJOR(base.apiVersion), VK_API_VERSION_MINOR(base.apiVersion),
      VK_API_VERSION_PATCH(base.apiVersion), base.vendorID, base.deviceID, p12.driverName, p12.driverInfo);

    // queues: more than one queue, timestamps on each
    uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qf(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, qf.data());
    for (uint32_t i = 0; i < nq; ++i)
        P("queue family %u flags=%s count=%u timestampValidBits=%u minImageTransferGranularity=%ux%ux%u\n", i,
          bits(qf[i].queueFlags, {{VK_QUEUE_GRAPHICS_BIT, "graphics"}, {VK_QUEUE_COMPUTE_BIT, "compute"}, {VK_QUEUE_TRANSFER_BIT, "transfer"},
                                  {VK_QUEUE_SPARSE_BINDING_BIT, "sparse"}, {VK_QUEUE_PROTECTED_BIT, "protected"}, {VK_QUEUE_VIDEO_DECODE_BIT_KHR, "videoDecode"},
                                  {VK_QUEUE_VIDEO_ENCODE_BIT_KHR, "videoEncode"}, {VK_QUEUE_OPTICAL_FLOW_BIT_NV, "opticalFlow"}}).c_str(),
          qf[i].queueCount, qf[i].timestampValidBits, qf[i].minImageTransferGranularity.width, qf[i].minImageTransferGranularity.height,
          qf[i].minImageTransferGranularity.depth);
    P("timestamps timestampComputeAndGraphics=%s timestampPeriod=%.3f ns\n", yn(L.timestampComputeAndGraphics), L.timestampPeriod);

    // subgroups
    P("subgroup size=%u stages=%s operations=%s quadOperationsInAllStages=%s\n", p11.subgroupSize, stages(p11.subgroupSupportedStages).c_str(),
      bits(p11.subgroupSupportedOperations, {{VK_SUBGROUP_FEATURE_BASIC_BIT, "basic"}, {VK_SUBGROUP_FEATURE_VOTE_BIT, "vote"}, {VK_SUBGROUP_FEATURE_ARITHMETIC_BIT, "arithmetic"},
                                             {VK_SUBGROUP_FEATURE_BALLOT_BIT, "ballot"}, {VK_SUBGROUP_FEATURE_SHUFFLE_BIT, "shuffle"},
                                             {VK_SUBGROUP_FEATURE_SHUFFLE_RELATIVE_BIT, "shuffleRelative"}, {VK_SUBGROUP_FEATURE_CLUSTERED_BIT, "clustered"},
                                             {VK_SUBGROUP_FEATURE_QUAD_BIT, "quad"}, {VK_SUBGROUP_FEATURE_ROTATE_BIT, "rotate"},
                                             {VK_SUBGROUP_FEATURE_ROTATE_CLUSTERED_BIT, "rotateClustered"}, {VK_SUBGROUP_FEATURE_PARTITIONED_BIT_NV, "partitionedNV"}})
          .c_str(),
      yn(p11.subgroupQuadOperationsInAllStages));
    P("subgroup sizeControl=%s computeFullSubgroups=%s minSize=%u maxSize=%u maxComputeWorkgroupSubgroups=%u requiredSizeStages=%s extendedTypes=%s rotate=%s rotateClustered=%s quadControl=%s\n",
      yn(f13.subgroupSizeControl), yn(f13.computeFullSubgroups), p13.minSubgroupSize, p13.maxSubgroupSize, p13.maxComputeWorkgroupSubgroups,
      stages(p13.requiredSubgroupSizeStages).c_str(), yn(f12.shaderSubgroupExtendedTypes), v14 ? yn(f14.shaderSubgroupRotate) : "n/a",
      v14 ? yn(f14.shaderSubgroupRotateClustered) : "n/a", xf.hasQuadControl ? yn(xf.quadControl.shaderQuadControl) : "no extension");

    // arithmetic types
    P("types shaderFloat16=%s shaderInt8=%s shaderInt16=%s shaderInt64=%s shaderFloat64=%s\n", yn(f12.shaderFloat16), yn(f12.shaderInt8), yn(F.shaderInt16), yn(F.shaderInt64),
      yn(F.shaderFloat64));
    P("16-bit storage storageBuffer16BitAccess=%s uniformAndStorageBuffer16BitAccess=%s storagePushConstant16=%s storageInputOutput16=%s | 8-bit storageBuffer8BitAccess=%s "
      "uniformAndStorageBuffer8BitAccess=%s storagePushConstant8=%s\n",
      yn(f11.storageBuffer16BitAccess), yn(f11.uniformAndStorageBuffer16BitAccess), yn(f11.storagePushConstant16), yn(f11.storageInputOutput16),
      yn(f12.storageBuffer8BitAccess), yn(f12.uniformAndStorageBuffer8BitAccess), yn(f12.storagePushConstant8));
    P("float16 controls denormPreserve=%s denormFlushToZero=%s roundingRTE=%s roundingRTZ=%s signedZeroInfNanPreserve=%s denormBehaviorIndependence=%d roundingModeIndependence=%d "
      "shaderFloatControls2=%s\n",
      yn(p12.shaderDenormPreserveFloat16), yn(p12.shaderDenormFlushToZeroFloat16), yn(p12.shaderRoundingModeRTEFloat16), yn(p12.shaderRoundingModeRTZFloat16),
      yn(p12.shaderSignedZeroInfNanPreserveFloat16), int(p12.denormBehaviorIndependence), int(p12.roundingModeIndependence), v14 ? yn(f14.shaderFloatControls2) : "n/a");

    // atomics
    P("atomics int64 shaderBufferInt64Atomics=%s shaderSharedInt64Atomics=%s shaderImageInt64Atomics=%s sparseImageInt64Atomics=%s | fragmentStoresAndAtomics=%s "
      "vertexPipelineStoresAndAtomics=%s\n",
      yn(f12.shaderBufferInt64Atomics), yn(f12.shaderSharedInt64Atomics), xf.hasImageInt64 ? yn(xf.imageInt64.shaderImageInt64Atomics) : "no extension",
      xf.hasImageInt64 ? yn(xf.imageInt64.sparseImageInt64Atomics) : "no extension", yn(F.fragmentStoresAndAtomics), yn(F.vertexPipelineStoresAndAtomics));
    if (xf.hasAtomicFloat)
        P("atomics float32 buffer=%s bufferAdd=%s shared=%s sharedAdd=%s image=%s imageAdd=%s | float64 buffer=%s bufferAdd=%s shared=%s sharedAdd=%s\n",
          yn(xf.atomicFloat.shaderBufferFloat32Atomics), yn(xf.atomicFloat.shaderBufferFloat32AtomicAdd), yn(xf.atomicFloat.shaderSharedFloat32Atomics),
          yn(xf.atomicFloat.shaderSharedFloat32AtomicAdd), yn(xf.atomicFloat.shaderImageFloat32Atomics), yn(xf.atomicFloat.shaderImageFloat32AtomicAdd),
          yn(xf.atomicFloat.shaderBufferFloat64Atomics), yn(xf.atomicFloat.shaderBufferFloat64AtomicAdd), yn(xf.atomicFloat.shaderSharedFloat64Atomics),
          yn(xf.atomicFloat.shaderSharedFloat64AtomicAdd));
    else
        P("atomics float: no VK_EXT_shader_atomic_float\n");
    if (xf.hasAtomicFloat2)
        P("atomics float2 buffer16=%s buffer16Add=%s buffer16MinMax=%s buffer32MinMax=%s shared32MinMax=%s image32MinMax=%s\n", yn(xf.atomicFloat2.shaderBufferFloat16Atomics),
          yn(xf.atomicFloat2.shaderBufferFloat16AtomicAdd), yn(xf.atomicFloat2.shaderBufferFloat16AtomicMinMax), yn(xf.atomicFloat2.shaderBufferFloat32AtomicMinMax),
          yn(xf.atomicFloat2.shaderSharedFloat32AtomicMinMax), yn(xf.atomicFloat2.shaderImageFloat32AtomicMinMax));
    else
        P("atomics float2: no VK_EXT_shader_atomic_float2\n");

    // fragment ordering and tile access
    if (xf.hasInterlock)
        P("interlock fragmentShaderSampleInterlock=%s fragmentShaderPixelInterlock=%s fragmentShaderShadingRateInterlock=%s\n", yn(xf.interlock.fragmentShaderSampleInterlock),
          yn(xf.interlock.fragmentShaderPixelInterlock), yn(xf.interlock.fragmentShaderShadingRateInterlock));
    else
        P("interlock: no VK_EXT_fragment_shader_interlock\n");
    P("tile access dynamicRenderingLocalRead=%s (depthStencil=%s multisampled=%s) shaderTileImage=%s\n", v14 ? yn(f14.dynamicRenderingLocalRead) : "n/a",
      v14 ? yn(p14.dynamicRenderingLocalReadDepthStencilAttachments) : "n/a", v14 ? yn(p14.dynamicRenderingLocalReadMultisampledAttachments) : "n/a",
      xf.hasTileImage ? (xf.tileImage.shaderTileImageColorReadAccess ? "color" : "NO") : "no extension");
    P("early fragment tests: EarlyFragmentTests execution mode is core SPIR-V/Vulkan 1.0 (no feature bit); earlyFragmentMultisampleCoverageAfterSampleCounting=%s "
      "earlyFragmentSampleMaskTestBeforeSampleCounting=%s\n",
      v14 ? yn(p14.earlyFragmentMultisampleCoverageAfterSampleCounting) : "n/a", v14 ? yn(p14.earlyFragmentSampleMaskTestBeforeSampleCounting) : "n/a");

    // binding: bindless, push constants, buffer device address
    P("descriptor indexing runtimeDescriptorArray=%s partiallyBound=%s variableDescriptorCount=%s updateUnusedWhilePending=%s nonUniformIndexing(sampled=%s storageBuffer=%s "
      "storageImage=%s) updateAfterBind(uniformBuffer=%s storageBuffer=%s sampledImage=%s storageImage=%s)\n",
      yn(f12.runtimeDescriptorArray), yn(f12.descriptorBindingPartiallyBound), yn(f12.descriptorBindingVariableDescriptorCount),
      yn(f12.descriptorBindingUpdateUnusedWhilePending), yn(f12.shaderSampledImageArrayNonUniformIndexing), yn(f12.shaderStorageBufferArrayNonUniformIndexing),
      yn(f12.shaderStorageImageArrayNonUniformIndexing), yn(f12.descriptorBindingUniformBufferUpdateAfterBind), yn(f12.descriptorBindingStorageBufferUpdateAfterBind),
      yn(f12.descriptorBindingSampledImageUpdateAfterBind), yn(f12.descriptorBindingStorageImageUpdateAfterBind));
    P("descriptor update-after-bind limits maxUpdateAfterBindDescriptorsInAllPools=%u perStage(samplers=%u uniformBuffers=%u storageBuffers=%u sampledImages=%u storageImages=%u "
      "resources=%u) perSet(samplers=%u uniformBuffers=%u storageBuffers=%u sampledImages=%u storageImages=%u) robustBufferAccessUpdateAfterBind=%s "
      "quadDivergentImplicitLod=%s\n",
      p12.maxUpdateAfterBindDescriptorsInAllPools, p12.maxPerStageDescriptorUpdateAfterBindSamplers, p12.maxPerStageDescriptorUpdateAfterBindUniformBuffers,
      p12.maxPerStageDescriptorUpdateAfterBindStorageBuffers, p12.maxPerStageDescriptorUpdateAfterBindSampledImages, p12.maxPerStageDescriptorUpdateAfterBindStorageImages,
      p12.maxPerStageUpdateAfterBindResources, p12.maxDescriptorSetUpdateAfterBindSamplers, p12.maxDescriptorSetUpdateAfterBindUniformBuffers,
      p12.maxDescriptorSetUpdateAfterBindStorageBuffers, p12.maxDescriptorSetUpdateAfterBindSampledImages, p12.maxDescriptorSetUpdateAfterBindStorageImages,
      yn(p12.robustBufferAccessUpdateAfterBind), yn(p12.quadDivergentImplicitLod));
    P("descriptor limits maxBoundDescriptorSets=%u maxPerStageResources=%u maxPerStageDescriptorStorageBuffers=%u maxPerStageDescriptorSampledImages=%u maxStorageBufferRange=%u "
      "maxUniformBufferRange=%u\n",
      L.maxBoundDescriptorSets, L.maxPerStageResources, L.maxPerStageDescriptorStorageBuffers, L.maxPerStageDescriptorSampledImages, L.maxStorageBufferRange,
      L.maxUniformBufferRange);
    if (xf.hasDescBuffer)
        P("descriptor buffer descriptorBuffer=%s pushDescriptors=%s offsetAlignment=%llu maxBindings=%u (resource=%u sampler=%u) sizes(storageBuffer=%zu uniformBuffer=%zu "
          "sampledImage=%zu storageImage=%zu sampler=%zu) maxResourceDescriptorBufferRange=%llu\n",
          yn(xf.descBuffer.descriptorBuffer), yn(xf.descBuffer.descriptorBufferPushDescriptors), (unsigned long long)pdb.descriptorBufferOffsetAlignment,
          pdb.maxDescriptorBufferBindings, pdb.maxResourceDescriptorBufferBindings, pdb.maxSamplerDescriptorBufferBindings, pdb.storageBufferDescriptorSize,
          pdb.uniformBufferDescriptorSize, pdb.sampledImageDescriptorSize, pdb.storageImageDescriptorSize, pdb.samplerDescriptorSize,
          (unsigned long long)pdb.maxResourceDescriptorBufferRange);
    else
        P("descriptor buffer: no VK_EXT_descriptor_buffer\n");
    P("push constants maxPushConstantsSize=%u | push descriptors pushDescriptor=%s maxPushDescriptors=%u\n", L.maxPushConstantsSize, v14 ? yn(f14.pushDescriptor) : "n/a",
      v14 ? p14.maxPushDescriptors : 0);
    P("buffer device address bufferDeviceAddress=%s captureReplay=%s multiDevice=%s\n", yn(f12.bufferDeviceAddress), yn(f12.bufferDeviceAddressCaptureReplay),
      yn(f12.bufferDeviceAddressMultiDevice));

    // synchronisation and submission
    P("sync timelineSemaphore=%s synchronization2=%s dynamicRendering=%s maintenance4=%s maintenance5=%s maintenance6=%s maxTimelineSemaphoreValueDifference=%llu\n",
      yn(f12.timelineSemaphore), yn(f13.synchronization2), yn(f13.dynamicRendering), yn(f13.maintenance4), v14 ? yn(f14.maintenance5) : "n/a",
      v14 ? yn(f14.maintenance6) : "n/a", (unsigned long long)p12.maxTimelineSemaphoreValueDifference);

    // multisampling
    P("samples framebufferColor=%s framebufferDepth=%s framebufferNoAttachments=%s sampledImageColor=%s sampledImageDepth=%s sampledImageInteger=%s storageImage=%s "
      "maxColorAttachments=%u sampleRateShading=%s variableMultisampleRate=%s standardSampleLocations=%s\n",
      samples(L.framebufferColorSampleCounts).c_str(), samples(L.framebufferDepthSampleCounts).c_str(), samples(L.framebufferNoAttachmentsSampleCounts).c_str(),
      samples(L.sampledImageColorSampleCounts).c_str(), samples(L.sampledImageDepthSampleCounts).c_str(), samples(L.sampledImageIntegerSampleCounts).c_str(),
      samples(L.storageImageSampleCounts).c_str(), L.maxColorAttachments, yn(F.sampleRateShading), yn(F.variableMultisampleRate), yn(L.standardSampleLocations));
    struct Fmt { const char* name; VkFormat f; bool depth; };
    const Fmt fs[] = {{"rgba16float", VK_FORMAT_R16G16B16A16_SFLOAT, false}, {"rg16uint", VK_FORMAT_R16G16_UINT, false}, {"r8unorm", VK_FORMAT_R8_UNORM, false},
                      {"r32uint", VK_FORMAT_R32_UINT, false},           {"r32float", VK_FORMAT_R32_SFLOAT, false}, {"rg32float", VK_FORMAT_R32G32_SFLOAT, false},
                      {"rgba32float", VK_FORMAT_R32G32B32A32_SFLOAT, false}, {"rgba8unorm", VK_FORMAT_R8G8B8A8_UNORM, false}, {"depth32float", VK_FORMAT_D32_SFLOAT, true}};
    std::string fl;
    for (auto& f : fs) {
        VkImageFormatProperties ip{};
        VkImageUsageFlags u = (f.depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (vkGetPhysicalDeviceImageFormatProperties(phys, f.f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, u, 0, &ip) != VK_SUCCESS) ip.sampleCounts = 0;
        fl += std::string(" ") + f.name + "=" + samples(ip.sampleCounts);
    }
    P("attachment+sampled sample counts per format:%s\n", fl.c_str());

    // extensions the native-first interface would reach for
    const char* watch[] = {VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME, VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME, "VK_EXT_descriptor_heap", VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME,
                           VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME, VK_KHR_DYNAMIC_RENDERING_LOCAL_READ_EXTENSION_NAME, VK_EXT_SHADER_TILE_IMAGE_EXTENSION_NAME,
                           VK_KHR_SHADER_QUAD_CONTROL_EXTENSION_NAME, VK_KHR_SHADER_MAXIMAL_RECONVERGENCE_EXTENSION_NAME, VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME,
                           VK_KHR_SHADER_SUBGROUP_ROTATE_EXTENSION_NAME, VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME, VK_EXT_SHADER_ATOMIC_FLOAT_EXTENSION_NAME,
                           VK_EXT_SHADER_ATOMIC_FLOAT_2_EXTENSION_NAME, VK_EXT_SHADER_IMAGE_ATOMIC_INT64_EXTENSION_NAME, VK_KHR_UNIFIED_IMAGE_LAYOUTS_EXTENSION_NAME,
                           VK_KHR_VIDEO_ENCODE_QUEUE_EXTENSION_NAME, VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME,
                           "VK_KHR_portability_subset"};
    std::string present, absent;
    for (const char* e : watch) (ext.has(e) ? present : absent) += std::string(" ") + e;
    P("extensions present:%s\n", present.c_str());
    P("extensions absent:%s\n", absent.empty() ? " none" : absent.c_str());
    P("device extensions total=%zu\n", ext.list.size());
}

// The optional features the capability probes (app/caps.cpp) use, enabled when the device has them and
// S3_VK_CAPS_FEATURES is set: 64-bit integers and buffer atomics, subgroup extended types and size control,
// 16-bit storage, fragment-shader interlock. The renderer itself needs none of these.
void enableVulkanCapsFeatures(VkPhysicalDevice phys, VkPhysicalDeviceFeatures2& e2, VkPhysicalDeviceVulkan11Features& e11, VkPhysicalDeviceVulkan12Features& e12,
                              VkPhysicalDeviceVulkan13Features& e13, std::vector<const char*>& dext) {
    if (!getenv("S3_VK_CAPS_FEATURES")) return;
    const Exts ext = deviceExtensions(phys);
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT fi{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT};
    const bool interlock = ext.has(VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME);
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f11;
    f11.pNext = &f12;
    f12.pNext = &f13;
    if (interlock) f13.pNext = &fi;
    vkGetPhysicalDeviceFeatures2(phys, &f2);
    e2.features.shaderInt64 |= f2.features.shaderInt64;
    e11.storageBuffer16BitAccess |= f11.storageBuffer16BitAccess;
    e11.uniformAndStorageBuffer16BitAccess |= f11.uniformAndStorageBuffer16BitAccess;   // Slang declares this capability for a storage buffer of half
    e12.shaderBufferInt64Atomics |= f12.shaderBufferInt64Atomics;
    e12.shaderSharedInt64Atomics |= f12.shaderSharedInt64Atomics;
    e12.shaderSubgroupExtendedTypes |= f12.shaderSubgroupExtendedTypes;
    e12.shaderInt8 |= f12.shaderInt8;
    e13.subgroupSizeControl |= f13.subgroupSizeControl;
    e13.computeFullSubgroups |= f13.computeFullSubgroups;
    if (interlock) {
        static VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT on{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT};
        on.fragmentShaderSampleInterlock = fi.fragmentShaderSampleInterlock;
        on.fragmentShaderPixelInterlock = fi.fragmentShaderPixelInterlock;
        on.pNext = e11.pNext;
        e11.pNext = &on;
        dext.push_back(VK_EXT_FRAGMENT_SHADER_INTERLOCK_EXTENSION_NAME);
    }
    fprintf(stderr, "[vulkan] capability-probe features enabled: shaderInt64=%d bufferInt64Atomics=%d sharedInt64Atomics=%d subgroupExtendedTypes=%d subgroupSizeControl=%d "
                    "storageBuffer16BitAccess=%d interlock(sample=%d pixel=%d)\n",
            e2.features.shaderInt64, e12.shaderBufferInt64Atomics, e12.shaderSharedInt64Atomics, e12.shaderSubgroupExtendedTypes, e13.subgroupSizeControl,
            e11.storageBuffer16BitAccess, interlock && fi.fragmentShaderSampleInterlock, interlock && fi.fragmentShaderPixelInterlock);
}

} // namespace rhi
