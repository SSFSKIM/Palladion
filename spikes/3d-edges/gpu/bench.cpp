// pld-edges-gpu: what each way of cleaning a solid's edges costs on a GPU, and its picture.
//
//   pld-edges-gpu SHADERS WIDTH HEIGHT REPEATS FORM,FORM,... [OUT] FILE...
//
// FORM: 4, 8 or 16 samples of ids (16 as 2 x 2 pixels of four), or four with exact areas at 64 places in the tiles with an
// edge: 4+areas[r][t] (t: half planes from a table, r: the sides' neighbours too) and 4+lean[r|3] (3: three steps of neighbours), which finds the surface
// of a pixel only where there is one, names only what is seen beside an open pixel, and looks at boxes before planes,
// 4+swift[1|3|3s] (swift.slang), and 4+quick[0|3][d]: the same where a pixel itself or one
// beside it has several surfaces (d: or another than one beside it,
// which 4+fast does as well, with a kernel of its own for tiles of many triangles, and 4+fuse, which makes a
// triangle's sides where it is named, and 4+join:A-B, where pixels of up to A triangles, those of up to B and the rest
// have a kernel each, side by side where they can; and 4+after:C, four samples as they are, then areas for the pixels
// whose own surfaces show more than C apart (OKLab x 100; 4, 8, 16, 32) and the eight round each, or with 4+seen:C
// for those round which the picture differs so much, and 4+few:C the same but crowded pixels stay as they were; 0: only what the samples see, 3: three steps of neighbours).
// A line of JSON for each file and form: microseconds of each pass (median, and the least), the megabytes of ids and
// depth, and what the passes counted. With OUT (not "-") the last picture: OUT.<form>.f32, eight floats a pixel, display-
// linear light with the weight of what is lit, then radiance; pld-edges --also reads it.
#include <vulkan/vulkan.h>

#include <chrono>
#include <cstdio>
#include <functional>
#include <span>
#include <cstring>
#include <iostream>
#include <sstream>

#include "../solids.h"

using namespace edges;
namespace {
#include "../../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"
void check(VkResult r, const char* what) { if (r != VK_SUCCESS) throw std::runtime_error(std::string(what) + ": " + std::to_string(int(r))); }
VkDevice dev;
VkPhysicalDevice phys;
VkPhysicalDeviceMemoryProperties mem;
VkQueue queue;
U family = 0;

struct Buffer { VkBuffer b{}; VkDeviceMemory m{}; std::byte* at{}; VkDeviceAddress address{}; VkDeviceSize size{}; };
U memory_of(U bits, VkMemoryPropertyFlags want) {
  for (U i = 0; i < mem.memoryTypeCount; ++i) if (bits >> i & 1 && (mem.memoryTypes[i].propertyFlags & want) == want) return i;
  throw std::runtime_error("no such memory");
}
Buffer buffer(VkDeviceSize size, bool host_read = false) {
  Buffer o;
  o.size = std::max<VkDeviceSize>(size, 256);
  VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  ci.size = o.size, ci.usage = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
  check(vkCreateBuffer(dev, &ci, nullptr, &o.b), "buffer");
  VkMemoryRequirements r;
  vkGetBufferMemoryRequirements(dev, o.b, &r);
  VkMemoryAllocateFlagsInfo f{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
  f.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &f};
  a.allocationSize = r.size;
  a.memoryTypeIndex = memory_of(r.memoryTypeBits, host_read ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                                                            : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  check(vkAllocateMemory(dev, &a, nullptr, &o.m), "memory");
  check(vkBindBufferMemory(dev, o.b, o.m, 0), "bind");
  check(vkMapMemory(dev, o.m, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&o.at)), "map");
  VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, o.b};
  o.address = vkGetBufferDeviceAddress(dev, &ai);
  return o;
}
void drop(Buffer& b) { vkDestroyBuffer(dev, b.b, nullptr), vkFreeMemory(dev, b.m, nullptr), b = {}; }

struct Image { VkImage i{}; VkDeviceMemory m{}; VkImageView v{}; VkDeviceSize size{}; };
Image image(U w, U h, VkFormat format, U samples, VkImageUsageFlags usage) {
  Image o;
  VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  ci.imageType = VK_IMAGE_TYPE_2D, ci.format = format, ci.extent = {w, h, 1}, ci.mipLevels = ci.arrayLayers = 1, ci.samples = VkSampleCountFlagBits(samples), ci.usage = usage;
  check(vkCreateImage(dev, &ci, nullptr, &o.i), "image");
  VkMemoryRequirements r;
  vkGetImageMemoryRequirements(dev, o.i, &r);
  o.size = r.size;
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  a.allocationSize = r.size, a.memoryTypeIndex = memory_of(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  check(vkAllocateMemory(dev, &a, nullptr, &o.m), "image memory");
  check(vkBindImageMemory(dev, o.i, o.m, 0), "bind image");
  VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  vi.image = o.i, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = format;
  vi.subresourceRange = {VkImageAspectFlags(format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1};
  check(vkCreateImageView(dev, &vi, nullptr, &o.v), "view");
  return o;
}
void drop(Image& i) { vkDestroyImageView(dev, i.v, nullptr), vkDestroyImage(dev, i.i, nullptr), vkFreeMemory(dev, i.m, nullptr), i = {}; }

VkShaderModule module_of(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), {});
  if (text.empty()) throw std::runtime_error("no shader " + path);
  VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
  ci.codeSize = text.size(), ci.pCode = reinterpret_cast<const uint32_t*>(text.data());
  VkShaderModule m;
  check(vkCreateShaderModule(dev, &ci, nullptr, &m), "module");
  return m;
}

struct GScene {  // scene.slang's
  Step step;
  float origin[4], ahead[4], across[4], down[4], px[2];
  U size[2], tiles[2], pad[2];
  std::uint64_t records, chunks;
};
struct GChunk { U draw, both, count, first; std::uint64_t mesh, indices, ring, pad; };
static_assert(sizeof(GScene) == 352 + 64 + 32 + 16 && sizeof(GChunk) == 48);
constexpr U kChunk = 128;

using M4 = std::array<double, 16>;  // columns
M4 mul(const M4& a, const M4& b) { M4 o{}; for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) for (int k = 0; k < 4; ++k) o[4 * c + r] += a[4 * k + r] * b[4 * c + k]; return o; }
M4 inverse(M4 m) {
  M4 o{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (int c = 0; c < 4; ++c) {
    int p = c;
    for (int r = c; r < 4; ++r) if (std::abs(m[4 * c + r]) > std::abs(m[4 * c + p])) p = r;
    for (int k = 0; k < 4; ++k) std::swap(m[4 * k + c], m[4 * k + p]), std::swap(o[4 * k + c], o[4 * k + p]);
    const double d = m[4 * c + c];
    for (int k = 0; k < 4; ++k) m[4 * k + c] /= d, o[4 * k + c] /= d;
    for (int r = 0; r < 4; ++r) if (r != c) { const double f = m[4 * c + r]; for (int k = 0; k < 4; ++k) m[4 * k + r] -= f * m[4 * k + c], o[4 * k + r] -= f * o[4 * k + c]; }
  }
  return o;
}
float half(std::uint16_t h) {
  const U s = h >> 15, e = h >> 10 & 31, m = h & 1023;
  const float v = e == 0 ? float(m) * std::ldexp(1.f, -24) : e == 31 ? INFINITY : std::ldexp(1.f + float(m) / 1024.f, int(e) - 15);
  return s ? -v : v;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 8) throw std::invalid_argument("usage: pld-edges-gpu SHADERS WIDTH HEIGHT REPEATS FORM,... OUT|- FILE...");
  const std::string shaders = argv[1], out = argv[6];
  const U W = U(std::stoul(argv[2])), H = U(std::stoul(argv[3])), repeats = U(std::stoul(argv[4]));
  std::vector<std::string> forms;
  { std::stringstream s(argv[5]); for (std::string f; std::getline(s, f, ',');) forms.push_back(f); }

  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  ici.pApplicationInfo = &app;
  VkInstance instance;
  check(vkCreateInstance(&ici, nullptr, &instance), "instance");
  U n = 1;
  vkEnumeratePhysicalDevices(instance, &n, &phys);
  if (!n) throw std::runtime_error("no device");
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(phys, &props);
  vkGetPhysicalDeviceMemoryProperties(phys, &mem);
  std::fprintf(stderr, "%s; samples of colour %x, of integer colour %x, of depth %x\n", props.deviceName, props.limits.framebufferColorSampleCounts, props.limits.sampledImageIntegerSampleCounts,
               props.limits.framebufferDepthSampleCounts);
  std::vector<VkQueueFamilyProperties> fam(16);
  U nf = 16;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &nf, fam.data());
  for (family = 0; !(fam[family].queueFlags & VK_QUEUE_GRAPHICS_BIT);) ++family;
  const float one = 1;
  VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
  qi.queueFamilyIndex = family, qi.queueCount = 1, qi.pQueuePriorities = &one;
  VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  f13.dynamicRendering = f13.synchronization2 = f13.shaderDemoteToHelperInvocation = f13.maintenance4 = VK_TRUE;
  VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
  f12.bufferDeviceAddress = f12.scalarBlockLayout = f12.hostQueryReset = VK_TRUE;
  VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
  f11.shaderDrawParameters = f11.variablePointers = f11.variablePointersStorageBuffer = VK_TRUE;
  VkPhysicalDeviceFeatures2 feat{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
  feat.features.shaderInt64 = VK_TRUE;
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &feat};
  di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi;
  check(vkCreateDevice(phys, &di, nullptr, &dev), "device");
  vkGetDeviceQueue(dev, family, 0, &queue);

  VkDescriptorSetLayoutBinding binds[6];
  for (U i = 0; i < 6; ++i) binds[i] = {i, i ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
  VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  li.bindingCount = 6, li.pBindings = binds;
  VkDescriptorSetLayout set_layout;
  check(vkCreateDescriptorSetLayout(dev, &li, nullptr, &set_layout), "set layout");
  const VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, 128};
  VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  pli.setLayoutCount = 1, pli.pSetLayouts = &set_layout, pli.pushConstantRangeCount = 1, pli.pPushConstantRanges = &range;
  VkPipelineLayout layout;
  check(vkCreatePipelineLayout(dev, &pli, nullptr, &layout), "layout");
  const auto compute = [&](const std::string& name, const char* entry) {
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module_of(shaders + "/" + name + ".spv"), entry, nullptr};
    ci.layout = layout;
    VkPipeline p;
    check(vkCreateComputePipelines(dev, {}, 1, &ci, nullptr, &p), "compute pipeline");
    return p;
  };
  const auto raster = [&](U samples) {
    const VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, module_of(shaders + "/vs.spv"), "main", nullptr},
                                                       {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, module_of(shaders + "/fs.spv"), "main", nullptr}};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VkSampleCountFlagBits(samples);
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE, ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    VkPipelineColorBlendAttachmentState at{};
    at.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1, cb.pAttachments = &at;
    const VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2, dy.pDynamicStates = dyn;
    const VkFormat id = VK_FORMAT_R32_UINT;
    VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    ri.colorAttachmentCount = 1, ri.pColorAttachmentFormats = &id, ri.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri};
    ci.stageCount = 2, ci.pStages = stages, ci.pVertexInputState = &vi, ci.pInputAssemblyState = &ia, ci.pViewportState = &vp, ci.pRasterizationState = &rs, ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds, ci.pColorBlendState = &cb, ci.pDynamicState = &dy, ci.layout = layout;
    VkPipeline p;
    check(vkCreateGraphicsPipelines(dev, {}, 1, &ci, nullptr, &p), "raster pipeline");
    return p;
  };

  VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pi.queueFamilyIndex = family, pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  VkCommandPool pool;
  check(vkCreateCommandPool(dev, &pi, nullptr, &pool), "pool");
  constexpr U kTimes = 16;
  VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qpi.queryType = VK_QUERY_TYPE_TIMESTAMP, qpi.queryCount = kTimes;
  const VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 64}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 320}};
  VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpi.maxSets = 64, dpi.poolSizeCount = 2, dpi.pPoolSizes = sizes, dpi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  VkDescriptorPool dpool;
  check(vkCreateDescriptorPool(dev, &dpi, nullptr, &dpool), "descriptor pool");

  // Half planes by the way they face (512 round) and by how far the middle lies in (128 over the pixel): areas.slang's TABLE.
  Buffer table = buffer(512 * 128 * 8);
  {
    auto* to = reinterpret_cast<U*>(table.at);
    for (U t = 0; t < 512; ++t) {
      const double turn = t / 128., u = turn < 2 ? turn - 1 : 3 - turn;  // b, with |a| + |b| = 1
      double a = turn < 2 ? 1 - std::abs(u) : -(1 - std::abs(u)), b = u;
      const double size = std::hypot(a, b);
      a /= size, b /= size;
      for (U d = 0; d < 128; ++d) {
        const double c = (d + .5) * 1.4144 / 128 - .7072;
        U m[2] = {0, 0};
        for (U k = 0; k < 64; ++k) if (c + a * (kG2SampleX[k] / 128. - .5) + b * (kG2SampleY[k] / 128. - .5) >= 0) m[k / 32] |= 1u << k % 32;
        to[2 * (t * 128 + d)] = m[0], to[2 * (t * 128 + d) + 1] = m[1];
      }
    }
  }
  const U tiles_x = (W + 7) / 8, tiles_y = (H + 7) / 8;
  constexpr U kInFlight = 2;
  struct Slot { VkCommandBuffer cb; VkFence fence; VkQueryPool times; Buffer counter, open, list, counts; };
  std::array<Slot, kInFlight> slots;
  for (Slot& s : slots) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
    check(vkAllocateCommandBuffers(dev, &ai, &s.cb), "command buffer");
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    check(vkCreateFence(dev, &fi, nullptr, &s.fence), "fence");
    check(vkCreateQueryPool(dev, &qpi, nullptr, &s.times), "queries");
    s.counts = buffer(256), s.counter = buffer(1024), s.open = buffer(VkDeviceSize(tiles_x) * tiles_y * 8), s.list = buffer(16 + VkDeviceSize(tiles_x) * tiles_y * 8);
  }
  const U rest_capacity = std::max(W * H, 1u << 20) * 3 / 2;
  Buffer rest = buffer(VkDeviceSize(rest_capacity) * 32);
  const U item_capacity = std::max(W * H, 1u << 20) * 3;
  Buffer items = buffer(VkDeviceSize(item_capacity) * 8), touch = buffer(VkDeviceSize(item_capacity) * 8), several = buffer(VkDeviceSize(tiles_x) * tiles_y * 16), planes = buffer(VkDeviceSize(item_capacity) * 64), named = buffer(VkDeviceSize(tiles_x) * tiles_y * 16), pixels = buffer(VkDeviceSize(W) * H * 8);
  Image k = image(W, H, VK_FORMAT_R32G32_UINT, 1, VK_IMAGE_USAGE_STORAGE_BIT), s_ = image(W, H, VK_FORMAT_R32G32_UINT, 1, VK_IMAGE_USAGE_STORAGE_BIT), more = image(W, H, VK_FORMAT_R32_UINT, 1, VK_IMAGE_USAGE_STORAGE_BIT);
  Image ow = image(W, H, VK_FORMAT_R16G16B16A16_SFLOAT, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT), l = image(W, H, VK_FORMAT_R16G16B16A16_SFLOAT, 1, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);

  for (int file = 7; file < argc; ++file) {
    Solids scene(argv[file]);
    for (Mesh& m : scene.meshes) m.find_rings();
    // The scene's buffers.
    std::vector<Buffer> owned;
    std::vector<std::array<std::uint64_t, 3>> meshes;
    for (const Mesh& m : scene.meshes) {
      Buffer b = buffer(m.vertices.size() * 4 + m.indices.size() * 8);
      std::memcpy(b.at, m.vertices.data(), m.vertices.size() * 4), std::memcpy(b.at + m.vertices.size() * 4, m.indices.data(), m.indices.size() * 4);
      std::memcpy(b.at + m.vertices.size() * 4 + m.indices.size() * 4, m.ring.data(), m.ring.size() * 4);
      owned.push_back(b), meshes.push_back({b.address, b.address + m.vertices.size() * 4, b.address + m.vertices.size() * 4 + m.indices.size() * 4});
    }
    Buffer records = buffer(scene.records.size() * sizeof(Record));
    std::memcpy(records.at, scene.records.data(), scene.records.size() * sizeof(Record));
    std::vector<GChunk> chunks;
    struct DrawPush { std::uint64_t records, vertices, indices; U draw, both, first, pad; U count; };
    std::vector<DrawPush> draws;
    U next = 1, triangles = 0;
    for (const Draw& d : scene.draws) {
      if (d.translucent) continue;
      const U count = U(scene.meshes[d.mesh].indices.size() / 3);
      const auto& at = meshes[d.mesh];
      draws.push_back({records.address, at[0], at[1], d.draw, d.both_sides, next, 0, count * 3});
      for (U t = 0; t < count; t += kChunk) chunks.push_back({d.draw, d.both_sides, count, next, at[0], at[1] + 12 * std::uint64_t(t), at[2] + 12 * std::uint64_t(t), 0});
      next = U(chunks.size()) * kChunk + 1, triangles += count;
    }
    Buffer chunk = buffer(chunks.size() * sizeof(GChunk));
    std::memcpy(chunk.at, chunks.data(), chunks.size() * sizeof(GChunk));
    Buffer world = buffer(sizeof(GScene));
    {
      GScene g{};
      g.step = scene.step, g.size[0] = W, g.size[1] = H, g.tiles[0] = tiles_x, g.tiles[1] = tiles_y, g.px[0] = 2.f / float(W), g.px[1] = 2.f / float(H), g.records = records.address, g.chunks = chunk.address;
      // The camera from a draw's two matrices: P V = mvp M^-1.
      for (const Draw& d : scene.draws) {
        const Record& r = scene.records[d.draw];
        M4 mvp, model;
        std::copy_n(r.mvp, 16, mvp.begin()), std::copy_n(r.model, 16, model.begin());
        double size = 0;
        for (int i = 0; i < 3; ++i) size = std::max(size, std::abs(model[i]));
        const double det = model[0] * (model[5] * model[10] - model[6] * model[9]) - model[4] * (model[1] * model[10] - model[2] * model[9]) + model[8] * (model[1] * model[6] - model[2] * model[5]);
        if (!(std::abs(det) > 1e-9 * size * size * size)) continue;
        const M4 pv = mul(mvp, inverse(model)), back = inverse(pv);
        const auto at = [&](double x, double y, double z, double w) { std::array<double, 4> o{}; for (int i = 0; i < 4; ++i) o[std::size_t(i)] = back[std::size_t(i)] * x + back[std::size_t(4 + i)] * y + back[std::size_t(8 + i)] * z + back[std::size_t(12 + i)] * w; return o; };
        const bool perspective = scene.step.camPos[3] > .5f;
        const double* cam = nullptr;
        (void)cam;
        // Two depths on a line of sight; its way for each unit of depth.
        const auto ray = [&](double px, double py, double* from, double* way) {
          const double x = px * 2 / W - 1, y = 1 - py * 2 / H;
          std::array<double, 3> p[2];
          for (int i = 0; i < 2; ++i) { const auto q = at(x, y, i ? .9 : .1, 1); for (std::size_t c = 0; c < 3; ++c) p[i][c] = q[c] / q[3]; }
          double deep[2];
          for (int i = 0; i < 2; ++i) { deep[i] = 0; for (std::size_t c = 0; c < 3; ++c) deep[i] += (double(scene.step.camPos[c]) - p[i][c]) * scene.step.camBack[c]; }
          for (std::size_t c = 0; c < 3; ++c) way[c] = (p[1][c] - p[0][c]) / (deep[1] - deep[0]), from[c] = p[0][c] - way[c] * deep[0];
        };
        double f0[3], w0[3], f1[3], w1[3], f2[3], w2[3];
        ray(0, 0, f0, w0), ray(W, 0, f1, w1), ray(0, H, f2, w2);
        double side = 0;
        for (int c = 0; c < 3; ++c) {
          g.origin[c] = float(f0[c]), g.ahead[c] = float(w0[c]);
          g.across[c] = float((perspective ? w1[c] - w0[c] : f1[c] - f0[c]) / W), g.down[c] = float((perspective ? w2[c] - w0[c] : f2[c] - f0[c]) / H);
          side += double(g.across[c]) * g.across[c];
        }
        g.origin[3] = perspective, g.across[3] = float(std::sqrt(side));
        break;
      }
      std::memcpy(world.at, &g, sizeof g);
    }

    for (std::string form : forms) {
      const std::string whole = form, most = form.find(':') == form.npos ? "" : form.substr(form.find(':') + 1);  // :4, :3: so many surfaces a pixel in the first kernel; :m6, :m10, :m6s3: so many triangles, the rest to csCrowd
      form = form.substr(0, form.find(':'));
      const bool few = form == "4+few", seen = few || form == "4+seen", after = seen || form == "4+after", join = form == "4+join", fuse = join || form == "4+fuse", fast = fuse || form == "4+fast", quick = fast || form.starts_with("4+quick"), swift = quick || form.starts_with("4+swift"), lean = swift || form.starts_with("4+lean"), split = after || lean || form.starts_with("4+areas");
      const U samples = split ? 4 : U(std::stoul(form)), msaa = samples == 16 ? 4 : samples, scale = samples == 16 ? 2 : 1;
      Image ids = image(W * scale, H * scale, VK_FORMAT_R32_UINT, msaa, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
      Image depth = image(W * scale, H * scale, VK_FORMAT_D32_SFLOAT, msaa, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
      const VkPipeline draw_pipe = raster(msaa), find = compute(quick ? "find1q" : lean ? "find1" : "find" + std::to_string(samples), "main"), shade = compute(seen ? "shown" : after ? "shade" + most : "shade", "main");
      const VkPipeline open = split ? compute(seen ? "apart" + most : after ? "spread" : quick ? fast || form.ends_with("d") ? "spreadd" : "spread" : lean ? "openl" : "open", "main") : VK_NULL_HANDLE;
      const bool table_form = form.ends_with("t"), ring_form = form.starts_with("4+areasr") || form == "4+leanr";
      const VkPipeline naming = after ? compute("namea", "main") : fast ? compute(fuse && !join ? "nameff" : "namef", "main") : quick ? compute(form.starts_with("4+quick3") ? "name3q" : form.starts_with("4+quick0") ? "name0q" : "nameq", "main") : swift ? compute(form == "4+swift3" ? "name3l" : form == "4+swift3s" ? "name3s" : form == "4+swift1" ? "namel" : "names", "main") : split ? compute(std::string(form == "4+lean3" ? "name3" : ring_form ? "namer" : "name") + (lean ? "l" : ""), "main") : VK_NULL_HANDLE, args = split ? compute("args", "main") : VK_NULL_HANDLE,
                       setup = split ? compute(swift ? "setups" : "setup", "main") : VK_NULL_HANDLE, areas = split ? compute(few ? "areasf" : after ? "areasa" : join ? "first" + most.substr(0, most.find('-')) : swift ? most.starts_with("m") ? "swift" + most : most == "4" ? "swift4" : most == "3" ? "swift3" : "swift" : lean ? "areasl" : table_form ? "areast" : "areas", "main") : VK_NULL_HANDLE, dense = split ? compute(after ? "crowd" : join ? "crowdb" : most.starts_with("m") ? "crowd" : swift ? "denses" : "dense", "main") : VK_NULL_HANDLE,
                       args2 = swift ? compute("args2", "main") : VK_NULL_HANDLE, second = join ? compute("second" + most.substr(most.find('-') + 1), "main") : VK_NULL_HANDLE, near = seen ? compute("near" + most, "main") : VK_NULL_HANDLE, fill = after ? compute("again", "main") : swift ? compute("fill", "main") : VK_NULL_HANDLE, name2 = fast ? compute(fuse ? "namemf" : "namem", "main") : VK_NULL_HANDLE;
      VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dpool, 1, &set_layout};
      VkDescriptorSet set;
      check(vkAllocateDescriptorSets(dev, &dai, &set), "set");
      const Image* bound[6] = {&ids, &k, &s_, &more, &ow, &l};
      VkDescriptorImageInfo info[6];
      VkWriteDescriptorSet writes[6];
      for (U i = 0; i < 6; ++i) {
        info[i] = {VK_NULL_HANDLE, bound[i]->v, VK_IMAGE_LAYOUT_GENERAL};
        writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, i ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &info[i], nullptr, nullptr};
      }
      vkUpdateDescriptorSets(dev, 6, writes, 0, nullptr);
      std::vector<std::string> names{"raster", "find"};
      if (after) {
        for (const char* n : {"shade", "near", "spread", "name", "areas", "crowd", "again"}) if ((seen || n != std::string_view("near")) && (!few || n != std::string_view("crowd"))) names.push_back(n);
      } else if (join) for (const char* n : {"open", "name", "args", "setup", "args", "areas", "args2", "second", "crowd", "args2", "fill"}) names.push_back(n);
      else if (split) for (const char* n : {"open", "name", "name2", "args", "setup", "areas", "dense"}) if ((fast || n != std::string_view("name2")) && !(fuse && n == std::string_view("setup"))) names.push_back(n);
      if (swift && !join) names.push_back("args2"), names.push_back("fill");
      if (!after) names.push_back("shade");
      std::vector<std::vector<double>> took(names.size() + 1);
      U counted[4] = {0, 0, 0, 0}, many[28] = {};
      bool laid = false;
      const auto record = [&](Slot& s, bool copy, const Buffer* back) {
        std::memset(s.counter.at, 0, 16), std::memset(s.counts.at, 0, 112), reinterpret_cast<U*>(s.counts.at)[17] = reinterpret_cast<U*>(s.counts.at)[18] = 1;
        if (after) for (const U k : {5u, 6u, 9u, 10u, 25u, 26u}) reinterpret_cast<U*>(s.counts.at)[k] = 1;
        const U head[4] = {0, 1, 1, 0};
        std::memcpy(s.list.at, head, 16);
        vkResetQueryPool(dev, s.times, 0, kTimes);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(s.cb, &bi), "begin");
        const auto all = [&](std::span<const VkImageMemoryBarrier2> images = {}) {
          VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
          VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
          d.memoryBarrierCount = 1, d.pMemoryBarriers = &m, d.imageMemoryBarrierCount = U(images.size()), d.pImageMemoryBarriers = images.data();
          vkCmdPipelineBarrier2(s.cb, &d);
        };
        const auto change = [&](const Image& i, VkImageLayout from, VkImageLayout to, VkImageAspectFlags aspect) {
          return VkImageMemoryBarrier2{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                       VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, i.i, {aspect, 0, 1, 0, 1}};
        };
        std::vector<VkImageMemoryBarrier2> first{change(ids, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_COLOR_BIT),
                                                 change(depth, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_ASPECT_DEPTH_BIT)};
        if (!laid) for (const Image* i : {&k, &s_, &more, &ow, &l}) first.push_back(change(*i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_ASPECT_COLOR_BIT));
        laid = true;
        all(first);
        U stamp = 0;
        const auto time = [&] { vkCmdWriteTimestamp2(s.cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s.times, stamp++); };
        time();
        VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, da = ca;
        ca.imageView = ids.v, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, ca.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        da.imageView = depth.v, da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {W * scale, H * scale}}, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca, ri.pDepthAttachment = &da;
        vkCmdBeginRendering(s.cb, &ri);
        const VkViewport vp{0, float(H * scale), float(W * scale), -float(H * scale), 0, 1};
        const VkRect2D sc{{0, 0}, {W * scale, H * scale}};
        vkCmdSetViewport(s.cb, 0, 1, &vp), vkCmdSetScissor(s.cb, 0, 1, &sc);
        vkCmdBindPipeline(s.cb, VK_PIPELINE_BIND_POINT_GRAPHICS, draw_pipe);
        for (const DrawPush& d : draws) vkCmdPushConstants(s.cb, layout, VK_SHADER_STAGE_ALL, 0, 40, &d), vkCmdDraw(s.cb, d.count, 1, 0, 0);
        vkCmdEndRendering(s.cb);
        const VkImageMemoryBarrier2 read = change(ids, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_ASPECT_COLOR_BIT);
        all({&read, 1}), time();
        vkCmdBindDescriptorSets(s.cb, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
        const auto run = [&](VkPipeline p, const auto& push, const Buffer* list, VkDeviceSize offset = 0, bool single = false, U groups = 0, bool wait = true) {
          vkCmdBindPipeline(s.cb, VK_PIPELINE_BIND_POINT_COMPUTE, p);
          vkCmdPushConstants(s.cb, layout, VK_SHADER_STAGE_ALL, 0, sizeof push, &push);
          if (single || groups) vkCmdDispatch(s.cb, std::max(groups, 1u), 1, 1);
          else if (list) vkCmdDispatchIndirect(s.cb, list->b, offset);
          else vkCmdDispatch(s.cb, tiles_x, tiles_y, 1);
          if (wait) all(), time();  // else what comes next runs beside it
        };
        struct { std::uint64_t scene, rest, counter; U capacity, pad; } fp{world.address, rest.address, s.counter.address, rest_capacity, 0};
        if (quick) {
          struct { std::uint64_t scene, several; } qp{world.address, several.address};
          run(find, qp, nullptr);
        } else run(find, fp, nullptr);
        if (after) {
          struct { std::uint64_t scene, rest, several; } hp{world.address, rest.address, several.address};
          run(shade, hp, nullptr);
          struct { std::uint64_t scene, open, list, several, counts; } qp{world.address, s.open.address, s.list.address, several.address, s.counts.address};
          if (seen) run(near, qp, nullptr, 0, false, (tiles_x * tiles_y + 63) / 64), run(open, qp, &s.counts, 96);
          else run(open, qp, nullptr, 0, false, (tiles_x * tiles_y + 63) / 64);
          struct { std::uint64_t scene, rest, counter, open, list, half, items, planes, named, pixels, counts; U capacity, items_most; std::uint64_t touch; } cp{
              world.address, rest.address, s.counter.address, s.open.address, s.list.address, table.address, items.address, planes.address, named.address, pixels.address, s.counts.address, rest_capacity, item_capacity, touch.address};
          run(naming, cp, &s.list), run(areas, cp, &s.counts, 16);
          if (!few) run(dense, cp, &s.counts, 32);
          struct { std::uint64_t scene, rest, pixels, counts; } ap{world.address, rest.address, pixels.address, s.counts.address};
          run(fill, ap, &s.counts, 16);
        } else if (split) {
          struct { std::uint64_t scene, open, list; } op{world.address, s.open.address, s.list.address};
          if (quick) {
            struct { std::uint64_t scene, open, list, several; } qp{world.address, s.open.address, s.list.address, several.address};
            run(open, qp, nullptr, 0, false, (tiles_x * tiles_y + 63) / 64);
          } else run(open, op, nullptr);
          struct { std::uint64_t scene, rest, counter, open, list, half, items, planes, named, pixels, counts; U capacity, items_most; std::uint64_t touch; } cp{
              world.address, rest.address, s.counter.address, s.open.address, s.list.address, table.address, items.address, planes.address, named.address, pixels.address, s.counts.address, rest_capacity, item_capacity, touch.address};
          run(naming, cp, &s.list);
          if (join) {
            run(args, cp, nullptr, 0, true), run(name2, cp, &s.counts, 64, false, 0, false), run(setup, cp, &s.counts, 0), run(args, cp, nullptr, 0, true), run(areas, cp, &s.counts, 16);
            run(args2, cp, nullptr, 0, true), run(second, cp, &s.counts, 80, false, 0, false), run(fill, cp, &s.counts, 48), run(dense, cp, &s.counts, 32), run(args2, cp, nullptr, 0, true), run(fill, cp, &s.counts, 48);
          } else {
          if (fast) run(name2, cp, &s.counts, 64);
          run(args, cp, nullptr, 0, true);
          if (!fuse) run(setup, cp, &s.counts, 0);
          run(areas, cp, &s.counts, 16), run(dense, cp, &s.counts, 32);
          if (swift) run(args2, cp, nullptr, 0, true), run(fill, cp, &s.counts, 48);
          }
        }
        struct { std::uint64_t scene, rest; } sp{world.address, rest.address};
        if (!after) run(shade, sp, nullptr);
        if (copy) {
          VkBufferImageCopy c{};
          c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, c.imageExtent = {W, H, 1};
          vkCmdCopyImageToBuffer(s.cb, ow.i, VK_IMAGE_LAYOUT_GENERAL, back->b, 1, &c);
          c.bufferOffset = VkDeviceSize(W) * H * 8;
          vkCmdCopyImageToBuffer(s.cb, l.i, VK_IMAGE_LAYOUT_GENERAL, back->b, 1, &c);
          all();
        }
        check(vkEndCommandBuffer(s.cb), "end");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1, si.pCommandBuffers = &s.cb;
        check(vkResetFences(dev, 1, &s.fence), "reset");
        check(vkQueueSubmit(queue, 1, &si, s.fence), "submit");
      };
      const auto collect = [&](Slot& s, bool keep) {
        check(vkWaitForFences(dev, 1, &s.fence, VK_TRUE, 120'000'000'000ull), "wait");
        std::uint64_t at[kTimes] = {};
        check(vkGetQueryPoolResults(dev, s.times, 0, U(names.size()) + 1, sizeof at, at, 8, VK_QUERY_RESULT_64_BIT), "times");
        if (keep) {
          for (std::size_t i = 0; i < names.size(); ++i) took[i].push_back(double(at[i + 1] - at[i]) * props.limits.timestampPeriod / 1000);
          took.back().push_back(double(at[names.size()] - at[0]) * props.limits.timestampPeriod / 1000);
        }
        std::memcpy(counted, s.counter.at, 8), std::memcpy(counted + 2, s.list.at, 4), std::memcpy(many, s.counts.at, 112);
      };
      const U warm = repeats > 1 ? repeats / 4 + 2 : 0;
      for (U i = 0; i < warm + repeats; ++i) {
        Slot& s = slots[i % kInFlight];
        if (i >= kInFlight) collect(s, i - kInFlight >= warm);
        record(s, false, nullptr);
      }
      for (U i = std::max(warm + repeats, kInFlight) - kInFlight; i < warm + repeats; ++i) collect(slots[i % kInFlight], i >= warm);
      std::ostringstream row;
      row << "{\"file\":\"" << argv[file] << "\",\"form\":\"" << whole << "\",\"width\":" << W << ",\"triangles\":" << triangles << ",\"draws\":" << draws.size() << ",\"us\":{";
      for (std::size_t i = 0; i <= names.size(); ++i) {
        auto& v = took[i];
        std::sort(v.begin(), v.end());
        char t[96];
        std::snprintf(t, sizeof t, "%s\"%s\":[%.1f,%.1f]", i ? "," : "", i < names.size() ? names[i].c_str() : "all", v[v.size() / 2], v[0]);
        row << t;
      }
      row << "},\"ids_mb\":" << double(ids.size) / 1e6 << ",\"depth_mb\":" << double(depth.size) / 1e6 << ",\"surfaces_listed\":" << counted[0] << ",\"pixels_too_full\":" << counted[1] << ",\"tiles\":" << counted[2] << ",\"items\":" << many[3] << ",\"open_pixels\":" << many[7] << ",\"full\":" << many[8] << ",\"tiles_cut\":" << many[11] << ",\"tiles_crowded\":" << many[16] << ",\"second\":" << many[23] << "}";
      std::cout << row.str() << std::endl;
      if (std::getenv("DEBUG_AT")) {  // what areas.slang stored of one pixel: how many, the background; then draw, triangle, places
        const U* w = reinterpret_cast<const U*>(slots[0].counter.at) + 8;
        for (U i = 0; i < 112; ++i) std::cout << int(w[i]) << (i == 1 || (i > 1 && i % 3 == 1) ? " | " : " ");
        std::cout << std::endl;
      }
      if (out != "-") {
        Buffer back = buffer(VkDeviceSize(W) * H * 16, true);
        record(slots[0], true, &back), collect(slots[0], false);
        std::vector<float> px(std::size_t(W) * H * 8);
        const auto* from = reinterpret_cast<const std::uint16_t*>(back.at);
        for (std::size_t i = 0; i < std::size_t(W) * H; ++i) for (std::size_t c = 0; c < 4; ++c) px[8 * i + c] = half(from[4 * i + c]), px[8 * i + 4 + c] = half(from[4 * (i + std::size_t(W) * H) + c]);
        std::ofstream(out + "." + whole + ".f32", std::ios::binary).write(reinterpret_cast<const char*>(px.data()), std::streamsize(px.size() * 4));
        drop(back);
      }
      check(vkDeviceWaitIdle(dev), "idle");
      vkFreeDescriptorSets(dev, dpool, 1, &set);
      for (const VkPipeline p : {draw_pipe, find, shade, open, naming, args, setup, areas, dense, args2, fill, name2, second, near}) if (p) vkDestroyPipeline(dev, p, nullptr);
      drop(ids), drop(depth);
    }
    for (Buffer& b : owned) drop(b);
    drop(records), drop(chunk), drop(world);
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-edges-gpu: " << e.what() << '\n';
  return 1;
}

