// The kinds of graph-check's part 2 arms (reuse_arms.h, register_reuse).
#include "reuse_arms.h"

#include <algorithm>
#include <stdexcept>

#include "../tests/test_kinds.h"
#include "kinds.h"
#include "palladion/shaders/pld_graph_reuse_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"
#include "pushes.h"

namespace palladion::graph::check {

namespace {

namespace sh = palladion::graph::shaders;
namespace rsh = palladion::graph::reuse_shaders;
namespace wpush = palladion::graph::reuse_shaders::push::reuse;

constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
constexpr std::uint32_t kC = gpu::kStageCompute;

struct WindowPush {
  std::uint32_t extent[2], present, pad;
  std::uint64_t input, frames[4], output;
};
static_assert(sizeof(WindowPush) == wpush::gWindow::size && offsetof(WindowPush, input) == wpush::gWindow::offset::input &&
              offsetof(WindowPush, frames) == wpush::gWindow::offset::before2 &&
              offsetof(WindowPush, output) == wpush::gWindow::offset::output);

void held(bool ok, const std::string& what, const std::string& error) {
  if (!ok) throw std::runtime_error("graph-check reuse " + what + ": " + error);
}

void add(Registry& r, Implementation i) {
  std::string e;
  const std::string id = i.id;
  held(r.add_implementation(std::move(i), &e), id, e);
}
void line(Registry& r, const std::string& kind, const std::string& group) {
  std::string e;
  for (gpu::DeviceClass c : kClasses) held(r.prefer(kind, c, {group}, &e), kind, e);
}

/// Kind `of` registered again as `id`, `shared`, with its one implementation.
NodeKind copied(const Registry& r, const std::string& of, const std::string& id) {
  NodeKind k = *r.kind(of);
  k.id = id;
  k.reuse = Reuse::Shared;
  return k;
}
Implementation copied(const Registry& r, const std::string& of, const std::string& kind, const std::string& id,
                      const std::string& group) {
  Implementation i = *r.implementation(of, of);
  i.kind = kind;
  i.id = id;
  i.group = group;
  return i;
}
void shared_copy(Registry& r, const std::string& of, const std::string& id) {
  std::string e;
  held(r.add_kind(copied(r, of, id), &e), id, e);
  add(r, copied(r, of, id, id, ""));
  line(r, id, id);
}

UseTemplate use(SlotRef s, gpu::Access a, std::uint16_t parts = 0) {
  UseTemplate u;
  u.slot = s;
  u.access = a;
  u.stages = kC;
  u.parts = parts;
  return u;
}
PassTemplate pass(std::string name, std::vector<UseTemplate> uses, Axis repeat = Axis::None) {
  PassTemplate p;
  p.name = std::move(name);
  p.uses = std::move(uses);
  p.repeat = repeat;
  p.cost = placeholder_cost();
  return p;
}
std::uint32_t groups(std::uint32_t n, std::uint32_t size) { return (n + size - 1) / size; }

gpu::ComputePipelineDesc pipeline(const std::shared_ptr<const gpu::ShaderModule>& m, const std::string& entry) {
  return {m, entry, m->id + "." + entry};
}
void declare(Executable& x, const std::shared_ptr<const gpu::ShaderModule>& m, const std::string& entry) {
  x.modules = {m};
  x.pipelines = {pipeline(m, entry)};
}

/// The bytes g.part.records lays its product out in: the picture's records, or the capacity's where it is learned larger.
std::uint64_t part_records(const SizeContext& c) {
  return std::max<std::uint64_t>(std::uint64_t(c.width) * c.height, c.learned.empty() ? 0 : c.learned[0].value_or(0));
}

/// The bytes of the slot a graph use of the pass names.
std::uint64_t slot_bytes(const RecordContext& c, std::uint32_t use) {
  return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes;
}

}  // namespace

void register_reuse(Registry& r) {
  std::string e;
  for (const char* of : {"g.over.u8", "g.lerp.h16", "g.mad.u8"}) shared_copy(r, of, std::string(of) + ".shared");
  shared_copy(r, "g.mad.h16", "g.src.shared");
  for (const char* of : {"g.shapes", "g.blur"}) shared_copy(r, of, std::string(of) + ".shared");

  // g.mad.h16.shared: two members, one dispatch or two halves; `load` is what the fused form's fit check reads.
  {
    const std::string id = "g.mad.h16.shared";
    NodeKind k = copied(r, "g.mad.h16", id);
    k.params.push_back(test::u32("load"));
    held(r.add_kind(std::move(k), &e), id, e);
    add(r, copied(r, "g.mad.h16", id, id + ".whole", id));
    Implementation halves = copied(r, "g.mad.h16", id, id + ".halves", id);
    halves.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("op", {use(SlotRef::input(0), gpu::Access::Read),
                              use(SlotRef::output(), gpu::Access::Write, UseTemplate::kPerRepetition)}, Axis::Tile)};
      return f;
    };
    halves.exec.sizes = [](const SizeContext&) {
      Sizes s;
      s.tiles = 2;
      return s;
    };
    halves.exec.record = [t = threads(sh::ops(), "csMad_h16")](RecordContext& c) {
      if (c.pipelines.empty()) return;
      gpu::PassEncoder* p = c.open();
      if (!p) return;
      const Value& v = c.nodes[0]->params[0];
      const std::uint32_t half = (c.height + 1) / 2, y = c.repetition ? half : 0, rows = c.repetition ? c.height - half : half;
      const OpPush push{{v.f[0], v.f[1], v.f[2], v.f[3]}, {v.f[4], v.f[5], v.f[6], v.f[7]}, {0, y}, {c.width, rows},
                        p->handle(c.uses[0][0]), p->handle(c.uses[1][0])};
      p->dispatch(c.pipelines[0], &push, sizeof push, groups(c.width, t[0]), groups(rows, t[1]));
      p->end();
    };
    add(r, std::move(halves));
    line(r, id, id);
  }

  // The fused forms, with the kernels of the fusion arm's.
  const auto fused = [&](const char* of, const std::vector<std::string>& links, const std::string& member) {
    FusedForm f;
    for (const FusedForm* x : r.fused_forms())
      if (x->id == of) f = *x;
    f.id = std::string(of) + ".shared";
    for (std::size_t l = 0; l < links.size(); ++l) f.chain[l].kind = f.chain[l].group = links[l];
    f.chain[0].member = member;
    if (!member.empty())
      f.exec.fits = [](const FitContext& c) { return c.within("load", c.nodes[0]->params[1].u, kReuseLoadMost); };
    const std::string id = f.id;
    held(r.add_fused(std::move(f), &e), id, e);
  };
  fused("g.fuse.F1", {"g.mad.h16.shared", "g.over.f32"}, "g.mad.h16.shared.whole");
  fused("g.fuse.F2", {"g.over.u8.shared", "g.lerp.f32"}, "");
  fused("g.fuse.F3", {"g.lerp.h16.shared", "g.mad.u8.shared", "g.over.f32"}, "");
  fused("g.fuse.F4", {"g.mad.u8", "g.lerp.h16.shared", "g.mad.f32"}, "");

  // g.part.records and g.part.picture: a shared byte product whose size follows a capacity.
  {
    held(r.add_kind(copied(r, "g.tobytes", "g.part.records"), &e), "g.part.records", e);
    Implementation to = copied(r, "g.tobytes", "g.part.records", "g.part.records", "");
    to.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("tobytes", {use(SlotRef::input(0), gpu::Access::Read),
                                   use(SlotRef::output(), gpu::Access::Write, UseTemplate::kPerRepetition)}, Axis::Band)};
      f.capacities = {"records"};
      return f;
    };
    to.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{part_records(c) * 16}}; };
    to.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.bands = parts_of(part_records(c) * 16, 16, c.slot_bytes_limit);
      return s;
    };
    // Every part but the last holds as many records; what lies past the picture is not written, and no reader reads it.
    to.exec.record = [t = threads_1d(sh::kinds(), "csToBytes")](RecordContext& c) {
      if (c.pipelines.empty()) return;
      gpu::PassEncoder* p = c.open();
      if (!p) return;
      const std::uint64_t all = c.sizes.output_bytes[0][0] / 16, total = std::uint64_t(c.width) * c.height;
      const std::uint64_t n = slot_bytes(c, c.uses[1][0]) / 16;
      const std::uint64_t per = c.repetition + 1 < c.count || c.count == 1 ? n : (all - n) / (c.count - 1);
      const std::uint64_t first = per * c.repetition;
      if (first < total) {
        const std::uint32_t count = std::uint32_t(std::min(n, total - first));
        const RecordsPush push{p->address(c.uses[1][0]), c.width, std::uint32_t(first), count, 0, p->handle(c.uses[0][0]), 0};
        p->dispatch(c.pipelines[0], &push, sizeof push, groups(count, t[0]));
      }
      p->end();
    };
    add(r, std::move(to));
    line(r, "g.part.records", "g.part.records");

    NodeKind k = *r.kind("g.frombytes");
    k.id = "g.part.picture";
    held(r.add_kind(std::move(k), &e), "g.part.picture", e);
    Implementation from = copied(r, "g.frombytes", "g.part.picture", "g.part.picture", "");
    from.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("frombytes", {use(SlotRef::input(0), gpu::Access::Read), use(SlotRef::output(), gpu::Access::Write)})};
      return f;
    };
    from.exec.sizes = nullptr;
    from.exec.record = [t = threads_1d(sh::kinds(), "csFromBytes")](RecordContext& c) {
      if (c.pipelines.empty()) return;
      gpu::PassEncoder* p = c.open();
      if (!p) return;
      const std::uint64_t total = std::uint64_t(c.width) * c.height;
      std::uint64_t first = 0;
      for (const std::uint32_t part : c.uses[0]) {  // the stored product's parts, however many it has
        const std::uint64_t n = slot_bytes(c, part) / 16;
        if (first < total) {
          const std::uint32_t count = std::uint32_t(std::min(n, total - first));
          const RecordsPush push{p->address(part), c.width, std::uint32_t(first), count, 0, 0, p->handle(c.uses[1][0])};
          p->dispatch(c.pipelines[0], &push, sizeof push, groups(count, t[0]));
        }
        first += n;
      }
      p->end();
    };
    add(r, std::move(from));
    line(r, "g.part.picture", "g.part.picture");
  }

  // g.window.
  {
    NodeKind k;
    k.id = "g.window";
    k.stage = Stage::Frame;
    PortDecl frames = test::port("frames", test::display());
    frames.list = frames.optional = frames.other_frames = true;
    k.inputs = {test::port("in", test::display()), frames};
    k.output = r.kind("g.mad.f32")->output;  // its first port's
    held(r.add_kind(std::move(k), &e), "g.window", e);
    Implementation i;
    i.kind = i.id = "g.window";
    i.classes = {kClasses[0], kClasses[1]};
    i.forms = {"g.f32", "", {}};
    i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
      std::vector<UseTemplate> u{use(SlotRef::output(), gpu::Access::Write), use(SlotRef::input(0), gpu::Access::Read)};
      for (std::uint32_t k = 0; k < s[0].inputs[1].size(); ++k)
        u.push_back(use(SlotRef::input(1, std::int32_t(k)), gpu::Access::Read));
      Fragment f;
      f.passes = {pass("window", std::move(u))};
      return f;
    };
    i.exec.record = [t = threads(rsh::reuse(), "csWindow")](RecordContext& c) {
      if (c.pipelines.empty()) return;
      // One binding for each neighbour the graph has and none for one outside the scene: anything else records nothing,
      // and the layer refuses the recording.
      const std::vector<Input>& frames = c.nodes[0]->inputs[1];
      if (c.uses.size() != frames.size() + 2) return;
      for (std::size_t k = 0; k < frames.size(); ++k)
        if (c.uses[k + 2].size() != std::size_t(frames[k].present)) return;
      gpu::PassEncoder* p = c.open();
      if (!p) return;
      WindowPush push{{c.width, c.height}, 0, 0, p->handle(c.uses[1][0]), {}, p->handle(c.uses[0][0])};
      for (std::size_t k = 0; k < frames.size(); ++k) {
        if (!frames[k].present) continue;
        const std::int32_t o = frames[k].offset;
        const std::uint32_t at = std::uint32_t(o < 0 ? o + 2 : o + 1);
        push.present |= 1u << at;
        push.frames[at] = p->handle(c.uses[k + 2][0]);
      }
      p->dispatch(c.pipelines[0], &push, sizeof push, groups(c.width, t[0]), groups(c.height, t[1]));
      p->end();
    };
    declare(i.exec, rsh::reuse(), "csWindow");
    add(r, std::move(i));
    line(r, "g.window", "g.window");
  }
}

ReuseWorld reuse_world(const Exec& base, bool submit_waits, std::string* error) {
  Registry reg(*(base.registry ? base.registry : world()));
  register_reuse(reg);
  ReuseWorld w;
  w.registry = reg.freeze(error);
  if (!w.registry) return w;
  w.bench.device = base.device;
  w.bench.registry = w.registry;
  w.bench.pipelines = Pipelines::warm(*w.registry, *base.device, base.pipelines.get(), error);
  w.bench.kernels = base.kernels;
  w.bench.settle = base.settle;
  w.bench.submit_waits = submit_waits;
  w.bench.reuse_scratch = base.reuse_scratch;
  w.bench.placed_by_lifetime = base.placed_by_lifetime;
  w.bench.lifetime_fill = base.lifetime_fill;
  return w;
}

}  // namespace palladion::graph::check
