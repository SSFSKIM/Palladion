// pld-rays: a frame's moments (moments.cpp) drawn with nothing of the engine: the exact picture, edges with samples from
// rays, and the tiles that need both views with rays of their own moment and place. Pictures as floats, and each pass's time.
//
//   pld-rays FILE WIDTH HEIGHT OUT COMMAND...
//
//   facts                       the device: what it says of rays that move with time, clusters, swept spheres
//   truth:MOMENTS,PLACES[,STEP] the exact picture: PLACES places at each of MOMENTS moments (of STEP alone if given)
//   agree[:STEP]                rays against the raster's numbers at its own places
//   edge:NAME,SAMPLES,RAYS,NEAR,STEP   one instant; RAYS more at pixels whose samples see several surfaces (NEAR: or beside one)
//   look:NAME,VIEWS,PLACES,UNDER,HIDDEN,PATH[,CONTRAST]   the tiles of TILES looked up in VIEWS views (1: in the middle; 2: at 1/4 and 3/4)
//                               with PLACES places a pixel (4; 8, 16: 4, 12 by rays at edges, CONTRAST: where colours differ by so much, OKLab x 100; 64: a sum of rasters, not timed); UNDER rays
//                               a pixel for the layer under the first; at most HIDDEN rays a pixel at the instants that nothing shows;
//                               PATH: line (straight in the picture, as the engine), three (poses at 0, 1/2 and 1) or exact;
//                               with a + behind it each thing is followed by itself (BYTHING), else as the engine searches
//   blur:NAME,RAYS,HOW,FIRST,STAY,BASE the tiles of TILES; BASE: so many rays at first, the rest where they met several things; HOW: m8, m8xK (K structures of 8 moments) or motion (the driver's)
// Environment: TILES (a file of x | y << 16), TIMED (seconds of timing for each arm, 0: none), REPEAT, MARGIN (px drawn on each side beyond the picture), BAKED=1 (all that stands
// still in one structure), SLANGC, SHADERS. A picture is OUT.NAME.f16: RGBA16F twice, W x H each: display-linear light, then
// radiance and its share; the truth's are 32-bit floats (.f32). One JSON object a line on standard output.
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using U = std::uint32_t;
using Address = VkDeviceAddress;
namespace {
[[noreturn]] void fail(const std::string& why) { throw std::runtime_error(why); }
void check(VkResult r, const char* what) { if (r != VK_SUCCESS) fail(std::string(what) + ": " + std::to_string(r)); }
#define VK(x) check(x, #x)
std::string env(const char* n, const char* other = "") { const char* v = std::getenv(n); return v ? v : other; }

// ---- the file ------------------------------------------------------------------------------------------------------------
struct Step { float camPos[4], camBack[4], env[4], lightDir[8][4], lightE[8][4], background[4]; U size[4], band[4]; };
struct Camera { float origin[3], perspective, ahead[3]; U width; float across[3]; U height; float down[3], pixel; };
struct Rec { float mvp[16], model[16], normal[12], base[4], emission[4], params[4]; U meta[4]; };
struct Matrix { float r[3][4]; };
struct Clip { float r[4][4]; };
struct Mesh { std::vector<float> v; std::vector<U> i; U each = 0; bool bends = false; };  // bends: `each` vertices at every step
struct Draw { U rec, mesh, flags, first, chunk, pad[3]; };
static_assert(sizeof(Step) == 352 && sizeof(Camera) == 64 && sizeof(Rec) == 240 && sizeof(Draw) == 32);
struct Frame {
  U width, height, steps, look, lamps;
  std::vector<Step> uniforms;
  std::vector<Camera> cameras;
  std::vector<std::array<float, 2>> depths;
  std::vector<Rec> recs;
  std::vector<Draw> draws;
  std::vector<Matrix> matrices;
  std::vector<Mesh> meshes;
  explicit Frame(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const auto get = [&](void* p, std::size_t n) { if (!in.read(static_cast<char*>(p), std::streamsize(n))) fail("short file " + path); };
    U h[16];
    get(h, sizeof h);
    if (h[0] != 0x4d444c50) fail("not a file of moments");
    width = h[2], height = h[3], steps = h[4], look = h[8], lamps = h[9];
    uniforms.resize(steps), cameras.resize(steps), depths.resize(steps), recs.resize(h[5]), draws.resize(h[6]), meshes.resize(h[7]), matrices.resize(h[10]);
    get(uniforms.data(), steps * sizeof(Step)), get(cameras.data(), steps * sizeof(Camera)), get(depths.data(), steps * 8), get(recs.data(), recs.size() * sizeof(Rec));
    std::vector<std::array<U, 4>> d(draws.size());
    get(d.data(), d.size() * 16), get(matrices.data(), matrices.size() * sizeof(Matrix));
    for (std::size_t k = 0; k < d.size(); ++k) draws[k] = {d[k][0], d[k][1], d[k][2], d[k][3], 0, {}};
    for (Mesh& m : meshes) {
      U n[2];
      get(n, 8), m.bends = n[0] >> 31, m.each = n[0] & 0x7fffffffu, m.v.resize(std::size_t(m.each) * (m.bends ? steps : 1) * 6), m.i.resize(n[1]);
      get(m.v.data(), m.v.size() * 4), get(m.i.data(), m.i.size() * 4);
    }
    for (Draw& d_ : draws) d_.pad[0] = meshes[d_.mesh].each;
  }
  void resize(U w, U h) {  // the same picture in other pixels
    for (Camera& c : cameras) {
      for (int a = 0; a < 3; ++a) c.across[a] *= float(width) / float(w), c.down[a] *= float(height) / float(h);
      c.pixel *= float(height) / float(h), c.width = w, c.height = h;
    }
    width = w, height = h;
  }
  U margin = 0;  // px on each side that no picture shows, for what comes in while the shutter is open; whole tiles
  void pad(U m) {
    margin = m / 16 * 16;
    for (Camera& c : cameras) {
      for (int a = 0; a < 3; ++a) (c.perspective != 0 ? c.ahead : c.origin)[a] -= float(margin) * (c.across[a] + c.down[a]);
      c.width = width + 2 * margin, c.height = height + 2 * margin;
    }
    width += 2 * margin, height += 2 * margin;
  }
  // World to clip, y up, as the camera's lines run: a line's parameter is the clip space's w.
  Clip clip(U s) const {
    const Camera& c = cameras[s];
    double m[3][3], inv[3][3];
    for (int a = 0; a < 3; ++a) m[a][0] = c.across[a], m[a][1] = c.down[a], m[a][2] = c.ahead[a];
    const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) {
        const int a = (j + 1) % 3, b = (j + 2) % 3, e = (i + 1) % 3, f = (i + 2) % 3;
        inv[i][j] = (m[a][e] * m[b][f] - m[a][f] * m[b][e]) / det;
      }
    double row[3][4];
    for (int i = 0; i < 3; ++i) {
      row[i][3] = 0;
      for (int a = 0; a < 3; ++a) row[i][a] = inv[i][a], row[i][3] -= inv[i][a] * c.origin[a];
    }
    Clip o{};
    const bool deep = c.perspective != 0;
    const double* one[2] = {row[2], nullptr};
    for (int k = 0; k < 4; ++k) {
      const double w = deep ? one[0][k] : (k == 3 ? 1. : 0.);
      o.r[0][k] = float(2 * row[0][k] / width - w), o.r[1][k] = float(w - 2 * row[1][k] / height);
      o.r[2][k] = float(deep ? depths[s][0] * row[2][k] + (k == 3 ? depths[s][1] : 0.) : depths[s][1] * row[2][k] + (k == 3 ? depths[s][0] : 0.));
      o.r[3][k] = float(w);
    }
    return o;
  }
};

// ---- the device ------------------------------------------------------------------------------------------------------------
struct Buffer { VkBuffer b = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; Address a = 0; void* p = nullptr; std::size_t n = 0; };
struct Image { VkImage i = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; VkImageView v = VK_NULL_HANDLE; VkFormat f = VK_FORMAT_UNDEFINED; U w = 0, h = 0, samples = 1; std::size_t bytes = 0; };
struct Structure { VkAccelerationStructureKHR s = VK_NULL_HANDLE; Buffer memory; Address a = 0; std::size_t scratch = 0; };

#define DEVICE_CALLS(X) X(vkCreateAccelerationStructureKHR) X(vkGetAccelerationStructureBuildSizesKHR) X(vkCmdBuildAccelerationStructuresKHR) \
  X(vkGetAccelerationStructureDeviceAddressKHR) X(vkCreateRayTracingPipelinesKHR) X(vkGetRayTracingShaderGroupHandlesKHR) X(vkCmdTraceRaysKHR)

struct Gpu {
  VkInstance instance; VkPhysicalDevice physical; VkDevice device; VkQueue queue; U family = 0;
  VkPhysicalDeviceMemoryProperties memory; float period = 1; bool motion = false; U handle = 32, base = 64;
  VkCommandPool pool; VkDescriptorSetLayout layout; VkPipelineLayout pipes; VkDescriptorPool sets; VkDescriptorSet set;
  std::vector<std::string> extensions;
#define X(n) PFN_##n n = nullptr;
  DEVICE_CALLS(X)
#undef X

  Gpu() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "pld-rays", 1, nullptr, 0, VK_API_VERSION_1_4};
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
    period = props.limits.timestampPeriod;
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> ext(n);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, ext.data());
    for (auto& e : ext) extensions.push_back(e.extensionName);
    motion = has("VK_NV_ray_tracing_motion_blur");
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> q(n);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, q.data());
    for (family = 0; !(q[family].queueFlags & VK_QUEUE_GRAPHICS_BIT);) ++family;
    vkGetPhysicalDeviceMemoryProperties(physical, &memory);

    VkPhysicalDeviceRayTracingMotionBlurFeaturesNV mo{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_MOTION_BLUR_FEATURES_NV};
    VkPhysicalDeviceRayTracingPipelineFeaturesKHR rp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR, motion ? &mo : nullptr};
    VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, &rp};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rq};
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &as};
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13};
    VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11};
    vkGetPhysicalDeviceFeatures2(physical, &f);
    motion = motion && mo.rayTracingMotionBlur && rp.rayTracingPipeline;
    indirect_motion = mo.rayTracingMotionBlurPipelineTraceRaysIndirect;
    VkPhysicalDeviceRayTracingPipelinePropertiesKHR rpp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &rpp};
    vkGetPhysicalDeviceProperties2(physical, &p2);
    handle = std::max(rpp.shaderGroupHandleSize, rpp.shaderGroupHandleAlignment), base = std::max(rpp.shaderGroupBaseAlignment, 64u);
    std::vector<const char*> on{"VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations"};
    if (rp.rayTracingPipeline) on.push_back("VK_KHR_ray_tracing_pipeline");
    if (motion) on.push_back("VK_NV_ray_tracing_motion_blur");
    else rq.pNext = rp.rayTracingPipeline ? &rp : nullptr, rp.pNext = nullptr;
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
    const VkDescriptorType sampled = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, storage = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    std::vector<VkDescriptorSetLayoutBinding> b{{0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 32, VK_SHADER_STAGE_ALL, nullptr}, {1, sampled, 2, VK_SHADER_STAGE_ALL, nullptr}, {2, sampled, 1, VK_SHADER_STAGE_ALL, nullptr}};
    for (U k = 3; k < 14; ++k) b.push_back({k, storage, 1, VK_SHADER_STAGE_ALL, nullptr});
    VkSamplerCreateInfo point{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    point.addressModeU = point.addressModeV = point.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSampler nearest;
    VK(vkCreateSampler(device, &point, nullptr, &nearest));
    b.push_back({14, sampled, 3, VK_SHADER_STAGE_ALL, nullptr}), b.push_back({15, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL, &nearest});
    std::vector<VkDescriptorBindingFlags> flags(b.size(), VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT);
    VkDescriptorSetLayoutBindingFlagsCreateInfo bf{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, U(flags.size()), flags.data()};
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bf, 0, U(b.size()), b.data()};
    VK(vkCreateDescriptorSetLayout(device, &lci, nullptr, &layout));
    VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, 48};
    VkPipelineLayoutCreateInfo plc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &layout, 1, &range};
    VK(vkCreatePipelineLayout(device, &plc, nullptr, &pipes));
    VkDescriptorPoolSize ps[] = {{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 32}, {sampled, 6}, {storage, 11}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
    VkDescriptorPoolCreateInfo dpc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 1, 4, ps};
    VK(vkCreateDescriptorPool(device, &dpc, nullptr, &sets));
    VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, sets, 1, &layout};
    VK(vkAllocateDescriptorSets(device, &sa, &set));
  }
  bool indirect_motion = false;
  bool has(const std::string& e) const { return std::find(extensions.begin(), extensions.end(), e) != extensions.end(); }

  U type_of(U bits, VkMemoryPropertyFlags want) const {
    for (U k = 0; k < memory.memoryTypeCount; ++k) if ((bits >> k & 1) && (memory.memoryTypes[k].propertyFlags & want) == want) return k;
    fail("no such memory");
  }
  Buffer buffer(std::size_t n, bool host = false) {
    Buffer o;
    o.n = std::max<std::size_t>(n, 16);
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, o.n,
                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                              VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
                              VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR,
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
  VkCommandBuffer list() {
    VkCommandBufferAllocateInfo a{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    VkCommandBuffer c;
    VK(vkAllocateCommandBuffers(device, &a, &c));
    VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, 0, nullptr};
    VK(vkBeginCommandBuffer(c, &b));
    return c;
  }
  void submit(VkCommandBuffer c, VkFence f = VK_NULL_HANDLE) {
    VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &c, 0, nullptr};
    VK(vkQueueSubmit(queue, 1, &s, f));
  }
  void once(const std::function<void(VkCommandBuffer)>& g) {
    auto c = list();
    g(c);
    VK(vkEndCommandBuffer(c));
    submit(c);
    VK(vkQueueWaitIdle(queue));
    vkFreeCommandBuffers(device, pool, 1, &c);
  }
  template <class T>
  Buffer upload(const std::vector<T>& v) {
    const std::size_t n = v.size() * sizeof(T);
    Buffer from = buffer(n, true), to = buffer(n);
    if (n) std::memcpy(from.p, v.data(), n);
    once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, std::max<std::size_t>(n, 16)}; vkCmdCopyBuffer(c, from.b, to.b, 1, &r); });
    free(from);
    return to;
  }
  Image image(U w, U h, VkFormat f, VkImageUsageFlags use, U samples = 1) {
    Image o;
    o.f = f, o.w = w, o.h = h, o.samples = samples;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D, f, {w, h, 1}, 1, 1, VkSampleCountFlagBits(samples), VK_IMAGE_TILING_OPTIMAL, use, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
    VK(vkCreateImage(device, &ci, nullptr, &o.i));
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(device, o.i, &r);
    o.bytes = r.size;
    VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, r.size, type_of(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    VK(vkAllocateMemory(device, &mi, nullptr, &o.m));
    VK(vkBindImageMemory(device, o.i, o.m, 0));
    const VkImageAspectFlags aspect = f == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, o.i, VK_IMAGE_VIEW_TYPE_2D, f, {}, {aspect, 0, 1, 0, 1}};
    VK(vkCreateImageView(device, &vi, nullptr, &o.v));
    once([&](VkCommandBuffer c) {
      VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_MEMORY_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, o.i, {aspect, 0, 1, 0, 1}};
      vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    });
    return o;
  }
  static void barrier(VkCommandBuffer c) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO, nullptr, 0, 1, &b, 0, nullptr, 0, nullptr};
    vkCmdPipelineBarrier2(c, &d);
  }

  // Shaders, compiled when they are first asked for and kept by what they are made of.
  VkShaderModule module(const std::string& entry, const std::string& stage, const std::string& defines_) {
    const std::string defines = defines_ + (env("LIGHT").empty() ? "" : " -D" + env("LIGHT") + "=1");  // LIGHT=FLAT or MATTE
    const std::string dir = env("SHADERS", "."), kept = "/tmp/pld-rays-" + std::to_string(getuid_()) + "/";
    std::filesystem::create_directories(kept);
    std::ifstream src(dir + "/rays.slang");
    std::stringstream text;
    text << src.rdbuf();
    const std::string file = kept + std::to_string(std::hash<std::string>{}(text.str() + entry + defines)) + ".spv";
    if (!std::filesystem::exists(file)) {
      const std::string cmd = env("SLANGC", "slangc") + " " + dir + "/rays.slang -target spirv -profile spirv_1_6 -emit-spirv-directly -O3 -fvk-use-scalar-layout -fvk-use-entrypoint-name -warnings-disable 41024,30081,41016,41012,30514 -entry " +
                              entry + " -stage " + stage + " " + defines + " -o " + file + " 1>&2";
      if (std::system(cmd.c_str()) != 0) fail("slangc: " + cmd);
    }
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    std::vector<U> words(std::size_t(in.tellg()) / 4);
    in.seekg(0), in.read(reinterpret_cast<char*>(words.data()), std::streamsize(words.size() * 4));
    VkShaderModuleCreateInfo mc{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, words.size() * 4, words.data()};
    VkShaderModule m;
    VK(vkCreateShaderModule(device, &mc, nullptr, &m));
    return m;
  }
  static unsigned getuid_() { return unsigned(std::hash<std::string>{}(env("USER", "x")) % 100000); }
  std::map<std::string, VkPipeline> made;
  VkPipeline compute(const std::string& entry, const std::string& defines = "") {
    auto& p = made[entry + "|" + defines];
    if (p) return p;
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module(entry, "compute", defines), entry.c_str(), nullptr};
    ci.layout = pipes;
    VK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
    return p;
  }
  VkPipeline raster(U samples) {
    auto& p = made["raster" + std::to_string(samples)];
    if (p) return p;
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, module("vsId", "vertex", ""), "vsId", nullptr},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, module("fsId", "fragment", ""), "fsId", nullptr}};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, nullptr, 0, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE};
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, nullptr, 0, 1, nullptr, 1, nullptr};
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, nullptr, 0, VkSampleCountFlagBits(samples)};
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE, ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    VkPipelineColorBlendAttachmentState ba{};
    ba.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0, VK_FALSE, VK_LOGIC_OP_CLEAR, 1, &ba, {}};
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0, 3, dyn};
    const VkFormat colour = VK_FORMAT_R32_UINT;
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, nullptr, 0, 1, &colour, VK_FORMAT_D32_SFLOAT, VK_FORMAT_UNDEFINED};
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri, 0, 2, st, &vi, &ia, nullptr, &vp, &rs, &ms, &ds, &cb, &dy, pipes, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, 0};
    VK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
    return p;
  }
  struct Tracer { VkPipeline p = VK_NULL_HANDLE; Buffer table; VkStridedDeviceAddressRegionKHR gen{}, miss{}, hit{}, call{}; };
  std::map<std::string, Tracer> tracers;
  Tracer& tracer(const std::string& entry, const std::string& defines) {
    auto& t = tracers[entry + "|" + defines];
    if (t.p) return t;
    VkPipelineShaderStageCreateInfo st[3] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_RAYGEN_BIT_KHR, module(entry, "raygeneration", defines), entry.c_str(), nullptr},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_MISS_BIT_KHR, module("miss", "miss", defines), "miss", nullptr},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR, module("closest", "closesthit", defines), "closest", nullptr}};
    VkRayTracingShaderGroupCreateInfoKHR g[3];
    for (U k = 0; k < 3; ++k) {
      g[k] = {VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR, nullptr, VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR, k, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, nullptr};
      if (k == 2) g[k].type = VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR, g[k].generalShader = VK_SHADER_UNUSED_KHR, g[k].closestHitShader = 2;
    }
    VkRayTracingPipelineCreateInfoKHR ci{VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR};
    ci.flags = VK_PIPELINE_CREATE_RAY_TRACING_ALLOW_MOTION_BIT_NV | VK_PIPELINE_CREATE_RAY_TRACING_SKIP_AABBS_BIT_KHR;
    ci.stageCount = 3, ci.pStages = st, ci.groupCount = 3, ci.pGroups = g, ci.maxPipelineRayRecursionDepth = 1, ci.layout = pipes;
    VK(vkCreateRayTracingPipelinesKHR(device, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &ci, nullptr, &t.p));
    std::vector<std::uint8_t> h(3 * handle);
    VK(vkGetRayTracingShaderGroupHandlesKHR(device, t.p, 0, 3, h.size(), h.data()));
    const U stride = (handle + base - 1) / base * base;
    std::vector<std::uint8_t> table(3 * stride);
    for (U k = 0; k < 3; ++k) std::memcpy(table.data() + k * stride, h.data() + k * handle, handle);
    t.table = upload(table);
    t.gen = {t.table.a, stride, stride}, t.miss = {t.table.a + stride, stride, stride}, t.hit = {t.table.a + 2 * stride, stride, stride};
    return t;
  }

  Structure structure(VkAccelerationStructureTypeKHR type, std::vector<VkAccelerationStructureGeometryKHR>& geometry, const std::vector<U>& counts, bool moves, U instances, VkAccelerationStructureBuildGeometryInfoKHR& build) {
    build = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    build.type = type, build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR | (moves ? VK_BUILD_ACCELERATION_STRUCTURE_MOTION_BIT_NV : 0);
    build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, build.geometryCount = U(geometry.size()), build.pGeometries = geometry.data();
    VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    vkGetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, counts.data(), &z);
    Structure o;
    o.memory = buffer(z.accelerationStructureSize), o.scratch = z.buildScratchSize;
    VkAccelerationStructureMotionInfoNV mi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_MOTION_INFO_NV, nullptr, instances, 0};
    VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR, moves && type == VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR ? &mi : nullptr,
                                            moves ? VK_ACCELERATION_STRUCTURE_CREATE_MOTION_BIT_NV : 0u, o.memory.b, 0, z.accelerationStructureSize, type, 0};
    VK(vkCreateAccelerationStructureKHR(device, &ci, nullptr, &o.s));
    VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, nullptr, o.s};
    o.a = vkGetAccelerationStructureDeviceAddressKHR(device, &ai);
    build.dstAccelerationStructure = o.s;
    return o;
  }
  void bind(U binding, U at, const Image& i, VkDescriptorType t) {
    VkDescriptorImageInfo ii{VK_NULL_HANDLE, i.v, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, at, 1, t, &ii, nullptr, nullptr};
    vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
  }
  void bind(U at, const Structure& s) {
    VkWriteDescriptorSetAccelerationStructureKHR a{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, nullptr, 1, &s.s};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &a, set, 0, at, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, nullptr, nullptr, nullptr};
    vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
  }
};

struct Push { Address scene = 0, list = 0, counts = 0; U step = 0, tiles = 0, a = 0, b = 0; Address mix = 0; };
static_assert(sizeof(Push) == 48);
struct Moves { U n; float way; float v[8][4]; U of[8]; float z[8][9]; float low[8]; };
struct Warp { float r[3][4]; };
struct ViewData { Address there = 0, back = 0, moves = 0; U step = 0; float when = 0, from = 0, to = 1; U pad[2]{}; };
static_assert(sizeof(ViewData) == 48);
struct LookData { ViewData view[2]; Address slot = 0; U views = 1, still = 0; float apart = 2.5f, close = 1; U least = 8, pad = 0; Address turn = 0, bend = 0; };
static_assert(sizeof(LookData) == 144);
constexpr U kBends = 0x8000;  // slots from here on: surfaces whose own points move
constexpr U kColumns = 129;
struct SceneData {
  Address steps, cams, clips, recs, draws, mats, meshes, chunks, members, pattern;
  U nsteps, width, height, lamps;
  float near, far;
  U moving, pad;
};

double radical(U i, U base) { double f = 1, r = 0; while (i) f /= base, r += f * (i % base), i /= base; return r; }

class Study {
 public:
  Study(Gpu& g_, Frame& f_, std::string out) : g(g_), f(f_), out_(std::move(out)) {
    const VkImageUsageFlags target = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, depth = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, store = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    for (U k = 0; k < 3; ++k) {
      const U s = k == 0 ? 4 : k == 1 ? 8 : 1;
      ids[k] = g.image(f.width, f.height, VK_FORMAT_R32_UINT, target, s), deep[k] = g.image(f.width, f.height, VK_FORMAT_D32_SFLOAT, depth, s);
      g.bind(k == 2 ? 2 : 1, k == 2 ? 0 : k, ids[k], VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);
    }
    const VkFormat f16 = VK_FORMAT_R16G16B16A16_SFLOAT, f32 = VK_FORMAT_R32G32B32A32_SFLOAT;
    shown[0] = g.image(f.width, f.height, f16, store), shown[1] = g.image(f.width, f.height, f16, store), sum[0] = g.image(f.width, f.height, f32, store), sum[1] = g.image(f.width, f.height, f32, store);
    mask = g.image(f.width, f.height, VK_FORMAT_R8_UINT, store), each = g.image(2 * f.width, 2 * f.height, f16, store);
    const Image* all[] = {&shown[0], &shown[1], &sum[0], &sum[1], &mask, &each};
    for (U k = 0; k < 6; ++k) g.bind(3 + k, 0, *all[k], VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
    for (U k = 0; k < 2; ++k) second[k] = g.image(f.width, f.height, f16, store), g.bind(9 + k, 0, second[k], VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
    for (U k = 0; k < 3; ++k) nearest[k] = g.image(f.width, f.height, VK_FORMAT_R32G32_UINT, store | VK_IMAGE_USAGE_SAMPLED_BIT), g.bind(11 + k, 0, nearest[k], VK_DESCRIPTOR_TYPE_STORAGE_IMAGE), g.bind(14, k, nearest[k], VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);

    // Draws of one kind of culling side by side, triangles numbered in chunks of 64.
    std::vector<U> chunks;
    for (U d = 0; d < f.draws.size(); ++d) {
      const U n = U(f.meshes[f.draws[d].mesh].i.size() / 3);
      f.draws[d].chunk = U(chunks.size()), triangles += n;
      chunks.insert(chunks.end(), (n + 63) / 64, d);
    }
    std::vector<VkDrawIndirectCommand> commands;
    for (U kind = 0; kind < 3; ++kind) {
      runs[kind][0] = U(commands.size());
      for (U d = 0; d < f.draws.size(); ++d) {
        const bool mirrored = f.recs[f.draws[d].rec].meta[1] != 0;
        if (((f.draws[d].flags & 2) ? 0u : mirrored ? 2u : 1u) != kind || (f.draws[d].flags & 1)) continue;
        commands.push_back({U(f.meshes[f.draws[d].mesh].i.size()), 1, 0, d});
      }
      runs[kind][1] = U(commands.size()) - runs[kind][0];
    }
    commands_ = g.upload(commands);
    // The meshes in one buffer.
    std::vector<U> words;
    std::vector<std::array<std::size_t, 2>> at;
    for (const Mesh& m : f.meshes) {
      at.push_back({words.size(), words.size() + m.v.size()});
      const std::size_t n = words.size();
      words.resize(n + m.v.size() + m.i.size());
      std::memcpy(words.data() + n, m.v.data(), m.v.size() * 4), std::memcpy(words.data() + n + m.v.size(), m.i.data(), m.i.size() * 4);
    }
    geometry = g.upload(words);
    std::vector<Address> meshes;
    for (const auto& a : at) mesh_at.push_back({geometry.a + 4 * a[0], geometry.a + 4 * a[1]}), meshes.push_back(mesh_at.back()[0]), meshes.push_back(mesh_at.back()[1]);
    std::vector<Clip> clips;
    bool moving = false;
    for (U s = 0; s < f.steps; ++s) clips.push_back(f.clip(s)), moving |= std::memcmp(&f.cameras[s], &f.cameras[0], sizeof(Camera)) != 0;
    camera_moves = moving;
    group();
    pattern();
    const Camera& c = f.cameras[0];
    const auto& rd = f.depths[0];
    SceneData s{};
    keep = {g.upload(f.uniforms), g.upload(f.cameras), g.upload(clips), g.upload(f.recs), g.upload(f.draws), g.upload(f.matrices), g.upload(meshes), g.upload(chunks), g.upload(members), g.upload(pattern_)};
    Address* to = &s.steps;
    for (U k = 0; k < keep.size(); ++k) to[k] = keep[k].a;
    s.nsteps = f.steps, s.width = f.width, s.height = f.height, s.lamps = f.lamps, s.moving = moving;
    s.near = c.perspective != 0 ? rd[1] / (1 - rd[0]) : (1 - rd[0]) / rd[1], s.far = c.perspective != 0 ? -rd[1] / rd[0] : -rd[0] / rd[1];
    if (!(s.far > 0)) s.far = 1e9f;
    s.near = std::max(s.near, 0.f);
    scene = g.upload(std::vector<SceneData>{s});
    list = g.buffer(16 + 4 * std::size_t(f.width) * f.height), counts = g.buffer(64, true);
    if (!env("TILES").empty()) {
      std::ifstream in(env("TILES"), std::ios::binary | std::ios::ate);
      std::vector<U> t(std::size_t(in.tellg()) / 4);
      in.seekg(0), in.read(reinterpret_cast<char*>(t.data()), std::streamsize(t.size() * 4));
      ntiles = U(t.size());
      for (U& x : t) x += f.margin / 16 * 0x10001u;
      tile_list = t;
      t.insert(t.begin(), {ntiles, 4, 1, ntiles});
      tiles = g.upload(t);
    }
    VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, kQueries * kFlight, 0};
    VK(vkCreateQueryPool(g.device, &q, nullptr, &queries));
    seconds = std::stod(env("TIMED", "0"));
    std::printf("{\"what\":\"frame\",\"draws\":%zu,\"triangles\":%zu,\"groups\":%zu,\"moving_groups\":%u,\"camera_moves\":%d,\"near\":%g,\"far\":%g,\"look\":%u,\"tiles\":%u,\"blas_mb\":%.1f}\n", f.draws.size(), triangles, groups.size(),
                U(std::count_if(groups.begin(), groups.end(), [](auto& x) { return x.moves; })), moving, s.near, s.far, f.look, ntiles, double(blas_bytes) / 1e6);
  }

  // ---- commands ------------------------------------------------------------------------------------------------------------
  void truth(U moments, U places, int only) {
    clear(sum[0]), clear(sum[1]);
    const U all = moments * places;
    for (U i = 0; i < all;) {
      g.once([&](VkCommandBuffer c) {
        for (U n = 0; n < 64 && i < all; ++n, ++i) {
          const U m = i % moments;
          const U step = only >= 0 ? U(only) : std::min(U((m + .5) / moments * f.steps), f.steps - 1);
          // The places of one moment, and those of all together, spread over the pixel; to 1/256, as a viewport is moved.
          const U k = i / moments;
          const double u = std::fmod(radical(k, 2) + m * .7548776662466927, 1.), v = std::fmod(radical(k, 3) + m * .5698402909980532, 1.);
          const float x = float(std::floor(u * 256) + .5) / 256, y = float(std::floor(v * 256) + .5) / 256;
          raster(c, 2, step, .5f - x, .5f - y);
          Push p = push(step);
          std::memcpy(&p.a, &x, 4), std::memcpy(&p.b, &y, 4);
          run(c, g.compute("csTruth"), p, (f.width + 7) / 8, (f.height + 7) / 8);
        }
      });
    }
    save("truth", sum, 16, "f32");
    std::printf("{\"what\":\"truth\",\"moments\":%u,\"places\":%u,\"step\":%d}\n", moments, places, only);
  }
  void agree(U step) {
    for (const int flip : {0, 1}) {
      build("m1", step, flip);
      std::memset(counts.p, 0, 64);
      g.once([&](VkCommandBuffer c) { raster(c, 0, step); Push p = push(step); p.counts = counts.a; run(c, g.compute("csAgree", "-DMOMENTS=1"), p, (f.width + 7) / 8, (f.height + 7) / 8); });
      const U* n = static_cast<const U*>(counts.p);
      std::printf("{\"what\":\"agree\",\"step\":%u,\"flip\":%d,\"samples\":%u,\"other_triangle\":%.6f,\"other_draw\":%.6f}\n", step, flip, n[0], double(n[1]) / n[0], double(n[2]) / n[0]);
    }
  }
  void edge(const std::string& name, U samples, U rays, bool near, U step) {
    std::string d = "-DSAMPLES=" + std::to_string(samples) + (near ? " -DNEAR=1" : "");
    const std::string view = d;
    d += " -DRAYS=" + std::to_string(rays) + " -DMOMENTS=1";
    if (rays) {
      d += places(samples, rays);
      build("m1", step, 0);
    }
    const std::string counted = d + " -DCOUNT=1";
    const U which = samples == 8 ? 1 : 0;
    const auto passes = [&](bool count) {
      std::vector<Pass> v;
      if (rays) v.push_back({"top", [this](VkCommandBuffer c) { rebuild(c); }});
      v.push_back({"raster", [=, this](VkCommandBuffer c) { raster(c, which, step); }});
      v.push_back({"view", [=, this](VkCommandBuffer c) { zero(c, list.b); run(c, g.compute("csView", view), push(step), (f.width + 7) / 8, (f.height + 7) / 8); }});
      if (near) v.push_back({"near", [=, this](VkCommandBuffer c) { run(c, g.compute("csNear"), push(step), (f.width + 7) / 8, (f.height + 7) / 8); }});
      v.push_back({"edges", [=, this](VkCommandBuffer c) { Push p = push(step); p.counts = counts.a; indirect(c, g.compute("csEdge", count ? counted : d), p, list.b); }});
      return v;
    };
    std::memset(counts.p, 0, 64);
    play(passes(true));
    save(name, shown, 8, "f16");
    Buffer back = g.buffer(16, true);
    g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, list.b, back.b, 1, &r); });
    const U listed = static_cast<const U*>(back.p)[3];
    const U* n = static_cast<const U*>(counts.p);
    std::ostringstream more;
    more << ",\"samples\":" << samples << ",\"rays\":" << rays << ",\"near\":" << near << ",\"step\":" << step << ",\"edge_pixels\":" << double(listed) / f.width / f.height << ",\"rays_m\":" << double(listed) * rays / 1e6
         << ",\"fresh_a_pixel\":" << (n[0] ? double(n[1]) / n[0] : 0) << ",\"id_mb\":" << double(ids[which].bytes) / 1e6 << ",\"depth_mb\":" << double(deep[which].bytes) / 1e6;
    time(name, passes(false), more.str());
  }
  void blur(const std::string& name, U rays, const std::string& how, bool first, bool stay, U base) {
    if (!ntiles) fail("no TILES");
    build(how, 0, 0);
    const bool moves = how == "motion";
    std::string d = "-DRAYS=" + std::to_string(rays) + (first ? " -DFIRST=1" : "") + (stay ? " -DSTAY=1" : "") + (moves ? " -DMOTION=1" : " -DTLASES=" + std::to_string(tops.size()) + " -DMOMENTS=" + std::to_string(top_moments));
    if (!env("PALE").empty()) d += " -DPALE=1";
    if (base && moves) fail("a base only with ray queries");
    if (base) d += " -DBASE=" + std::to_string(base) + (env("SPREAD").empty() ? "" : " -DSPREAD=" + env("SPREAD"));
    choose_pattern(rays);
    const U step = f.steps / 4;
    const auto passes = [&](bool count) {
      std::vector<Pass> v;
      v.push_back({"top", [this](VkCommandBuffer c) { rebuild(c); }});
      if (first) {
        v.push_back({"raster", [=, this](VkCommandBuffer c) { raster(c, 0, step); }});
        v.push_back({"each", [=, this](VkCommandBuffer c) { run(c, g.compute("csEach"), push(step), (f.width + 7) / 8, (f.height + 7) / 8); }});
      }
      v.push_back({"rays", [=, this](VkCommandBuffer c) {
                     Push p = push(step);
                     p.list = tiles.a, p.counts = counts.a;
                     const std::string e = d + (count ? " -DCOUNT=1" : "");
                     if (!moves) return indirect(c, g.compute("csBlur", e), p, tiles.b);
                     auto& t = g.tracer("rgBlur", e);
                     begin(c, VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, t.p, p);
                     g.vkCmdTraceRaysKHR(c, &t.gen, &t.miss, &t.hit, &t.call, 16, 16 * ntiles, 1);
                     Gpu::barrier(c);
                   }});
      if (base) {
        v.push_back({"where", [=, this](VkCommandBuffer c) { zero(c, list.b); Push p = push(step); p.list = tiles.a, p.a = U(list.a), p.b = U(list.a >> 32); indirect(c, g.compute("csWhere", d), p, tiles.b); }});
        v.push_back({"more", [=, this](VkCommandBuffer c) { Push p = push(step); p.counts = counts.a; indirect(c, g.compute("csMore", d + (count ? " -DCOUNT=1" : "")), p, list.b); }});
      }
      return v;
    };
    clear(shown[0]), clear(shown[1]), clear(mask);
    std::memset(counts.p, 0, 64);
    play(passes(true));
    save(name, shown, 8, "f16");
    const U* n = static_cast<const U*>(counts.p);
    std::ostringstream more;
    more << ",\"rays\":" << rays << ",\"how\":\"" << how << "\",\"first\":" << first << ",\"stay\":" << stay << ",\"tiles\":" << double(ntiles) * 256 / f.width / f.height << ",\"base\":" << base << ",\"rays_m\":" << n[0] / 1e6 << ",\"rays_a_pixel\":" << double(n[0]) / ntiles / 256
         << ",\"from_first\":" << (n[0] ? double(n[1]) / n[0] : 0) << ",\"instances\":" << instances << ",\"top_mb\":" << double(top_bytes) / 1e6;
    time(name, passes(false), more.str());
  }
  // One view or two, looked up.
  void look(const std::string& name, U views, U fine, U under, U hidden, const std::string& path_, double contrast) {
    const bool layered = path_.ends_with("++"), by_thing = path_.ends_with('+');  // ++: an edge is put together from what is in front and what is behind it at the moment
    by_thing_ = by_thing;
    const std::string path = path_.substr(0, path_.find('+'));
    if (!ntiles) fail("no TILES");
    const U w = f.width, h = f.height, across = (w + 15) / 16, down = (h + 15) / 16, half = f.steps / 2;
    const std::vector<U> stand = views == 1 ? std::vector<U>{half} : std::vector<U>{half / 2, half + half / 2};
    const U kept = std::stoul(env("STRUCTURES", "4"));  // of 8 moments each
    const bool singles = under || fine == 16 || fine == 8;
    build(hidden ? "m8x" + std::to_string(kept) : "none", 0, 0, singles ? stand : std::vector<U>{});
    const U alone = hidden ? kept : 0;
    choose_pattern(16);
    std::map<std::string, U> slots{{"", 0}};
    std::vector<U> slot(f.draws.size()), first{~0u};
    U bending = 0;
    for (U d = 0; d < f.draws.size(); ++d) {
      const Draw& x = f.draws[d];
      if (x.flags & 8) { slot[d] = kBends + bending++; continue; }
      if (!(x.flags & 4)) continue;
      const auto [it, fresh] = slots.emplace(std::string(reinterpret_cast<const char*>(&f.matrices[x.first]), f.steps * sizeof(Matrix)), U(first.size()));
      if (fresh) first.push_back(d);
      slot[d] = it->second;
    }
    // From a place and a depth in the view to those at a moment, and back.
    if (f.cameras[0].perspective == 0) fail("only cameras in perspective");
    using M = std::array<std::array<double, 4>, 4>;
    const auto times = [](const M& a, const M& b) { M o{}; for (int i = 0; i < 4; ++i) for (int k = 0; k < 4; ++k) for (int n = 0; n < 4; ++n) o[i][k] += a[i][n] * b[n][k]; return o; };
    const auto inverse = [](M a) {  // by elimination
      M o{};
      for (int i = 0; i < 4; ++i) o[i][i] = 1;
      for (int c = 0; c < 4; ++c) {
        int best = c;
        for (int r = c + 1; r < 4; ++r) if (std::fabs(a[r][c]) > std::fabs(a[best][c])) best = r;
        std::swap(a[c], a[best]), std::swap(o[c], o[best]);
        const double d = a[c][c];
        for (int k = 0; k < 4; ++k) a[c][k] /= d, o[c][k] /= d;
        for (int r = 0; r < 4; ++r) if (r != c) { const double by = a[r][c]; for (int k = 0; k < 4; ++k) a[r][k] -= by * a[c][k], o[r][k] -= by * o[c][k]; }
      }
      return o;
    };
    const auto pixels = [&](const Camera& c) {  // (x z, y z, z, 1) to the world
      M o{};
      for (int a = 0; a < 3; ++a) o[a] = {c.across[a], c.down[a], c.ahead[a], c.origin[a]};
      o[3][3] = 1;
      return o;
    };
    const auto moment = [&](U s, double at) {  // a thing's own pixels at a moment, in its own space's terms: world to (x z, y z, z, 1) after its pose
      double lo = std::min(U(at), f.steps - 2), hi = lo + 1;
      if (path == "three") lo = at < half ? 0 : half, hi = at < half ? half : f.steps - 1;
      else if (path.starts_with("poses")) {  // so many, evenly spaced, and straight between two of them
        const double apart = double(f.steps) / (std::stod(path.substr(5)) - 1);
        lo = std::min(std::floor(at / apart) * apart, f.steps - 1 - apart), hi = std::min(lo + apart, f.steps - 1.);
        lo = std::floor(lo), hi = std::floor(hi);
      }
      const double t = (at - lo) / (hi - lo);
      Camera c = f.cameras[camera_moves ? U(lo) : 0];
      if (camera_moves) {
        const Camera& e = f.cameras[U(hi)];
        for (int a = 0; a < 3; ++a) c.across[a] += float(t * (e.across[a] - c.across[a])), c.down[a] += float(t * (e.down[a] - c.down[a])), c.ahead[a] += float(t * (e.ahead[a] - c.ahead[a])), c.origin[a] += float(t * (e.origin[a] - c.origin[a]));
      }
      M pose{};
      for (int i = 0; i < 4; ++i) pose[i][i] = 1;
      if (s) {
        const Matrix* m = &f.matrices[f.draws[first[s]].first];
        for (int i = 0; i < 3; ++i) for (int k = 0; k < 4; ++k) pose[i][k] = m[U(lo)].r[i][k] + t * (double(m[U(hi)].r[i][k]) - m[U(lo)].r[i][k]);
      }
      return times(inverse(pixels(c)), pose);
    };
    const auto warp = [&](const M& from, const M& to) {
      const M m = times(to, inverse(from));
      Warp o;
      for (int i = 0; i < 3; ++i) for (int k = 0; k < 4; ++k) o.r[i][k] = float(m[i][k]);
      return o;
    };
    std::vector<Buffer> own;
    const auto keep_ = [&](Buffer b) { own.push_back(b); return b; };
    LookData data;
    data.views = views, data.still = !camera_moves, data.slot = keep_(g.upload(slot)).a;
    data.apart = std::stof(env("APART", "2.5")) * float(h) / 1080, data.close = float(h) / 1080, data.least = U(std::stoul(env("LEAST", "8")));
    if (bending && views != 1) fail("a surface that bends: one view only");
    Buffer back = keep_(g.buffer(std::size_t(w) * h * 8, true)), bend = keep_(g.buffer(bending ? std::size_t(w) * h * 32 : 32, true));
    data.bend = bend.a;
    std::vector<float> turns(0x10000, 0);
    for (U s = 1; s < first.size(); ++s) {
      if (!(f.draws[first[s]].flags & 4)) continue;
      for (U i = 0; i < 16; ++i) {  // along the way, for the two ends of a whole turn are the same
        const Matrix &a = f.matrices[f.draws[first[s]].first + i * (f.steps - 1) / 16], &z = f.matrices[f.draws[first[s]].first + (i + 1) * (f.steps - 1) / 16];
        double trace = 0, size = 0;  // of the turn from one to the other, for poses that scale all ways alike
        for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k) trace += double(z.r[j][k]) * a.r[j][k], size += double(a.r[j][k]) * a.r[j][k];
        turns[s] += float(std::acos(std::clamp((3 * trace / size - 1) / 2, -1., 1.)) * 57.29578);
      }
    }
    data.turn = keep_(g.upload(turns)).a;
    std::vector<U> listed(std::size_t(across) * down, ~0u);
    for (U k = 0; k < ntiles; ++k) if ((tile_list[k] >> 16) < down) listed[(tile_list[k] >> 16) * across + (tile_list[k] & 0xffff)] = k;
    std::size_t dropped = 0, table_bytes = 0;
    for (U v = 0; v < views; ++v) {
      std::vector<Warp> there(first.size() * kColumns), again(there.size());
      for (U s = 0; s < first.size(); ++s) {
        const M view = moment(s, stand[v]);
        for (U i = 0; i < kColumns; ++i) { const M now = moment(s, std::min(i / 128. * f.steps, f.steps - 1.)); there[s * kColumns + i] = warp(view, now), again[s * kColumns + i] = warp(now, view); }
      }
      data.view[v].there = keep_(g.upload(there)).a, data.view[v].back = keep_(g.upload(again)).a, data.view[v].step = stand[v];
      data.view[v].when = views == 1 ? .5f : v ? .75f : .25f, data.view[v].from = views == 1 ? 0 : v * .5f, data.view[v].to = views == 1 ? 1 : v * .5f + .5f;
      table_bytes += (there.size() + again.size()) * sizeof(Warp);
    }
    // Which motions reach each tile. The engine has this from its own kernels (sweep and lists); here, once and untimed.
    for (U v = 0; v < views; ++v) {
      Buffer so_far = keep_(g.upload(std::vector<LookData>{data}));
      g.once([&](VkCommandBuffer c) {
        raster(c, 0, stand[v]);
        Push p = push(stand[v]);
        p.mix = so_far.a;
        run(c, g.compute("csNearest", v ? "-DWHICH=1" : ""), p, (w + 7) / 8, (h + 7) / 8);
        VkBufferImageCopy r{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {w, h, 1}};
        vkCmdCopyImageToBuffer(c, nearest[v].i, VK_IMAGE_LAYOUT_GENERAL, back.b, 1, &r);
        Gpu::barrier(c);
      });
      const auto moves = reaching(static_cast<const U*>(back.p), U(first.size()), [&](U s, double t, bool again) { const M a = moment(s, stand[v]), b = moment(s, std::min(t * f.steps, f.steps - 1.)); return again ? warp(b, a) : warp(a, b); }, listed, dropped, bending ? static_cast<const float*>(bend.p) : nullptr);
      data.view[v].moves = keep_(g.upload(moves)).a;
    }
    { g.once([&](VkCommandBuffer c) { const VkClearColorValue none{.uint32 = {~0u, ~0u, ~0u, ~0u}}; const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}; vkCmdClearColorImage(c, nearest[2].i, VK_IMAGE_LAYOUT_GENERAL, &none, 1, &r); }); }
    Buffer look_ = keep_(g.upload(std::vector<LookData>{data}));
    const std::string d = "-DUNDER=" + std::to_string(under) + " -DHIDDEN=" + std::to_string(hidden) + (hidden ? " -DMOMENTS=8 -DTLASES=" + std::to_string(kept) : "") + std::string(env("SHIFTED").empty() ? "" : " -DSHIFTED=1") + (env("INSTEAD").empty() ? "" : " -DINSTEAD=1") + " -DRAYS=16 -DMOST=" + env("MOST", "64") + "u -DALONE=" + std::to_string(alone) + (path == "line" ? " -DLINE=1" : "") + (by_thing ? " -DBYTHING=1" : "") + (env("LOOSE").empty() ? "" : " -DLOOSE=" + env("LOOSE")) + (layered ? " -DLAYERED=1" : "") + (env("PROBE").empty() ? "" : " -DPROBE=1") + (env("RELIGHT").empty() ? "" : " -DRELIGHT=" + env("RELIGHT"));
    const auto passes = [&](bool count) {
      std::vector<Pass> list_;
      const std::string e = d + (count ? " -DCOUNT=1" : "");
      const auto go = [this, address = look_.a](U step) { Push p = push(step); p.mix = address, p.counts = counts.a; return p; };
      if (!tops.empty()) list_.push_back({"top", [=, this](VkCommandBuffer c) { rebuild(c); }});
      for (U k = 0; k < views; ++k) {
        const U v = views - 1 - k, step = stand[v];  // the first view last, so that its light stays where the kernels put it
        const std::string n = std::to_string(v), which = " -DWHICH=" + n;
        list_.push_back({"raster" + n, [=, this](VkCommandBuffer c) { raster(c, 0, step); }});
        list_.push_back({"nearest" + n, [=, this](VkCommandBuffer c) { run(c, g.compute("csNearest", which), go(step), (w + 7) / 8, (h + 7) / 8); }});
        if (fine == 64) {
          list_.push_back({"places" + n, [=, this](VkCommandBuffer) {
                             clear(sum[0]), clear(sum[1]);
                             g.once([&](VkCommandBuffer c) {
                               for (U i = 0; i < 64; ++i) {
                                 const float x = float(std::floor(radical(i, 2) * 256) + .5) / 256, y = float(std::floor(radical(i, 3) * 256) + .5) / 256;
                                 raster(c, 2, step, .5f - x, .5f - y);
                                 Push p = push(step);
                                 std::memcpy(&p.a, &x, 4), std::memcpy(&p.b, &y, 4);
                                 run(c, g.compute("csTruth"), p, (w + 7) / 8, (h + 7) / 8);
                               }
                               run(c, g.compute("csKeep", "-DFINE=1" + which), go(step), (w + 7) / 8, (h + 7) / 8);
                             });
                           }});
          continue;
        }
        std::string edges = "-DSAMPLES=4";
        if (fine == 16 || fine == 8) edges += " -DRAYS=" + std::to_string(fine - 4) + " -DALONE=" + std::to_string(alone + v) + places(4, fine - 4) + (contrast > 0 ? " -DCONTRAST=" + std::to_string(contrast / 100) : "");
        const std::string shade = edges + (count ? " -DTALLY=1" : "");
        list_.push_back({"view" + n, [=, this](VkCommandBuffer c) { zero(c, list.b); run(c, g.compute("csView", "-DSAMPLES=4"), push(step), (w + 7) / 8, (h + 7) / 8); }});
        list_.push_back({"edges" + n, [=, this](VkCommandBuffer c) { Push p = push(step); p.counts = counts.a; indirect(c, g.compute("csEdge", shade), p, list.b); }});
        if (v) list_.push_back({"keep", [=, this](VkCommandBuffer c) { run(c, g.compute("csKeep", which), go(step), (w + 7) / 8, (h + 7) / 8); }});
      }
      if (under) list_.push_back({"under", [=, this](VkCommandBuffer c) { Push p = go(stand[0]); p.list = tiles.a; indirect(c, g.compute("csUnder", e), p, tiles.b); }});
      list_.push_back({"lookup", [=, this](VkCommandBuffer c) { Push p = go(stand[0]); p.list = tiles.a; indirect(c, g.compute("csLook", e), p, tiles.b); }});
      return list_;
    };
    std::memset(counts.p, 0, 64);
    for (const Pass& p : passes(true)) play({p});
    save(name, sum, 16, "f32");
    const U* n = static_cast<const U*>(counts.p);
    std::ostringstream more;
    const double px = double(ntiles) * 256;
    more << ",\"views\":" << views << ",\"places\":" << fine << ",\"under\":" << under << ",\"hidden\":" << hidden << ",\"path\":\"" << path_ << "\",\"tiles\":" << px / w / h << ",\"instants\":" << n[0] / px << ",\"dropped\":" << dropped
         << ",\"hidden_share\":" << double(n[1]) / n[0] << ",\"lost_share\":" << double(n[2]) / n[0] << ",\"lost_pixels\":" << n[5] / px << ",\"hidden_rays_a_pixel\":" << n[3] / px << ",\"under_rays_a_pixel\":" << n[4] / px << ",\"things_a_tile\":" << n[11] / px << ",\"tried_an_instant\":" << double(n[8]) / n[0] << ",\"steps_an_instant\":" << double(n[9]) / n[0] << ",\"found_an_instant\":" << double(n[10]) / n[0]
         << ",\"relit_an_instant\":" << double(n[12]) / n[0] << ",\"probed\":" << n[12] << ",\"other_thing\":" << double(n[13]) / std::max(1u, n[12]) << ",\"other_part\":" << double(n[14]) / std::max(1u, n[12]) << ",\"other_is_nearer\":" << double(n[15]) / std::max(1u, n[12])
         << ",\"contrast\":" << contrast << ",\"edges\":" << n[6] << ",\"edges_with_rays\":" << n[7]
         << ",\"table_mb\":" << double(table_bytes) / 1e6 << ",\"slots\":" << first.size() << ",\"bending\":" << bending << ",\"instances\":" << instances << ",\"top_mb\":" << double(top_bytes) / 1e6;
    if (fine == 64) std::printf("{\"what\":\"arm\",\"name\":\"%s\",\"size\":\"%ux%u\"%s}\n", name.c_str(), w, h, more.str().c_str()), std::fflush(stdout);
    else time(name, passes(false), more.str());
    for (Buffer& b : own) g.free(b);
  }
  // For each listed tile, how far off the surfaces that reach it at some moment are as the shutter opens and closes.
  template <class Pose>
  std::vector<Moves> reaching(const U* seen, U slots, const Pose& pose, const std::vector<U>& listed, std::size_t& dropped, const float* bend) {
    const U w = f.width, h = f.height, across = (w + 15) / 16, down = (h + 15) / 16;
    static constexpr U kPath = 65;
    std::vector<Moves> moves(ntiles);
    std::vector<std::vector<Warp>> path(slots);
    for (U s = 0; s < slots; ++s) for (U i = 0; i < kPath; ++i) path[s].push_back(pose(s, double(i) / (kPath - 1), false));
    constexpr U kAsked = 4;  // eighths of the shutter: 0, 2, 6 and 8, so that a whole turn is told from none
    const auto eighth = [](U e) { return e < 2 ? 2 * e : 2 * e + 2; };
    std::vector<std::array<Warp, kAsked>> again(slots);
    for (U s = 0; s < slots; ++s) for (U e = 0; e < kAsked; ++e) again[s][e] = pose(s, eighth(e) / 8., true);
    // Motions of one thing that are alike count once; those of two things never do, so that what creeps by a px is found.
    struct Start { U of; std::array<float, 4> v; float way; std::array<float, 9> z; float low = 0; };
    const float like = std::stof(env("LIKE", "2"));
    const auto far = [](const Start& a, const Start& b) { float d = 0; for (int k = 0; k < 4; ++k) d = std::max(d, std::fabs(a.v[k] - b.v[k])); return d; };
    const auto through = [](const Warp& m, double px, double py, double depth) {
      double c[3];
      for (int k = 0; k < 3; ++k) c[k] = (m.r[k][0] * px + m.r[k][1] * py + m.r[k][2]) * depth + m.r[k][3];
      return std::array<float, 3>{float(c[0] / c[2]), float(c[1] / c[2]), float(c[2])};
    };
    // Whether two depths of one thing lead from about the same places of the shutter's ends to the same ones in the view.
    const auto alike = [&](const Start& a, const Start& b, const auto& place) {
      if (a.of != b.of) return false;
      if (a.of == ~0u) return true;
      if (a.of >= kBends) return far(a, b) < .35f * like;  // each of its points has its own way: what is 2 px off here misses its edge
      for (U e = 0; e < kAsked; ++e) {
        const std::array<double, 2> at = place(eighth(e));
        const auto p = through(again[a.of][e], at[0], at[1], a.z[eighth(e)]), q = through(again[a.of][e], at[0], at[1], b.z[eighth(e)]);
        if (!(std::fabs(p[0] - q[0]) < like && std::fabs(p[1] - q[1]) < like)) return false;
      }
      return true;
    };
    const auto put = [&](std::vector<Start>& to, const Start& x) {
      for (Start& y : to) if (y.of == x.of && far(x, y) < like) { y.way = std::max(y.way, x.way); return false; }
      to.push_back(x);
      return true;
    };
    std::vector<std::vector<Start>> given(ntiles);
    for (U ty = 0; ty < down; ++ty)
      for (U tx = 0; tx < across; ++tx) {
        std::vector<Start> own;
        std::vector<std::array<std::array<float, 2>, kPath>> ways;
        // By things every pixel counts: one column of a wall at a tile's border has its place in the tile's list.
        for (U y = ty * 16 + !by_thing_; y < std::min(h, ty * 16 + 16); y += by_thing_ ? 1 : 2)
          for (U x = tx * 16 + !by_thing_; x < std::min(w, tx * 16 + 16); x += by_thing_ ? 1 : 2) {
            const U* n = seen + 2 * (std::size_t(y) * w + x);
            std::array<std::array<float, 2>, kPath> way{};
            const U of = n[0] ? n[0] >> 16 : ~0u;
            float z = 1e30f;
            if (n[0]) std::memcpy(&z, n + 1, 4);
            const double px = x + .5, py = y + .5;
            const bool goes = n[0] && (of || camera_moves);
            std::array<float, 9> depths;
            depths.fill(z);
            float low = z;
            if (goes && of >= kBends) {
              const float* b = bend + 8 * (std::size_t(y) * w + x);
              for (U i = 0; i < kPath; ++i) { const float t = float(i) / (kPath - 1), by = std::fabs(t - .5f) * 2; const float* v = t < .5f ? b : b + 4; way[i] = {v[0] * by, v[1] * by}; }
              for (U i = 0; i < 9; ++i) depths[i] = float(z + ((i < 4 ? b[2] : b[6]) - z) * std::fabs(i / 4. - 1));
            } else if (goes) for (U i = 0; i < kPath; ++i) { const auto to = through(path[of][i], px, py, z); way[i] = {float(to[0] - px), float(to[1] - py)}; low = std::min(low, to[2]); if (i % 8 == 0) depths[i / 8] = to[2]; }
            float length = 0;
            for (U i = 0; i + 1 < kPath; ++i) length += std::hypot(way[i + 1][0] - way[i][0], way[i + 1][1] - way[i][1]);
            const Start now{of, {way[0][0], way[0][1], way[kPath - 1][0], way[kPath - 1][1]}, length, depths, .99f * std::min({low, depths[0], depths[4], depths[8]})};
            // By things a start is a thing and a depth: that another's depth would lead there counts as the same.
            if (by_thing_) {
              bool same = false;
              for (Start& s : own) if (alike(s, now, [&](U e) { return std::array<double, 2>{px + way[8 * e][0], py + way[8 * e][1]}; })) { s.way = std::max(s.way, length), s.low = std::min(s.low, now.low), same = true; break; }
              if (!same && own.size() < 64) own.push_back(now), ways.push_back(way);
              continue;
            }
            if (own.size() < 64 && put(own, now)) ways.push_back(way);
          }
        for (U m = 0; m < own.size(); ++m) {
          std::vector<U> reached;
          for (U i = 0; i + 1 < kPath; ++i) {
            const auto &a = ways[m][i], &b = ways[m][i + 1];
            const int n = 1 + int(std::max(std::fabs(b[0] - a[0]), std::fabs(b[1] - a[1])) / 8);
            for (int k = 0; k <= n; ++k) {
              const float x = tx * 16 + a[0] + (b[0] - a[0]) * float(k) / float(n), y = ty * 16 + a[1] + (b[1] - a[1]) * float(k) / float(n);
              if (!(std::fabs(x) < 1e6f && std::fabs(y) < 1e6f)) continue;
              for (int v = int(std::floor((y + .2f) / 16)); v <= int(std::floor((y + 15.8f) / 16)); ++v)
                for (int u = int(std::floor((x + .2f) / 16)); u <= int(std::floor((x + 15.8f) / 16)); ++u)
                  if (u >= 0 && v >= 0 && u < int(across) && v < int(down)) reached.push_back(U(v) * across + U(u));
            }
          }
          std::sort(reached.begin(), reached.end()), reached.erase(std::unique(reached.begin(), reached.end()), reached.end());
          for (const U r : reached) {
            if (listed[r] == ~0u || given[listed[r]].size() >= 256) continue;
            auto& to = given[listed[r]];
            if (!by_thing_) { put(to, own[m]); continue; }
            const std::array<double, 2> middle{r % across * 16. + 8, r / across * 16. + 8};
            bool same = false;
            for (Start& s : to) if (alike(s, own[m], [&](U) { return middle; })) { s.way = std::max(s.way, own[m].way), s.low = std::min(s.low, own[m].low), same = true; break; }
            if (!same) to.push_back(own[m]);
          }
        }
      }
    // Where a tile has more than fit, those farthest from each other.
    for (U t = 0; t < ntiles; ++t) {
      auto& all = given[t];
      Moves& m = moves[t];
      for (const Start& x : all) m.way = std::max(m.way, x.way);
      dropped += all.size() > 8 ? all.size() - 8 : 0;
      std::vector<float> off(all.size(), 1e30f);
      std::vector<U> chosen;
      for (U k = 0; k < std::min<std::size_t>(8, all.size()); ++k) {
        const U best = U(std::max_element(off.begin(), off.end()) - off.begin());
        chosen.push_back(best);
        for (U j = 0; j < all.size(); ++j) off[j] = j == best ? -1 : std::min(off[j], far(all[j], all[best]) + (all[j].of != all[best].of ? 4 * like : 0));
      }
      if (by_thing_) std::stable_sort(chosen.begin(), chosen.end(), [&](U a, U b) { return all[a].low < all[b].low; });
      for (const U k : chosen) m.of[m.n] = all[k].of, m.low[m.n] = all[k].low, std::memcpy(m.z[m.n], all[k].z.data(), 36), std::memcpy(m.v[m.n++], all[k].v.data(), 16);
    }
    return moves;
  }
  void facts() {
    std::printf("{\"what\":\"facts\",\"motion\":%d,\"motion_indirect\":%d,\"clusters\":%d,\"swept_spheres\":%d,\"position_fetch\":%d,\"reorder\":%d}\n", g.motion, g.indirect_motion, g.has("VK_NV_cluster_acceleration_structure"),
                g.has("VK_NV_ray_tracing_linear_swept_spheres"), g.has("VK_KHR_ray_tracing_position_fetch"), g.has("VK_NV_ray_tracing_invocation_reorder"));
  }

 private:
  struct Pass { std::string name; std::function<void(VkCommandBuffer)> go; };
  struct Group { std::vector<U> draws; bool moves = false; U first_member = 0; Structure s; };
  static constexpr U kQueries = 32, kFlight = 4;
  Gpu& g;
  Frame& f;
  const std::string out_;
  Image ids[3], deep[3], shown[2], second[2], nearest[3], sum[2], mask, each;
  Buffer commands_, geometry, scene, list, counts, tiles, placed, scratch;
  std::vector<Buffer> keep;
  std::vector<std::array<Address, 2>> mesh_at;
  std::size_t triangles = 0, blas_bytes = 0, top_bytes = 0;
  bool by_thing_ = false;
  std::vector<U> tile_list;
  U runs[3][2]{}, ntiles = 0, instances = 0, top_moments = 8;
  bool camera_moves = false;
  std::vector<U> members;
  std::vector<Group> groups;
  std::vector<std::array<float, 4>> pattern_;
  VkQueryPool queries;
  double seconds = 0;
  // The top structures of the last build().
  std::vector<Structure> tops;
  std::vector<std::vector<VkAccelerationStructureGeometryKHR>> top_geometry;
  std::vector<VkAccelerationStructureBuildGeometryInfoKHR> top_builds;
  std::vector<VkAccelerationStructureBuildRangeInfoKHR> top_ranges;

  Push push(U step) const { Push p; p.scene = scene.a, p.list = list.a, p.step = step; return p; }
  void begin(VkCommandBuffer c, VkPipelineBindPoint at, VkPipeline p, const Push& v) {
    vkCmdBindPipeline(c, at, p);
    vkCmdBindDescriptorSets(c, at, g.pipes, 0, 1, &g.set, 0, nullptr);
    vkCmdPushConstants(c, g.pipes, VK_SHADER_STAGE_ALL, 0, sizeof v, &v);
  }
  void run(VkCommandBuffer c, VkPipeline p, const Push& v, U x, U y = 1) { begin(c, VK_PIPELINE_BIND_POINT_COMPUTE, p, v), vkCmdDispatch(c, x, y, 1), Gpu::barrier(c); }
  void indirect(VkCommandBuffer c, VkPipeline p, const Push& v, VkBuffer from) { begin(c, VK_PIPELINE_BIND_POINT_COMPUTE, p, v), vkCmdDispatchIndirect(c, from, 0), Gpu::barrier(c); }
  void zero(VkCommandBuffer c, VkBuffer b) { const U head[4] = {0, 1, 1, 0}; vkCmdUpdateBuffer(c, b, 0, 16, head), Gpu::barrier(c); }
  void clear(const Image& i) {
    g.once([&](VkCommandBuffer c) { const VkClearColorValue v{}; const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}; vkCmdClearColorImage(c, i.i, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &r); });
  }
  void raster(VkCommandBuffer c, U which, U step, float dx = 0, float dy = 0) {
    VkClearValue none{}, far{};
    VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, nullptr, ids[which].v, VK_IMAGE_LAYOUT_GENERAL, VK_RESOLVE_MODE_NONE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, none};
    VkRenderingAttachmentInfo z{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, nullptr, deep[which].v, VK_IMAGE_LAYOUT_GENERAL, VK_RESOLVE_MODE_NONE, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE, far};
    VkRenderingInfo r{VK_STRUCTURE_TYPE_RENDERING_INFO, nullptr, 0, {{0, 0}, {f.width, f.height}}, 1, 0, 1, &a, &z, nullptr};
    begin(c, VK_PIPELINE_BIND_POINT_GRAPHICS, g.raster(ids[which].samples), push(step));
    vkCmdBeginRendering(c, &r);
    const VkViewport vp{dx, dy, float(f.width), float(f.height), 0, 1};
    const VkRect2D sc{{0, 0}, {f.width, f.height}};
    vkCmdSetViewport(c, 0, 1, &vp), vkCmdSetScissor(c, 0, 1, &sc);
    for (U kind = 0; kind < 3; ++kind) {
      if (!runs[kind][1]) continue;
      vkCmdSetCullMode(c, kind == 0 ? VK_CULL_MODE_NONE : kind == 1 ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_BIT);
      vkCmdDrawIndirect(c, commands_.b, runs[kind][0] * 16ull, runs[kind][1], 16);
    }
    vkCmdEndRendering(c);
    Gpu::barrier(c);
  }

  // Draws that move as one and are culled alike share a structure, as the engine's scene for rays has them (rays.h).
  void group() {
    std::map<std::string, std::vector<U>> by;
    const bool baked = !env("BAKED").empty();
    for (U d = 0; d < f.draws.size(); ++d) {
      const Draw& x = f.draws[d];
      if (x.flags & 1) continue;
      const bool moves = x.flags & 4;
      std::string key(1, char('0' + (x.flags & 2)));
      if (!(baked && !moves)) key.append(reinterpret_cast<const char*>(&f.matrices[x.first]), (moves ? f.steps : 1) * sizeof(Matrix));
      by[key].push_back(d);
    }
    for (auto& [k, d] : by) {
      // A mover is its own structure per shape, so that many like ones share it only by their instances.
      Group x;
      x.draws = d, x.moves = f.draws[d[0]].flags & 4, x.first_member = U(members.size());
      members.insert(members.end(), d.begin(), d.end());
      groups.push_back(std::move(x));
    }
    // Movers of one mesh each: one structure a mesh.
    std::map<U, Structure> of_mesh;
    std::vector<VkTransformMatrixKHR> own;
    for (const Draw& d : f.draws) { VkTransformMatrixKHR m; std::memcpy(&m, &f.matrices[d.first], 48); own.push_back(m); }
    const Buffer transforms = g.upload(own);
    for (Group& x : groups) {
      const bool alone = x.draws.size() == 1;
      if (alone && of_mesh.contains(f.draws[x.draws[0]].mesh)) { x.s = of_mesh[f.draws[x.draws[0]].mesh]; continue; }
      std::vector<VkAccelerationStructureGeometryKHR> geo;
      std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges;
      std::vector<U> n;
      for (const U d : x.draws) {
        const Mesh& m = f.meshes[f.draws[d].mesh];
        VkAccelerationStructureGeometryKHR e{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, nullptr, VK_GEOMETRY_TYPE_TRIANGLES_KHR, {}, VK_GEOMETRY_OPAQUE_BIT_KHR};
        e.geometry.triangles = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR, nullptr, VK_FORMAT_R32G32B32_SFLOAT, {mesh_at[f.draws[d].mesh][0] + (m.bends ? 24ull * m.each * (f.steps / 2) : 0)}, 24, m.each - 1, VK_INDEX_TYPE_UINT32, {mesh_at[f.draws[d].mesh][1]}, {}};
        if (baked && !x.moves) e.geometry.triangles.transformData.deviceAddress = transforms.a + 48ull * d;
        geo.push_back(e), n.push_back(U(m.i.size() / 3)), ranges.push_back({n.back(), 0, 0, 0});
      }
      VkAccelerationStructureBuildGeometryInfoKHR b;
      x.s = g.structure(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, geo, n, false, 0, b);
      Buffer s = g.buffer(x.s.scratch + 256);
      b.scratchData.deviceAddress = (s.a + 255) / 256 * 256;
      const auto* r = ranges.data();
      g.once([&](VkCommandBuffer c) { g.vkCmdBuildAccelerationStructuresKHR(c, 1, &b, &r), Gpu::barrier(c); });
      g.free(s), blas_bytes += x.s.memory.n;
      if (alone) of_mesh[f.draws[x.draws[0]].mesh] = x.s;
    }
  }

  // M = Q U with U upper triangular: the driver's scale and shear, then its turn, then its shift.
  static VkSRTDataNV parted(const Matrix& m) {
    double q[3][3], u[3][3]{};
    for (int j = 0; j < 3; ++j) {
      double v[3] = {m.r[0][j], m.r[1][j], m.r[2][j]};
      for (int i = 0; i < j; ++i) {
        for (int a = 0; a < 3; ++a) u[i][j] += q[a][i] * v[a];
        for (int a = 0; a < 3; ++a) v[a] -= u[i][j] * q[a][i];
      }
      u[j][j] = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
      for (int a = 0; a < 3; ++a) q[a][j] = v[a] / std::max(u[j][j], 1e-30);
    }
    const double det = q[0][0] * (q[1][1] * q[2][2] - q[1][2] * q[2][1]) - q[0][1] * (q[1][0] * q[2][2] - q[1][2] * q[2][0]) + q[0][2] * (q[1][0] * q[2][1] - q[1][1] * q[2][0]);
    if (det < 0) { for (int a = 0; a < 3; ++a) q[a][2] = -q[a][2]; u[2][2] = -u[2][2]; }
    const double t = q[0][0] + q[1][1] + q[2][2];
    double x, y, z, w;
    if (t > 0) { const double s = std::sqrt(t + 1) * 2; w = s / 4, x = (q[2][1] - q[1][2]) / s, y = (q[0][2] - q[2][0]) / s, z = (q[1][0] - q[0][1]) / s; }
    else if (q[0][0] > q[1][1] && q[0][0] > q[2][2]) { const double s = std::sqrt(1 + q[0][0] - q[1][1] - q[2][2]) * 2; w = (q[2][1] - q[1][2]) / s, x = s / 4, y = (q[0][1] + q[1][0]) / s, z = (q[0][2] + q[2][0]) / s; }
    else if (q[1][1] > q[2][2]) { const double s = std::sqrt(1 + q[1][1] - q[0][0] - q[2][2]) * 2; w = (q[0][2] - q[2][0]) / s, x = (q[0][1] + q[1][0]) / s, y = s / 4, z = (q[1][2] + q[2][1]) / s; }
    else { const double s = std::sqrt(1 + q[2][2] - q[0][0] - q[1][1]) * 2; w = (q[1][0] - q[0][1]) / s, x = (q[0][2] + q[2][0]) / s, y = (q[1][2] + q[2][1]) / s, z = s / 4; }
    VkSRTDataNV o{};
    o.sx = float(u[0][0]), o.a = float(u[0][1]), o.b = float(u[0][2]), o.sy = float(u[1][1]), o.c = float(u[1][2]), o.sz = float(u[2][2]);
    o.qx = float(x), o.qy = float(y), o.qz = float(z), o.qw = float(w), o.tx = m.r[0][3], o.ty = m.r[1][3], o.tz = m.r[2][3];
    return o;
  }

  // `how`: m1 (all at `step`), m8, m8xK, motion. The records are written here, once: the engine's own kernel writes them
  // each frame, in some hundredths of a millisecond (shaders/rays/scene.slang).
  void build(const std::string& how, U step, int flip, const std::vector<U>& alone = {}) {
    for (auto& t : tops) g.free(t.memory);
    g.free(placed), g.free(scratch);
    tops.clear(), top_geometry.clear(), top_builds.clear(), top_ranges.clear();
    top_bytes = 0, instances = 0;
    const bool moves = how == "motion";
    if (moves && !g.motion) fail("the device has no structures that move with time");
    const U n = how == "none" ? 0 : how.starts_with("m8x") ? U(std::stoul(how.substr(3))) : 1;
    top_moments = how == "m1" || moves ? 1 : 8;
    const auto flags = [&](const Group& x) { return VkGeometryInstanceFlagsKHR((f.draws[x.draws[0]].flags & 2 ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0) | (flip ? VK_GEOMETRY_INSTANCE_TRIANGLE_FLIP_FACING_BIT_KHR : 0)); };
    const auto matrix = [&](const Group& x, U s) -> const Matrix& { static const Matrix same{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}}; const Draw& d = f.draws[x.draws[0]]; return !x.moves && !env("BAKED").empty() ? same : f.matrices[d.first + (x.moves ? s : 0)]; };
    std::vector<U> each_count;
    if (moves) {
      std::vector<VkAccelerationStructureMotionInstanceNV> all;
      for (const Group& x : groups) {
        VkAccelerationStructureMotionInstanceNV i{};
        if (!x.moves) {
          i.type = VK_ACCELERATION_STRUCTURE_MOTION_INSTANCE_TYPE_STATIC_NV;
          auto& s = i.data.staticInstance;
          std::memcpy(&s.transform, &matrix(x, 0), 48), s.instanceCustomIndex = x.first_member, s.mask = 0xff, s.instanceShaderBindingTableRecordOffset = 0, s.flags = flags(x), s.accelerationStructureReference = x.s.a;
        } else {
          i.type = VK_ACCELERATION_STRUCTURE_MOTION_INSTANCE_TYPE_SRT_MOTION_NV;
          auto& s = i.data.srtMotionInstance;
          s.transformT0 = parted(matrix(x, 0));
          // The last step is one short of the close: go on as far as it went.
          Matrix last = matrix(x, f.steps - 1);
          const Matrix& before = matrix(x, f.steps - 2);
          for (int r = 0; r < 3; ++r) for (int k = 0; k < 4; ++k) last.r[r][k] += last.r[r][k] - before.r[r][k];
          s.transformT1 = parted(last);
          const auto &a = s.transformT0;
          auto& b = s.transformT1;
          if (a.qx * b.qx + a.qy * b.qy + a.qz * b.qz + a.qw * b.qw < 0) b.qx = -b.qx, b.qy = -b.qy, b.qz = -b.qz, b.qw = -b.qw;
          s.instanceCustomIndex = x.first_member, s.mask = 0xff, s.instanceShaderBindingTableRecordOffset = 0, s.flags = flags(x), s.accelerationStructureReference = x.s.a;
        }
        all.push_back(i);
      }
      static_assert(sizeof(VkAccelerationStructureMotionInstanceNV) == 152);
      std::vector<std::uint8_t> bytes(all.size() * 160);  // the driver reads them 160 apart
      for (std::size_t k = 0; k < all.size(); ++k) std::memcpy(bytes.data() + 160 * k, &all[k], 152);
      placed = g.upload(bytes), each_count = {U(all.size())};
    } else {
      std::vector<VkAccelerationStructureInstanceKHR> all;
      for (U t = 0; t < n + alone.size(); ++t) {
        const std::size_t before = all.size();
        const bool one = t >= n || top_moments == 1;
        const U at_step = t >= n ? alone[t - n] : step;
        for (const Group& x : groups) {
          const U copies = x.moves && !one ? 8 : 1;
          for (U m = 0; m < copies; ++m) {
            VkAccelerationStructureInstanceKHR i{};
            const U s = one ? at_step : U((double(m * n + t) + .5) / (8 * n) * f.steps);
            std::memcpy(&i.transform, &matrix(x, s), 48);
            i.instanceCustomIndex = x.first_member, i.mask = copies > 1 ? 1u << m : 0xffu, i.flags = flags(x), i.accelerationStructureReference = x.s.a;
            all.push_back(i);
          }
        }
        each_count.push_back(U(all.size() - before));
      }
      placed = g.upload(all);
    }
    std::size_t need = 0, from = 0;
    top_geometry.resize(each_count.size()), top_builds.resize(each_count.size()), top_ranges.resize(each_count.size());
    for (U t = 0; t < each_count.size(); ++t) {
      VkAccelerationStructureGeometryKHR e{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, nullptr, VK_GEOMETRY_TYPE_INSTANCES_KHR, {}, 0};
      e.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, nullptr, VK_FALSE, {placed.a + from * 64}};
      from += each_count[t], instances += each_count[t];
      top_geometry[t] = {e};
      tops.push_back(g.structure(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, top_geometry[t], {each_count[t]}, moves, each_count[t], top_builds[t]));
      top_ranges[t] = {each_count[t], 0, 0, 0};
      need = std::max(need, tops.back().scratch), top_bytes += tops.back().memory.n;
    }
    need = (need + 255) / 256 * 256;
    scratch = g.buffer(need * tops.size() + 256);
    for (U t = 0; t < tops.size(); ++t) top_builds[t].scratchData.deviceAddress = (scratch.a + 255) / 256 * 256 + need * t, g.bind(t, tops[t]);
    g.once([&](VkCommandBuffer c) { rebuild(c); });
  }
  void rebuild(VkCommandBuffer c) {
    std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> r;
    for (U t = 0; t < tops.size(); ++t) r.push_back(&top_ranges[t]), top_builds[t].pGeometries = top_geometry[t].data();
    g.vkCmdBuildAccelerationStructuresKHR(c, U(tops.size()), top_builds.data(), r.data());
    Gpu::barrier(c);
  }

  // ---- where rays go --------------------------------------------------------------------------------------------------------
  // `rays` more places beside a view's own, so that all together share out the pixel evenly, for straight edges at any angle.
  static std::vector<std::array<double, 2>> more_places(U samples, U rays) {
    std::vector<std::array<double, 2>> own;
    if (samples == 4) own = {{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}};
    else own = {{.5625, .3125}, {.4375, .6875}, {.8125, .5625}, {.3125, .1875}, {.1875, .8125}, {.0625, .4375}, {.6875, .9375}, {.9375, .0625}};
    const U n = samples + rays;
    const auto miss = [&](const std::vector<std::array<double, 2>>& p) {  // the mean square error of an edge's area
      double e = 0;
      for (int a = 0; a < 32; ++a) {
        const double t = 3.14159265358979 * (a + .37) / 32, c = std::cos(t), s = std::sin(t);
        for (int o = 0; o < 24; ++o) {
          const double off = (o + .5) / 24 * (std::fabs(c) + std::fabs(s)) + std::min(c, 0.) + std::min(s, 0.);
          // The area below the line inside the unit square, by its clipped polygon.
          std::vector<std::array<double, 2>> q{{0, 0}, {1, 0}, {1, 1}, {0, 1}}, r;
          for (std::size_t i = 0; i < 4; ++i) {
            const auto &A = q[i], &B = q[(i + 1) % 4];
            const double da = c * A[0] + s * A[1] - off, db = c * B[0] + s * B[1] - off;
            if (da <= 0) r.push_back(A);
            if ((da < 0) != (db < 0)) { const double k = da / (da - db); r.push_back({A[0] + k * (B[0] - A[0]), A[1] + k * (B[1] - A[1])}); }
          }
          double area = 0;
          for (std::size_t i = 0; i < r.size(); ++i) area += r[i][0] * r[(i + 1) % r.size()][1] - r[(i + 1) % r.size()][0] * r[i][1];
          double in = 0;
          for (const auto& x : p) in += c * x[0] + s * x[1] <= off;
          e += std::pow(in / double(p.size()) - std::fabs(area) / 2, 2);
        }
      }
      return e;
    };
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> one(0, 1);
    std::vector<std::array<double, 2>> p = own;
    for (U k = samples; k < n; ++k) p.push_back({one(rng), one(rng)});
    double best = miss(p), heat = best / n;
    for (int i = 0; i < 6000; ++i, heat *= .999) {
      auto q = p;
      auto& x = q[samples + U(one(rng) * rays) % rays];
      const double far = .3 * std::pow(.9995, i) + .01;
      x = {std::clamp(x[0] + far * (one(rng) - .5) * 2, .002, .998), std::clamp(x[1] + far * (one(rng) - .5) * 2, .002, .998)};
      const double e = miss(q);
      if (e < best || one(rng) < std::exp((best - e) / heat)) p = q, best = e;
    }
    return {p.begin() + samples, p.end()};
  }
  static std::string places(U samples, U rays) {
    std::string d = " '-DPLACES=";
    const auto at = more_places(samples, rays);
    for (U k = 0; k < rays; ++k) d += (k ? "," : "") + std::string("{") + std::to_string(at[k][0]) + "," + std::to_string(at[k][1]) + "}";
    return d + "'";
  }
  // The blur's rays: for each count, sixteen runs, one for each pixel of a 4 x 4 block. A run is even in time and in place;
  // all runs together are finer in both. Sobol's first three dimensions, each scrambled.
  void pattern() {
    pattern_.clear();
    for (const U rays : {4u, 8u, 16u, 32u, 64u}) {
      static const U poly[3][3] = {{0, 0, 0}, {1, 0, 1}, {2, 1, 3}};  // degree, coefficient, first directions packed
      U v[3][16];
      for (U b = 0; b < 16; ++b) v[0][b] = 1u << (31 - b);
      { U m[16] = {1}; for (U b = 0; b < 16; ++b) { if (b) m[b] = m[b - 1] * 2 ^ m[b - 1]; v[1][b] = m[b] << (31 - b); } }
      { U m[16] = {1, 3}; for (U b = 0; b < 16; ++b) { if (b > 1) m[b] = m[b - 1] * 2 ^ m[b - 2] * 4 ^ m[b - 2]; v[2][b] = m[b] << (31 - b); } }
      (void)poly;
      const auto scrambled = [](U x, U seed) {  // Owen's, by a hash of the higher bits (Laine and Karras)
        U r = 0;
        for (U b = 0; b < 32; ++b) r |= (x >> b & 1) << (31 - b);
        r += seed, r ^= r * 0x6c50b47cu, r ^= r * 0xb82f1e52u, r ^= r * 0xc7afe638u, r ^= r * 0x8d22f6e6u;
        U o = 0;
        for (U b = 0; b < 32; ++b) o |= (r >> b & 1) << (31 - b);
        return o;
      };
      static const U order[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};  // neighbours far apart in the sequence
      for (U cell = 0; cell < 16; ++cell)
        for (U r = 0; r < rays; ++r) {
          const U i = order[cell] * rays + r;
          float at[3];
          for (U d = 0; d < 3; ++d) {
            U x = 0;
            for (U b = 0; b < 16; ++b) if (i >> b & 1) x ^= v[d][b];
            at[d] = std::min(float(double(scrambled(x, 0x9e3779b9u * (d + 1) + 17)) / 4294967296.), .999999f);
          }
          pattern_.push_back({at[0], at[1], at[2], 0});
        }
    }
  }
  void choose_pattern(U rays) {
    U at = 0;
    for (const U r : {4u, 8u, 16u, 32u, 64u}) { if (r == rays) break; at += 16 * r; }
    const Address a = keep[9].a + 16ull * at;
    g.once([&](VkCommandBuffer c) { vkCmdUpdateBuffer(c, scene.b, offsetof(SceneData, pattern), 8, &a); });
  }

  // ---- running, timing, pictures ------------------------------------------------------------------------------------------------
  void play(const std::vector<Pass>& passes) { g.once([&](VkCommandBuffer c) { for (const Pass& p : passes) p.go(c); }); }
  static std::string smi() {
    std::string o;
    if (FILE* p = popen("nvidia-smi --query-gpu=clocks.sm,power.draw --format=csv,noheader,nounits 2>/dev/null", "r")) {
      char t[128];
      if (std::fgets(t, sizeof t, p)) o = t;
      pclose(p);
    }
    while (!o.empty() && (o.back() == '\n' || o.back() == ' ')) o.pop_back();
    return o;
  }
  void time(const std::string& name, const std::vector<Pass>& passes, const std::string& more) {
    std::printf("{\"what\":\"arm\",\"name\":\"%s\",\"size\":\"%ux%u\"%s", name.c_str(), f.width, f.height, more.c_str());
    if (seconds > 0) {
      std::vector<std::vector<double>> took(passes.size());
      std::vector<double> whole;
      std::vector<VkCommandBuffer> lists;
      std::vector<VkFence> fences;
      for (U k = 0; k < kFlight; ++k) {
        auto c = g.list();
        vkCmdResetQueryPool(c, queries, k * kQueries, kQueries);
        U q = k * kQueries;
        Gpu::barrier(c);
        vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queries, q++);
        for (const Pass& p : passes) p.go(c), vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, queries, q++);
        VK(vkEndCommandBuffer(c));
        lists.push_back(c);
        VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
        VkFence fence;
        VK(vkCreateFence(g.device, &fi, nullptr, &fence));
        fences.push_back(fence);
      }
      const auto t0 = std::chrono::steady_clock::now();
      const auto since = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
      std::string at;
      U sent = 0;
      for (; since() < seconds; ++sent) {
        const U k = sent % kFlight;
        if (sent >= kFlight) {
          VK(vkWaitForFences(g.device, 1, &fences[k], VK_TRUE, ~0ull));
          VK(vkResetFences(g.device, 1, &fences[k]));
          std::uint64_t t[kQueries];
          VK(vkGetQueryPoolResults(g.device, queries, k * kQueries, U(passes.size()) + 1, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
          if (since() > seconds * .3) {
            for (U i = 0; i < passes.size(); ++i) took[i].push_back(double(t[i + 1] - t[i]) * g.period / 1e6);
            whole.push_back(double(t[passes.size()] - t[0]) * g.period / 1e6);
          }
        }
        g.submit(lists[k], fences[k]);
        if (at.empty() && since() > seconds * .5) at = smi();  // while three lists are waiting
      }
      VK(vkDeviceWaitIdle(g.device));
      const auto middle = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return v.empty() ? 0 : v[v.size() / 2]; };
      std::printf(",\"ms\":{");
      for (U i = 0; i < passes.size(); ++i) std::printf("%s\"%s\":%.4f", i ? "," : "", passes[i].name.c_str(), middle(took[i]));
      const auto comma = at.find(',');
      std::printf("},\"whole\":%.4f,\"runs\":%zu,\"mhz\":%s,\"watt\":%s", middle(whole), whole.size(), comma == std::string::npos ? "0" : at.substr(0, comma).c_str(), comma == std::string::npos ? "0" : at.substr(comma + 1).c_str());
      for (auto x : fences) vkDestroyFence(g.device, x, nullptr);
      vkFreeCommandBuffers(g.device, g.pool, kFlight, lists.data());
    }
    std::printf("}\n"), std::fflush(stdout);
  }
  void save(const std::string& name, const Image (&from)[2], U texel, const char* kind) {
    if (out_ == "-") return;
    const U m = f.margin, w = f.width - 2 * m, h = f.height - 2 * m;
    const std::size_t one = std::size_t(w) * h * texel;
    Buffer b = g.buffer(2 * one, true);
    g.once([&](VkCommandBuffer c) {
      for (U k = 0; k < 2; ++k) {
        VkBufferImageCopy r{k * one, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {std::int32_t(m), std::int32_t(m), 0}, {w, h, 1}};
        vkCmdCopyImageToBuffer(c, from[k].i, VK_IMAGE_LAYOUT_GENERAL, b.b, 1, &r);
      }
      Gpu::barrier(c);
    });
    std::ofstream(out_ + "." + name + "." + kind, std::ios::binary).write(static_cast<const char*>(b.p), std::streamsize(2 * one));
    g.free(b);
  }
};
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 6) fail("usage: pld-rays FILE WIDTH HEIGHT OUT COMMAND...");
  Gpu g;
  Frame f(argv[1]);
  f.resize(U(std::stoul(argv[2])), U(std::stoul(argv[3]))), f.pad(U(std::stoul(env("MARGIN", "0"))));
  Study s(g, f, argv[4]);
  for (int i = 5; i < argc; ++i) {
    const std::string c = argv[i];
    const auto colon = c.find(':');
    std::vector<std::string> a;
    if (colon != std::string::npos) { std::stringstream in(c.substr(colon + 1)); for (std::string x; std::getline(in, x, ',');) a.push_back(x); }
    const std::string what = c.substr(0, colon);
    const auto n = [&](std::size_t k, U other = 0) { return k < a.size() ? U(std::stoul(a[k])) : other; };
    if (what == "facts") s.facts();
    else if (what == "truth") s.truth(n(0), n(1), a.size() > 2 ? int(n(2)) : -1);
    else if (what == "agree") s.agree(n(0));
    else if (what == "edge") s.edge(a.at(0), n(1), n(2), n(3), n(4));
    else if (what == "look") s.look(a.at(0), n(1), n(2), n(3), n(4), a.at(5), a.size() > 6 ? std::stod(a[6]) : 0);
    else if (what == "blur") s.blur(a.at(0), n(1), a.at(2), n(3), n(4), n(5));
    else fail("no command " + what);
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-rays: " << e.what() << '\n';
  return 1;
}
