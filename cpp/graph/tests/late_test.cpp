// A texture with every smaller copy of it as a table (Component::levels), and CPU work that writes its handle: it runs as
// the work's first pass with a kernel is opened, in memory of the recording's own (Fragment::late). On the trace device.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <mutex>

#include "support.h"

namespace palladion::graph::test {
namespace {

using gpu::Access;
constexpr Access R = Access::Read, W = Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute, kCopy = gpu::kStageCopy;

ProductType map_type(std::uint32_t w, std::uint32_t h) {
  ProductType t{Domain::Data, Structure::Records, Coverage::None, {}};
  t.raster.grid = Grid::extent(w, h);
  return t;
}
std::uint32_t levels_of(std::uint32_t w, std::uint32_t h) { return std::uint32_t(std::bit_width(std::max(w, h))); }

/// What the reader's CPU work was handed, and what its passes see of the maps.
struct Log {
  std::mutex m;
  std::uint32_t passes = 0;  // of the reader, so far opened
  struct Cpu {
    std::uint32_t passes = 0;  // opened before it ran
    std::vector<std::size_t> stream;
    std::vector<std::uint64_t> handles;
  };
  std::vector<Cpu> cpu;
  std::vector<std::vector<std::uint64_t>> seen;  // per pass of the reader: the handles of its uses of the maps
  std::vector<std::uint32_t> copied;             // the levels copied into
};

/// t.map (stage 1: `width` by `height`, as a texture with levels in form t.levels: each filled by a copy) and t.shown
/// (stage 6: `in`, and `maps`, a list: a fill, then two kernels).
struct Maps : World {
  Log log;
  explicit Maps(const std::function<void(Fragment&)>& edit = {}) {
    Component c;
    c.name = "levels", c.format = gpu::Format::RGBA16Float, c.usage = gpu::kTexSampled | gpu::kTexCopyDst, c.levels = true;
    std::string e;
    if (!r.add_form({"t.levels", {c}, "", false}, &e)) throw std::runtime_error(e);
    NodeKind make;
    make.id = "t.map", make.stage = Stage::Data;
    make.params = {u32("width"), u32("height")};
    make.output = [](const TypeArgs& a) { return map_type(a.params[0].u, a.params[1].u); };
    r.add_kind(std::move(make));
    NodeKind shown;
    shown.id = "t.shown", shown.stage = Stage::Frame;
    shown.inputs = {port("in", display()), port("maps", map_type(1, 1))};
    shown.inputs[1].list = true;
    shown.output = as_port(0);
    r.add_kind(std::move(shown));

    Implementation m = impl("t.map", "t.map", "", {"t.levels", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("texels")};
      f.passes = {pass("make", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC)}),
                  pass("level", gpu::PassKind::Copy, {use(SlotRef::own(0), R, kCopy), use(SlotRef::output(Port::Main, 0), W, kCopy, 0, true)}, Axis::Tile)};
      return f;
    });
    m.exec.sizes = [](const SizeContext& c) {
      const std::uint32_t w = c.nodes[0]->params[0].u, h = c.nodes[0]->params[1].u;
      Sizes z;
      z.slots = {std::uint64_t(w) * h * 16 + 4096};
      z.tiles = levels_of(w, h);
      return z;
    };
    m.exec.record = [this](RecordContext& c) {
      if (c.template_index == 1) {
        const std::uint32_t l = c.repetition, w = std::max(1u, c.nodes[0]->params[0].u >> l), h = std::max(1u, c.nodes[0]->params[1].u >> l);
        EXPECT_TRUE(c.list.copy(c.pass, 0, 0, std::uint64_t(w) * h * 8, l, w * 8));
        std::lock_guard g(log.m);
        log.copied.push_back(l);
        return;
      }
      if (gpu::PassEncoder* const e = c.open()) e->dispatch(c.pipelines[0], nullptr, 0, 1), e->end();
    };
    add(r, std::move(m));
    line(r, "t.map", {"t.map"});

    Implementation s = impl("t.shown", "t.shown", "", {"t.rgba16", "", {{"t.rgba16"}, {"t.levels"}}}, [edit](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("heads", gpu::Memory::Stream), bytes("work"), bytes("lamps", gpu::Memory::Stream)};
      f.passes = {pass("clear", gpu::PassKind::Fill, {use(SlotRef::own(1), W, kCopy)}),
                  pass("find", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), R, kC), use(SlotRef::own(1), Access::ReadWrite, kC)}),
                  pass("shade", gpu::PassKind::Compute,
                       {use(SlotRef::input(1, SlotRef::kStep), R, kC), use(SlotRef::own(0), R, kC), use(SlotRef::own(1), R, kC), use(SlotRef::own(2), R, kC),
                        use(SlotRef::output(), W, kC)})};
      f.cpu = true;
      if (edit) edit(f);
      return f;
    });
    s.exec.sizes = [](const SizeContext&) {
      Sizes z;
      z.slots = {256, 512, 1024};
      return z;
    };
    s.exec.cpu = [this](const CpuContext& c) {
      std::lock_guard g(log.m);
      Log::Cpu x{log.passes, {}, {c.handles.begin(), c.handles.end()}};
      for (const std::span<std::byte> b : c.stream) x.stream.push_back(b.size());
      log.cpu.push_back(std::move(x));
    };
    s.exec.record = [this](RecordContext& c) {
      if (c.tmpl.kind == gpu::PassKind::Fill) {
        c.list.fill(c.pass, 0, 512, 0);
        return;
      }
      gpu::PassEncoder* const e = c.list.compute(c.pass);  // as `open` does
      if (!e) return;
      std::vector<std::uint64_t> seen;
      if (c.template_index == 2)
        for (const std::uint32_t u : c.uses[0]) seen.push_back(e->handle(u));
      {
        std::lock_guard g(log.m);
        ++log.passes;
        log.seen.push_back(std::move(seen));
      }
      e->dispatch(c.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    add(r, std::move(s));
    line(r, "t.shown", {"t.shown"});
  }
  Graph graph(std::uint32_t w, std::uint32_t h) const {
    GraphBuilder b(*snapshot());
    const NodeRef s = b.add("t.shown", {}, {{Input::of(b.add("t.fill", den1()))}, {Input::of(b.add("t.map", {Value::u32(w), Value::u32(h)}))}});
    b.picture(s);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(s)}}));
    return built(b.build());
  }
};

struct Case {
  ResolvedPreset preset;
  Planned planned;
  Graph graph;
  InstanceContext ctx;
  Instantiated in;
};
std::unique_ptr<Case> make(const Maps& w, Resolver& res, std::uint32_t width, std::uint32_t height) {
  auto c = std::make_unique<Case>();
  c->graph = w.graph(width, height), c->preset = w.preset(), c->planned = plan_of(c->graph, c->preset, w.r);
  EXPECT_TRUE(c->planned.plan) << c->planned.error;
  if (!c->planned.plan) return c;
  c->ctx = w.context(c->graph, c->planned.canonical, *c->planned.plan, c->preset, res);
  c->in = instantiate(c->ctx);
  EXPECT_TRUE(c->in.instance) << c->in.error;
  return c;
}

TEST(Late, ATableIsATextureWithEveryLevelOfItsOwnExtent) {
  Maps w;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const auto c = make(w, res, 100, 30);
  ASSERT_TRUE(c->in.instance);
  const Unit& u = c->in.instance->units.back();
  const std::int64_t s = slot_of(u, "t.levels");
  ASSERT_GE(s, 0) << c->in.instance->print();
  const gpu::SlotDecl& d = u.graph.slots[std::size_t(s)];
  EXPECT_EQ(d.kind, gpu::SlotKind::Texture);
  EXPECT_EQ(d.texture.width, 100u);
  EXPECT_EQ(d.texture.height, 30u);
  EXPECT_EQ(d.texture.levels, 7u);
}

TEST(Late, CpuWorkIsHandedTheHandlesAsTheFirstKernelsPassOpens) {
  Maps w;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const auto c = make(w, res, 100, 30);
  ASSERT_TRUE(c->in.instance);
  EXPECT_NE(c->planned.plan->print().find("cpu late "), std::string::npos) << c->planned.plan->print();
  Runner run(*w.td);
  std::string e;
  for (std::uint32_t k = 1; k <= 2; ++k) {  // each recording is told its own
    w.log.passes = 0, w.log.cpu.clear(), w.log.seen.clear(), w.log.copied.clear();
    ASSERT_EQ(run.run(*c->in.instance, c->ctx, &e).size(), c->in.instance->units.size()) << e;
    EXPECT_EQ(w.log.copied, (std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5, 6}));
    ASSERT_EQ(w.log.cpu.size(), 1u);
    EXPECT_EQ(w.log.cpu[0].passes, 0u) << "before the first kernel is dispatched";
    EXPECT_EQ(w.log.cpu[0].stream, (std::vector<std::size_t>{256, 0, 1024})) << "also what that pass does not read itself";
    ASSERT_EQ(w.log.cpu[0].handles.size(), 1u);
    EXPECT_NE(w.log.cpu[0].handles[0], 0u);
    ASSERT_EQ(w.log.seen.size(), 2u);
    EXPECT_EQ(w.log.seen[1], w.log.cpu[0].handles) << "what the kernel that reads the texture names it by";
    run.release();
  }
  EXPECT_EQ(w.td->device().errorCount(), 0u);
}

TEST(Late, AMalformedAskIsADefectNamed) {
  struct Bad {
    std::function<void(Fragment&)> edit;
    const char* want;
  };
  const Bad all[] = {
      {[](Fragment& f) { f.cpu = false, f.late.emplace(); }, "and it has none (Fragment::cpu)"},
      {[](Fragment& f) { f.late = {SlotRef::own(1)}; }, "which is no one component of an element of an input"},
      {[](Fragment& f) { f.late = {SlotRef::input(1, 3, 0)}; }, "which it has not"},
  };
  for (const Bad& b : all) {
    Maps w(b.edit);
    const Planned p = plan_of(w.graph(8, 8), w.preset(), w.r);
    EXPECT_FALSE(p.plan);
    EXPECT_NE(p.error.find(b.want), std::string::npos) << p.error;
  }
}

}  // namespace
}  // namespace palladion::graph::test
