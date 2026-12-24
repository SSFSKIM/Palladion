// clusters <file.tri> [rounds]: ways to draw a view's triangles into their numbers at four samples a pixel.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <numeric>
#include <string>
#include <unordered_map>
#include <vector>
using U = uint32_t;
#define FNS(X) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceMemoryProperties) X(vkCreateDevice) X(vkGetDeviceQueue) \
 X(vkCreateBuffer) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkBindBufferMemory) X(vkMapMemory) X(vkGetBufferDeviceAddress) X(vkCreateImage) \
 X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkCreateImageView) X(vkCreateShaderModule) X(vkCreatePipelineLayout) X(vkCreateGraphicsPipelines) \
 X(vkCreateComputePipelines) X(vkCreateDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateCommandPool) \
 X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCmdBindPipeline) X(vkCmdPushConstants) X(vkCmdDraw) X(vkCmdDrawIndexed) \
 X(vkCmdDrawIndexedIndirectCount) X(vkCmdDrawIndexedIndirect) X(vkCmdBindIndexBuffer) X(vkCmdDispatch) X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdPipelineBarrier2) \
 X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCreateQueryPool) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp2) X(vkGetQueryPoolResults) X(vkQueueSubmit) X(vkQueueWaitIdle) \
 X(vkCmdBindDescriptorSets) X(vkCmdFillBuffer) X(vkCmdUpdateBuffer) X(vkResetCommandPool) X(vkCmdDrawMeshTasksEXT) X(vkCmdDrawMeshTasksIndirectEXT)
#define D(f) PFN_##f f;
FNS(D)
#define OK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { std::fprintf(stderr, "%s: %d\n", #x, int(r_)); std::exit(1); } } while (0)
VkDevice dev; VkPhysicalDevice phys; VkQueue queue; VkPhysicalDeviceMemoryProperties mem;
struct Buffer { VkBuffer b; VkDeviceAddress at; void* p; VkDeviceSize n; };
U type_of(U bits, VkMemoryPropertyFlags want) {
  for (U i = 0; i < mem.memoryTypeCount; ++i) if ((bits >> i & 1) && (mem.memoryTypes[i].propertyFlags & want) == want) return i;
  std::fprintf(stderr, "no memory\n"); std::exit(1);
}
Buffer buffer(VkDeviceSize n, bool host = false) {
  Buffer o{}; o.n = n = std::max<VkDeviceSize>(n, 64);
  VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; ci.size = n;
  ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  OK(vkCreateBuffer(dev, &ci, nullptr, &o.b));
  VkMemoryRequirements r; vkGetBufferMemoryRequirements(dev, o.b, &r);
  VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO}; fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl}; a.allocationSize = r.size;
  const VkMemoryPropertyFlags hv = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  a.memoryTypeIndex = type_of(r.memoryTypeBits, host ? hv | VK_MEMORY_PROPERTY_HOST_CACHED_BIT : hv | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  VkDeviceMemory m; OK(vkAllocateMemory(dev, &a, nullptr, &m)); OK(vkBindBufferMemory(dev, o.b, m, 0)); OK(vkMapMemory(dev, m, 0, VK_WHOLE_SIZE, 0, &o.p));
  VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO}; ai.buffer = o.b; o.at = vkGetBufferDeviceAddress(dev, &ai);
  return o;
}
template <class T> Buffer put(const std::vector<T>& v) { Buffer b = buffer(v.size() * sizeof(T)); std::memcpy(b.p, v.data(), v.size() * sizeof(T)); return b; }
struct Cluster { float center[3]; U first; float extent[3]; U triangles; U corners, count, cull, bytes; };
struct Push { float toClip[16]; VkDeviceAddress vertices, indices, clusters, corners, packed, chunkCull, visible, commands, seen; U first, count, form, room; };
static_assert(sizeof(Push) == 152);

int main(int argc, char** argv) {
  std::ifstream in(argv[1], std::ios::binary);
  const int rounds = argc > 2 ? std::atoi(argv[2]) : 40;
  U head[5]; float toClip[16];
  in.read((char*)head, 20), in.read((char*)toClip, 64);
  const U W = 1920, H = 1080, ND = head[2], NV = head[3], NT = head[4];
  struct Draw { U first, triangles, cull; };
  std::vector<Draw> draws(ND); in.read((char*)draws.data(), 12 * ND);
  std::vector<float> vertices(6 * std::size_t(NV)); in.read((char*)vertices.data(), 24ull * NV);
  std::vector<U> indices(3 * std::size_t(NT)); in.read((char*)indices.data(), 12ull * NT);
  if (!in) { std::fprintf(stderr, "short file\n"); return 1; }
  // Today's order, with a draw's first triangle at a multiple of 128 (a chunk is of one draw).
  std::vector<U> today, chunk_cull, origin;  // origin: today's number -> the dump's
  for (const Draw& d : draws) {
    for (U t = 0; t < d.triangles; ++t) { origin.push_back(d.first + t); for (int i = 0; i < 3; ++i) today.push_back(indices[3 * std::size_t(d.first + t) + i]); }
    while (origin.size() % 128) origin.push_back(UINT32_MAX), today.insert(today.end(), {0, 0, 0});
    while (chunk_cull.size() * 128 < origin.size()) chunk_cull.push_back(d.cull);
  }
  // Clusters: grown over shared places, the triangle next that brings the fewest corners, and of those the nearest.
  const auto t0 = std::chrono::steady_clock::now();
  std::vector<Cluster> clusters; std::vector<U> corner, cidx, packed, corigin; std::vector<uint8_t> bytes;
  std::array<U, 3> begin{}, many{};
  std::vector<U> same(NV);
  for (U cull = 0; cull < 3; ++cull) {
    begin[cull] = U(clusters.size());
    for (const Draw& d : draws) {
      if (d.cull != cull) continue;
      std::map<std::array<float, 3>, U> places;
      std::vector<std::array<U, 3>> tri(d.triangles);
      std::vector<U> vert;  // local -> global
      for (U t = 0; t < d.triangles; ++t) for (int i = 0; i < 3; ++i) {
        const U v = indices[3 * std::size_t(d.first + t) + i]; const float* p = &vertices[6 * std::size_t(v)];
        const auto [it, fresh] = places.try_emplace({p[0], p[1], p[2]}, U(vert.size())); if (fresh) vert.push_back(v);
        tri[t][i] = it->second;
      }
      std::vector<U> from(vert.size() + 1), of(3 * std::size_t(d.triangles));
      for (auto& t : tri) for (U v : t) ++from[v + 1];
      for (std::size_t i = 1; i < from.size(); ++i) from[i] += from[i - 1];
      { auto at = from; for (U t = 0; t < d.triangles; ++t) for (U v : tri[t]) of[at[v]++] = t; }
      std::vector<bool> used(d.triangles); std::vector<int> local(vert.size(), -1), queued(d.triangles, -1);
      const auto P = [&](U v, int k) { return vertices[6 * std::size_t(vert[v]) + k]; };
      U next = 0, left = d.triangles;
      while (left) {
        while (used[next]) ++next;
        Cluster c{}; c.first = U(clusters.size()) * 128, c.corners = U(corner.size()), c.cull = cull, c.bytes = U(bytes.size());
        std::vector<U> mine, frontier; float mid[3] = {}, lo[3], hi[3]; for (int k = 0; k < 3; ++k) lo[k] = FLT_MAX, hi[k] = -FLT_MAX;
        U take = next;
        const int stamp = int(clusters.size());
        while (true) {
          used[take] = true, --left;
          U w = 0;
          for (int i = 0; i < 3; ++i) {
            const U v = tri[take][i];
            if (local[v] < 0) {
              local[v] = int(mine.size()), mine.push_back(v), corner.push_back(vert[v]);
              for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], P(v, k)), hi[k] = std::max(hi[k], P(v, k)), mid[k] += P(v, k);
              for (U j = from[v]; j < from[v + 1]; ++j) if (!used[of[j]] && queued[of[j]] != stamp) queued[of[j]] = stamp, frontier.push_back(of[j]);
            }
            w |= U(local[v]) << 8 * i, bytes.push_back(uint8_t(local[v])), cidx.push_back(vert[v]);
          }
          packed.push_back(w), corigin.push_back(d.first + take), ++c.triangles;
          if (c.triangles == 128 || !left) break;
          U best = UINT32_MAX, brings = 4; float near = FLT_MAX;
          for (std::size_t i = 0; i < frontier.size();) {
            const U t = frontier[i];
            if (used[t]) { frontier[i] = frontier.back(), frontier.pop_back(); continue; }
            U n = 0; float off = 0;
            for (U v : tri[t]) { n += local[v] < 0; }
            for (int k = 0; k < 3; ++k) { const float x = (P(tri[t][0], k) + P(tri[t][1], k) + P(tri[t][2], k)) / 3 - mid[k] / float(mine.size()); off += x * x; }
            if (n < brings || (n == brings && off < near)) best = t, brings = n, near = off;
            ++i;
          }
          if (best == UINT32_MAX) {  // a part that hangs together with nothing: the next in order, if it is near enough to help
            while (used[next]) ++next;
            best = next, brings = 0; for (U v : tri[best]) brings += local[v] < 0;
          }
          if (mine.size() + brings > 64) break;
          take = best;
        }
        c.count = U(mine.size());
        for (U v : mine) local[v] = -1;
        for (int k = 0; k < 3; ++k) c.center[k] = (lo[k] + hi[k]) / 2, c.extent[k] = (hi[k] - lo[k]) / 2 + 1e-6f * std::abs(hi[k]);
        while (packed.size() % 128) packed.push_back(0), corigin.push_back(UINT32_MAX), cidx.insert(cidx.end(), {0, 0, 0}), bytes.insert(bytes.end(), {0, 0, 0});
        c.bytes = c.first * 3;
        clusters.push_back(c);
      }
    }
    many[cull] = U(clusters.size()) - begin[cull];
  }
  const U NC = U(clusters.size());
  std::printf("%s: %u draws, %u triangles, %u vertices; %u clusters (%u, %u, %u) of %.1f triangles and %.1f corners, made in %.0f ms\n", argv[1], ND, NT, NV, NC, many[0], many[1], many[2],
              double(NT) / NC, double(corner.size()) / NC, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());

  void* lib = dlopen("libvulkan.so.1", RTLD_NOW); if (!lib) { std::fprintf(stderr, "%s\n", dlerror()); return 1; }
  auto gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
  auto vkCreateInstance = (PFN_vkCreateInstance)gipa(nullptr, "vkCreateInstance");
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ici.pApplicationInfo = &app;
  const char* layer = "VK_LAYER_KHRONOS_validation"; if (std::getenv("VALIDATE")) ici.enabledLayerCount = 1, ici.ppEnabledLayerNames = &layer;
  VkInstance inst; OK(vkCreateInstance(&ici, nullptr, &inst));
#define L(f) f = (PFN_##f)gipa(inst, #f); if (!f) std::fprintf(stderr, "no %s\n", #f);
  FNS(L)
  U n = 1; vkEnumeratePhysicalDevices(inst, &n, &phys);
  VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(phys, &props); vkGetPhysicalDeviceMemoryProperties(phys, &mem);
  VkPhysicalDeviceMeshShaderFeaturesEXT ms{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT}; ms.meshShader = true;
  VkPhysicalDeviceIndexTypeUint8FeaturesKHR u8{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INDEX_TYPE_UINT8_FEATURES_KHR, &ms}; u8.indexTypeUint8 = true;
  VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &u8}; f13.dynamicRendering = f13.synchronization2 = f13.maintenance4 = true;
  VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13}; f12.bufferDeviceAddress = f12.drawIndirectCount = f12.scalarBlockLayout = true;
  VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12}; f11.shaderDrawParameters = true;
  VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
  f2.features.multiDrawIndirect = f2.features.drawIndirectFirstInstance = f2.features.shaderInt64 = f2.features.geometryShader = f2.features.fullDrawIndexUint32 = true;
  float one = 1; VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qi.queueCount = 1; qi.pQueuePriorities = &one;
  const char* ext[] = {"VK_EXT_mesh_shader", "VK_KHR_index_type_uint8"};
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2}; di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi, di.enabledExtensionCount = 2, di.ppEnabledExtensionNames = ext;
  OK(vkCreateDevice(phys, &di, nullptr, &dev)); vkGetDeviceQueue(dev, 0, 0, &queue);

  const Buffer bv = put(vertices), bt = put(today), bc = put(clusters), bcorner = put([&] { std::vector<float> v; for (U k : corner) v.insert(v.end(), &vertices[6 * std::size_t(k)], &vertices[6 * std::size_t(k)] + 6); return v; }()), bci = put(cidx), bpacked = put(packed), bbytes = put(bytes), bcull = put(chunk_cull);
  const Buffer visible = buffer(12ull * NC), commands = buffer(64 + 60ull * NC), seen = buffer(NC / 8 + 8), read = buffer(16ull * W * H, true);
  std::memset(seen.p, 0xff, seen.n);

  const auto image = [&](VkFormat f, VkImageUsageFlags u, VkImageAspectFlags as, VkImage& im) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; ci.imageType = VK_IMAGE_TYPE_2D, ci.format = f, ci.extent = {W, H, 1}, ci.mipLevels = ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_4_BIT, ci.usage = u;
    OK(vkCreateImage(dev, &ci, nullptr, &im)); VkMemoryRequirements r; vkGetImageMemoryRequirements(dev, im, &r);
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; a.allocationSize = r.size, a.memoryTypeIndex = type_of(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VkMemoryDedicatedAllocateInfo de{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO}; de.image = im; a.pNext = &de;
    VkDeviceMemory m; OK(vkAllocateMemory(dev, &a, nullptr, &m)); OK(vkBindImageMemory(dev, im, m, 0));
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO}; vi.image = im, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = f, vi.subresourceRange = {as, 0, 1, 0, 1};
    VkImageView v; OK(vkCreateImageView(dev, &vi, nullptr, &v)); return v;
  };
  VkImage ids, depth;
  const VkImageView vids = image(VK_FORMAT_R32_UINT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, ids);
  const VkImageView vdepth = image(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, depth);

  VkDescriptorSetLayoutBinding sb{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
  VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; sl.bindingCount = 1, sl.pBindings = &sb;
  VkDescriptorSetLayout dsl; OK(vkCreateDescriptorSetLayout(dev, &sl, nullptr, &dsl));
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1}; VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; pi.maxSets = 1, pi.poolSizeCount = 1, pi.pPoolSizes = &ps;
  VkDescriptorPool pool; OK(vkCreateDescriptorPool(dev, &pi, nullptr, &pool));
  VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO}; sa.descriptorPool = pool, sa.descriptorSetCount = 1, sa.pSetLayouts = &dsl; VkDescriptorSet set; OK(vkAllocateDescriptorSets(dev, &sa, &set));
  VkDescriptorImageInfo ii{nullptr, vids, VK_IMAGE_LAYOUT_GENERAL}; VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}; wr.dstSet = set, wr.descriptorCount = 1, wr.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, wr.pImageInfo = &ii;
  vkUpdateDescriptorSets(dev, 1, &wr, 0, nullptr);
  const VkShaderStageFlags all = VK_SHADER_STAGE_ALL_GRAPHICS | VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_MESH_BIT_EXT;
  VkPushConstantRange pr{all, 0, sizeof(Push)}; VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; pl.setLayoutCount = 1, pl.pSetLayouts = &dsl, pl.pushConstantRangeCount = 1, pl.pPushConstantRanges = &pr;
  VkPipelineLayout layout; OK(vkCreatePipelineLayout(dev, &pl, nullptr, &layout));
  std::ifstream sf(std::string(argv[0]) + ".spv", std::ios::binary); std::string code((std::istreambuf_iterator<char>(sf)), {});
  VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; mi.codeSize = code.size(), mi.pCode = (const U*)code.data(); VkShaderModule module; OK(vkCreateShaderModule(dev, &mi, nullptr, &module));
  const auto compute = [&](const char* e) {
    VkComputePipelineCreateInfo c{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; c.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, e, nullptr}, c.layout = layout;
    VkPipeline p; OK(vkCreateComputePipelines(dev, nullptr, 1, &c, nullptr, &p)); return p;
  };
  const auto graphics = [&](const char* v, const char* f, U cull) {
    const bool mesh = v[0] == 'm';
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, mesh ? VK_SHADER_STAGE_MESH_BIT_EXT : VK_SHADER_STAGE_VERTEX_BIT, module, v, nullptr},
                                            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, module, f, nullptr}};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO}; VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO}; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO}; vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO}; rs.lineWidth = 1, rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, rs.cullMode = cull == 1 ? VK_CULL_MODE_FRONT_BIT : cull == 2 ? VK_CULL_MODE_BACK_BIT : 0;
    VkPipelineMultisampleStateCreateInfo mu{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO}; mu.rasterizationSamples = VK_SAMPLE_COUNT_4_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO}; ds.depthTestEnable = ds.depthWriteEnable = true, ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    VkPipelineColorBlendAttachmentState ba{}; ba.colorWriteMask = 15; VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO}; cb.attachmentCount = 1, cb.pAttachments = &ba;
    VkDynamicState dy[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR}; VkPipelineDynamicStateCreateInfo dc{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO}; dc.dynamicStateCount = 2, dc.pDynamicStates = dy;
    const VkFormat cf = VK_FORMAT_R32_UINT; VkPipelineRenderingCreateInfo re{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO}; re.colorAttachmentCount = 1, re.pColorAttachmentFormats = &cf, re.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
    VkGraphicsPipelineCreateInfo g{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &re}; g.stageCount = 2, g.pStages = st, g.pVertexInputState = &vi, g.pInputAssemblyState = &ia, g.pViewportState = &vp, g.pRasterizationState = &rs, g.pMultisampleState = &mu, g.pDepthStencilState = &ds, g.pColorBlendState = &cb, g.pDynamicState = &dc, g.layout = layout;
    VkPipeline p; OK(vkCreateGraphicsPipelines(dev, nullptr, 1, &g, nullptr, &p)); return p;
  };
  const auto three = [&](const char* v, const char* f) { return std::array<VkPipeline, 3>{graphics(v, f, 0), graphics(v, f, 1), graphics(v, f, 2)}; };
  const VkPipeline pull = graphics("vsPull", "fsPull", 0), cull = compute("csCull"), reader = compute("csRead");
  const auto plain = three("vsPull", "fsPlain"), indexed = three("vsIndexed", "fsPrimitive"), cl32 = three("vsCluster", "fsBase"), cl8 = three("vsClusterBytes", "fsBase"), mesh = three("msCluster", "fsMesh"), whole = three("msWhole", "fsMesh");

  VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; VkCommandPool cpool; OK(vkCreateCommandPool(dev, &cp, nullptr, &cpool));
  VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; ca.commandPool = cpool, ca.commandBufferCount = 1; VkCommandBuffer c; OK(vkAllocateCommandBuffers(dev, &ca, &c));
  VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; qp.queryType = VK_QUERY_TYPE_TIMESTAMP, qp.queryCount = 3; VkQueryPool q; OK(vkCreateQueryPool(dev, &qp, nullptr, &q));
  Push p{}; std::memcpy(p.toClip, toClip, 64);
  p.vertices = bv.at, p.clusters = bc.at, p.corners = bcorner.at, p.packed = bpacked.at, p.chunkCull = bcull.at, p.visible = visible.at, p.commands = commands.at, p.room = NC;
  const auto push = [&] { vkCmdPushConstants(c, layout, all, 0, sizeof p, &p); };
  const auto barrier = [&] { VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; d.memoryBarrierCount = 1, d.pMemoryBarriers = &m; vkCmdPipelineBarrier2(c, &d); };
  enum Way { Pull, Plain, PlainOrder, Indexed, IndexedToday, Mdi32, Mdi8, MdiInPlace, Mesh, Whole, kWays };
  const char* names[] = {"pull (today)", "pull, faces by the hardware", "pull, the clusters' order", "indexed, the clusters' order", "indexed, today's order", "a command a cluster, 32 bits", "a command a cluster, 8 bits", "commands in place, 8 bits", "mesh shader, culled before", "mesh shader, culls itself"};
  // today's draws by their faces, for one command each class: the draws lie as they came, so a command a run
  struct Run { U first, count, cull; }; std::vector<Run> runs;
  { U at = 0; for (const Draw& d : draws) { const U room = (d.triangles + 127) / 128 * 128; if (!runs.empty() && runs.back().cull == d.cull) runs.back().count = at + d.triangles - runs.back().first; else runs.push_back({at, d.triangles, d.cull}); at += room; } }
  std::printf("  %zu runs of draws with the same faces\n", runs.size());
  const auto frame = [&](Way w, bool take, bool narrowed, double out[2]) {
    OK(vkResetCommandPool(dev, cpool, 0)); VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; OK(vkBeginCommandBuffer(c, &bi));
    vkCmdResetQueryPool(c, q, 0, 3);
    VkImageMemoryBarrier2 im[2]; for (int i = 0; i < 2; ++i) im[i] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_MEMORY_READ_BIT, VK_IMAGE_LAYOUT_UNDEFINED, i ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, 0, i ? depth : ids, {VkImageAspectFlags(i ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1}};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; d.imageMemoryBarrierCount = 2, d.pImageMemoryBarriers = im; vkCmdPipelineBarrier2(c, &d);
    p.seen = narrowed ? seen.at : 0, p.vertices = w == Mdi8 || w == MdiInPlace || w >= Mesh ? bcorner.at : bv.at;  // a cluster's corners lie together
    const bool compacts = w == Mdi32 || w == Mdi8 || w == Mesh || w == MdiInPlace;
    if (compacts) { U zero[16] = {0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0}; vkCmdUpdateBuffer(c, commands.b, 0, 64, zero); if (w == MdiInPlace) vkCmdFillBuffer(c, commands.b, 64, VK_WHOLE_SIZE, 0); barrier(); }
    vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, q, 0);
    if (compacts) { p.count = NC, p.form = w == Mdi32 ? 1 : w == Mesh ? 0 : w == Mdi8 ? 2 : 3; push(); vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, cull); vkCmdDispatch(c, (NC + 63) / 64, 1, 1); barrier(); }
    vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, q, 1);
    VkRenderingAttachmentInfo a[2]; for (auto& x : a) x = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    a[0].imageView = vids, a[0].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, a[1].imageView = vdepth, a[1].imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    a[0].loadOp = a[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, a[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE, a[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkRenderingInfo r{VK_STRUCTURE_TYPE_RENDERING_INFO}; r.renderArea = {{0, 0}, {W, H}}, r.layerCount = 1, r.colorAttachmentCount = 1, r.pColorAttachments = a, r.pDepthAttachment = a + 1;
    vkCmdBeginRendering(c, &r);
    const VkViewport vp{0, float(H), float(W), -float(H), 0, 1}; vkCmdSetViewport(c, 0, 1, &vp); vkCmdSetScissor(c, 0, 1, &r.renderArea);
    const auto bind = [&](VkPipeline x) { vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, x); };
    switch (w) {
      case Pull: p.indices = bt.at, p.first = 0; bind(pull), push(); vkCmdDraw(c, U(today.size()), 1, 0, 0); break;
      case Plain: p.indices = bt.at; for (const Run& x : runs) p.first = x.first, bind(plain[x.cull]), push(), vkCmdDraw(c, 3 * x.count, 1, 0, 0); break;
      case PlainOrder: p.indices = bci.at; for (U k = 0; k < 3; ++k) if (many[k]) p.first = 128 * begin[k], bind(plain[k]), push(), vkCmdDraw(c, 3 * 128 * many[k], 1, 0, 0); break;
      case Indexed: vkCmdBindIndexBuffer(c, bci.b, 0, VK_INDEX_TYPE_UINT32); for (U k = 0; k < 3; ++k) if (many[k]) p.first = 128 * begin[k], bind(indexed[k]), push(), vkCmdDrawIndexed(c, 3 * 128 * many[k], 1, 3 * p.first, 0, 0); break;
      case IndexedToday: vkCmdBindIndexBuffer(c, bt.b, 0, VK_INDEX_TYPE_UINT32); for (const Run& x : runs) p.first = x.first, bind(indexed[x.cull]), push(), vkCmdDrawIndexed(c, 3 * x.count, 1, 3 * x.first, 0, 0); break;
      case Mdi32: case Mdi8: case MdiInPlace: vkCmdBindIndexBuffer(c, w == Mdi32 ? bci.b : bbytes.b, 0, w == Mdi32 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT8_KHR);
        for (U k = 0; k < 3; ++k) if (many[k]) { bind(w == Mdi32 ? cl32[k] : cl8[k]), push(); if (w == MdiInPlace) vkCmdDrawIndexedIndirect(c, commands.b, 64 + 20ull * begin[k], many[k], 20); else vkCmdDrawIndexedIndirectCount(c, commands.b, 64 + 20ull * k * NC, commands.b, 16 * k, many[k], 20); } break;
      case Mesh: for (U k = 0; k < 3; ++k) if (many[k]) p.first = k * NC, bind(mesh[k]), push(), vkCmdDrawMeshTasksIndirectEXT(c, commands.b, 16 * k, 1, 16); break;
      case Whole: for (U k = 0; k < 3; ++k) if (many[k]) p.first = begin[k], p.count = many[k], bind(whole[k]), push(), vkCmdDrawMeshTasksEXT(c, 1024, (many[k] + 1023) / 1024, 1); break;
      default: break;
    }
    vkCmdEndRendering(c);
    vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, q, 2);
    if (take) {
      im[0].srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, im[0].oldLayout = im[0].newLayout, im[0].newLayout = VK_IMAGE_LAYOUT_GENERAL, d.imageMemoryBarrierCount = 1; vkCmdPipelineBarrier2(c, &d);
      Push r2 = p; r2.visible = read.at, r2.first = W, r2.count = H; vkCmdPushConstants(c, layout, all, 0, sizeof p, &r2);
      vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, reader); vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr); vkCmdDispatch(c, (W + 7) / 8, (H + 7) / 8, 1); barrier();
    }
    OK(vkEndCommandBuffer(c)); VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1, si.pCommandBuffers = &c; OK(vkQueueSubmit(queue, 1, &si, nullptr)); OK(vkQueueWaitIdle(queue));
    uint64_t t[3]; OK(vkGetQueryPoolResults(dev, q, 0, 3, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
    out[0] = double(t[1] - t[0]) * props.limits.timestampPeriod / 1e6, out[1] = double(t[2] - t[1]) * props.limits.timestampPeriod / 1e6;
  };
  std::vector<U> right; const U* got = (const U*)read.p; double t[2];
  const auto check = [&](Way w, bool narrowed) {
    frame(w, true, narrowed, t);
    const bool order = w == Pull || w == Plain || w == IndexedToday; std::size_t off = 0, hole = 0;
    std::vector<U> now(4ull * W * H); for (std::size_t i = 0; i < now.size(); ++i) now[i] = got[i] ? (order ? origin : corigin)[got[i] - 1] + 1 : 0;
    if (right.empty()) { right = now; return; }
    for (std::size_t i = 0; i < now.size(); ++i) off += now[i] != right[i], hole += (now[i] != 0) != (right[i] != 0);
    std::printf("  %-32s%s %zu of %zu samples show another triangle, %zu of them something for nothing\n", names[w], narrowed ? " seen" : "", off, now.size(), hole);
  };
  std::printf("  on %s\n", props.deviceName);
  for (int w = 0; w < kWays; ++w) check(Way(w), false);
  // What the picture shows, a bit a cluster: the most that leaving out hidden clusters can save.
  std::vector<U> bits(NC / 32 + 1), inverse(NT); std::size_t shows = 0;
  for (std::size_t i = 0; i < corigin.size(); ++i) if (corigin[i] != UINT32_MAX) inverse[corigin[i]] = U(i / 128);
  for (U v : right) if (v) bits[inverse[v - 1] / 32] |= 1u << inverse[v - 1] % 32;
  for (U b : bits) shows += __builtin_popcount(b);
  std::memcpy(seen.p, bits.data(), bits.size() * 4);
  frame(Mesh, false, false, t); const U* cc = (const U*)commands.p; std::printf("  in the view: %u of %u clusters; the picture shows %zu\n", cc[0] + cc[4] + cc[8], NC, shows);
  check(Mesh, true);
  if (rounds)
    for (int narrowed = 0; narrowed < 2; ++narrowed)
      for (int w = narrowed ? Mdi32 : 0; w < kWays; ++w) {
        std::vector<double> a, b, s; for (int i = 0; i < rounds; ++i) { frame(Way(w), false, narrowed, t); if (i >= rounds / 4) a.push_back(t[0]), b.push_back(t[1]), s.push_back(t[0] + t[1]); }
        const auto mid = [](std::vector<double> v) { std::sort(v.begin(), v.end()); return std::pair(v[0], v[v.size() / 2]); };
        std::printf("  %-32s%s ms: %.3f (cull %.3f, raster %.3f), median %.3f\n", names[w], narrowed ? " seen" : "     ", mid(s).first, mid(a).first, mid(b).first, mid(s).second);
      }
}
