// An own slot a frame has none of (Sizes::absent): the frame is the one a member that never declared the slot makes, in
// each form a work may run in; what is refused; and what a retry holds to. On the trace device.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <regex>

#include "support.h"

namespace palladion::graph::test {
namespace {

using gpu::Access;
using gpu::DeviceClass;
using gpu::PassKind;
constexpr Access R = Access::Read, W = Access::Write, RW = Access::ReadWrite;
constexpr std::uint32_t kC = gpu::kStageCompute, kCopy = gpu::kStageCopy;
constexpr DeviceClass kBoth[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
using Tuning = std::vector<std::pair<std::string, std::uint64_t>>;
using Plan1 = std::function<Fragment(std::span<const NodeShape>)>;
using Sizes1 = std::function<Sizes(const SizeContext&)>;

/// What the record callbacks, the CPU work and the judges of a run were handed.
struct Log {
  std::mutex m;
  std::map<std::string, std::vector<std::size_t>> uses;  // per pass template: how many graph uses each of its uses became
  std::map<std::string, std::size_t> row;                // per pass template with a table: its row's bytes
  std::vector<std::vector<std::size_t>> cpu;             // per CPU call: each region's bytes
  std::vector<std::uint32_t> points;                     // the judged points asked
};

struct Kind {
  std::string id = "t.part";
  Plan1 plan;
  Sizes1 sizes;
  Plan1 published;  // Executable::plan_published, of a kind stored Shared
  bool ids = false, regional = false, list = false;
  std::function<bool(const FitContext&)> fits;
  std::function<void(RecordContext&)> record;  // none: exec_kinds.h's, logged
};

/// The test kinds, and one of this file's: stage 6, its input `in` (a list with `list`), judged by its pools' headers.
struct Parts : World {
  Log log;
  explicit Parts(const Kind& k, DeviceClass c = DeviceClass::VulkanCore) : World(false, c) { kind(k); }
  void kind(const Kind& k) {
    NodeKind n;
    n.id = k.id;
    n.stage = Stage::Frame;
    n.inputs = {port("in", display())};
    n.inputs[0].list = k.list;
    n.params = {u32("seed")};
    n.output = as_port(0);
    n.ids = k.ids;
    if (k.published) n.reuse = Reuse::Shared;
    r.add_kind(n);
    Implementation i = impl(k.id, k.id, "", PortForms{"t.rgba16", k.ids ? "t.ids" : "", {}},
                            [plan = k.plan](std::span<const NodeShape> s, const PlanContext&) { return plan(s); });
    executable(i.exec, k);
    add(r, std::move(i));
    line(r, k.id, {k.id});
  }
  void executable(Executable& x, const Kind& k) {
    x.sizes = k.sizes;
    x.regional = k.regional;
    x.fits = k.fits;
    if (k.published) x.plan_published = [plan = k.published](std::span<const NodeShape> s, const PlanContext&) { return plan(s); };
    x.cpu = [this](const CpuContext& c) {
      std::lock_guard l(log.m);
      log.cpu.emplace_back();
      for (const std::span<std::byte> s : c.stream) log.cpu.back().push_back(s.size());
    };
    x.judge = [this](std::uint32_t point, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      log.points.push_back(point);
      gpu::BumpCounterWords w;
      std::memcpy(&w, words[0].data(), sizeof w);
      if (w.overflowed(gpu::BumpForm::Unguarded)) j.overflowed(0, w.demand(gpu::BumpForm::Unguarded));
      return j;
    };
    if (k.record) x.record = k.record;
    else x.record = [this, plain = x.record](RecordContext& c) {
      std::vector<std::size_t> n;
      for (const auto& u : c.uses) n.push_back(u.size());
      if (c.tmpl.table) {
        gpu::PassEncoder* e = c.open();
        if (!e) return;
        const std::size_t row = c.table(*e).bytes.size();
        e->dispatch(c.pipelines[0], nullptr, 0, 1);
        e->end();
        std::lock_guard l(log.m);
        log.row[c.tmpl.name] = row;
      } else {
        plain(c);
      }
      std::lock_guard l(log.m);
      log.uses[c.tmpl.name] = std::move(n);
    };
  }
};

struct Made {
  Graph graph;
  ResolvedPreset preset;
  Planned planned;
  std::unique_ptr<LocalResolver> res;
  InstanceContext ctx;
  Instantiated in;
};
std::unique_ptr<Made> make(const Parts& w, Graph g, const Tuning& tuning = {},
                           const std::function<void(InstanceContext&)>& with = {}) {
  auto m = std::make_unique<Made>();
  m->graph = std::move(g);
  m->preset = w.preset(tuning);
  m->planned = plan_of(m->graph, m->preset, w.r);
  EXPECT_TRUE(m->planned.plan) << m->planned.error;
  if (!m->planned.plan) return m;
  m->res = std::make_unique<LocalResolver>(w.td->device(), w.td->device().derivedBudget());
  m->ctx = w.context(m->graph, m->planned.canonical, *m->planned.plan, m->preset, *m->res);
  if (with) with(m->ctx);
  m->in = instantiate(m->ctx);
  return m;
}
Graph one(const Parts& w) { return chain(*w.snapshot(), {{"t.part", seed(1)}}); }

/// An instance's print less what the fragment's own numbering puts in it (a slot's key, a judged point's index, a pass
/// template's) and the lines that name what is absent: its units, reservations, slots and their bytes, segments, lists, passes, uses and runs.
std::string shape(const Instance& in) {
  static const std::regex numbering(" key \\d+| point \\d+|, pass \\d+"), absent("work \\d+ node \\d+ absent:[^\\n]*\\n");
  return std::regex_replace(std::regex_replace(in.print(), absent, ""), numbering, "");
}

void refused(const Made& m, const std::vector<std::string>& wants) {
  ASSERT_FALSE(m.in.instance) << m.in.instance->print();
  ASSERT_TRUE(m.in.refusal) << m.in.error;
  EXPECT_EQ(m.in.refusal->kind, Refusal::Kind::Defect) << m.in.error;
  EXPECT_EQ(m.in.refusal->node, node_of(m.planned, "t.part"));
  for (const std::string& want : wants) EXPECT_NE(m.in.error.find(want), std::string::npos) << want << " in: " << m.in.error;
}

/// Runs an instance, each segment completing: its outcome per unit.
std::vector<UnitOutcome> ran(Parts& w, const Made& m, const Instance& in, Runner& run) {
  std::string e;
  std::vector<UnitOutcome> out = run.run(in, m.ctx, &e);
  EXPECT_FALSE(out.empty()) << e;
  EXPECT_EQ(w.td->device().errorCount(), 0u);
  return out;
}

// ---- A node with a part only some frames have -----------------------------------------------------------------------

/// A fragment built with a name for each own slot: `own` gives the reference of the one named.
struct Named {
  Fragment f;
  void slot(SlotTemplate s) { f.slots.push_back(std::move(s)); }
  std::uint32_t at(const std::string& role) const {
    for (std::uint32_t k = 0; k < f.slots.size(); ++k)
      if (f.slots[k].role == role) return k;
    throw std::runtime_error("no slot " + role);
  }
  SlotRef own(const std::string& role) const { return SlotRef::own(at(role)); }
};

SlotTemplate target(const std::string& role) {
  return texture(role, gpu::Format::RGBA16Float, gpu::kTexSampled | gpu::kTexColorTarget);
}

/// Solids drawn and counted (heads), judged; and with `glass` a part of its own: a cleared pool, a pass that draws into a
/// target, reads stream data of its CPU work and a table, a counter's copy and a judged point before the solids', and
/// uses of its slots in the pass that makes the picture. The glass's slots and passes lie between the solids'.
Fragment picture(std::span<const NodeShape> s, bool glass) {
  Named n;
  Fragment& f = n.f;
  n.slot(bytes("draws", gpu::Memory::Stream));
  if (glass) {
    n.slot(bytes("glass.values", gpu::Memory::Stream));
    n.slot(bytes("glass.table", gpu::Memory::Stream));
    n.slot(bytes("glass.pool"));
    n.slot(target("glass.colour"));
    n.slot(bytes("glass.report", gpu::Memory::Readback));
  }
  n.slot(bytes("heads"));
  n.slot(target("colour"));
  n.slot(bytes("report", gpu::Memory::Readback));
  const auto add = [&](PassTemplate p) -> PassTemplate& { return f.passes.emplace_back(std::move(p)); };
  add(pass("clear", PassKind::Fill, {use(n.own("heads"), W, kCopy)}));
  if (glass) add(pass("glass.clear", PassKind::Fill, {use(n.own("glass.pool"), W, kCopy)}));
  add(pass("draw", PassKind::Render, {use(SlotRef::input(0), R, gpu::kStageFragment), use(n.own("draws"), R, gpu::kStageVertex),
                                      use(n.own("colour"), W, gpu::kStageColorTarget)}));
  if (glass) {
    PassTemplate& p = add(pass("glass.list", PassKind::Compute,
                               {use(n.own("glass.values"), R, kC), use(n.own("glass.table"), R, kC),
                                use(n.own("heads"), R, kC), use(n.own("glass.pool"), RW, kC)}));
    p.table = n.at("glass.table");
    add(pass("glass.draw", PassKind::Render, {use(n.own("glass.pool"), R, gpu::kStageVertex),
                                              use(n.own("glass.colour"), W, gpu::kStageColorTarget)}));
    add(pass("glass.count", PassKind::Copy, {use(n.own("glass.pool"), R, kCopy), use(n.own("glass.report"), W, kCopy)}));
  }
  std::vector<UseTemplate> uses = {use(SlotRef::input(0), R, kC), use(n.own("colour"), R, kC), use(n.own("heads"), RW, kC)};
  if (glass) uses.insert(uses.begin() + 1, {use(n.own("glass.colour"), R, kC), use(n.own("glass.pool"), R, kC)});
  uses.push_back(use(SlotRef::output(), W, kC));
  if (s.back().ids) uses.push_back(use(SlotRef::output(Port::Ids, SlotRef::kAll, std::uint32_t(s.size() - 1)), W, kC));
  add(pass("resolve", PassKind::Compute, uses));
  add(pass("count", PassKind::Copy, {use(n.own("heads"), R, kCopy), use(n.own("report"), W, kCopy)}));
  add(pass("finish", PassKind::Compute, {use(n.own("heads"), R, kC), use(SlotRef::output(), RW, kC)}));
  if (glass) f.judged.push_back({"glass", {n.at("glass.report")}});
  f.judged.push_back({"heads", {n.at("report")}});
  f.capacities = {"heads"};
  f.cpu = true;
  return f;
}
/// The slots of a fragment whose roles begin with "glass.".
std::vector<std::uint32_t> glass_of(const Fragment& f) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t t = 0; t < f.slots.size(); ++t)
    if (f.slots[t].role.starts_with("glass.")) out.push_back(t);
  std::ranges::reverse(out);  // in any order
  return out;
}
Sizes sizes_of(const SizeContext& c, bool without) {
  Sizes s;
  for (const SlotTemplate& t : c.fragment.slots)
    s.slots.push_back(t.role.starts_with("glass.") ? 5000 : t.role == "heads" ? 4 * c.learned[0].value_or(256) : 1024);
  s.reserve.assign(s.slots.size(), 0);
  for (std::uint32_t t = 0; t < s.slots.size(); ++t)
    if (c.fragment.slots[t].memory == gpu::Memory::Stream) s.reserve[t] = 2 * s.slots[t];
  if (without) s.absent = glass_of(c.fragment);
  return s;
}
/// `glass`: the member declares the part; `without`: this frame has none of it.
Kind part(bool glass, bool without) {
  Kind k;
  k.plan = [glass](std::span<const NodeShape> s) { return picture(s, glass); };
  k.sizes = [without](const SizeContext& c) { return sizes_of(c, without); };
  return k;
}

/// The instance of a frame without the part, `with` it declared, is the one of the member that lacks it, in `graph`;
/// and a frame that has it is another. `tune` and `with`, as make's.
void same(const std::function<Kind(bool glass, bool without)>& kind, const std::function<Graph(const Parts&)>& graph,
          const Tuning& tune, DeviceClass cls, const std::function<void(InstanceContext&)>& with = {},
          const std::function<void(const Instance&)>& also = {}) {
  Parts there(kind(true, false), cls), gone(kind(true, true), cls), never(kind(false, false), cls);
  const auto a = make(there, graph(there), tune, with), b = make(gone, graph(gone), tune, with),
             c = make(never, graph(never), tune, with);
  ASSERT_TRUE(a->in.instance) << a->in.error;
  ASSERT_TRUE(b->in.instance) << b->in.error;
  ASSERT_TRUE(c->in.instance) << c->in.error;
  EXPECT_EQ(shape(*b->in.instance), shape(*c->in.instance));
  EXPECT_NE(shape(*a->in.instance), shape(*c->in.instance));
  EXPECT_EQ(a->in.instance->print().find("absent:"), std::string::npos);
  EXPECT_EQ(a->planned.plan->print(), b->planned.plan->print()) << "the plan says nothing of a frame";
  for (const Unit& u : b->in.instance->units) EXPECT_EQ(check_unit(u, cls), "");
  if (also) also(*b->in.instance);
}

TEST(Absent, AFrameWithoutASlotIsTheOneOfAMemberThatNeverDeclaredIt) {
  for (const DeviceClass cls : kBoth)
    for (const Tuning& t : {Tuning{}, Tuning{{"lists_per_frame", 3}}, Tuning{{"dispatch_ns", 11'000}}})
      for (const bool reuse : {true, false})
        for (const std::uint32_t fill : {0u, 2u}) {
          SCOPED_TRACE(std::string(gpu::className(cls)) + " " + (t.empty() ? "" : t[0].first) + " reuse " +
                       std::to_string(reuse) + " fill " + std::to_string(fill));
          same(part, one, t, cls, [&](InstanceContext& c) { c.reuse_scratch = reuse, c.lifetime_fill = fill; });
        }
}

TEST(Absent, WhatIsHandedToTheCallbacksTheCpuWorkAndTheJudge) {
  Parts w(part(true, true));
  const auto m = make(w, one(w));
  ASSERT_TRUE(m->in.instance) << m->in.error;
  EXPECT_NE(m->in.instance->print().find("absent: 'glass.values' 'glass.table' 'glass.pool' 'glass.colour' 'glass.report'; "
                                         "passes not emitted: 'glass.clear' 'glass.list' 'glass.draw' 'glass.count'\n"),
            std::string::npos)
      << m->in.instance->print();
  Runner run(*w.td);
  ran(w, *m, *m->in.instance, run);
  run.release();
  EXPECT_FALSE(w.log.uses.contains("glass.list"));
  // Its input, the glass's colour and pool, its own colour and counters, the output.
  EXPECT_EQ(w.log.uses.at("resolve"), (std::vector<std::size_t>{1, 0, 0, 1, 1, 1}));
  ASSERT_EQ(w.log.cpu.size(), 1u);
  EXPECT_EQ(w.log.cpu[0], (std::vector<std::size_t>{1024, 0, 0, 0, 0, 0, 0, 0, 0}));
  EXPECT_EQ(w.log.points, std::vector<std::uint32_t>{1}) << "the other point keeps its index";
  Parts full(part(true, false));
  const auto a = make(full, one(full));
  ASSERT_TRUE(a->in.instance) << a->in.error;
  Runner again(*full.td);
  ran(full, *a, *a->in.instance, again);
  again.release();
  EXPECT_EQ(full.log.row.at("glass.list"), 5000u);
  EXPECT_EQ(full.log.points, (std::vector<std::uint32_t>{0, 1}));
}

// ---- The forms a work may run in ---------------------------------------------------------------------------------------

// A stage of a run of regional nodes, and one the time rule cuts alone: the first pass and its scratch gone.
TEST(Absent, ARegionalNodesRunIsTheSame) {
  const auto kind = [](bool glass, bool without) {
    Kind k;
    k.regional = true;
    k.plan = [glass](std::span<const NodeShape>) {
      Named n;
      if (glass) n.slot(target("glass.tint")), n.f.slots[0].usage = gpu::kTexSampled | gpu::kTexStorage;
      std::vector<UseTemplate> uses{use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)};
      if (glass) {
        n.f.passes.push_back(pass("glass.tint", PassKind::Compute, {use(SlotRef::input(0), R, kC), use(n.own("glass.tint"), W, kC)}));
        uses.push_back(use(n.own("glass.tint"), R, kC));
      }
      n.f.passes.push_back(pass("main", PassKind::Compute, uses));
      return n.f;
    };
    k.sizes = [without](const SizeContext& c) {
      Sizes s;
      if (without) s.absent = glass_of(c.fragment);
      return s;
    };
    return k;
  };
  for (const DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    std::uint32_t bands = 0;
    same(kind, [](const Parts& w) { return chain(*w.snapshot(), {{"t.part", seed(1)}, {"t.part", seed(2)}}); },
         {{"band_bytes", 16'384}}, cls, {}, [&](const Instance& in) {
           for (const RunSite& r : in.units.back().runs) {
             bands = r.bands;
             EXPECT_EQ(r.works.size(), 2u);
           }
         });
    EXPECT_GT(bands, 1u);
    bands = 0;
    same(kind, one, {{"dispatch_ns", 11'000}}, cls, {}, [&](const Instance& in) {
      for (const RunSite& r : in.units.back().runs) {
        bands = r.bands;
        EXPECT_EQ(r.run, RunSite::kAlone);
      }
    });
    EXPECT_GT(bands, 1u);
  }
}

// Refused on apple_tile for a product in parts the time rule would cut: the pass named is the one it cuts, not one that
// isn't emitted before it.
TEST(Absent, ARefusalOfRowsNamesAnEmittedPass) {
  ExecOptions o;
  o.regional = o.ids_bytes = true;
  o.fusions = false;
  o.wrap = [](const std::string& id, Executable& x) {
    if (id != "t.ids_offset") return;
    x.plan = [plan = x.plan](std::span<const NodeShape> s, const PlanContext& c) {
      Fragment f = plan(s, c);
      f.slots.push_back(bytes("extra"));
      f.passes.insert(f.passes.begin(), pass("extra", PassKind::Compute, {use(SlotRef::own(std::uint32_t(f.slots.size() - 1)), W, kC)}));
      return f;
    };
    x.sizes = [sizes = x.sizes](const SizeContext& c) {
      Sizes s = sizes ? sizes(c) : Sizes{};
      s.absent = {std::uint32_t(c.fragment.slots.size() - 1)};
      return s;
    };
  };
  World w(false, DeviceClass::AppleTile, o);
  GraphBuilder b(*w.snapshot());
  const NodeRef a = b.add("t.ids_offset", amount(0.3f), {{Input::of(b.add("t.fill", den1()))}});
  b.picture(a);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(a)}}));
  b.root(RootKind::Ids, a);
  const Graph g = built(b.build());
  const ResolvedPreset pr = w.preset({{"dispatch_ns", 10'100}, {"slot_bytes_limit", 128}, {"target_memory", 1}, {"band_bytes", 0}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_FALSE(in.instance);
  EXPECT_NE(in.error.find("a product it writes is in parts"), std::string::npos) << in.error;
  ASSERT_TRUE(in.refusal);
  EXPECT_EQ(in.refusal->pass, 1u);
  EXPECT_GT(in.refusal->estimate_ps, in.refusal->bound_ps);
}

// A production for ids alone, beside the fused form that makes the main product: each names its own.
TEST(Absent, AShadowProductionIsTheSame) {
  for (const DeviceClass cls : kBoth) {
    SCOPED_TRACE(gpu::className(cls));
    const auto world = [&](bool glass, bool without) {
      Kind k = part(glass, without);
      k.ids = true;
      auto w = std::make_unique<Parts>(k, cls);
      FusedForm f;
      f.id = "t.fuse.part";
      f.chain = {{"t.tint", "t.tint"}, {"t.part", "t.part", 0}};
      f.classes = {DeviceClass::AppleTile, DeviceClass::VulkanCore};
      f.exec.plan = [glass](std::span<const NodeShape>, const PlanContext&) {
        NodeShape plain;  // it writes no ids
        Fragment x = picture({&plain, 1}, glass);
        for (PassTemplate& p : x.passes)
          for (UseTemplate& u : p.uses)
            if (u.slot.space == SlotRef::Space::Output) u.slot.link = 1;
        return x;
      };
      runs(f.exec, module("t.module.t.fuse.part"));
      w->executable(f.exec, k);
      std::string e;
      if (!w->r.add_fused(std::move(f), &e)) throw std::runtime_error(e);
      return w;
    };
    const auto graph = [](const Parts& w) {
      GraphBuilder b(*w.snapshot());
      const NodeRef t = b.add("t.tint", tint(0.5f), {{Input::of(b.add("t.fill", den1()))}});
      const NodeRef x = b.add("t.part", seed(1), {{Input::of(t)}});
      b.picture(x);
      b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(x)}}));
      b.root(RootKind::Ids, x);
      return built(b.build());
    };
    const auto gone = world(true, true), never = world(false, false);
    const auto b = make(*gone, graph(*gone)), c = make(*never, graph(*never));
    ASSERT_TRUE(b->in.instance) << b->in.error;
    ASSERT_TRUE(c->in.instance) << c->in.error;
    EXPECT_TRUE(std::ranges::any_of(b->in.instance->works, &Work::shadow)) << b->in.instance->print();
    EXPECT_TRUE(std::ranges::any_of(b->in.instance->works, [](const Work& x) { return x.links.size() == 2; }));
    EXPECT_EQ(shape(*b->in.instance), shape(*c->in.instance));
    Runner run(*gone->td);
    ran(*gone, *b, *b->in.instance, run);
    run.release();
  }
}

// A reader left with no judged point reads its views one storage at a time, as one that declares none does; it folds them
// as they come (stream_steps); and it takes its turn as an unjudged work does, beside a judged one and others.
TEST(Absent, AFoldWithNoJudgedPointLeftRecyclesItsViews) {
  const auto kind = [](bool glass, bool without) {
    Kind k;
    k.list = true;
    k.plan = [glass](std::span<const NodeShape>) {
      Named n;
      if (glass) n.slot(bytes("glass.report", gpu::Memory::Readback));
      n.f.passes.push_back(pass("fold", PassKind::Compute,
                                {use(SlotRef::input(0, SlotRef::kStep), R, kC), use(SlotRef::output(), W, kC, 0, true)}, Axis::Step));
      if (glass) {
        n.f.passes.push_back(pass("glass.count", PassKind::Compute, {use(SlotRef::output(), R, kC), use(n.own("glass.report"), W, kC)}));
        n.f.judged = {{"glass", {0}}};
      }
      return n.f;
    };
    k.sizes = [without](const SizeContext& c) {
      Sizes s;
      if (without) s.absent = glass_of(c.fragment);
      return s;
    };
    return k;
  };
  const auto graph = [](const Parts& w) {
    GraphBuilder b(*w.snapshot());
    std::vector<Input> views;
    for (std::uint32_t k = 0; k < 4; ++k) views.push_back(Input::of(b.add("t.view", seed(k), {{Input::of(b.add("t.fill", den1()))}})));
    const NodeRef pool = b.add("t.pool", seed(9), {{Input::of(b.add("t.fill", den1()))}});
    NodeRef x = b.add("t.mix", {}, {{Input::of(pool)}, {Input::of(b.add("t.part", seed(1), {views}))}});
    x = b.add("t.mix", {}, {{Input::of(x)}, {Input::of(b.add("t.offset", amount(0.5f), {{Input::of(b.add("t.fill", den1()))}}))}});
    b.picture(x);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(x)}}));
    return built(b.build());
  };
  for (const DeviceClass cls : kBoth)
    for (const auto& [stream_steps, recyclable] : {std::pair{0u, true}, std::pair{1u, true}, std::pair{0u, false}, std::pair{1u, false}}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + " stream_steps " + std::to_string(stream_steps) + (recyclable ? " recyclable" : ""));
      const auto world = [&](bool glass, bool without) {
        auto w = std::make_unique<Parts>(kind(glass, without), cls);
        Kind view;
        view.id = "t.view";
        view.plan = [recyclable](std::span<const NodeShape>) {
          Fragment f;
          f.passes = {pass("view", PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
          f.recyclable = recyclable;
          return f;
        };
        w->kind(view);
        return w;
      };
      const auto there = world(true, false), gone = world(true, true), never = world(false, false);
      const Tuning t{{"stream_steps", stream_steps}};
      const auto a = make(*there, graph(*there), t), b = make(*gone, graph(*gone), t), c = make(*never, graph(*never), t);
      ASSERT_TRUE(a->in.instance) << a->in.error;
      ASSERT_TRUE(b->in.instance) << b->in.error;
      ASSERT_TRUE(c->in.instance) << c->in.error;
      EXPECT_EQ(a->in.instance->units.back().recycling.views, 0u);
      EXPECT_EQ(b->in.instance->units.back().recycling.views, recyclable ? 4u : 0u) << b->in.instance->print();
      EXPECT_EQ(shape(*b->in.instance), shape(*c->in.instance));
    }
}

// ---- What an absent slot takes with it, and what it does not -------------------------------------------------------------

/// A kind of `f`, whose frame lacks `absent` and has `counts`.
Kind of(Fragment f, std::vector<std::uint32_t> absent, std::vector<Count> counts = {}) {
  Kind k;
  k.plan = [f](std::span<const NodeShape>) { return f; };
  k.sizes = [absent, counts](const SizeContext& c) {
    Sizes s;
    s.slots.assign(c.fragment.slots.size(), 1024);
    s.absent = absent;
    s.counts = counts;
    return s;
  };
  return k;
}
PassTemplate writes_out(std::vector<UseTemplate> also = {}) {
  also.push_back(use(SlotRef::output(), W, kC));
  return pass("main", PassKind::Compute, std::move(also));
}

// A pass that reads an absent slot is emitted; one that writes another slot too is; one that writes no other is not,
// whatever it reads; and what only that one read is still written.
TEST(Absent, APassGoesWithItsLastWrittenSlotAlone) {
  Fragment f;
  f.slots = {bytes("gone"), bytes("kept"), bytes("read by the gone")};
  f.passes = {pass("a", PassKind::Compute, {use(SlotRef::own(2), W, kC)}),
              pass("b", PassKind::Compute, {use(SlotRef::own(2), R, kC), use(SlotRef::own(0), W, kC)}),
              pass("c", PassKind::Compute, {use(SlotRef::own(0), RW, kC), use(SlotRef::own(1), W, kC)}),
              writes_out({use(SlotRef::own(0), R, kC), use(SlotRef::own(1), R, kC)})};
  Parts w(of(f, {0, 0}));
  const auto m = make(w, one(w));
  ASSERT_TRUE(m->in.instance) << m->in.error;
  std::vector<std::string> passes;
  for (const std::string& p : pass_labels(m->in.instance->units[0]))
    if (p.starts_with("t.part")) passes.push_back(p.substr(p.rfind('.') + 1));
  EXPECT_EQ(passes, (std::vector<std::string>{"a", "c", "main"}));
  EXPECT_LT(slot_of(m->in.instance->units[0], ".gone"), 0);
  EXPECT_NE(m->in.instance->print().find("absent: 'gone'; passes not emitted: 'b'\n"), std::string::npos) << "named twice";
}

// A pass that is not emitted ends no run of passes that repeat together (Axis): the loop it lay in runs its body in order.
TEST(Absent, APassThatIsGoneSplitsNoLoop) {
  const auto kind = [](bool glass, bool without) {
    Kind k;
    k.plan = [glass](std::span<const NodeShape>) {
      Named n;
      if (glass) n.slot(bytes("glass"));
      n.slot(bytes("band"));
      n.f.passes.push_back(pass("a", PassKind::Compute, {use(SlotRef::input(0), R, kC), use(n.own("band"), W, kC)}, Axis::Band));
      if (glass) n.f.passes.push_back(pass("glass.make", PassKind::Compute, {use(n.own("glass"), W, kC)}));
      n.f.passes.push_back(pass("b", PassKind::Compute, {use(n.own("band"), R, kC), use(SlotRef::output(), W, kC, 0, true)}, Axis::Band));
      return n.f;
    };
    k.sizes = [without](const SizeContext& c) {
      Sizes s;
      s.slots.assign(c.fragment.slots.size(), 1024);
      s.bands = 3;
      if (without) s.absent = {0};
      return s;
    };
    return k;
  };
  for (const DeviceClass cls : kBoth)
    same(kind, one, {}, cls, {}, [](const Instance& in) {
      std::string order;
      for (const std::string& p : pass_labels(in.units[0]))
        if (p.starts_with("t.part")) order += p[p.rfind('.') + 1];
      EXPECT_EQ(order, "ababab") << in.print();
    });
}

// The pass whose list of names the layer writes, which it declares a read of (SlotTemplate::recorded), goes with it.
TEST(Absent, ABuildPassThatOnlyWritesReferencesGoesWithThem) {
  Fragment f;
  f.slots = {bytes("named", gpu::Memory::Stream)};
  f.slots[0].recorded = true;
  f.passes = {pass("name", PassKind::BuildStructures, {use(SlotRef::own(0), R, gpu::kStageStructure)}),
              writes_out({use(SlotRef::own(0), R, kC)})};
  for (const bool absent : {false, true}) {
    Parts w(of(f, absent ? std::vector<std::uint32_t>{0} : std::vector<std::uint32_t>{}));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const std::vector<std::string> labels = pass_labels(m->in.instance->units[0]);
    EXPECT_EQ(std::ranges::count_if(labels, [](const std::string& l) { return l.ends_with(".name"); }), absent ? 0 : 1);
  }
}

// A pass that stays without its table has no row, and no memory is laid for one.
TEST(Absent, APassWithoutItsTableIsHandedNoRow) {
  Fragment f;
  f.slots = {bytes("table", gpu::Memory::Stream)};
  f.passes = {writes_out({use(SlotRef::own(0), R, kC)})};
  f.passes[0].table = 0;
  for (const bool absent : {false, true}) {
    Parts w(of(f, absent ? std::vector<std::uint32_t>{0} : std::vector<std::uint32_t>{}));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_EQ(m->in.instance->units[0].reservation.stream, absent ? 0u : 1024u);
    Runner run(*w.td);
    ran(w, *m, *m->in.instance, run);
    run.release();
    EXPECT_EQ(w.log.row.at("main"), absent ? 0u : 1024u);
  }
}

// A dispatch whose indirect arguments are absent is the callback's to leave out, of a pass that has another; under the
// count check a Calibrated pass may then record fewer than it declares, and one with every slot may not.
TEST(Absent, ACallbackLeavesOutTheDispatchWhoseArgumentsAreAbsent) {
  Fragment f;
  f.slots = {bytes("simple"), bytes("glass")};
  constexpr std::uint32_t kI = gpu::kStageIndirect;
  f.passes = {pass("counts", PassKind::Compute, {use(SlotRef::own(0), W, kC)}),
              pass("glass counts", PassKind::Compute, {use(SlotRef::own(1), W, kC)}),
              writes_out({use(SlotRef::own(0), R, kI), use(SlotRef::own(1), R, kI)})};
  Cost c = placeholder_cost();
  c.dispatches = 2;
  c.provenance = Cost::Provenance::Calibrated;
  c.swept = {{"fixed", 1, 10}, {"texels", 1, 1 << 20}};
  c.swept_run = Cost::RunRange{1, 10};
  c.provisional = Cost::Terms{c.fixed, c.unit, c.counts};
  if (c.unit.value()) c.swept.push_back({"unit", 1, 1 << 20});
  f.passes[2].cost = c;
  for (const bool absent : {true, false})
    for (const bool leaves_out : {true, false}) {
      SCOPED_TRACE(std::string(absent ? "absent" : "there") + (leaves_out ? ", left out" : ""));
      if (absent && !leaves_out) continue;
      Kind k = of(f, absent ? std::vector<std::uint32_t>{1} : std::vector<std::uint32_t>{});
      std::uint32_t made = 0;
      k.record = [&](RecordContext& x) {
        gpu::PassEncoder* e = x.open();
        if (!e) return;
        if (x.template_index < 2) {
          e->dispatch(x.pipelines[0], nullptr, 0, 1);
        } else {
          for (std::size_t u : {0u, 1u})
            if (!x.uses[u].empty() && !(u && leaves_out)) e->dispatchIndirect(x.pipelines[0], nullptr, 0, x.uses[u][0], 0), ++made;
        }
        e->end();
      };
      Parts w(k);
      const auto m = make(w, one(w), {}, [](InstanceContext& x) { x.count_dispatches = true; });
      ASSERT_TRUE(m->in.instance) << m->in.error;
      Runner run(*w.td);
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*m->in.instance, m->ctx, &e);
      EXPECT_EQ(out.empty(), !absent && leaves_out) << e;
      if (out.empty()) EXPECT_NE(e.find("made 1 dispatches, and its Calibrated Cost declares exactly 2"), std::string::npos) << e;
      else EXPECT_EQ(made, absent ? 1u : 2u);
      run.release();
    }
}

// A pass that isn't emitted has no estimate, is held to no limit and is asked no count: neither where the lowering cuts
// it nor where a fit check prices it.
TEST(Absent, APassNotEmittedIsPricedAtNothing) {
  Fragment f;
  f.slots = {bytes("gone")};
  f.passes = {pass("slow", PassKind::Compute, {use(SlotRef::own(0), W, kC)}), writes_out({use(SlotRef::own(0), R, kC)})};
  f.passes[0].cost->fixed = Cost::Fs::fs(1'000'000'000'000'000);  // 1 s
  f.passes[0].cost->counts = {{"panes", Cost::Fs::fs(1)}};
  f.passes[0].cut = CutAxis{"panes", 1, std::nullopt};
  const std::vector<Count> none, panes{{"panes", 4, std::nullopt}};
  struct Case {
    std::vector<std::uint32_t> absent;
    std::vector<Count> counts;
    std::optional<Refusal::Kind> refused;
  };
  for (const bool checked : {false, true})
    for (const Case& c : {Case{{0}, none, std::nullopt}, Case{{}, none, Refusal::Kind::Defect},
                          Case{{}, panes, Refusal::Kind::DispatchBound}}) {
      SCOPED_TRACE(std::string(checked ? "checked " : "") + (c.absent.empty() ? "there " : "absent ") + std::to_string(c.counts.size()));
      Kind k = of(f, c.absent, c.counts);
      if (checked) k.fits = [c](const FitContext& x) { return x.within(c.counts, c.absent); };
      Parts w(k, DeviceClass::AppleTile);
      const auto m = make(w, one(w));
      EXPECT_EQ(bool(m->in.instance), !c.refused) << m->in.error;
      if (c.refused && m->in.refusal) EXPECT_EQ(m->in.refusal->kind, *c.refused) << m->in.error;
      if (m->in.instance) {
        EXPECT_TRUE(m->in.instance->reports.empty()) << m->in.instance->print();
        EXPECT_EQ(m->in.instance->over_bound_chunks, 0u);
      }
      const FinestDispatches x = finest_dispatches(f, c.counts, 64, 64, false, c.absent);
      EXPECT_EQ(x.error.empty(), c.refused != Refusal::Kind::Defect) << x.error;
      if (c.absent.empty()) continue;
      ASSERT_EQ(x.passes.size(), 2u);
      EXPECT_EQ(x.passes[0], FinestDispatch{});
      EXPECT_GT(x.passes[1].ps, 0u);
    }
}

// ---- Complementary sets --------------------------------------------------------------------------------------------------

PassTemplate cut(std::string name, const std::string& extent, std::vector<UseTemplate> uses, PassKind kind = PassKind::Compute) {
  PassTemplate p = pass(std::move(name), kind, std::move(uses));
  p.cut = CutAxis{extent, 1, std::nullopt};
  return p;
}
constexpr std::uint32_t kT = gpu::kStageColorTarget;

// Two passes that both write one slot, one of them a target too that only some frames have: a frame has the one or the
// other, by its extent, and is refused for the target only where the pass that draws into it is emitted.
TEST(Absent, OneOfTwoPassesIsEmittedAndMayLackItsTargetWhereItIsNot) {
  Fragment f;
  f.slots = {target("ids"), target("motion")};
  f.passes = {cut("still", "still", {use(SlotRef::own(0), W, kT)}, PassKind::Render),
              cut("moving", "moving", {use(SlotRef::own(0), W, kT), use(SlotRef::own(1), W, kT)}, PassKind::Render),
              writes_out({use(SlotRef::own(0), R, kC), use(SlotRef::own(1), R, kC)})};
  f.complements = {{{0, 1}, {SlotRef::own(0)}, true}};
  const auto counts = [](std::uint64_t still, std::uint64_t moving) {
    return std::vector<Count>{{"still", still, std::nullopt}, {"moving", moving, std::nullopt}};
  };
  const auto passes = [](const Made& m) {
    std::vector<std::string> out;
    for (const PassSite& s : m.in.instance->units[0].passes)
      if (s.kind == PassSite::Kind::Work && m.in.instance->works[s.work].implementation == "t.part")
        out.push_back(m.in.instance->works[s.work].fragment->passes[s.tmpl].name);
    return out;
  };
  {
    Parts w(of(f, {1}, counts(3, 0)));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_EQ(passes(*m), (std::vector<std::string>{"still", "main"}));
    Fragment lacking;
    lacking.slots = {target("ids")};
    lacking.passes = {pass("still", PassKind::Render, {use(SlotRef::own(0), W, kT)}), writes_out({use(SlotRef::own(0), R, kC)})};
    Parts never(of(lacking, {}));
    const auto n = make(never, one(never));
    ASSERT_TRUE(n->in.instance) << n->in.error;
    static const std::regex chunks("work \\d+ node \\d+ pass 'moving': 0 chunks\n");
    EXPECT_EQ(std::regex_replace(shape(*m->in.instance), chunks, ""), shape(*n->in.instance));
  }
  {
    Parts w(of(f, {}, counts(0, 3)));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_EQ(passes(*m), (std::vector<std::string>{"moving", "main"}));
  }
  for (const auto& c : {counts(3, 1), counts(0, 1)}) {
    Parts w(of(f, {1}, c));
    refused(*make(w, one(w)), {"pass 1 'moving' is emitted, and own slot 1 'motion', a target of its rasteriser, is absent this frame"});
  }
  {
    // With the target there it has to be written: the set does not cover it.
    Parts w(of(f, {}, counts(3, 0)));
    refused(*make(w, one(w)), {"L5.chunks", "it writes own slot 1 'motion'"});
  }
}

// Of a set over a slot that is there and one that is not, every member goes on writing the one there: with no member
// emitted for it, it is refused as ever. A set whose every slot is absent asks for nothing, chunks or none.
TEST(Absent, ASetWritesThoseOfItsSlotsThatAreThere) {
  Fragment f;
  f.slots = {bytes("gone"), bytes("there")};
  const std::vector<UseTemplate> both{use(SlotRef::own(0), W, kC), use(SlotRef::own(1), W, kC)};
  f.passes = {cut("a", "a", both), cut("b", "b", both), writes_out({use(SlotRef::own(0), R, kC), use(SlotRef::own(1), R, kC)})};
  f.complements = {{{0, 1}, {SlotRef::own(0), SlotRef::own(1)}, true}};
  const auto counts = [](std::uint64_t a, std::uint64_t b) {
    return std::vector<Count>{{"a", a, std::nullopt}, {"b", b, std::nullopt}};
  };
  const auto accesses = [](const Made& m, std::uint32_t tmpl) {
    std::vector<Access> out;
    const Unit& u = m.in.instance->units[0];
    for (std::size_t p = 0; p < u.passes.size(); ++p)
      if (u.passes[p].kind == PassSite::Kind::Work && u.passes[p].tmpl == tmpl && u.labels.passes[p].starts_with("t.part"))
        for (std::uint32_t x = 0; x < u.graph.passes[p].useCount; ++x) out.push_back(u.graph.uses[u.graph.passes[p].firstUse + x].access);
    return out;
  };
  {
    Parts w(of(f, {0}, counts(2, 2)));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_EQ(accesses(*m, 0), std::vector<Access>{W});
    EXPECT_EQ(accesses(*m, 1), std::vector<Access>{RW});
  }
  {
    Parts w(of(f, {0}, counts(0, 2)));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_EQ(accesses(*m, 1), std::vector<Access>{W});
  }
  {
    Parts w(of(f, {0}, counts(0, 0)));
    refused(*make(w, one(w)), {"L5.chunks", "every member of complementary set 0 has no chunks this frame, so its slots, own slot 1 'there',"});
  }
  for (const auto& c : {counts(0, 0), counts(2, 2), std::vector<Count>{}}) {
    Parts w(of(f, {0, 1}, c));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_TRUE(accesses(*m, 0).empty() && accesses(*m, 1).empty());
    EXPECT_EQ(m->in.instance->print().find("0 chunks"), std::string::npos) << m->in.instance->print();
  }
}

// ---- What cannot do without the slot -------------------------------------------------------------------------------------

TEST(Absent, WhatCannotDoWithoutTheSlotIsRefusedByName) {
  const auto raster = [](SlotTemplate t, std::uint32_t stage) {
    Fragment f;
    f.slots = {std::move(t), target("other")};
    f.passes = {pass("first", PassKind::Render, {use(SlotRef::own(0), W, stage), use(SlotRef::own(1), W, kT)}),
                pass("draw", PassKind::Render, {use(SlotRef::own(0), RW, stage), use(SlotRef::own(1), RW, kT)}),
                writes_out({use(SlotRef::own(1), R, kC)})};
    return f;
  };
  const SlotTemplate depth = texture("depth", gpu::Format::Depth32Float, gpu::kTexDepthTarget);
  Fragment copy;
  copy.slots = {bytes("from"), bytes("to")};
  copy.passes = {pass("make", PassKind::Compute, {use(SlotRef::own(0), W, kC)}),
                 pass("copy", PassKind::Copy, {use(SlotRef::own(0), R, kCopy), use(SlotRef::own(1), W, kCopy)}),
                 writes_out({use(SlotRef::own(1), R, kC)})};
  Fragment combine;
  combine.slots = {bytes("partials")};
  combine.passes = {cut("part", "items", {use(SlotRef::own(0), W, kC)}), writes_out({use(SlotRef::own(0), R, kC)})};
  combine.passes[0].cut->combine = 1;
  Fragment judged;
  judged.slots = {bytes("one", gpu::Memory::Readback), bytes("two", gpu::Memory::Readback)};
  judged.passes = {pass("count", PassKind::Compute, {use(SlotRef::own(0), W, kC), use(SlotRef::own(1), W, kC)}), writes_out()};
  judged.judged = {{"both", {0, 1}}};
  struct Case {
    std::string name;
    Fragment f;
    std::vector<std::uint32_t> absent;
    std::string want;
  };
  const std::string absent = ", is absent this frame";
  for (const Case& c : {
           Case{"colour", raster(target("colour"), kT), {0}, "pass 0 'first' is emitted, and own slot 0 'colour', a target of its rasteriser" + absent},
           Case{"depth", raster(depth, gpu::kStageDepthTarget), {0}, "own slot 0 'depth', a target of its rasteriser" + absent},
           Case{"copied from", copy, {0}, "pass 1 'copy' is emitted, and own slot 0 'from', a side of its copy" + absent},
           Case{"combine", combine, {0}, "pass 0 'part' writes only slots absent this frame, and its combine, template 1 'main', is emitted"},
           Case{"judged", judged, {1}, "judged point 'both' reads own slot 0 'one', and own slot 1 'two' is absent this frame"},
           Case{"past the slots", judged, {0, 1, 7}, "its sizes name own slot 7 absent, and its fragment has 2"},
       }) {
    SCOPED_TRACE(c.name);
    const std::vector<Count> items{{"items", 4, std::nullopt}};
    Parts there(of(c.f, {}, items)), w(of(c.f, c.absent, items));
    const auto a = make(there, one(there));
    EXPECT_TRUE(a->in.instance) << a->in.error;
    refused(*make(w, one(w)), {"implementation 't.part'", c.want});
  }
  // Its copy goes with the slot it writes, and a judged point with every one of its readbacks.
  for (const auto& [f, slots] : {std::pair{copy, std::vector<std::uint32_t>{1}}, std::pair{judged, std::vector<std::uint32_t>{0, 1}}}) {
    Parts w(of(f, slots));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_TRUE(m->in.instance->units[0].judged.empty());
  }
}

// ---- A retry -------------------------------------------------------------------------------------------------------------

/// Overflows the first judged segment of the run's first unit once.
void overflow_once(Runner& run, const Unit& u) {
  run.before = [&run, &u, once = true](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) mutable {
    if (!once || seg != u.judged[0].segment) return;
    once = false;
    gpu::BumpCounterWords over;
    over.used = 1024, over.capacity = 64;
    run.words(rec, u.judged[0].readbacks[0], over);
  };
}

TEST(Absent, ARetryMakesTheSameChoiceAndTheSameFrameAsTheMemberThatLacksIt) {
  std::vector<std::string> shapes;
  for (const bool glass : {true, false}) {
    Parts w(part(glass, true));
    const auto m = make(w, one(w));
    ASSERT_TRUE(m->in.instance) << m->in.error;
    EXPECT_TRUE(m->in.instance->absent.empty());
    Runner run(*w.td);
    overflow_once(run, m->in.instance->units[0]);
    const std::vector<UnitOutcome> out = ran(w, *m, *m->in.instance, run);
    const Instantiated rt = retry(*m->in.instance, out, m->ctx);
    ASSERT_TRUE(rt.instance) << rt.error;
    EXPECT_EQ(rt.instance->demands.size(), 1u);
    ASSERT_FALSE(rt.instance->units.empty());
    ran(w, *m, *rt.instance, run);
    run.release();
    shapes.push_back(shape(*rt.instance));
  }
  EXPECT_EQ(shapes[0], shapes[1]);
}

// A choice made from the demand differs from the first attempt's, either way, and is refused by name; in a later retry
// too, against whichever attempt had the work.
TEST(Absent, ARetryThatChoosesOtherwiseIsRefusedByName) {
  for (const bool first : {true, false})
    for (const std::uint32_t good : {0u, 1u}) {
      SCOPED_TRACE(std::string(first ? "absent, then there" : "there, then absent") + " after " + std::to_string(good) + " retries");
      Kind k = part(true, false);
      std::uint32_t attempt = 0;
      k.sizes = [&](const SizeContext& c) {
        Sizes s = sizes_of(c, false);
        // The pool's slots alone: no stream slot, which the frame would carry, says otherwise.
        std::vector<std::uint32_t> pool = glass_of(c.fragment);
        const bool gone = attempt > good ? !first : first;
        EXPECT_EQ(c.demanded(0), attempt > 0);
        if (gone) s.absent = pool;
        return s;
      };
      Parts w(k);
      const auto m = make(w, one(w));
      ASSERT_TRUE(m->in.instance) << m->in.error;
      Runner run(*w.td);
      Instantiated in = m->in;
      for (;;) {
        const Unit& u = in.instance->units[0];
        overflow_once(run, u);
        const std::vector<UnitOutcome> out = ran(w, *m, *in.instance, run);
        ++attempt;
        Instantiated next = retry(*in.instance, out, m->ctx);
        if (attempt <= good) {
          ASSERT_TRUE(next.instance) << next.error;
          in = std::move(next);
          continue;
        }
        ASSERT_FALSE(next.instance);
        ASSERT_TRUE(next.refusal);
        EXPECT_EQ(next.refusal->kind, Refusal::Kind::Defect);
        const std::string glass = "own slot 1 'glass.values', own slot 2 'glass.table', own slot 3 'glass.pool', own slot 4 "
                                  "'glass.colour', own slot 5 'glass.report'";
        EXPECT_NE(next.error.find("its sizes name " + (first ? std::string("no own slot") : glass) +
                                  " absent, and in an earlier attempt at this frame " + (first ? glass : std::string("no own slot"))),
                  std::string::npos)
            << next.error;
        break;
      }
      run.release();
    }
}

// A product's fragment follows from its answer (Executable::plan_published), and the two number their slots each its own
// way: a retry that is answered otherwise is held to nothing the other fragment's sizes named.
TEST(Absent, ARetryAnsweredOtherwiseIsOfAnotherFragment) {
  for (const bool first : {true, false}) {
    SCOPED_TRACE(first ? "published, then kept" : "kept, then published");
    Kind k = part(true, true);
    k.published = [](std::span<const NodeShape> s) {
      Fragment f = picture(s, true);
      f.slots.push_back(bytes("learned", gpu::Memory::Scratch));
      std::rotate(f.slots.begin(), f.slots.end() - 1, f.slots.end());
      for (PassTemplate& p : f.passes) {
        for (UseTemplate& u : p.uses)
          if (u.slot.space == SlotRef::Space::Own) ++u.slot.index;
        if (p.table) ++*p.table;
      }
      for (JudgedPoint& j : f.judged)
        for (std::uint32_t& r : j.readbacks) ++r;
      f.passes.push_back(pass("learn", PassKind::Compute, {use(SlotRef::own(0), W, kC)}));
      return f;
    };
    Parts w(k);
    bool publish = first;
    const auto m = make(w, chain(*w.snapshot(), {{"t.part", seed(1)}, {"t.tint", tint(0.5f)}}));
    ASSERT_TRUE(m->planned.plan);
    m->res->own_unit = [](const ProductRequest&) { return false; };
    m->res->policy = [&](const ProductRequest&) { return publish ? Answer::Publish : Answer::Keep; };
    m->res->forget();
    m->in = instantiate(m->ctx);
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_EQ(m->in.instance->units.size(), 1u);
    Runner run(*w.td);
    overflow_once(run, m->in.instance->units[0]);
    const std::vector<UnitOutcome> out = ran(w, *m, *m->in.instance, run);
    publish = !first;
    m->res->forget();
    const Instantiated rt = retry(*m->in.instance, out, m->ctx);
    ASSERT_TRUE(rt.instance) << rt.error;
    std::set<bool> published;
    for (const Instance* in : std::initializer_list<const Instance*>{&*m->in.instance, &*rt.instance})
      for (const Unit& u : in->units)
        for (std::uint32_t x : u.works)
          if (!in->works[x].sizes.absent.empty()) published.insert(in->works[x].published);
    EXPECT_EQ(published.size(), 2u);
    ran(w, *m, *rt.instance, run);
    run.release();
  }
}

// A point with no readback left isn't judged, so nothing is learned or asked of its capacities.
TEST(Absent, TheCapacitiesOfAPointThatIsNotJudgedStand) {
  Fragment f;
  f.slots = {bytes("report", gpu::Memory::Readback)};
  f.passes = {pass("count", PassKind::Compute, {use(SlotRef::own(0), W, kC)}), writes_out()};
  f.judged = {{"pool", {0}}};
  f.capacities = {"pool"};
  Kind k = of(f, {0});
  std::optional<std::uint64_t> learned;
  k.sizes = [&learned, sizes = k.sizes](const SizeContext& c) {
    learned = c.learned[0];
    return sizes(c);
  };
  Parts w(k);
  const ResolvedPreset pr = w.preset({{"capacities", 1}});
  const CapacityId id{"t.part", "t.part", "pool", pr.key};
  LocalCapacityTable table;
  table.learn(id, 777);
  const auto m = make(w, one(w), {{"capacities", 1}}, [&](InstanceContext& c) { c.capacities = &table; });
  ASSERT_TRUE(m->in.instance) << m->in.error;
  EXPECT_EQ(m->in.instance->units[0].graph.segments.size(), 1u);
  Runner run(*w.td);
  const std::vector<UnitOutcome> out = ran(w, *m, *m->in.instance, run);
  for (const SegmentOutcome& s : out.at(0)) EXPECT_TRUE(!s.verdict.retry && s.verdict.demands.empty() && s.verdict.needs.empty());
  run.release();
  EXPECT_TRUE(w.log.points.empty());
  EXPECT_EQ(learned, 777u) << "and what is known of it is handed on as ever";
}

}  // namespace
}  // namespace palladion::graph::test
