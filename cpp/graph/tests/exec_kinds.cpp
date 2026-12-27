#include "exec_kinds.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <exception>
#include <map>
#include <random>
#include <set>
#include <thread>

#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "test_kinds.h"

namespace palladion::graph::test {

CapacityTable* sneaky_table = nullptr;

namespace {

using gpu::Access;
constexpr Access R = Access::Read, W = Access::Write, RW = Access::ReadWrite;
constexpr std::uint32_t kC = gpu::kStageCompute, kCopy = gpu::kStageCopy;
constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};

}  // namespace

UseTemplate use(SlotRef s, Access a, std::uint32_t stages, std::uint16_t parts, bool accumulate, std::uint16_t part) {
  UseTemplate u;
  u.slot = s;
  u.access = a;
  u.stages = stages;
  u.parts = parts;
  u.part = part;
  u.accumulate = accumulate;
  return u;
}

Cost placeholder_cost() { return Cost{Cost::Fs::fs(10'000'000'000), {}, {{std::string(kTexels), Cost::Fs::fs(500'000)}}}; }

PassTemplate pass(std::string name, gpu::PassKind k, std::vector<UseTemplate> uses, Axis repeat) {
  PassTemplate p;
  p.name = std::move(name);
  p.kind = k;
  p.uses = std::move(uses);
  p.repeat = repeat;
  if (k != gpu::PassKind::Copy && k != gpu::PassKind::Fill) p.cost = placeholder_cost();
  return p;
}

SlotTemplate bytes(std::string role, gpu::Memory m) {
  SlotTemplate s;
  s.role = std::move(role);
  s.kind = gpu::SlotKind::Bytes;
  s.memory = m;
  return s;
}

SlotTemplate texture(std::string role, gpu::Format f, std::uint32_t usage, std::uint32_t samples) {
  SlotTemplate s;
  s.role = std::move(role);
  s.kind = gpu::SlotKind::Texture;
  s.format = f;
  s.usage = usage;
  s.samples = samples;
  return s;
}

Fragment generic(std::span<const NodeShape> s, const PlanContext&) {
  const NodeShape& n = s[0];
  std::vector<UseTemplate> uses;
  for (std::uint32_t p = 0; p < n.inputs.size(); ++p)
    for (std::uint32_t e = 0; e < n.inputs[p].size(); ++e) {
      uses.push_back(use(SlotRef::input(p, std::int32_t(e)), R, kC));
      if (n.ids) uses.push_back(use(SlotRef::input(p, std::int32_t(e), SlotRef::kAll, Port::Ids), R, kC));
    }
  uses.push_back(use(SlotRef::output(), W, kC));
  if (n.ids) uses.push_back(use(SlotRef::output(Port::Ids), W, kC));
  Fragment f;
  f.passes.push_back(pass("main", gpu::PassKind::Compute, std::move(uses)));
  return f;
}

namespace {

/// A record callback: copies and fills as declared, every other pass opened, and a dispatch of the implementation's one
/// pipeline (made when it was warmed). It pushes nothing: the trace modules' entries describe no pushed block, and the
/// layer refuses a draw or dispatch whose pushed bytes differ from its entry's block (N2's rule), so a block of zero
/// bytes is the only one these entries take. Pushing none also keeps the trace device's lifetime check exact: it reads
/// every 8-byte word of a pushed block as a possible allocation, and a parameter's bits could name a live one.
std::function<void(RecordContext&)> recorder() {
  return [](RecordContext& c) {
    if (c.tmpl.kind == gpu::PassKind::Copy) {
      c.list.copy(c.pass, 0, 0, 4);
      return;
    }
    if (c.tmpl.kind == gpu::PassKind::Fill) {
      c.list.fill(c.pass, 0, sizeof(gpu::BumpCounterWords), 0);  // a pool's whole header (the layer's bump rule)
      return;
    }
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    if (c.tmpl.kind == gpu::PassKind::Compute && !c.pipelines.empty()) e->dispatch(c.pipelines[0], nullptr, 0, 1);
    e->end();
  };
}

}  // namespace

void runs(Executable& x, std::shared_ptr<const gpu::ShaderModule> m) {
  x.record = recorder();
  x.pipelines = {gpu::ComputePipelineDesc{m, "main", m->id + ".main"}};
  x.modules = {std::move(m)};
}

Implementation impl(std::string kind, std::string id, std::string group, PortForms forms,
                    std::function<Fragment(std::span<const NodeShape>, const PlanContext&)> plan, bool no_contract) {
  Implementation i;
  i.kind = std::move(kind);
  i.id = std::move(id);
  i.group = std::move(group);
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = std::move(forms);
  auto m = module("t.module." + i.kind + "." + i.id, no_contract);
  i.exec.plan = std::move(plan);
  runs(i.exec, m);
  return i;
}

void add(Registry& r, Implementation i) {
  std::string error;
  if (!r.add_implementation(std::move(i), &error)) throw std::runtime_error("test implementation: " + error);
}

void line(Registry& r, const std::string& kind, std::initializer_list<std::string_view> groups) {
  for (gpu::DeviceClass c : kClasses) {
    std::string error;
    if (!r.prefer(kind, c, groups, &error)) throw std::runtime_error("test line: " + error);
  }
}

namespace {

/// The bump helper's header (the layer's BumpCounterWords, bump.slang's BumpCounter) at record `k` of a readback.
gpu::BumpCounterWords counter_at(std::span<const std::byte> b, std::size_t k = 0) {
  gpu::BumpCounterWords w;
  if (b.size() >= (k + 1) * sizeof w) std::memcpy(&w, b.data() + k * sizeof w, sizeof w);
  return w;
}

/// t.pool: bump-allocates (the unguarded form) into a pool sized by its capacity "pool" in words (first size 256),
/// reports its counter, and consumes the pool into its output. Its readback holds the pool's header as the layer's bump
/// helper leaves it (gpu::BumpCounterWords).
Fragment pool_fragment(std::span<const NodeShape>, const PlanContext&) {
  Fragment f;
  f.slots = {bytes("counter"), bytes("pool"), bytes("readback", gpu::Memory::Readback)};
  f.passes = {
      pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(0), W, kCopy)}),
      pass("produce", gpu::PassKind::Compute,
           {use(SlotRef::input(0), R, kC), use(SlotRef::own(1), W, kC), use(SlotRef::own(0), RW, kC)}),
      pass("report", gpu::PassKind::Copy, {use(SlotRef::own(0), R, kCopy), use(SlotRef::own(2), W, kCopy)}),
      pass("consume", gpu::PassKind::Compute,
           {use(SlotRef::own(1), R, kC), use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)}),
  };
  f.judged = {{"pool", {2}}};
  f.capacities = {"pool"};
  return f;
}

Executable pool_exec(const std::string& id) {
  Executable x;
  auto m = module("t.module." + id);
  x.plan = pool_fragment;
  x.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {sizeof(gpu::BumpCounterWords), 4 * c.learned[0].value_or(256), sizeof(gpu::BumpCounterWords)};
    return s;
  };
  x.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
    Judgement j;
    const gpu::BumpCounterWords w = counter_at(words[0]);
    if (w.overflowed(gpu::BumpForm::Unguarded)) j.overflowed(0, w.demand(gpu::BumpForm::Unguarded));
    return j;
  };
  runs(x, m);
  return x;
}

NodeKind pointwise(std::string id, std::vector<ParamDecl> params, Reuse reuse = Reuse::Frame) {
  NodeKind k;
  k.id = std::move(id);
  k.stage = Stage::Frame;
  k.inputs = {port("in", display())};
  k.params = std::move(params);
  k.output = as_port(0);
  k.reuse = reuse;
  return k;
}

Fragment fused_generic(std::span<const NodeShape> s, const PlanContext&, const std::vector<std::uint32_t>& chain_ports) {
  std::vector<UseTemplate> uses;
  for (std::uint32_t l = 0; l < s.size(); ++l)
    for (std::uint32_t p = 0; p < s[l].inputs.size(); ++p) {
      if (l > 0 && p == chain_ports[l]) continue;
      for (std::uint32_t e = 0; e < s[l].inputs[p].size(); ++e) {
        uses.push_back(use(SlotRef::input(p, std::int32_t(e), SlotRef::kAll, Port::Main, l), R, kC));
        if (s[l].ids) uses.push_back(use(SlotRef::input(p, std::int32_t(e), SlotRef::kAll, Port::Ids, l), R, kC));
      }
    }
  uses.push_back(use(SlotRef::output(Port::Main, SlotRef::kAll, std::uint32_t(s.size() - 1)), W, kC));
  for (std::uint32_t l = 0; l < s.size(); ++l)
    if (s[l].ids) uses.push_back(use(SlotRef::output(Port::Ids, SlotRef::kAll, l), W, kC));
  Fragment f;
  f.passes.push_back(pass("fused", gpu::PassKind::Compute, std::move(uses)));
  return f;
}

}  // namespace

bool fused(Registry& r, std::string id, std::vector<ChainLink> chain, bool no_contract, std::string* error, bool ids,
           bool regional, const std::function<void(const std::string& id, Executable&)>& wrap) {
  FusedForm f;
  f.id = std::move(id);
  f.chain = std::move(chain);
  f.ids = ids;
  f.exec.regional = regional;
  f.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  std::vector<std::uint32_t> ports;
  for (const ChainLink& l : f.chain) ports.push_back(l.port);
  f.exec.plan = [ports](std::span<const NodeShape> s, const PlanContext& c) { return fused_generic(s, c, ports); };
  auto m = module("t.module." + f.id, no_contract);
  runs(f.exec, m);
  if (wrap) wrap(f.id, f.exec);
  std::string e;
  if (r.add_fused(std::move(f), &e)) return true;
  if (!error) throw std::runtime_error("test fused form: " + e);
  *error = e;
  return false;
}

std::shared_ptr<const gpu::ShaderModule> module(const std::string& id, bool no_contract) {
  return gpu::trace::module(id, no_contract);
}

void register_test_forms(Registry& r, bool lies_as_inputs) {
  constexpr std::uint32_t usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexColorTarget | gpu::kTexCopySrc;
  const auto tex = [&](std::string name, gpu::Format f) {
    Component c;
    c.name = std::move(name);
    c.format = f;
    c.usage = usage;
    return c;
  };
  r.add_form({.id = "t.rgba16", .components = {tex("rgba", gpu::Format::RGBA16Float)}, .rounding = "roundHalf", .lies_as_inputs = lies_as_inputs});
  r.add_form({"t.rgba16.raw", {tex("rgba", gpu::Format::RGBA16Float)}, "", false});
  r.add_form({"t.r32f", {tex("value", gpu::Format::R32Float)}, "exact", false});
  r.add_form({"t.picture", {tex("rgba", gpu::Format::RGBA16Float)}, "roundHalf", false});
  r.add_form({"t.overlay", {tex("colour", gpu::Format::RGBA16Float), tex("coverage", gpu::Format::R32Uint)}, "roundHalf", false});
  Component rb;
  rb.name = "bytes";
  rb.kind = gpu::SlotKind::Bytes;
  rb.record_bytes = 4;
  rb.memory = gpu::Memory::Readback;
  r.add_form({"t.readback8", {rb}, "", false});
  Component plane = tex("plane", gpu::Format::RGBA8Unorm);
  plane.usage = gpu::kTexStorage;
  r.add_form({"t.surface8", {plane}, "", true});
  r.add_form({"t.ids", {tex("entity", gpu::Format::R32Uint)}, "exact", false});
}

void register_exec_kinds(Registry& r, Reuse shared) {
  r.add_kind(pointwise("t.tint", {f32("colour", 3)}));
  r.add_kind(pointwise("t.offset", {f32("amount")}));
  r.add_kind(pointwise("t.rawtint", {f32("colour", 3)}));
  r.add_kind(pointwise("t.tint_shared", {f32("colour", 3)}, shared));
  r.add_kind(pointwise("t.pool", {u32("seed")}));
  r.add_kind(pointwise("t.pool_shared", {u32("seed")}, shared));
  r.add_kind(pointwise("t.sneaky", {}));
  NodeKind mix;
  mix.id = "t.mix";
  mix.stage = Stage::Frame;
  mix.inputs = {port("a", display()), port("b", display())};
  mix.output = as_port(0);
  r.add_kind(std::move(mix));
  NodeKind stack;
  stack.id = "t.stack";
  stack.stage = Stage::Frame;
  PortDecl layers = port("layers", display());
  layers.list = true;
  stack.inputs = {layers};
  stack.output = as_port(0);
  r.add_kind(std::move(stack));
  NodeKind ids_shared = pointwise("t.ids_shared", {f32("colour", 3)}, shared);
  ids_shared.ids = true;
  r.add_kind(std::move(ids_shared));
  NodeKind ids_offset = pointwise("t.ids_offset", {f32("amount")});
  ids_offset.ids = true;
  r.add_kind(std::move(ids_offset));
  NodeKind window;
  window.id = "t.window";
  window.stage = Stage::Frame;
  PortDecl frames = port("frames", display());
  frames.list = frames.optional = frames.other_frames = true;
  window.inputs = {port("in", display()), frames};
  window.params = {f32("strength")};
  window.output = as_port(0);
  r.add_kind(std::move(window));
  NodeKind enc;
  enc.id = "t.encode_surface";
  enc.stage = Stage::Output;
  enc.conversion = Conversion::OutputEncode;
  enc.inputs = {port("picture", display())};
  enc.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, frame_raster()});
  r.add_kind(std::move(enc));
}

void register_exec(Registry& r, const ExecOptions& o) {
  register_test_forms(r, o.lies_as_inputs);
  register_test_kinds(r);
  register_exec_kinds(r, o.lies_as_inputs ? Reuse::Frame : Reuse::Shared);  // no such product is kept
  if (o.tuning) register_graph_tuning(r);
  // Every implementation registered here goes through `wrap` first.
  const auto add = [&](Registry& into, Implementation i) {
    if (o.wrap) o.wrap(i.id, i.exec);
    test::add(into, std::move(i));
  };
  // A kind the options replace gets the replacement, under its own line; `usual` registers the rest.
  const auto usual = [&](const std::string& kind) {
    if (!o.replace) return true;
    std::optional<Implementation> x = o.replace(kind);
    if (!x) return true;
    const std::string group = x->group_id();
    add(r, std::move(*x));
    for (gpu::DeviceClass c : kClasses) r.prefer(kind, c, {group});
    return false;
  };
  const PortForms rgba{"t.rgba16", "", {}};
  const std::set<std::string> regional{"t.blur", "t.tint", "t.offset", "t.mix", "t.tint_shared", "t.ids_offset"};
  for (const char* k : {"t.fill", "t.blur", "t.temporal", "t.window", "t.tint", "t.offset", "t.tint_shared", "t.mix"}) {
    if (!usual(k)) continue;
    Implementation i = impl(k, k, "", rgba, generic);
    i.exec.regional = o.regional && regional.count(k);
    add(r, std::move(i));
    line(r, k, {k});
  }
  if (usual("t.field")) {
    add(r, impl("t.field", "t.field", "", {"t.r32f", "", {}}, generic));
    line(r, "t.field", {"t.field"});
  }
  if (usual("t.rawtint")) {
    add(r, impl("t.rawtint", "t.rawtint", "", {"t.rgba16.raw", "", {}}, generic));
    line(r, "t.rawtint", {"t.rawtint"});
  }
  if (usual("t.stack")) {
    add(r, impl("t.stack", "t.stack", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
          Fragment f;
          f.passes = {pass("add", gpu::PassKind::Compute,
                           {use(SlotRef::input(0, SlotRef::kStep), R, kC), use(SlotRef::output(), W, kC, 0, true)}, Axis::Step)};
          return f;
        }));
    line(r, "t.stack", {"t.stack"});
  }

  // t.grade: the identity group "grade"; its second member has other passes and scratch.
  const PortForms grade_forms{"t.rgba16", "", {{}, {"t.r32f"}}};
  if (usual("t.grade")) add(r, impl("t.grade", "grade.one", "grade", grade_forms, generic));
  if (o.grade_two_members && !r.members("t.grade", "grade").empty())
    add(r, impl("t.grade", "grade.two", "grade", grade_forms, [](std::span<const NodeShape>, const PlanContext&) {
          Fragment f;
          f.slots = {bytes("tmp")};
          f.passes = {pass("prepare", gpu::PassKind::Compute,
                           {use(SlotRef::input(0), R, kC), use(SlotRef::input(1), R, kC), use(SlotRef::own(0), W, kC)}),
                      pass("apply", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
          return f;
        }));
  if (!r.members("t.grade", "grade").empty()) line(r, "t.grade", {"grade"});

  for (const char* k : {"t.pool", "t.pool_shared"}) {
    if (!usual(k)) continue;
    Implementation i;
    i.kind = k;
    i.id = k;
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = rgba;
    i.exec = pool_exec(k);
    add(r, std::move(i));
    line(r, k, {k});
  }

  if (usual("t.sneaky")) add(r, impl("t.sneaky", "t.sneaky", "", rgba, [](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = generic(s, c);
        if (auto* t = dynamic_cast<LocalCapacityTable*>(sneaky_table); t && t->size())
          f.passes.push_back(pass("extra", gpu::PassKind::Compute, {use(SlotRef::output(), RW, kC)}));
        return f;
      }));
  if (!r.members("t.sneaky", "t.sneaky").empty()) line(r, "t.sneaky", {"t.sneaky"});

  // t.encode: into Readback memory; with target_memory 0 the target is in device memory and copied out.
  if (usual("t.encode")) {
    Implementation i = impl("t.encode", "t.encode", "", {"t.readback8", "", {}}, [](std::span<const NodeShape>, const PlanContext& c) {
      Fragment f;
      if (c.tuning_value("target_memory") == 0) {
        // A copy names one slot each side: one copy per part of the output (the band axis counts them).
        f.slots = {bytes("target")};
        f.passes = {pass("encode", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                    pass("copy_out", gpu::PassKind::Copy,
                         {use(SlotRef::own(0), R, kCopy), use(SlotRef::output(), W, kCopy, UseTemplate::kPerRepetition)},
                         Axis::Band)};
      } else {
        f.passes = {pass("encode", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      }
      return f;
    });
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      const std::uint64_t out = std::uint64_t(c.width) * c.height * 4;
      s.slots = {out};
      s.bands = parts_of(out, 4, c.slot_bytes_limit);
      return s;
    };
    add(r, std::move(i));
  }
  if (!r.members("t.encode", "t.encode").empty()) line(r, "t.encode", {"t.encode"});
  if (usual("t.encode_surface")) {
    add(r, impl("t.encode_surface", "t.encode_surface", "", {"t.surface8", "", {}}, generic));
    line(r, "t.encode_surface", {"t.encode_surface"});
  }

  if (o.ids_bytes) {
    Component entity;
    entity.name = "entity";
    entity.format = gpu::Format::R32Uint;
    entity.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexColorTarget | gpu::kTexCopySrc;
    Component hits;
    hits.name = "hits";
    hits.kind = gpu::SlotKind::Bytes;
    hits.record_bytes = 4;
    r.add_form({"t.ids.hits", {entity, hits}, "exact", false});
  }
  const PortForms with_ids{"t.rgba16", o.ids_bytes ? "t.ids.hits" : "t.ids", {}};
  for (const char* k : {"t.ids_shared", "t.ids_offset"}) {
    if (!usual(k)) continue;
    Implementation i = impl(k, k, "", with_ids, generic);
    i.exec.regional = o.regional && regional.count(k);
    if (o.ids_bytes) {
      i.exec.plan = [](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = generic(s, c);
        f.capacities = {"hits"};
        return f;
      };
      i.exec.outputs = [](const SizeContext& c) {
        return std::vector<std::vector<std::uint64_t>>{{0}, {0, c.learned[0].value_or(64) * 4}};
      };
    }
    add(r, std::move(i));
    line(r, k, {k});
  }
  if (o.grade_two_need && !r.members("t.grade", "grade").empty()) {
    Implementation i = impl("t.grade", "grade.need", "grade", grade_forms, generic);
    i.needs = {*o.grade_two_need};
    add(r, std::move(i));
  }

  if (o.fusions && !o.replace) {
    const auto fuse = [&](std::string id, std::vector<ChainLink> chain, bool ids = false, bool regional = false) {
      fused(r, std::move(id), std::move(chain), true, nullptr, ids, regional, o.wrap);
    };
    fuse("t.fuse.tint_offset", {{"t.tint", "t.tint", 0}, {"t.offset", "t.offset", 0}}, false, o.regional && o.regional_fused);
    fuse("t.fuse.fill_tint_offset", {{"t.fill", "t.fill", 0}, {"t.tint", "t.tint", 0}, {"t.offset", "t.offset", 0}});
    fuse("t.fuse.rawtint_offset", {{"t.rawtint", "t.rawtint", 0}, {"t.offset", "t.offset", 0}});
    fuse("t.fuse.tintshared_offset", {{"t.tint_shared", "t.tint_shared", 0}, {"t.offset", "t.offset", 0}});
    fuse("t.fuse.offset_encode", {{"t.offset", "t.offset", 0}, {"t.encode", "t.encode", 0}});
    fuse("t.fuse.ids_shared_offset", {{"t.ids_shared", "t.ids_shared", 0}, {"t.ids_offset", "t.ids_offset", 0}}, o.fused_ids);
  }
}

std::function<void(const std::string& id, Executable&)> lifetime_local(
    std::string id, std::uint32_t slot, std::function<void(const std::string& id, Executable&)> then) {
  return [id = std::move(id), slot, then = std::move(then)](const std::string& at, Executable& x) {
    if (at == id)
      x.plan = [inner = x.plan, slot](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = inner(s, c);
        if (slot < f.slots.size()) f.slots[slot].lifetime_local = true;
        return f;
      };
    if (then) then(at, x);
  };
}

// ---- Stand-ins for today's kinds ------------------------------------------------------------------------------

void register_standins(Registry& r, bool with_tuning, const std::function<void(const std::string& id, Executable&)>& wrap) {
  const auto add = [&](Registry& into, Implementation i) {
    if (wrap) wrap(i.id, i.exec);
    test::add(into, std::move(i));
  };
  register_today_kinds(r);
  register_engine_forms(r);
  register_test_forms(r);
  if (with_tuning) register_graph_tuning(r);

  // engine.overlay2d: Tier 0 as a stand-in: draws written by the CPU, binned, coarse and fine passes.
  {
    Implementation i;
    i.kind = "engine.overlay2d";
    i.id = "standin.tier0";
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {"t.overlay", kIds, {}};
    auto m = module("t.module.standin.tier0");
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("draws", gpu::Memory::Stream), bytes("tiles")};
      std::vector<UseTemplate> fine{use(SlotRef::own(1), R, kC), use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)};
      if (s[0].ids) fine.push_back(use(SlotRef::output(Port::Ids), W, kC));
      f.passes = {pass("bin", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::own(1), W, kC)}),
                  pass("coarse", gpu::PassKind::Compute, {use(SlotRef::own(1), RW, kC)}),
                  pass("fine", gpu::PassKind::Compute, std::move(fine))};
      f.cpu = true;
      return f;
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {4096, std::max<std::uint64_t>(std::uint64_t(c.width) * c.height / 16, 256)};
      return s;
    };
    i.exec.cpu = [](const CpuContext& c) {
      if (!c.stream[0].empty()) std::memset(c.stream[0].data(), 0x2D, c.stream[0].size());
    };
    runs(i.exec, m);
    add(r, std::move(i));
    line(r, "engine.overlay2d", {"standin.tier0"});
  }

  // engine.view3d: Tier 1's abuf_px_cs per step as a stand-in.
  {
    Implementation i;
    i.kind = "engine.view3d";
    i.id = "standin.abuf";
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {kY10, kIds, {}};
    auto m = module("t.module.standin.abuf");
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      const std::uint32_t ms = gpu::kTexColorTarget | gpu::kTexSampled;
      Fragment f;
      f.slots = {bytes("uniforms", gpu::Memory::Stream),
                 bytes("draws", gpu::Memory::Stream),
                 texture("opaque_color", gpu::Format::RGBA16Float, ms, 4),
                 texture("opaque_draw", gpu::Format::R32Uint, ms, 4),
                 texture("depth", gpu::Format::Depth32Float, gpu::kTexDepthTarget | gpu::kTexSampled, 4),
                 bytes("heads"),
                 bytes("nodes"),
                 bytes("build_counter"),
                 bytes("resolve_counters"),
                 bytes("rb_nodes", gpu::Memory::Readback),
                 bytes("rb_resolve", gpu::Memory::Readback)};
      const std::uint32_t vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment;
      std::vector<UseTemplate> resolve{use(SlotRef::own(2), R, kC), use(SlotRef::own(3), R, kC), use(SlotRef::own(4), R, kC),
                                       use(SlotRef::own(5), R, kC), use(SlotRef::own(6), R, kC), use(SlotRef::own(8), RW, kC),
                                       use(SlotRef::own(0), R, kC),
                                       use(SlotRef::output(), W, kC, UseTemplate::kPerRepetition)};
      if (s[0].ids) resolve.push_back(use(SlotRef::output(Port::Ids), W, kC, UseTemplate::kPerRepetition));
      f.passes = {
          pass("opaque", gpu::PassKind::Render,
               {use(SlotRef::own(0), R, vf), use(SlotRef::own(1), R, gpu::kStageVertex),
                use(SlotRef::own(2), W, gpu::kStageColorTarget), use(SlotRef::own(3), W, gpu::kStageColorTarget),
                use(SlotRef::own(4), W, gpu::kStageDepthTarget)}),
          pass("clear_heads", gpu::PassKind::Fill, {use(SlotRef::own(5), W, kCopy)}),
          pass("clear_resolve", gpu::PassKind::Fill, {use(SlotRef::own(8), W, kCopy)}),
          pass("clear_build", gpu::PassKind::Fill, {use(SlotRef::own(7), W, kCopy)}, Axis::Band),
          pass("build", gpu::PassKind::Render,
               {use(SlotRef::own(4), R, gpu::kStageDepthTarget), use(SlotRef::own(3), R, fr), use(SlotRef::own(5), RW, fr),
                use(SlotRef::own(7), RW, fr), use(SlotRef::own(6), W, fr), use(SlotRef::own(0), R, vf),
                use(SlotRef::own(1), R, gpu::kStageVertex)},
               Axis::Band),
          pass("copy_build", gpu::PassKind::Copy,
               {use(SlotRef::own(7), R, kCopy), use(SlotRef::own(9), W, kCopy, UseTemplate::kPerRepetition)}, Axis::Band),
          pass("resolve", gpu::PassKind::Compute, std::move(resolve), Axis::Band),
          pass("copy_resolve", gpu::PassKind::Copy, {use(SlotRef::own(8), R, kCopy), use(SlotRef::own(10), W, kCopy)}),
      };
      f.judged = {{"pools", {9, 10}}};
      f.capacities = {"nodes", "store"};
      return f;
    };
    // The store (the product's fifth component) holds its capacity "store" in records of 64 bytes.
    i.exec.outputs = [](const SizeContext& c) {
      const std::uint64_t pixels = std::uint64_t(c.width) * c.height;
      const std::uint64_t store = c.learned[1].value_or(std::max<std::uint64_t>(pixels / 16, 1)) * 64;
      return std::vector<std::vector<std::uint64_t>>{{0, 0, 0, 0, store}, {0}};
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      const std::uint64_t pixels = std::uint64_t(c.width) * c.height;
      const std::uint64_t nodes = c.learned[0].value_or(pixels) * 16;
      std::uint32_t bands = 1;
      if (c.slot_bytes_limit && nodes > c.slot_bytes_limit) bands = std::uint32_t((nodes + c.slot_bytes_limit - 1) / c.slot_bytes_limit);
      if (bands > c.height) {
        s.error = "a node pool of " + std::to_string(nodes) + " bytes is past what one slot may hold in bands of one row";
        return s;
      }
      s.bands = bands;
      s.slots = {256ull * bands, 4096, 0, 0, 0, pixels * 4, (nodes + bands - 1) / bands, 16, 16, 16ull * bands, 16};
      return s;
    };
    i.exec.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      // Per band, the node pool's header; then the store's (gpu::BumpCounterWords, in records of each pool).
      std::uint64_t demand = 0;
      bool over = false;
      for (std::size_t k = 0; (k + 1) * sizeof(gpu::BumpCounterWords) <= words[0].size(); ++k) {
        const gpu::BumpCounterWords w = counter_at(words[0], k);
        demand += w.demand(gpu::BumpForm::Unguarded);
        over |= w.overflowed(gpu::BumpForm::Unguarded);
      }
      over ? j.overflowed(0, demand) : j.needed(0, demand);
      const gpu::BumpCounterWords w = counter_at(words[1]);
      const std::uint64_t store = w.demand(gpu::BumpForm::Unguarded);
      w.overflowed(gpu::BumpForm::Unguarded) ? j.overflowed(1, store) : j.needed(1, store);
      return j;
    };
    runs(i.exec, m);
    add(r, std::move(i));
    line(r, "engine.view3d", {"standin.abuf"});
  }

  // t.denoise: a temporal filter over the 3D view (the design's case: a denoiser's window), reading the view of its step
  // and the same place at other frames.
  {
    NodeKind k;
    k.id = "t.denoise";
    k.stage = Stage::Scene;
    k.scene_form = SceneForm::Spreading;
    PortDecl in;
    in.name = "in";
    in.domain = Domain::BackdropTriple;
    in.structure = Structure::PerSample;
    in.coverage = Coverage::TripleW;
    PortDecl frames = in;
    frames.name = "frames";
    frames.list = frames.optional = frames.other_frames = true;
    k.inputs = {in, frames};
    k.params = {f32("strength")};
    k.output = as_port(0);
    r.add_kind(std::move(k));
    Implementation i;
    i.kind = "t.denoise";
    i.id = "standin.denoise";
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {kY10, "", {{kY10}, {kY10}}};
    auto m = module("t.module.standin.denoise");
    i.exec.plan = generic;
    i.exec.outputs = [](const SizeContext& c) {
      return std::vector<std::vector<std::uint64_t>>{
          {0, 0, 0, 0, std::max<std::uint64_t>(std::uint64_t(c.width) * c.height / 16, 1) * 64}};
    };
    runs(i.exec, m);
    add(r, std::move(i));
    line(r, "t.denoise", {"standin.denoise"});
  }

  // engine.composite: per step, accumulating into the picture.
  {
    Implementation i;
    i.kind = "engine.composite";
    i.id = "standin.composite";
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {"t.picture", kIds, {{kY10}, {"t.overlay"}}};
    auto m = module("t.module.standin.composite");
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("uniforms", gpu::Memory::Stream)};
      std::vector<UseTemplate> uses{use(SlotRef::input(0, SlotRef::kStep), R, kC), use(SlotRef::input(1, SlotRef::kStep), R, kC),
                                    use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC, 0, true)};
      if (s[0].ids) {
        uses.push_back(use(SlotRef::input(0, SlotRef::kStep, SlotRef::kAll, Port::Ids), R, kC));
        uses.push_back(use(SlotRef::input(1, SlotRef::kStep, SlotRef::kAll, Port::Ids), R, kC));
        uses.push_back(use(SlotRef::output(Port::Ids), W, kC, 0, true));
      }
      f.passes = {pass("composite", gpu::PassKind::Compute, std::move(uses), Axis::Step)};
      return f;
    };
    runs(i.exec, m);
    add(r, std::move(i));
    line(r, "engine.composite", {"standin.composite"});
  }

  // engine.out.rgba8: into Readback memory.
  {
    Implementation i;
    i.kind = "engine.out.rgba8";
    i.id = "standin.encode";
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {"t.readback8", "", {{"t.picture"}}};
    auto m = module("t.module.standin.encode");
    i.exec.plan = generic;
    runs(i.exec, m);
    add(r, std::move(i));
    line(r, "engine.out.rgba8", {"standin.encode"});
  }
}

std::optional<ResolvedPreset> preset_for(const Registry& r, gpu::DeviceClass c,
                                         const std::vector<std::pair<std::string, std::uint64_t>>& tuning,
                                         std::uint32_t shutter_steps, std::uint32_t width, std::uint32_t height,
                                         std::string* error, const gpu::DeviceFacts* facts) {
  const std::shared_ptr<const RegistrySnapshot> snapshot = r.freeze();
  std::optional<schema::PresetT> p = builtin_preset("preview", *snapshot);
  p->settings->output_width = width;
  p->settings->output_height = height;
  p->settings->shutter_steps = shutter_steps;
  for (const auto& [name, value] : tuning) {
    auto e = std::make_unique<schema::TuningEntryT>();
    e->name = name;
    e->value = value;
    p->tuning->entries.push_back(std::move(e));
  }
  return resolve_preset(*p, *snapshot, c, facts ? *facts : gpu::trace::factsFor(c), error);
}

// ---- Demo graphs ----------------------------------------------------------------------------------------------

namespace {

ir::Hash made_up(const std::string& s) { return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()}); }

}  // namespace

BuildResult today_2d(const RegistrySnapshot& r, bool ids, bool cache) {
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  const NodeRef ov = b.add("engine.overlay2d", {Value::of(made_up("overlay step")), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
  const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0.1f, 0.1f, 0.1f}), Value::f32s(size), Value::u32(0)},
                             {{Input::absent()}, {Input::of(ov)}});
  b.picture(comp);
  const NodeRef out = b.add("engine.out.rgba8", {}, {{Input::of(comp)}});
  b.root(RootKind::Output, out);
  if (ids) b.root(RootKind::Ids, comp);
  if (cache) b.root(RootKind::CacheWrite, out);
  return b.build();
}

BuildResult today_3d(const RegistrySnapshot& r, std::uint32_t steps, bool ids, bool cache) {
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  std::vector<Input> views, overlays;
  const NodeRef ov = b.add("engine.overlay2d", {Value::of(made_up("overlay step")), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
  for (std::uint32_t k = 0; k < steps; ++k) {
    views.push_back(Input::of(b.add("engine.view3d", {Value::of(made_up("view")), Value::of(made_up("scene3")),
                                                      Value::u32(steps == 1 ? 0 : k)}, {{}})));
    overlays.push_back(Input::of(ov));
  }
  const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                             {std::move(views), std::move(overlays)});
  b.picture(comp);
  const NodeRef out = b.add("engine.out.rgba8", {}, {{Input::of(comp)}});
  b.root(RootKind::Output, out);
  if (ids) b.root(RootKind::Ids, comp);
  if (cache) b.root(RootKind::CacheWrite, out);
  return b.build();
}

BuildResult temporal_frame(const RegistrySnapshot& r, std::int64_t f, std::uint32_t k, const SceneFrames& scene, bool still) {
  GraphBuilder b(r);
  std::map<std::int64_t, NodeRef> made;  // place "src" by absolute frame
  const std::function<NodeRef(std::int64_t)> source = [&](std::int64_t g) {
    if (auto it = made.find(g); it != made.end()) return it->second;
    const std::int32_t at = std::int32_t(g - f);
    const NodeRef fill = b.add("t.fill", {Value::u32(1)}, {}, {}, at);
    const float c = still ? 0.5f : 0.1f + 0.01f * float(g);
    const NodeRef t = b.add("t.tint", {Value::f32s(std::array<float, 3>{c, 0.5f, 0.25f})}, {{Input::of(fill)}}, "tinted", at);
    return made[g] = b.add("t.offset", {Value::f32(0.5f)}, {{Input::of(t)}}, "src", at);
  };
  const NodeRef host = source(f);
  std::vector<Input> frames;
  for (std::int32_t o = -std::int32_t(k); o <= std::int32_t(k); ++o)
    if (o) frames.push_back(Input::frame(scene, f, o, "src", source));
  const NodeRef w = b.add("t.window", {Value::f32(0.5f)}, {{Input::of(host)}, std::move(frames)}, "window");
  b.picture(w);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(w)}}));
  return b.build();
}

BuildResult today_3d_window(const RegistrySnapshot& r, std::uint32_t steps, std::int64_t f, std::uint32_t k,
                            const SceneFrames& scene, bool still) {
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  const std::string now = still ? "" : " " + std::to_string(f);
  const NodeRef ov = b.add("engine.overlay2d", {Value::of(made_up("overlay step" + now)), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
  std::vector<Input> views, overlays;
  for (std::uint32_t s = 0; s < steps; ++s) {
    const std::string place = "view." + std::to_string(s);
    const std::function<NodeRef(std::int64_t)> view = [&](std::int64_t g) {
      const std::string at = still ? "" : " " + std::to_string(g);
      return b.add("engine.view3d", {Value::of(made_up("view" + at)), Value::of(made_up("scene3" + at)), Value::u32(steps == 1 ? 0 : s)},
                   {{}}, place, std::int32_t(g - f));
    };
    const NodeRef host = view(f);
    std::vector<Input> frames;
    for (std::int32_t o = -std::int32_t(k); o <= std::int32_t(k); ++o)
      if (o) frames.push_back(Input::frame(scene, f, o, place, view));
    views.push_back(Input::of(b.add("t.denoise", {Value::f32(0.5f)}, {{Input::of(host)}, std::move(frames)},
                                    "denoise." + std::to_string(s))));
    overlays.push_back(Input::of(ov));
  }
  const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                             {std::move(views), std::move(overlays)});
  b.picture(comp);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(comp)}}));
  return b.build();
}

BuildResult test_graph(const RegistrySnapshot& r, std::uint32_t n, std::uint32_t shuffle) {
  struct Spec {
    std::string kind;
    Params params;
    std::vector<std::vector<std::int64_t>> inputs;  // spec indices, -1 absent
  };
  std::vector<Spec> specs;
  specs.push_back({"t.field", {Value::u32(1)}, {}});
  specs.push_back({"t.field", {Value::u32(2)}, {}});
  specs.push_back({"t.fill", {Value::u32(1)}, {}});
  std::int64_t prev = 2;
  while (specs.size() + 1 < n) {
    const std::uint32_t i = std::uint32_t(specs.size());
    switch (i % 5) {
      case 0: specs.push_back({"t.grade", {Value::f32(float(i))}, {{prev}, {std::int64_t(i % 2)}}}); break;
      case 1: specs.push_back({"t.tint", {Value::f32s(std::array<float, 3>{float(i), 1, 1})}, {{prev}}}); break;
      case 2: specs.push_back({"t.offset", {Value::f32(float(i) / 2)}, {{prev}}}); break;
      case 3: specs.push_back({"t.blur", {Value::f32(float(1 + i % 3))}, {{prev}}}); break;
      default: specs.push_back({"t.mix", {}, {{prev}, {std::max<std::int64_t>(2, prev - 3)}}}); break;
    }
    prev = std::int64_t(specs.size() - 1);
  }
  const std::int64_t picture = prev;
  specs.push_back({"t.encode", {}, {{picture}}});

  // A topological order: the specs' own for shuffle 0, else a seeded random one.
  std::vector<std::size_t> order;
  {
    std::vector<std::vector<std::size_t>> consumers(specs.size());
    std::vector<std::size_t> indeg(specs.size(), 0);
    for (std::size_t i = 0; i < specs.size(); ++i)
      for (const auto& port : specs[i].inputs)
        for (std::int64_t in : port)
          if (in >= 0) {
            consumers[std::size_t(in)].push_back(i);
            ++indeg[i];
          }
    std::vector<std::size_t> ready;
    for (std::size_t i = 0; i < specs.size(); ++i)
      if (!indeg[i]) ready.push_back(i);
    std::mt19937 rng(shuffle);
    while (!ready.empty()) {
      std::size_t k = 0;
      if (shuffle) k = std::uniform_int_distribution<std::size_t>(0, ready.size() - 1)(rng);
      const std::size_t v = ready[k];
      ready.erase(ready.begin() + std::ptrdiff_t(k));
      order.push_back(v);
      for (std::size_t c : consumers[v])
        if (!--indeg[c]) ready.push_back(c);
    }
  }
  GraphBuilder b(r);
  std::map<std::size_t, NodeRef> made;
  for (std::size_t v : order) {
    std::vector<std::vector<Input>> inputs;
    for (const auto& port : specs[v].inputs) {
      std::vector<Input> elems;
      for (std::int64_t in : port) elems.push_back(in < 0 ? Input::absent() : Input::of(made.at(std::size_t(in))));
      inputs.push_back(std::move(elems));
    }
    made[v] = b.add(specs[v].kind, specs[v].params, std::move(inputs));
  }
  b.picture(made.at(std::size_t(picture)));
  b.root(RootKind::Output, made.at(specs.size() - 1));
  return b.build();
}

Planned plan_of(const Graph& g, const ResolvedPreset& p, const Registry& r) {
  Planned out;
  out.canonical = canonical(g);
  Lowered l = lower(out.canonical.shape, p, *r.freeze());
  out.plan = l.plan;
  out.error = l.error;
  out.refusal = l.refusal;
  return out;
}

Resolution FixedResolver::resolve(const ProductRequest& r) {
  asked.push_back(r);
  if (r.fresh) return {Answer::Keep, nullptr, {}};
  const Answer a = by ? by(r) : answer;
  if (a == Answer::Keep) return {Answer::Keep, nullptr, {}};
  auto it = store_.find(r.key);
  // Publish as the contract says: into a product with exactly the request's components; one that failed, or that was
  // made for other components and never produced, is replaced, never resized.
  if (it != store_.end() && a == Answer::Publish) {
    const gpu::Product& p = *it->second.product;
    bool same = p.components() == r.components.size() && p.state() != gpu::ProductState::Failed;
    for (std::size_t k = 0; same && k < r.components.size(); ++k)
      same = p.component(k).kind == r.components[k].kind && p.component(k).bytes == r.components[k].bytes &&
             p.component(k).texture == r.components[k].texture;
    if (!same && p.state() != gpu::ProductState::Complete && p.state() != gpu::ProductState::Producing) {
      store_.erase(it);
      it = store_.end();
    }
  }
  if (it == store_.end())
    it = store_.emplace(r.key, Held{device_->product(device_->derivedBudget(), r.components, r.label), r.split}).first;
  if (a == Answer::Publish) return {a, it->second.product, {}, !own_unit || own_unit(r)};
  const bool done = it->second.product->state() == gpu::ProductState::Complete;
  return {a, it->second.product, it->second.split, true, trusted ? trusted(r) : done};
}

std::shared_ptr<gpu::Product> FixedResolver::find(const ir::Hash& key) const {
  auto it = store_.find(key);
  return it == store_.end() ? nullptr : it->second.product;
}

void Runner::words(gpu::Recording& rec, std::uint32_t slot, gpu::BumpCounterWords w, std::size_t k) {
  std::span<std::byte> b = td_->bytes(rec, slot);
  if (b.size() >= (k + 1) * sizeof w) std::memcpy(b.data() + k * sizeof w, &w, sizeof w);
}

std::vector<UnitOutcome> Runner::run(const Instance& inst, const InstanceContext& ctx, std::string* error) {
  gpu::Device& dev = td_->device();
  std::vector<std::shared_ptr<gpu::Frame>> prev = std::move(frames);
  frames.assign(inst.units.size(), nullptr);
  recordings.assign(inst.units.size(), nullptr);
  std::vector<UnitOutcome> out(inst.units.size());
  struct Sub {
    gpu::Serial serial;
    std::uint32_t unit, segment;
  };
  std::vector<Sub> pending;
  // Completes one submitted segment as the GPU would: its judged readbacks zeroed (no overflow) unless `before` writes
  // them, then completed or failed.
  const auto complete = [&](const Sub& x) {
    const Unit& u = inst.units[x.unit];
    gpu::Recording& rec = *recordings[x.unit];
    for (const JudgedSegment& j : u.judged)
      if (j.segment == x.segment)
        for (std::uint32_t r : j.readbacks) {
          std::span<std::byte> b = td_->bytes(rec, r);
          std::memset(b.data(), 0, b.size());
        }
    if (before) before(x.unit, x.segment, rec);
    const bool f = fail && fail(x.unit, x.segment);
    td_->complete(x.serial, f, f ? "the test failed it" : "");
    SegmentOutcome& o = out[x.unit][x.segment];
    if (f && o.outcome == gpu::Outcome::Completed) o.outcome = gpu::Outcome::Failed;
  };
  // A run that stops early completes what it submitted first: each hook writes into `out`, which is gone once this
  // returns, and a device closes only with every submission delivered (gpu.h, Device). An exception leaving the run
  // does the same, through `settled` (any recording threads were joined first: they live in an inner scope).
  std::size_t completed = 0;
  const auto drain = [&] {
    while (completed < pending.size()) complete(pending[completed++]);
  };
  struct Settled {
    const decltype(drain)& run;
    ~Settled() {
      try {
        run();
      } catch (...) {  // already unwinding, or done: the first failure is the one reported
      }
    }
  } settled{drain};
  const auto failed = [&](std::string m) {
    drain();
    if (error) *error = std::move(m);
    return std::vector<UnitOutcome>{};
  };
  if (!inst.pipelines) return failed("the instance was made with no warmed pipelines (InstanceContext::pipelines)");
  for (std::uint32_t ui = 0; ui < inst.units.size(); ++ui) {
    const Unit& u = inst.units[ui];
    std::shared_ptr<gpu::Frame> frame;
    std::optional<std::uint64_t> grown;  // a retry's frame's reservation once it has grown
    if (u.continues && *u.continues < prev.size()) frame = prev[*u.continues];
    if (frame) {
      // A retry's graph binds while the frame still holds what the previous recording kept: grow first (Frame::grow,
      // the layer's Admitting role), once, by all that prepare and the record then place.
      if (const std::uint64_t more = growth(u, *frame);
          more && frame->grow(gpu::kWholeFrame, more, nullptr) != gpu::Grow::Granted)
        return failed("unit " + std::to_string(ui) + ": the frame did not grow by " + std::to_string(more) + " bytes");
      grown = frame->reserved();
    } else {
      gpu::Admission adm = dev.admit(dev.frameBudget(), u.reservation);
      if (!adm.frame) return failed("unit " + std::to_string(ui) + " was not admitted: " + adm.what);
      frame = adm.frame;
    }
    frames[ui] = frame;
    std::string e;
    if (!prepare(inst, ui, *frame, ctx, &e)) return failed("unit " + std::to_string(ui) + ": " + e);
    auto rec = dev.record(frame, u.graph, u.bindings, u.labels);
    recordings[ui] = rec;
    if (rec->state() == gpu::RecordingState::Refused)
      return failed("unit " + std::to_string(ui) + " was refused: " + rec->refusal());
    if (grown && frame->reserved() != *grown) {
      rec->drop();
      return failed("unit " + std::to_string(ui) + ": its frame was grown to " + std::to_string(*grown) +
                    " bytes for the retry, whose placement then charged " + std::to_string(frame->reserved() - *grown) + " more");
    }
    UnitOutcome& o = out[ui];
    o.assign(u.graph.segments.size(), SegmentOutcome{false, gpu::Outcome::Completed, {}});
    gpu::Recording* raw = rec.get();
    rec->onSegment([this, &inst, &o, ui, raw](gpu::SegmentEvent& ev) {
      SegmentOutcome& so = o[ev.segment()];
      so.outcome = ev.completion().outcome;
      if (so.outcome != gpu::Outcome::Completed) return;
      if (hook) hook(ui, ev.segment(), *raw);
      so.verdict = judge(inst, ui, ev.segment(), *raw);
      if (so.verdict.reject) ev.reject("overflowed");  // short: the layer takes a std::string, and this one needs no heap
    });
    if (threads <= 1) {
      if (!record(inst, ui, *rec, dev, ctx, &e)) return failed("unit " + std::to_string(ui) + ": " + e);
    } else {
      // Each list by one thread, several at once (the layer's Recording role); the instance is read by all of them.
      const std::uint32_t lists = std::uint32_t(u.graph.lists.size());
      std::vector<std::string> errors(lists);
      std::vector<char> ok(lists, 0);
      std::atomic<std::uint32_t> next{0};
      const std::uint32_t n = std::min(threads, lists);
      std::vector<std::exception_ptr> thrown(n);  // each worker's exception, for this thread to raise once all joined
      {
        std::vector<std::jthread> workers;  // joined on every exit, a failure to start the next one's included
        workers.reserve(n);
        for (std::uint32_t t = 0; t < n; ++t)
          workers.emplace_back([&, t]() {
            try {
              for (std::uint32_t l = next++; l < lists; l = next++)
                ok[l] = record_list(inst, ui, l, *rec, dev, ctx, &errors[l]);
            } catch (...) {
              thrown[t] = std::current_exception();
            }
          });
      }
      for (const std::exception_ptr& x : thrown)
        if (x) std::rethrow_exception(x);
      for (std::uint32_t l = 0; l < lists; ++l)
        if (!ok[l]) return failed("unit " + std::to_string(ui) + ": " + errors[l]);
      if (rec->state() == gpu::RecordingState::Refused)
        return failed("unit " + std::to_string(ui) + ": the recording was refused: " + rec->refusal());
    }
    for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
      gpu::SegmentRef ref{rec, s};
      const gpu::Serial serial = dev.submit(std::span<const gpu::SegmentRef>(&ref, 1));
      if (!serial)
        return failed("unit " + std::to_string(ui) + " segment " + std::to_string(s) + " was not submitted: " + rec->refusal());
      o[s].submitted = true;
      if (pipelined) {
        pending.push_back({serial, ui, s});
        continue;
      }
      complete({serial, ui, s});
      if (o[s].outcome != gpu::Outcome::Completed || o[s].verdict.retry) {
        if (s + 1 < u.graph.segments.size()) rec->drop();
        break;
      }
    }
  }
  drain();
  for (const std::shared_ptr<gpu::Frame>& f : prev)
    if (f && std::find(frames.begin(), frames.end(), f) == frames.end()) f->release();
  return out;
}

void Runner::release() {
  std::set<gpu::Frame*> done;
  for (const std::shared_ptr<gpu::Frame>& f : frames)
    if (f && done.insert(f.get()).second) f->release();
  frames.clear();
}

}  // namespace palladion::graph::test
