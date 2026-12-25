// A small Vulkan runner for kernels that are not in the engine. It reads commands, one a line, from standard input:
//   buf NAME BYTES | bufile NAME PATH | fill NAME (zero it now)
//   vol NAME FORMAT W H D PATH            a 3D picture, read through a sampler; its number is given as ~NAME
//   arr NAME FORMAT W H LAYERS PATH       a 2D array picture, the same
//   img NAME FORMAT W H                   a 2D picture to draw into, to write (#NAME) and to read (~NAME)
//   arrm NAME FORMAT W H LAYERS PATH      a 2D array picture with all its smaller levels, for sampler 3 (anisotropic)
//   comp NAME SPV | gfx NAME VSPV FSPV COLOURS|- none|add|max less|greater|always|- [cull] | mesh NAME MSPV FSPV COLOURS|- blend depth
//   blas NAME tri VBUF NV NT(no index: three a triangle) | blas NAME aabb BUF N
//   tlas NAME INSTANCES(buffer of VkAccelerationStructureInstanceKHR, reference 0,1,2... = the blas of that number) N
//   frame ... end:  passes, each timed:
//     run LABEL PIPE X Y Z ARGS... | runi LABEL PIPE BUF OFFSET ARGS... | build LABEL TLAS | zero LABEL BUF [value]
//     draw LABEL PIPE VERTICES INSTANCES COLOURS|- DEPTH|- clear|load ARGS... | drawi ... BUF OFFSET COLOURS DEPTH clear|load ARGS (indirect)
//     tasks LABEL PIPE X COLOURS DEPTH clear|load ARGS | tasksi LABEL PIPE BUF OFFSET COLOURS DEPTH clear|load ARGS
//     nobar            the next pass begins without waiting for the one before
//   time NAME MS                          runs the frame for so long; a line: name, median ms of the whole, least, then each pass
//   dump NAME PATH | say TEXT | drop NAME
// ARGS: @buf address, ~img sampled number, #img storage number, i:5 unsigned, f:1.5
#include <vulkan/vulkan.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#define VK(x) do { const VkResult r_ = (x); if (r_ != VK_SUCCESS) { std::fprintf(stderr, "%s:%d: %d\n", __FILE__, __LINE__, r_); std::exit(1); } } while (0)
#define BAD(...) do { std::fprintf(stderr, __VA_ARGS__); std::fprintf(stderr, "\n"); std::exit(1); } while (0)
using S = std::string; using u32 = std::uint32_t; using u64 = std::uint64_t;
VkInstance inst; VkPhysicalDevice gpu; VkDevice dev; VkQueue queue; VkCommandPool pool; VkPhysicalDeviceMemoryProperties mem; u32 family = 0; double period = 1;
VkDescriptorSetLayout dsl; VkDescriptorPool dpool; VkDescriptorSet set0; VkPipelineLayout layout; VkSampler samp[4]; bool noRays = false; u32 nextSampled = 0, nextStorage = 0, nextTlas = 0;
#define FN(n) PFN_##n p##n
FN(vkCreateAccelerationStructureKHR); FN(vkGetAccelerationStructureBuildSizesKHR); FN(vkCmdBuildAccelerationStructuresKHR); FN(vkGetAccelerationStructureDeviceAddressKHR); FN(vkCmdDrawMeshTasksEXT); FN(vkCmdDrawMeshTasksIndirectEXT);
struct Buffer { VkBuffer b{}; VkDeviceMemory m{}; VkDeviceAddress at{}; VkDeviceSize size{}; void* map{}; };
struct Image { VkImage i{}; VkDeviceMemory m{}; VkImageView v{}; VkFormat f{}; u32 w{}, h{}, d{1}, layers{1}, levels{1}, sampled{~0u}, storage{~0u}; bool depth{}; u32 px{}; };
struct Pipe { VkPipeline p{}; bool gfx{}; };
struct Accel { VkBuildAccelerationStructureFlagsKHR flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR; VkAccelerationStructureKHR a{}; Buffer store, scratch; VkDeviceAddress at{}; u32 count{}, slot{}; S inst; };
std::vector<u32> freeS, freeT; u32 slot(std::vector<u32>& f, u32& next, u32 most) { if (!f.empty()) { const u32 v = f.back(); f.pop_back(); return v; } if (next >= most) BAD("out of picture slots"); return next++; }
std::map<S, Buffer> bufs; std::map<S, Image> imgs; std::map<S, Pipe> pipes; std::map<S, Accel> tl; std::vector<Accel> blases;
u32 memType(u32 bits, VkMemoryPropertyFlags want) { for (u32 t = 0; t < mem.memoryTypeCount; ++t) if ((bits >> t & 1) && (mem.memoryTypes[t].propertyFlags & want) == want) return t; BAD("no memory type"); }
Buffer make(VkDeviceSize size, bool host) {
  Buffer o; o.size = std::max<VkDeviceSize>((size + 255) & ~VkDeviceSize(255), 256);
  VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; ci.size = o.size;
  ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  if (!host) ci.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | (noRays ? 0 : VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR);
  VK(vkCreateBuffer(dev, &ci, nullptr, &o.b)); VkMemoryRequirements need; vkGetBufferMemoryRequirements(dev, o.b, &need);
  VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO}; fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
  VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, need.size, memType(need.memoryTypeBits, host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
  VK(vkAllocateMemory(dev, &ai, nullptr, &o.m)); VK(vkBindBufferMemory(dev, o.b, o.m, 0));
  VkBufferDeviceAddressInfo ad{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, o.b}; o.at = vkGetBufferDeviceAddress(dev, &ad);
  if (host) VK(vkMapMemory(dev, o.m, 0, VK_WHOLE_SIZE, 0, &o.map)); return o;
}
void drop(Buffer& b) { if (!b.b) return; vkDestroyBuffer(dev, b.b, nullptr), vkFreeMemory(dev, b.m, nullptr), b = {}; }
VkCommandBuffer begin() {
  VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1}; VkCommandBuffer c; VK(vkAllocateCommandBuffers(dev, &ai, &c));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr}; VK(vkBeginCommandBuffer(c, &bi)); return c;
}
void end(VkCommandBuffer c) {
  VK(vkEndCommandBuffer(c)); VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1, si.pCommandBuffers = &c; VK(vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE)); VK(vkQueueWaitIdle(queue)); vkFreeCommandBuffers(dev, pool, 1, &c);
}
void bar(VkCommandBuffer c) {
  VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2}; b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT; b.srcAccessMask = b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
  VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; d.memoryBarrierCount = 1, d.pMemoryBarriers = &b; vkCmdPipelineBarrier2(c, &d);
}
void toGeneral(VkCommandBuffer c, Image& i) {
  VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2}; b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT; b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
  b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b.newLayout = VK_IMAGE_LAYOUT_GENERAL, b.image = i.i; b.subresourceRange = {VkImageAspectFlags(i.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, i.levels, 0, i.layers};
  VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; d.imageMemoryBarrierCount = 1, d.pImageMemoryBarriers = &b; vkCmdPipelineBarrier2(c, &d);
}
struct Fmt { VkFormat f; u32 bytes; u32 block; };
Fmt fmt(const S& s) {
  static const std::map<S, Fmt> m{{"rgba16f", {VK_FORMAT_R16G16B16A16_SFLOAT, 8, 1}}, {"rgba8", {VK_FORMAT_R8G8B8A8_UNORM, 4, 1}}, {"rgba8s", {VK_FORMAT_R8G8B8A8_SNORM, 4, 1}}, {"rgba32f", {VK_FORMAT_R32G32B32A32_SFLOAT, 16, 1}}, {"rg16f", {VK_FORMAT_R16G16_SFLOAT, 4, 1}},
    {"rg32f", {VK_FORMAT_R32G32_SFLOAT, 8, 1}}, {"r8", {VK_FORMAT_R8_UNORM, 1, 1}}, {"rg8", {VK_FORMAT_R8G8_UNORM, 2, 1}}, {"rg8s", {VK_FORMAT_R8G8_SNORM, 2, 1}}, {"r16f", {VK_FORMAT_R16_SFLOAT, 2, 1}}, {"r32f", {VK_FORMAT_R32_SFLOAT, 4, 1}}, {"r32u", {VK_FORMAT_R32_UINT, 4, 1}}, {"r11", {VK_FORMAT_B10G11R11_UFLOAT_PACK32, 4, 1}},
    {"rgba8srgb", {VK_FORMAT_R8G8B8A8_SRGB, 4, 1}}, {"d32", {VK_FORMAT_D32_SFLOAT, 4, 1}}, {"rgb10", {VK_FORMAT_A2B10G10R10_UNORM_PACK32, 4, 1}}, {"rgba16", {VK_FORMAT_R16G16B16A16_UNORM, 8, 1}}, {"rgba16s", {VK_FORMAT_R16G16B16A16_SNORM, 8, 1}}, {"bc7", {VK_FORMAT_BC7_UNORM_BLOCK, 16, 4}}, {"bc4", {VK_FORMAT_BC4_UNORM_BLOCK, 8, 4}}, {"bc5", {VK_FORMAT_BC5_UNORM_BLOCK, 16, 4}}, {"bc1", {VK_FORMAT_BC1_RGB_UNORM_BLOCK, 8, 4}}};
  auto it = m.find(s); if (it == m.end()) BAD("no format %s", s.c_str()); return it->second;
}
Image image(const S& f, u32 w, u32 h, u32 d, u32 layers, bool target, u32 levels = 1) {
  Image o; o.levels = levels; const Fmt q = fmt(f); o.f = q.f, o.w = w, o.h = h, o.d = d, o.layers = layers, o.px = q.bytes, o.depth = f == "d32"; const bool vol = d > 1;
  VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; ci.imageType = vol ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D, ci.format = o.f, ci.extent = {w, h, d}, ci.mipLevels = levels, ci.arrayLayers = layers, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
  ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT; if (target) ci.usage |= o.depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT;
  if (f == "rgb10" || f == "r8") ci.usage &= ~VkImageUsageFlags(0);
  VK(vkCreateImage(dev, &ci, nullptr, &o.i)); VkMemoryRequirements need; vkGetImageMemoryRequirements(dev, o.i, &need); VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, need.size, memType(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
  VK(vkAllocateMemory(dev, &ai, nullptr, &o.m)); VK(vkBindImageMemory(dev, o.i, o.m, 0)); VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO}; vi.image = o.i, vi.viewType = vol ? VK_IMAGE_VIEW_TYPE_3D : layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, vi.format = o.f;
  vi.subresourceRange = {VkImageAspectFlags(o.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, levels, 0, layers}; VK(vkCreateImageView(dev, &vi, nullptr, &o.v));
  o.sampled = slot(freeS, nextSampled, 256); VkDescriptorImageInfo di{VK_NULL_HANDLE, o.v, VK_IMAGE_LAYOUT_GENERAL}; VkWriteDescriptorSet w0{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set0, 0, o.sampled, 1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &di}; vkUpdateDescriptorSets(dev, 1, &w0, 0, nullptr);
  if (target && !o.depth) { o.storage = slot(freeT, nextStorage, 64); w0.dstBinding = 1, w0.dstArrayElement = o.storage, w0.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; vkUpdateDescriptorSets(dev, 1, &w0, 0, nullptr); }
  VkCommandBuffer c = begin(); toGeneral(c, o); end(c); return o;
}
void drop(Image& i) { vkDestroyImageView(dev, i.v, nullptr), vkDestroyImage(dev, i.i, nullptr), vkFreeMemory(dev, i.m, nullptr); freeS.push_back(i.sampled); if (i.storage != ~0u) freeT.push_back(i.storage); i = {}; }
VkDeviceSize fileSize(const S& p) { std::ifstream f(p, std::ios::binary | std::ios::ate); if (!f) BAD("no %s", p.c_str()); return f.tellg(); }
void loadBuf(Buffer& to, const S& path) {
  std::ifstream f(path, std::ios::binary); const VkDeviceSize n = fileSize(path), part = 256ull << 20; Buffer up = make(std::min(n, part), true);
  for (VkDeviceSize a = 0; a < n; a += part) { const VkDeviceSize k = std::min(part, n - a); f.read((char*)up.map, k); VkCommandBuffer c = begin(); VkBufferCopy cp{0, a, k}; vkCmdCopyBuffer(c, up.b, to.b, 1, &cp); end(c); } drop(up);
}
void loadImg(Image& o, const S& path, const Fmt& q) {
  std::ifstream f(path, std::ios::binary); const u32 rows = (o.h + q.block - 1) / q.block, cols = (o.w + q.block - 1) / q.block; const VkDeviceSize slice = VkDeviceSize(rows) * cols * q.bytes; const u32 deep = o.d > 1 ? o.d : o.layers; if (fileSize(path) != slice * deep) BAD("%s holds %llu bytes, not %llu", path.c_str(), (unsigned long long)fileSize(path), (unsigned long long)(slice * deep));
  const u32 at = u32(std::max<VkDeviceSize>(1, std::min<VkDeviceSize>(deep, (256ull << 20) / slice))); Buffer up = make(slice * at, true); const auto t0 = std::chrono::steady_clock::now(); double copy = 0;
  for (u32 z = 0; z < deep; z += at) { const u32 k = std::min(at, deep - z); f.read((char*)up.map, slice * k); const auto t1 = std::chrono::steady_clock::now(); VkCommandBuffer c = begin(); VkBufferImageCopy r{}; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, o.d > 1 ? 0 : z, o.d > 1 ? 1 : k}; r.imageOffset = {0, 0, int(o.d > 1 ? z : 0)}; r.imageExtent = {o.w, o.h, o.d > 1 ? k : 1}; vkCmdCopyBufferToImage(c, up.b, o.i, VK_IMAGE_LAYOUT_GENERAL, 1, &r); end(c); copy += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count(); }
  (void)t0; std::printf("upload %s %.2f GB %.1f ms\n", path.substr(path.rfind('/') + 1).c_str(), slice * deep / 1e9, copy); drop(up);
}
void loadMips(Image& o, const S& path) {     // level after level, each with all its layers, four bytes a texel
  const VkDeviceSize n = fileSize(path); Buffer up = make(n, true); std::ifstream f(path, std::ios::binary); f.read((char*)up.map, n); VkCommandBuffer c = begin(); VkDeviceSize at = 0;
  for (u32 l = 0; l < o.levels; ++l) { VkBufferImageCopy r{}; r.bufferOffset = at; r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l, 0, o.layers}; r.imageExtent = {std::max(1u, o.w >> l), std::max(1u, o.h >> l), 1}; at += VkDeviceSize(r.imageExtent.width) * r.imageExtent.height * o.px * o.layers; vkCmdCopyBufferToImage(c, up.b, o.i, VK_IMAGE_LAYOUT_GENERAL, 1, &r); }
  if (at != n) BAD("%s holds %llu bytes, not %llu", path.c_str(), (unsigned long long)n, (unsigned long long)at); end(c); drop(up);
}
std::vector<char> slurp(const S& path) { std::ifstream f(path, std::ios::binary); if (!f) BAD("no %s", path.c_str()); return {std::istreambuf_iterator<char>(f), {}}; }
VkShaderModule module(const S& path) { const auto code = slurp(path); VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, code.size(), (const u32*)code.data()}; VkShaderModule m; VK(vkCreateShaderModule(dev, &mi, nullptr, &m)); return m; }
std::vector<S> split(const S& s, char c) { std::vector<S> o; std::stringstream f(s); S p; while (std::getline(f, p, c)) if (!p.empty()) o.push_back(p); return o; }
VkPipeline graphics(bool mesh, const S& vs, const S& fs, const S& colours, const S& blend, const S& depth, bool cull) {
  VkShaderModule a = module(vs), b = module(fs); VkPipelineShaderStageCreateInfo st[2]{}; for (auto& s : st) s.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, s.pName = "main"; st[0].stage = mesh ? VK_SHADER_STAGE_MESH_BIT_EXT : VK_SHADER_STAGE_VERTEX_BIT, st[0].module = a, st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, st[1].module = b;
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO}; VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO}; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO}; rs.lineWidth = 1, rs.cullMode = cull ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE, rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO}; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO}; if (depth != "-") { ds.depthTestEnable = 1, ds.depthWriteEnable = depth != "test" && depth != "behind", ds.depthCompareOp = depth == "less" ? VK_COMPARE_OP_LESS : depth == "always" || depth == "full" || depth == "shut" ? VK_COMPARE_OP_ALWAYS : depth == "behind" ? VK_COMPARE_OP_LESS : depth == "test" ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_GREATER; } if (depth != "-" && depth != "less") rs.depthClampEnable = 1;
  const auto cols = colours == "-" ? std::vector<S>{} : split(colours, ','); std::vector<VkFormat> fs_; std::vector<VkPipelineColorBlendAttachmentState> at; for (const auto& c : cols) { fs_.push_back(fmt(c).f); VkPipelineColorBlendAttachmentState x{}; x.colorWriteMask = 15; if (blend != "none") x.blendEnable = 1, x.srcColorBlendFactor = x.dstColorBlendFactor = x.srcAlphaBlendFactor = x.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE, x.colorBlendOp = x.alphaBlendOp = blend == "max" ? VK_BLEND_OP_MAX : VK_BLEND_OP_ADD; if (blend == "over") x.dstColorBlendFactor = x.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; if (blend == "under") x.srcColorBlendFactor = VK_BLEND_FACTOR_DST_ALPHA, x.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO, x.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; at.push_back(x); }
  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO}; cb.attachmentCount = u32(at.size()), cb.pAttachments = at.data(); const VkDynamicState dyn[]{VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT}; VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO}; dy.dynamicStateCount = 2, dy.pDynamicStates = dyn;
  VkPipelineRenderingCreateInfo rc{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO}; rc.colorAttachmentCount = u32(fs_.size()), rc.pColorAttachmentFormats = fs_.data(), rc.depthAttachmentFormat = depth != "-" ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_UNDEFINED;
  VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rc}; ci.stageCount = 2, ci.pStages = st, ci.pVertexInputState = &vi, ci.pInputAssemblyState = &ia, ci.pViewportState = &vp, ci.pRasterizationState = &rs, ci.pMultisampleState = &ms, ci.pDepthStencilState = &ds, ci.pColorBlendState = &cb, ci.pDynamicState = &dy, ci.layout = layout;
  VkPipeline p; VK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p)); return p;
}
Accel accel(VkAccelerationStructureTypeKHR type, VkAccelerationStructureGeometryKHR g, u32 n, bool quick = false) {
  Accel o; o.count = n; if (quick) o.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR; VkAccelerationStructureBuildGeometryInfoKHR bi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR}; bi.type = type, bi.flags = o.flags, bi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, bi.geometryCount = 1, bi.pGeometries = &g;
  VkAccelerationStructureBuildSizesInfoKHR sz{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR}; pvkGetAccelerationStructureBuildSizesKHR(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &bi, &n, &sz); o.store = make(sz.accelerationStructureSize, false), o.scratch = make(sz.buildScratchSize + 256, false);
  VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR}; ci.buffer = o.store.b, ci.size = sz.accelerationStructureSize, ci.type = type; VK(pvkCreateAccelerationStructureKHR(dev, &ci, nullptr, &o.a)); VkAccelerationStructureDeviceAddressInfoKHR ad{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, nullptr, o.a}; o.at = pvkGetAccelerationStructureDeviceAddressKHR(dev, &ad); return o;
}
void buildInto(VkCommandBuffer c, Accel& o, VkAccelerationStructureTypeKHR type, VkAccelerationStructureGeometryKHR g) {
  VkAccelerationStructureBuildGeometryInfoKHR bi{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR}; bi.type = type, bi.flags = o.flags, bi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, bi.geometryCount = 1, bi.pGeometries = &g, bi.dstAccelerationStructure = o.a, bi.scratchData.deviceAddress = (o.scratch.at + 255) & ~VkDeviceAddress(255);
  VkAccelerationStructureBuildRangeInfoKHR r{o.count, 0, 0, 0}; const VkAccelerationStructureBuildRangeInfoKHR* pr = &r; pvkCmdBuildAccelerationStructuresKHR(c, 1, &bi, &pr);
}
VkAccelerationStructureGeometryKHR instGeo(VkDeviceAddress at) { VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR}; g.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR; g.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, nullptr, VK_FALSE, {at}}; return g; }
struct Pass { u32 first = 0; enum K { Run, RunI, Build, Zero, Draw, DrawI, Tasks, TasksI } k; S label; VkPipeline p{}; u32 x{}, y{}, z{}; Buffer* ind{}; VkDeviceSize off{}; std::vector<Image*> cols; Image* depth{}; bool clear{}, wait{true}, full{}, keepz{}; std::vector<unsigned char> push; Accel* tlas{}; };
template <class M> auto& must(M& m, const S& k) { auto it = m.find(k); if (it == m.end()) BAD("no %s", k.c_str()); return it->second; }
void args(std::istringstream& in, Pass& p) {
  S a; auto put = [&](const void* q, size_t n) { while (p.push.size() % n) p.push.push_back(0); const auto* c = (const unsigned char*)q; p.push.insert(p.push.end(), c, c + n); };
  while (in >> a) { if (a[0] == '@') { u64 v = must(bufs, a.substr(1)).at; put(&v, 8); } else if (a[0] == '~') { u32 v = must(imgs, a.substr(1)).sampled; put(&v, 4); } else if (a[0] == '#') { u32 v = must(imgs, a.substr(1)).storage; put(&v, 4); } else if (a.compare(0, 2, "i:") == 0) { u32 v = u32(std::stoul(a.substr(2))); put(&v, 4); } else if (a.compare(0, 2, "f:") == 0) { float v = std::stof(a.substr(2)); put(&v, 4); } else BAD("argument %s", a.c_str()); }
  if (p.push.size() > 256) BAD("too many arguments");
}
void record(VkCommandBuffer c, const Pass& p) {
  if (!p.push.empty()) vkCmdPushConstants(c, layout, VK_SHADER_STAGE_ALL, 0, u32(p.push.size()), p.push.data());
  if (p.k == Pass::Zero) { vkCmdFillBuffer(c, p.ind->b, 0, VK_WHOLE_SIZE, p.x); return; }
  if (p.k == Pass::Build) { buildInto(c, *p.tlas, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, instGeo(must(bufs, p.tlas->inst + "+").at)); return; }
  if (p.k == Pass::Run || p.k == Pass::RunI) { vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, p.p); if (p.k == Pass::Run) vkCmdDispatch(c, p.x, p.y, p.z); else vkCmdDispatchIndirect(c, p.ind->b, p.off); return; }
  std::vector<VkRenderingAttachmentInfo> at; u32 w = 0, h = 0; for (auto* i : p.cols) { VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}; a.clearValue.color.float32[3] = p.full ? 1.f : 0.f; a.imageView = i->v, a.imageLayout = VK_IMAGE_LAYOUT_GENERAL, a.loadOp = p.clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, a.storeOp = VK_ATTACHMENT_STORE_OP_STORE; at.push_back(a); w = i->w, h = i->h; }
  VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}; if (p.depth) da.imageView = p.depth->v, da.imageLayout = VK_IMAGE_LAYOUT_GENERAL, da.loadOp = p.clear && !p.keepz ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, da.storeOp = VK_ATTACHMENT_STORE_OP_STORE, w = p.depth->w, h = p.depth->h;
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO}; ri.renderArea = {{0, 0}, {w, h}}, ri.layerCount = 1, ri.colorAttachmentCount = u32(at.size()), ri.pColorAttachments = at.data(), ri.pDepthAttachment = p.depth ? &da : nullptr; vkCmdBeginRendering(c, &ri);
  VkViewport vp{0, 0, float(w), float(h), 0, 1}; VkRect2D sc{{0, 0}, {w, h}}; vkCmdSetViewportWithCount(c, 1, &vp), vkCmdSetScissorWithCount(c, 1, &sc); vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p.p);
  if (p.k == Pass::Draw) vkCmdDraw(c, p.x, p.y, p.first, 0); else if (p.k == Pass::DrawI) vkCmdDrawIndirect(c, p.ind->b, p.off, 1, 16); else if (p.k == Pass::Tasks) { pvkCmdDrawMeshTasksEXT(c, std::min(1024u, p.x), (p.x + 1023) / 1024, 1); } else pvkCmdDrawMeshTasksIndirectEXT(c, p.ind->b, p.off, 1, 12);
  vkCmdEndRendering(c);
}
int main() {
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_3; VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ii.pApplicationInfo = &app; const char* val = "VK_LAYER_KHRONOS_validation"; if (std::getenv("VALIDATE")) ii.enabledLayerCount = 1, ii.ppEnabledLayerNames = &val; VK(vkCreateInstance(&ii, nullptr, &inst));
  u32 n = 8; VkPhysicalDevice all[8]; vkEnumeratePhysicalDevices(inst, &n, all); if (!n) BAD("no device"); gpu = all[0]; VkPhysicalDeviceProperties props; for (u32 i = 0; i < n; ++i) { vkGetPhysicalDeviceProperties(all[i], &props); if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) { gpu = all[i]; break; } } vkGetPhysicalDeviceProperties(gpu, &props); period = props.limits.timestampPeriod; std::printf("device %s\n", props.deviceName);
  vkGetPhysicalDeviceMemoryProperties(gpu, &mem); u32 nf = 0; vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nf, nullptr); std::vector<VkQueueFamilyProperties> fam(nf); vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nf, fam.data()); while (!(fam[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
  const float one = 1; VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &one};
  VkPhysicalDeviceMeshShaderFeaturesEXT ms{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT}; ms.meshShader = 1, ms.taskShader = 1; VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, &ms, 1}; VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rq}; as.accelerationStructure = 1;
  VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &as}; v13.synchronization2 = 1, v13.maintenance4 = 1, v13.dynamicRendering = 1, v13.shaderDemoteToHelperInvocation = 1, v13.subgroupSizeControl = 1;
  VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &v13}; v12.bufferDeviceAddress = 1, v12.scalarBlockLayout = 1, v12.vulkanMemoryModel = 1, v12.vulkanMemoryModelDeviceScope = 1, v12.shaderBufferInt64Atomics = 1, v12.shaderFloat16 = 1, v12.descriptorIndexing = 1, v12.runtimeDescriptorArray = 1, v12.descriptorBindingPartiallyBound = 1, v12.descriptorBindingSampledImageUpdateAfterBind = 1, v12.descriptorBindingStorageImageUpdateAfterBind = 1, v12.shaderSampledImageArrayNonUniformIndexing = 1, v12.shaderInt8 = 1, v12.storageBuffer8BitAccess = 1;
  VkPhysicalDeviceVulkan11Features v11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &v12}; v11.variablePointers = 1, v11.variablePointersStorageBuffer = 1, v11.storageBuffer16BitAccess = 1, v11.shaderDrawParameters = 1;
  VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v11}; f2.features.shaderInt64 = 1, f2.features.shaderInt16 = 1, f2.features.shaderStorageImageReadWithoutFormat = 1, f2.features.shaderStorageImageWriteWithoutFormat = 1, f2.features.textureCompressionBC = 1, f2.features.independentBlend = 1, f2.features.fragmentStoresAndAtomics = 1, f2.features.vertexPipelineStoresAndAtomics = 1, f2.features.samplerAnisotropy = 1, f2.features.depthClamp = 1;
  std::vector<const char*> ext{"VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations", "VK_EXT_mesh_shader"}; { u32 k = 0; vkEnumerateDeviceExtensionProperties(gpu, nullptr, &k, nullptr); std::vector<VkExtensionProperties> have(k); vkEnumerateDeviceExtensionProperties(gpu, nullptr, &k, have.data()); bool rays = false; for (auto& e : have) if (!std::strcmp(e.extensionName, "VK_KHR_ray_query")) rays = true; if (!rays) { ext = {"VK_EXT_mesh_shader"}, v13.pNext = &ms, noRays = true; std::printf("no rays here\n"); } }
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2}; di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi, di.enabledExtensionCount = u32(ext.size()), di.ppEnabledExtensionNames = ext.data(); VK(vkCreateDevice(gpu, &di, nullptr, &dev)); vkGetDeviceQueue(dev, family, 0, &queue);
#define GET(f) p##f = (PFN_##f)vkGetDeviceProcAddr(dev, #f)
  GET(vkCreateAccelerationStructureKHR); GET(vkGetAccelerationStructureBuildSizesKHR); GET(vkCmdBuildAccelerationStructuresKHR); GET(vkGetAccelerationStructureDeviceAddressKHR); GET(vkCmdDrawMeshTasksEXT); GET(vkCmdDrawMeshTasksIndirectEXT);
  VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, 0, family}; VK(vkCreateCommandPool(dev, &pi, nullptr, &pool)); VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; qp.queryType = VK_QUERY_TYPE_TIMESTAMP, qp.queryCount = 8192; VkQueryPool stamps; VK(vkCreateQueryPool(dev, &qp, nullptr, &stamps));
  for (int k = 0; k < 4; ++k) { VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; if (k >= 2) si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR; if (k == 3) si.anisotropyEnable = 1, si.maxAnisotropy = 16; si.magFilter = si.minFilter = k == 1 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR; si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; si.maxLod = VK_LOD_CLAMP_NONE; VK(vkCreateSampler(dev, &si, nullptr, &samp[k])); }
  const VkShaderStageFlags every = VK_SHADER_STAGE_ALL; VkDescriptorSetLayoutBinding lb[4]{{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 256, every, nullptr}, {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 64, every, nullptr}, {2, VK_DESCRIPTOR_TYPE_SAMPLER, 4, every, samp}, {3, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 64, every, nullptr}};
  VkDescriptorBindingFlags bf[4]{VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT, VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT, 0, VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT}; VkDescriptorSetLayoutBindingFlagsCreateInfo bfi{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, noRays ? 3u : 4u, bf};
  VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bfi, VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, noRays ? 3u : 4u, lb}; VK(vkCreateDescriptorSetLayout(dev, &lci, nullptr, &dsl)); VkDescriptorPoolSize ps[4]{{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 256}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 64}, {VK_DESCRIPTOR_TYPE_SAMPLER, 4}, {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 64}};
  VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT, 1, noRays ? 3u : 4u, ps}; VK(vkCreateDescriptorPool(dev, &pci, nullptr, &dpool)); VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, dpool, 1, &dsl}; VK(vkAllocateDescriptorSets(dev, &da, &set0));
  VkPushConstantRange range{every, 0, 256}; VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &dsl, 1, &range}; VK(vkCreatePipelineLayout(dev, &pl, nullptr, &layout));
  std::vector<Pass> frame; bool in_frame = false, wait = true; S line;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line); S op, name; if (!(in >> op) || op[0] == ';') continue;
    if (in_frame) {
      if (op == "end") { in_frame = false; continue; } if (op == "nobar") { wait = false; continue; }
      Pass p; p.wait = wait; wait = true; in >> p.label; S s; auto targets = [&] { S cols, dep, lo; in >> cols >> dep >> lo; if (cols != "-") for (auto& c : split(cols, ',')) p.cols.push_back(&must(imgs, c)); if (dep != "-") p.depth = &must(imgs, dep); p.clear = lo[0] == 'c'; p.full = lo == "clear1" || lo == "clear1z"; p.keepz = lo == "clearc" || lo == "clear1"; };
      if (op == "run") { in >> s >> p.x >> p.y >> p.z; p.k = Pass::Run, p.p = must(pipes, s).p; args(in, p); } else if (op == "runi") { S b; in >> s >> b >> p.off; p.k = Pass::RunI, p.p = must(pipes, s).p, p.ind = &must(bufs, b); args(in, p); }
      else if (op == "build") { in >> s; p.k = Pass::Build, p.tlas = &must(tl, s); } else if (op == "zero") { in >> s; p.k = Pass::Zero, p.ind = &must(bufs, s); in >> p.x; }
      else if (op == "draw") { in >> s >> p.x >> p.y; if (auto q = s.find('+'); q != S::npos) p.first = u32(std::stoul(s.substr(q + 1))), s = s.substr(0, q); p.k = Pass::Draw, p.p = must(pipes, s).p; targets(); args(in, p); } else if (op == "drawi") { S b; in >> s >> b >> p.off; p.k = Pass::DrawI, p.p = must(pipes, s).p, p.ind = &must(bufs, b); targets(); args(in, p); }
      else if (op == "tasks") { in >> s >> p.x; p.k = Pass::Tasks, p.p = must(pipes, s).p; targets(); args(in, p); } else if (op == "tasksi") { S b; in >> s >> b >> p.off; p.k = Pass::TasksI, p.p = must(pipes, s).p, p.ind = &must(bufs, b); targets(); args(in, p); } else BAD("pass %s", op.c_str());
      frame.push_back(p); continue;
    }
    in >> name; S path, f; u32 w, h, d; if ((op == "img" || op == "vol" || op == "arr" || op == "arrm" || op == "svol") && imgs.count(name)) { drop(imgs[name]); imgs.erase(name); }
    if (op == "buf") { u64 b; in >> b; if (bufs.count(name)) drop(bufs[name]); bufs[name] = make(b, false); VkCommandBuffer c = begin(); vkCmdFillBuffer(c, bufs[name].b, 0, VK_WHOLE_SIZE, 0); end(c); }
    else if (op == "bufile") { in >> path; if (bufs.count(name)) drop(bufs[name]); bufs[name] = make(fileSize(path), false); loadBuf(bufs[name], path); }
    else if (op == "vol") { in >> f >> w >> h >> d >> path; imgs[name] = image(f, w, h, d, 1, false); loadImg(imgs[name], path, fmt(f)); }
    else if (op == "arr") { in >> f >> w >> h >> d >> path; imgs[name] = image(f, w, h, 1, d, false); loadImg(imgs[name], path, fmt(f)); }
    else if (op == "arrm") { in >> f >> w >> h >> d >> path; u32 l = 1; while (std::max(w, h) >> l) ++l; imgs[name] = image(f, w, h, 1, d, false, l); loadMips(imgs[name], path); }
    else if (op == "img") { in >> f >> w >> h; imgs[name] = image(f, w, h, 1, 1, true); }
    else if (op == "svol") { in >> f >> w >> h >> d; imgs[name] = image(f, w, h, d, 1, true); }
    else if (op == "drop") { if (imgs.count(name)) { drop(imgs[name]); imgs.erase(name); } else if (bufs.count(name)) { drop(bufs[name]); bufs.erase(name); } }
    else if (op == "comp") { in >> path; VkShaderModule m = module(path); VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", nullptr}; ci.layout = layout; VK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &ci, nullptr, &pipes[name].p)); }
    else if (op == "gfx" || op == "mesh") { S vs, fs, cols, blend, dep, cull; in >> vs >> fs >> cols >> blend >> dep >> cull; pipes[name].p = graphics(op == "mesh", vs, fs, cols, blend, dep, cull == "cull"); }
    else if (noRays && (op == "blas" || op == "tlas")) ;
    else if (op == "blas") {
      S kind, b; u32 k; in >> kind >> b >> k; VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR}; const auto at = must(bufs, b).at; if (kind == "tri") { g.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR, g.flags = VK_GEOMETRY_OPAQUE_BIT_KHR; auto& t = g.geometry.triangles; t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR, t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT, t.vertexData.deviceAddress = at, t.vertexStride = 12, t.maxVertex = 3 * k - 1, t.indexType = VK_INDEX_TYPE_NONE_KHR; } else { g.geometryType = VK_GEOMETRY_TYPE_AABBS_KHR; g.geometry.aabbs = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_AABBS_DATA_KHR, nullptr, {at}, 24}; }
      Accel a = accel(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, g, k); VkCommandBuffer c = begin(); buildInto(c, a, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, g); end(c); std::printf("blas %s %u things %.2f MB\n", name.c_str(), k, a.store.size / 1e6); drop(a.scratch); blases.push_back(a);
    }
    else if (op == "tlas") {
      S b, quick; u32 k; in >> b >> k >> quick; auto& src = must(bufs, b); Buffer h = make(src.size, true); { VkCommandBuffer c = begin(); VkBufferCopy cp{0, 0, src.size}; vkCmdCopyBuffer(c, src.b, h.b, 1, &cp); end(c); } auto* q = (VkAccelerationStructureInstanceKHR*)h.map; for (u32 i = 0; i < k; ++i) q[i].accelerationStructureReference = blases.at(q[i].accelerationStructureReference).at;
      Buffer t = bufs.count(b + "+") ? bufs[b + "+"] : make(src.size, false); { VkCommandBuffer c = begin(); VkBufferCopy cp{0, 0, src.size}; vkCmdCopyBuffer(c, h.b, t.b, 1, &cp); end(c); } drop(h); bufs[b + "+"] = t; Accel a = accel(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, instGeo(t.at), k, quick == "build"); a.inst = b; if (nextTlas >= 64) BAD("out of tree slots"); a.slot = nextTlas++; VkCommandBuffer c = begin(); buildInto(c, a, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, instGeo(t.at)); end(c); std::printf("tlas %s %u copies slot %u %.2f MB\n", name.c_str(), k, a.slot, a.store.size / 1e6);
      VkWriteDescriptorSetAccelerationStructureKHR wa{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, nullptr, 1, &a.a}; VkWriteDescriptorSet w0{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &wa, set0, 3, a.slot, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR}; vkUpdateDescriptorSets(dev, 1, &w0, 0, nullptr); tl[name] = a;
    }
    else if (op == "frame") { frame.clear(); in_frame = true; }
    else if (op == "time") {
      double budget; in >> budget; const u32 per = u32(frame.size()) + 1; std::vector<std::vector<double>> ms(per); u32 now = 1; double used = 0; const auto t0 = std::chrono::steady_clock::now(); bool warm = budget > 0; std::vector<double> firsts;
      while (true) {
        VkCommandBuffer c = begin(); vkCmdResetQueryPool(c, stamps, 0, now * per); vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set0, 0, nullptr); vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set0, 0, nullptr);
        for (u32 i = 0; i < now; ++i) { bar(c); vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, stamps, i * per); for (u32 k = 0; k < frame.size(); ++k) { if (k && frame[k].wait) bar(c); record(c, frame[k]); vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, stamps, i * per + k + 1); } }
        end(c); std::vector<u64> t(now * per); VK(vkGetQueryPoolResults(dev, stamps, 0, now * per, t.size() * 8, t.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT)); double whole = 0;
        for (u32 i = 0; i < now; ++i) { whole = double(t[i * per + per - 1] - t[i * per]) * period / 1e6; if (!warm) { ms[0].push_back(whole); for (u32 k = 1; k < per; ++k) ms[k].push_back(double(t[i * per + k] - t[i * per + k - 1]) * period / 1e6); } }
        used = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); if (budget <= 0) break;
        now = std::max(1u, std::min({u32(60. / std::max(whole, .01)), 8192 / per, 512u})); if (used > budget * .35 && warm) { warm = false; continue; } if (used > budget && !warm) break;       // the first third lets the clock settle
      }
      std::printf("%s", name.c_str()); for (u32 k = 0; k < per; ++k) { auto& v = ms[k]; std::sort(v.begin(), v.end()); if (k == 0) std::printf(" %.4f %.4f n%zu", v[v.size() / 2], v[0], v.size()); else std::printf(" %s=%.4f", frame[k - 1].label.c_str(), v[v.size() / 2]); }
      const auto wall = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); std::printf(" t%.2f %.2f\n", wall - used * .65e-3, wall);
    }
    else if (op == "dump") {
      in >> path; std::ofstream o(path, std::ios::binary); if (imgs.count(name)) { auto& i = imgs[name]; const VkDeviceSize n2 = VkDeviceSize(i.w) * i.h * i.px; Buffer b = make(n2, true); VkCommandBuffer c = begin(); bar(c); VkBufferImageCopy r{}; r.imageSubresource = {VkImageAspectFlags(i.depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, 1}; r.imageExtent = {i.w, i.h, 1}; vkCmdCopyImageToBuffer(c, i.i, VK_IMAGE_LAYOUT_GENERAL, b.b, 1, &r); end(c); o.write((char*)b.map, n2); drop(b); }
      else { auto& s = must(bufs, name); Buffer b = make(s.size, true); VkCommandBuffer c = begin(); bar(c); VkBufferCopy cp{0, 0, s.size}; vkCmdCopyBuffer(c, s.b, b.b, 1, &cp); end(c); o.write((char*)b.map, s.size); drop(b); }
    }
    else if (op == "say") std::printf("%s\n", line.c_str()); else BAD("command %s", line.c_str());
    std::fflush(stdout);
  }
}
