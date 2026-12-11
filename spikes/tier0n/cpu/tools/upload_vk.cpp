// tier0n-cpu-upload (C0+, Vulkan; the L4): how strips reach the GPU. Production's resolve shader
// (shaders/tier0/tier0_resolve.slang, its SPIR-V from the build) runs unchanged over strips delivered four ways:
//   staging   production's path: the builder's arrays packed into one words vector, copied into a staging
//             buffer (writeBuffer's memcpy) and copied on the GPU into device-local memory before the resolve;
//   host      the builder writes its final layout straight into persistently mapped host-visible system
//             memory (UploadSink), which the resolve reads over PCIe: no copy at all;
//   rebar     the same into device-local host-visible memory (a resizable BAR), if the device has one;
//   transfer  the builder writes into mapped staging, and a copy on the transfer queue (a semaphore before the
//             resolve) moves it to device-local memory.
// The builder is production's (--builder prod) or C0+'s (--builder fast, the default); every variant but
// staging needs fast (only it has the sink). Per variant: CPU build ms (into the target; warm, back to back;
// in_loop: the median inside the pipelined loop, where workers may have gone to sleep), the frame's upload
// bytes, GPU ms at a sustained clock (copy and resolve), the pipelined rate with --slots frames in flight, and
// a check that the resolved frame equals the CPU mirror within FD15 (colour within one code, b_s identical).
//
//   tier0n-cpu-upload FILE.pdl [--scale S] [--threads T] [--variants staging,host,rebar,transfer]
//                     [--builder fast|prod] [--slots K] [--sustain R] [--samples N] [--reps B] [--frames all|a,b,...]
//                     [--name NAME] [--commit C] [--token T]
#include <vulkan/vulkan.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/shaders/pld_tier0_shaders.h"
#include "tier0n/cpu/fast.h"

using namespace palladion;
using namespace palladion::render::tier0;
using tier0n::cpu::FastBuilder;
using tier0n::cpu::UploadLayout;
using tier0n::cpu::UploadSink;

namespace {

#define VK(x)                                                                                 \
  do {                                                                                        \
    VkResult r_ = (x);                                                                        \
    if (r_ != VK_SUCCESS) throw std::runtime_error(std::string(#x) + " failed: " + std::to_string(r_)); \
  } while (0)

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}
std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> v;
  std::stringstream ss(s);
  for (std::string t; std::getline(ss, t, ',');)
    if (!t.empty()) v.push_back(t);
  return v;
}
std::string load_average() {
  double l[3] = {0, 0, 0};
  if (getloadavg(l, 3) != 3) return "null";
  char b[64];
  std::snprintf(b, sizeof b, "[%.2f, %.2f, %.2f]", l[0], l[1], l[2]);
  return b;
}

struct Uniforms {  // tier0_resolve_common.slang's Uniforms
  uint32_t tiles_x, wide_w, width, height;
  uint32_t tile_base, cmd_base, data_base, paint_base;
  uint32_t simple_base, simple_n, complex_base, complex_n;
  uint32_t sample_bits, out_base, pad0, pad1;
};

struct Gpu {
  VkInstance inst = VK_NULL_HANDLE;
  VkPhysicalDevice phys = VK_NULL_HANDLE;
  VkDevice dev = VK_NULL_HANDLE;
  uint32_t qf = 0, tqf = UINT32_MAX;
  VkQueue q = VK_NULL_HANDLE, tq = VK_NULL_HANDLE;
  VkPhysicalDeviceProperties props{};
  VkPhysicalDeviceMemoryProperties mem{};
  std::string adapter, driver;
  VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
  VkPipelineLayout pl = VK_NULL_HANDLE;
  VkPipeline simple = VK_NULL_HANDLE, complex = VK_NULL_HANDLE;
  VkShaderModule mod = VK_NULL_HANDLE;
  VkDescriptorPool pool = VK_NULL_HANDLE;
  double ts_period = 1;
  bool transfer_ts = false;

  Gpu() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ic.pApplicationInfo = &app;
    VK(vkCreateInstance(&ic, nullptr, &inst));
    uint32_t n = 0;
    VK(vkEnumeratePhysicalDevices(inst, &n, nullptr));
    std::vector<VkPhysicalDevice> pds(n);
    VK(vkEnumeratePhysicalDevices(inst, &n, pds.data()));
    for (auto p : pds) {
      VkPhysicalDeviceProperties pp;
      vkGetPhysicalDeviceProperties(p, &pp);
      if (pp.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU || !phys) {
        phys = p;
        props = pp;
      }
    }
    if (!phys) throw std::runtime_error("no Vulkan device");
    adapter = props.deviceName;
    char dv[64];
    std::snprintf(dv, sizeof dv, "%u.%u.%u", (props.driverVersion >> 22) & 0x3ff, (props.driverVersion >> 14) & 0xff,
                  (props.driverVersion >> 6) & 0xff);
    driver = dv;
    ts_period = props.limits.timestampPeriod;
    vkGetPhysicalDeviceMemoryProperties(phys, &mem);
    uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qfs(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, qfs.data());
    qf = UINT32_MAX;
    for (uint32_t i = 0; i < nq; ++i)
      if ((qfs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && qf == UINT32_MAX) qf = i;
    for (uint32_t i = 0; i < nq; ++i)
      if ((qfs[i].queueFlags & VK_QUEUE_TRANSFER_BIT) && !(qfs[i].queueFlags & (VK_QUEUE_COMPUTE_BIT | VK_QUEUE_GRAPHICS_BIT)) &&
          tqf == UINT32_MAX) {
        tqf = i;
        transfer_ts = qfs[i].timestampValidBits != 0;
      }
    float prio = 1;
    VkDeviceQueueCreateInfo qci[2] = {{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}, {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}};
    qci[0].queueFamilyIndex = qf;
    qci[0].queueCount = 1;
    qci[0].pQueuePriorities = &prio;
    qci[1].queueFamilyIndex = tqf;
    qci[1].queueCount = 1;
    qci[1].pQueuePriorities = &prio;
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    f12.hostQueryReset = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &f12;
    dci.queueCreateInfoCount = tqf == UINT32_MAX ? 1 : 2;
    dci.pQueueCreateInfos = qci;
    VK(vkCreateDevice(phys, &dci, nullptr, &dev));
    vkGetDeviceQueue(dev, qf, 0, &q);
    if (tqf != UINT32_MAX) vkGetDeviceQueue(dev, tqf, 0, &tq);

    // production's resolve module and its group 0 (uniforms, words, paints, overlay)
    const rhi::ShaderSource& src = palladion::render::tier0::shaders::tier0_resolve();
    VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = src.spirv.size();
    smi.pCode = reinterpret_cast<const uint32_t*>(src.spirv.data());
    VK(vkCreateShaderModule(dev, &smi, nullptr, &mod));
    std::vector<VkDescriptorSetLayoutBinding> b;
    for (const auto& e : src.groups[0].entries) {
      VkDescriptorSetLayoutBinding x{};
      x.binding = e.binding;
      x.descriptorCount = 1;
      x.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
      x.descriptorType = e.type == rhi::BindingType::UniformBuffer ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                                                                   : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
      b.push_back(x);
    }
    if (b.size() != 4) throw std::runtime_error("unexpected resolve layout");
    VkDescriptorSetLayoutCreateInfo dli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dli.bindingCount = uint32_t(b.size());
    dli.pBindings = b.data();
    VK(vkCreateDescriptorSetLayout(dev, &dli, nullptr, &dsl));
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &dsl;
    VK(vkCreatePipelineLayout(dev, &pli, nullptr, &pl));
    auto make = [&](const char* entry) {
      VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
      ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
      ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
      ci.stage.module = mod;
      ci.stage.pName = entry;
      ci.layout = pl;
      VkPipeline p;
      VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
      return p;
    };
    simple = make("resolve_simple");
    complex = make("resolve_complex");
    VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 64}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 192}};
    VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    dpi.maxSets = 64;
    dpi.poolSizeCount = 2;
    dpi.pPoolSizes = ps;
    VK(vkCreateDescriptorPool(dev, &dpi, nullptr, &pool));
  }
  ~Gpu() {
    if (!dev) return;
    vkDeviceWaitIdle(dev);
    vkDestroyDescriptorPool(dev, pool, nullptr);
    vkDestroyPipeline(dev, simple, nullptr);
    vkDestroyPipeline(dev, complex, nullptr);
    vkDestroyPipelineLayout(dev, pl, nullptr);
    vkDestroyDescriptorSetLayout(dev, dsl, nullptr);
    vkDestroyShaderModule(dev, mod, nullptr);
    vkDestroyDevice(dev, nullptr);
    vkDestroyInstance(inst, nullptr);
  }

  // The first memory type with all of `want` and none of `avoid` that `bits` allows; UINT32_MAX for none.
  uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid = 0) const {
    for (uint32_t i = 0; i < mem.memoryTypeCount; ++i)
      if ((bits >> i & 1) && (mem.memoryTypes[i].propertyFlags & want) == want && !(mem.memoryTypes[i].propertyFlags & avoid))
        return i;
    return UINT32_MAX;
  }
  std::string heaps() const {
    std::string s = "[";
    for (uint32_t i = 0; i < mem.memoryTypeCount; ++i) {
      const auto& t = mem.memoryTypes[i];
      char b[160];
      std::snprintf(b, sizeof b, "%s{\"type\": %u, \"heap\": %u, \"heap_mb\": %llu, \"device_local\": %d, \"host_visible\": %d, \"host_coherent\": %d, \"host_cached\": %d}",
                    i ? ", " : "", i, t.heapIndex, (unsigned long long)(mem.memoryHeaps[t.heapIndex].size >> 20),
                    !!(t.propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT), !!(t.propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT),
                    !!(t.propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT), !!(t.propertyFlags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT));
      s += b;
    }
    return s + "]";
  }
};

struct Buf {
  VkBuffer b = VK_NULL_HANDLE;
  VkDeviceMemory m = VK_NULL_HANDLE;
  void* map = nullptr;
  uint64_t size = 0;
};
enum class Kind { Device, Host, Rebar };
Buf make_buf(Gpu& g, uint64_t size, VkBufferUsageFlags usage, Kind kind, bool shared_families = false) {
  Buf r;
  r.size = size;
  VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  bi.size = size;
  bi.usage = usage;
  uint32_t fams[2] = {g.qf, g.tqf};
  if (shared_families && g.tqf != UINT32_MAX) {
    bi.sharingMode = VK_SHARING_MODE_CONCURRENT;
    bi.queueFamilyIndexCount = 2;
    bi.pQueueFamilyIndices = fams;
  }
  VK(vkCreateBuffer(g.dev, &bi, nullptr, &r.b));
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(g.dev, r.b, &req);
  uint32_t t = UINT32_MAX;
  if (kind == Kind::Device) t = g.memtype(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (kind == Kind::Host)
    t = g.memtype(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                  VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  if (kind == Kind::Rebar)
    t = g.memtype(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  if (t == UINT32_MAX) throw std::runtime_error("no memory type for this variant");
  VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  ai.allocationSize = req.size;
  ai.memoryTypeIndex = t;
  VK(vkAllocateMemory(g.dev, &ai, nullptr, &r.m));
  VK(vkBindBufferMemory(g.dev, r.b, r.m, 0));
  if (kind != Kind::Device) VK(vkMapMemory(g.dev, r.m, 0, VK_WHOLE_SIZE, 0, &r.map));
  return r;
}
void free_buf(Gpu& g, Buf& b) {
  if (b.map) vkUnmapMemory(g.dev, b.m);
  if (b.b) vkDestroyBuffer(g.dev, b.b, nullptr);
  if (b.m) vkFreeMemory(g.dev, b.m, nullptr);
  b = Buf{};
}

enum class Variant { Staging, Host, Rebar, Transfer };
Variant parse_variant(const std::string& s) {
  if (s == "staging") return Variant::Staging;
  if (s == "host") return Variant::Host;
  if (s == "rebar") return Variant::Rebar;
  if (s == "transfer") return Variant::Transfer;
  throw std::runtime_error("unknown variant " + s);
}

// One frame slot: the strips' home (per variant), the device-local copy target where there is one, uniforms,
// the overlay (Y5), a descriptor set, command buffers, a fence, a semaphore and timestamps.
struct Slot {
  Buf words, paints, words_dev, paints_dev, uniforms, overlay, staging;
  VkDescriptorSet set = VK_NULL_HANDLE;
  VkCommandPool cp = VK_NULL_HANDLE, tcp = VK_NULL_HANDLE;
  VkCommandBuffer cb = VK_NULL_HANDLE, tcb = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  VkSemaphore sem = VK_NULL_HANDLE;
  VkQueryPool qp = VK_NULL_HANDLE, tqp = VK_NULL_HANDLE;
  uint64_t words_bytes = 0, paints_bytes = 0;
  bool pending = false;
};

struct Sink : UploadSink {
  uint32_t* w = nullptr;
  Paint* p = nullptr;
  uint64_t wcap = 0, pcap = 0;
  UploadLayout lay;
  void reserve(const UploadLayout& l, uint32_t** words, Paint** paints) override {
    if (l.words * 4 > wcap || l.paints * sizeof(Paint) > pcap) throw std::length_error("sink too small");
    lay = l;
    *words = w;
    *paints = p;
  }
};

}  // namespace

int main(int argc, char** argv) {
  try {
    if (argc < 2) throw std::runtime_error("usage: tier0n-cpu-upload FILE.pdl [options]");
    std::string file = argv[1], variants_s = "staging,host,rebar,transfer", builder_s = "fast", frames_s = "all", name,
                commit = "", token = "";
    float scale = 1;
    int threads = 0, slots_n = 3, sustain = 20, samples = 6, reps = 6;
    for (int i = 2; i < argc; ++i) {
      std::string a = argv[i];
      auto next = [&]() -> std::string { return argv[++i]; };
      if (a == "--scale") scale = std::stof(next());
      else if (a == "--threads") threads = std::stoi(next());
      else if (a == "--variants") variants_s = next();
      else if (a == "--builder") builder_s = next();
      else if (a == "--slots") slots_n = std::stoi(next());
      else if (a == "--sustain") sustain = std::stoi(next());
      else if (a == "--samples") samples = std::stoi(next());
      else if (a == "--reps") reps = std::stoi(next());
      else if (a == "--frames") frames_s = next();
      else if (a == "--name") name = next();
      else if (a == "--commit") commit = next();
      else if (a == "--token") token = next();
      else throw std::runtime_error("unknown option " + a);
    }
    if (name.empty()) {
      name = file.substr(file.find_last_of('/') + 1);
      if (name.size() > 4) name.resize(name.size() - 4);
    }
    perf::pdl::File f = perf::pdl::read(file);
    std::vector<uint32_t> frames;
    if (frames_s == "all")
      for (uint32_t i = 0; i < f.frame_count; ++i) frames.push_back(i);
    else
      for (auto& s : split(frames_s)) frames.push_back(uint32_t(std::stoul(s)));
    Gpu g;
    std::printf("{\"ws\": \"cpu\", \"tool\": \"upload\", \"adapter\": \"%s\", \"driver\": \"%s\", \"transfer_queue\": %s, "
                "\"memory_types\": %s}\n",
                g.adapter.c_str(), g.driver.c_str(), g.tqf != UINT32_MAX ? "true" : "false", g.heaps().c_str());
    std::fflush(stdout);
    const bool use_fast = builder_s == "fast";
    FastBuilder fast(use_fast ? threads : 1);
    ThreadPool prod_pool(use_fast ? 1 : threads);
    StripBuilder prod(prod_pool);
    ThreadPool mirror_pool(0);
    Overlay mirror;
    bool have_mirror = false;
    const int W = perf::pdl::frame_width(f, scale), H = perf::pdl::frame_height(f, scale);

    // the largest frame decides the buffers (a dry pass through the fast builder)
    uint64_t max_words = 0, max_paints = 0;
    {
      StripBuffer sb;
      for (uint32_t fr : frames) {
        fast.build(perf::pdl::frame(f, fr, scale), Config{}, sb);
        max_words = std::max<uint64_t>(max_words, fast.layout().words);
        max_paints = std::max<uint64_t>(max_paints, fast.layout().paints);
      }
    }
    const uint64_t wcap = std::max<uint64_t>(256, max_words * 4), pcap = std::max<uint64_t>(256, max_paints * sizeof(Paint));
    const uint64_t overlay_bytes = uint64_t(W) * uint64_t(H) * 16;

    for (auto& vs : split(variants_s)) {
      const Variant v = parse_variant(vs);
      if ((v != Variant::Staging) && !use_fast) {
        std::printf("{\"ws\": \"cpu\", \"tool\": \"upload\", \"variant\": \"%s\", \"skipped\": \"needs --builder fast\"}\n", vs.c_str());
        continue;
      }
      if (v == Variant::Transfer && g.tqf == UINT32_MAX) {
        std::printf("{\"ws\": \"cpu\", \"tool\": \"upload\", \"variant\": \"transfer\", \"skipped\": \"no transfer-only queue\"}\n");
        continue;
      }
      std::vector<Slot> slots;
      slots.resize(size_t(slots_n));
      const VkBufferUsageFlags su = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
      try {
        for (Slot& s : slots) {
          switch (v) {
            case Variant::Staging:
              s.staging = make_buf(g, wcap + pcap, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Kind::Host);
              s.words = make_buf(g, wcap, su | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Kind::Device);
              s.paints = make_buf(g, pcap, su | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Kind::Device);
              break;
            case Variant::Host:
              s.words = make_buf(g, wcap, su, Kind::Host);
              s.paints = make_buf(g, pcap, su, Kind::Host);
              break;
            case Variant::Rebar:
              s.words = make_buf(g, wcap, su, Kind::Rebar);
              s.paints = make_buf(g, pcap, su, Kind::Rebar);
              break;
            case Variant::Transfer:
              s.staging = make_buf(g, wcap + pcap, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Kind::Host, true);
              s.words = make_buf(g, wcap, su | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Kind::Device, true);
              s.paints = make_buf(g, pcap, su | VK_BUFFER_USAGE_TRANSFER_DST_BIT, Kind::Device, true);
              break;
          }
          s.uniforms = make_buf(g, 256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, Kind::Host);
          s.overlay = make_buf(g, overlay_bytes, su, Kind::Device);
          VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
          dai.descriptorPool = g.pool;
          dai.descriptorSetCount = 1;
          dai.pSetLayouts = &g.dsl;
          VK(vkAllocateDescriptorSets(g.dev, &dai, &s.set));
          VkDescriptorBufferInfo bi[4] = {{s.uniforms.b, 0, sizeof(Uniforms)}, {s.words.b, 0, VK_WHOLE_SIZE},
                                          {s.paints.b, 0, VK_WHOLE_SIZE}, {s.overlay.b, 0, VK_WHOLE_SIZE}};
          VkWriteDescriptorSet w[4];
          for (uint32_t k = 0; k < 4; ++k) {
            w[k] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w[k].dstSet = s.set;
            w[k].dstBinding = k;
            w[k].descriptorCount = 1;
            w[k].descriptorType = k == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            w[k].pBufferInfo = &bi[k];
          }
          vkUpdateDescriptorSets(g.dev, 4, w, 0, nullptr);
          VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
          cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
          cpi.queueFamilyIndex = g.qf;
          VK(vkCreateCommandPool(g.dev, &cpi, nullptr, &s.cp));
          VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
          cai.commandPool = s.cp;
          cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
          cai.commandBufferCount = 1;
          VK(vkAllocateCommandBuffers(g.dev, &cai, &s.cb));
          if (v == Variant::Transfer) {
            cpi.queueFamilyIndex = g.tqf;
            VK(vkCreateCommandPool(g.dev, &cpi, nullptr, &s.tcp));
            cai.commandPool = s.tcp;
            VK(vkAllocateCommandBuffers(g.dev, &cai, &s.tcb));
            VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            VK(vkCreateSemaphore(g.dev, &sci, nullptr, &s.sem));
          }
          VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
          VK(vkCreateFence(g.dev, &fci, nullptr, &s.fence));
          VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
          qpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
          qpi.queryCount = 4;
          VK(vkCreateQueryPool(g.dev, &qpi, nullptr, &s.qp));
          if (v == Variant::Transfer && g.transfer_ts) VK(vkCreateQueryPool(g.dev, &qpi, nullptr, &s.tqp));
        }
      } catch (const std::exception& e) {
        std::printf("{\"ws\": \"cpu\", \"tool\": \"upload\", \"variant\": \"%s\", \"skipped\": \"%s\"}\n", vs.c_str(), e.what());
        std::fflush(stdout);
        vkDeviceWaitIdle(g.dev);
        for (Slot& s : slots)
          for (Buf* b : {&s.words, &s.paints, &s.uniforms, &s.overlay, &s.staging}) free_buf(g, *b);
        continue;
      }

      // Build frame `fr` into slot `s` (timed on the CPU), then record its upload and resolve.
      StripBuffer sb;
      auto build_into = [&](Slot& s, uint32_t fr, double& cpu_ms, double& pack_ms) {
        DisplayList dl = perf::pdl::frame(f, fr, scale);
        UploadLayout lay;
        double t0 = now_ms();
        if (v == Variant::Staging) {
          if (use_fast) {
            fast.build(dl, Config{}, sb);
          } else {
            prod.build(dl, Config{}, sb);
          }
          cpu_ms = now_ms() - t0;
          // production's packing (gpu_resolve.cpp record) and writeBuffer's memcpy into staging, in one copy
          // per array here (production makes two: into words_host, then into staging)
          double t1 = now_ms();
          uint8_t* st = static_cast<uint8_t*>(s.staging.map);
          uint64_t at = 0;
          lay.tile_base = 0;
          for (const std::vector<uint32_t>* a : {&sb.tiles, &sb.commands, &sb.data, &sb.simple, &sb.complex}) {
            std::memcpy(st + at, a->data(), a->size() * 4);
            at += a->size() * 4;
          }
          lay.cmd_base = sb.tiles.size();
          lay.data_base = lay.cmd_base + sb.commands.size();
          lay.simple_base = lay.data_base + sb.data.size();
          lay.simple_n = sb.simple.size();
          lay.complex_base = lay.simple_base + sb.simple.size();
          lay.complex_n = sb.complex.size();
          lay.words = lay.complex_base + sb.complex.size();
          lay.paints = sb.paints.size();
          std::memcpy(st + wcap, sb.paints.data(), sb.paints.size() * sizeof(Paint));
          pack_ms = now_ms() - t1;
        } else {
          Sink sink;
          sink.wcap = wcap;
          sink.pcap = pcap;
          Buf& target = v == Variant::Transfer ? s.staging : s.words;
          sink.w = static_cast<uint32_t*>(target.map);
          sink.p = v == Variant::Transfer ? reinterpret_cast<Paint*>(static_cast<uint8_t*>(s.staging.map) + wcap)
                                          : static_cast<Paint*>(s.paints.map);
          fast.build(dl, Config{}, sb, &sink);
          lay = sink.lay;
          cpu_ms = now_ms() - t0;
          pack_ms = 0;
        }
        s.words_bytes = lay.words * 4;
        s.paints_bytes = lay.paints * sizeof(Paint);
        Uniforms u{};
        u.tiles_x = uint32_t(sb.tiles_x);
        u.wide_w = uint32_t(sb.wide_w);
        u.width = uint32_t(W);
        u.height = uint32_t(H);
        u.tile_base = uint32_t(lay.tile_base);
        u.cmd_base = uint32_t(lay.cmd_base);
        u.data_base = uint32_t(lay.data_base);
        u.paint_base = 0;
        u.simple_base = uint32_t(lay.simple_base);
        u.simple_n = uint32_t(lay.simple_n);
        u.complex_base = uint32_t(lay.complex_base);
        u.complex_n = uint32_t(lay.complex_n);
        u.sample_bits = sb.sample_bits;
        u.out_base = 0;
        std::memcpy(s.uniforms.map, &u, sizeof u);
        // record
        VK(vkResetCommandBuffer(s.cb, 0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(s.cb, &bi));
        vkCmdResetQueryPool(s.cb, s.qp, 0, 4);
        vkCmdWriteTimestamp(s.cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s.qp, 0);
        if (v == Variant::Staging) {
          VkBufferCopy c1{0, 0, s.words_bytes}, c2{wcap, 0, s.paints_bytes};
          if (c1.size) vkCmdCopyBuffer(s.cb, s.staging.b, s.words.b, 1, &c1);
          if (c2.size) vkCmdCopyBuffer(s.cb, s.staging.b, s.paints.b, 1, &c2);
          VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
          mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
          mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
          vkCmdPipelineBarrier(s.cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0,
                               nullptr, 0, nullptr);
        }
        vkCmdWriteTimestamp(s.cb, VK_PIPELINE_STAGE_TRANSFER_BIT, s.qp, 1);
        vkCmdBindDescriptorSets(s.cb, VK_PIPELINE_BIND_POINT_COMPUTE, g.pl, 0, 1, &s.set, 0, nullptr);
        const uint32_t tpg = 256 / (uint32_t(sb.wide_w) * 4);
        for (auto [pipe, count] : {std::pair{g.simple, lay.simple_n}, std::pair{g.complex, lay.complex_n}}) {
          if (!count) continue;
          uint32_t groups = uint32_t((count + tpg - 1) / tpg);
          vkCmdBindPipeline(s.cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
          vkCmdDispatch(s.cb, std::min(groups, 65535u), (groups + 65534u) / 65535u, 1);
        }
        vkCmdWriteTimestamp(s.cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, s.qp, 2);
        VK(vkEndCommandBuffer(s.cb));
        if (v == Variant::Transfer) {
          VK(vkResetCommandBuffer(s.tcb, 0));
          VK(vkBeginCommandBuffer(s.tcb, &bi));
          if (s.tqp) {
            vkCmdResetQueryPool(s.tcb, s.tqp, 0, 4);
            vkCmdWriteTimestamp(s.tcb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s.tqp, 0);
          }
          VkBufferCopy c1{0, 0, s.words_bytes}, c2{wcap, 0, s.paints_bytes};
          if (c1.size) vkCmdCopyBuffer(s.tcb, s.staging.b, s.words.b, 1, &c1);
          if (c2.size) vkCmdCopyBuffer(s.tcb, s.staging.b, s.paints.b, 1, &c2);
          if (s.tqp) vkCmdWriteTimestamp(s.tcb, VK_PIPELINE_STAGE_TRANSFER_BIT, s.tqp, 1);
          VK(vkEndCommandBuffer(s.tcb));
        }
      };
      auto submit = [&](Slot& s) {
        if (v == Variant::Transfer) {
          VkSubmitInfo ti{VK_STRUCTURE_TYPE_SUBMIT_INFO};
          ti.commandBufferCount = 1;
          ti.pCommandBuffers = &s.tcb;
          ti.signalSemaphoreCount = 1;
          ti.pSignalSemaphores = &s.sem;
          VK(vkQueueSubmit(g.tq, 1, &ti, VK_NULL_HANDLE));
        }
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        VkPipelineStageFlags ws = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
        if (v == Variant::Transfer) {
          si.waitSemaphoreCount = 1;
          si.pWaitSemaphores = &s.sem;
          si.pWaitDstStageMask = &ws;
        }
        si.commandBufferCount = 1;
        si.pCommandBuffers = &s.cb;
        VK(vkQueueSubmit(g.q, 1, &si, s.fence));
        s.pending = true;
      };
      auto wait = [&](Slot& s) {
        if (!s.pending) return;
        VK(vkWaitForFences(g.dev, 1, &s.fence, VK_TRUE, UINT64_MAX));
        VK(vkResetFences(g.dev, 1, &s.fence));
        s.pending = false;
      };
      auto gpu_times = [&](Slot& s, double& copy_ms, double& resolve_ms) {
        uint64_t t[3];
        VK(vkGetQueryPoolResults(g.dev, s.qp, 0, 3, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
        copy_ms = double(t[1] - t[0]) * g.ts_period * 1e-6;
        resolve_ms = double(t[2] - t[1]) * g.ts_period * 1e-6;
        if (v == Variant::Transfer && s.tqp) {
          uint64_t tt[2];
          VK(vkGetQueryPoolResults(g.dev, s.tqp, 0, 2, sizeof tt, tt, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
          copy_ms = double(tt[1] - tt[0]) * g.ts_period * 1e-6;
        }
      };

      // 1. check: the first frame resolved on the GPU against the CPU mirror (FD15)
      std::string check = "equal";
      {
        Slot& s = slots[0];
        double c, p;
        build_into(s, frames[0], c, p);
        submit(s);
        wait(s);
        if (!have_mirror) {  // the CPU mirror of the first frame, once for every variant
          StripBuffer ref;
          prod.build(perf::pdl::frame(f, frames[0], scale), Config{}, ref);
          resolve(ref, mirror_pool, mirror);
          have_mirror = true;
        }
        Buf rb = make_buf(g, overlay_bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, Kind::Host);
        VK(vkResetCommandBuffer(s.cb, 0));
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(s.cb, &bi));
        VkBufferCopy c1{0, 0, overlay_bytes};
        vkCmdCopyBuffer(s.cb, s.overlay.b, rb.b, 1, &c1);
        VK(vkEndCommandBuffer(s.cb));
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &s.cb;
        VK(vkQueueSubmit(g.q, 1, &si, s.fence));
        s.pending = true;
        wait(s);
        MirrorDiff d = compare_with_mirror(mirror, static_cast<const uint32_t*>(rb.map), nullptr);
        if (!d.within_fd15()) {
          char b[160];
          std::snprintf(b, sizeof b, "max code %d, b_s mismatches %llu, invalid %llu", d.max_code,
                        (unsigned long long)d.bs_mismatch, (unsigned long long)d.invalid);
          check = b;
        }
        free_buf(g, rb);
      }
      // 2. CPU build and GPU at a sustained clock on sampled frames (each submitted `sustain` times back to back)
      std::vector<double> cpu, pack, copy, res, words_b, paints_b;
      const size_t ns = std::min(frames.size(), size_t(std::max(1, samples)));
      for (size_t k = 0; k < ns; ++k) {
        uint32_t fr = frames[k * frames.size() / ns];
        Slot& s = slots[0];
        // the build back to back (warm workers and caches), median of the last `reps - 1`
        std::vector<double> cs, ps;
        for (int r = 0; r < reps; ++r) {
          double c, p;
          build_into(s, fr, c, p);
          if (r > 0 || reps == 1) {
            cs.push_back(c);
            ps.push_back(p);
          }
        }
        cpu.push_back(median(cs));
        pack.push_back(median(ps));
        words_b.push_back(double(s.words_bytes));
        paints_b.push_back(double(s.paints_bytes));
        std::vector<double> cc, rr;
        for (int r = 0; r < std::max(2, sustain); ++r) {
          submit(s);
          wait(s);
          double a, b;
          gpu_times(s, a, b);
          if (r >= sustain / 2) {
            cc.push_back(a);
            rr.push_back(b);
          }
        }
        copy.push_back(median(cc));
        res.push_back(median(rr));
      }
      // 3. pipelined: every frame, `slots` in flight; the build of frame f+1 overlaps the GPU of frame f
      std::vector<double> loop_cpu;
      double t0 = now_ms();
      size_t k = 0;
      for (uint32_t fr : frames) {
        Slot& s = slots[k++ % slots.size()];
        wait(s);
        double c, p;
        build_into(s, fr, c, p);
        loop_cpu.push_back(c + p);
        submit(s);
      }
      for (Slot& s : slots) wait(s);
      const double wall = now_ms() - t0;
      std::printf("{\"ws\": \"cpu\", \"tool\": \"upload\", \"variant\": \"%s\", \"regime\": \"per-frame\", \"workload\": \"%s\", "
                  "\"width\": %d, \"height\": %d, \"frames\": %zu, \"batch\": 1, \"threads\": %d, \"builder\": \"%s\", "
                  "\"cpu_ms\": {\"build\": %.3f, \"pack\": %.3f, \"in_loop\": %.3f}, \"cpu_total_ms\": %.3f, \"upload_bytes\": %.0f, "
                  "\"gpu_ms\": {\"copy\": %.4f, \"resolve\": %.4f}, \"gpu_total_ms\": %.4f, \"pipelined_fps\": %.1f, "
                  "\"slots\": %d, \"check\": \"%s\", \"backend\": \"vulkan\", \"adapter\": \"%s\", \"driver\": \"%s\", "
                  "\"load\": %s, \"commit\": \"%s\", \"uptime_token\": \"%s\"}\n",
                  vs.c_str(), name.c_str(), W, H, frames.size(), use_fast ? fast.threads() : prod_pool.size(),
                  builder_s.c_str(), median(cpu), median(pack), median(loop_cpu), median(cpu) + median(pack),
                  median(words_b) + median(paints_b), median(copy), median(res), median(copy) + median(res),
                  double(frames.size()) * 1000.0 / wall, slots_n, check.c_str(), g.adapter.c_str(), g.driver.c_str(),
                  load_average().c_str(), commit.c_str(), token.c_str());
      std::fflush(stdout);
      vkDeviceWaitIdle(g.dev);
      for (Slot& s : slots) {
        for (Buf* b : {&s.words, &s.paints, &s.uniforms, &s.overlay, &s.staging}) free_buf(g, *b);
        vkFreeDescriptorSets(g.dev, g.pool, 1, &s.set);
        vkDestroyCommandPool(g.dev, s.cp, nullptr);
        if (s.tcp) vkDestroyCommandPool(g.dev, s.tcp, nullptr);
        if (s.sem) vkDestroySemaphore(g.dev, s.sem, nullptr);
        vkDestroyFence(g.dev, s.fence, nullptr);
        vkDestroyQueryPool(g.dev, s.qp, nullptr);
        if (s.tqp) vkDestroyQueryPool(g.dev, s.tqp, nullptr);
      }
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tier0n-cpu-upload: %s\n", e.what());
    return 1;
  }
  return 0;
}
