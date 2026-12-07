// Tier 1's shared path (tier1.h): CPU preparation of a frame's draws, the passes of one step through
// the RHI, and the pools that grow when a frame asks for more than they hold.
#include "palladion/render/tier1/tier1.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>

#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_tier1_shaders.h"

namespace palladion::render::tier1 {

namespace S = palladion::schema;
using namespace palladion::rhi;

// abuf_px_cs needs 32-wide subgroups (its resolve, tier1_resolve.slang). That is not expressed as a
// variant capability: every Phase 1 device (Apple GPUs, the L4) has them, and Tier1Pass refuses a
// device without them when it is made.
void registerTier1Variants(VariantRegistry& r) {
  r.add({std::string(kTransparencyPass), std::string(kAbufPxCs), kBackendVulkan | kBackendMetal});
  r.prefer(kTransparencyPass, S::Backend::Vulkan, {kAbufPxCs});
  r.prefer(kTransparencyPass, S::Backend::Metal, {kAbufPxCs});
}

namespace {

std::string join_messages(const ir::Diagnostics& d) {
  std::string m;
  for (const ir::Diagnostic& x : d.items()) {
    if (!m.empty()) m += "; ";
    m += std::string(x.code->code) + ": " + x.message;
  }
  return m;
}

[[noreturn]] void refuse(const ir::DiagnosticCode& code, std::string message) {
  ir::Diagnostics d;
  d.add(code, std::move(message));
  throw Refused(std::move(d));
}

// ---- matrices (double, column-major: m[c * 4 + r]) ------------------------------------------

struct M4 {
  std::array<double, 16> m{};
  double& at(int r, int c) { return m[size_t(c * 4 + r)]; }
  double at(int r, int c) const { return m[size_t(c * 4 + r)]; }
};

M4 of(const S::Mat4f& f) {
  M4 a;
  for (int i = 0; i < 16; ++i) a.m[size_t(i)] = double(f.m()->Get(i));
  return a;
}

M4 mul(const M4& a, const M4& b) {
  M4 c;
  for (int r = 0; r < 4; ++r)
    for (int k = 0; k < 4; ++k) {
      double s = 0;
      for (int j = 0; j < 4; ++j) s += a.at(r, j) * b.at(j, k);
      c.at(r, k) = s;
    }
  return c;
}

// The inverse by cofactors; a singular matrix gives its adjugate (scale lost, direction kept).
M4 inverse(const M4& a) {
  const auto& m = a.m;
  M4 r;
  auto& inv = r.m;
  inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
  inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
  inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
  inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
  inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
  inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
  inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
  inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
  inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
  inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
  inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
  inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
  inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
  inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
  inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
  inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
  const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
  if (det != 0)
    for (double& v : inv) v /= det;
  return r;
}

double det3(const M4& a) {
  return a.at(0, 0) * (a.at(1, 1) * a.at(2, 2) - a.at(1, 2) * a.at(2, 1)) - a.at(0, 1) * (a.at(1, 0) * a.at(2, 2) - a.at(1, 2) * a.at(2, 0)) +
         a.at(0, 2) * (a.at(1, 0) * a.at(2, 1) - a.at(1, 1) * a.at(2, 0));
}

// Clip from camera with reversed Z (rhi.h: clip z in [0, 1]; here 1 at near, 0 at far).
M4 projection(const S::CameraStep& c, double aspect) {
  M4 p;
  const double n = c.near(), f = c.far();
  if (c.projection() == S::Projection::Perspective) {
    const double t = 1.0 / std::tan(double(c.vertical_fov()) / 2.0);
    p.at(0, 0) = t / aspect;
    p.at(1, 1) = t;
    p.at(2, 2) = n / (f - n);
    p.at(2, 3) = n * f / (f - n);
    p.at(3, 2) = -1;
  } else {
    const double h = c.ortho_height();
    p.at(0, 0) = 2.0 / (h * aspect);
    p.at(1, 1) = 2.0 / h;
    p.at(2, 2) = 1.0 / (f - n);
    p.at(2, 3) = f / (f - n);
    p.at(3, 3) = 1;
  }
  return p;
}

// ---- GPU records (match shaders/tier1/tier1_scene.slang) ----------------------------------------

constexpr uint32_t kMaxLights = 8;
constexpr uint32_t kFlagTranslucent = 1, kFlagDisplay = 2;
constexpr uint64_t kNodeBytes = 32, kStoreBytesPerPixel = 64;
constexpr uint64_t kUniformStride = 512;

struct StepUniforms {
  float camPos[4];
  float camBack[4];
  float env[4];
  float lightDir[kMaxLights][4];
  float lightE[kMaxLights][4];
  float background[4];
  uint32_t size[4];
  uint32_t band[4];
};
static_assert(sizeof(StepUniforms) == 352 && sizeof(StepUniforms) <= kUniformStride);

struct DrawRecord {
  float mvp[16];
  float model[16];
  float normal[12];
  float base[4];
  float emission[4];
  float params[4];
  uint32_t meta[4];
};
static_assert(sizeof(DrawRecord) == 240);

void put(float* dst, const M4& a) {
  for (int i = 0; i < 16; ++i) dst[i] = float(a.m[size_t(i)]);
}

uint64_t round_up(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

uint64_t pow2_at_least(uint64_t v) { return std::bit_ceil(std::max<uint64_t>(v, 1)); }

// The value a half keeps of v (half16.slang's f2h then h2f, nearest even).
float round_half(float f) {
  const uint32_t x = std::bit_cast<uint32_t>(std::min(std::fabs(f), 65504.0f)) | (std::bit_cast<uint32_t>(f) & 0x80000000u);
  const uint32_t sign = (x >> 16) & 0x8000u;
  const int e = int((x >> 23) & 0xFFu) - 112;
  uint32_t m = x & 0x7FFFFFu, h;
  if (e <= 0) {
    if (e < -10) {
      h = sign;
    } else {
      m |= 0x800000u;
      const uint32_t shift = uint32_t(14 - e);
      h = m >> shift;
      const uint32_t rem = m & ((1u << shift) - 1u), halfway = 1u << (shift - 1u);
      if (rem > halfway || (rem == halfway && (h & 1u))) h++;
      h |= sign;
    }
  } else {
    h = (uint32_t(e) << 10) | (m >> 13);
    const uint32_t rem = m & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (h & 1u))) h++;
    h |= sign;
  }
  const uint32_t s = uint32_t(h & 0x8000u) << 16, he = (h >> 10) & 0x1Fu, hm = h & 0x3FFu;
  if (he == 0) {
    const float v = float(hm) * 5.9604644775390625e-8f;
    return s ? -v : v;
  }
  return std::bit_cast<float>(s | ((he + 112u) << 23) | (hm << 13));
}

double srgb_decode(double e) {
  if (e < 0) return -srgb_decode(-e);
  return e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4);
}

// A cached mesh, shared by the cache and every Prepared that draws it (a pin): its buffers go when
// the last holder lets go (released by the device once the submissions that read them completed).
struct Mesh {
  Device& dev;
  Buffer* vertices = nullptr;  // position, normal: 24 bytes a vertex
  Buffer* indices = nullptr;   // uint32
  uint32_t index_count = 0;
  uint64_t bytes = 0;
  uint64_t last_used = 0;
  explicit Mesh(Device& d) : dev(d) {}
  Mesh(const Mesh&) = delete;
  Mesh& operator=(const Mesh&) = delete;
  ~Mesh() {
    if (vertices) dev.destroy(vertices);
    if (indices) dev.destroy(indices);
  }
};

}  // namespace

Refused::Refused(ir::Diagnostics d) : diagnostics(std::move(d)), message(join_messages(diagnostics)) {}

struct Prepared {
  uint32_t draw_count = 0, steps3d = 1;
  std::vector<StepUniforms> steps;          // per 3D step, band fields filled at begin
  std::vector<DrawRecord> records;          // step-major: steps3d x draw_count
  std::vector<uint32_t> entities;           // per draw
  std::vector<std::shared_ptr<const Mesh>> meshes;  // per draw; pins them in the cache
  std::vector<CullMode> cull;               // step-major: steps3d x draw_count (a model's winding may change per step)
  std::vector<uint32_t> opaque, translucent;  // draw indices, in draw order
  std::vector<Buffer*> vertex_buffers, index_buffers;  // every mesh used, once
};

void PreparedDeleter::operator()(Prepared* p) const { delete p; }

bool Tier1Pass::has_content(const S::FrameSnapshot& s) {
  const S::Tier1Section* t = s.tier1();
  return t && ((t->draws() && t->draws()->size() > 0) || (t->cards() && t->cards()->size() > 0));
}

bool Tier1Pass::reads_view_transform(const S::FrameSnapshot& s) {
  const S::Tier1Section* t = s.tier1();
  if (t && t->draws())
    for (const S::Tier1Draw* d : *t->draws())
      if (d->domain() == S::RadiometricDomain::SceneReferred) return true;
  if (t && t->cards())
    for (const S::InWorldCard* c : *t->cards())
      if (c->domain() == S::RadiometricDomain::SceneReferred && c->draws() && c->draws()->size() > 0) return true;
  return false;
}

std::uint32_t Tier1Pass::steps_3d(const Prepared& p) { return p.steps3d; }

std::array<float, 3> Tier1Pass::background_linear(const S::ViewSection& v) {
  const S::Vec3f& b = *v.background();
  return {round_half(float(srgb_decode(double(b.x())))), round_half(float(srgb_decode(double(b.y())))),
          round_half(float(srgb_decode(double(b.z()))))};
}

struct Tier1Pass::Impl {
  Device& dev;
  uint32_t width, height, slots;
  uint64_t limit;
  bool metal;

  // One module per pass (shaders/tier1/tier1_scene.slang says why), each with the scene as group 0.
  ShaderModule *opaque_module = nullptr, *build_module = nullptr, *resolve_module = nullptr;
  BindGroupLayout* opaque_layouts[1] = {};
  BindGroupLayout* build_layouts[2] = {};
  BindGroupLayout* resolve_layouts[2] = {};
  RenderPipeline* opaque[3] = {};  // by CullMode
  RenderPipeline* build[3] = {};
  ComputePipeline* resolve = nullptr;

  Texture *opaque_color = nullptr, *opaque_draw = nullptr, *depth = nullptr;
  Buffer *heads = nullptr, *build_counter = nullptr, *resolve_counters = nullptr, *nodes = nullptr, *store = nullptr;
  Resolved3D y10;
  uint64_t node_cap = 0, store_cap = 0;
  uint32_t bands = 1;

  std::map<ir::Hash, std::shared_ptr<Mesh>> meshes;
  uint64_t mesh_bytes = 0, mesh_budget = 0, frame_counter = 0;

  struct Readback {
    enum Kind : uint8_t { Nodes, Unresolved, Layers, Cut };
    std::vector<Kind> words;
  };
  struct Slot {
    Buffer* uniforms = nullptr;
    Buffer* draws = nullptr;
    Buffer* entities = nullptr;
    Buffer* readback = nullptr;
    uint64_t draws_step_bytes = 0;
    uint32_t bands = 1;  // the bands and capacities the slot's records were uploaded for
    uint64_t node_cap = 0, store_cap = 0;
    std::vector<BindGroup*> groups;
    Readback rb;
  };
  std::vector<Slot> slot;

  Impl(Device& d, uint32_t w, uint32_t h, uint32_t n, const Limits& lim)
      : dev(d), width(w), height(h), slots(n), metal(d.caps().backend == Backend::Metal) {
    mesh_budget = lim.mesh_cache_bytes;
    const Caps& caps = dev.caps();
    if (!w || !h || !n) throw std::invalid_argument("Tier1Pass: zero size or slots");
    if (!(caps.sampleCounts & 4u)) throw std::runtime_error("Tier1Pass: the device has no 4x multisampling");
    if (caps.subgroupSize != 32) throw std::runtime_error("Tier1Pass: the fused resolve needs 32-wide subgroups");
    limit = caps.maxStorageBufferBindingSize;
    if (lim.binding_limit) limit = std::min(limit, lim.binding_limit);
    if (uint64_t(w) * h * 4 > limit) throw std::runtime_error("Tier1Pass: the list heads exceed one storage binding");
    node_cap = std::min<uint64_t>(lim.initial_nodes ? lim.initial_nodes : uint64_t(w) * h, limit / kNodeBytes);
    store_cap = std::min<uint64_t>(lim.initial_store ? lim.initial_store : std::max<uint64_t>(uint64_t(w) * h / 16, 64),
                                   limit / kStoreBytesPerPixel);
    try {
      create_pipelines();
      create_targets();
    } catch (...) {
      destroy_all();
      throw;
    }
    slot.resize(n);
  }
  ~Impl() { destroy_all(); }

  void create_pipelines() {
    auto module = [&](const ShaderSource& src, BindGroupLayout** layouts, uint32_t groups) {
      ShaderModule* m = createShaderModule(dev, src);
      if (!m) throw std::runtime_error(std::string("Tier1Pass: the device refused the shader module ") + src.name);
      for (uint32_t g = 0; g < groups; ++g)
        if (!(layouts[g] = createBindGroupLayout(dev, src, g))) throw std::runtime_error("Tier1Pass: bind-group layout");
      return m;
    };
    opaque_module = module(shaders::tier1_opaque(), opaque_layouts, 1);
    build_module = module(shaders::tier1_build(), build_layouts, 2);
    resolve_module = module(shaders::tier1_resolve(), resolve_layouts, 2);
    static const VertexAttribute attrs[] = {{0, VertexFormat::Float3, 0}, {1, VertexFormat::Float3, 12}};
    const VertexBufferLayout vl[] = {{24, StepMode::Vertex, attrs}};
    const CullMode culls[3] = {CullMode::None, CullMode::Front, CullMode::Back};
    for (int c = 0; c < 3; ++c) {
      ColorTargetState ct[2];
      ct[0].format = Format::RGBA16Float;
      ct[1].format = Format::R32Uint;
      RenderPipelineDesc o;
      o.vertex = {opaque_module, "vsMesh"};
      o.fragment = {opaque_module, "fsOpaque"};
      o.bindGroupLayouts = opaque_layouts;
      o.vertexBuffers = vl;
      o.colorTargets = ct;
      o.depth = {Format::Depth32Float, CompareOp::GreaterEqual, true};
      o.cullMode = culls[c];
      o.sampleCount = 4;
      o.label = "tier1.opaque";
      if (!(opaque[int(culls[c])] = dev.createRenderPipeline(o))) throw std::runtime_error("Tier1Pass: opaque pipeline");
      RenderPipelineDesc b = o;
      b.vertex = {build_module, "vsMesh"};
      b.fragment = {build_module, metal ? "fsBuildGated" : "fsBuild"};
      b.bindGroupLayouts = build_layouts;
      b.colorTargets = {};
      b.depth = {Format::Depth32Float, CompareOp::Always, false};
      b.label = "tier1.abuf_px_cs.build";
      if (!(build[int(culls[c])] = dev.createRenderPipeline(b))) throw std::runtime_error("Tier1Pass: build pipeline");
    }
    ComputePipelineDesc r;
    r.compute = {resolve_module, "csResolve"};
    r.bindGroupLayouts = resolve_layouts;
    r.label = "tier1.abuf_px_cs.resolve";
    if (!(resolve = dev.createComputePipeline(r))) throw std::runtime_error("Tier1Pass: resolve pipeline");
  }

  Texture* texture(Format f, uint32_t samples, uint32_t usage, const char* label) {
    TextureDesc d;
    d.format = f;
    d.width = width;
    d.height = height;
    d.sampleCount = samples;
    d.usage = usage;
    d.label = label;
    Texture* t = dev.createTexture(d);
    if (!t) throw std::runtime_error(std::string("Tier1Pass: texture ") + label);
    return t;
  }
  Buffer* buffer(uint64_t size, uint32_t usage, const char* label) {
    Buffer* b = dev.createBuffer({std::max<uint64_t>(size, 16), usage, label});
    if (!b) throw std::runtime_error(std::string("Tier1Pass: buffer ") + label);
    return b;
  }

  void create_targets() {
    const uint32_t ms = kTexRenderAttachment | kTexSampled;
    opaque_color = texture(Format::RGBA16Float, 4, ms, "tier1.opaque.color");
    opaque_draw = texture(Format::R32Uint, 4, ms, "tier1.opaque.draw");
    depth = texture(Format::Depth32Float, 4, ms, "tier1.opaque.depth");
    const uint32_t y10u = kTexStorage | kTexSampled | kTexCopySrc;
    y10.ow = texture(Format::RGBA16Float, 1, y10u, "y10.ow");
    y10.s = texture(Format::RGBA16Float, 1, y10u, "y10.s");
    y10.edge = texture(Format::R32Uint, 1, y10u, "y10.edge");
    y10.entity = texture(Format::R32Uint, 1, y10u, "y10.entity");
    y10.depth = texture(Format::R32Float, 1, y10u, "y10.depth");
    y10.width = width;
    y10.height = height;
    heads = buffer(uint64_t(width) * height * 4, kBufStorage | kBufCopyDst, "tier1.heads");
    build_counter = buffer(16, kBufStorage | kBufCopyDst | kBufCopySrc, "tier1.build.counter");
    resolve_counters = buffer(16, kBufStorage | kBufCopyDst | kBufCopySrc, "tier1.resolve.counters");
    nodes = buffer(node_cap * kNodeBytes, kBufStorage, "tier1.nodes");
    store = buffer(store_cap * kStoreBytesPerPixel, kBufStorage | kBufCopySrc, "y10.store");
    y10.store = store;
  }

  void destroy_groups(Slot& s) {
    for (BindGroup* g : s.groups) dev.destroy(g);
    s.groups.clear();
  }

  void destroy_all() {
    for (Slot& s : slot) {
      destroy_groups(s);
      for (Buffer* b : {s.uniforms, s.draws, s.entities, s.readback})
        if (b) dev.destroy(b);
    }
    meshes.clear();  // a mesh a Prepared still pins goes with it
    for (Texture* t : {opaque_color, opaque_draw, depth, y10.ow, y10.s, y10.edge, y10.entity, y10.depth})
      if (t) dev.destroy(t);
    for (Buffer* b : {heads, build_counter, resolve_counters, nodes, store})
      if (b) dev.destroy(b);
    for (RenderPipeline* p : opaque)
      if (p) dev.destroy(p);
    for (RenderPipeline* p : build)
      if (p) dev.destroy(p);
    if (resolve) dev.destroy(resolve);
    for (BindGroupLayout* l : {opaque_layouts[0], build_layouts[0], build_layouts[1], resolve_layouts[0], resolve_layouts[1]})
      if (l) dev.destroy(l);
    for (ShaderModule* m : {opaque_module, build_module, resolve_module})
      if (m) dev.destroy(m);
  }

  // A buffer of at least `size` bytes, replaced (the old one released once its submissions complete).
  void ensure(Buffer*& b, uint64_t size, uint32_t usage, const char* label) {
    if (b && b->desc.size >= size) return;
    if (b) dev.destroy(b);
    b = nullptr;
    b = buffer(pow2_at_least(size), usage, label);
  }

  std::shared_ptr<const Mesh> mesh(const ir::Hash& h, const ResourceFn& resources, uint32_t draw) {
    auto it = meshes.find(h);
    if (it != meshes.end()) {
      it->second->last_used = frame_counter;
      return it->second;
    }
    const std::span<const uint8_t> bytes = resources ? resources(h) : std::span<const uint8_t>();
    const std::string where = "tier1.draws[" + std::to_string(draw) + "]: mesh " + h.hex();
    if (bytes.empty()) refuse(ir::code("TIER1_RESOURCE_INVALID"), where + " is not among the frame's resources");
    flatbuffers::Verifier v(bytes.data(), bytes.size());
    if (!v.VerifyBuffer<S::MeshData>(nullptr)) refuse(ir::code("TIER1_RESOURCE_INVALID"), where + " is not a MeshData");
    const S::MeshData* md = flatbuffers::GetRoot<S::MeshData>(bytes.data());
    const size_t np = md->positions() ? md->positions()->size() : 0;
    const size_t nn = md->normals() ? md->normals()->size() : 0;
    const size_t ni = md->indices() ? md->indices()->size() : 0;
    if (np == 0 || np % 3 || ni == 0 || ni % 3 || (nn != 0 && nn != np))
      refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": positions, normals or indices are not whole vertices and triangles");
    const size_t nv = np / 3;
    for (size_t i = 0; i < np; ++i)
      if (!std::isfinite(md->positions()->Get(flatbuffers::uoffset_t(i))))
        refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": a position is not finite");
    for (size_t i = 0; i < ni; ++i)
      if (md->indices()->Get(flatbuffers::uoffset_t(i)) >= nv)
        refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": an index is past the last vertex");
    std::vector<float> vb;
    std::vector<uint32_t> ib;
    auto pos = [&](size_t i, int c) { return md->positions()->Get(flatbuffers::uoffset_t(3 * i + size_t(c))); };
    if (nn != 0) {
      vb.resize(nv * 6);
      for (size_t i = 0; i < nv; ++i)
        for (int c = 0; c < 3; ++c) {
          vb[i * 6 + size_t(c)] = float(pos(i, c));
          vb[i * 6 + 3 + size_t(c)] = float(md->normals()->Get(flatbuffers::uoffset_t(3 * i + size_t(c))));
        }
      ib.assign(md->indices()->begin(), md->indices()->end());
    } else {  // no normals: each triangle flat, with its face normal (counter-clockwise is the front)
      vb.resize(ni * 6);
      ib.resize(ni);
      for (size_t t = 0; t < ni / 3; ++t) {
        double p[3][3];
        for (int k = 0; k < 3; ++k)
          for (int c = 0; c < 3; ++c) p[k][c] = pos(md->indices()->Get(flatbuffers::uoffset_t(3 * t + size_t(k))), c);
        const double e1[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
        const double e2[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
        double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        for (double& c : n) c = len > 0 ? c / len : 0;
        for (int k = 0; k < 3; ++k) {
          const size_t o = (3 * t + size_t(k)) * 6;
          for (int c = 0; c < 3; ++c) {
            vb[o + size_t(c)] = float(p[k][c]);
            vb[o + 3 + size_t(c)] = float(n[c]);
          }
          ib[3 * t + size_t(k)] = uint32_t(3 * t + size_t(k));
        }
      }
    }
    auto m = std::make_shared<Mesh>(dev);
    m->vertices = buffer(vb.size() * 4, kBufVertex | kBufCopyDst, "tier1.mesh.vertices");
    m->indices = buffer(ib.size() * 4, kBufIndex | kBufCopyDst, "tier1.mesh.indices");
    dev.writeBuffer(m->vertices, 0, vb.data(), vb.size() * 4);
    dev.writeBuffer(m->indices, 0, ib.data(), ib.size() * 4);
    m->index_count = uint32_t(ib.size());
    m->bytes = (vb.size() + ib.size()) * 4;
    m->last_used = frame_counter;
    mesh_bytes += m->bytes;
    return meshes.emplace(h, std::move(m)).first->second;
  }

  // Once the cache holds more than its budget, meshes that no Prepared pins and the last frames did
  // not use leave it (their buffers are released once the submissions that read them completed).
  void evict() {
    if (mesh_bytes <= mesh_budget) return;
    for (auto it = meshes.begin(); it != meshes.end() && mesh_bytes > mesh_budget;) {
      if (it->second.use_count() == 1 && it->second->last_used + slots < frame_counter) {
        mesh_bytes -= it->second->bytes;
        it = meshes.erase(it);
      } else {
        ++it;
      }
    }
  }
};

Tier1Pass::Tier1Pass(Device& device, uint32_t width, uint32_t height, uint32_t slots, Limits limits)
    : impl_(std::make_unique<Impl>(device, width, height, slots, limits)) {}
Tier1Pass::~Tier1Pass() = default;

const Resolved3D& Tier1Pass::y10() const { return impl_->y10; }
uint32_t Tier1Pass::bands() const { return impl_->bands; }
uint64_t Tier1Pass::node_capacity() const { return impl_->node_cap; }
uint64_t Tier1Pass::store_capacity() const { return impl_->store_cap; }
bool Tier1Pass::caches_mesh(const ir::Hash& h) const { return impl_->meshes.count(h) != 0; }

PreparedPtr Tier1Pass::prepare(const S::FrameSnapshot& snap, uint32_t shutter_steps, const ResourceFn& resources) {
  Impl& I = *impl_;
  ++I.frame_counter;
  const S::Tier1Section& t1 = *snap.tier1();
  const S::ViewSection& view = *snap.view();
  if (t1.cards())
    for (flatbuffers::uoffset_t i = 0; i < t1.cards()->size(); ++i)
      if (t1.cards()->Get(i)->draws() && t1.cards()->Get(i)->draws()->size() > 0)
        refuse(ir::code("TIER1_CARD_UNSUPPORTED"), "tier1.cards[" + std::to_string(i) + "]: in-world 2D content is drawn from K6.b");
  const uint32_t nlights = t1.lights() ? t1.lights()->size() : 0;
  if (nlights > kMaxLights)
    refuse(ir::code("TIER1_LIGHTS_EXCEEDED"), "tier1.lights: " + std::to_string(nlights) + " directional lights, at most " + std::to_string(kMaxLights));
  const uint32_t ndraws = t1.draws() ? t1.draws()->size() : 0;
  if (ndraws > 65535) refuse(ir::code("TIER1_DRAWS_EXCEEDED"), "tier1.draws: " + std::to_string(ndraws) + " draws, at most 65535");

  PreparedPtr p(new Prepared);
  p->draw_count = ndraws;
  bool per_step = view.steps()->size() > 1;
  for (uint32_t i = 0; i < ndraws; ++i) {
    const S::Tier1Draw* d = t1.draws()->Get(i);
    if (d->geometry_type() == S::Tier1Geometry::KernelGeometry)
      refuse(ir::code("TIER1_KERNEL_GEOMETRY_UNSUPPORTED"), "tier1.draws[" + std::to_string(i) + "]: kernel geometry is drawn from K6.b");
    per_step = per_step || d->model()->size() > 1;
  }
  p->steps3d = per_step ? shutter_steps : 1;

  const double exposure = 1.0 / (1.2 * std::exp2(double(view.exposure_ev100())));
  const double aspect = double(I.width) / double(I.height);
  const std::array<float, 3> bg = background_linear(view);

  // Meshes, entities, cull modes and the draw lists.
  std::map<const Mesh*, bool> used;
  p->meshes.resize(ndraws);
  p->entities.resize(ndraws);
  p->cull.resize(size_t(p->steps3d) * ndraws);
  for (uint32_t i = 0; i < ndraws; ++i) {
    const S::Tier1Draw* d = t1.draws()->Get(i);
    ir::Hash h;
    std::memcpy(h.bytes.data(), d->geometry_as_MeshGeometry()->mesh()->bytes()->data(), 32);
    p->meshes[i] = I.mesh(h, resources, i);
    const Mesh& m = *p->meshes[i];
    if (!used[&m]) {
      used[&m] = true;
      p->vertex_buffers.push_back(m.vertices);
      p->index_buffers.push_back(m.indices);
    }
    p->entities[i] = d->entity();
    (d->translucent() ? p->translucent : p->opaque).push_back(i);
  }

  p->steps.resize(p->steps3d);
  p->records.resize(size_t(p->steps3d) * ndraws);
  for (uint32_t k = 0; k < p->steps3d; ++k) {
    const S::CameraStep& cam = *view.steps()->Get(std::min<uint32_t>(k, view.steps()->size() - 1));
    const M4 V = of(*cam.view_from_world());
    const M4 Vinv = inverse(V);
    const M4 PV = mul(projection(cam, aspect), V);
    StepUniforms& u = p->steps[k];
    std::memset(&u, 0, sizeof u);
    const bool persp = cam.projection() == S::Projection::Perspective;
    for (int c = 0; c < 3; ++c) u.camPos[c] = float(Vinv.at(c, 3));
    u.camPos[3] = persp ? 1.0f : 0.0f;
    {
      double b[3] = {Vinv.at(0, 2), Vinv.at(1, 2), Vinv.at(2, 2)};
      const double len = std::sqrt(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
      for (int c = 0; c < 3; ++c) u.camBack[c] = float(len > 0 ? b[c] / len : 0);
    }
    u.env[0] = float(double(t1.environment()->x()) * exposure);
    u.env[1] = float(double(t1.environment()->y()) * exposure);
    u.env[2] = float(double(t1.environment()->z()) * exposure);
    for (uint32_t l = 0; l < nlights; ++l) {
      const S::DirectionalLight* L = t1.lights()->Get(l);
      const double dir[3] = {L->direction()->x(), L->direction()->y(), L->direction()->z()};
      const double len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
      const double col[3] = {L->color()->x(), L->color()->y(), L->color()->z()};
      for (int c = 0; c < 3; ++c) {
        u.lightDir[l][c] = float(len > 0 ? dir[c] / len : 0);
        u.lightE[l][c] = float(col[c] * double(L->illuminance()) * exposure);
      }
    }
    for (int c = 0; c < 3; ++c) u.background[c] = bg[c];
    u.size[0] = I.width;
    u.size[1] = I.height;
    u.band[1] = nlights;

    for (uint32_t i = 0; i < ndraws; ++i) {
      const S::Tier1Draw* d = t1.draws()->Get(i);
      const M4 Mo = of(*d->model()->Get(std::min<uint32_t>(k, d->model()->size() - 1)));
      const M4 N = inverse(Mo);  // the normal matrix is its transpose: column c of N^T is row c of N
      DrawRecord& r = p->records[size_t(k) * ndraws + i];
      std::memset(&r, 0, sizeof r);
      put(r.mvp, mul(PV, Mo));
      put(r.model, Mo);
      for (int c = 0; c < 3; ++c)
        for (int j = 0; j < 3; ++j) r.normal[c * 4 + j] = float(N.at(c, j));
      const S::Material& mat = *d->material();
      r.base[0] = mat.base_color()->x();
      r.base[1] = mat.base_color()->y();
      r.base[2] = mat.base_color()->z();
      r.base[3] = mat.base_color()->w();
      r.emission[0] = float(double(mat.emission()->x()) * exposure);
      r.emission[1] = float(double(mat.emission()->y()) * exposure);
      r.emission[2] = float(double(mat.emission()->z()) * exposure);
      r.emission[3] = mat.roughness();
      r.params[0] = mat.metalness();
      const bool display = d->domain() == S::RadiometricDomain::DisplayReferred;
      r.meta[0] = (d->translucent() ? kFlagTranslucent : 0u) | (display ? kFlagDisplay : 0u);
      const bool mirrored = det3(mul(V, Mo)) < 0;
      r.meta[1] = mirrored ? 1u : 0u;
      p->cull[size_t(k) * ndraws + i] = d->double_sided() ? CullMode::None : mirrored ? CullMode::Front : CullMode::Back;
    }
  }
  I.evict();
  return p;
}

void Tier1Pass::begin(uint32_t s, const Prepared& p) {
  Impl& I = *impl_;
  Impl::Slot& S = I.slot.at(s);
  I.destroy_groups(S);
  S.bands = I.bands;
  S.node_cap = I.node_cap;
  S.store_cap = I.store_cap;
  const uint64_t entries = uint64_t(p.steps3d) * I.bands;
  I.ensure(S.uniforms, entries * kUniformStride, kBufUniform | kBufCopyDst, "tier1.uniforms");
  std::vector<uint8_t> u(entries * kUniformStride, 0);
  for (uint32_t k = 0; k < p.steps3d; ++k)
    for (uint32_t b = 0; b < I.bands; ++b) {
      StepUniforms x = p.steps[k];
      x.size[2] = uint32_t(std::min<uint64_t>(I.node_cap, 0xFFFFFFFFu));
      x.size[3] = uint32_t(std::min<uint64_t>(I.store_cap, 0xFFFFFFFFu));
      x.band[0] = uint32_t(uint64_t(I.height) * b / I.bands);
      std::memcpy(&u[(uint64_t(k) * I.bands + b) * kUniformStride], &x, sizeof x);
    }
  I.dev.writeBuffer(S.uniforms, 0, u.data(), u.size());
  S.draws_step_bytes = round_up(std::max<uint64_t>(uint64_t(p.draw_count) * sizeof(DrawRecord), 16), 256);
  I.ensure(S.draws, S.draws_step_bytes * p.steps3d, kBufStorage | kBufCopyDst, "tier1.draws");
  for (uint32_t k = 0; k < p.steps3d && p.draw_count; ++k)
    I.dev.writeBuffer(S.draws, S.draws_step_bytes * k, &p.records[size_t(k) * p.draw_count], uint64_t(p.draw_count) * sizeof(DrawRecord));
  I.ensure(S.entities, std::max<uint64_t>(uint64_t(p.draw_count) * 4, 16), kBufStorage | kBufCopyDst, "tier1.entities");
  if (p.draw_count) I.dev.writeBuffer(S.entities, 0, p.entities.data(), uint64_t(p.draw_count) * 4);
  I.ensure(S.readback, uint64_t(p.steps3d) * (I.bands + 3) * 4, kBufReadback | kBufCopyDst, "tier1.readback");
  S.rb.words.clear();
}

const Resolved3D& Tier1Pass::record(CommandEncoder& enc, uint32_t s, const Prepared& p, uint32_t step) {
  Impl& I = *impl_;
  Impl::Slot& S = I.slot.at(s);
  const uint32_t bands = S.bands;
  if (bands != I.bands) throw std::logic_error("Tier1Pass::record: the pools changed since begin");

  // The scene (group 0) of one band, made from the layout of the module that will read it.
  auto scene_group = [&](uint32_t band, BindGroupLayout* layout) {
    const BindGroupEntry e[2] = {{0, S.uniforms, (uint64_t(step) * bands + band) * kUniformStride, sizeof(StepUniforms)},
                                 {1, S.draws, S.draws_step_bytes * step, S.draws_step_bytes}};
    BindGroup* g = I.dev.createBindGroup({layout, e, "tier1.scene"});
    if (!g) throw std::runtime_error("Tier1Pass: scene bind group");
    S.groups.push_back(g);
    return g;
  };
  BindGroup* scene0 = scene_group(0, I.opaque_layouts[0]);

  auto draw_list = [&](RenderPass* rp, const std::vector<uint32_t>& list, RenderPipeline* const* pipes, BindGroup* g) {
    RenderPipeline* bound = nullptr;
    for (uint32_t i : list) {
      RenderPipeline* pipe = pipes[int(p.cull[size_t(step) * p.draw_count + i])];
      if (pipe != bound) {
        rp->setPipeline(pipe);
        rp->setBindGroup(0, g);
        bound = pipe;
      }
      rp->setVertexBuffer(0, p.meshes[i]->vertices);
      rp->setIndexBuffer(p.meshes[i]->indices, IndexType::Uint32);
      rp->drawIndexed(p.meshes[i]->index_count, 1, 0, 0, i);
    }
  };

  // Opaque pass: every target cleared, so a frame with no opaque draw still holds "nothing drawn".
  {
    ColorAttachment ca[2];
    ca[0].texture = I.opaque_color;
    ca[1].texture = I.opaque_draw;
    RenderPassDesc rp;
    rp.color = ca;
    rp.depth.texture = I.depth;
    rp.depth.clear = 0.0f;
    BindGroup* groups[] = {scene0};
    rp.bindGroups = groups;
    rp.vertexBuffers = p.vertex_buffers;
    rp.indexBuffers = p.index_buffers;
    rp.label = "tier1.opaque";
    RenderPass* pass = enc.beginRenderPass(rp);
    if (!pass) throw std::runtime_error("Tier1Pass: the opaque pass was refused");
    draw_list(pass, p.opaque, I.opaque, scene0);
    pass->end();
  }

  enc.clearBuffer(I.heads, 0, uint64_t(I.width) * I.height * 4);
  enc.clearBuffer(I.resolve_counters, 0, 16);
  BindGroup* build_group = nullptr;
  {
    const BindGroupEntry e[5] = {{0, nullptr, 0, 0, I.depth}, {1, nullptr, 0, 0, I.opaque_draw}, {2, I.heads}, {3, I.build_counter}, {4, I.nodes}};
    build_group = I.dev.createBindGroup({I.build_layouts[1], e, "tier1.build"});
    if (!build_group) throw std::runtime_error("Tier1Pass: build bind group");
    S.groups.push_back(build_group);
  }
  BindGroup* resolve_group = nullptr;
  {
    const BindGroupEntry e[13] = {{0, nullptr, 0, 0, I.opaque_color}, {1, nullptr, 0, 0, I.opaque_draw}, {2, nullptr, 0, 0, I.depth},
                                  {3, I.heads}, {4, I.nodes}, {5, S.entities}, {6, I.resolve_counters}, {7, I.store},
                                  {8, nullptr, 0, 0, I.y10.ow}, {9, nullptr, 0, 0, I.y10.s}, {10, nullptr, 0, 0, I.y10.edge},
                                  {11, nullptr, 0, 0, I.y10.entity}, {12, nullptr, 0, 0, I.y10.depth}};
    resolve_group = I.dev.createBindGroup({I.resolve_layouts[1], e, "tier1.resolve"});
    if (!resolve_group) throw std::runtime_error("Tier1Pass: resolve bind group");
    S.groups.push_back(resolve_group);
  }
  for (uint32_t b = 0; b < bands; ++b) {
    const uint32_t y0 = uint32_t(uint64_t(I.height) * b / bands), y1 = uint32_t(uint64_t(I.height) * (b + 1) / bands);
    if (!p.translucent.empty()) {
      BindGroup* scene = scene_group(b, I.build_layouts[0]);
      enc.clearBuffer(I.build_counter, 0, 16);
      RenderPassDesc rp;
      rp.depth.texture = I.depth;
      rp.depth.load = LoadOp::Load;
      rp.depth.readOnly = true;
      BindGroup* groups[] = {scene, build_group};
      rp.bindGroups = groups;
      rp.vertexBuffers = p.vertex_buffers;
      rp.indexBuffers = p.index_buffers;
      rp.label = "tier1.abuf_px_cs.build";
      rp.raceFreeBuffers = {&I.nodes, 1};  // race-free (rhi.h): a fragment writes only its own atomically indexed node; none is read here
      RenderPass* pass = enc.beginRenderPass(rp);
      if (!pass) throw std::runtime_error("Tier1Pass: the build pass was refused");
      pass->setScissor(0, y0, I.width, y1 - y0);
      RenderPipeline* bound = nullptr;
      for (uint32_t i : p.translucent) {
        RenderPipeline* pipe = I.build[int(p.cull[size_t(step) * p.draw_count + i])];
        if (pipe != bound) {
          pass->setPipeline(pipe);
          pass->setBindGroup(0, scene);
          pass->setBindGroup(1, build_group);
          bound = pipe;
        }
        pass->setVertexBuffer(0, p.meshes[i]->vertices);
        pass->setIndexBuffer(p.meshes[i]->indices, IndexType::Uint32);
        pass->drawIndexed(p.meshes[i]->index_count, 1, 0, 0, i);
      }
      pass->end();
      enc.copyBufferToBuffer(I.build_counter, 0, S.readback, S.rb.words.size() * 4, 4);
      S.rb.words.push_back(Impl::Readback::Nodes);
    }
    BindGroup* scene = scene_group(b, I.resolve_layouts[0]);
    BindGroup* groups[] = {scene, resolve_group};
    ComputePass* c = enc.beginComputePass({groups, "tier1.abuf_px_cs.resolve"});
    if (!c) throw std::runtime_error("Tier1Pass: the resolve pass was refused");
    c->setPipeline(I.resolve);
    c->setBindGroup(0, scene);
    c->setBindGroup(1, resolve_group);
    c->dispatch((I.width + 7) / 8, y1 - y0, 1);
    c->end();
  }
  enc.copyBufferToBuffer(I.resolve_counters, 0, S.readback, S.rb.words.size() * 4, 12);
  S.rb.words.push_back(Impl::Readback::Unresolved);
  S.rb.words.push_back(Impl::Readback::Layers);
  S.rb.words.push_back(Impl::Readback::Cut);
  return I.y10;
}

Usage Tier1Pass::check(uint32_t s) {
  Impl& I = *impl_;
  Impl::Slot& S = I.slot.at(s);
  Usage u;
  if (S.rb.words.empty()) return u;
  const uint32_t* w = static_cast<const uint32_t*>(I.dev.mapRead(S.readback));
  for (size_t i = 0; i < S.rb.words.size(); ++i) {
    if (S.rb.words[i] == Impl::Readback::Nodes) u.nodes = std::max<uint64_t>(u.nodes, w[i]);
    if (S.rb.words[i] == Impl::Readback::Unresolved) u.unresolved = std::max<uint64_t>(u.unresolved, w[i]);
    if (S.rb.words[i] == Impl::Readback::Layers) u.max_layers = std::max(u.max_layers, w[i]);
    if (S.rb.words[i] == Impl::Readback::Cut && w[i] != 0)
      refuse(ir::code("TIER1_LAYERS_EXCEEDED"), "a pixel's transparency list holds more than 4096 fragments, more than the resolve walks");
  }
  // Judged against the capacities this slot's frame was recorded with (another slot's frame may have
  // grown the pools since). Node 0 is never allocated, so a band asking for n nodes needs a capacity
  // above n; the store holds at most its capacity in pixels.
  const bool nodes_over = u.nodes >= S.node_cap, store_over = u.unresolved > S.store_cap;
  u.overflow = nodes_over || store_over;
  if (nodes_over && S.node_cap == I.node_cap && S.bands == I.bands) {
    const uint64_t most = I.limit / kNodeBytes;
    const uint64_t want = pow2_at_least(u.nodes + u.nodes / 4 + 1);
    if (want <= most) {
      I.node_cap = want;
    } else {
      I.node_cap = most;
      if (I.bands * 2 > I.height)
        refuse(ir::code("TIER1_POOL_EXHAUSTED"), "the A-buffer needs more than one storage binding (" + std::to_string(I.limit) +
                                                   " bytes) for a band of one row: " + std::to_string(u.nodes) + " nodes");
      I.bands *= 2;
    }
    I.dev.destroy(I.nodes);
    I.nodes = nullptr;
    I.nodes = I.buffer(I.node_cap * kNodeBytes, kBufStorage, "tier1.nodes");
  }
  if (store_over && u.unresolved > I.store_cap) {
    const uint64_t most = I.limit / kStoreBytesPerPixel;
    if (u.unresolved > most)
      refuse(ir::code("TIER1_POOL_EXHAUSTED"), "the unresolved-sample store needs " + std::to_string(u.unresolved * kStoreBytesPerPixel) +
                                                 " bytes, more than one storage binding (" + std::to_string(I.limit) + ")");
    I.store_cap = std::min(most, u.unresolved + u.unresolved / 4 + 64);
    I.dev.destroy(I.store);
    I.store = nullptr;
    I.store = I.buffer(I.store_cap * kStoreBytesPerPixel, kBufStorage | kBufCopySrc, "y10.store");
    I.y10.store = I.store;
  }
  return u;
}

}  // namespace palladion::render::tier1
