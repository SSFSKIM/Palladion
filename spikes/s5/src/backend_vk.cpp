// Vulkan 1.3 backend for the S5 harness. One compute queue; one descriptor set layout, pipeline
// layout and descriptor set shared by every pipeline (the four buffers are fixed and sized for
// the largest use). Pipelines are created with no VkPipelineCache and, unless asked otherwise,
// with the driver's on-disk shader caches disabled, so every timed edit is a real compile.
#include "harness.hpp"
#include <vulkan/vulkan.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

namespace {
using namespace s5;

double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

#define VKCHECK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { std::fprintf(stderr, "%s failed: %d\n", #x, (int)r_); std::exit(3); } } while (0)

constexpr size_t MAX_SAMPLES = 1u << 16;                 // mode-0 samples (UV buffer, readback)
constexpr size_t OUT_FLOATS = 4 + 8 * (size_t(1) << 20); // >= 4 + 12 * MAX_SAMPLES as well
constexpr size_t READBACK_FLOATS = 4 + 12 * MAX_SAMPLES;
constexpr size_t AUX_BYTES = 64 * 1024;
static_assert(OUT_FLOATS >= READBACK_FLOATS);

VKAPI_ATTR VkBool32 VKAPI_CALL debug_cb(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
                                        const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
  std::fprintf(stderr, "[vk] %s\n", d->pMessage);
  return VK_FALSE;
}

struct Buf { VkBuffer b = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; void* map = nullptr; bool coherent = true; };

struct VkPipe : GpuPipeline {
  VkDevice dev; VkShaderModule mod = VK_NULL_HANDLE; VkPipeline pipe = VK_NULL_HANDLE;
  explicit VkPipe(VkDevice d) : dev(d) {}
  ~VkPipe() override {
    if (pipe) vkDestroyPipeline(dev, pipe, nullptr);
    if (mod) vkDestroyShaderModule(dev, mod, nullptr);
  }
};

struct VulkanBackend : Backend {
  VkInstance inst = VK_NULL_HANDLE;
  VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice dev = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t qfam = 0, ts_bits = 0;
  double ts_period_ns = 1;
  VkPhysicalDeviceMemoryProperties memp{};
  std::string dev_desc;
  Buf bParams, bUV, bOut, bAux, bRead;
  VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  VkDescriptorPool dpool = VK_NULL_HANDLE;
  VkDescriptorSet dset = VK_NULL_HANDLE;
  VkCommandPool cpool = VK_NULL_HANDLE;
  VkCommandBuffer cb = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  VkQueryPool qpool = VK_NULL_HANDLE;

  explicit VulkanBackend(bool validate) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "s5"; app.apiVersion = VK_API_VERSION_1_3;
    const char* layers[] = {"VK_LAYER_KHRONOS_validation"};
    const char* exts[] = {VK_EXT_DEBUG_UTILS_EXTENSION_NAME};
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    if (validate) { ici.enabledLayerCount = 1; ici.ppEnabledLayerNames = layers; ici.enabledExtensionCount = 1; ici.ppEnabledExtensionNames = exts; }
    VKCHECK(vkCreateInstance(&ici, nullptr, &inst));
    if (validate) {
      auto mk = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(inst, "vkCreateDebugUtilsMessengerEXT");
      VkDebugUtilsMessengerCreateInfoEXT mci{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
      mci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
      mci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
      mci.pfnUserCallback = debug_cb;
      if (mk) mk(inst, &mci, nullptr, &messenger);
    }
    pick_device();
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = qfam; qci.queueCount = 1; qci.pQueuePriorities = &prio;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    VKCHECK(vkCreateDevice(phys, &dci, nullptr, &dev));
    vkGetDeviceQueue(dev, qfam, 0, &queue);
    vkGetPhysicalDeviceMemoryProperties(phys, &memp);

    const VkMemoryPropertyFlags HOST = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    const VkBufferUsageFlags SSBO = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    bParams = make_buf(256, SSBO, HOST, 0);
    bUV = make_buf(MAX_SAMPLES * 8, SSBO, HOST, 0);
    bAux = make_buf(AUX_BYTES, SSBO, HOST, 0);
    bOut = make_buf(OUT_FLOATS * 4, SSBO | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    // Readback prefers cached host memory (fast CPU reads); falls back to any host-visible memory.
    bRead = make_buf(READBACK_FLOATS * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);

    VkDescriptorSetLayoutBinding lb[4]{};
    for (uint32_t k = 0; k < 4; ++k) {
      lb[k].binding = k; lb[k].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; lb[k].descriptorCount = 1;
      lb[k].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo dlci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dlci.bindingCount = 4; dlci.pBindings = lb;
    VKCHECK(vkCreateDescriptorSetLayout(dev, &dlci, nullptr, &dsl));
    VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plci.setLayoutCount = 1; plci.pSetLayouts = &dsl;
    VKCHECK(vkCreatePipelineLayout(dev, &plci, nullptr, &layout));
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4};
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.maxSets = 1; dpci.poolSizeCount = 1; dpci.pPoolSizes = &ps;
    VKCHECK(vkCreateDescriptorPool(dev, &dpci, nullptr, &dpool));
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = dpool; dai.descriptorSetCount = 1; dai.pSetLayouts = &dsl;
    VKCHECK(vkAllocateDescriptorSets(dev, &dai, &dset));
    VkDescriptorBufferInfo bi[4] = {{bParams.b, 0, 48}, {bUV.b, 0, VK_WHOLE_SIZE}, {bOut.b, 0, VK_WHOLE_SIZE}, {bAux.b, 0, VK_WHOLE_SIZE}};
    VkWriteDescriptorSet wr[4]{};
    for (uint32_t k = 0; k < 4; ++k) {
      wr[k].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; wr[k].dstSet = dset; wr[k].dstBinding = k;
      wr[k].descriptorCount = 1; wr[k].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; wr[k].pBufferInfo = &bi[k];
    }
    vkUpdateDescriptorSets(dev, 4, wr, 0, nullptr);

    VkCommandPoolCreateInfo cpci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; cpci.queueFamilyIndex = qfam;
    VKCHECK(vkCreateCommandPool(dev, &cpci, nullptr, &cpool));
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = cpool; cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cai.commandBufferCount = 1;
    VKCHECK(vkAllocateCommandBuffers(dev, &cai, &cb));
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VKCHECK(vkCreateFence(dev, &fci, nullptr, &fence));
    VkQueryPoolCreateInfo qpci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qpci.queryType = VK_QUERY_TYPE_TIMESTAMP; qpci.queryCount = 2;
    VKCHECK(vkCreateQueryPool(dev, &qpci, nullptr, &qpool));
  }

  ~VulkanBackend() override {
    if (dev) {
      vkDeviceWaitIdle(dev);
      vkDestroyQueryPool(dev, qpool, nullptr);
      vkDestroyFence(dev, fence, nullptr);
      vkDestroyCommandPool(dev, cpool, nullptr);
      vkDestroyDescriptorPool(dev, dpool, nullptr);
      vkDestroyPipelineLayout(dev, layout, nullptr);
      vkDestroyDescriptorSetLayout(dev, dsl, nullptr);
      for (Buf* b : {&bParams, &bUV, &bOut, &bAux, &bRead}) {
        if (b->map) vkUnmapMemory(dev, b->m);
        vkDestroyBuffer(dev, b->b, nullptr); vkFreeMemory(dev, b->m, nullptr);
      }
      vkDestroyDevice(dev, nullptr);
    }
    if (messenger) {
      auto rm = (PFN_vkDestroyDebugUtilsMessengerEXT)vkGetInstanceProcAddr(inst, "vkDestroyDebugUtilsMessengerEXT");
      if (rm) rm(inst, messenger, nullptr);
    }
    if (inst) vkDestroyInstance(inst, nullptr);
  }

  void pick_device() {
    uint32_t n = 0; vkEnumeratePhysicalDevices(inst, &n, nullptr);
    std::vector<VkPhysicalDevice> ds(n); vkEnumeratePhysicalDevices(inst, &n, ds.data());
    int best = -1, best_score = -1;
    for (uint32_t k = 0; k < n; ++k) {
      VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(ds[k], &p);
      if (p.apiVersion < VK_API_VERSION_1_3) continue;
      int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
      if (score > best_score) { best = (int)k; best_score = score; }
    }
    if (best < 0) { std::fprintf(stderr, "no Vulkan 1.3 device\n"); std::exit(3); }
    phys = ds[best];
    uint32_t nq = 0; vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qs(nq); vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, qs.data());
    bool found = false;
    for (uint32_t k = 0; k < nq && !found; ++k)
      if (qs[k].queueFlags & VK_QUEUE_COMPUTE_BIT) { qfam = k; ts_bits = qs[k].timestampValidBits; found = true; }
    if (!found) { std::fprintf(stderr, "no compute queue\n"); std::exit(3); }
    VkPhysicalDeviceDriverProperties drv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &drv;
    vkGetPhysicalDeviceProperties2(phys, &p2);
    const VkPhysicalDeviceProperties& p = p2.properties;
    ts_period_ns = p.limits.timestampPeriod;
    char b[512];
    std::snprintf(b, sizeof b, "%s; driver %s %s; Vulkan %u.%u.%u", p.deviceName, drv.driverName, drv.driverInfo,
                  VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
    for (char* c = b; *c; ++c) if (*c == '"' || *c == '\\') *c = '\'';
    dev_desc = b;
  }

  Buf make_buf(size_t bytes, VkBufferUsageFlags usage, VkMemoryPropertyFlags want, VkMemoryPropertyFlags fallback) {
    Buf r;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes; bci.usage = usage; bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VKCHECK(vkCreateBuffer(dev, &bci, nullptr, &r.b));
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(dev, r.b, &mr);
    int type = -1;
    for (VkMemoryPropertyFlags f : {want, fallback}) {
      if (!f) continue;
      for (uint32_t k = 0; k < memp.memoryTypeCount && type < 0; ++k)
        if ((mr.memoryTypeBits & (1u << k)) && (memp.memoryTypes[k].propertyFlags & f) == f) type = (int)k;
      if (type >= 0) break;
    }
    if (type < 0) { std::fprintf(stderr, "no memory type for buffer\n"); std::exit(3); }
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = mr.size; mai.memoryTypeIndex = (uint32_t)type;
    VKCHECK(vkAllocateMemory(dev, &mai, nullptr, &r.m));
    VKCHECK(vkBindBufferMemory(dev, r.b, r.m, 0));
    VkMemoryPropertyFlags pf = memp.memoryTypes[type].propertyFlags;
    if (pf & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
      VKCHECK(vkMapMemory(dev, r.m, 0, VK_WHOLE_SIZE, 0, &r.map));
      r.coherent = (pf & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    }
    return r;
  }

  std::string name() const override { return "vulkan"; }
  std::string device() const override { return dev_desc; }
  bool wants_spirv() const override { return true; }

  std::unique_ptr<GpuPipeline> create(const std::string& code, Timing& t, std::string& err) override {
    if (code.empty() || code.size() % 4) { err = "SPIR-V size is not a positive multiple of 4"; return nullptr; }
    std::vector<uint32_t> aligned;
    const uint32_t* words = (const uint32_t*)code.data();
    if ((uintptr_t)words % alignof(uint32_t)) { aligned.resize(code.size() / 4); std::memcpy(aligned.data(), code.data(), code.size()); words = aligned.data(); }
    // slangc/libslang rename the entry point to "main" for SPIR-V; use whatever GLCompute entry the module declares.
    std::string entry = "s5_main";
    for (size_t k = 5, n = code.size() / 4; k < n;) {
      uint32_t len = words[k] >> 16, opc = words[k] & 0xffff;
      if (len == 0 || k + len > n) break;
      if (opc == 15 /*OpEntryPoint*/ && words[k + 1] == 5 /*GLCompute*/) {
        entry.assign((const char*)&words[k + 3], strnlen((const char*)&words[k + 3], (len - 3) * 4)); break; }
      if (opc == 54 /*OpFunction*/) break;
      k += len;
    }
    auto p = std::make_unique<VkPipe>(dev);
    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize = code.size(); smci.pCode = words;
    double t0 = now_ms();
    VkResult r = vkCreateShaderModule(dev, &smci, nullptr, &p->mod);
    double t1 = now_ms(); t.back = t1 - t0;
    if (r != VK_SUCCESS) { err = "vkCreateShaderModule: " + std::to_string((int)r); return nullptr; }
    VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    cpci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; cpci.stage.module = p->mod; cpci.stage.pName = entry.c_str();
    cpci.layout = layout;
    r = vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, nullptr, &p->pipe);
    t.pipe = now_ms() - t1;
    if (r != VK_SUCCESS) { err = "vkCreateComputePipelines: " + std::to_string((int)r); return nullptr; }
    return p;
  }

  bool upload(const ParamsGPU& prm, const std::vector<Sample>* uv, const void* aux, size_t aux_bytes) {
    if (aux_bytes > AUX_BYTES) return false;
    std::memcpy(bParams.map, &prm, sizeof prm);
    if (uv) {
      if (uv->size() > MAX_SAMPLES) return false;
      std::memcpy(bUV.map, uv->data(), uv->size() * sizeof(Sample));
    }
    if (aux_bytes) std::memcpy(bAux.map, aux, aux_bytes);
    return true;
  }

  void record_dispatch(VkPipeline pipe, uint32_t count) {
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &dset, 0, nullptr);
    vkCmdDispatch(cb, (count + 63) / 64, 1, 1);
  }

  bool submit_wait() {
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1; si.pCommandBuffers = &cb;
    if (vkQueueSubmit(queue, 1, &si, fence) != VK_SUCCESS) return false;
    if (vkWaitForFences(dev, 1, &fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS) return false;
    vkResetFences(dev, 1, &fence);
    return true;
  }

  bool run(GpuPipeline& gp, const ParamsGPU& prm, const std::vector<Sample>* uv,
           const void* aux, size_t aux_bytes, size_t out_floats, std::vector<float>* readback) override {
    auto& p = static_cast<VkPipe&>(gp);
    if (readback && out_floats > READBACK_FLOATS) return false;
    if (!upload(prm, uv, aux, aux_bytes)) return false;
    vkResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cb, &bi);
    record_dispatch(p.pipe, prm.count);
    if (readback) {
      VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
      mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT; mb.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
      VkBufferCopy bc{0, 0, out_floats * 4};
      vkCmdCopyBuffer(cb, bOut.b, bRead.b, 1, &bc);
      mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    }
    vkEndCommandBuffer(cb);
    if (!submit_wait()) return false;
    if (readback) {
      if (!bRead.coherent) {
        VkMappedMemoryRange mr{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        mr.memory = bRead.m; mr.offset = 0; mr.size = VK_WHOLE_SIZE;
        vkInvalidateMappedMemoryRanges(dev, 1, &mr);
      }
      readback->resize(out_floats);
      std::memcpy(readback->data(), bRead.map, out_floats * 4);
    }
    return true;
  }

  std::vector<double> time_dispatch(GpuPipeline& gp, const ParamsGPU& prm, const void* aux, size_t aux_bytes, int reps) override {
    auto& p = static_cast<VkPipe&>(gp);
    std::vector<double> ms;
    if (!upload(prm, nullptr, aux, aux_bytes)) return ms;
    vkResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(cb, &bi);
    vkCmdResetQueryPool(cb, qpool, 0, 2);
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, qpool, 0);
    record_dispatch(p.pipe, prm.count);
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qpool, 1);
    vkEndCommandBuffer(cb);
    const uint64_t mask = ts_bits >= 64 ? ~0ull : ((1ull << ts_bits) - 1);
    for (int r = 0; r < reps; ++r) {
      if (!submit_wait()) break;
      uint64_t ts[2];
      if (vkGetQueryPoolResults(dev, qpool, 0, 2, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) != VK_SUCCESS) break;
      ms.push_back((double)((ts[1] - ts[0]) & mask) * ts_period_ns * 1e-6);
    }
    return ms;
  }

  std::string interpreter_code(const std::string& dir) override {
    std::ifstream f(dir + "/interp.spv", std::ios::binary);
    std::ostringstream ss; ss << f.rdbuf();
    return ss.str();
  }
};

} // namespace

int main(int argc, char** argv) {
  std::map<std::string, std::string> a;
  for (int i = 1; i + 1 < argc; i += 2) a[argv[i]] = argv[i + 1];
  if (!(a.count("--allow-driver-cache") && a["--allow-driver-cache"] == "1")) {
    setenv("__GL_SHADER_DISK_CACHE", "0", 1);
    setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
  }
  VulkanBackend b(a.count("--validate") && a["--validate"] == "1");
  return s5::harness_main(b, argc, argv);
}
