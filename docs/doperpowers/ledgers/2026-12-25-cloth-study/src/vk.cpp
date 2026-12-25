// The study's host: a compute-only Vulkan device behind a C interface that Python calls through ctypes. Memory is
// reached by address and values come as push constants, as the engine's GPU layer does it, so the kernels move over as
// they are. One call records a list of dispatches with a full barrier after each that asks for it.
#include <vulkan/vulkan.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#define CHECK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "vk.cpp:%d: %s gave %d\n", __LINE__, #x, int(r_)); exit(3); } } while (0)
struct Buf { VkBuffer b; VkDeviceMemory m; uint64_t size, addr; void* map; };
struct Cmd { uint32_t pipe, x, y, z, indirect, barrier; uint64_t indirectOffset; uint8_t push[128]; };
static VkInstance inst; static VkPhysicalDevice pd; static VkDevice dev; static VkQueue q; static uint32_t fam; static VkCommandPool pool; static VkPipelineLayout layout;
static VkQueryPool qp; static VkFence fence; static float period; static std::vector<Buf> bufs; static std::vector<VkPipeline> pipes; static uint32_t staging = ~0u; static VkPipelineCache cache;
static uint32_t memType(uint32_t bits, VkMemoryPropertyFlags f) {
  VkPhysicalDeviceMemoryProperties p; vkGetPhysicalDeviceMemoryProperties(pd, &p);
  for (uint32_t i = 0; i < p.memoryTypeCount; i++) if ((bits >> i & 1) && (p.memoryTypes[i].propertyFlags & f) == f) return i;
  return ~0u;
}
extern "C" {
int vk_open(const char* want, char* name, int n) {
  VkApplicationInfo a{VK_STRUCTURE_TYPE_APPLICATION_INFO}; a.apiVersion = VK_API_VERSION_1_3; VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ic.pApplicationInfo = &a; CHECK(vkCreateInstance(&ic, nullptr, &inst));
  uint32_t c = 0; vkEnumeratePhysicalDevices(inst, &c, nullptr); std::vector<VkPhysicalDevice> ds(c); vkEnumeratePhysicalDevices(inst, &c, ds.data()); bool got = false; VkPhysicalDeviceProperties p;
  for (auto d : ds) { vkGetPhysicalDeviceProperties(d, &p); if (strstr(p.deviceName, want)) { pd = d; got = true; break; } }
  if (!got) return 1;
  snprintf(name, n, "%s", p.deviceName); period = p.limits.timestampPeriod;
  vkGetPhysicalDeviceQueueFamilyProperties(pd, &c, nullptr); std::vector<VkQueueFamilyProperties> fs(c); vkGetPhysicalDeviceQueueFamilyProperties(pd, &c, fs.data()); fam = 0;
  for (uint32_t i = 0; i < c; i++) if (fs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { fam = i; if (!(fs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) break; }
  float pr = 1; VkDeviceQueueCreateInfo qc{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qc.queueFamilyIndex = fam; qc.queueCount = 1; qc.pQueuePriorities = &pr;
  VkPhysicalDeviceVulkan13Features f3{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES}; f3.synchronization2 = 1; f3.maintenance4 = 1;
  VkPhysicalDeviceVulkan12Features f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES}; f2.pNext = &f3; f2.bufferDeviceAddress = 1; f2.scalarBlockLayout = 1; f2.shaderInt8 = 1; f2.storageBuffer8BitAccess = 1; f2.vulkanMemoryModel = 1; f2.vulkanMemoryModelDeviceScope = 1;
  VkPhysicalDeviceVulkan11Features f1{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES}; f1.pNext = &f2; f1.storageBuffer16BitAccess = 1; f1.variablePointers = f1.variablePointersStorageBuffer = 1;
  VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2}; f.pNext = &f1; f.features.shaderInt64 = 1; f.features.shaderInt16 = 1;
  VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; dc.pNext = &f; dc.queueCreateInfoCount = 1; dc.pQueueCreateInfos = &qc; CHECK(vkCreateDevice(pd, &dc, nullptr, &dev)); vkGetDeviceQueue(dev, fam, 0, &q);
  VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; pc.queueFamilyIndex = fam; pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; CHECK(vkCreateCommandPool(dev, &pc, nullptr, &pool));
  VkPushConstantRange r{VK_SHADER_STAGE_COMPUTE_BIT, 0, 128}; VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; lc.pushConstantRangeCount = 1; lc.pPushConstantRanges = &r; CHECK(vkCreatePipelineLayout(dev, &lc, nullptr, &layout));
  VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; qi.queryType = VK_QUERY_TYPE_TIMESTAMP; qi.queryCount = 2; CHECK(vkCreateQueryPool(dev, &qi, nullptr, &qp));
  VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; CHECK(vkCreateFence(dev, &fi, nullptr, &fence)); return 0;
}
uint32_t vk_buffer(uint64_t size, int host) {
  Buf b{}; b.size = size; VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; bc.size = size; bc.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
  CHECK(vkCreateBuffer(dev, &bc, nullptr, &b.b)); VkMemoryRequirements mr; vkGetBufferMemoryRequirements(dev, b.b, &mr);
  VkMemoryAllocateFlagsInfo af{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO}; af.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT; VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ai.pNext = &af; ai.allocationSize = mr.size;
  ai.memoryTypeIndex = memType(mr.memoryTypeBits, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  CHECK(vkAllocateMemory(dev, &ai, nullptr, &b.m)); CHECK(vkBindBufferMemory(dev, b.b, b.m, 0)); VkBufferDeviceAddressInfo di{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO}; di.buffer = b.b; b.addr = vkGetBufferDeviceAddress(dev, &di);
  if (host) CHECK(vkMapMemory(dev, b.m, 0, VK_WHOLE_SIZE, 0, &b.map));
  bufs.push_back(b); return uint32_t(bufs.size() - 1);
}
void vk_free(uint32_t b) { vkDestroyBuffer(dev, bufs[b].b, nullptr); vkFreeMemory(dev, bufs[b].m, nullptr); bufs[b] = Buf{}; }
uint64_t vk_address(uint32_t b) { return bufs[b].addr; }
uint32_t vk_pipeline(const void* spv, uint64_t bytes, const char* entry) {
  VkShaderModuleCreateInfo mc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; mc.codeSize = bytes; mc.pCode = (const uint32_t*)spv; VkShaderModule m; CHECK(vkCreateShaderModule(dev, &mc, nullptr, &m));
  VkComputePipelineCreateInfo pc{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; pc.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO; pc.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; pc.stage.module = m; pc.stage.pName = entry; pc.layout = layout; VkPipeline p; CHECK(vkCreateComputePipelines(dev, cache, 1, &pc, nullptr, &p));
  vkDestroyShaderModule(dev, m, nullptr); pipes.push_back(p); return uint32_t(pipes.size() - 1);
}
}
static double submit(VkCommandBuffer cb) {
  CHECK(vkEndCommandBuffer(cb)); VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO}; s.commandBufferCount = 1; s.pCommandBuffers = &cb; CHECK(vkQueueSubmit(q, 1, &s, fence)); CHECK(vkWaitForFences(dev, 1, &fence, 1, ~0ull)); CHECK(vkResetFences(dev, 1, &fence));
  uint64_t t[2]; CHECK(vkGetQueryPoolResults(dev, qp, 0, 2, 16, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT)); vkFreeCommandBuffers(dev, pool, 1, &cb); return double(t[1] - t[0]) * period * 1e-9;
}
static VkCommandBuffer begin() {
  VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; a.commandPool = pool; a.commandBufferCount = 1; VkCommandBuffer cb; CHECK(vkAllocateCommandBuffers(dev, &a, &cb)); VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; b.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT; CHECK(vkBeginCommandBuffer(cb, &b));
  vkCmdResetQueryPool(cb, qp, 0, 2); vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, qp, 0); return cb;
}
static void barrier(VkCommandBuffer cb) {
  VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER}; b.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_HOST_READ_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &b, 0, nullptr, 0, nullptr);
}
extern "C" {
// Seconds of the card's time from the first dispatch to the last. pipe ~0: a fill of buffer x with the word y.
double vk_run(const Cmd* c, uint64_t n) {
  VkCommandBuffer cb = begin(); uint32_t bound = ~0u;
  for (uint64_t i = 0; i < n; i++) {
    const Cmd& k = c[i];
    if (k.pipe == ~0u) vkCmdFillBuffer(cb, bufs[k.x].b, 0, VK_WHOLE_SIZE, k.y);
    else {
      if (k.pipe != bound) vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipes[bound = k.pipe]);
      vkCmdPushConstants(cb, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 128, k.push);
      if (k.indirect != ~0u) vkCmdDispatchIndirect(cb, bufs[k.indirect].b, k.indirectOffset); else vkCmdDispatch(cb, k.x, k.y, k.z);
    }
    if (k.barrier) barrier(cb);
  }
  barrier(cb); vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, qp, 1); return submit(cb);
}
void vk_copy(uint32_t b, void* host, uint64_t off, uint64_t size, int up) {
  const uint64_t cap = 64ull << 20; if (staging == ~0u) staging = vk_buffer(cap, 1);
  for (uint64_t d = 0; d < size; d += cap) {
    uint64_t n = size - d < cap ? size - d : cap; if (up) memcpy(bufs[staging].map, (char*)host + d, n);
    VkCommandBuffer cb = begin(); VkBufferCopy r{up ? 0 : off + d, up ? off + d : 0, n}; vkCmdCopyBuffer(cb, bufs[up ? staging : b].b, bufs[up ? b : staging].b, 1, &r); barrier(cb); vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, qp, 1); submit(cb);
    if (!up) memcpy((char*)host + d, bufs[staging].map, n);
  }
}
}
