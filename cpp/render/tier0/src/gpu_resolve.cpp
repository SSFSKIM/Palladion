// Tier 0's GPU resolve (gpu_resolve.h): per slot, one words buffer holding every step's tiles,
// commands, data and wide-tile lists, one paints buffer, one uniform record per step, and Y5's
// two outputs. Two dispatches per step (shaders/tier0/tier0_resolve.slang): the single-fragment
// kernel over the simple wide tiles, the fragment kernel over the rest.
#include "palladion/render/tier0/gpu_resolve.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/render/tier0/resolve.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_tier0_shaders.h"

namespace palladion::render::tier0 {

uint16_t to_half(float f) {  // half.slang's f2h, on the CPU
  uint32_t x = std::bit_cast<uint32_t>(f);
  uint32_t sign = (x >> 16) & 0x8000u;
  int e = int((x >> 23) & 0xFFu) - 112;
  uint32_t m = x & 0x7FFFFFu;
  if (e >= 31) return uint16_t(sign | 0x7C00u);
  if (e <= 0) {
    if (e < -10) return uint16_t(sign);
    m |= 0x800000u;
    uint32_t shift = uint32_t(14 - e);
    uint32_t h = m >> shift, rem = m & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
    if (rem > halfway || (rem == halfway && (h & 1u) != 0u)) h++;
    return uint16_t(sign | h);
  }
  uint32_t h = (uint32_t(e) << 10) | (m >> 13);
  uint32_t rem = m & 0x1FFFu;
  if (rem > 0x1000u || (rem == 0x1000u && (h & 1u) != 0u)) h++;
  return uint16_t(sign | h);
}

float from_half(uint16_t h) {
  uint32_t sign = uint32_t(h & 0x8000u) << 16, e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
  if (e == 0) {
    float v = float(m) * 5.9604644775390625e-8f;
    return sign ? -v : v;
  }
  if (e == 31) return std::bit_cast<float>(sign | 0x7F800000u | (m << 13));
  return std::bit_cast<float>(sign | ((e + 112u) << 23) | (m << 13));
}

MirrorDiff compare_with_mirror(const Overlay& m, const uint32_t* rec, const uint32_t* entity) {
  auto code = [](float v) { return int(std::floor(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f)); };
  MirrorDiff d;
  d.pixels = uint64_t(m.width) * uint64_t(m.height);
  for (uint64_t i = 0; i < d.pixels; ++i) {
    const uint32_t* r = rec + 4 * i;
    int worst = 0;
    for (int k = 0; k < 4; ++k) {
      float g = from_half(uint16_t(r[k / 2] >> (16 * (k % 2))));
      worst = std::max(worst, std::abs(code(g) - code(m.rgba[4 * i + size_t(k)])));
    }
    d.max_code = std::max(d.max_code, worst);
    d.over_one_code += worst > 1;
    bool bs = false;
    for (int k = 0; k < 4; ++k)
      bs |= uint16_t(r[2 + k / 2] >> (16 * (k % 2))) != to_half(m.alpha_at[4 * i + size_t(k)]);
    d.bs_mismatch += bs;
    if (entity) d.entity_mismatch += entity[i] != m.entity[i];
  }
  return d;
}

namespace {

constexpr uint64_t kUniformStride = 256;  // a multiple of every device's uniform offset alignment
constexpr uint32_t kGroupThreads = 256;

struct StepUniforms {  // tier0_resolve.slang's Uniforms
  uint32_t tiles_x, wide_w, width, height;
  uint32_t tile_base, cmd_base, data_base, paint_base;
  uint32_t simple_base, simple_n, complex_base, complex_n;
  uint32_t sample_bits, out_base, pad0, pad1;
};
static_assert(sizeof(StepUniforms) == 64);
static_assert(sizeof(Paint) == 32);

}  // namespace

struct GpuResolve::Impl {
  rhi::Device& dev;
  rhi::ShaderModule* module = nullptr;
  rhi::BindGroupLayout* layout = nullptr;
  rhi::ComputePipeline* simple = nullptr;
  rhi::ComputePipeline* complex = nullptr;
  // The `_entity` entry points, over group 0 and group 1 (the entity buffer): only a pass that writes
  // the entity buffer declares it (a declared write a pass does not perform is not allowed).
  rhi::BindGroupLayout* entity_layout = nullptr;
  rhi::ComputePipeline* simple_entity = nullptr;
  rhi::ComputePipeline* complex_entity = nullptr;

  struct Slot {
    rhi::Buffer *words = nullptr, *paints = nullptr, *uniforms = nullptr, *overlay = nullptr, *entity = nullptr;
    std::vector<rhi::BindGroup*> groups;  // per step, over the buffers above
    rhi::BindGroup* entity_group = nullptr;  // over `entity`
    std::vector<uint32_t> words_host;
    std::vector<Paint> paints_host;
    std::vector<uint8_t> uniforms_host;
  };
  std::vector<Slot> slots;

  explicit Impl(rhi::Device& d, uint32_t n) : dev(d), slots(n) {
    const rhi::ShaderSource& src = shaders::tier0_resolve();
    module = rhi::createShaderModule(dev, src);
    layout = rhi::createBindGroupLayout(dev, src, 0);
    entity_layout = rhi::createBindGroupLayout(dev, src, 1);
    if (!module || !layout || !entity_layout) throw std::runtime_error("tier0: the device refused the resolve module");
    rhi::BindGroupLayout* layouts[] = {layout};
    rhi::BindGroupLayout* both[] = {layout, entity_layout};
    simple = dev.createComputePipeline({{module, "resolve_simple"}, layouts, "tier0.resolve_simple"});
    complex = dev.createComputePipeline({{module, "resolve_complex"}, layouts, "tier0.resolve_complex"});
    simple_entity = dev.createComputePipeline({{module, "resolve_simple_entity"}, both, "tier0.resolve_simple_entity"});
    complex_entity = dev.createComputePipeline({{module, "resolve_complex_entity"}, both, "tier0.resolve_complex_entity"});
    if (!simple || !complex || !simple_entity || !complex_entity)
      throw std::runtime_error("tier0: the device refused the resolve pipelines");
  }

  ~Impl() {
    for (Slot& s : slots) release(s, true);
    if (simple) dev.destroy(simple);
    if (complex) dev.destroy(complex);
    if (simple_entity) dev.destroy(simple_entity);
    if (complex_entity) dev.destroy(complex_entity);
    if (layout) dev.destroy(layout);
    if (entity_layout) dev.destroy(entity_layout);
    if (module) dev.destroy(module);
  }

  void drop_groups(Slot& s) {
    for (rhi::BindGroup* g : s.groups) dev.destroy(g);
    s.groups.clear();
    if (s.entity_group) dev.destroy(s.entity_group);
    s.entity_group = nullptr;
  }

  void release(Slot& s, bool all) {
    drop_groups(s);
    if (!all) return;
    for (rhi::Buffer* b : {s.words, s.paints, s.uniforms, s.overlay, s.entity})
      if (b) dev.destroy(b);
  }

  // `b` holds at least `size` bytes; a buffer that grows is replaced (its groups with it). It grows
  // to a power of two, capped at `cap` (the binding limit; size <= cap), and is kept for the slot.
  void ensure(Slot& s, rhi::Buffer*& b, uint64_t size, uint64_t cap, uint32_t usage, const char* label) {
    size = std::max<uint64_t>(size, 256);
    if (b && b->desc.size >= size) return;
    if (b) dev.destroy(b);
    uint64_t grown = std::max(size, std::min(std::bit_ceil(size), cap));
    b = dev.createBuffer({grown, usage, label});
    if (!b) throw std::runtime_error(std::string("tier0: cannot allocate ") + label);
    drop_groups(s);
  }

  GpuOutput record(rhi::CommandEncoder& enc, uint32_t slot, std::span<const StripBuffer* const> steps, bool entity) {
    if (slot >= slots.size()) throw std::invalid_argument("tier0: slot out of range");
    if (steps.empty()) throw std::invalid_argument("tier0: no overlay steps");
    const StripBuffer& s0 = *steps[0];
    const uint32_t W = uint32_t(s0.width), H = uint32_t(s0.height), n = uint32_t(steps.size());
    for (const StripBuffer* sb : steps)
      if (uint32_t(sb->width) != W || uint32_t(sb->height) != H)
        throw std::invalid_argument("tier0: overlay steps of different frame sizes");
    bool visible = false;
    for (const StripBuffer* sb : steps) visible |= !sb->paints.empty();
    if (!visible) return {nullptr, nullptr, W, H, 0};  // an empty overlay: no buffer (Y5)
    Slot& S = slots[slot];

    // Pack every step into the words and paints of the slot.
    S.words_host.clear();
    S.paints_host.clear();
    S.uniforms_host.assign(size_t(kUniformStride) * n, 0);
    const uint64_t limit = dev.caps().maxStorageBufferBindingSize;
    auto append = [&](const std::vector<uint32_t>& v) {
      uint64_t base = S.words_host.size();
      if (base + v.size() > UINT32_MAX) throw std::length_error("tier0: a frame's strips exceed 2^32 words");
      S.words_host.insert(S.words_host.end(), v.begin(), v.end());
      return uint32_t(base);
    };
    for (uint32_t i = 0; i < n; ++i) {
      const StripBuffer& sb = *steps[i];
      StepUniforms u{};
      u.tiles_x = uint32_t(sb.tiles_x);
      u.wide_w = uint32_t(sb.wide_w);
      u.width = W;
      u.height = H;
      u.tile_base = append(sb.tiles);
      u.cmd_base = append(sb.commands);
      u.data_base = append(sb.data);
      u.simple_base = append(sb.simple);
      u.simple_n = uint32_t(sb.simple.size());
      u.complex_base = append(sb.complex);
      u.complex_n = uint32_t(sb.complex.size());
      u.paint_base = uint32_t(S.paints_host.size());
      S.paints_host.insert(S.paints_host.end(), sb.paints.begin(), sb.paints.end());
      u.sample_bits = sb.sample_bits;
      u.out_base = i * W * H;
      std::memcpy(&S.uniforms_host[size_t(kUniformStride) * i], &u, sizeof u);
    }
    const uint64_t words_bytes = S.words_host.size() * 4, paints_bytes = S.paints_host.size() * sizeof(Paint);
    const uint64_t overlay_bytes = uint64_t(n) * W * H * kY5RecordBytes, entity_bytes = uint64_t(W) * H * 4;
    if (words_bytes > limit || paints_bytes > limit || overlay_bytes > limit)
      throw std::length_error("tier0: the frame exceeds the device's storage binding size");

    using namespace rhi;
    ensure(S, S.words, words_bytes, limit, kBufStorage | kBufCopyDst, "tier0.words");
    ensure(S, S.paints, paints_bytes, limit, kBufStorage | kBufCopyDst, "tier0.paints");
    ensure(S, S.uniforms, S.uniforms_host.size(), UINT64_MAX, kBufUniform | kBufCopyDst, "tier0.uniforms");
    ensure(S, S.overlay, overlay_bytes, limit, kBufStorage | kBufCopySrc, "tier0.overlay");
    if (entity) ensure(S, S.entity, entity_bytes, limit, kBufStorage | kBufCopySrc, "tier0.entity");
    dev.writeBuffer(S.words, 0, S.words_host.data(), words_bytes);
    if (paints_bytes) dev.writeBuffer(S.paints, 0, S.paints_host.data(), paints_bytes);
    dev.writeBuffer(S.uniforms, 0, S.uniforms_host.data(), S.uniforms_host.size());

    while (S.groups.size() < n) {
      uint64_t off = kUniformStride * S.groups.size();
      BindGroupEntry e[4] = {{0, S.uniforms, off, sizeof(StepUniforms)}, {1, S.words}, {2, S.paints}, {3, S.overlay}};
      BindGroup* g = dev.createBindGroup({layout, e, "tier0.resolve"});
      if (!g) throw std::runtime_error("tier0: cannot create the resolve's bind group");
      S.groups.push_back(g);
    }
    if (entity && !S.entity_group) {
      BindGroupEntry e[1] = {{0, S.entity}};
      S.entity_group = dev.createBindGroup({entity_layout, e, "tier0.entity"});
      if (!S.entity_group) throw std::runtime_error("tier0: cannot create the entity's bind group");
    }

    // The pass declares the entity group only when it writes the entity buffer (step 0's dispatches);
    // every wide tile is in one of the two lists, so a declared resource is always written.
    std::vector<BindGroup*> declared(S.groups.begin(), S.groups.begin() + n);
    if (entity) declared.push_back(S.entity_group);
    ComputePass* pass = enc.beginComputePass({declared, "tier0.resolve"});
    for (uint32_t i = 0; i < n; ++i) {
      const StripBuffer& sb = *steps[i];
      const bool ent = entity && i == 0;
      const uint32_t tpg = kGroupThreads / (uint32_t(sb.wide_w) * kTileRows);  // wide tiles per group
      for (auto [pipe, count] : {std::pair{ent ? simple_entity : simple, sb.simple.size()},
                                 std::pair{ent ? complex_entity : complex, sb.complex.size()}}) {
        if (!count) continue;
        uint32_t groups = uint32_t((count + tpg - 1) / tpg);
        pass->setPipeline(pipe);
        pass->setBindGroup(0, S.groups[i]);
        if (ent) pass->setBindGroup(1, S.entity_group);
        pass->dispatch(std::min(groups, 65535u), (groups + 65534u) / 65535u, 1);
      }
    }
    pass->end();
    return {S.overlay, entity ? S.entity : nullptr, W, H, n};
  }
};

GpuResolve::GpuResolve(rhi::Device& device, uint32_t slots) {
  if (slots == 0) throw std::invalid_argument("tier0: at least one slot");
  impl_ = std::make_unique<Impl>(device, slots);
}
GpuResolve::~GpuResolve() = default;

GpuOutput GpuResolve::record(rhi::CommandEncoder& enc, uint32_t slot, std::span<const StripBuffer* const> steps,
                             bool entity) {
  return impl_->record(enc, slot, steps, entity);
}

uint32_t GpuResolve::slots() const { return uint32_t(impl_->slots.size()); }

}  // namespace palladion::render::tier0
