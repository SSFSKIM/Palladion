// Tier 0's GPU resolve (gpu_resolve.h): per slot, one words buffer holding every step's tiles,
// commands, data and wide-tile lists, one paints buffer, one uniform record per step, and Y5's
// two outputs. Two dispatches per step (shaders/tier0/tier0_resolve_common.slang): the single-fragment
// kernel over the simple wide tiles, the fragment kernel over the rest; from tier0_resolve, or from
// tier0_resolve_entity at the first step of a frame that requests the entity buffer.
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

uint16_t to_half(float f) {  // the rule half.slang's f2h, the device's cast, must equal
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
  // Y5's range is [0, 1] for every channel; a value outside it, or not finite, fails the pixel
  // before anything is quantised (nothing clamps it into range).
  auto valid = [](float v) { return v >= 0.f && v <= 1.f; };
  auto code = [](float v) { return int(std::floor(v * 255.f + 0.5f)); };
  MirrorDiff d;
  d.pixels = uint64_t(m.width) * uint64_t(m.height);
  for (uint64_t i = 0; i < d.pixels; ++i) {
    const uint32_t* r = rec + 4 * i;
    bool ok = true;
    for (int k = 0; k < 8; ++k) ok = ok && valid(from_half(uint16_t(r[k / 2] >> (16 * (k % 2)))));
    for (int k = 0; k < 4; ++k) ok = ok && valid(m.rgba[4 * i + size_t(k)]) && valid(m.alpha_at[4 * i + size_t(k)]);
    if (!ok) {
      ++d.invalid;
      continue;
    }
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

struct StepUniforms {  // tier0_resolve_common.slang's Uniforms
  uint32_t tiles_x, wide_w, width, height;
  uint32_t tile_base, cmd_base, data_base, paint_base;
  uint32_t simple_base, simple_n, complex_base, complex_n;
  uint32_t sample_bits, out_base, pad0, pad1;
};
static_assert(sizeof(StepUniforms) == 64);
static_assert(sizeof(Paint) == 48);

}  // namespace

struct GpuResolve::Impl {
  rhi::Device& dev;
  rhi::ShaderModule* module = nullptr;
  rhi::BindGroupLayout* layout = nullptr;  // group 0, which both modules declare from one struct
  rhi::ComputePipeline* simple = nullptr;
  rhi::ComputePipeline* complex = nullptr;
  // tier0_resolve_entity's entry points, over group 0 and group 1 (the entity buffer): only a pass that
  // writes the entity buffer declares it (a declared write a pass does not perform is not allowed), and
  // only that module's code declares it (Slang's Metal output gives every entry point every block of
  // its module).
  rhi::ShaderModule* entity_module = nullptr;
  rhi::BindGroupLayout* entity_layout = nullptr;
  rhi::ComputePipeline* simple_entity = nullptr;
  rhi::ComputePipeline* complex_entity = nullptr;

  struct Slot {
    rhi::Buffer *words = nullptr, *paints = nullptr, *uniforms = nullptr, *overlay = nullptr, *entity = nullptr;
    std::vector<rhi::BindGroup*> groups;  // per step, over the buffers above
    rhi::BindGroup* entity_group = nullptr;  // over `entity`
    std::vector<uint32_t> last;
    std::vector<uint32_t> words_host;
    std::vector<Paint> paints_host;
    std::vector<uint8_t> uniforms_host;
  };
  std::vector<Slot> slots;

  uint64_t limit;  // bytes one storage binding may hold

  bool sparse;
  Impl(rhi::Device& d, uint32_t n, uint64_t cap, bool tiles) : dev(d), slots(n), sparse(tiles) {
    limit = std::min(dev.caps().maxStorageBufferBindingSize, cap ? cap : UINT64_MAX);
    try {
      create();
    } catch (...) {  // the destructor does not run for a constructor that throws
      destroy_all();
      throw;
    }
  }

  void create() {
    const rhi::ShaderSource& src = sparse ? shaders::tiles() : shaders::tier0_resolve();
    const rhi::ShaderSource& esrc = sparse ? shaders::tiles_entity() : shaders::tier0_resolve_entity();
    module = rhi::createShaderModule(dev, src);
    entity_module = rhi::createShaderModule(dev, esrc);
    layout = rhi::createBindGroupLayout(dev, src, 0);
    entity_layout = rhi::createBindGroupLayout(dev, esrc, 1);
    if (!module || !entity_module || !layout || !entity_layout)
      throw std::runtime_error("tier0: the device refused the resolve modules");
    rhi::BindGroupLayout* layouts[] = {layout};
    rhi::BindGroupLayout* both[] = {layout, entity_layout};
    simple = dev.createComputePipeline({{module, "resolve_simple"}, layouts, "tier0.resolve_simple"});
    complex = dev.createComputePipeline({{module, "resolve_complex"}, layouts, "tier0.resolve_complex"});
    simple_entity =
        dev.createComputePipeline({{entity_module, "resolve_simple_entity"}, both, "tier0.resolve_simple_entity"});
    complex_entity =
        dev.createComputePipeline({{entity_module, "resolve_complex_entity"}, both, "tier0.resolve_complex_entity"});
    if (!simple || !complex || !simple_entity || !complex_entity)
      throw std::runtime_error("tier0: the device refused the resolve pipelines");
  }

  ~Impl() { destroy_all(); }

  void destroy_all() {
    for (Slot& s : slots) release(s, true);
    if (simple) dev.destroy(simple);
    if (complex) dev.destroy(complex);
    if (simple_entity) dev.destroy(simple_entity);
    if (complex_entity) dev.destroy(complex_entity);
    if (layout) dev.destroy(layout);
    if (entity_layout) dev.destroy(entity_layout);
    if (module) dev.destroy(module);
    if (entity_module) dev.destroy(entity_module);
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
    size = std::max<uint64_t>(size, std::min<uint64_t>(256, cap));  // a small minimum, never past the cap
    if (b && b->desc.size >= size) return;
    if (b) dev.destroy(b);
    uint64_t grown = std::max(size, std::min(std::bit_ceil(size), cap));
    b = dev.createBuffer({grown, usage, label});
    if (!b) throw std::runtime_error(std::string("tier0: cannot allocate ") + label);
    drop_groups(s);
  }

  // Every refusal of a frame, thrown as record throws it; records nothing. False when no step draws.
  bool check(std::span<const StripBuffer* const> steps, bool entity) const {
    if (steps.empty()) throw std::invalid_argument("tier0: no overlay steps");
    const StripBuffer& s0 = *steps[0];
    const uint32_t W = uint32_t(s0.width), H = uint32_t(s0.height), n = uint32_t(steps.size());
    for (const StripBuffer* sb : steps)
      if (uint32_t(sb->width) != W || uint32_t(sb->height) != H)
        throw std::invalid_argument("tier0: overlay steps of different frame sizes");
    const std::span<const SamplePosition> standard = standard_4x();
    for (const StripBuffer* sb : steps)
      if (!std::ranges::equal(sb->positions, standard))
        throw std::invalid_argument("tier0: strips built for sample positions other than the standard 4x order (Y5's b_i)");
    bool drawn = false;
    for (const StripBuffer* sb : steps) drawn |= !sb->commands.empty();
    if (!drawn) return false;
    const uint64_t overlay_bytes = uint64_t(n) * W * H * kY5RecordBytes, entity_bytes = uint64_t(W) * H * 4;
    // Record indices are uint32 in the shader: at most 2^32 records whatever the device binds.
    const uint64_t overlay_limit = std::min(limit, uint64_t(kY5RecordBytes) << 32);
    if (overlay_bytes > overlay_limit) throw Y5TooLarge("overlay", overlay_bytes, overlay_limit);
    if (entity && entity_bytes > limit) throw Y5TooLarge("entity", entity_bytes, limit);
    // The words and paints record packs, counted in its order.
    uint64_t words = 0, paints = 0;
    for (const StripBuffer* sb : steps) {
      for (const std::vector<uint32_t>* v : {&sb->tiles, &sb->commands, &sb->data, &sb->simple, &sb->complex}) {
        if (words + v->size() > UINT32_MAX) throw std::length_error("tier0: a frame's strips exceed 2^32 words");
        words += v->size();
      }
      paints += sb->paints.size();
    }
    const uint64_t words_bytes = words * 4, paints_bytes = paints * sizeof(Paint);
    if (words_bytes > limit) throw Y5TooLarge("strip words", words_bytes, limit);
    if (paints_bytes > limit) throw Y5TooLarge("paints", paints_bytes, limit);
    return true;
  }

  GpuOutput record(rhi::CommandEncoder& enc, uint32_t slot, std::span<const StripBuffer* const> steps, bool entity) {
    if (slot >= slots.size()) throw std::invalid_argument("tier0: slot out of range");
    // Every refusal of the frame is check's: add a new limit there. Nothing below throws but the
    // device itself (a buffer it does not allocate).
    const uint32_t W = steps.empty() ? 0 : uint32_t(steps[0]->width), H = steps.empty() ? 0 : uint32_t(steps[0]->height);
    if (!check(steps, entity)) return {nullptr, nullptr, W, H, 0};  // an empty overlay: no buffer (Y5)
    const uint32_t n = uint32_t(steps.size());
    // Keep a tile if ANY step has a command there. Even empty steps write it (transparent).
    std::vector<uint32_t> bases, header;
    uint32_t stride = W*H;
    if (sparse) {
      const size_t tiles = steps.front()->tiles.size()/4;
      stride = 0;
      header.resize(tiles*4);
      bases.resize(tiles);
      for (auto* step:steps) {
        if (step->wide_w!=64 || step->tiles.size()!=tiles*4) throw std::logic_error("tile dimensions");
        for (size_t i=0;i<tiles;i++) bases[i] |= step->tiles[i*4+1];
      }
      for (size_t i=0;i<tiles;i++) if(bases[i]) {
        header[4*(stride/256)+2]=uint32_t(i);
        header[4*i]=bases[i]=uint32_t(tiles)+stride;
        stride+=256;
      }
    }
    const uint64_t overlay_bytes = (uint64_t(n)*stride+bases.size())*kY5RecordBytes, entity_bytes = uint64_t(W)*H*4;
    if (overlay_bytes > limit) throw std::runtime_error("oversized overlay");
    Slot& S = slots[slot];

    // Pack every step into the words and paints of the slot.
    S.words_host.clear();
    S.paints_host.clear();
    S.uniforms_host.assign(size_t(kUniformStride) * n, 0);
    auto append = [&](const std::vector<uint32_t>& v) {
      uint64_t base = S.words_host.size();
      S.words_host.insert(S.words_host.end(), v.begin(), v.end());
      return uint32_t(base);
    };
    if (sparse) {
      append(bases);
      if(S.last.size()==bases.size()) for(size_t i=0;i<bases.size();i++) header[4*i+1]=S.last[i];
      S.last=bases;
    }
    std::vector<StepUniforms> counts(n);
    for (uint32_t i = 0; i < n; ++i) {
      const StripBuffer& sb = *steps[i];
      StepUniforms& u=counts[i];
      u.tiles_x = uint32_t(sb.tiles_x);
      u.wide_w = uint32_t(sb.wide_w);
      u.width = W;
      u.height = H;
      u.tile_base = append(sb.tiles);
      u.cmd_base = append(sb.commands);
      u.data_base = append(sb.data);
      if (sparse) {
        auto compact = [&](const auto& list,uint32_t& base,uint32_t& count) {
          base = uint32_t(S.words_host.size());
          for(auto id:list) if(bases[id]) S.words_host.push_back(id);
          count=uint32_t(S.words_host.size())-base;
        };
        compact(sb.simple,u.simple_base,u.simple_n);
        compact(sb.complex,u.complex_base,u.complex_n);
      } else {
      u.simple_base = append(sb.simple);
      u.simple_n = uint32_t(sb.simple.size());
      u.complex_base = append(sb.complex);
      u.complex_n = uint32_t(sb.complex.size());
      }
      u.paint_base = uint32_t(S.paints_host.size());
      S.paints_host.insert(S.paints_host.end(), sb.paints.begin(), sb.paints.end());
      u.sample_bits = sb.sample_bits;
      u.out_base = i * stride;
      std::memcpy(&S.uniforms_host[size_t(kUniformStride) * i], &u, sizeof u);
    }
    const uint64_t words_bytes = S.words_host.size() * 4, paints_bytes = S.paints_host.size() * sizeof(Paint);

    using namespace rhi;
    ensure(S, S.words, words_bytes, limit, kBufStorage | kBufCopyDst, "tier0.words");
    ensure(S, S.paints, paints_bytes, limit, kBufStorage | kBufCopyDst, "tier0.paints");
    ensure(S, S.uniforms, S.uniforms_host.size(), UINT64_MAX, kBufUniform | kBufCopyDst, "tier0.uniforms");
    ensure(S, S.overlay, overlay_bytes, limit, kBufStorage | kBufCopySrc | (sparse ? kBufCopyDst : 0u), "tier0.overlay");
    if (sparse) dev.writeBuffer(S.overlay,0,header.data(),header.size()*4);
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
    // Race-free in this pass (rhi.h, raceFreeBuffers): each dispatch writes the overlay records and entity words of
    // its own wide tiles' pixels and reads neither buffer. A step's wide tiles are split between its simple and
    // complex lists by one bit (strips.cpp), so no tile is in both; step i writes records from i*W*H (out_base) to
    // (i+1)*W*H, so steps never meet; only step 0's dispatches write the entity buffer.
    Buffer* const race_free[] = {S.overlay, S.entity};
    ComputePassDesc cd{declared, "tier0.resolve"};
    cd.raceFreeBuffers = std::span<Buffer* const>(race_free, entity ? 2 : 1);
    ComputePass* pass = enc.beginComputePass(cd);
    if (!pass) throw std::runtime_error("tier0: the device refused the resolve pass");
    for (uint32_t i = 0; i < n; ++i) {
      const StripBuffer& sb = *steps[i];
      const bool ent = entity && i == 0;
      const uint32_t tpg = kGroupThreads / (uint32_t(sb.wide_w) * kTileRows);  // wide tiles per group
      for (auto [pipe, count] : {std::pair{ent ? simple_entity : simple, counts[i].simple_n},
                                 std::pair{ent ? complex_entity : complex, counts[i].complex_n}}) {
        if (!count) continue;
        uint32_t groups = uint32_t((count + tpg - 1) / tpg);
        pass->setPipeline(pipe);
        pass->setBindGroup(0, S.groups[i]);
        if (ent) pass->setBindGroup(1, S.entity_group);
        pass->dispatch(std::min(groups, 65535u), (groups + 65534u) / 65535u, 1);
      }
    }
    pass->end();
    return {S.overlay, entity ? S.entity : nullptr, W, H, n, stride};
  }
};

Y5TooLarge::Y5TooLarge(const char* b, uint64_t n, uint64_t l)
    : std::length_error(std::string("tier0: the ") + b + " needs " + std::to_string(n) +
                        " bytes as one buffer; the device binds at most " + std::to_string(l)),
      buffer(b),
      needed(n),
      limit(l) {}

GpuResolve::GpuResolve(rhi::Device& device, uint32_t slots, uint64_t binding_limit, bool sparse) {
  if (slots == 0) throw std::invalid_argument("tier0: at least one slot");
  impl_ = std::make_unique<Impl>(device, slots, binding_limit, sparse);
}
GpuResolve::~GpuResolve() = default;

void GpuResolve::check(std::span<const StripBuffer* const> steps, bool entity) const { impl_->check(steps, entity); }

GpuOutput GpuResolve::record(rhi::CommandEncoder& enc, uint32_t slot, std::span<const StripBuffer* const> steps,
                             bool entity) {
  return impl_->record(enc, slot, steps, entity);
}

uint32_t GpuResolve::slots() const { return uint32_t(impl_->slots.size()); }

}  // namespace palladion::render::tier0
