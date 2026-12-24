// Runs layers.slang's variants on a Vulkan device: one job a line on standard input,
//   NAME SPV WIDTH HEIGHT MOMENTS STEPS TIMES LAYERS ROWS TILES LISTS SOLIDS OUT|- hx hy sx sy  bg.r bg.g bg.b bg.w  sky.r sky.g sky.b  lamp.r lamp.g lamp.b  dir...(9) camera's axes and place...(12)
// the files are arrays as layers.slang reads them. It prints a line a job: NAME and the milliseconds of a dispatch, the median
// and the least of as many as fit into TIMES milliseconds. OUT gets the last picture, 10 bits a channel.
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#define VK(x) do { const VkResult r_ = (x); if (r_ != VK_SUCCESS) { std::fprintf(stderr, "%s:%d: %d\n", __FILE__, __LINE__, r_); std::exit(1); } } while (0)

struct Buffer { VkBuffer b{}; VkDeviceMemory m{}; VkDeviceAddress at{}; VkDeviceSize size{}; void* map{}; };
struct Push {
  std::uint64_t layers, rows, tiles, lists, solids, out;
  std::uint32_t w, h, moments, steps;
  float half[2], shift[2], dir[4][4], lamp[4], sky[4], background[4], axes[3][4];
};
VkInstance instance;
VkPhysicalDevice gpu;
VkDevice dev;
VkQueue queue;
VkCommandPool pool;
VkPhysicalDeviceMemoryProperties mem;

Buffer make(VkDeviceSize size, bool host) {
  Buffer o;
  o.size = std::max<VkDeviceSize>(size, 16);
  VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  ci.size = o.size;
  ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  VK(vkCreateBuffer(dev, &ci, nullptr, &o.b));
  VkMemoryRequirements need;
  vkGetBufferMemoryRequirements(dev, o.b, &need);
  const VkMemoryPropertyFlags want = host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
  std::uint32_t type = 0;
  for (; type < mem.memoryTypeCount; ++type)
    if ((need.memoryTypeBits >> type & 1) && (mem.memoryTypes[type].propertyFlags & want) == want) break;
  VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
  flags.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
  VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &flags, need.size, type};
  VK(vkAllocateMemory(dev, &ai, nullptr, &o.m));
  VK(vkBindBufferMemory(dev, o.b, o.m, 0));
  VkBufferDeviceAddressInfo ad{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, o.b};
  o.at = vkGetBufferDeviceAddress(dev, &ad);
  if (host) VK(vkMapMemory(dev, o.m, 0, VK_WHOLE_SIZE, 0, &o.map));
  return o;
}
void drop(Buffer& b) { vkDestroyBuffer(dev, b.b, nullptr), vkFreeMemory(dev, b.m, nullptr), b = {}; }

VkCommandBuffer begin() {
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
  VkCommandBuffer c;
  VK(vkAllocateCommandBuffers(dev, &ai, &c));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
  VK(vkBeginCommandBuffer(c, &bi));
  return c;
}
void end(VkCommandBuffer c) {
  VK(vkEndCommandBuffer(c));
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1, si.pCommandBuffers = &c;
  VK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE));
  VK(vkQueueWaitIdle(queue));
  vkFreeCommandBuffers(dev, pool, 1, &c);
}
std::vector<char> slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { std::fprintf(stderr, "no %s\n", path.c_str()); std::exit(1); }
  return {std::istreambuf_iterator<char>(f), {}};
}

int main() {
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ii.pApplicationInfo = &app;
  VK(vkCreateInstance(&ii, nullptr, &instance));
  std::uint32_t n = 8;
  VkPhysicalDevice all[8];
  vkEnumeratePhysicalDevices(instance, &n, all);
  gpu = all[0];
  for (std::uint32_t i = 0; i < n; ++i) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(all[i], &p);
    if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) gpu = all[i];
  }
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(gpu, &props);
  std::fprintf(stderr, "%s\n", props.deviceName);
  vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
  std::uint32_t families = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, nullptr);
  std::vector<VkQueueFamilyProperties> fam(families);
  vkGetPhysicalDeviceQueueFamilyProperties(gpu, &families, fam.data());
  std::uint32_t family = 0;
  while (!(fam[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
  const float one = 1;
  VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &one};
  VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  v13.synchronization2 = 1, v13.maintenance4 = 1;
  VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13};
  v12.bufferDeviceAddress = 1, v12.scalarBlockLayout = 1, v12.vulkanMemoryModel = 1, v12.vulkanMemoryModelDeviceScope = 1;
  VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12};
  v11.variablePointers = 1, v11.variablePointersStorageBuffer = 1;
  VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11};
  f2.features.shaderInt64 = 1;
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2};
  di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi;
  VK(vkCreateDevice(gpu, &di, nullptr, &dev));
  vkGetDeviceQueue(dev, family, 0, &queue);
  VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, family};
  VK(vkCreateCommandPool(dev, &pi, nullptr, &pool));
  VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qp.queryType = VK_QUERY_TYPE_TIMESTAMP, qp.queryCount = 512;
  VkQueryPool stamps;
  VK(vkCreateQueryPool(dev, &qp, nullptr, &stamps));
  VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
  VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  li.pushConstantRangeCount = 1, li.pPushConstantRanges = &range;
  VkPipelineLayout layout;
  VK(vkCreatePipelineLayout(dev, &li, nullptr, &layout));

  std::map<std::string, Buffer> files;
  std::map<std::string, VkPipeline> pipes;
  std::vector<std::string> recent;
  auto load = [&](const std::string& path) {
    if (auto it = files.find(path); it != files.end()) return it->second.at;
    const auto bytes = slurp(path);
    Buffer up = make(bytes.size(), true), to = make(bytes.size(), false);
    std::memcpy(up.map, bytes.data(), bytes.size());
    VkCommandBuffer c = begin();
    VkBufferCopy cp{0, 0, std::max<VkDeviceSize>(bytes.size(), 16)};
    vkCmdCopyBuffer(c, up.b, to.b, 1, &cp);
    end(c);
    drop(up);
    files[path] = to;
    return to.at;
  };
  Buffer out{}, back{};
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line);
    std::string name, spv, f[5], outPath;
    Push p{};
    std::uint32_t times;
    if (!(in >> name >> spv >> p.w >> p.h >> p.moments >> p.steps >> times)) continue;
    for (auto& s : f) in >> s;
    in >> outPath >> p.half[0] >> p.half[1] >> p.shift[0] >> p.shift[1];
    for (int i = 0; i < 4; ++i) in >> p.background[i];
    for (int i = 0; i < 3; ++i) in >> p.sky[i];
    for (int i = 0; i < 3; ++i) in >> p.lamp[i];
    for (int k = 0; k < 3; ++k) for (int i = 0; i < 3; ++i) in >> p.dir[k][i];
    for (int k = 0; k < 3; ++k) for (int i = 0; i < 4; ++i) in >> p.axes[k][i];
    if (!in) { std::fprintf(stderr, "bad line: %s\n", line.c_str()); return 1; }
    p.layers = load(f[0]), p.rows = load(f[1]), p.tiles = load(f[2]), p.lists = load(f[3]), p.solids = load(f[4]);
    const VkDeviceSize need = VkDeviceSize(p.w) * p.h * 4;
    if (out.size < need) { if (out.b) drop(out); out = make(need, false); }
    p.out = out.at;
    if (!pipes.count(spv)) {
      const auto code = slurp(spv);
      VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, code.size(), reinterpret_cast<const std::uint32_t*>(code.data())};
      VkShaderModule mod;
      VK(vkCreateShaderModule(dev, &mi, nullptr, &mod));
      VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
      ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, mod, "main", nullptr};
      ci.layout = layout;
      VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &pipes[spv]));
      vkDestroyShaderModule(dev, mod, nullptr);
    }
    if (times == 0) { std::printf("%s 0 0\n", name.c_str()); continue; }  // its pipeline alone
    // TIMES is the milliseconds that the job may take: the first few say how many dispatches that is, and are dropped.
    std::vector<double> ms;
    const double budget = times;
    times = outPath != "-" ? 1 : 4;
    bool counted = outPath != "-";
    while (ms.size() < times) {
      const std::uint32_t now = std::min<std::uint32_t>(times - std::uint32_t(ms.size()), 256);
      VkCommandBuffer c = begin();
      vkCmdResetQueryPool(c, stamps, 0, 2 * now);
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, pipes[spv]);
      vkCmdPushConstants(c, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p);
      for (std::uint32_t i = 0; i < now; ++i) {
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        b.srcAccessMask = b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.memoryBarrierCount = 1, d.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(c, &d);
        vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, stamps, 2 * i);
        if (spv.find("bins") != std::string::npos) vkCmdDispatch(c, ((p.w + 15) / 16 + 7) / 8, ((p.h + 15) / 16 + 7) / 8, 1);
        else vkCmdDispatch(c, (p.w + 7) / 8, (p.h + 7) / 8, 1);
        vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, stamps, 2 * i + 1);
      }
      end(c);
      std::vector<std::uint64_t> t(2 * now);
      VK(vkGetQueryPoolResults(dev, stamps, 0, 2 * now, t.size() * 8, t.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
      for (std::uint32_t i = 0; i < now; ++i) ms.push_back(double(t[2 * i + 1] - t[2 * i]) * props.limits.timestampPeriod / 1e6);
      if (!counted && ms.size() >= times) {
        counted = true;
        times = std::uint32_t(std::clamp(budget / std::max(ms.back(), 1e-3), 8.0, 2048.0));
        ms.clear();
      }
    }
    ms.erase(ms.begin(), ms.begin() + long(ms.size() / 4));  // the clock settles
    if (outPath != "-") {
      if (back.size < need) { if (back.b) drop(back); back = make(need, true); }
      VkCommandBuffer c = begin();
      VkBufferCopy cp{0, 0, need};
      vkCmdCopyBuffer(c, out.b, back.b, 1, &cp);
      end(c);
      std::ofstream(outPath, std::ios::binary).write(static_cast<const char*>(back.map), std::streamsize(need));
    }
    std::sort(ms.begin(), ms.end());
    std::printf("%s %.5f %.5f\n", name.c_str(), ms[ms.size() / 2], ms[0]);
    std::fflush(stdout);
  }
}
