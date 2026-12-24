// The little of Vulkan that lens.cpp needs: buffers by address, images in one table (sampled and stored), kernels compiled when asked for.
#pragma once
#include <vulkan/vulkan.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using U = std::uint32_t;
using Address = VkDeviceAddress;
[[noreturn]] inline void fail(const std::string& why) { throw std::runtime_error(why); }
inline void check(VkResult r, const char* what) { if (r != VK_SUCCESS) fail(std::string(what) + ": " + std::to_string(r)); }
#define VK(x) check(x, #x)
inline std::string env(const char* n, const char* other = "") { const char* v = std::getenv(n); return v ? v : other; }

struct Buffer { VkBuffer b = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; Address a = 0; void* p = nullptr; std::size_t n = 0; };
struct Image { VkImage i = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; VkImageView v = VK_NULL_HANDLE; VkFormat f = VK_FORMAT_UNDEFINED; U w = 0, h = 0, mips = 1, slot = 0; };  // slot: all of it to read; slot + k: mip k to write
struct Structure { VkAccelerationStructureKHR s = VK_NULL_HANDLE; Buffer memory; Address a = 0; std::size_t scratch = 0; };
#define DEVICE_CALLS(X) X(vkCreateAccelerationStructureKHR) X(vkGetAccelerationStructureBuildSizesKHR) X(vkCmdBuildAccelerationStructuresKHR) X(vkGetAccelerationStructureDeviceAddressKHR)
constexpr U kSlots = 256;

struct Gpu {
  VkInstance instance; VkPhysicalDevice physical = VK_NULL_HANDLE; VkDevice device; VkQueue queue; U family = 0;
  VkPhysicalDeviceMemoryProperties memory; float period = 1;
  VkCommandPool pool; VkDescriptorSetLayout layout; VkPipelineLayout pipes; VkDescriptorPool sets; VkDescriptorSet set; VkQueryPool times;
  U slots = 0;
#define X(n) PFN_##n n = nullptr;
  DEVICE_CALLS(X)
#undef X

  Gpu() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "pld-lens", 1, nullptr, 0, VK_API_VERSION_1_4};
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, env("VALIDATE").empty() ? 0u : 1u, layers, 0, nullptr};
    VK(vkCreateInstance(&ici, nullptr, &instance));
    U n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(instance, &n, all.data());
    VkPhysicalDeviceProperties props;
    for (auto d : all) {
      vkGetPhysicalDeviceProperties(d, &props);
      if (std::string(props.deviceName).find(env("PALLADION_GPU_ADAPTER", "NVIDIA")) != std::string::npos) { physical = d; break; }
    }
    if (!physical) fail("no such adapter");
    period = props.limits.timestampPeriod;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> q(n);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, q.data());
    for (family = 0; !(q[family].queueFlags & VK_QUEUE_GRAPHICS_BIT);) ++family;
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rq};
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &as};
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11};
    vkGetPhysicalDeviceFeatures2(physical, &f);
    const char* on[] = {"VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations"};
    const float one = 1;
    VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &one};
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f, 0, 1, &qc, 0, nullptr, 3, on, nullptr};
    VK(vkCreateDevice(physical, &dci, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
#define X(name) name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));
    DEVICE_CALLS(X)
#undef X
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
    VK(vkCreateCommandPool(device, &pci, nullptr, &pool));
    VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, 256, 0};
    VK(vkCreateQueryPool(device, &qi, nullptr, &times));
    VkSampler samplers[2];
    for (U k = 0; k < 2; ++k) {
      VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
      if (k) s.magFilter = s.minFilter = VK_FILTER_LINEAR, s.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
      s.addressModeU = s.addressModeV = s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, s.maxLod = 16;
      VK(vkCreateSampler(device, &s, nullptr, &samplers[k]));
    }
    const VkShaderStageFlags c = VK_SHADER_STAGE_COMPUTE_BIT;
    const VkDescriptorSetLayoutBinding b[] = {{0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 8, c, nullptr}, {1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kSlots, c, nullptr},
                                              {2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSlots, c, nullptr}, {3, VK_DESCRIPTOR_TYPE_SAMPLER, 2, c, samplers}};
    const VkDescriptorBindingFlags pb[] = {1u << 2, 1u << 2, 1u << 2, 0};  // PARTIALLY_BOUND
    VkDescriptorSetLayoutBindingFlagsCreateInfo bf{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, 4, pb};
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bf, 0, 4, b};
    VK(vkCreateDescriptorSetLayout(device, &lci, nullptr, &layout));
    VkPushConstantRange range{c, 0, 128};
    VkPipelineLayoutCreateInfo plc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &layout, 1, &range};
    VK(vkCreatePipelineLayout(device, &plc, nullptr, &pipes));
    const VkDescriptorPoolSize ps[] = {{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 8}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kSlots}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSlots}, {VK_DESCRIPTOR_TYPE_SAMPLER, 2}};
    VkDescriptorPoolCreateInfo dpc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 4, ps};
    VK(vkCreateDescriptorPool(device, &dpc, nullptr, &sets));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, sets, 1, &layout};
    VK(vkAllocateDescriptorSets(device, &sa, &set));
  }
  U type_of(U bits, VkMemoryPropertyFlags want) const {
    for (U k = 0; k < memory.memoryTypeCount; ++k) if ((bits >> k & 1) && (memory.memoryTypes[k].propertyFlags & want) == want) return k;
    fail("no such memory");
  }
  Buffer buffer(std::size_t n, bool host = false) {
    Buffer o;
    o.n = std::max<std::size_t>(n, 16);
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, o.n,
                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
                              VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
                          VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
    VK(vkCreateBuffer(device, &ci, nullptr, &o.b));
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(device, o.b, &r);
    VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, nullptr, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0};
    VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, r.size, type_of(r.memoryTypeBits, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    VK(vkAllocateMemory(device, &mi, nullptr, &o.m));
    VK(vkBindBufferMemory(device, o.b, o.m, 0));
    if (host) VK(vkMapMemory(device, o.m, 0, VK_WHOLE_SIZE, 0, &o.p));
    VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, o.b};
    o.a = vkGetBufferDeviceAddress(device, &ai);
    return o;
  }
  void free(Buffer& b) { if (b.b) vkDestroyBuffer(device, b.b, nullptr), vkFreeMemory(device, b.m, nullptr); b = {}; }
  void once(const std::function<void(VkCommandBuffer)>& g) {
    VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer c;
    VK(vkAllocateCommandBuffers(device, &a, &c));
    VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
    VK(vkBeginCommandBuffer(c, &b));
    g(c);
    VK(vkEndCommandBuffer(c));
    VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &c, 0, nullptr};
    VK(vkQueueSubmit(queue, 1, &s, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
    vkFreeCommandBuffers(device, pool, 1, &c);
  }
  template <class T> Buffer upload(const std::vector<T>& v) {
    const std::size_t n = v.size() * sizeof(T);
    Buffer from = buffer(n, true), to = buffer(n);
    if (n) std::memcpy(from.p, v.data(), n);
    once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, std::max<std::size_t>(n, 16)}; vkCmdCopyBuffer(c, from.b, to.b, 1, &r); });
    free(from);
    return to;
  }
  Image image(U w, U h, VkFormat f, U mips = 1) {
    Image o;
    o.f = f, o.w = w, o.h = h, o.mips = mips, o.slot = slots;
    if ((slots += mips) > kSlots) fail("too many images");
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, f, {w, h, 1}, mips, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                         VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
    VK(vkCreateImage(device, &ci, nullptr, &o.i));
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(device, o.i, &r);
    VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, type_of(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    VK(vkAllocateMemory(device, &mi, nullptr, &o.m));
    VK(vkBindImageMemory(device, o.i, o.m, 0));
    once([&](VkCommandBuffer c) {
      VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, o.i, {VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1}};
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
      VkClearColorValue zero{};
      VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, 0, 1};
      vkCmdClearColorImage(c, o.i, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &all);
    });
    for (U k = 0; k <= mips; ++k) {  // first the whole, then each mip
      VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, o.i, VK_IMAGE_VIEW_TYPE_2D, f, {}, {VK_IMAGE_ASPECT_COLOR_BIT, k ? k - 1 : 0, k ? 1 : mips, 0, 1}};
      VkImageView v;
      VK(vkCreateImageView(device, &vi, nullptr, &v));
      VkDescriptorImageInfo ii{VK_NULL_HANDLE, v, VK_IMAGE_LAYOUT_GENERAL};
      VkWriteDescriptorSet ws{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, k ? 2u : 1u, k ? o.slot + k - 1 : o.slot, 1, k ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, nullptr, nullptr};
      vkUpdateDescriptorSets(device, 1, &ws, 0, nullptr);
    }
    return o;
  }
  void bind(U at, const Structure& s) {
    VkWriteDescriptorSetAccelerationStructureKHR a{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, nullptr, 1, &s.s};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &a, set, 0, at, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, nullptr, nullptr, nullptr};
    vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
  }
  static void barrier(VkCommandBuffer c) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO, nullptr, 0, 1, &b, 0, nullptr, 0, nullptr};
    vkCmdPipelineBarrier2(c, &d);
  }
  std::map<std::string, VkPipeline> made;
  VkPipeline compute(const std::string& file, const std::string& entry, const std::string& defines = "") {
    auto& p = made[file + entry + "|" + defines];
    if (p) return p;
    const std::string dir = env("SHADERS", "."), kept = "/tmp/pld-lens-" + std::to_string(getuid()) + "/";
    std::filesystem::create_directories(kept);
    std::stringstream text;
    for (const auto& e : std::filesystem::directory_iterator(dir)) if (e.path().extension() == ".slang") { std::ifstream in(e.path()); std::stringstream one; one << in.rdbuf(); if (e.path().filename() == file || e.path().filename() == "common.slang") text << one.str(); }
    const std::string out = kept + std::to_string(std::hash<std::string>{}(text.str() + entry + defines)) + ".spv";
    if (!std::filesystem::exists(out)) {
      const std::string cmd = env("SLANGC", "slangc") + " " + dir + "/" + file + " -I " + dir + " -target spirv -profile spirv_1_6 -emit-spirv-directly -O3 -fvk-use-scalar-layout -fvk-use-entrypoint-name -warnings-disable 41024,41035,30081,41016,41012,30514 -entry " +
                              entry + " -stage compute " + defines + " -o " + out + ".new 1>&2 && mv " + out + ".new " + out;
      if (std::system(cmd.c_str()) != 0) fail("slangc: " + entry);
    }
    std::ifstream in(out, std::ios::binary | std::ios::ate);
    std::vector<U> words(std::size_t(in.tellg()) / 4);
    in.seekg(0), in.read(reinterpret_cast<char*>(words.data()), std::streamsize(words.size() * 4));
    VkShaderModuleCreateInfo mc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, words.size() * 4, words.data()};
    VkShaderModule m;
    VK(vkCreateShaderModule(device, &mc, nullptr, &m));
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, entry.c_str(), nullptr};
    ci.layout = pipes;
    VK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
    return p;
  }
  Structure structure(VkAccelerationStructureTypeKHR type, const VkAccelerationStructureGeometryKHR& geometry, U count) {
    VkAccelerationStructureBuildGeometryInfoKHR build{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    build.type = type, build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, build.geometryCount = 1, build.pGeometries = &geometry;
    VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    vkGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &count, &z);
    Structure o;
    o.memory = buffer(z.accelerationStructureSize);
    VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR, nullptr, 0, o.memory.b, 0, z.accelerationStructureSize, type, 0};
    VK(vkCreateAccelerationStructureKHR(device, &ci, nullptr, &o.s));
    VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, nullptr, o.s};
    o.a = vkGetAccelerationStructureDeviceAddressKHR(device, &ai);
    Buffer scratch = buffer(z.buildScratchSize + 256);
    build.dstAccelerationStructure = o.s, build.scratchData.deviceAddress = (scratch.a + 255) / 256 * 256;
    VkAccelerationStructureBuildRangeInfoKHR r{count, 0, 0, 0};
    const VkAccelerationStructureBuildRangeInfoKHR* rs = &r;
    once([&](VkCommandBuffer c) { vkCmdBuildAccelerationStructuresKHR(c, 1, &build, &rs); });
    free(scratch);
    return o;
  }
  std::vector<float> read(const Image& i, U channels) {  // 32-bit floats of mip 0 (the image must hold 32-bit floats)
    Buffer to = buffer(std::size_t(i.w) * i.h * channels * 4, true);
    once([&](VkCommandBuffer c) {
      VkBufferImageCopy r{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {i.w, i.h, 1}};
      barrier(c), vkCmdCopyImageToBuffer(c, i.i, VK_IMAGE_LAYOUT_GENERAL, to.b, 1, &r);
    });
    std::vector<float> o(std::size_t(i.w) * i.h * channels);
    std::memcpy(o.data(), to.p, o.size() * 4);
    free(to);
    return o;
  }
  void write(const Image& i, const std::vector<float>& v) {
    Buffer from = buffer(v.size() * 4, true);
    std::memcpy(from.p, v.data(), v.size() * 4);
    once([&](VkCommandBuffer c) { VkBufferImageCopy r{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {i.w, i.h, 1}}; vkCmdCopyBufferToImage(c, from.b, i.i, VK_IMAGE_LAYOUT_GENERAL, 1, &r); });
    free(from);
  }
};
