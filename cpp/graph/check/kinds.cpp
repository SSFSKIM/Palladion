#include "kinds.h"
#include "exact.h"
#include "pushes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

#include "../tests/test_kinds.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/shaders/pld_graph_hw_shaders.h"
#include "palladion/shaders/pld_graph_recycle_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"

namespace palladion::graph::check {

namespace sh = palladion::graph::shaders;
using gpu::Access;
using test::data;
using test::display;
using test::f32;
using test::port;
using test::u32;

namespace {

constexpr Access R = Access::Read, W = Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute, kCopy = gpu::kStageCopy;
constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
constexpr std::uint32_t kTexUsage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc | gpu::kTexCopyDst;

}  // namespace

// ---- CPU twins -----------------------------------------------------------------------------------------------------

std::uint32_t mix(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  std::uint32_t x = (a * 0x9E3779B1u) ^ ((b + 0x7F4A7C15u) * 0x85EBCA77u) ^ (c + d * 0xC2B2AE3Du);
  x ^= x >> 16;
  x *= 0x7FEB352Du;
  x ^= x >> 15;
  x *= 0x846CA68Bu;
  x ^= x >> 16;
  return x;
}

float unit(std::uint32_t h) { return float(h >> 8) * (1.0f / 16777216.0f); }

std::array<float, 4> source_texel(std::uint32_t x, std::uint32_t y, std::uint32_t seed) {
  return {unit(mix(x, y, seed, 0)), unit(mix(x, y, seed, 1)), unit(mix(x, y, seed, 2)), unit(mix(x, y, seed, 3))};
}

std::array<float, 4> shapes_texel(std::uint32_t x, std::uint32_t y, std::uint32_t seed, std::uint32_t cell) {
  return source_texel(x / cell, y / cell, seed);
}

std::uint32_t shapes_id(std::uint32_t x, std::uint32_t y, std::uint32_t seed, std::uint32_t cell) {
  const std::uint32_t h = mix(x / cell, y / cell, seed, 7);
  return (h & 7u) == 0 ? 0 : (h >> 8) % 1000u + 1;
}

std::uint32_t node_seed(const ir::Hash& h) {
  return std::uint32_t(h.bytes[0]) | std::uint32_t(h.bytes[1]) << 8 | std::uint32_t(h.bytes[2]) << 16 |
         std::uint32_t(h.bytes[3]) << 24;
}

std::uint32_t field_value(std::uint32_t x, std::uint32_t y, std::uint32_t seed) { return mix(x, y, 0xF1E1Du, seed) & 0xFFFFFFu; }

std::uint32_t hash_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t salt, std::uint32_t mask,
                         std::uint32_t seed) {
  return mix(x, y, salt, seed ^ (width << 16)) & mask;
}

bool warp_source(std::uint32_t x, std::uint32_t y, const std::array<float, 4>& k, std::uint32_t width, std::uint32_t height,
                 std::uint32_t& sx, std::uint32_t& sy) {
  // The kernel's arithmetic, each operation rounded once (the coefficients are dyadic, so every value is exact).
  volatile float px = float(x) + 0.5f, py = float(y) + 0.5f;
  volatile float dx = k[0] * float((y >> 3) & 3u), dy = k[1] * float((x >> 3) & 3u);
  volatile float ex = dx + k[2], ey = dy + k[3];
  const float qx = px + ex, qy = py + ey;
  const float nx = std::floor(qx), ny = std::floor(qy);
  if (nx < 0 || ny < 0 || nx >= float(width) || ny >= float(height)) return false;
  sx = std::uint32_t(nx);
  sy = std::uint32_t(ny);
  return true;
}

Threads threads(const std::shared_ptr<const gpu::ShaderModule>& m, std::string_view entry) {
  for (const gpu::ShaderEntry& e : m->entries)
    if (e.name == entry && e.stage == gpu::EntryStage::Compute && e.threads[0] && e.threads[1] && e.threads[2])
      return {e.threads[0], e.threads[1], e.threads[2]};
  throw std::runtime_error("graph-check: module '" + m->id + "' describes no compute entry '" + std::string(entry) + "'");
}

Threads threads_1d(const std::shared_ptr<const gpu::ShaderModule>& m, std::string_view entry) {
  const Threads t = threads(m, entry);
  if (t[1] != 1 || t[2] != 1)
    throw std::runtime_error("graph-check: entry '" + std::string(entry) + "' of '" + m->id + "' is not one-dimensional");
  return t;
}

namespace {

// ---- Recording helpers -----------------------------------------------------------------------------------------

/// The warmed pipeline `i` of the pass's implementation (Executable::pipelines' order), or null: a record callback that
/// gets null records nothing, so its list does not end and the recording is refused (an unwarmed implementation is
/// refused by name before that, by instantiate and record_list).
gpu::Pipeline* pipe(const RecordContext& c, std::size_t i) { return i < c.pipelines.size() ? c.pipelines[i] : nullptr; }

/// A pass's uses by template index.
struct Pass {
  RecordContext& c;
  gpu::PassEncoder* e = nullptr;
  bool has(std::size_t t) const { return t < c.uses.size() && !c.uses[t].empty(); }
  /// The graph use template use `t` became; for a read of a component cut into parts (which names every part), the
  /// part of this repetition when the axis has as many repetitions as there are parts.
  std::uint32_t use(std::size_t t) const {
    const auto& u = c.uses[t];
    return u.size() > 1 && u.size() == c.count ? u[c.repetition] : u[0];
  }
  std::uint64_t handle(std::size_t t) const { return has(t) ? e->handle(use(t)) : 0; }
  std::uint64_t address(std::size_t t) const { return has(t) ? e->address(use(t)) : 0; }
  /// The bytes of the slot template use `t` names (a byte slot: a part's own size).
  std::uint64_t bytes(std::size_t t) const {
    const gpu::PassDecl& p = c.graph.passes[c.pass];
    return c.graph.slots[c.graph.uses[p.firstUse + use(t)].slot].bytes;
  }
};

/// The records a band covers of a byte component of `total` records cut into `count` parts, from the part's own bytes:
/// every part but the last holds `per` records, which the last part's bytes give back when it is the one in hand.
std::pair<std::uint32_t, std::uint32_t> band_records(std::uint64_t part_bytes, std::uint32_t rep, std::uint32_t count,
                                                     std::uint64_t total, std::uint32_t record) {
  const std::uint64_t n = part_bytes / record;
  if (count <= 1) return {0, std::uint32_t(total)};
  const std::uint64_t per = rep + 1 < count ? n : (total - n) / (count - 1);
  return {std::uint32_t(per * rep), std::uint32_t(n)};
}

/// Groups covering n threads at `size` a group (none when the size is 0: an entry the module does not describe).
std::uint32_t groups(std::uint32_t n, std::uint32_t size) { return size ? (n + size - 1) / size : 0; }

UseTemplate use(SlotRef s, Access a, std::uint32_t stages, std::uint16_t parts = 0) {
  UseTemplate u;
  u.slot = s;
  u.access = a;
  u.stages = stages;
  u.parts = parts;
  return u;
}

/// PLACEHOLDER estimate, not measured (the plan's Cost row): 10 us a dispatch and 0.5 ns a texel of the work's raster
/// (the lowering's count `texels`), on every g.* pass that dispatches or draws, so that apple_tile, which refuses a
/// compute dispatch with no estimate, lowers them. Real coefficients per kind and class come from graph-cost's sweep over
/// extents and counts (a GPU run, not yet made); graph-check's timestamp case compares each pass with this figure. At 4K
/// a whole pass is estimated at about 4.2 ms, under apple_tile's default bound of 8 ms, so no existing arm is cut.
}  // namespace

Cost placeholder_cost() { return Cost{Cost::Fs::fs(10'000'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(500'000)}}}; }

namespace {

PassTemplate pass(std::string name, gpu::PassKind k, std::vector<UseTemplate> uses, Axis repeat = Axis::None,
                  std::uint32_t flags = 0) {
  PassTemplate p;
  p.name = std::move(name);
  p.kind = k;
  p.uses = std::move(uses);
  p.repeat = repeat;
  p.flags = flags;
  if (k != gpu::PassKind::Copy && k != gpu::PassKind::Fill) p.cost = placeholder_cost();
  return p;
}

Fragment one(PassTemplate p) {
  Fragment f;
  f.passes.push_back(std::move(p));
  return f;
}

bool present(const NodeShape& s, std::size_t port) {
  return port < s.inputs.size() && !s.inputs[port].empty() && s.inputs[port][0].from != InputShape::From::Absent;
}

std::array<float, 4> f4(const Value& v, std::size_t at = 0) { return {v.f[at], v.f[at + 1], v.f[at + 2], v.f[at + 3]}; }

template <class T>
void dispatch(Pass& p, gpu::Pipeline* pl, const T& push, std::uint32_t x, std::uint32_t y = 1) {
  p.e->dispatch(pl, &push, sizeof push, x, y);
}

/// Opens the pass, runs `body` with its uses, and ends it; records nothing when the pipeline is missing.
template <class F>
void with_pass(RecordContext& c, gpu::Pipeline* pl, F body) {
  if (!pl) return;
  Pass p{c};
  p.e = c.open();
  if (!p.e) return;
  body(p);
  p.e->end();
}

// ---- Registration helpers ------------------------------------------------------------------------------------------

/// One pipeline an implementation or a fused form declares.
struct PipelineDecl {
  std::shared_ptr<const gpu::ShaderModule> module;
  std::string entry;
};

struct Reg {
  Registry& r;
  const ModuleOf& module_of;
  void kind(NodeKind k) {
    std::string e;
    if (!r.add_kind(std::move(k), &e)) throw std::runtime_error("graph-check kind: " + e);
  }
  void form(Form f) {
    std::string e;
    if (!r.add_form(std::move(f), &e)) throw std::runtime_error("graph-check form: " + e);
  }
  void declare(Executable& x, const std::vector<PipelineDecl>& pipes) const {
    for (const PipelineDecl& d : pipes) {
      const std::shared_ptr<const gpu::ShaderModule> m = module_of ? module_of(d.module) : d.module;
      if (std::find(x.modules.begin(), x.modules.end(), m) == x.modules.end()) x.modules.push_back(m);
      x.pipelines.push_back(gpu::ComputePipelineDesc{m, d.entry, m->id + "." + d.entry});
    }
  }
  void impl(Implementation i, const std::vector<PipelineDecl>& pipes) {
    declare(i.exec, pipes);
    if (i.classes.empty()) i.classes = {kClasses[0], kClasses[1]};
    std::string e;
    if (!r.add_implementation(std::move(i), &e)) throw std::runtime_error("graph-check implementation: " + e);
  }
  void line(const std::string& kind, std::string_view group) {
    for (gpu::DeviceClass c : kClasses) {
      std::string e;
      if (!r.prefer(kind, c, {group}, &e)) throw std::runtime_error("graph-check line: " + e);
    }
  }
  void fused(FusedForm f, const std::vector<PipelineDecl>& pipes) {
    declare(f.exec, pipes);
    f.classes = {kClasses[0], kClasses[1]};
    std::string e;
    if (!r.add_fused(std::move(f), &e)) throw std::runtime_error("graph-check fused form: " + e);
  }
};

Component tex(std::string name, gpu::Format f) {
  Component c;
  c.name = std::move(name);
  c.format = f;
  c.usage = kTexUsage;
  return c;
}
Component records(std::string name, std::uint32_t bytes, gpu::Memory m) {
  Component c;
  c.name = std::move(name);
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = bytes;
  c.memory = m;
  return c;
}

ParamDecl hash_param(std::string name) {
  ParamDecl d;
  d.name = std::move(name);
  d.type = ParamType::Hash;
  return d;
}

NodeKind stage6(std::string id, std::vector<PortDecl> inputs, std::vector<ParamDecl> params) {
  NodeKind k;
  k.id = std::move(id);
  k.stage = Stage::Frame;
  k.inputs = std::move(inputs);
  k.params = std::move(params);
  k.output = k.inputs.empty() ? fixed(display()) : as_port(0);
  return k;
}

struct OpDef {
  const char* op;     // mad, over, lerp
  const char* fn;     // the Slang function
  const char* entry;  // csMad etc.
};
constexpr OpDef kOps[] = {{"mad", "opMad", "csMad"}, {"over", "opOver", "csOver"}, {"lerp", "opLerp", "csLerp"}};
struct FormDef {
  const char* form;
  const char* rounding;
};
constexpr FormDef kForms[] = {{"h16", "roundHalf"}, {"u8", "roundUnorm8"}, {"f32", "exact"}};

/// The fragment of a single-pass texture kind: its inputs read, its main product (and its ids, when demanded) written.
Fragment texture_pass(const NodeShape& s, const char* name, std::uint32_t flags = 0, bool with_ids = false) {
  std::vector<UseTemplate> u;
  for (std::uint32_t p = 0; p < s.inputs.size(); ++p)
    if (present(s, p)) u.push_back(use(SlotRef::input(p), R, kC));
  u.push_back(use(SlotRef::output(), W, kC));
  if (with_ids && s.ids) {
    u.push_back(use(SlotRef::input(0, 0, SlotRef::kAll, Port::Ids), R, kC));
    u.push_back(use(SlotRef::output(Port::Ids), W, kC));
  }
  return one(pass(name, gpu::PassKind::Compute, std::move(u), Axis::None, flags));
}

/// Bands of a byte component of a picture of 16-byte records under the preset's split size.
std::uint32_t record_bands(const SizeContext& c) {
  return parts_of(std::uint64_t(c.width) * c.height * 16, 16, c.slot_bytes_limit);
}

}  // namespace

// ---- The kinds -------------------------------------------------------------------------------------------------------

const std::vector<Chain>& chains() {
  static const std::vector<Chain> c = {
      {"g.fuse.F1", {"g.mad.h16", "g.over.f32"}, "", "g.hw16.F1"},
      {"g.fuse.F2", {"g.over.u8", "g.lerp.f32"}, "g.hw8.F2", ""},
      {"g.fuse.F3", {"g.lerp.h16", "g.mad.u8", "g.over.f32"}, "g.hw8.F3", "g.hw16.F3"},
      {"g.fuse.F4", {"g.mad.u8", "g.lerp.h16", "g.mad.f32"}, "g.hw8.F4", "g.hw16.F4"},
  };
  return c;
}

std::array<float, 8> link_params(const std::string& kind, std::uint32_t seed) {
  std::array<float, 8> p{};
  std::uint32_t k = 0;
  const auto next = [&] { return unit(mix(seed, k++, 0x5EED, std::uint32_t(kind.size()))); };
  const bool lerp = kind.rfind("g.lerp", 0) == 0;
  for (int i = 0; i < 4; ++i) p[i] = lerp ? next() : 0.6f * next();  // mad, over: the product's factor below 0.6
  for (int i = 4; i < 8; ++i) p[i] = lerp ? next() : 0.4f * next();  // the addend below 0.4: the result below 1
  return p;
}

void register_check(Registry& r, const ModuleOf& module_of) {
  Reg g{r, module_of};
  auto kinds = sh::kinds();

  g.form({"g.f32", {tex("rgba", gpu::Format::RGBA32Float)}, "exact", false});
  g.form({"g.h16", {tex("rgba", gpu::Format::RGBA16Float)}, "roundHalf", false});
  g.form({"g.u8", {tex("rgba", gpu::Format::RGBA8Unorm)}, "roundUnorm8", false});
  g.form({"g.u32", {tex("value", gpu::Format::R32Uint)}, "exact", false});
  g.form({"g.f32b", {records("records", 16, gpu::Memory::Scratch)}, "exact", false});
  g.form({"g.ids", {records("entity", 4, gpu::Memory::Readback)}, "exact", false});
  g.form({"g.out", {records("bytes", 16, gpu::Memory::Readback)}, "", false});
  register_graph_tuning(r);

  // g.source: in tiles of at most dispatch_limit groups.
  {
    g.kind(stage6("g.source", {}, {u32("seed")}));
    Implementation i;
    i.kind = i.id = "g.source";
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("source", gpu::PassKind::Compute, {use(SlotRef::output(), W, kC, UseTemplate::kPerRepetition)},
                      Axis::Tile));
    };
    i.exec.sizes = [t = threads(kinds, "csSource")](const SizeContext& c) {
      Sizes s;
      const std::uint32_t gx = groups(c.width, t[0]), gy = groups(c.height, t[1]);
      const std::uint64_t rows = c.dispatch_limit ? std::max<std::uint64_t>(1, c.dispatch_limit / gx) : gy;
      s.tiles = std::uint32_t((gy + rows - 1) / rows);
      return s;
    };
    i.exec.record = [t = threads(kinds, "csSource")](RecordContext& c) {
      with_pass(c, pipe(c, 0), [&](Pass& p) {
        const std::uint32_t gy = groups(c.height, t[1]), rows = (gy + c.count - 1) / c.count;
        const std::uint32_t y0 = std::min(gy, c.repetition * rows), y1 = std::min(gy, y0 + rows);
        SourcePush push{{0, y0 * t[1]}, {c.width, std::min(c.height, y1 * t[1]) - std::min(c.height, y0 * t[1])},
                        c.nodes[0]->params[0].u, 0, p.handle(0)};
        dispatch(p, pipe(c, 0), push, groups(c.width, t[0]), y1 - y0);
      });
    };
    g.impl(std::move(i), {{kinds, "csSource"}});
    g.line("g.source", "g.source");
  }

  // g.shapes: cells with entity ids.
  {
    NodeKind k = stage6("g.shapes", {}, {u32("seed"), u32("cell")});
    k.ids = true;
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.shapes";
    i.forms = {"g.f32", "g.ids", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      std::vector<UseTemplate> u{use(SlotRef::output(), W, kC)};
      if (s[0].ids) u.push_back(use(SlotRef::output(Port::Ids), W, kC));
      return one(pass("shapes", gpu::PassKind::Compute, std::move(u)));
    };
    i.exec.record = [t = threads(kinds, "csShapes")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        ShapesPush push{p.address(1), {c.width, c.height}, c.nodes[0]->params[0].u, std::max(1u, c.nodes[0]->params[1].u),
                        p.has(1) ? 1u : 0u, 0, p.handle(0)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{kinds, "csShapes"}});
    g.line("g.shapes", "g.shapes");
  }

  // The pointwise operations, per form.
  for (const OpDef& op : kOps)
    for (const FormDef& fm : kForms) {
      const std::string id = std::string("g.") + op.op + "." + fm.form;
      g.kind(stage6(id, {port("in", display())}, {f32("p", 8)}));
      Implementation i;
      i.kind = i.id = id;
      i.forms = {std::string("g.") + fm.form, "", {}};
      i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) { return texture_pass(s[0], "op"); };
      i.exec.record = [t = threads(sh::ops(), std::string(op.entry) + "_" + fm.form)](RecordContext& c) {
        gpu::Pipeline* pl = pipe(c, 0);
        with_pass(c, pl, [&](Pass& p) {
          const Value& v = c.nodes[0]->params[0];
          OpPush push{{v.f[0], v.f[1], v.f[2], v.f[3]}, {v.f[4], v.f[5], v.f[6], v.f[7]}, {0, 0}, {c.width, c.height},
                      p.handle(0), p.handle(1)};
          dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
        });
      };
      i.exec.pointwise = Pointwise{op.fn, fm.rounding};
      g.impl(std::move(i), {{sh::ops(), std::string(op.entry) + "_" + fm.form}});
      g.line(id, id);
    }

  // One node per chain computing the whole chain with one of the fused kernels, registered as a plain implementation
  // (never a fused form): the recorded hardware-rounding kinds.
  const auto whole_chain = [&](const std::string& id, std::shared_ptr<const gpu::ShaderModule> module, std::size_t n) {
    g.kind(stage6(id, {port("in", display())}, {f32("p0", 8), f32("p1", 8), f32("p2", 8)}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) { return texture_pass(s[0], "chain"); };
    i.exec.record = [t = threads(module, "csF" + std::to_string(n + 1))](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        FusedPush push{};
        for (int l = 0; l < 3; ++l)
          for (int q = 0; q < 8; ++q) push.p[l * 2 + q / 4][q % 4] = c.nodes[0]->params[l].f[q];
        push.extent[0] = c.width, push.extent[1] = c.height;
        push.input = p.handle(0), push.output = p.handle(1);
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{std::move(module), "csF" + std::to_string(n + 1)}});
    g.line(id, id);
  };
  for (std::size_t n = 0; n < chains().size(); ++n) {
    const Chain& ch = chains()[n];
    if (!ch.hw8.empty()) whole_chain(ch.hw8, palladion::graph::hw::fused_hw8(), n);
    if (!ch.hw16.empty()) whole_chain(ch.hw16, palladion::graph::hw::fused_hw16(), n);
  }

  // g.blur (keep) and g.warp (remap), with ids ports.
  {
    NodeKind k = stage6("g.blur", {port("in", display())}, {f32("radius")});
    k.ids = true;
    k.identity = NodeKind::Identity{[](std::span<const Value> p) { return p[0].f[0] == 0.0f; }, 0};
    k.reach = [](std::span<const Value> p) { return std::uint32_t(std::ceil(std::fabs(p[0].f[0]))); };
    k.entity = EntityRule::Keep;
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.blur";
    i.forms = {"g.f32", "g.ids", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) { return texture_pass(s[0], "blur", 0, true); };
    i.exec.record = [t = threads(kinds, "csBlur")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        BlurPush push{p.address(2), p.address(3), {c.width, c.height}, std::int32_t(std::fabs(c.nodes[0]->params[0].f[0])),
                      p.has(3) ? 1u : 0u, p.handle(0), p.handle(1)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{kinds, "csBlur"}});
    g.line("g.blur", "g.blur");
  }
  {
    NodeKind k = stage6("g.warp", {port("in", display())}, {f32("k", 4)});
    k.ids = true;
    k.reach = [](std::span<const Value> p) {
      const float m = std::max(std::fabs(p[0].f[0]), std::fabs(p[0].f[1])) * 3 + std::max(std::fabs(p[0].f[2]), std::fabs(p[0].f[3]));
      return std::uint32_t(std::ceil(m)) + 1;
    };
    k.entity = EntityRule::Remap;
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.warp";
    i.forms = {"g.f32", "g.ids", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) { return texture_pass(s[0], "warp", 0, true); };
    i.exec.record = [t = threads(kinds, "csWarp")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const Value& v = c.nodes[0]->params[0];
        WarpPush push{p.address(2), p.address(3), {v.f[0], v.f[1], v.f[2], v.f[3]}, {c.width, c.height},
                      p.has(3) ? 1u : 0u, 0, p.handle(0), p.handle(1)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{kinds, "csWarp"}});
    g.line("g.warp", "g.warp");
  }

  // g.tag: reads an optional Data field.
  {
    PortDecl field = port("field", data());
    field.optional = true;
    g.kind(stage6("g.tag", {port("in", display()), field}, {}));
    Implementation i;
    i.kind = i.id = "g.tag";
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      std::vector<UseTemplate> u{use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)};
      if (present(s[0], 1)) u.push_back(use(SlotRef::input(1), R, kC));
      return one(pass("tag", gpu::PassKind::Compute, std::move(u)));
    };
    i.exec.record = [t = threads(kinds, "csTag")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        TagPush push{{c.width, c.height}, p.has(2) ? 1u : 0u, 0, p.handle(0), p.handle(2), p.handle(1)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{kinds, "csTag"}});
    g.line("g.tag", "g.tag");
  }

  // g.tagf: reads an optional float Data field.
  {
    PortDecl field = port("field", data());
    field.optional = true;
    g.kind(stage6("g.tagf", {port("in", display()), field}, {}));
    Implementation i;
    i.kind = i.id = "g.tagf";
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      std::vector<UseTemplate> u{use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)};
      if (present(s[0], 1)) u.push_back(use(SlotRef::input(1), R, kC));
      return one(pass("tagf", gpu::PassKind::Compute, std::move(u)));
    };
    i.exec.record = [t = threads(kinds, "csTagF")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        TagFPush push{{c.width, c.height}, p.has(2) ? 1u : 0u, 0, p.handle(0), p.handle(2), p.handle(1)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{kinds, "csTagF"}});
    g.line("g.tagf", "g.tagf");
  }

  // g.throws: a record callback that throws (the harness's test: a worker's exception is joined and reported).
  {
    g.kind(stage6("g.throws", {port("in", display())}, {}));
    Implementation i;
    i.kind = i.id = "g.throws";
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) { return texture_pass(s[0], "throws"); };
    i.exec.record = [](RecordContext&) { throw std::runtime_error("g.throws' record callback"); };
    g.impl(std::move(i), {});
    g.line("g.throws", "g.throws");
  }

  // g.points: the fusion control's inputs, CPU work into a stream slot copied to the texture.
  {
    g.kind(stage6("g.points", {}, {u32("chain"), u32("seed")}));
    Implementation i;
    i.kind = i.id = "g.points";
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      SlotTemplate values;
      values.role = "values";
      values.kind = gpu::SlotKind::Bytes;
      values.memory = gpu::Memory::Stream;
      f.slots = {values};
      f.passes = {pass("upload", gpu::PassKind::Copy, {use(SlotRef::own(0), R, kCopy), use(SlotRef::output(), W, kCopy)})};
      f.cpu = true;
      return f;
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {std::uint64_t(c.width) * c.height * 16};
      return s;
    };
    i.exec.cpu = [](const CpuContext& c) {
      if (c.stream.empty() || c.stream[0].empty()) return;
      const std::uint32_t chain = c.nodes[0]->params[0].u, seed = c.nodes[0]->params[1].u;
      const CheckFrame* f = static_cast<const CheckFrame*>(c.frame);
      if (!f || !f->width || chain >= chains().size()) return;
      const std::vector<std::array<float, 4>> in = control_inputs(chains()[chain], seed);
      const std::uint64_t n = c.sizes.slots[0] / 16;
      float* out = reinterpret_cast<float*>(c.stream[0].data());
      for (std::uint64_t t = 0; t < n; ++t) std::memcpy(out + t * 4, in[t % kControlInputs].data(), 16);
    };
    i.exec.record = [](RecordContext& c) {
      c.list.copy(c.pass, 0, 0, std::uint64_t(c.width) * c.height * 16, 0, c.width * 16);
    };
    g.impl(std::move(i), {});
    g.line("g.points", "g.points");
  }

  // g.field: one identity group, a GPU member and a CPU member.
  {
    NodeKind k;
    k.id = "g.field";
    k.stage = Stage::Data;
    k.params = {u32("seed")};
    k.output = fixed(data());
    g.kind(std::move(k));
    Implementation gpu_member;
    gpu_member.kind = "g.field";
    gpu_member.id = "g.field.gpu";
    gpu_member.group = "g.field";
    gpu_member.forms = {"g.u32", "", {}};
    gpu_member.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("field", gpu::PassKind::Compute, {use(SlotRef::output(), W, kC)}));
    };
    gpu_member.exec.record = [t = threads(kinds, "csField")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        FieldPush push{{c.width, c.height}, c.nodes[0]->params[0].u, 0, p.handle(0)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(gpu_member), {{kinds, "csField"}});
    Implementation cpu_member;
    cpu_member.kind = "g.field";
    cpu_member.id = "g.field.cpu";
    cpu_member.group = "g.field";
    cpu_member.forms = {"g.u32", "", {}};
    cpu_member.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      SlotTemplate values;
      values.role = "values";
      values.kind = gpu::SlotKind::Bytes;
      values.memory = gpu::Memory::Stream;
      f.slots = {values};
      f.passes = {pass("upload", gpu::PassKind::Copy, {use(SlotRef::own(0), R, kCopy), use(SlotRef::output(), W, kCopy)})};
      f.cpu = true;
      return f;
    };
    cpu_member.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {std::uint64_t(c.width) * c.height * 4};
      return s;
    };
    cpu_member.exec.cpu = [](const CpuContext& c) {
      if (c.stream.empty() || c.stream[0].empty()) return;
      const std::uint32_t seed = c.nodes[0]->params[0].u;
      const std::uint64_t n = c.sizes.slots[0] / 4;
      std::uint32_t* out = reinterpret_cast<std::uint32_t*>(c.stream[0].data());
      for (std::uint64_t i = 0; i < n; ++i) out[i] = field_value(std::uint32_t(i % c.width), std::uint32_t(i / c.width), seed);
    };
    cpu_member.exec.record = [](RecordContext& c) {
      c.list.copy(c.pass, 0, 0, std::uint64_t(c.width) * c.height * 4, 0, c.width * 4);
    };
    g.impl(std::move(cpu_member), {});
    g.line("g.field", "g.field");
  }

  // g.tobytes and g.frombytes: a picture through a byte product cut into parts (the product split), by bands.
  {
    g.kind(stage6("g.tobytes", {port("in", display())}, {}));
    g.kind(stage6("g.frombytes", {port("in", display())}, {}));
    Implementation to;
    to.kind = to.id = "g.tobytes";
    to.forms = {"g.f32b", "", {}};
    to.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("tobytes", gpu::PassKind::Compute,
                      {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC, UseTemplate::kPerRepetition)}, Axis::Band));
    };
    to.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.bands = record_bands(c);
      return s;
    };
    to.exec.record = [t = threads_1d(kinds, "csToBytes")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const auto [first, n] = band_records(p.bytes(1), c.repetition, c.count, std::uint64_t(c.width) * c.height, 16);
        RecordsPush push{p.address(1), c.width, first, n, 0, p.handle(0), 0};
        dispatch(p, pl, push, groups(n, pl->groupThreads() == t[0] ? t[0] : 0));
      });
    };
    g.impl(std::move(to), {{kinds, "csToBytes"}});
    g.line("g.tobytes", "g.tobytes");
    Implementation from;
    from.kind = from.id = "g.frombytes";
    from.forms = {"g.f32", "", {{"g.f32b"}}};
    from.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("frombytes", gpu::PassKind::Compute,
                      // A read is never declared as a part (the lowering refuses it): every band's pass reads every
                      // part of the input, and its dispatch reads its own.
                      {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC, UseTemplate::kPerRepetition)},
                      Axis::Band));
    };
    from.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.bands = record_bands(c);
      return s;
    };
    from.exec.record = [t = threads_1d(kinds, "csFromBytes")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const auto [first, n] = band_records(p.bytes(0), c.repetition, c.count, std::uint64_t(c.width) * c.height, 16);
        RecordsPush push{p.address(0), c.width, first, n, 0, 0, p.handle(1)};
        dispatch(p, pl, push, groups(n, pl->groupThreads() == t[0] ? t[0] : 0));
      });
    };
    g.impl(std::move(from), {{kinds, "csFromBytes"}});
    g.line("g.frombytes", "g.frombytes");
  }

  // g.encode: the picture's records into Readback bytes, by bands; with target_memory 0 into a target, copied out.
  {
    NodeKind k;
    k.id = "g.encode";
    k.stage = Stage::Output;
    k.conversion = Conversion::OutputEncode;
    k.inputs = {port("picture", display())};
    k.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, test::frame_raster()});
    k.frame_cache = true;  // a cache write roots it (`roots`)
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.encode";
    i.forms = {"g.out", "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
      Fragment f;
      if (pc.tuning_value("target_memory", 1) == 0) {
        SlotTemplate target;
        target.role = "target";
        target.kind = gpu::SlotKind::Bytes;
        f.slots = {target};
        f.passes = {pass("encode", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                    pass("copy_out", gpu::PassKind::Copy,
                         {use(SlotRef::own(0), R, kCopy), use(SlotRef::output(), W, kCopy, UseTemplate::kPerRepetition)},
                         Axis::Band)};
      } else {
        f.passes = {pass("encode", gpu::PassKind::Compute,
                         {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC, UseTemplate::kPerRepetition)},
                         Axis::Band)};
      }
      return f;
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {std::uint64_t(c.width) * c.height * 16};
      s.bands = record_bands(c);
      return s;
    };
    i.exec.record = [t = threads_1d(kinds, "csToBytes")](RecordContext& c) {
      const std::uint64_t total = std::uint64_t(c.width) * c.height;
      if (c.tmpl.kind == gpu::PassKind::Copy) {
        Pass p{c};
        const auto [first, n] = band_records(p.bytes(1), c.repetition, c.count, total, 16);
        c.list.copy(c.pass, std::uint64_t(first) * 16, 0, std::uint64_t(n) * 16);
        return;
      }
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const bool whole = c.tmpl.repeat == Axis::None;
        const auto [first, n] = whole ? std::pair<std::uint32_t, std::uint32_t>{0, std::uint32_t(total)}
                                      : band_records(p.bytes(1), c.repetition, c.count, total, 16);
        RecordsPush push{p.address(1), c.width, first, n, 0, p.handle(0), 0};
        dispatch(p, pl, push, groups(n, pl->groupThreads() == t[0] ? t[0] : 0));
      });
    };
    g.impl(std::move(i), {{kinds, "csToBytes"}});
    g.line("g.encode", "g.encode");
  }

  // Package-style kernels: Compute passes flagged kPassNoAddress, textures only.
  {
    NodeKind k;
    k.id = "g.pkg.texel";
    k.stage = Stage::Data;
    k.params = {hash_param("source"), u32("salt"), u32("mask")};
    k.output = fixed(data());
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.pkg.texel";
    i.forms = {"g.u32", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      return texture_pass(s[0], "data_texel", gpu::kPassNoAddress);
    };
    i.exec.record = [t = threads(sh::pkg_texel(), "csDataTexel")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        PackagePush<HashTexelParams> push{{0, 0}, {c.width, c.height}, {c.width, c.height}, node_seed(c.nodes[0]->hash), 0,
                                          {c.nodes[0]->params[1].u, c.nodes[0]->params[2].u}, p.handle(0), 0};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{sh::pkg_texel(), "csDataTexel"}});
    g.line("g.pkg.texel", "g.pkg.texel");
  }
  {
    NodeKind k;
    k.id = "g.pkg.texel.h16";
    k.stage = Stage::Data;
    k.params = {hash_param("source"), u32("salt")};
    k.output = fixed(data());
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.pkg.texel.h16";
    i.forms = {"g.h16", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      return texture_pass(s[0], "data_texel", gpu::kPassNoAddress);
    };
    i.exec.record = [t = threads(sh::pkg_texel_h16(), "csDataTexel")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        PackagePush<HashTexelParams> push{{0, 0}, {c.width, c.height}, {c.width, c.height}, node_seed(c.nodes[0]->hash), 0,
                                          {c.nodes[0]->params[1].u, 0}, p.handle(0), 0};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{sh::pkg_texel_h16(), "csDataTexel"}});
    g.line("g.pkg.texel.h16", "g.pkg.texel.h16");
  }
  {
    g.kind(stage6("g.pkg.effect", {port("in", display())}, {hash_param("source"), f32("gain", 4), f32("bias", 4)}));
    Implementation i;
    i.kind = i.id = "g.pkg.effect";
    i.forms = {"g.h16", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      return texture_pass(s[0], "frame_effect", gpu::kPassNoAddress);
    };
    i.exec.record = [t = threads(sh::pkg_effect(), "csFrameEffect")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const auto gain = f4(c.nodes[0]->params[1]), bias = f4(c.nodes[0]->params[2]);
        PackagePush<TintParams> push{{0, 0}, {c.width, c.height}, {c.width, c.height}, node_seed(c.nodes[0]->hash), 0,
                                     {{gain[0], gain[1], gain[2], gain[3]}, {bias[0], bias[1], bias[2], bias[3]}},
                                     p.handle(1), p.handle(0)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    i.exec.pointwise = Pointwise{"Tint.eval", "roundHalf"};
    g.impl(std::move(i), {{sh::pkg_effect(), "csFrameEffect"}});
    g.line("g.pkg.effect", "g.pkg.effect");
  }
  {
    NodeKind k = stage6("g.pkg.grain", {port("in", display())}, {hash_param("source"), f32("amount", 4)});
    k.stochastic = true;
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.pkg.grain";
    i.forms = {"g.u8", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      return texture_pass(s[0], "frame_effect", gpu::kPassNoAddress);
    };
    i.exec.record = [t = threads(sh::pkg_grain(), "csFrameEffect")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const auto amount = f4(c.nodes[0]->params[1]);
        PackagePush<GrainParams> push{{0, 0}, {c.width, c.height}, {c.width, c.height}, node_seed(c.nodes[0]->hash), 0,
                                      {{amount[0], amount[1], amount[2], amount[3]}}, p.handle(1), p.handle(0)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    i.exec.pointwise = Pointwise{"Grain.eval", "roundUnorm8"};
    g.impl(std::move(i), {{sh::pkg_grain(), "csFrameEffect"}});
    g.line("g.pkg.grain", "g.pkg.grain");
  }
  {
    NodeKind k = stage6("g.pkg.filter", {port("in", display())}, {hash_param("source"), u32("radius")});
    k.reach = [](std::span<const Value> p) { return p[1].u; };
    k.entity = EntityRule::Keep;
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.pkg.filter";
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      return texture_pass(s[0], "frame_filter", gpu::kPassNoAddress);
    };
    i.exec.record = [t = threads(sh::pkg_filter(), "csFrameFilter")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const std::uint32_t radius = c.nodes[0]->params[1].u;
        PackagePush<MaxFilterParams> push{{0, 0}, {c.width, c.height}, {c.width, c.height}, node_seed(c.nodes[0]->hash), radius,
                                          {std::int32_t(radius), 0}, p.handle(1), p.handle(0)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{sh::pkg_filter(), "csFrameFilter"}});
    g.line("g.pkg.filter", "g.pkg.filter");
  }

  // The fused forms of the fusion arm.
  for (std::size_t n = 0; n < chains().size(); ++n) {
    const Chain& ch = chains()[n];
    FusedForm f;
    f.id = ch.fused;
    for (const std::string& k : ch.links) f.chain.push_back({k, k, 0});
    const std::uint32_t last = std::uint32_t(ch.links.size() - 1);
    f.exec.plan = [last](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("fused", gpu::PassKind::Compute,
                      {use(SlotRef::input(0, 0, SlotRef::kAll, Port::Main, 0), R, kC),
                       use(SlotRef::output(Port::Main, SlotRef::kAll, last), W, kC)}));
    };
    f.exec.record = [t = threads(sh::fused(), "csF" + std::to_string(n + 1))](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        FusedPush push{};
        for (std::size_t l = 0; l < c.nodes.size(); ++l)
          for (int q = 0; q < 8; ++q) push.p[l * 2 + q / 4][q % 4] = c.nodes[l]->params[0].f[q];
        push.extent[0] = c.width, push.extent[1] = c.height;
        push.input = p.handle(0), push.output = p.handle(1);
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.fused(std::move(f), {{sh::fused(), "csF" + std::to_string(n + 1)}});
  }

  // The frame effects' specialised forms: the encode compiled over each effect's type, pushed the effect node's seed.
  struct Specialised {
    const char* id;
    const char* effect;
    std::shared_ptr<const gpu::ShaderModule> module;
    const char* entry;
  };
  for (const Specialised& sp : {Specialised{"g.fuse.effect_encode", "g.pkg.effect", sh::effect_encode(), "csEffectEncode"},
                                Specialised{"g.fuse.grain_encode", "g.pkg.grain", sh::grain_encode(), "csGrainEncode"}}) {
    FusedForm f;
    f.id = sp.id;
    f.chain = {{sp.effect, sp.effect, 0}, {"g.encode", "g.encode", 0}};
    f.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("effect_encode", gpu::PassKind::Compute,
                      {use(SlotRef::input(0, 0, SlotRef::kAll, Port::Main, 0), R, kC),
                       use(SlotRef::output(Port::Main, SlotRef::kAll, 1), W, kC, UseTemplate::kPerRepetition)},
                      Axis::Band));
    };
    f.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.bands = record_bands(c);
      return s;
    };
    const bool grain = std::string_view(sp.effect) == "g.pkg.grain";
    f.exec.record = [t = threads_1d(sp.module, sp.entry), grain](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const auto [first, n] = band_records(p.bytes(1), c.repetition, c.count, std::uint64_t(c.width) * c.height, 16);
        const std::uint32_t seed = node_seed(c.nodes[0]->hash);
        if (grain) {
          const auto a = f4(c.nodes[0]->params[1]);
          EffectEncodePush<GrainParams> push{p.address(1), c.width, first, n, seed, c.height, 0, {{a[0], a[1], a[2], a[3]}},
                                             p.handle(0)};
          dispatch(p, pl, push, groups(n, pl->groupThreads() == t[0] ? t[0] : 0));
        } else {
          const auto gain = f4(c.nodes[0]->params[1]), bias = f4(c.nodes[0]->params[2]);
          EffectEncodePush<TintParams> push{p.address(1), c.width, first, n, seed, c.height, 0,
                                            {{gain[0], gain[1], gain[2], gain[3]}, {bias[0], bias[1], bias[2], bias[3]}},
                                            p.handle(0)};
          dispatch(p, pl, push, groups(n, pl->groupThreads() == t[0] ? t[0] : 0));
        }
      });
    };
    g.fused(std::move(f), {{sp.module, sp.entry}});
  }
}

std::uint64_t filter_taps(std::uint32_t radius) {
  // pkgtypes.slang's MaxFilter: its centre, then every texel of the (2r + 1) x (2r + 1) window around it.
  const std::uint64_t side = 2 * std::uint64_t(radius) + 1;
  return side * side + 1;
}

void register_runs(Registry& r, std::optional<std::uint64_t> declared_texel_ps, RunCosts costs,
                   std::optional<Cost> candidate) {
  Reg g{r, {}};
  // Every regional pass registered here carries the placeholder's form with `texel_ps` a texel (PLACEHOLDER, not
  // measured: graph-check's time-cut arms raise it so that the time rule cuts these stages and nothing else). None is
  // the declared table (kinds.h), where g.run.filter on apple_tile takes its Calibrated row instead.
  const bool declared = !declared_texel_ps;
  const auto texel = Cost::Fs::fs(declared_texel_ps.value_or(kPlaceholderTexelPs) * 1000);
  const auto costed = [texel](Fragment f) {
    for (PassTemplate& p : f.passes)
      if (p.cost) p.cost->counts = {{std::string(kTexels), texel}};
    return f;
  };
  // The same kernels as regional kinds (Executable::regional), each recording the rectangle it is handed
  // (RecordContext::region; the whole raster outside a run). Never fused: no fused form names them.
  const auto at_region = [](const RecordContext& c, auto& push) {
    push.origin[0] = c.region.x, push.origin[1] = c.region.y;
    push.extent[0] = c.region.width, push.extent[1] = c.region.height;
  };
  for (const OpDef& op : kOps)
    for (const FormDef& fm : kForms) {
      if (std::string_view(fm.form) == "u8") continue;
      for (const bool shared : {false, true}) {
        if (shared && (std::string_view(op.op) != "mad" || std::string_view(fm.form) != "h16")) continue;
        const std::string id = std::string("g.run.") + op.op + "." + fm.form + (shared ? ".shared" : "");
        NodeKind k = stage6(id, {port("in", display())}, {f32("p", 8)});
        if (shared) k.reuse = Reuse::Shared;
        g.kind(std::move(k));
        Implementation i;
        i.kind = i.id = id;
        i.forms = {std::string("g.") + fm.form, "", {}};
        i.exec.regional = true;
        i.exec.plan = [costed](std::span<const NodeShape> s, const PlanContext&) { return costed(texture_pass(s[0], "op")); };
        i.exec.record = [at_region, t = threads(sh::ops(), std::string(op.entry) + "_" + fm.form)](RecordContext& c) {
          gpu::Pipeline* pl = pipe(c, 0);
          with_pass(c, pl, [&](Pass& p) {
            const Value& v = c.nodes[0]->params[0];
            OpPush push{{v.f[0], v.f[1], v.f[2], v.f[3]}, {v.f[4], v.f[5], v.f[6], v.f[7]}, {}, {}, p.handle(0), p.handle(1)};
            at_region(c, push);
            dispatch(p, pl, push, groups(c.region.width, t[0]), groups(c.region.height, t[1]));
          });
        };
        g.impl(std::move(i), {{sh::ops(), std::string(op.entry) + "_" + fm.form}});
        g.line(id, id);
      }
    }
  {
    // Its radius is an enumeration of 0 to kFilterMaxRadius, refused by name otherwise (T12): its domain, which the
    // calibration sweeps whole, and at 4K radius 4 already takes 18.6 ms of the 25 ms single-dispatch ceiling.
    ParamDecl radius;
    radius.name = "radius";
    radius.type = ParamType::Enum;
    for (std::uint32_t r = 0; r <= kFilterMaxRadius; ++r) radius.values.push_back(r);
    NodeKind k = stage6("g.run.filter", {port("in", display())}, {radius});
    k.reach = [](std::span<const Value> p) { return p[0].u; };
    k.entity = EntityRule::Keep;
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.run.filter";
    i.forms = {"g.f32", "", {}};
    i.exec.regional = true;
    // Short of the row (below): its estimate scales with its reach (PLACEHOLDER, Provisional): the pointwise stages'
    // texel_ps a tap, scaled from their one tap a pixel to the filter's filter_taps(radius) taps a pixel, over its
    // pixels (the count "taps", worst row its width's), beside the same fixed term. Fixed from the kernel's loop before
    // any timing; an overestimate where the texture cache serves the window, which case (f) prints and never fails a
    // Provisional figure on.
    //
    // The reference fixture (RunCosts::Reference) declares instead the pointwise stages' one tap a pixel: NOT an
    // estimate. It is deliberately below the kernel's time (the taps figure is the honest one), so that the time rule
    // never cuts the whole-extent oracle, graph-check's standing oracle (below-package design, section 4.6), and the
    // oracle runs the same kernels whole. A long single dispatch is accepted for the oracle alone: the 4K radius-4
    // filter measured up to 18.7 ms validated on the mini (2026-12-14), under dispatch_ns's 25 ms ceiling, and
    // reference_run (arms.h; graph-check's Runs, graph-cost's BandedAgainstWhole) asserts the oracle lowered no run and
    // no time cut, and times each of its dispatches against that ceiling. No production implementation may copy the
    // pattern; the fixture exists only in check's test world, so Plan::provisional_costs never meets it in a production
    // plan. Provisional, the only tag short of Calibrated.
    //
    // CALIBRATION HOOK. graph-cost-calibrate-filter (cost_runs.cpp, GraphCost.CalibrateFilter) fits the row on the
    // stamp-free form (calibrate.h): fixed+taps+texels+depth (calibrate_filter_fit.h), depth the per-dispatch count of
    // taps a texel (2, 10, 26, 50 and 82 at radius 0 to 4). RunCosts::Sweep is the sweep's own form: the Taps
    // placeholder with the texel count at 0 ps beside it, so a run's columns carry texels too. The placeholder forms
    // carry depth at 0 ps, Provisional. The kind's domain is radius 0 to 4 (kFilterMaxRadius, refused above), and the
    // sweep takes every radius in it.
    //
    // THE ROW (apple_tile only, declared Taps table): Calibrated on the guarded v3 sweep and production chains,
    // run 20261217-115209-c12-n3-gate-resit-90088820c-748e5de-18245. These prices hold only inside the swept
    // ranges of fixed (one dispatch a chunk) and depth (2 to 82 taps a texel per dispatch), which trade against
    // each other near-collinearly on the growing shapes. Do not extrapolate the individual coefficients.
    // The row carries the measured per-chunk limits and the run's 1 to 128 dispatches. A chunk above a limit
    // takes the larger of this estimate and the Taps placeholder, Provisional; a run above its bound gets no
    // envelope verdict. The explicit, reference, sweep and non-Apple forms keep their provisional prices.
    const bool row = declared && costs == RunCosts::Taps;
    i.exec.plan = [texel, costs, row, candidate = std::move(candidate)](std::span<const NodeShape> s, const PlanContext& ctx) {
      Fragment f = texture_pass(s[0], "filter", gpu::kPassNoAddress);
      for (PassTemplate& p : f.passes)
        if (p.cost) {
          if (candidate) {
            p.cost = candidate;
            continue;
          }
          if (row && ctx.device_class == gpu::DeviceClass::AppleTile) {
            // Outside the swept ranges: this row's own choice, today's Taps placeholder for the same pass (the
            // texels term, which that form does not price, at 0).
            p.cost->provisional =
                Cost::Terms{p.cost->fixed,
                            p.cost->unit,
                            {{std::string("taps"), texel}, {std::string(kTexels), {}}, {std::string("depth"), {}}}};
            p.cost->fixed = Cost::Fs::fs(4'972'639'227);
            p.cost->unit = {};
            p.cost->counts = {{"taps", Cost::Fs::fs(20'977)}, {std::string(kTexels), Cost::Fs::fs(161'607)},
                               {"depth", Cost::Fs::fs(132'995'634)}};
            p.cost->swept = {{"fixed", 1, 1},
                             {"taps", 320, 680'140'800},
                             {std::string(kTexels), 160, 8'294'400},
                             {"depth", 2, 82}};
            p.cost->swept_run = Cost::RunRange{1, 128};
            p.cost->provenance = Cost::Provenance::Calibrated;
            continue;
          }
          p.cost->counts = {{costs == RunCosts::Reference ? std::string(kTexels) : std::string("taps"), texel}};
          if (costs == RunCosts::Sweep) p.cost->counts.push_back({std::string(kTexels), {}});
          if (costs != RunCosts::Reference) p.cost->counts.push_back({std::string("depth"), {}});
          p.cost->provenance = Cost::Provenance::Provisional;
        }
      return f;
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      const std::uint64_t taps = filter_taps(c.nodes[0]->params[0].u);
      // depth: a thread's serial loop, its taps a texel, which each dispatch pays again (a chunk too small to fill the
      // GPU is timed by it, not by its pixels).
      z.counts = {{"taps", taps * c.width * c.height, taps * c.width}, {"depth", taps, taps, true}};
      return z;
    };
    i.exec.record = [at_region, t = threads(sh::pkg_filter(), "csFrameFilter")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const std::uint32_t radius = c.nodes[0]->params[0].u;
        PackagePush<MaxFilterParams> push{{}, {}, {c.width, c.height}, node_seed(c.nodes[0]->hash), radius,
                                          {std::int32_t(radius), 0}, p.handle(1), p.handle(0)};
        at_region(c, push);
        dispatch(p, pl, push, groups(c.region.width, t[0]), groups(c.region.height, t[1]));
      });
    };
    g.impl(std::move(i), {{sh::pkg_filter(), "csFrameFilter"}});
    g.line("g.run.filter", "g.run.filter");
  }
  {
    g.kind(stage6("g.run.cpu", {port("in", display())}, {f32("p", 8)}));
    Implementation i;
    i.kind = i.id = "g.run.cpu";
    i.forms = {"g.f32", "", {}};
    i.exec.regional = true;
    i.exec.plan = [costed](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      SlotTemplate values;
      values.role = "operands";
      values.kind = gpu::SlotKind::Bytes;
      values.memory = gpu::Memory::Stream;
      f.slots = {values};
      f.passes = {pass("op", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.cpu = true;
      return costed(f);
    };
    i.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.slots = {32};
      return s;
    };
    i.exec.cpu = [](const CpuContext& c) {
      if (c.stream.empty() || c.stream[0].size() < 32) return;
      std::memcpy(c.stream[0].data(), c.nodes[0]->params[0].f.data(), 32);
    };
    i.exec.record = [at_region, t = threads(sh::run_ops(), "csMadStream_f32")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        StreamOpPush push{p.address(1), {}, {}, p.handle(0), p.handle(2)};
        at_region(c, push);
        dispatch(p, pl, push, groups(c.region.width, t[0]), groups(c.region.height, t[1]));
      });
    };
    g.impl(std::move(i), {{sh::run_ops(), "csMadStream_f32"}});
    g.line("g.run.cpu", "g.run.cpu");
  }
  // A Records table and its regional reader (the Records case of the runs' oracle arm). g.rec.table (stage 1, {p: 8
  // floats}): its CPU work puts p in a stream slot, copied into its product, a table of two 16-byte records (form
  // g.rec16). g.run.rec ({in, table}): g.run.cpu's kernel with its operands read from the table, by address: inside a
  // run it reads its table whole in every band.
  {
    Component rows;
    rows.name = "rows";
    rows.kind = gpu::SlotKind::Bytes;
    rows.record_bytes = 16;
    g.form({"g.rec16", {rows}, "", false});
    const ProductType table{Domain::Data, Structure::Records, Coverage::None, {}};
    NodeKind k;
    k.id = "g.rec.table";
    k.stage = Stage::Data;
    k.params = {f32("p", 8)};
    k.output = fixed(table);
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = "g.rec.table";
    i.forms = {"g.rec16", "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      SlotTemplate values;
      values.role = "values";
      values.kind = gpu::SlotKind::Bytes;
      values.memory = gpu::Memory::Stream;
      f.slots = {values};
      f.passes = {pass("upload", gpu::PassKind::Copy, {use(SlotRef::own(0), R, kCopy), use(SlotRef::output(), W, kCopy)})};
      f.cpu = true;
      return f;
    };
    i.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<std::uint64_t>>{{32}}; };
    i.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.slots = {32};
      return s;
    };
    i.exec.cpu = [](const CpuContext& c) {
      if (c.stream.empty() || c.stream[0].size() < 32) return;
      std::memcpy(c.stream[0].data(), c.nodes[0]->params[0].f.data(), 32);
    };
    i.exec.record = [](RecordContext& c) { c.list.copy(c.pass, 0, 0, 32); };
    g.impl(std::move(i), {});
    g.line("g.rec.table", "g.rec.table");

    g.kind(stage6("g.run.rec", {port("in", display()), port("table", table)}, {}));
    Implementation u;
    u.kind = u.id = "g.run.rec";
    u.forms = {"g.f32", "", {{}, {"g.rec16"}}};
    u.exec.regional = true;
    u.exec.plan = [costed](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("op", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), R, kC), use(SlotRef::input(1), R, kC), use(SlotRef::output(), W, kC)})};
      return costed(f);
    };
    u.exec.record = [at_region, t = threads(sh::run_ops(), "csMadStream_f32")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        StreamOpPush push{p.address(1), {}, {}, p.handle(0), p.handle(2)};
        at_region(c, push);
        dispatch(p, pl, push, groups(c.region.width, t[0]), groups(c.region.height, t[1]));
      });
    };
    g.impl(std::move(u), {{sh::run_ops(), "csMadStream_f32"}});
    g.line("g.run.rec", "g.run.rec");
  }
}

namespace rsh = palladion::graph::rshaders;
namespace dpush = palladion::graph::rshaders::push::defined;
namespace tpush = palladion::graph::rshaders::push::table;
namespace apush = palladion::graph::rshaders::push::absent;
namespace hpush = palladion::graph::rshaders::push::holds;

namespace {

struct InkPush {
  std::uint64_t tiles, pixels;
  std::uint32_t count, seed;
};
static_assert(sizeof(InkPush) == dpush::gInk::size && offsetof(InkPush, pixels) == dpush::gInk::offset::pixels &&
              offsetof(InkPush, seed) == dpush::gInk::offset::seed);
struct InkedPush {
  std::uint64_t tiles, pixels;
  std::uint32_t extent[2], count, careless;
  std::uint64_t input, output;
};
static_assert(sizeof(InkedPush) == dpush::gInked::size && offsetof(InkedPush, pixels) == dpush::gInked::offset::pixels &&
              offsetof(InkedPush, careless) == dpush::gInked::offset::careless &&
              offsetof(InkedPush, output) == dpush::gInked::offset::output);
/// A row of g.sum's table: the head, then a handle a picture.
struct RowHead {
  std::uint32_t first, texels, pictures, bias;
};
struct PicturesPush {
  std::uint64_t head, pictures;
  std::uint32_t width, pad;
  std::uint64_t output;
};
static_assert(sizeof(PicturesPush) == tpush::gPictures::size &&
              offsetof(PicturesPush, pictures) == tpush::gPictures::offset::pictures &&
              offsetof(PicturesPush, width) == tpush::gPictures::offset::width &&
              offsetof(PicturesPush, output) == tpush::gPictures::offset::output);
struct PanePush {
  std::uint64_t glass, report;
  std::uint32_t count, seed;
};
static_assert(sizeof(PanePush) == apush::gPane::size && offsetof(PanePush, report) == apush::gPane::offset::report &&
              offsetof(PanePush, seed) == apush::gPane::offset::seed);
struct PanedPush {
  std::uint64_t glass;
  std::uint32_t extent[2], pane, pad;
  std::uint64_t input, output;
};
static_assert(sizeof(PanedPush) == apush::gPaned::size && offsetof(PanedPush, pane) == apush::gPaned::offset::pane &&
              offsetof(PanedPush, input) == apush::gPaned::offset::input &&
              offsetof(PanedPush, output) == apush::gPaned::offset::output);
struct ColoursPush {
  std::uint64_t colours;
  std::uint32_t count, seed;
};
static_assert(sizeof(ColoursPush) == hpush::gColours::size && offsetof(ColoursPush, seed) == hpush::gColours::offset::seed);
struct HandOnPush {
  std::uint64_t table, at;
};
static_assert(sizeof(HandOnPush) == hpush::gPoint::size && offsetof(HandOnPush, at) == hpush::gPoint::offset::at);
struct FollowPush {
  std::uint64_t table, second;
  std::uint32_t extent[2];
  std::uint64_t input, output;
};
static_assert(sizeof(FollowPush) == hpush::gFollow::size && offsetof(FollowPush, second) == hpush::gFollow::offset::second &&
              offsetof(FollowPush, input) == hpush::gFollow::offset::input && offsetof(FollowPush, output) == hpush::gFollow::offset::output);

}  // namespace

void register_lifetime(Registry& r) {
  Reg g{r, {}};
  const auto kinds = sh::kinds();
  // g.lifetime and g.lifetime.false: a picture through own scratch declared lifetime-local (SlotTemplate::
  // lifetime_local): "stage" writes the picture's records into it whole, "touch" writes them again under a ReadWrite
  // use, "unstage" reads them back into the output. Two in one unit share the scratch under reuse. g.lifetime.false is
  // the per-lifetime fill's negative control: its declaration is false, since "stage" and "touch" skip the last record,
  // which "unstage" reads, so its output's last texel is whatever the slot held before its lifetime.
  for (const bool lie : {false, true}) {
    const std::string id = lie ? "g.lifetime.false" : "g.lifetime";
    g.kind(stage6(id, {port("in", display())}, {}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      SlotTemplate staging;
      staging.role = "staging";
      staging.lifetime_local = true;
      f.slots = {staging};
      f.passes = {pass("stage", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                  pass("touch", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), Access::ReadWrite, kC)}),
                  pass("unstage", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      return f;
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {std::uint64_t(c.width) * c.height * 16};
      return s;
    };
    i.exec.record = [lie, to = threads_1d(kinds, "csToBytes"), from = threads_1d(kinds, "csFromBytes")](RecordContext& c) {
      const bool back = c.template_index == 2;
      gpu::Pipeline* pl = pipe(c, back ? 1 : 0);
      with_pass(c, pl, [&](Pass& p) {
        const std::uint32_t n = c.width * c.height, t = back ? from[0] : to[0];
        const std::uint32_t written = back || !lie ? n : n - 1;
        RecordsPush push = back ? RecordsPush{p.address(0), c.width, 0, n, 0, 0, p.handle(1)}
                                : RecordsPush{p.address(1), c.width, 0, written, 0, p.handle(0), 0};
        dispatch(p, pl, push, groups(written, pl->groupThreads() == t ? t : 0));
      });
    };
    g.impl(std::move(i), {{kinds, "csToBytes"}, {kinds, "csFromBytes"}});
    g.line(id, id);
  }
  // g.cutstage: a picture through own scratch written by one whole Write that the time rule cuts (CutAxis over
  // "records", the picture's texels, finest 64; 1 us and 10 ns a record), each chunk writing its records' range, then
  // read back whole. Not declared: two in one unit share the scratch under the cut-Write rule. g.cutstage.uneven: the same
  // kernels, priced as if a sixteenth of the records, in one place, were kDense times as dear as each other one, which it
  // says by running totals (Count::prefix), so that its chunks differ in length.
  for (const bool uneven : {false, true}) {
    const std::string id = uneven ? "g.cutstage.uneven" : "g.cutstage";
    g.kind(stage6(id, {port("in", display())}, {}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [uneven](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      SlotTemplate staging;
      staging.role = "staging";
      f.slots = {staging};
      f.passes = {pass("stage", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                  pass("unstage", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(uneven ? 0 : 10'000'000), {}};
      if (uneven) f.passes[0].cost->counts = {{"work", Cost::Fs::fs(10'000'000)}};
      f.passes[0].cut = CutAxis{"records", 64, std::nullopt};
      return f;
    };
    i.exec.sizes = [uneven](const SizeContext& c) {
      Sizes s;
      const std::uint64_t n = std::uint64_t(c.width) * c.height;
      s.counts = {{"records", n, std::nullopt}};
      if (uneven) {
        constexpr std::uint64_t kDense = 20;
        const std::uint64_t first = n / 3, last = first + n / 16;
        std::vector<Count::Upto> totals;
        for (std::uint64_t r = 0, total = 0; r < n; ++r) totals.push_back({r + 1, total += r >= first && r < last ? kDense : 1});
        s.counts.push_back({"work", totals.back().total, kDense});
        if (c.dispatch_bound_ps) s.counts.back().prefix = std::make_shared<const std::vector<Count::Upto>>(std::move(totals));
      }
      s.slots = {n * 16};
      return s;
    };
    i.exec.record = [to = threads_1d(kinds, "csToBytes"), from = threads_1d(kinds, "csFromBytes")](RecordContext& c) {
      const bool back = c.template_index == 1;
      gpu::Pipeline* pl = pipe(c, back ? 1 : 0);
      with_pass(c, pl, [&](Pass& p) {
        const std::uint32_t n = c.width * c.height, t = back ? from[0] : to[0];
        // A chunk writes records [begin, end): its words from begin's, each record 16 bytes.
        const std::uint32_t first = back ? 0 : std::uint32_t(c.chunk.begin);
        const std::uint32_t count = back ? n : std::uint32_t((c.chunk.count > 1 ? c.chunk.end : n) - first);
        RecordsPush push = back ? RecordsPush{p.address(0), c.width, 0, n, 0, 0, p.handle(1)}
                                : RecordsPush{p.address(1) + std::uint64_t(first) * 16, c.width, first, count, 0,
                                              p.handle(0), 0};
        dispatch(p, pl, push, groups(count, pl->groupThreads() == t ? t : 0));
      });
    };
    g.impl(std::move(i), {{kinds, "csToBytes"}, {kinds, "csFromBytes"}});
    g.line(id, id);
  }
  // g.tiles: 16x16 tiles, `pixels` (whole tiles, so more than the picture) defined only where `tiles` marks one stored.
  Component pixels = records("pixels", 16, gpu::Memory::Scratch);
  pixels.defined_by = "tiles";
  g.form({"g.tiles", {pixels, records("tiles", 16, gpu::Memory::Scratch)}, "exact", false});
  const auto defined = rsh::defined();
  const auto count = [](std::uint32_t w, std::uint32_t h) { return groups(w, 16) * groups(h, 16); };
  // g.ink {seed}: leaves the pixels of the empty tiles unwritten.
  {
    g.kind(stage6("g.ink", {}, {u32("seed")}));
    Implementation i;
    i.kind = i.id = "g.ink";
    i.forms = {"g.tiles", "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("ink", gpu::PassKind::Compute,
                      {use(SlotRef::output(Port::Main, 0), W, kC), use(SlotRef::output(Port::Main, 1), W, kC)}));
    };
    i.exec.outputs = [count](const SizeContext& c) {
      const std::uint64_t n = count(c.width, c.height);
      return std::vector<std::vector<std::uint64_t>>{{n * 256 * 16, n * 16}};
    };
    i.exec.record = [count, t = threads_1d(defined, "csInk")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const std::uint32_t n = count(c.width, c.height);
        InkPush push{p.address(1), p.address(0), n, c.nodes[0]->params[0].u};
        dispatch(p, pl, push, groups(n * 256, t[0]));
      });
    };
    g.impl(std::move(i), {{defined, "csInk"}});
    g.line("g.ink", "g.ink");
  }
  for (const bool careless : {false, true}) {
    const std::string id = careless ? "g.inked.false" : "g.inked";
    g.kind(stage6(id, {port("in", display()), port("ink", display())}, {}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {{"g.f32"}, {"g.tiles"}}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      return one(pass("inked", gpu::PassKind::Compute,
                      {use(SlotRef::input(0), R, kC), use(SlotRef::input(1, 0, 0), R, kC),
                       use(SlotRef::input(1, 0, 1), R, kC), use(SlotRef::output(), W, kC)}));
    };
    i.exec.record = [careless, count, t = threads(defined, "csInked")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        InkedPush push{p.address(2), p.address(1), {c.width, c.height}, count(c.width, c.height), careless,
                       p.handle(0), p.handle(3)};
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
    g.impl(std::move(i), {{defined, "csInked"}});
    g.line(id, id);
  }
  // g.sum and g.sum.false: the pictures of a list added up, by one Write the time rule cuts like g.cutstage's. What a
  // chunk covers and which pictures it reads are in its row of the pass's table (PassTemplate::table) alone.
  const auto table = rsh::table();
  for (const bool careless : {false, true}) {
    const std::string id = careless ? "g.sum.false" : "g.sum";
    PortDecl pictures = port("pictures", display());
    pictures.list = true;
    g.kind(stage6(id, {pictures}, {}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {{"g.f32"}}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      SlotTemplate rows;
      rows.role = "table";
      rows.memory = gpu::Memory::Stream;
      f.slots = {rows};
      PassTemplate p = pass("sum", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)});
      for (std::size_t k = 0; k < s[0].inputs[0].size(); ++k) p.uses.push_back(use(SlotRef::input(0, std::int32_t(k)), R, kC));
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000), {}};
      p.cut = CutAxis{"records", 64, std::nullopt};
      p.table = 0;
      f.passes = {p};
      return f;
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.counts = {{"records", std::uint64_t(c.width) * c.height, std::nullopt}};
      s.slots = {sizeof(RowHead) + 8 * c.nodes[0]->inputs[0].size()};
      return s;
    };
    i.exec.record = [careless, t = threads_1d(table, "csPictures")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const TableRow row = c.table(*p.e);
        const std::uint32_t n = c.width * c.height, first = std::uint32_t(c.chunk.begin);
        const std::uint32_t texels = std::uint32_t(c.chunk.count > 1 ? c.chunk.end : n) - first;
        const std::uint32_t many = std::uint32_t(c.uses.size() - 2);
        if (row.bytes.size() < sizeof(RowHead) + 8 * many) return;
        const RowHead head{first, texels, many, 0};
        std::memcpy(row.bytes.data(), &head, careless ? offsetof(RowHead, bias) : sizeof head);
        for (std::uint32_t k = 0; k < many; ++k) {
          const std::uint64_t h = p.handle(2 + k);
          std::memcpy(row.bytes.data() + sizeof head + 8 * k, &h, 8);
        }
        dispatch(p, pl, PicturesPush{row.address, row.address + sizeof head, c.width, 0, p.handle(1)},
                 groups(texels, t[0]));
      });
    };
    g.impl(std::move(i), {{table, "csPictures"}});
    g.line(id, id);
  }
  // g.pane {seed, pane}: a pane, made by a pass of its own and judged on its report, over the picture. A frame whose
  // `pane` is 0 has neither slot (Sizes::absent). g.pane.never declares neither, and passes the picture on.
  const auto absent = rsh::absent();
  for (const bool declares : {true, false}) {
    const std::string id = declares ? "g.pane" : "g.pane.never";
    g.kind(stage6(id, {port("in", display())}, {u32("seed"), u32("pane")}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [declares](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      PassTemplate over = pass("over", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)});
      if (declares) {
        f.slots.resize(2);
        f.slots[0].role = "glass";
        f.slots[1].role = "report";
        f.slots[1].memory = gpu::Memory::Readback;
        f.passes = {pass("make", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC), use(SlotRef::own(1), W, kC)})};
        f.judged = {{"pane", {1}}};
        over.uses.push_back(use(SlotRef::own(0), R, kC));
      }
      f.passes.push_back(std::move(over));
      return f;
    };
    i.exec.sizes = [declares](const SizeContext& c) {
      Sizes s;
      if (!declares) return s;
      s.slots = {std::uint64_t(c.width) * c.height * 16, 16};
      if (!c.nodes[0]->params[1].u) s.absent = {0, 1};
      return s;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>>) { return Judgement{}; };
    i.exec.record = [pane = threads_1d(absent, "csPane"), over = threads(absent, "csPaned")](RecordContext& c) {
      const bool makes = c.tmpl.name == "make";
      gpu::Pipeline* pl = pipe(c, makes ? 0 : 1);
      with_pass(c, pl, [&](Pass& p) {
        const std::uint32_t n = c.width * c.height;
        if (makes) return dispatch(p, pl, PanePush{p.address(0), p.address(1), n, c.nodes[0]->params[0].u}, groups(n, pane[0]));
        dispatch(p, pl, PanedPush{p.address(2), {c.width, c.height}, p.has(2), 0, p.handle(0), p.handle(1)},
                 groups(c.width, over[0]), groups(c.height, over[1]));
      });
    };
    g.impl(std::move(i), {{absent, "csPane"}, {absent, "csPaned"}});
    g.line(id, id);
  }
  // g.colours, and g.led with its variants: a list of colours that "follow" finds by the address in the slot `table`. Its last
  // pass that names it is "point"; "second" then begins a slot of the same size.
  const auto holds = rsh::holds();
  const auto colours = [t = threads_1d(holds, "csColours")](RecordContext& c, Pass& p, gpu::Pipeline* pl, std::size_t to, std::uint32_t seed) {
    const std::uint32_t n = c.width * c.height;
    dispatch(p, pl, ColoursPush{p.address(to), n, seed}, groups(n, t[0]));
  };
  {
    g.kind(stage6("g.colours", {}, {u32("seed")}));
    Implementation i;
    i.kind = i.id = "g.colours";
    i.forms = {"g.f32b", "", {}};
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) { return one(pass("make", gpu::PassKind::Compute, {use(SlotRef::output(), W, kC)})); };
    i.exec.record = [colours](RecordContext& c) {
      with_pass(c, pipe(c, 0), [&](Pass& p) { colours(c, p, pipe(c, 0), 0, c.nodes[0]->params[0].u); });
    };
    g.impl(std::move(i), {{holds, "csColours"}});
    g.line("g.colours", "g.colours");
  }
  for (const bool input : {false, true})
    for (const bool says : {true, false}) {
      const std::string id = std::string("g.led") + (input ? ".input" : "") + (says ? "" : ".false");
      std::vector<PortDecl> ports{port("in", display())};
      if (input) ports.push_back(port("first", display()));
      g.kind(stage6(id, std::move(ports), {u32("seed")}));
      Implementation i;
      i.kind = i.id = id;
      i.forms = {"g.f32", "", {{"g.f32"}}};
      if (input) i.forms.inputs.push_back({"g.f32b"});
      enum : std::uint32_t { Table, Second, First };
      i.exec.plan = [input, says](std::span<const NodeShape>, const PlanContext&) {
        Fragment f;
        for (const char* role : {"table", "second", "first"}) {
          if (input && role == std::string("first")) continue;
          f.slots.emplace_back().role = role;
          f.slots.back().lifetime_local = true;
        }
        const SlotRef first = input ? SlotRef::input(1) : SlotRef::own(First);
        if (!input) f.passes.push_back(pass("first", gpu::PassKind::Compute, {use(first, W, kC)}));
        f.passes.push_back(pass("point", gpu::PassKind::Compute, {use(first, R, kC), use(SlotRef::own(Table), W, kC)}));
        f.passes.push_back(pass("second", gpu::PassKind::Compute, {use(SlotRef::own(Second), W, kC)}));
        f.passes.push_back(pass("follow", gpu::PassKind::Compute, {use(SlotRef::own(Table), R, kC), use(SlotRef::own(Second), R, kC),
                                                                 use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)}));
        if (says) f.holds = {{SlotRef::own(Table), {first}}};
        return f;
      };
      i.exec.sizes = [input](const SizeContext& c) {
        Sizes s;
        const std::uint64_t bytes = std::uint64_t(c.width) * c.height * 16;
        s.slots = {16, bytes};
        if (!input) s.slots.push_back(bytes);
        return s;
      };
      i.exec.record = [colours, t = threads(holds, "csFollow")](RecordContext& c) {
        const std::string& name = c.tmpl.name;
        gpu::Pipeline* pl = pipe(c, name == "point" ? 1 : name == "follow" ? 2 : 0);
        with_pass(c, pl, [&](Pass& p) {
          const std::uint32_t seed = c.nodes[0]->params[0].u;
          if (name == "point") dispatch(p, pl, HandOnPush{p.address(1), p.address(0)}, 1);
          else if (name == "follow") dispatch(p, pl, FollowPush{p.address(0), p.address(1), {c.width, c.height}, p.handle(2), p.handle(3)}, groups(c.width, t[0]), groups(c.height, t[1]));
          else colours(c, p, pl, 0, name == "first" ? seed : seed + 1);
        });
      };
      g.impl(std::move(i), {{holds, "csColours"}, {holds, "csPoint"}, {holds, "csFollow"}});
      g.line(id, id);
    }
}

std::array<float, 4> colour_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t seed) {
  const std::uint32_t h = mix(y * width + x, seed, 0x5D, 0);
  const auto q8 = [h](int shift) { return float(h >> shift & 255) / 256.0f; };
  return {q8(0), q8(8), q8(16), q8(24)};
}

std::array<float, 4> pane_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t seed) {
  const std::uint32_t h = mix(y * width + x, seed, 0x6A, 0);
  const auto q8 = [h](int shift) { return float(h >> shift & 255) / 256.0f; };
  return {q8(0), q8(8), q8(16), q8(24)};
}

std::array<float, 4> ink_texel(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t seed) {
  const std::uint32_t tile = y / 16 * ((width + 15) / 16) + x / 16;
  if (mix(tile, seed, 0x71E5, 0) & 7) return {};
  const std::uint32_t h = mix(tile * 256 + y % 16 * 16 + x % 16, seed, 0x1B, 0);
  const auto q8 = [h](int shift) { return float(h >> shift & 255) / 256.0f; };
  return {q8(0), q8(8), q8(16), q8(24)};
}

// ---- The recycle arm's kinds (register_recycle) -------------------------------------------------------------------

namespace {

namespace rpush = palladion::graph::rshaders::push::recycle;

struct ViewPush {
  std::uint32_t extent[2], first, count, seed, pad, needed_origin[2], needed_extent[2];
  std::uint64_t ow, s, edge, depth;
};
static_assert(sizeof(ViewPush) == rpush::gView::size && offsetof(ViewPush, ow) == rpush::gView::offset::ow &&
              offsetof(ViewPush, needed_origin) == rpush::gView::offset::neededOrigin &&
              offsetof(ViewPush, needed_extent) == rpush::gView::offset::neededExtent &&
              offsetof(ViewPush, depth) == rpush::gView::offset::depth);
struct ResolvePush {
  std::uint64_t store, report;
  std::uint32_t words, seed, demand, pad;
};
static_assert(sizeof(ResolvePush) == rpush::gResolve::size && offsetof(ResolvePush, demand) == rpush::gResolve::offset::demand);
struct FoldPush {
  std::uint64_t store;
  std::uint32_t origin[2], extent[2], width, store_words, flags, pad, read_origin[2], read_extent[2];
  std::uint64_t ow, s, edge, depth, acc, output;
};
static_assert(sizeof(FoldPush) == rpush::gFold::size && offsetof(FoldPush, flags) == rpush::gFold::offset::flags &&
              offsetof(FoldPush, read_origin) == rpush::gFold::offset::readOrigin &&
              offsetof(FoldPush, read_extent) == rpush::gFold::offset::readExtent &&
              offsetof(FoldPush, ow) == rpush::gFold::offset::ow && offsetof(FoldPush, output) == rpush::gFold::offset::output);
struct SumPush {
  std::uint32_t origin[2], extent[2], count, flags, pad[2];
  std::uint64_t terms[8], acc, output;
};
static_assert(sizeof(SumPush) == rpush::gSum::size && offsetof(SumPush, count) == rpush::gSum::offset::count &&
              offsetof(SumPush, terms) == rpush::gSum::offset::t0 && offsetof(SumPush, acc) == rpush::gSum::offset::acc &&
              offsetof(SumPush, output) == rpush::gSum::offset::output);
struct PointPush {
  std::uint32_t origin[2], extent[2];
  float gain, bias;
  std::uint32_t pad0, pad1;
  std::uint64_t input, output;
};
static_assert(sizeof(PointPush) == rpush::gPoint::size && offsetof(PointPush, input) == rpush::gPoint::offset::input);

/// The rectangle a pass covers: its region (a regional pass's band, or rows the time rule cut), else the whole frame.
std::pair<std::array<std::uint32_t, 2>, std::array<std::uint32_t, 2>> covered(const RecordContext& c) {
  if (c.region.width && c.region.height) return {{c.region.x, c.region.y}, {c.region.width, c.region.height}};
  return {{0, 0}, {c.width, c.height}};
}

}  // namespace

std::uint32_t recycle_view_seed(std::uint32_t step) { return mix(step, 0x7EC7u, 0, 0); }

Region recycle_read(std::uint32_t step, std::uint32_t width, std::uint32_t height) {
  if (step == 0) return {0, 0, width, height};
  if (step == 1) return {};
  return {3 * step, 2 * step, 24, 17 + step};  // inside 64 by 64 up to step 13
}

Region recycle_stated(std::uint32_t step, std::uint32_t width, std::uint32_t height) {
  const Region r = recycle_read(step, width, height);
  if (!r.width || !r.height) return r;
  return {r.x + 2, r.y, r.width - 5, r.height - 4};
}

void register_recycle(Registry& r, bool declare, RecycleReads reads, bool shared) {
  Reg g{r, {}};
  const auto module = rsh::recycle();
  register_engine_forms(r);
  // g.rview and g.rview.cut {step, demand}: y10.v1 written whole by "render" (its four textures; the cut kind's render is
  // heavy, 50 ns a pixel, and cut on its own axis "pixels", whose chunks cover the frame exactly) and "resolve" (the
  // store, whose records are the capacity "store", and the judged report: `demand` where it exceeds the store's records).
  for (const bool cut : {false, true}) {
    const std::string id = cut ? "g.rview.cut" : "g.rview";
    NodeKind k = stage6(id, {}, {u32("step"), u32("demand")});
    if (shared) k.reuse = Reuse::Shared;
    g.kind(std::move(k));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {kY10, "", {}};
    i.exec.plan = [declare, cut](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      SlotTemplate report;
      report.role = "report";
      report.memory = gpu::Memory::Readback;
      f.slots = {report};
      std::vector<UseTemplate> render;
      for (std::uint32_t k = 0; k < 4; ++k) render.push_back(use(SlotRef::output(Port::Main, k), W, kC));
      PassTemplate p0 = pass("render", gpu::PassKind::Compute, std::move(render));
      const std::uint64_t fs = cut ? 50'000'000 : 2'000'000;
      p0.cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(cut ? fs : 0), {{"pixels", Cost::Fs::fs(cut ? 0 : fs)}}};
      if (cut) p0.cut = CutAxis{"pixels", 1, std::nullopt};
      PassTemplate p1 = pass("resolve", gpu::PassKind::Compute,
                             {use(SlotRef::output(Port::Main, 4), W, kC), use(SlotRef::own(0), W, kC)});
      p1.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes = {std::move(p0), std::move(p1)};
      f.judged = {{"store", {0}}};
      f.capacities = {"store"};
      f.recyclable = declare;
      return f;
    };
    i.exec.outputs = [](const SizeContext& c) {
      const std::uint64_t px = std::uint64_t(c.width) * c.height;
      return std::vector<std::vector<std::uint64_t>>{{0, 0, 0, 0, c.learned[0].value_or(std::max<std::uint64_t>(px / 16, 1)) * 64}};
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {16};
      s.counts = {{"pixels", std::uint64_t(c.width) * c.height, std::nullopt}};
      return s;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      std::uint32_t demand = 0;
      if (!words.empty() && words[0].size() >= 4) std::memcpy(&demand, words[0].data(), 4);
      if (demand) j.overflowed(0, demand);
      return j;
    };
    i.exec.record = [view = threads_1d(module, "csView"), resolve = threads_1d(module, "csResolve")](RecordContext& c) {
      const std::uint32_t step = c.nodes[0]->params[0].u, seed = recycle_view_seed(step);
      if (c.template_index == 0) {
        gpu::Pipeline* pl = pipe(c, 0);
        with_pass(c, pl, [&](Pass& p) {
          const std::uint32_t n = c.width * c.height;
          const std::uint32_t first = c.chunk.count > 1 ? std::uint32_t(c.chunk.begin) : 0;
          const std::uint32_t count = c.chunk.count > 1 ? std::uint32_t(c.chunk.end - c.chunk.begin) : n;
          ViewPush push{{c.width, c.height}, first, count, seed, 0, {c.needed.x, c.needed.y},
                        {c.needed.width, c.needed.height}, p.handle(0), p.handle(1), p.handle(2), p.handle(3)};
          dispatch(p, pl, push, groups(count, pl->groupThreads() == view[0] ? view[0] : 0));
        });
        return;
      }
      gpu::Pipeline* pl = pipe(c, 1);
      with_pass(c, pl, [&](Pass& p) {
        const std::uint32_t words = std::uint32_t(p.bytes(0) / 4), records = std::uint32_t(p.bytes(0) / 64);
        const std::uint32_t demand = c.nodes[0]->params[1].u;
        ResolvePush push{p.address(0), p.address(1), words, seed, demand > records ? demand : 0, 0};
        dispatch(p, pl, push, groups(std::max(words, 4u), pl->groupThreads() == resolve[0] ? resolve[0] : 0));
      });
    };
    g.impl(std::move(i), {{module, "csView"}, {module, "csResolve"}});
    g.line(id, id);
  }
  // g.rfold (regional): per step k a pass "fold.k" reading view k's five components and the accumulator (written at
  // step 0), the picture written at the last step. g.rfold.acc: one pass on the Step axis accumulating into the picture.
  // Both sum in step order 0..k. g.rfold.4 and g.rfold.8: that many views a pass (the last pass, what is left), "fold.b"
  // writing each view's term to a scratch texture of its own, "sum.b" adding them to the accumulator in step order.
  PortDecl views = port("views", display());
  views.list = true;
  for (const std::uint32_t batch : {4u, 8u}) {
    const std::string id = "g.rfold." + std::to_string(batch);
    g.kind(stage6(id, {views}, {}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {{kY10}}};
    i.exec.regional = true;
    i.exec.plan = [batch](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {{"acc", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA32Float, kTexUsage}};
      for (std::uint32_t k = 0; k < batch; ++k)
        f.slots.push_back({"term." + std::to_string(k), gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA32Float, kTexUsage});
      const std::uint32_t steps = std::max<std::uint32_t>(std::uint32_t(s[0].inputs[0].size()), 1);
      for (std::uint32_t first = 0; first < steps; first += batch) {
        const std::uint32_t n = std::min(batch, steps - first);
        std::vector<UseTemplate> fold, sum;
        for (std::uint32_t k = 0; k < n; ++k) {
          for (std::uint32_t c = 0; c < 5; ++c) fold.push_back(use(SlotRef::input(0, std::int32_t(first + k), c), R, kC));
          sum.push_back(use(SlotRef::own(1 + k), R, kC));
        }
        for (std::uint32_t k = 0; k < n; ++k) fold.push_back(use(SlotRef::own(1 + k), W, kC));
        sum.push_back(use(SlotRef::own(0), first ? Access::ReadWrite : W, kC));
        if (first + n == steps) sum.push_back(use(SlotRef::output(), W, kC));
        for (auto& [name, uses] : {std::pair{"fold.", &fold}, std::pair{"sum.", &sum}}) {
          PassTemplate p = pass(name + std::to_string(first / batch), gpu::PassKind::Compute, std::move(*uses));
          p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(100'000'000)}}};
          f.passes.push_back(std::move(p));
        }
      }
      return f;
    };
    if (reads == RecycleReads::Honest || reads == RecycleReads::Lying)
      i.exec.input_region = [reads](const SizeContext& c, std::uint32_t, std::uint32_t step) -> std::optional<Region> {
        return reads == RecycleReads::Lying ? recycle_stated(step, c.width, c.height)
                                            : recycle_read(step, c.width, c.height);
      };
    i.exec.record = [reads, batch, t = threads(module, "csFold"), st = threads(module, "csSum")](RecordContext& c) {
      const std::uint32_t first = c.template_index / 2 * batch;
      const std::uint32_t n = std::min(batch, std::uint32_t(c.nodes[0]->inputs[0].size()) - first);
      const auto [origin, extent] = covered(c);
      if (c.template_index % 2) {
        gpu::Pipeline* pl = pipe(c, 1);
        with_pass(c, pl, [&](Pass& p) {
          const bool last = p.has(n + 1);
          SumPush push{{origin[0], origin[1]}, {extent[0], extent[1]}, n, (first ? 0u : 1u) | (last ? 2u : 0u), {}, {},
                       p.handle(n), last ? p.handle(n + 1) : p.handle(n)};
          for (std::uint32_t k = 0; k < 8; ++k) push.terms[k] = p.handle(std::min(k, n - 1));
          dispatch(p, pl, push, groups(extent[0], st[0]), groups(extent[1], st[1]));
        });
        return;
      }
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        for (std::uint32_t k = 0; k < n; ++k) {  // each writes a term of its own
          const Region read = reads == RecycleReads::Whole ? Region{0, 0, c.width, c.height}
                                                           : recycle_read(first + k, c.width, c.height);
          const std::uint32_t u = 5 * k;
          const std::uint64_t term = p.handle(5 * n + k);
          FoldPush push{p.address(u + 4), {origin[0], origin[1]}, {extent[0], extent[1]}, c.width,
                        std::uint32_t(p.bytes(u + 4) / 4), 1u | 4u, 0, {read.x, read.y}, {read.width, read.height},
                        p.handle(u), p.handle(u + 1), p.handle(u + 2), p.handle(u + 3), term, term};
          dispatch(p, pl, push, groups(extent[0], t[0]), groups(extent[1], t[1]));
        }
      });
    };
    g.impl(std::move(i), {{module, "csFold"}, {module, "csSum"}});
    g.line(id, id);
  }
  for (const bool acc : {false, true}) {
    const std::string id = acc ? "g.rfold.acc" : "g.rfold";
    g.kind(stage6(id, {views}, {}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {{kY10}}};
    i.exec.regional = !acc;
    i.exec.plan = [acc](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      if (acc) {
        std::vector<UseTemplate> u;
        for (std::uint32_t k = 0; k < 5; ++k) u.push_back(use(SlotRef::input(0, SlotRef::kStep, k), R, kC));
        UseTemplate sum = use(SlotRef::output(), W, kC);
        sum.accumulate = true;
        u.push_back(sum);
        PassTemplate p = pass("fold", gpu::PassKind::Compute, std::move(u), Axis::Step);
        p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
        f.passes = {std::move(p)};
        return f;
      }
      f.slots = {{"acc", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA32Float, kTexUsage}};
      const std::uint32_t steps = std::max<std::uint32_t>(std::uint32_t(s[0].inputs[0].size()), 1);
      for (std::uint32_t k = 0; k < steps; ++k) {
        std::vector<UseTemplate> u;
        for (std::uint32_t c = 0; c < 5; ++c) u.push_back(use(SlotRef::input(0, std::int32_t(k), c), R, kC));
        u.push_back(use(SlotRef::own(0), k ? Access::ReadWrite : W, kC));
        if (k + 1 == steps) u.push_back(use(SlotRef::output(), W, kC));
        PassTemplate p = pass("fold." + std::to_string(k), gpu::PassKind::Compute, std::move(u));
        p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(100'000'000)}}};
        f.passes.push_back(std::move(p));
      }
      return f;
    };
    if (reads == RecycleReads::Honest || reads == RecycleReads::Lying)
      i.exec.input_region = [reads](const SizeContext& c, std::uint32_t, std::uint32_t step) -> std::optional<Region> {
        return reads == RecycleReads::Lying ? recycle_stated(step, c.width, c.height)
                                            : recycle_read(step, c.width, c.height);
      };
    i.exec.record = [acc, reads, t = threads(module, "csFold")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const auto [origin, extent] = covered(c);
        const bool first = acc ? c.repetition == 0 : c.template_index == 0;
        const bool last = !acc && p.has(6);
        const std::uint32_t store_words = std::uint32_t(p.bytes(4) / 4);
        const std::uint64_t sum = p.handle(5);
        const Region read = reads == RecycleReads::Whole
                                ? Region{0, 0, c.width, c.height}
                                : recycle_read(acc ? c.repetition : c.template_index, c.width, c.height);
        FoldPush push{p.address(4), {origin[0], origin[1]}, {extent[0], extent[1]}, c.width, store_words,
                      (first ? 1u : 0u) | (last ? 2u : 0u) | 4u, 0, {read.x, read.y}, {read.width, read.height},
                      p.handle(0), p.handle(1), p.handle(2), p.handle(3), sum, last ? p.handle(6) : sum};
        dispatch(p, pl, push, groups(extent[0], t[0]), groups(extent[1], t[1]));
      });
    };
    g.impl(std::move(i), {{module, "csFold"}});
    g.line(id, id);
  }
  // g.rsep (not regional) and g.rpost (regional) {gain}: input * gain + 1/8.
  for (const bool regional : {false, true}) {
    const std::string id = regional ? "g.rpost" : "g.rsep";
    g.kind(stage6(id, {port("in", display())}, {f32("gain")}));
    Implementation i;
    i.kind = i.id = id;
    i.forms = {"g.f32", "", {}};
    i.exec.regional = regional;
    i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      PassTemplate p = pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)});
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(1'000'000)}}};
      return one(std::move(p));
    };
    i.exec.record = [t = threads(module, "csPoint")](RecordContext& c) {
      gpu::Pipeline* pl = pipe(c, 0);
      with_pass(c, pl, [&](Pass& p) {
        const auto [origin, extent] = covered(c);
        PointPush push{{origin[0], origin[1]}, {extent[0], extent[1]}, c.nodes[0]->params[0].f[0], 0.125f, 0, 0,
                       p.handle(0), p.handle(1)};
        dispatch(p, pl, push, groups(extent[0], t[0]), groups(extent[1], t[1]));
      });
    };
    g.impl(std::move(i), {{module, "csPoint"}});
    g.line(id, id);
  }
}

void register_fit(Registry& r) {
  Reg g{r, {}};
  NodeKind k;
  k.id = "g.fit";
  k.stage = Stage::Data;
  k.params = {u32("seed"), u32("load")};  // the seed first, as g.field's members read it
  k.output = fixed(data());
  g.kind(std::move(k));
  const auto promised = [](const Node* n) {
    return std::vector<Count>{{"load", n->params[1].u, std::nullopt}};
  };
  Implementation gpu_member = *r.implementation("g.field", "g.field.gpu"), cpu_member = *r.implementation("g.field", "g.field.cpu");
  gpu_member.kind = cpu_member.kind = "g.fit";
  gpu_member.group = cpu_member.group = "g.fit";
  gpu_member.id = "g.fit.gpu";
  cpu_member.id = "g.fit.cpu";
  gpu_member.exec.plan = [plan = gpu_member.exec.plan](std::span<const NodeShape> s, const PlanContext& c) {
    Fragment f = plan(s, c);
    Cost cost;
    cost.fixed = placeholder_cost().fixed;
    cost.counts = {{"load", Cost::Fs::fs(kFitLoadPs * 1000)}};
    f.passes[0].cost = cost;
    return f;
  };
  gpu_member.exec.sizes = [promised](const SizeContext& c) {
    Sizes s;
    s.counts = promised(c.nodes[0]);
    return s;
  };
  gpu_member.exec.fits = [promised](const FitContext& c) {
    const std::vector<Count> counts = promised(c.nodes[0]);
    if (c.hard_ceiling_ps) return c.within(counts);
    return c.within("load", c.finest(counts).passes[0].ps, kFitOwnPs);
  };
  cpu_member.exec.fits = [](const FitContext&) { return true; };
  g.impl(std::move(gpu_member), {});
  g.impl(std::move(cpu_member), {});
  g.line("g.fit", "g.fit");
}

void register_shutter(Registry& r) {
  Reg g{r, {}};
  const auto module = sh::shutter();
  // Each template has its own pipeline, in order. A source writes its only use; the others read then write.
  const auto record = [](const std::vector<PipelineDecl>& pipes) {
    std::vector<Threads> sizes;
    for (const auto& p : pipes) sizes.push_back(threads(p.module, p.entry));
    return [sizes](RecordContext& c) {
      const auto& t = sizes[c.template_index];
      gpu::Pipeline* pl = pipe(c, c.template_index);
      with_pass(c, pl, [&](Pass& p) {
        const auto step = c.tmpl.repeat == Axis::Step ? c.repetition : c.nodes[0]->params[0].u;
        ShutterPush push{{c.width, c.height}, step, c.count, {}, p.has(1) ? p.handle(0) : 0, p.handle(c.uses.size() - 1)};
        if (c.nodes.size() == 9)
          for (unsigned i = 0; i < 8; ++i) push.phase[i] = c.nodes[i]->params[0].u;
        dispatch(p, pl, push, groups(c.width, t[0]), groups(c.height, t[1]));
      });
    };
  };

  g.kind(stage6("g.layers", {}, {u32("step")}));
  Implementation layers;
  layers.kind = layers.id = "g.layers";
  layers.forms = {"g.f32", "", {}};
  layers.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {{"coverage", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA32Float, kTexUsage}};
    f.passes = {pass("coverage", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC)}),
                pass("over", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    return f;
  };
  const std::vector<PipelineDecl> draw{{module, "csCoverage"}, {module, "csOver"}};
  layers.exec.record = record(draw);
  g.impl(std::move(layers), draw);
  g.line("g.layers", "g.layers");

  PortDecl samples = port("samples", display());
  samples.list = true;
  g.kind(stage6("g.shutter", {samples}, {}));
  Implementation shutter;
  shutter.kind = shutter.id = "g.shutter";
  shutter.forms = {"g.f32", "", {{"g.f32"}}};
  shutter.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    UseTemplate sum = use(SlotRef::output(), W, kC);
    sum.accumulate = true;
    return one(pass("resolve", gpu::PassKind::Compute, {use(SlotRef::input(0, SlotRef::kStep), R, kC), sum}, Axis::Step));
  };
  const std::vector<PipelineDecl> resolve{{module, "csResolve"}};
  shutter.exec.record = record(resolve);
  g.impl(std::move(shutter), resolve);
  g.line("g.shutter", "g.shutter");

  FusedForm f;
  f.id = "g.fuse.shutter";
  f.chain = {{"g.layers", "g.layers", 0}, {"g.shutter", "g.shutter", 0}};
  f.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    return one(pass("singleton", gpu::PassKind::Compute, {use(SlotRef::output(Port::Main, SlotRef::kAll, 1), W, kC)}));
  };
  const std::vector<PipelineDecl> single{{module, "csSingleton"}};
  f.exec.record = record(single);
  g.fused(std::move(f), single);

  FusedForm fold;
  fold.id = "g.fold.shutter";
  fold.chain = {{"g.layers", "g.layers", 0}, {"g.shutter", "g.shutter", 0}};
  fold.reduction_steps = 8;
  fold.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    return one(pass("fold", gpu::PassKind::Compute, {use(SlotRef::output(Port::Main, SlotRef::kAll, 8), W, kC)}));
  };
  const std::vector<PipelineDecl> local{{module, "csFold"}};
  fold.exec.record = record(local);
  g.fused(std::move(fold), local);
}

}  // namespace palladion::graph::check
