#include "renderer.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>

#include "h1_finish_comp.h"
#include "h1_init_comp.h"
#include "h1_row_frag.h"
#include "h1_row_frag_no_composite.h"
#include "h1_row_frag_no_interlock.h"
#include "h1_row_vert.h"

namespace tier0n::h1 {
namespace {

struct PC {
  uint32_t W, H, nt4, P, nrows, debug, sample_bits, nfrag;
};

constexpr VkBufferUsageFlags kStorage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                        VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
// binding of each input buffer: rows 14, pieces 0, far 1, paints 2, tile slots 4
constexpr uint32_t kInBinding[5] = {14, 0, 1, 2, 4};

uint64_t round_up(uint64_t v) {
  uint64_t p = 4096;
  while (p < v) p <<= 1;
  return p;
}

void barrier(VkCommandBuffer cmd, VkPipelineStageFlags src, VkAccessFlags sa, VkPipelineStageFlags dst, VkAccessFlags da) {
  VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
  mb.srcAccessMask = sa;
  mb.dstAccessMask = da;
  vkCmdPipelineBarrier(cmd, src, dst, 0, 1, &mb, 0, nullptr, 0, nullptr);
}

}  // namespace

Renderer::Renderer(vk::Context& c, uint32_t slots) : c_(c), slots_(slots) {
  std::vector<VkDescriptorSetLayoutBinding> b;
  for (uint32_t i = 0; i <= 14; ++i) {
    if (i == 6) continue;
    VkDescriptorSetLayoutBinding x{};
    x.binding = i;
    x.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    x.descriptorCount = 1;
    x.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
    b.push_back(x);
  }
  VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
  dci.bindingCount = uint32_t(b.size());
  dci.pBindings = b.data();
  H1_VK(vkCreateDescriptorSetLayout(c.dev, &dci, nullptr, &dsl_));
  VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(PC)};
  VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  plci.setLayoutCount = 1;
  plci.pSetLayouts = &dsl_;
  plci.pushConstantRangeCount = 1;
  plci.pPushConstantRanges = &pcr;
  H1_VK(vkCreatePipelineLayout(c.dev, &plci, nullptr, &pl_));
  // compute pipelines
  auto compute = [&](const uint32_t* code, size_t bytes) {
    VkShaderModule m = c.shader(code, bytes);
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", nullptr};
    ci.layout = pl_;
    VkPipeline p;
    H1_VK(vkCreateComputePipelines(c.dev, VK_NULL_HANDLE, 1, &ci, nullptr, &p));
    vkDestroyShaderModule(c.dev, m, nullptr);
    return p;
  };
  finish_ = compute(h1_finish_comp, sizeof h1_finish_comp);
  init_ = compute(h1_init_comp, sizeof h1_init_comp);
  // the row pass: no attachments, ordered pixel interlock in the fragment stage
  // H1_ROW_VARIANT=no_interlock|no_composite selects a diagnostic row pass (wrong output; cost split only).
  const char* rv = std::getenv("H1_ROW_VARIANT");
  const std::string variant = rv ? rv : "";
  VkShaderModule vs = c.shader(h1_row_vert, sizeof h1_row_vert);
  VkShaderModule fs = variant == "no_interlock"  ? c.shader(h1_row_frag_no_interlock, sizeof h1_row_frag_no_interlock)
                      : variant == "no_composite" ? c.shader(h1_row_frag_no_composite, sizeof h1_row_frag_no_composite)
                                                  : c.shader(h1_row_frag, sizeof h1_row_frag);
  VkPipelineShaderStageCreateInfo st[2] = {
      {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", nullptr},
      {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", nullptr}};
  VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  vp.viewportCount = 1;
  vp.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.lineWidth = 1.f;
  VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  ds.dynamicStateCount = 2;
  ds.pDynamicStates = dyn;
  VkPipelineRenderingCreateInfo ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
  VkGraphicsPipelineCreateInfo gci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  gci.pNext = &ri;
  gci.stageCount = 2;
  gci.pStages = st;
  gci.pVertexInputState = &vi;
  gci.pInputAssemblyState = &ia;
  gci.pViewportState = &vp;
  gci.pRasterizationState = &rs;
  gci.pMultisampleState = &ms;
  gci.pColorBlendState = &cb;
  gci.pDynamicState = &ds;
  gci.layout = pl_;
  H1_VK(vkCreateGraphicsPipelines(c.dev, VK_NULL_HANDLE, 1, &gci, nullptr, &row_));
  vkDestroyShaderModule(c.dev, vs, nullptr);
  vkDestroyShaderModule(c.dev, fs, nullptr);
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16 * slots};
  VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  dpci.maxSets = slots;
  dpci.poolSizeCount = 1;
  dpci.pPoolSizes = &ps;
  H1_VK(vkCreateDescriptorPool(c.dev, &dpci, nullptr, &dp_));
  for (Slot& s : slots_) {
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = dp_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &dsl_;
    H1_VK(vkAllocateDescriptorSets(c.dev, &ai, &s.ds));
    VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = c.pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    H1_VK(vkAllocateCommandBuffers(c.dev, &cai, &s.cmd));
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    H1_VK(vkCreateFence(c.dev, &fci, nullptr, &s.fence));
    VkQueryPoolCreateInfo qci{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qci.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qci.queryCount = 4;
    H1_VK(vkCreateQueryPool(c.dev, &qci, nullptr, &s.qp));
  }
  // the sample pattern
  pattern_ = c.buffer(512, kStorage, vk::Context::Device);
  stats_ = c.buffer(256, kStorage, vk::Context::Device);
}

Renderer::~Renderer() {
  vkDeviceWaitIdle(c_.dev);
  for (Slot& s : slots_) {
    c_.free(s.staging);
    for (auto& b : s.in) c_.free(b);
    vkDestroyFence(c_.dev, s.fence, nullptr);
    vkDestroyQueryPool(c_.dev, s.qp, nullptr);
  }
  for (vk::Buffer* b : {&pattern_, &dirty_, &ssc_, &stt_, &ent_, &frags_, &out_, &dbg_, &stats_, &readback_}) c_.free(*b);
  vkDestroyDescriptorPool(c_.dev, dp_, nullptr);
  vkDestroyPipeline(c_.dev, row_, nullptr);
  vkDestroyPipeline(c_.dev, finish_, nullptr);
  vkDestroyPipeline(c_.dev, init_, nullptr);
  vkDestroyPipelineLayout(c_.dev, pl_, nullptr);
  vkDestroyDescriptorSetLayout(c_.dev, dsl_, nullptr);
}

void Renderer::ensure_state(uint32_t W, uint32_t H, uint32_t slots_needed) {
  if (W == W_ && H == H_ && slots_needed <= frag_slots_) return;
  for (Slot& s : slots_)
    if (s.pending) vkWaitForFences(c_.dev, 1, &s.fence, VK_TRUE, UINT64_MAX), s.pending = false;
  vkDeviceWaitIdle(c_.dev);
  if (W != W_ || H != H_) {
    for (vk::Buffer* b : {&dirty_, &ssc_, &stt_, &ent_, &out_, &dbg_, &readback_}) c_.free(*b);
    const uint64_t n = uint64_t(W) * H;
    dirty_ = c_.buffer(4 * n, kStorage, vk::Context::Device);
    ssc_ = c_.buffer(16 * n, kStorage, vk::Context::Device);
    stt_ = c_.buffer(16 * n, kStorage, vk::Context::Device);
    ent_ = c_.buffer(4 * n, kStorage, vk::Context::Device);
    out_ = c_.buffer(16 * n, kStorage, vk::Context::Device);
    dbg_ = c_.buffer(36 * n, kStorage, vk::Context::Device);
    readback_ = c_.buffer(36 * n, kStorage, vk::Context::Readback);
    W_ = W;
    H_ = H;
  }
  if (slots_needed > frag_slots_ || !frags_.buf) {
    c_.free(frags_);
    frag_slots_ = std::max<uint32_t>(64, uint32_t(round_up(std::max<uint32_t>(slots_needed, 1))));
    frags_ = c_.buffer(uint64_t(frag_slots_) * 16 * 144, kStorage, vk::Context::Device);
  }
  init_pending_ = true;
  for (Slot& s : slots_)
    if (s.in[0].buf) write_ds(s);
}

void Renderer::write_ds(Slot& s) {
  std::vector<VkDescriptorBufferInfo> bi;
  std::vector<uint32_t> bind;
  auto add = [&](uint32_t b, const vk::Buffer& x) {
    bi.push_back({x.buf, 0, VK_WHOLE_SIZE});
    bind.push_back(b);
  };
  for (int k = 0; k < 5; ++k) add(kInBinding[k], s.in[k]);
  add(3, pattern_);
  add(5, dirty_);
  add(7, ssc_);
  add(8, stt_);
  add(9, ent_);
  add(10, frags_);
  add(11, out_);
  add(12, dbg_);
  add(13, stats_);
  std::vector<VkWriteDescriptorSet> w(bi.size());
  for (size_t i = 0; i < bi.size(); ++i) {
    w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w[i].dstSet = s.ds;
    w[i].dstBinding = bind[i];
    w[i].descriptorCount = 1;
    w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    w[i].pBufferInfo = &bi[i];
  }
  vkUpdateDescriptorSets(c_.dev, uint32_t(w.size()), w.data(), 0, nullptr);
}

void Renderer::stage(uint32_t slot, const FrameGeom& g, Packer& pk, t0::ThreadPool* pool, double* pack_ms) {
  Slot& s = slots_[slot];
  pk.plan(g, pool);
  ensure_state(uint32_t(g.W), uint32_t(g.H), pk.sizes.slots);
  const uint64_t bytes[5] = {pk.sizes.rows_bytes(), pk.sizes.pieces_bytes(), pk.sizes.far_bytes(), pk.sizes.paints_bytes(),
                             uint64_t(pk.tile_slot.size()) * 4};
  uint64_t total = 0;
  for (int k = 0; k < 5; ++k) {
    s.off[k] = total;
    s.bytes[k] = bytes[k];
    total += (bytes[k] + 255) / 256 * 256;
  }
  bool rewrite = false;
  if (s.staging.size < total) {
    c_.free(s.staging);
    s.staging = c_.buffer(round_up(total), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Context::Upload);
  }
  for (int k = 0; k < 5; ++k)
    if (s.in[k].size < std::max<uint64_t>(bytes[k], 256)) {
      if (s.pending) vkWaitForFences(c_.dev, 1, &s.fence, VK_TRUE, UINT64_MAX), s.pending = false;
      c_.free(s.in[k]);
      s.in[k] = c_.buffer(round_up(std::max<uint64_t>(bytes[k], 256)), kStorage, vk::Context::Device);
      rewrite = true;
    }
  if (rewrite) write_ds(s);
  auto* base = static_cast<uint8_t*>(s.staging.map);
  auto t0c = std::chrono::steady_clock::now();
  pk.write(g, reinterpret_cast<uint32_t*>(base + s.off[0]), reinterpret_cast<uint32_t*>(base + s.off[1]),
           reinterpret_cast<double*>(base + s.off[2]), reinterpret_cast<uint32_t*>(base + s.off[3]), pool);
  std::memcpy(base + s.off[4], pk.tile_slot.data(), bytes[4]);
  if (pack_ms) *pack_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0c).count();
  s.nrows = pk.sizes.rows;
  s.W = uint32_t(g.W);
  s.H = uint32_t(g.H);
  s.nt4 = uint32_t(g.WA / 4);
  s.sample_bits = g.sample_bits;
}

uint64_t Renderer::upload_bytes(uint32_t slot) const {
  uint64_t t = 0;
  for (uint64_t b : slots_[slot].bytes) t += b;
  return t;
}

void Renderer::stage_paints(uint32_t slot, const FrameGeom& g, const Packer& pk) {
  Slot& s = slots_[slot];
  if (s.pending) vkWaitForFences(c_.dev, 1, &s.fence, VK_TRUE, UINT64_MAX), s.pending = false;
  auto* base = static_cast<uint8_t*>(s.staging.map);
  pk.write_paints(g, reinterpret_cast<uint32_t*>(base + s.off[3]));
}

void Renderer::submit(uint32_t slot, bool debug, uint32_t upload) {
  Slot& s = slots_[slot];
  if (s.pending) vkWaitForFences(c_.dev, 1, &s.fence, VK_TRUE, UINT64_MAX);
  vkResetFences(c_.dev, 1, &s.fence);
  VkCommandBuffer cmd = s.cmd;
  vkResetCommandBuffer(cmd, 0);
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vkBeginCommandBuffer(cmd, &bi);
  vkCmdResetQueryPool(cmd, s.qp, 0, 4);
  // order after every earlier submission's use of the shared state (the queue runs frames in order)
  const VkPipelineStageFlags all = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  barrier(cmd, all, VK_ACCESS_MEMORY_WRITE_BIT, all, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);
  PC pc{s.W, s.H, s.nt4, 0, s.nrows, debug ? 1u : 0u, s.sample_bits, frag_slots_ * 16};
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl_, 0, 1, &s.ds, 0, nullptr);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl_, 0, 1, &s.ds, 0, nullptr);
  vkCmdPushConstants(cmd, pl_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT, 0,
                     sizeof pc, &pc);
  if (init_pending_) {
    const t0::SamplePattern& sp = t0::standard_pattern();
    float pat[128];
    for (int k = 0; k < 64; ++k) {
      pat[k] = sp.x[size_t(k)];
      pat[64 + k] = sp.y[size_t(k)];
    }
    vkCmdUpdateBuffer(cmd, pattern_.buf, 0, sizeof pat, pat);
    vkCmdFillBuffer(cmd, stats_.buf, 0, VK_WHOLE_SIZE, 0);
    barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, all, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, init_);
    uint64_t n = std::max<uint64_t>(uint64_t(W_) * H_, uint64_t(frag_slots_) * 16);
    vkCmdDispatch(cmd, uint32_t((n + 255) / 256), 1, 1);
    barrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, all, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT);
    init_pending_ = false;
  }
  vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s.qp, 0);
  if (upload) {
    for (int k = 0; k < 5; ++k)
      if (s.bytes[k] && ((upload >> k) & 1u)) {
        VkBufferCopy bc{s.off[k], 0, s.bytes[k]};
        vkCmdCopyBuffer(cmd, s.staging.buf, s.in[k].buf, 1, &bc);
      }
    barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
  }
  vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, s.qp, 1);
  VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
  ri.renderArea = {{0, 0}, {s.W, s.H}};
  ri.layerCount = 1;
  vkCmdBeginRendering(cmd, &ri);
  VkViewport v{0, 0, float(s.W), float(s.H), 0, 1};
  VkRect2D sc{{0, 0}, {s.W, s.H}};
  vkCmdSetViewport(cmd, 0, 1, &v);
  vkCmdSetScissor(cmd, 0, 1, &sc);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, row_);
  if (s.nrows) vkCmdDraw(cmd, 6, s.nrows, 0, 0);
  vkCmdEndRendering(cmd);
  vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, s.qp, 2);
  barrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
          VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, finish_);
  vkCmdDispatch(cmd, (s.W * s.H + 255) / 256, 1, 1);
  vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, s.qp, 3);
  if (debug) {
    barrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_TRANSFER_READ_BIT);
    VkBufferCopy bc{0, 0, uint64_t(s.W) * s.H * 36};
    vkCmdCopyBuffer(cmd, dbg_.buf, readback_.buf, 1, &bc);
    barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
  }
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  H1_VK(vkQueueSubmit(c_.queue, 1, &si, s.fence));
  s.pending = true;
}

void Renderer::wait(uint32_t slot) {
  Slot& s = slots_[slot];
  if (s.pending) H1_VK(vkWaitForFences(c_.dev, 1, &s.fence, VK_TRUE, UINT64_MAX));
  s.pending = false;
}

GpuTimes Renderer::times(uint32_t slot) {
  Slot& s = slots_[slot];
  uint64_t ts[4];
  H1_VK(vkGetQueryPoolResults(c_.dev, s.qp, 0, 4, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
  const double p = double(c_.props.limits.timestampPeriod) * 1e-6;
  GpuTimes t;
  t.copy_ms = double(ts[1] - ts[0]) * p;
  t.row_ms = double(ts[2] - ts[1]) * p;
  t.finish_ms = double(ts[3] - ts[2]) * p;
  t.total_ms = double(ts[3] - ts[0]) * p;
  return t;
}

void Renderer::read_debug(std::vector<uint32_t>& dbg) {
  const size_t n = size_t(W_) * H_ * 9;
  dbg.resize(n);
  std::memcpy(dbg.data(), readback_.map, n * 4);
}

void Renderer::read_y5(std::vector<uint32_t>& y5) {
  // a one-off copy through the readback buffer (not on the timed path)
  VkCommandBuffer cmd;
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = c_.pool;
  cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cai.commandBufferCount = 1;
  H1_VK(vkAllocateCommandBuffers(c_.dev, &cai, &cmd));
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  vkBeginCommandBuffer(cmd, &bi);
  barrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
  VkBufferCopy bc{0, 0, uint64_t(W_) * H_ * 16};
  vkCmdCopyBuffer(cmd, out_.buf, readback_.buf, 1, &bc);
  VkBufferCopy bs{0, uint64_t(W_) * H_ * 16, 16};
  vkCmdCopyBuffer(cmd, stats_.buf, readback_.buf, 1, &bs);
  barrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
  vkEndCommandBuffer(cmd);
  VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  si.commandBufferCount = 1;
  si.pCommandBuffers = &cmd;
  H1_VK(vkQueueSubmit(c_.queue, 1, &si, VK_NULL_HANDLE));
  vkQueueWaitIdle(c_.queue);
  vkFreeCommandBuffers(c_.dev, c_.pool, 1, &cmd);
  y5.resize(size_t(W_) * H_ * 4);
  std::memcpy(y5.data(), readback_.map, y5.size() * 4);
}

uint32_t Renderer::read_overflows() {
  uint32_t v;
  std::memcpy(&v, static_cast<uint8_t*>(readback_.map) + uint64_t(W_) * H_ * 16, 4);
  return v;
}

}  // namespace tier0n::h1
