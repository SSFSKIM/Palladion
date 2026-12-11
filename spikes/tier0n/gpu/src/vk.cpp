// Vulkan backend of the tier0n GPU layer (gpu.h). Vulkan 1.3 with push descriptors; one queue.
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <stdexcept>
#include <string>

#include "tier0n/gpu.h"

namespace tier0n::gpu {
namespace {

void check(VkResult r, const char* what) {
  if (r != VK_SUCCESS) throw std::runtime_error(std::string("vulkan: ") + what + " failed (" + std::to_string(int(r)) + ")");
}

struct VkBuf {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
};

struct VkKern {
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkShaderModule module = VK_NULL_HANDLE;
};

// The local size x of `entry` in a SPIR-V module (OpEntryPoint + OpExecutionMode LocalSize), 0 if not found.
uint32_t local_size_x(std::span<const uint32_t> w, const char* entry) {
  uint32_t id = ~0u;
  for (size_t i = 5; i < w.size();) {
    uint32_t op = w[i] & 0xFFFF, n = w[i] >> 16;
    if (!n) break;
    if (op == 15 && n > 3) {  // OpEntryPoint model id name...
      const char* name = reinterpret_cast<const char*>(&w[i + 3]);
      if (std::strcmp(name, entry) == 0) id = w[i + 2];
    }
    if (op == 16 && n >= 6 && w[i + 1] == id && w[i + 2] == 17) return w[i + 3];  // OpExecutionMode LocalSize
    i += n;
  }
  return 0;
}

class VkDev;

class VkEnc final : public Encoder {
 public:
  VkDev* dev = nullptr;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkQueryPool queries = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  uint32_t nqueries = 0;
  uint64_t serial = 0;
  bool open = false;

  void dispatch(Kernel* k, uint32_t x, uint32_t y, uint32_t z, const void* push, uint32_t bytes) override;
  void dispatch_indirect(Kernel* k, Buffer* args, uint64_t off, const void* push, uint32_t bytes) override;
  void barrier() override {
    ++barriers;
    VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT |
                       VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT |
                             VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1, &mb, 0, nullptr, 0, nullptr);
  }
  void fill(Buffer* b, uint64_t off, uint64_t bytes, uint32_t value) override {
    vkCmdFillBuffer(cmd, static_cast<VkBuf*>(b->impl)->buffer, off, bytes ? bytes : VK_WHOLE_SIZE, value);
  }
  void copy(Buffer* s, uint64_t so, Buffer* d, uint64_t dof, uint64_t bytes) override {
    VkBufferCopy r{so, dof, bytes};
    vkCmdCopyBuffer(cmd, static_cast<VkBuf*>(s->impl)->buffer, static_cast<VkBuf*>(d->impl)->buffer, 1, &r);
  }
  uint32_t timestamp() override {
    if (nqueries >= 256) throw std::runtime_error("vulkan: more than 256 timestamps in one encoder");
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, queries, nqueries);
    return nqueries++;
  }
  void rebind() override;
};

class VkDev final : public Device {
 public:
  Info inf;
  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t family = 0;
  VkCommandPool pool = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkPhysicalDeviceMemoryProperties memprops{};
  PFN_vkCmdPushDescriptorSetKHR push_desc = nullptr;
  uint32_t subgroup_stages = 0;
  bool size_control = false;
  Buffer* table[kMaxBindings] = {};
  Buffer* dummy = nullptr;
  std::deque<VkEnc*> encs;  // all encoders ever made (reused once complete)
  std::map<uint64_t, std::vector<double>> retired;  // timestamps of completed submissions whose encoder was reused
  uint64_t next_serial = 1;

  explicit VkDev(const Options& o) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "tier0n";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    if (o.validation) {
      ici.enabledLayerCount = 1;
      ici.ppEnabledLayerNames = layers;
    }
#ifdef __APPLE__
    const char* exts[] = {VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME};
    ici.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    ici.enabledExtensionCount = 1;
    ici.ppEnabledExtensionNames = exts;
#endif
    check(vkCreateInstance(&ici, nullptr, &instance), "vkCreateInstance");
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    if (!n) throw std::runtime_error("vulkan: no physical device");
    std::vector<VkPhysicalDevice> pds(n);
    vkEnumeratePhysicalDevices(instance, &n, pds.data());
    if (o.device_index >= 0 && uint32_t(o.device_index) < n) {
      phys = pds[size_t(o.device_index)];
    } else {
      phys = pds[0];
      for (auto p : pds) {
        VkPhysicalDeviceProperties pp;
        vkGetPhysicalDeviceProperties(p, &pp);
        if (pp.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
          phys = p;
          break;
        }
      }
    }
    VkPhysicalDeviceSubgroupSizeControlProperties sscp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES};
    VkPhysicalDeviceSubgroupProperties sgp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    sgp.pNext = &sscp;
    VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    sscp.pNext = &drv;
    VkPhysicalDeviceFloatControlsProperties fc{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES};
    drv.pNext = &fc;
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props.pNext = &sgp;
    vkGetPhysicalDeviceProperties2(phys, &props);
    inf.backend = "vulkan";
    inf.adapter = props.properties.deviceName;
    inf.driver = std::string(drv.driverName) + " " + drv.driverInfo;
    inf.subgroup = sgp.subgroupSize;
    inf.timestamp_ns = props.properties.limits.timestampPeriod;
    inf.denorm32 = fc.shaderDenormPreserveFloat32;
    inf.denorm64 = fc.shaderDenormPreserveFloat64;
    inf.rte32 = fc.shaderRoundingModeRTEFloat32;
    inf.rte64 = fc.shaderRoundingModeRTEFloat64;
    inf.sz32 = fc.shaderSignedZeroInfNanPreserveFloat32;
    inf.sz64 = fc.shaderSignedZeroInfNanPreserveFloat64;
    subgroup_stages = sscp.requiredSubgroupSizeStages;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.pNext = &f13;
    VkPhysicalDeviceFeatures2 feats{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    feats.pNext = &f12;
    vkGetPhysicalDeviceFeatures2(phys, &feats);
    inf.fp64 = feats.features.shaderFloat64;
    inf.int64 = feats.features.shaderInt64;
    inf.int64_atomics = f12.shaderBufferInt64Atomics;
    size_control = f13.subgroupSizeControl && f13.computeFullSubgroups &&
                   (sscp.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT) && sscp.minSubgroupSize <= 32 &&
                   sscp.maxSubgroupSize >= 32;
    // only what the spike uses
    VkPhysicalDeviceVulkan13Features e13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    e13.subgroupSizeControl = size_control;
    e13.computeFullSubgroups = size_control;
    e13.maintenance4 = f13.maintenance4;
    VkPhysicalDeviceVulkan12Features e12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    e12.pNext = &e13;
    e12.shaderBufferInt64Atomics = f12.shaderBufferInt64Atomics;
    e12.hostQueryReset = f12.hostQueryReset;
    e12.storageBuffer8BitAccess = f12.storageBuffer8BitAccess;
    e12.vulkanMemoryModel = f12.vulkanMemoryModel;
    e12.vulkanMemoryModelDeviceScope = f12.vulkanMemoryModelDeviceScope;
    // TIER0N_PIPELINE_STATS=1: the driver's statistics of every kernel (registers, spills), when it reports them
    VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR pe{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR};
    bool want_stats = false, has_stats = false, has_clock = false;
    {
      uint32_t ne = 0;
      vkEnumerateDeviceExtensionProperties(phys, nullptr, &ne, nullptr);
      std::vector<VkExtensionProperties> ep(ne);
      vkEnumerateDeviceExtensionProperties(phys, nullptr, &ne, ep.data());
      for (auto& x : ep) {
        if (std::strcmp(x.extensionName, VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME) == 0) has_stats = true;
        if (std::strcmp(x.extensionName, VK_KHR_SHADER_CLOCK_EXTENSION_NAME) == 0) has_clock = true;
      }
    }
    if (const char* v = std::getenv("TIER0N_PIPELINE_STATS"); v && *v && *v != '0') {
      want_stats = has_stats;
      if (!want_stats) std::fprintf(stderr, "vulkan: the driver has no pipeline executable properties\n");
    }
    void** tail = &e13.pNext;
    if (want_stats) {
      pe.pipelineExecutableInfo = VK_TRUE;
      *tail = &pe;
      tail = &pe.pNext;
    }
    // the shader clock (the profile variant of a kernel reads it), when the device has it
    VkPhysicalDeviceShaderClockFeaturesKHR clk{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CLOCK_FEATURES_KHR};
    if (has_clock) {
      VkPhysicalDeviceShaderClockFeaturesKHR q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CLOCK_FEATURES_KHR};
      VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
      f2.pNext = &q;
      vkGetPhysicalDeviceFeatures2(phys, &f2);
      clk.shaderSubgroupClock = q.shaderSubgroupClock;
      clk.shaderDeviceClock = q.shaderDeviceClock;
      has_clock = q.shaderSubgroupClock;
      if (has_clock) {
        *tail = &clk;
        tail = &clk.pNext;
      }
    }
    VkPhysicalDeviceFeatures2 ef{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    ef.pNext = &e12;
    ef.features.shaderFloat64 = feats.features.shaderFloat64;
    ef.features.shaderInt64 = feats.features.shaderInt64;
    ef.features.shaderInt16 = feats.features.shaderInt16;
    uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qf(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, qf.data());
    family = ~0u;
    for (uint32_t i = 0; i < nq; ++i)
      if ((qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
        family = i;
        break;
      }
    if (family == ~0u)
      for (uint32_t i = 0; i < nq; ++i)
        if (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT) {
          family = i;
          break;
        }
    float prio = 1;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = family;
    qci.queueCount = 1;
    qci.pQueuePriorities = &prio;
    std::vector<const char*> dexts = {VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME};
    if (want_stats) dexts.push_back(VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME);
    if (has_clock) dexts.push_back(VK_KHR_SHADER_CLOCK_EXTENSION_NAME);
#ifdef __APPLE__
    dexts.push_back("VK_KHR_portability_subset");
#endif
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &ef;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = uint32_t(dexts.size());
    dci.ppEnabledExtensionNames = dexts.data();
    check(vkCreateDevice(phys, &dci, nullptr, &device), "vkCreateDevice");
    vkGetDeviceQueue(device, family, 0, &queue);
    push_desc = reinterpret_cast<PFN_vkCmdPushDescriptorSetKHR>(vkGetDeviceProcAddr(device, "vkCmdPushDescriptorSetKHR"));
    if (!push_desc) throw std::runtime_error("vulkan: no push descriptors");
    if (want_stats) {
      exec_props = reinterpret_cast<PFN_vkGetPipelineExecutablePropertiesKHR>(
          vkGetDeviceProcAddr(device, "vkGetPipelineExecutablePropertiesKHR"));
      exec_stats = reinterpret_cast<PFN_vkGetPipelineExecutableStatisticsKHR>(
          vkGetDeviceProcAddr(device, "vkGetPipelineExecutableStatisticsKHR"));
    }
    vkGetPhysicalDeviceMemoryProperties(phys, &memprops);
    for (uint32_t i = 0; i < memprops.memoryTypeCount; ++i) {
      auto f = memprops.memoryTypes[i].propertyFlags;
      if ((f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && (f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
          memprops.memoryHeaps[memprops.memoryTypes[i].heapIndex].size > (uint64_t(1) << 30))
        inf.rebar = true;
    }
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = family;
    check(vkCreateCommandPool(device, &pci, nullptr, &pool), "vkCreateCommandPool");
    VkDescriptorSetLayoutBinding b[kMaxBindings];
    for (uint32_t i = 0; i < kMaxBindings; ++i)
      b[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    dl.bindingCount = kMaxBindings;
    dl.pBindings = b;
    check(vkCreateDescriptorSetLayout(device, &dl, nullptr, &set_layout), "vkCreateDescriptorSetLayout");
    VkPushConstantRange pr{VK_SHADER_STAGE_COMPUTE_BIT, 0, kMaxPush};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &set_layout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pr;
    check(vkCreatePipelineLayout(device, &pl, nullptr, &layout), "vkCreatePipelineLayout");
    dummy = create(256, Mem::Device);
  }

  ~VkDev() override {
    vkDeviceWaitIdle(device);
    for (VkEnc* e : encs) {
      vkDestroyFence(device, e->fence, nullptr);
      vkDestroyQueryPool(device, e->queries, nullptr);
      delete e;
    }
    vkDestroyPipelineLayout(device, layout, nullptr);
    vkDestroyDescriptorSetLayout(device, set_layout, nullptr);
    vkDestroyCommandPool(device, pool, nullptr);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);
  }

  const Info& info() const override { return inf; }

  uint32_t memory_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid) {
    for (uint32_t i = 0; i < memprops.memoryTypeCount; ++i)
      if ((bits >> i & 1) && (memprops.memoryTypes[i].propertyFlags & want) == want &&
          !(memprops.memoryTypes[i].propertyFlags & avoid))
        return i;
    for (uint32_t i = 0; i < memprops.memoryTypeCount; ++i)
      if ((bits >> i & 1) && (memprops.memoryTypes[i].propertyFlags & want) == want) return i;
    return ~0u;
  }

  Buffer* create(uint64_t bytes, Mem mem) override {
    if (!bytes) bytes = 16;
    auto* vb = new VkBuf;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    check(vkCreateBuffer(device, &bci, nullptr, &vb->buffer), "vkCreateBuffer");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, vb->buffer, &req);
    const VkMemoryPropertyFlags HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, HC = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                DL = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, CA = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    uint32_t t = ~0u;
    bool mapped = mem != Mem::Device;
    if (mem == Mem::Device) t = memory_type(req.memoryTypeBits, DL, HV);
    if (mem == Mem::Upload) t = memory_type(req.memoryTypeBits, HV | HC, DL);
    if (mem == Mem::Readback) t = memory_type(req.memoryTypeBits, HV | CA, DL);
    if (mem == Mem::DeviceMapped) {
      t = inf.rebar ? memory_type(req.memoryTypeBits, DL | HV | HC, 0) : ~0u;
      if (t == ~0u) t = memory_type(req.memoryTypeBits, HV | HC, DL);
    }
    if (t == ~0u) t = memory_type(req.memoryTypeBits, mapped ? HV : 0, 0);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = t;
    check(vkAllocateMemory(device, &mai, nullptr, &vb->memory), "vkAllocateMemory");
    check(vkBindBufferMemory(device, vb->buffer, vb->memory, 0), "vkBindBufferMemory");
    auto* b = new Buffer;
    b->size = bytes;
    b->mem = mem;
    b->device_local = (memprops.memoryTypes[t].propertyFlags & DL) != 0;
    b->impl = vb;
    if (mapped) check(vkMapMemory(device, vb->memory, 0, VK_WHOLE_SIZE, 0, &b->map), "vkMapMemory");
    return b;
  }

  void destroy(Buffer* b) override {
    if (!b) return;
    auto* vb = static_cast<VkBuf*>(b->impl);
    for (auto& s : table)
      if (s == b) s = nullptr;
    vkDestroyBuffer(device, vb->buffer, nullptr);
    vkFreeMemory(device, vb->memory, nullptr);
    delete vb;
    delete b;
  }

  PFN_vkGetPipelineExecutablePropertiesKHR exec_props = nullptr;
  PFN_vkGetPipelineExecutableStatisticsKHR exec_stats = nullptr;
  void print_stats(VkPipeline p, const char* entry) {
    VkPipelineInfoKHR pi{VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR};
    pi.pipeline = p;
    uint32_t ne = 0;
    if (exec_props(device, &pi, &ne, nullptr) != VK_SUCCESS) return;
    std::vector<VkPipelineExecutablePropertiesKHR> ex(ne, {VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR});
    exec_props(device, &pi, &ne, ex.data());
    for (uint32_t i = 0; i < ne; ++i) {
      VkPipelineExecutableInfoKHR ei{VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR};
      ei.pipeline = p;
      ei.executableIndex = i;
      uint32_t ns = 0;
      exec_stats(device, &ei, &ns, nullptr);
      std::vector<VkPipelineExecutableStatisticKHR> st(ns, {VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR});
      exec_stats(device, &ei, &ns, st.data());
      std::fprintf(stderr, "stats %s [%s]:", entry, ex[i].name);
      for (auto& x : st) {
        std::fprintf(stderr, " %s=", x.name);
        switch (x.format) {
          case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_BOOL32_KHR: std::fprintf(stderr, "%u", x.value.b32); break;
          case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR: std::fprintf(stderr, "%lld", (long long)x.value.i64); break;
          case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR: std::fprintf(stderr, "%llu", (unsigned long long)x.value.u64); break;
          default: std::fprintf(stderr, "%g", x.value.f64);
        }
      }
      std::fprintf(stderr, "\n");
    }
  }

  Kernel* kernel(const Module& m, const char* entry) override {
    std::span<const uint32_t> spirv = m.spirv;
    if (spirv.empty()) throw std::runtime_error(std::string("vulkan: no SPIR-V for ") + entry);
    auto* k = new VkKern;
    VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = spirv.size() * 4;
    smi.pCode = spirv.data();
    check(vkCreateShaderModule(device, &smi, nullptr, &k->module), "vkCreateShaderModule");
    VkPipelineShaderStageRequiredSubgroupSizeCreateInfo rs{
        VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
    rs.requiredSubgroupSize = 32;
    VkComputePipelineCreateInfo cpi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpi.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    cpi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    cpi.stage.module = k->module;
    cpi.stage.pName = entry;
    uint32_t lx = local_size_x(spirv, entry);
    if (size_control) {
      cpi.stage.pNext = &rs;
      if (lx && lx % 32 == 0) cpi.stage.flags = VK_PIPELINE_SHADER_STAGE_CREATE_REQUIRE_FULL_SUBGROUPS_BIT;
    } else if (inf.subgroup != 32) {
      throw std::runtime_error("vulkan: the spike's kernels need 32-wide subgroups");
    }
    cpi.layout = layout;
    if (exec_stats) cpi.flags |= VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR;
    check(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &cpi, nullptr, &k->pipeline), entry);
    if (exec_stats && exec_props) print_stats(k->pipeline, entry);
    auto* out = new Kernel;
    out->name = entry;
    out->impl = k;
    return out;
  }

  void bind(uint32_t slot, Buffer* b) override {
    if (slot >= kMaxBindings) throw std::runtime_error("vulkan: binding slot out of range");
    table[slot] = b;
  }

  void push_table(VkCommandBuffer cmd) {
    VkDescriptorBufferInfo bi[kMaxBindings];
    VkWriteDescriptorSet w[kMaxBindings];
    for (uint32_t i = 0; i < kMaxBindings; ++i) {
      Buffer* b = table[i] ? table[i] : dummy;
      bi[i] = {static_cast<VkBuf*>(b->impl)->buffer, 0, VK_WHOLE_SIZE};
      w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
      w[i].dstBinding = i;
      w[i].descriptorCount = 1;
      w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      w[i].pBufferInfo = &bi[i];
    }
    push_desc(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, kMaxBindings, w);
  }

  Encoder* begin() override {
    VkEnc* e = nullptr;
    for (VkEnc* c : encs)
      if (!c->open && vkGetFenceStatus(device, c->fence) == VK_SUCCESS) {
        e = c;
        retire(c);  // its submission completed: keep its timestamps readable by serial
        break;
      }
    if (!e) {
      e = new VkEnc;
      e->dev = this;
      VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
      cai.commandPool = pool;
      cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
      cai.commandBufferCount = 1;
      check(vkAllocateCommandBuffers(device, &cai, &e->cmd), "vkAllocateCommandBuffers");
      VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
      qpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
      qpi.queryCount = 256;
      check(vkCreateQueryPool(device, &qpi, nullptr, &e->queries), "vkCreateQueryPool");
      VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
      fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
      check(vkCreateFence(device, &fci, nullptr, &e->fence), "vkCreateFence");
      encs.push_back(e);
    }
    e->open = true;
    e->nqueries = 0;
    e->dispatches = 0;
    e->barriers = 0;
    vkResetCommandBuffer(e->cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(e->cmd, &bi), "vkBeginCommandBuffer");
    vkCmdResetQueryPool(e->cmd, e->queries, 0, 256);
    push_table(e->cmd);
    return e;
  }

  uint64_t submit(Encoder* enc) override {
    auto* e = static_cast<VkEnc*>(enc);
    check(vkEndCommandBuffer(e->cmd), "vkEndCommandBuffer");
    vkResetFences(device, 1, &e->fence);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &e->cmd;
    check(vkQueueSubmit(queue, 1, &si, e->fence), "vkQueueSubmit");
    e->serial = next_serial++;
    e->open = false;
    return e->serial;
  }

  VkEnc* find(uint64_t serial) {
    for (VkEnc* e : encs)
      if (e->serial == serial && !e->open) return e;
    return nullptr;
  }

  // An encoder about to be reused: its submission completed; its timestamps move to `retired` (the last 4096).
  void retire(VkEnc* c) {
    if (!c->serial) return;
    retired[c->serial] = read_stamps(c);
    while (retired.size() > 4096) retired.erase(retired.begin());
    c->serial = 0;
  }

  std::vector<double> read_stamps(VkEnc* e) {
    std::vector<uint64_t> t(e->nqueries);
    if (e->nqueries)
      check(vkGetQueryPoolResults(device, e->queries, 0, e->nqueries, t.size() * 8, t.data(), 8,
                                  VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT),
            "vkGetQueryPoolResults");
    std::vector<double> ns(t.size());
    for (size_t i = 0; i < t.size(); ++i) ns[i] = double(t[i] - t[0]) * inf.timestamp_ns;
    return ns;
  }

  void wait(uint64_t serial) override {
    if (VkEnc* e = find(serial)) {
      check(vkWaitForFences(device, 1, &e->fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
      return;
    }
    if (serial == 0 || serial >= next_serial) throw std::runtime_error("vulkan: wait on a serial never submitted");
    // its encoder was reused, so it completed
  }

  void idle() override { check(vkQueueWaitIdle(queue), "vkQueueWaitIdle"); }

  std::vector<double> timestamps(uint64_t serial) override {
    if (VkEnc* e = find(serial)) return read_stamps(e);
    auto it = retired.find(serial);
    if (it == retired.end()) throw std::runtime_error("vulkan: timestamps of a serial too old or never submitted");
    return it->second;
  }
};

void VkEnc::rebind() { dev->push_table(cmd); }

void VkEnc::dispatch(Kernel* k, uint32_t x, uint32_t y, uint32_t z, const void* push, uint32_t bytes) {
  if (!x || !y || !z) return;
  ++dispatches;
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, static_cast<VkKern*>(k->impl)->pipeline);
  if (bytes) vkCmdPushConstants(cmd, dev->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, bytes, push);
  vkCmdDispatch(cmd, x, y, z);
}

void VkEnc::dispatch_indirect(Kernel* k, Buffer* args, uint64_t off, const void* push, uint32_t bytes) {
  ++dispatches;
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, static_cast<VkKern*>(k->impl)->pipeline);
  if (bytes) vkCmdPushConstants(cmd, dev->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, bytes, push);
  vkCmdDispatchIndirect(cmd, static_cast<VkBuf*>(args->impl)->buffer, off);
}

}  // namespace

std::unique_ptr<Device> vulkan(const Options& o) { return std::make_unique<VkDev>(o); }

}  // namespace tier0n::gpu
