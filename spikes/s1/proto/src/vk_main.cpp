// s1vk: the S1 prototype on Vulkan 1.3 (compute only, no window). Port of metal_main.mm:
// CPU sparse strips -> GPU resolve + minimal compositor, timed; optional encode through ffmpeg
// (hevc_nvenc / av1_nvenc) from NV12.
//
//   s1vk <file.pdl|--capture-in file.s1cap> --shaders <dir of slangc .spv output>
//     [--frames a:b] [--scale s] [--mode mask|hybrid|analytic] [--samples 64|256] [--kf K]
//     [--threads n] [--wide 8|16|32|64] [--repeat r] [--out prefix] [--verify] [--pipeline] [--encode out.mp4]
//     [--encoder hevc_nvenc|av1_nvenc] [--ffmpeg path] [--nv12-out file] [--fmt 0|1] [--no-filter] [--exact-filters] [--barrier-all] [--gpu-repeat n]
//   s1vk --encode-only file.nv12 --size WxH [--fps 30] [--repeat r] [--encoder e] [--encode out.mp4]
//
// Same CLI and JSON keys as s1metal, plus: upload_kind / readback_ms / barriers in the sequential
// lines. --nv12-out (pipeline) writes the NV12 frames to a file instead of an encoder;
// --encode-only feeds such a file from memory to ffmpeg and reports encode-only throughput.
//
// Memory: inputs (cmds/data/paints/ramps/weights/uniform ring) in DEVICE_LOCAL|HOST_VISIBLE (BAR)
// when available, else plain HOST_VISIBLE system memory; layer pools, root, temps, NV12 in
// DEVICE_LOCAL; root/NV12 readback through a copy into HOST_VISIBLE|HOST_CACHED memory.
// Uniforms: one 64-byte slot per dispatch in a per-frame uniform ring, bound with push descriptors
// (VK_KHR_push_descriptor) at the slot's offset. Barriers: a compute->compute memory barrier
// only before a dispatch that touches a buffer range an earlier dispatch since the last barrier
// wrote (or writes a range one read); --barrier-all puts one between every dispatch (Metal's
// serial-encoder semantics).
#include <vulkan/vulkan.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "capture.h"
#include "image_io.h"
#include "resolve_cpu.h"
#include "strips.h"
#include "filter_plan.h"

using namespace s1;

#define VK(x)                                                                         \
  do {                                                                                \
    VkResult r_ = (x);                                                                \
    if (r_ != VK_SUCCESS) { fprintf(stderr, "%s:%d %s -> %d\n", __FILE__, __LINE__, #x, int(r_)); exit(1); } \
  } while (0)

static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static std::vector<uint32_t> read_spv(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) { fprintf(stderr, "cannot read %s\n", p.c_str()); exit(1); }
  std::stringstream ss; ss << f.rdbuf(); std::string s = ss.str();
  std::vector<uint32_t> v(s.size() / 4); memcpy(v.data(), s.data(), v.size() * 4);
  return v;
}

static float half_to_float(uint16_t h) {
  uint32_t s = uint32_t(h >> 15) << 31, e = (h >> 10) & 31, m = h & 1023, u;
  if (e == 0) {
    if (m == 0) u = s;
    else { e = 113; while (!(m & 1024)) { m <<= 1; e--; } u = s | (e << 23) | ((m & 1023) << 13); }
  } else if (e == 31) u = s | 0x7f800000u | (m << 13);
  else u = s | ((e + 112) << 23) | (m << 13);
  float f; memcpy(&f, &u, 4); return f;
}

struct FilterU { uint32_t w, h, src_off, dst_off, radius, woff, mode, factor, lw, lh, pad0, pad1; float dx, dy, pad2, pad3; float shadow[4]; };
static_assert(sizeof(FilterU) == 80, "FilterU");
constexpr uint32_t kUniformMax = 80;  // largest per-dispatch uniform block (FilterU; GpuUniforms is 64)

enum MemKind { MK_UPLOAD, MK_DEVICE, MK_READBACK };

struct Gpu {
  VkInstance inst = VK_NULL_HANDLE;
  VkPhysicalDevice pd = VK_NULL_HANDLE;
  VkDevice dev = VK_NULL_HANDLE;
  VkQueue q = VK_NULL_HANDLE;
  uint32_t qf = 0;
  VkPhysicalDeviceProperties props{};
  VkPhysicalDeviceMemoryProperties mp{};
  bool has_budget = false;
  PFN_vkCmdPushDescriptorSetKHR push_desc = nullptr;
  VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
  VkPipelineLayout pl = VK_NULL_HANDLE;
  VkPipeline resolve, simple, down, blur_h, blur_v, finish, nv12;
  uint32_t mt[3] = {0, 0, 0};
  bool upload_bar = false;
  uint32_t ubo_stride = 64;
  uint64_t ts_mask = ~0ull;
  size_t live_bytes = 0, peak_bytes = 0;
  double budget_peak_mb = 0;

  uint32_t find_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid = 0) {
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
      if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want && !(mp.memoryTypes[i].propertyFlags & avoid)) return i;
    return UINT32_MAX;
  }

  // Device-local heap usage of this process (VK_EXT_memory_budget), MB; -1 if unavailable.
  double budget_usage_mb() {
    if (!has_budget) return -1;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT b{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    VkPhysicalDeviceMemoryProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, &b};
    vkGetPhysicalDeviceMemoryProperties2(pd, &p2);
    double s = 0;
    for (uint32_t h = 0; h < p2.memoryProperties.memoryHeapCount; h++)
      if (p2.memoryProperties.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) s += double(b.heapUsage[h]);
    s /= 1048576.0;
    budget_peak_mb = std::max(budget_peak_mb, s);
    return s;
  }

  void init() {
    VkApplicationInfo ai{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    ai.pApplicationName = "s1vk"; ai.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &ai;
    VK(vkCreateInstance(&ici, nullptr, &inst));
    uint32_t n = 0; vkEnumeratePhysicalDevices(inst, &n, nullptr);
    std::vector<VkPhysicalDevice> pds(n); vkEnumeratePhysicalDevices(inst, &n, pds.data());
    for (auto p : pds) {  // prefer a discrete GPU
      VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(p, &pp);
      if (pp.apiVersion < VK_API_VERSION_1_3) continue;
      if (!pd || pp.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) pd = p;
    }
    if (!pd) { fprintf(stderr, "no Vulkan 1.3 device\n"); exit(1); }
    vkGetPhysicalDeviceProperties(pd, &props);
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, nullptr);
    std::vector<VkQueueFamilyProperties> qfp(n); vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, qfp.data());
    qf = UINT32_MAX;
    for (uint32_t i = 0; i < n; i++)  // prefer the universal queue (graphics|compute), like Metal's one queue
      if ((qfp[i].queueFlags & VK_QUEUE_COMPUTE_BIT) && (qf == UINT32_MAX || (qfp[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))) qf = i;
    if (qf == UINT32_MAX) { fprintf(stderr, "no compute queue\n"); exit(1); }
    uint32_t vb = qfp[qf].timestampValidBits;
    ts_mask = vb >= 64 ? ~0ull : ((1ull << vb) - 1);
    vkEnumerateDeviceExtensionProperties(pd, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> exts(n); vkEnumerateDeviceExtensionProperties(pd, nullptr, &n, exts.data());
    auto has = [&](const char* e) { for (auto& x : exts) if (!strcmp(x.extensionName, e)) return true; return false; };
    std::vector<const char*> en;
    if (!has(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME)) { fprintf(stderr, "VK_KHR_push_descriptor missing\n"); exit(1); }
    en.push_back(VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME);
    if (has(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) { en.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME); has_budget = true; }
    float prio = 1;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = qf; qci.queueCount = 1; qci.pQueuePriorities = &prio;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    f13.synchronization2 = VK_TRUE;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f13};
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = uint32_t(en.size()); dci.ppEnabledExtensionNames = en.data();
    VK(vkCreateDevice(pd, &dci, nullptr, &dev));
    vkGetDeviceQueue(dev, qf, 0, &q);
    push_desc = (PFN_vkCmdPushDescriptorSetKHR)vkGetDeviceProcAddr(dev, "vkCmdPushDescriptorSetKHR");
    // memory types
    const uint32_t all = ~0u;
    const VkMemoryPropertyFlags HV = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    mt[MK_UPLOAD] = find_type(all, HV | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    upload_bar = mt[MK_UPLOAD] != UINT32_MAX;
    if (!upload_bar) mt[MK_UPLOAD] = find_type(all, HV);
    mt[MK_DEVICE] = find_type(all, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    if (mt[MK_DEVICE] == UINT32_MAX) mt[MK_DEVICE] = find_type(all, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    mt[MK_READBACK] = find_type(all, HV | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    if (mt[MK_READBACK] == UINT32_MAX) mt[MK_READBACK] = find_type(all, HV);
    uint32_t a = uint32_t(props.limits.minUniformBufferOffsetAlignment);
    ubo_stride = (kUniformMax + a - 1) / a * a;
    // one layout for every pipeline: 0 uniform, 1..6 storage (filters use a subset)
    VkDescriptorSetLayoutBinding b[7];
    for (uint32_t i = 0; i < 7; i++)
      b[i] = {i, i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR; dl.bindingCount = 7; dl.pBindings = b;
    VK(vkCreateDescriptorSetLayout(dev, &dl, nullptr, &dsl));
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1; pli.pSetLayouts = &dsl;
    VK(vkCreatePipelineLayout(dev, &pli, nullptr, &pl));
  }

  VkPipeline load(const std::string& path) {  // slangc names every SPIR-V entry point "main"
    std::vector<uint32_t> code = read_spv(path);
    VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = code.size() * 4; smi.pCode = code.data();
    VkShaderModule sm; VK(vkCreateShaderModule(dev, &smi, nullptr, &sm));
    VkComputePipelineCreateInfo cpi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpi.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", nullptr};
    cpi.layout = pl;
    VkPipeline p; VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, nullptr, &p));
    vkDestroyShaderModule(dev, sm, nullptr);
    return p;
  }
};

struct Buf {
  VkBuffer b = VK_NULL_HANDLE;
  VkDeviceMemory m = VK_NULL_HANDLE;
  size_t cap = 0;
  void* map = nullptr;
  MemKind kind = MK_DEVICE;
  void ensure(Gpu& g, size_t bytes) {
    bytes = std::max<size_t>(bytes, 16);
    if (bytes <= cap) return;
    size_t n = std::max(bytes, cap + cap / 2);
    n = (n + 4095) & ~size_t(4095);
    release(g);
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = n;
    bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VK(vkCreateBuffer(g.dev, &bi, nullptr, &b));
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(g.dev, b, &mr);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = g.find_type(mr.memoryTypeBits, g.mp.memoryTypes[g.mt[kind]].propertyFlags);
    VK(vkAllocateMemory(g.dev, &mai, nullptr, &m));
    VK(vkBindBufferMemory(g.dev, b, m, 0));
    if (kind != MK_DEVICE) VK(vkMapMemory(g.dev, m, 0, VK_WHOLE_SIZE, 0, &map));
    cap = mr.size; g.live_bytes += cap; g.peak_bytes = std::max(g.peak_bytes, g.live_bytes);
  }
  void release(Gpu& g) {
    if (!b) return;
    vkDestroyBuffer(g.dev, b, nullptr); vkFreeMemory(g.dev, m, nullptr);
    g.live_bytes -= cap; b = VK_NULL_HANDLE; m = VK_NULL_HANDLE; map = nullptr; cap = 0;
  }
  void* ptr() { return map; }
};

struct Set {  // one in-flight frame's buffers and command state
  Buf cmds, data, paints, ramps, weights, uni;      // upload
  Buf pool1, pool2, root, t1, t2, nv12, dummy;      // device
  Buf rb_root, rb_nv12;                             // readback
  int width = 0, height = 0;
  uint32_t root_words_per_px = 2, root_w = 0, root_h = 0;
  VkCommandPool cp = VK_NULL_HANDLE;
  VkCommandBuffer cb = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  VkQueryPool qp = VK_NULL_HANDLE;
  int barriers = 0, dispatches = 0;
  void init(Gpu& g) {
    for (Buf* b : {&cmds, &data, &paints, &ramps, &weights, &uni}) b->kind = MK_UPLOAD;
    for (Buf* b : {&rb_root, &rb_nv12}) b->kind = MK_READBACK;
    VkCommandPoolCreateInfo cpi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT; cpi.queueFamilyIndex = g.qf;
    VK(vkCreateCommandPool(g.dev, &cpi, nullptr, &cp));
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = cp; cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; cai.commandBufferCount = 1;
    VK(vkAllocateCommandBuffers(g.dev, &cai, &cb));
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK(vkCreateFence(g.dev, &fci, nullptr, &fence));
    VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qpi.queryType = VK_QUERY_TYPE_TIMESTAMP; qpi.queryCount = 3;
    VK(vkCreateQueryPool(g.dev, &qpi, nullptr, &qp));
  }
};

static bool g_no_filter = false, g_exact_filters = false;
static int count_dispatches(const FrameBuffers& fb, bool want_nv12) {
  int n = 0;
  for (int ti : fb.order) n += (fb.targets[ti].filter ? 4 : 0) + 2;
  return n + (want_nv12 ? 1 : 0);
}

static void upload(Gpu& g, Set& s, const FrameBuffers& fb, int fmt, bool want_nv12, bool want_rb, std::vector<float>& wscratch) {
  s.cmds.ensure(g, fb.cmds.size() * 4); memcpy(s.cmds.ptr(), fb.cmds.data(), fb.cmds.size() * 4);
  s.data.ensure(g, fb.data.size() * 4); memcpy(s.data.ptr(), fb.data.data(), fb.data.size() * 4);
  s.paints.ensure(g, fb.paints.size() * sizeof(GpuPaint)); memcpy(s.paints.ptr(), fb.paints.data(), fb.paints.size() * sizeof(GpuPaint));
  s.ramps.ensure(g, fb.ramps.size() * 4); memcpy(s.ramps.ptr(), fb.ramps.data(), fb.ramps.size() * 4);
  s.pool1.ensure(g, size_t(fb.pool_words[1]) * 4);
  s.pool2.ensure(g, size_t(fb.pool_words[2]) * 4);
  const Target& R = fb.targets[0];
  s.root_w = uint32_t(R.x1 - R.x0); s.root_h = uint32_t(R.y1 - R.y0);
  s.root_words_per_px = fmt == 0 ? 2 : 3;
  size_t root_bytes = size_t(s.root_w) * s.root_h * s.root_words_per_px * 4;
  s.root.ensure(g, root_bytes);
  if (want_rb) s.rb_root.ensure(g, root_bytes);
  size_t maxpx = 0;
  wscratch.clear();
  for (int ti : fb.order) {
    const Target& T = fb.targets[ti];
    if (!T.filter) continue;
    FilterPlan P = plan_filter(T, g_exact_filters);
    maxpx = std::max(maxpx, size_t(P.lw) * P.lh);
    gauss_weights(P.sigma_g, P.radius, wscratch);
  }
  s.t1.ensure(g, maxpx * 8); s.t2.ensure(g, maxpx * 8);
  s.weights.ensure(g, wscratch.size() * 4); if (!wscratch.empty()) memcpy(s.weights.ptr(), wscratch.data(), wscratch.size() * 4);
  s.dummy.ensure(g, 64);
  s.uni.ensure(g, size_t(count_dispatches(fb, want_nv12)) * g.ubo_stride);
  s.width = fb.width; s.height = fb.height;
  if (want_nv12) {
    size_t n = size_t(fb.width) * fb.height * 3 / 2;
    s.nv12.ensure(g, n); s.rb_nv12.ensure(g, n);
  }
}

// Records one frame. Hazards are tracked per buffer byte range: a barrier goes in only where a
// dispatch depends on (or overwrites) what an earlier dispatch since the last barrier touched.
struct Recorder {
  // writes sharing a nonzero tag are disjoint by construction (one target's simple/complex tile lists)
  struct Access { VkBuffer b; uint64_t lo, hi; bool write; uint32_t tag = 0; };
  Gpu& g; Set& s; VkCommandBuffer cb;
  bool barrier_all;
  std::vector<Access> pending;
  VkPipeline bound = VK_NULL_HANDLE;
  uint32_t slot = 0;
  Recorder(Gpu& g_, Set& s_, bool ba) : g(g_), s(s_), cb(s_.cb), barrier_all(ba) {}
  void barrier() {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT; mb.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT; mb.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1; di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &di);
    pending.clear(); s.barriers++;
  }
  void dispatch(VkPipeline p, const void* u, uint32_t usz, std::initializer_list<std::pair<uint32_t, Buf*>> binds,
                std::initializer_list<Access> acc, uint32_t gx, uint32_t gy) {
    bool need = barrier_all ? s.dispatches > 0 : false;
    for (const Access& a : acc) for (const Access& q : pending)
      if (a.b == q.b && a.lo < q.hi && q.lo < a.hi && (a.write || q.write) && !(a.tag && a.tag == q.tag)) need = true;
    if (need) barrier();
    for (const Access& a : acc) pending.push_back(a);
    uint32_t off = slot++ * g.ubo_stride;
    memcpy((uint8_t*)s.uni.ptr() + off, u, usz);
    VkDescriptorBufferInfo bi[7]; VkWriteDescriptorSet w[7]; uint32_t n = 0;
    bi[n] = {s.uni.b, off, usz};
    w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, VK_NULL_HANDLE, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi[n], nullptr}; n++;
    for (auto& [bind, buf] : binds) {
      bi[n] = {buf->b, 0, VK_WHOLE_SIZE};
      w[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, VK_NULL_HANDLE, bind, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi[n], nullptr}; n++;
    }
    if (p != bound) { vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p); bound = p; }
    g.push_desc(cb, VK_PIPELINE_BIND_POINT_COMPUTE, g.pl, 0, n, w);
    vkCmdDispatch(cb, gx, gy, 1);
    s.dispatches++;
  }
};

static void transfer_barrier(VkCommandBuffer cb, VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
  VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, ss, sa, ds, da};
  VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
  di.memoryBarrierCount = 1; di.pMemoryBarriers = &mb;
  vkCmdPipelineBarrier2(cb, &di);
}

// Timestamps: 0 frame start, 1 after the last compute dispatch, 2 after the readback copies.
static void record_frame(Gpu& g, Set& s, const FrameBuffers& fb, int fmt, bool want_nv12, bool want_rb, bool barrier_all) {
  VK(vkResetCommandPool(g.dev, s.cp, 0));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  VK(vkBeginCommandBuffer(s.cb, &bi));
  vkCmdResetQueryPool(s.cb, s.qp, 0, 3);
  // this set's previous frame (fenced on the host) wrote pools/root/temps: order those writes first
  transfer_barrier(s.cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
  vkCmdWriteTimestamp2(s.cb, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, s.qp, 0);
  s.barriers = 0; s.dispatches = 0;
  Recorder r(g, s, barrier_all);
  const uint64_t ALL = ~0ull;
  uint32_t woff = 0;
  for (int ti : fb.order) {
    const Target& T = fb.targets[ti];
    GpuUniforms u; memset(&u, 0, sizeof u);
    u.tiles_x = uint32_t(T.tiles_x); u.tiles_y = uint32_t(T.tiles_y);
    u.px_x0 = uint32_t(T.x0); u.px_y0 = uint32_t(T.y0);
    u.tile_base = T.tile_base;
    u.out_offset = ti == 0 ? 0 : T.out_offset;
    u.out_format = ti == 0 ? uint32_t(fmt) : 0;
    u.msaa_bits = fb.msaa_bits;
    if (ti == 0) memcpy(u.init_color, fb.background, 16);
    u.frame_w = uint32_t(fb.width); u.frame_h = uint32_t(fb.height);
    Buf& img = T.depth == 0 ? s.pool1 : T.depth == 1 ? s.pool2 : s.dummy;
    Buf& out = T.depth == 0 ? s.root : T.depth == 1 ? s.pool1 : s.pool2;
    uint32_t w = uint32_t(T.x1 - T.x0), h = uint32_t(T.y1 - T.y0);
    uint64_t wpp = ti == 0 ? s.root_words_per_px : 2;
    uint64_t lo = uint64_t(u.out_offset) * 4, hi = lo + uint64_t(w) * h * wpp * 4;
    uint32_t tag = uint32_t(ti) + 1;
    auto resolve = [&](VkPipeline p, uint32_t gx, uint32_t gy) {
      r.dispatch(p, &u, sizeof u, {{1, &s.cmds}, {2, &s.data}, {3, &s.paints}, {4, &s.ramps}, {5, &img}, {6, &out}},
                 {{img.b, 0, ALL, false}, {out.b, lo, hi, true, tag}}, gx, gy);
    };
    // workgroup = (wide_w, 4, 64 / wide_w): one wide tile per 32-thread slice (local size is in the shader)
    const uint32_t tpw = 64 / uint32_t(fb.wide_w);
    auto dispatch_list = [&](VkPipeline p, uint32_t base, uint32_t n) {  // 1D list of wide tiles
      if (n == 0) return;
      u.list_base = base; u.pad1 = n;
      uint32_t groups = (n + tpw - 1) / tpw;
      resolve(p, std::min<uint32_t>(groups, 65535), (groups + 65534) / 65535);
    };
    if (fb.mode == Mode::Analytic) {
      u.list_base = 0xFFFFFFFFu;
      resolve(g.simple, (uint32_t(T.tiles_x) + tpw - 1) / tpw, uint32_t(T.tiles_y));
    } else {
      dispatch_list(g.simple, T.simple_base, T.n_simple);
      dispatch_list(g.resolve, T.complex_base, T.n_complex);
    }
    if (T.filter && !g_no_filter) {
      FilterPlan P = plan_filter(T, g_exact_filters);
      FilterU f; memset(&f, 0, sizeof f);
      f.w = uint32_t(P.w); f.h = uint32_t(P.h); f.lw = uint32_t(P.lw); f.lh = uint32_t(P.lh);
      f.factor = uint32_t(P.factor); f.radius = uint32_t(P.radius); f.woff = woff; f.mode = T.filter == 1 ? 0 : 1;
      f.dx = T.dx_px; f.dy = T.dy_px; memcpy(f.shadow, T.shadow, 16);
      uint32_t lgx = (P.lw + 63) / 64, lgy = (P.lh + 3) / 4, gx = (P.w + 63) / 64, gy = (P.h + 3) / 4;
      auto pass = [&](VkPipeline p, Buf& src, uint32_t so, uint64_t slo, uint64_t shi, Buf& dst, uint32_t dof, uint64_t dlo, uint64_t dhi, uint32_t x, uint32_t y) {
        f.src_off = so; f.dst_off = dof;
        r.dispatch(p, &f, sizeof f, {{1, &src}, {2, &s.weights}, {3, &dst}}, {{src.b, slo, shi, false}, {dst.b, dlo, dhi, true}}, x, y);
      };
      pass(g.down, out, T.out_offset, lo, hi, s.t1, 0, 0, ALL, lgx, lgy);     // pool -> t1 (decimated)
      pass(g.blur_h, s.t1, 0, 0, ALL, s.t2, 0, 0, ALL, lgx, lgy);             // t1 -> t2
      pass(g.blur_v, s.t2, 0, 0, ALL, s.t1, 0, 0, ALL, lgx, lgy);             // t2 -> t1
      pass(g.finish, s.t1, 0, 0, ALL, out, T.out_offset, lo, hi, gx, gy);     // t1 (+ content) -> pool
      woff += uint32_t(2 * P.radius + 1);
    }
  }
  if (want_nv12) {
    FilterU f; memset(&f, 0, sizeof f);
    f.w = uint32_t(fb.width); f.h = uint32_t(fb.height); f.radius = s.root_words_per_px; f.lw = s.root_w;
    r.dispatch(g.nv12, &f, sizeof f, {{1, &s.root}, {2, &s.weights}, {3, &s.nv12}}, {{s.root.b, 0, ALL, false}, {s.nv12.b, 0, ALL, true}},
               (fb.width / 4 + 63) / 64, (fb.height / 2 + 3) / 4);
  }
  vkCmdWriteTimestamp2(s.cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, s.qp, 1);
  if (want_rb || want_nv12) {
    transfer_barrier(s.cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    if (want_rb) { VkBufferCopy c{0, 0, size_t(s.root_w) * s.root_h * s.root_words_per_px * 4}; vkCmdCopyBuffer(s.cb, s.root.b, s.rb_root.b, 1, &c); }
    if (want_nv12) { VkBufferCopy c{0, 0, size_t(fb.width) * fb.height * 3 / 2}; vkCmdCopyBuffer(s.cb, s.nv12.b, s.rb_nv12.b, 1, &c); }
    transfer_barrier(s.cb, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
  }
  vkCmdWriteTimestamp2(s.cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s.qp, 2);
  VK(vkEndCommandBuffer(s.cb));
}

static void submit(Gpu& g, Set& s) {
  VK(vkResetFences(g.dev, 1, &s.fence));
  VkCommandBufferSubmitInfo cbi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, nullptr, s.cb, 0};
  VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
  si.commandBufferInfoCount = 1; si.pCommandBufferInfos = &cbi;
  VK(vkQueueSubmit2(g.q, 1, &si, s.fence));
}

// GPU ms of the compute work (ts0..ts1) and of the readback copies (ts1..ts2).
static void gpu_times(Gpu& g, Set& s, double& render_ms, double& copy_ms) {
  uint64_t t[3];
  VK(vkGetQueryPoolResults(g.dev, s.qp, 0, 3, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
  double p = g.props.limits.timestampPeriod * 1e-6;
  render_ms = double((t[1] - t[0]) & g.ts_mask) * p;
  copy_ms = double((t[2] - t[1]) & g.ts_mask) * p;
}

static void readback(Set& s, const FrameBuffers& fb, int fmt, std::vector<float>& rgba, std::vector<float>& b4) {
  rgba.assign(size_t(fb.width) * fb.height * 4, 0); b4.assign(rgba.size(), 0);
  const uint32_t* p = (const uint32_t*)s.rb_root.ptr();
  auto un8 = [](uint32_t v, float* c) { for (int i = 0; i < 4; i++) c[i] = float((v >> (8 * i)) & 255) / 255.f; };
  for (int y = 0; y < fb.height; y++) for (int x = 0; x < fb.width; x++) {
    size_t i = size_t(y) * s.root_w + x, o = (size_t(y) * fb.width + x) * 4;
    if (fmt == 0) { un8(p[2 * i], &rgba[o]); un8(p[2 * i + 1], &b4[o]); }
    else {
      uint32_t a = p[3 * i], b = p[3 * i + 1];
      rgba[o] = half_to_float(uint16_t(a)); rgba[o + 1] = half_to_float(uint16_t(a >> 16));
      rgba[o + 2] = half_to_float(uint16_t(b)); rgba[o + 3] = half_to_float(uint16_t(b >> 16));
      un8(p[3 * i + 2], &b4[o]);
    }
  }
}

static std::string ffmpeg_cmd(const std::string& ffmpeg, const std::string& encoder, int W, int H, double fps, const std::string& out) {
  std::string args;
  if (encoder == "hevc_nvenc") args = "-c:v hevc_nvenc -preset p4 -tune hq -rc vbr -cq 23 -b:v 0 -tag:v hvc1";
  else if (encoder == "av1_nvenc") args = "-c:v av1_nvenc -preset p4 -tune hq -rc vbr -cq 30 -b:v 0";
  else if (encoder == "hevc_videotoolbox") args = "-c:v hevc_videotoolbox -q:v 65 -tag:v hvc1";
  else args = "-c:v " + encoder;
  char cmd[1024];
  snprintf(cmd, sizeof cmd, "%s -loglevel error -y -f rawvideo -pix_fmt nv12 -s %dx%d -r %g -i - %s %s",
           ffmpeg.c_str(), W, H, fps, args.c_str(), out.c_str());
  return cmd;
}

// Encode-only throughput: the NV12 frames of a file, held in memory, piped to ffmpeg.
static int encode_only(const std::string& path, int W, int H, double fps, int repeat, const std::string& ffmpeg,
                       const std::string& encoder, const std::string& out) {
  std::ifstream f(path, std::ios::binary);
  if (!f) { fprintf(stderr, "cannot read %s\n", path.c_str()); return 1; }
  std::stringstream ss; ss << f.rdbuf(); std::string buf = ss.str();
  size_t fsz = size_t(W) * H * 3 / 2, nf = buf.size() / fsz;
  if (!nf) { fprintf(stderr, "no frames\n"); return 1; }
  std::string cmd = ffmpeg_cmd(ffmpeg, encoder, W, H, fps, out);
  double t0 = now_ms();
  FILE* ff = popen(cmd.c_str(), "w");
  for (int r = 0; r < repeat; r++) for (size_t i = 0; i < nf; i++) fwrite(buf.data() + i * fsz, 1, fsz, ff);
  int rc = pclose(ff);
  double t1 = now_ms();
  int n = int(nf) * repeat;
  printf("{\"encode_only\":true,\"encoder\":\"%s\",\"width\":%d,\"height\":%d,\"frames\":%d,\"fps\":%.2f,\"ms_per_frame\":%.3f,\"rc\":%d}\n",
         encoder.c_str(), W, H, n, n / ((t1 - t0) / 1000.0), (t1 - t0) / n, rc);
  return rc != 0;
}

int main(int argc, char** argv) {
  std::string file, capin, out, shaders, encode_path, nv12_out, enc_only;
  std::string ffmpeg = "ffmpeg", encoder = "hevc_nvenc";
  int f0 = 0, f1 = 1, kf = 6, repeat = 1, fmt = 0, eW = 0, eH = 0;
  float scale = 1;
  double efps = 30;
  bool verify = false, pipeline = false, barrier_all = false;
  int gpu_repeat = 0;
  Config cfg;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&]() { if (i + 1 >= argc) { fprintf(stderr, "missing value for %s\n", a.c_str()); exit(2); } return std::string(argv[++i]); };
    if (a == "--frames") { std::string v = next(); auto c = v.find(':'); f0 = atoi(v.substr(0, c).c_str()); f1 = c == std::string::npos ? f0 + 1 : atoi(v.substr(c + 1).c_str()); }
    else if (a == "--scale") scale = float(atof(next().c_str()));
    else if (a == "--mode") { std::string m = next(); cfg.mode = m == "mask" ? Mode::Mask : m == "hybrid" ? Mode::Hybrid : Mode::Analytic; }
    else if (a == "--samples") cfg.samples = atoi(next().c_str());
    else if (a == "--kf") kf = atoi(next().c_str());
    else if (a == "--threads") cfg.threads = atoi(next().c_str());
    else if (a == "--wide") cfg.wide_w = atoi(next().c_str());
    else if (a == "--repeat") repeat = atoi(next().c_str());
    else if (a == "--out") out = next();
    else if (a == "--shaders") shaders = next();
    else if (a == "--capture-in") capin = next();
    else if (a == "--verify") verify = true;
    else if (a == "--pipeline") pipeline = true;
    else if (a == "--encode") encode_path = next();
    else if (a == "--encoder") encoder = next();
    else if (a == "--ffmpeg") ffmpeg = next();
    else if (a == "--nv12-out") nv12_out = next();
    else if (a == "--encode-only") enc_only = next();
    else if (a == "--size") { std::string v = next(); sscanf(v.c_str(), "%dx%d", &eW, &eH); }
    else if (a == "--fps") efps = atof(next().c_str());
    else if (a == "--fmt") fmt = atoi(next().c_str());
    else if (a == "--barrier-all") barrier_all = true;
    else if (a == "--gpu-repeat") gpu_repeat = atoi(next().c_str());
    else if (a == "--no-filter") g_no_filter = true;
    else if (a == "--exact-filters") g_exact_filters = true;
    else if (a[0] != '-') file = a;
    else { fprintf(stderr, "unknown option %s\n", a.c_str()); return 2; }
  }
  if (!enc_only.empty()) return encode_only(enc_only, eW, eH, efps, repeat, ffmpeg, encoder, encode_path.empty() ? "-f null -" : encode_path);

  Gpu g;
  g.init();
  std::string variant;
  if (!capin.empty()) {
    FrameBuffers t = read_capture(capin);
    cfg.mode = t.mode; cfg.samples = t.samples; cfg.wide_w = t.wide_w;
  }
  std::string ns = std::to_string(cfg.samples == 256 ? 256 : 64);
  std::string wsuf = "_w" + std::to_string(cfg.wide_w) + ".spv";
  variant = "resolve_s" + ns + "_k" + std::to_string(kf) + wsuf;
  g.resolve = g.load(shaders + "/" + variant);
  g.simple = g.load(shaders + "/resolve_simple_s" + ns + wsuf);
  g.down = g.load(shaders + "/down.spv");
  g.blur_h = g.load(shaders + "/blur_h.spv");
  g.blur_v = g.load(shaders + "/blur_v.spv");
  g.finish = g.load(shaders + "/finish.spv");
  g.nv12 = g.load(shaders + "/to_nv12.spv");
  const char* upload_kind = g.upload_bar ? "bar" : "host";

  std::unique_ptr<pdl::DisplayList> dl;
  std::unique_ptr<StripBuilder> sb;
  if (capin.empty()) {
    dl.reset(new pdl::DisplayList(pdl::load(file)));
    if (f1 > int(dl->frame_count)) f1 = int(dl->frame_count);
    sb.reset(new StripBuilder(*dl, cfg));
  } else { f0 = 0; f1 = 1; }
  ThreadPool* tp = sb ? &sb->pool() : nullptr;
  std::unique_ptr<ThreadPool> own_pool;
  if (!tp) { own_pool.reset(new ThreadPool(0)); tp = own_pool.get(); }

  std::vector<float> wscratch;
  if (!pipeline) {
    Set s; s.init(g);
    FrameBuffers fb;
    bool want_nv12 = !encode_path.empty(), want_rb = verify || !out.empty();
    for (int f = f0; f < f1; f++) {
      double strip_best = 1e30, up_best = 1e30, gpu_best = 1e30, wall_best = 1e30, copy_best = 1e30;
      std::vector<double> gpus;
      for (int r = 0; r < repeat; r++) {
        double t0 = now_ms();
        if (capin.empty()) sb->build(f, scale, fb); else fb = read_capture(capin);
        double t1 = now_ms();
        upload(g, s, fb, fmt, want_nv12, want_rb, wscratch);
        double t2 = now_ms();
        record_frame(g, s, fb, fmt, want_nv12, want_rb, barrier_all);
        submit(g, s);
        VK(vkWaitForFences(g.dev, 1, &s.fence, VK_TRUE, UINT64_MAX));
        double t3 = now_ms();
        double gms, cms; gpu_times(g, s, gms, cms);
        strip_best = std::min(strip_best, capin.empty() ? fb.t_total_ms : t1 - t0);
        up_best = std::min(up_best, t2 - t1);
        gpu_best = std::min(gpu_best, gms); gpus.push_back(gms);
        copy_best = std::min(copy_best, cms);
        wall_best = std::min(wall_best, t3 - t0);
      }
      std::sort(gpus.begin(), gpus.end());
      // --gpu-repeat N: resubmit the last recorded frame N times back to back, so the GPU is busy and
      // its clock is not lowered by the driver's idle policy (sequential mode leaves the GPU mostly idle)
      std::vector<double> hot;
      for (int k = 0; k < gpu_repeat; k++) {
        submit(g, s);
        VK(vkWaitForFences(g.dev, 1, &s.fence, VK_TRUE, UINT64_MAX));
        double gms, cms; gpu_times(g, s, gms, cms); hot.push_back(gms);
      }
      std::sort(hot.begin(), hot.end());
      double budget = g.budget_usage_mb();
      printf("{\"frame\":%d,\"scale\":%g,\"mode\":\"%s\",\"samples\":%d,\"kf\":%d,\"strip_ms\":%.3f,\"upload_ms\":%.3f,"
             "\"gpu_ms_min\":%.3f,\"gpu_ms_med\":%.3f,\"gpu_ms_max\":%.3f,\"wall_ms\":%.3f,\"targets\":%zu,\"gpu_peak_mb\":%.1f,"
             "\"cmd_mb\":%.2f,\"data_mb\":%.2f,\"mask_px\":%llu,\"alpha_px\":%llu,\"device_alloc_mb\":%.1f,"
             "\"complex_tiles\":%llu,\"tiles\":%llu,\"wide_w\":%d,\"threads\":%d,\"upload_kind\":\"%s\",\"readback_ms\":%.3f,\"dispatches\":%d,\"barriers\":%d",
             f, scale, mode_name(cfg.mode), cfg.samples, kf, strip_best, up_best, gpu_best, gpus[gpus.size() / 2], gpus.back(),
             wall_best, fb.targets.size(), g.peak_bytes / 1048576.0, fb.cmds.size() * 4 / 1048576.0, fb.data.size() * 4 / 1048576.0,
             (unsigned long long)fb.n_mask_px, (unsigned long long)fb.n_alpha_px, budget,
             (unsigned long long)fb.n_complex_tiles, (unsigned long long)fb.n_tiles, fb.wide_w, tp->size(), upload_kind,
             (want_rb || want_nv12) ? copy_best : 0.0, s.dispatches, s.barriers);
      if (!hot.empty()) printf(",\"gpu_hot_ms_min\":%.3f,\"gpu_hot_ms_med\":%.3f,\"gpu_hot_n\":%zu", hot[0], hot[hot.size() / 2], hot.size());
      if (want_rb) {
        std::vector<float> rgba, b4;
        readback(s, fb, fmt, rgba, b4);
        if (!out.empty()) {
          char suf[32]; snprintf(suf, sizeof suf, "_f%d", f);
          write_f32(out + suf + ".f32", rgba); write_f32(out + suf + ".b4.f32", b4);
          write_png(out + suf + ".png", rgba, fb.width, fb.height);
        }
        if (verify) {
          std::vector<float> c, cb4; uint64_t ovf = 0;
          resolve_frame_cpu(fb, kf, c, cb4, &ovf, tp, g_exact_filters);
          int tw = fb.targets[0].x1 - fb.targets[0].x0;
          double maxd = 0, maxb = 0; size_t ndiff = 0;
          for (int y = 0; y < fb.height; y++) for (int x = 0; x < fb.width; x++) for (int k = 0; k < 4; k++) {
            float a = rgba[(size_t(y) * fb.width + x) * 4 + k], b = c[(size_t(y) * tw + x) * 4 + k];
            double d = std::fabs(std::round(a * 255) - std::round(b * 255));
            if (fmt == 1) d = std::fabs(a - b) * 255;
            maxd = std::max(maxd, d); if (d >= 1) ndiff++;
            double db = std::fabs(std::round(b4[(size_t(y) * fb.width + x) * 4 + k] * 255) - std::round(cb4[(size_t(y) * tw + x) * 4 + k] * 255));
            maxb = std::max(maxb, db);
          }
          printf(",\"verify_max_code_diff\":%.2f,\"verify_ndiff\":%zu,\"verify_b4_max_diff\":%.0f,\"cpu_overflows\":%llu", maxd, ndiff, maxb, (unsigned long long)ovf);
        }
      }
      printf("}\n");
      fflush(stdout);
    }
    return 0;
  }

  // ---------------- pipelined throughput (CPU strips || GPU || encoder)
  if (!sb) { fprintf(stderr, "--pipeline needs a .pdl input\n"); return 2; }
  const int NSET = 3;
  Set sets[NSET];
  for (auto& s : sets) s.init(g);
  FrameBuffers fbs[NSET];
  std::mutex fm; std::condition_variable fcv; int free_sets = NSET;          // sets the CPU may fill
  struct Flight { int si, fi; };
  std::mutex im; std::condition_variable icv; std::deque<Flight> inflight; bool ended = false;
  FILE* ff = nullptr;
  std::mutex qm; std::condition_variable qcv; std::deque<std::vector<uint8_t>> q; bool done = false;
  std::thread writer;
  bool enc_on = !encode_path.empty() || !nv12_out.empty();
  if (enc_on) {
    int W = int(std::lround(dl->width * scale)), H = int(std::lround(dl->height * scale));
    if (!nv12_out.empty()) ff = fopen(nv12_out.c_str(), "wb");
    else ff = popen(ffmpeg_cmd(ffmpeg, encoder, W, H, dl->fps, encode_path).c_str(), "w");
    if (!ff) { fprintf(stderr, "cannot open encoder output\n"); return 1; }
    writer = std::thread([&] {
      for (;;) {
        std::vector<uint8_t> v;
        { std::unique_lock<std::mutex> l(qm); qcv.wait(l, [&] { return !q.empty() || done; }); if (q.empty()) return; v.swap(q.front()); q.pop_front(); }
        fwrite(v.data(), 1, v.size(), ff);
      }
    });
  }
  std::vector<double> gpu_ms(f1 - f0, 0);
  // completion thread: retires frames in submission order (Metal's completed handler)
  std::thread completer([&] {
    for (;;) {
      Flight fl;
      { std::unique_lock<std::mutex> l(im); icv.wait(l, [&] { return !inflight.empty() || ended; }); if (inflight.empty()) return; fl = inflight.front(); inflight.pop_front(); }
      Set& s = sets[fl.si];
      VK(vkWaitForFences(g.dev, 1, &s.fence, VK_TRUE, UINT64_MAX));
      double gms, cms; gpu_times(g, s, gms, cms);
      gpu_ms[fl.fi] = gms;
      if (enc_on) {
        size_t n = size_t(s.width) * s.height * 3 / 2;
        std::vector<uint8_t> v((uint8_t*)s.rb_nv12.ptr(), (uint8_t*)s.rb_nv12.ptr() + n);
        { std::lock_guard<std::mutex> l(qm); q.push_back(std::move(v)); }
        qcv.notify_one();
      }
      { std::lock_guard<std::mutex> l(fm); free_sets++; }
      fcv.notify_one();
    }
  });
  double t_start = now_ms(), strip_sum = 0, gpu_sum = 0;
  int nframes = 0;
  for (int it = 0; it < repeat; it++) {
    for (int f = f0; f < f1; f++, nframes++) {
      { std::unique_lock<std::mutex> l(fm); fcv.wait(l, [&] { return free_sets > 0; }); free_sets--; }
      int si = nframes % NSET;
      sb->build(f, scale, fbs[si]);
      strip_sum += fbs[si].t_total_ms;
      upload(g, sets[si], fbs[si], fmt, enc_on, false, wscratch);
      record_frame(g, sets[si], fbs[si], fmt, enc_on, false, barrier_all);
      submit(g, sets[si]);
      { std::lock_guard<std::mutex> l(im); inflight.push_back({si, f - f0}); }
      icv.notify_one();
    }
  }
  { std::unique_lock<std::mutex> l(fm); fcv.wait(l, [&] { return free_sets == NSET; }); }
  double t_render = now_ms();
  { std::lock_guard<std::mutex> l(im); ended = true; } icv.notify_all();
  completer.join();
  if (ff) {
    { std::lock_guard<std::mutex> l(qm); done = true; } qcv.notify_all();
    writer.join();
    if (!nv12_out.empty()) fclose(ff); else pclose(ff);
  }
  double t_end = now_ms();
  for (double v : gpu_ms) gpu_sum += v;
  g.budget_usage_mb();
  printf("{\"pipeline\":true,\"frames\":%d,\"scale\":%g,\"mode\":\"%s\",\"samples\":%d,\"kf\":%d,\"render_fps\":%.2f,"
         "\"render_ms_per_frame\":%.3f,\"e2e_fps\":%.2f,\"strip_ms_mean\":%.3f,\"gpu_ms_mean_last_pass\":%.3f,\"gpu_peak_mb\":%.1f,\"encode\":%s,"
         "\"threads\":%d,\"encoder\":\"%s\",\"device_alloc_mb\":%.1f,\"wide_w\":%d}\n",
         nframes, scale, mode_name(cfg.mode), cfg.samples, kf, nframes / ((t_render - t_start) / 1000.0), (t_render - t_start) / nframes,
         nframes / ((t_end - t_start) / 1000.0), strip_sum / nframes, gpu_sum / (f1 - f0), g.peak_bytes / 1048576.0,
         !encode_path.empty() ? "true" : "false", tp->size(), !encode_path.empty() ? encoder.c_str() : (nv12_out.empty() ? "" : "nv12-file"),
         g.budget_peak_mb, cfg.wide_w);
  return 0;
}
