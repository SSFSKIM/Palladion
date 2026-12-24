// One queue of a Vulkan device, for a study: buffers by address, structures for rays, compute kernels, timed command lists.
#pragma once
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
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
struct Structure { VkAccelerationStructureKHR s = VK_NULL_HANDLE; Buffer memory; Address a = 0; };

#define DEVICE_CALLS(X) X(vkCreateAccelerationStructureKHR) X(vkDestroyAccelerationStructureKHR) X(vkGetAccelerationStructureBuildSizesKHR) X(vkCmdBuildAccelerationStructuresKHR) X(vkGetAccelerationStructureDeviceAddressKHR)

struct Gpu {
  VkInstance instance; VkPhysicalDevice physical; VkDevice device; VkQueue queue; U family = 0;
  VkPhysicalDeviceMemoryProperties memory; float period = 1;
  VkCommandPool pool; VkDescriptorSetLayout layout; VkPipelineLayout pipes; VkDescriptorPool sets; VkDescriptorSet set; VkQueryPool times;
  std::string name;
#define X(n) PFN_##n n = nullptr;
  DEVICE_CALLS(X)
#undef X

  Gpu() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "pld-film-light", 1, nullptr, 0, VK_API_VERSION_1_3};
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, env("VALIDATE").empty() ? 0u : 1u, layers, 0, nullptr};
    VK(vkCreateInstance(&ici, nullptr, &instance));
    U n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(instance, &n, all.data());
    physical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props;
    for (auto d : all) {
      vkGetPhysicalDeviceProperties(d, &props);
      if (std::string(props.deviceName).find(env("PALLADION_GPU_ADAPTER", "NVIDIA")) != std::string::npos) { physical = d; break; }
    }
    if (!physical) fail("no such adapter");
    name = props.deviceName, period = props.limits.timestampPeriod;
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> q(n);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, q.data());
    for (family = 0; !(q[family].queueFlags & VK_QUEUE_COMPUTE_BIT);) ++family;
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    VkPhysicalDeviceShaderAtomicFloatFeaturesEXT af{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT};
    VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, &af};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rq};
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &as};
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11};
    vkGetPhysicalDeviceFeatures2(physical, &f);
    if (!rq.rayQuery || !as.accelerationStructure) fail("no ray queries on " + name);
    std::vector<const char*> on{"VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations", "VK_EXT_shader_atomic_float"};
    const float one = 1;
    VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &one};
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f, 0, 1, &qc, 0, nullptr, U(on.size()), on.data(), nullptr};
    VK(vkCreateDevice(physical, &dci, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
#define X(name) name = reinterpret_cast<PFN_##name>(vkGetDeviceProcAddr(device, #name));
    DEVICE_CALLS(X)
#undef X
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
    VK(vkCreateCommandPool(device, &pci, nullptr, &pool));
    VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 64, VK_SHADER_STAGE_ALL, nullptr};
    const VkDescriptorBindingFlags flags = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    VkDescriptorSetLayoutBindingFlagsCreateInfo bf{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, 1, &flags};
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bf, 0, 1, &b};
    VK(vkCreateDescriptorSetLayout(device, &lci, nullptr, &layout));
    VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, 128};
    VkPipelineLayoutCreateInfo plc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &layout, 1, &range};
    VK(vkCreatePipelineLayout(device, &plc, nullptr, &pipes));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 64};
    VkDescriptorPoolCreateInfo dpc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 1, &ps};
    VK(vkCreateDescriptorPool(device, &dpc, nullptr, &sets));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, sets, 1, &layout};
    VK(vkAllocateDescriptorSets(device, &sa, &set));
    VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, 64, 0};
    VK(vkCreateQueryPool(device, &qpi, nullptr, &times));
    std::fprintf(stderr, "%s\n", name.c_str());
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
    VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, r.size,
                            type_of(r.memoryTypeBits, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    VK(vkAllocateMemory(device, &mi, nullptr, &o.m));
    VK(vkBindBufferMemory(device, o.b, o.m, 0));
    if (host) VK(vkMapMemory(device, o.m, 0, VK_WHOLE_SIZE, 0, &o.p));
    VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, o.b};
    o.a = vkGetBufferDeviceAddress(device, &ai);
    return o;
  }
  void free(Buffer& b) { if (b.b) vkDestroyBuffer(device, b.b, nullptr), vkFreeMemory(device, b.m, nullptr); b = {}; }
  void free(Structure& s) { if (s.s) vkDestroyAccelerationStructureKHR(device, s.s, nullptr); free(s.memory); s = {}; }
  Structure structure(VkAccelerationStructureTypeKHR type, std::size_t n) {
    Structure o;
    o.memory = buffer(n);
    VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR, nullptr, 0, o.memory.b, 0, n, type, 0};
    VK(vkCreateAccelerationStructureKHR(device, &ci, nullptr, &o.s));
    VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, nullptr, o.s};
    o.a = vkGetAccelerationStructureDeviceAddressKHR(device, &ai);
    return o;
  }
  void bind(U slot, VkAccelerationStructureKHR s) {
    VkWriteDescriptorSetAccelerationStructureKHR w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, nullptr, 1, &s};
    VkWriteDescriptorSet d{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &w, set, 0, slot, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, nullptr, nullptr, nullptr};
    vkUpdateDescriptorSets(device, 1, &d, 0, nullptr);
  }
  void once(const std::function<void(VkCommandBuffer)>& f) {
    VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer c;
    VK(vkAllocateCommandBuffers(device, &a, &c));
    VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
    VK(vkBeginCommandBuffer(c, &b));
    barrier(c), f(c), barrier(c);
    VK(vkEndCommandBuffer(c));
    VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &c, 0, nullptr};
    VK(vkQueueSubmit(queue, 1, &s, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(queue));
    vkFreeCommandBuffers(device, pool, 1, &c);
  }
  // The GPU's time for it, in ms.
  double timed(const std::function<void(VkCommandBuffer)>& f) {
    return marked([&](VkCommandBuffer c, const std::function<void()>&) { f(c); })[0];
  }
  // The same in parts: `mark()` ends one and begins the next.
  std::vector<double> marked(const std::function<void(VkCommandBuffer, const std::function<void()>&)>& f) {
    U n = 0;
    once([&](VkCommandBuffer c) {
      vkCmdResetQueryPool(c, times, 0, 64);
      const auto stamp = [&] { barrier(c); vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, times, n++); };
      stamp(), f(c, stamp), stamp();
    });
    std::vector<std::uint64_t> v(n);
    VK(vkGetQueryPoolResults(device, times, 0, n, n * 8, v.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
    std::vector<double> ms;
    for (U k = 1; k < n; ++k) ms.push_back(double(v[k] - v[k - 1]) * period / 1e6);
    return ms;
  }
  static void barrier(VkCommandBuffer c) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO, nullptr, 0, 1, &b, 0, nullptr, 0, nullptr};
    vkCmdPipelineBarrier2(c, &d);
  }
  void write(Buffer& to, const void* p, std::size_t n) {
    Buffer from = buffer(n, true);
    std::memcpy(from.p, p, n);
    once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, n}; vkCmdCopyBuffer(c, from.b, to.b, 1, &r); });
    free(from);
  }
  template <class T>
  Buffer upload(const std::vector<T>& v) {
    Buffer to = buffer(v.size() * sizeof(T));
    if (!v.empty()) write(to, v.data(), v.size() * sizeof(T));
    return to;
  }
  // A kernel, compiled when it is first asked for and kept by what it is made of.
  VkPipeline pipeline(const std::string& file, const std::string& entry, const std::string& defines) {
    // on-l4.sh compiles them beforehand, under this name (kernels.txt); what it lacks is compiled here.
    const std::string dir = env("SHADERS", "."), kept = env("KEPT", ".") + "/";
    std::string flags = defines;
    for (char& c : flags) if (c == ' ' || c == '=') c = '_';
    const std::string spv = kept + entry + flags + ".spv";
    if (!std::filesystem::exists(spv)) {
      const std::string cmd = "bash " + dir + "/kernel.sh " + spv + " " + file + " " + entry + " " + defines + " 1>&2";
      std::fprintf(stderr, "compiled while the card is held: %s %s\n", entry.c_str(), defines.c_str());
      if (std::system(cmd.c_str()) != 0) fail(cmd);
    }
    std::ifstream in(spv, std::ios::binary | std::ios::ate);
    std::vector<U> words(std::size_t(in.tellg()) / 4);
    in.seekg(0), in.read(reinterpret_cast<char*>(words.data()), std::streamsize(words.size() * 4));
    VkShaderModuleCreateInfo mc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, words.size() * 4, words.data()};
    VkShaderModule m;
    VK(vkCreateShaderModule(device, &mc, nullptr, &m));
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, nullptr, 0, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, entry.c_str(), nullptr}, pipes, VK_NULL_HANDLE, 0};
    VkPipeline p;
    VK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
    vkDestroyShaderModule(device, m, nullptr);
    return p;
  }
};
