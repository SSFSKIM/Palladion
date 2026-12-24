// A table a pass writes as it is recorded (PassTemplate::table, RecordContext::table): its rows and its slot's size,
// who writes them, in each unit and form a work may run in, and what the lowering refuses. On the trace device.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <numeric>

#include "support.h"

namespace palladion::graph::test {
namespace {

using gpu::Access;
constexpr Access R = Access::Read, W = Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute;
constexpr std::uint64_t kRow = 300;  // not a multiple of kTableAlign: a stride of 512
const PortForms kRgba{"t.rgba16", "", {}};

/// A row as a record callback was handed it, and the pass it was.
struct Written {
  std::uint32_t pass = 0;
  Chunk chunk;
  std::byte* at = nullptr;
  std::uint64_t address = 0;
  std::size_t bytes = 0;
};
/// What the callbacks of a run wrote, by any thread.
struct Log {
  std::mutex m;
  std::vector<Written> rows;
  std::vector<std::vector<std::size_t>> cpu;  // per CPU call: the bytes of each stream region it was handed
  std::size_t leave = 0;                      // the last bytes of a row the callback leaves unwritten
  void clear() { rows.clear(), cpu.clear(); }
};

/// What a row holds: the pass's index in every byte.
std::byte mark(std::uint32_t pass) { return std::byte(0x40 + pass); }

/// Work with a table: `reads` passes' worth of a list cut on its own axis ("items", finest 1, 1 us and 10 us an item),
/// each pass with a row it fills, beside a Stream slot its CPU work writes.
Fragment tabled(std::span<const NodeShape> s, std::uint32_t link) {
  Fragment f;
  f.slots = {bytes("addresses", gpu::Memory::Stream), bytes("values", gpu::Memory::Stream)};
  f.passes = {pass("read", gpu::PassKind::Compute,
                   {use(SlotRef::input(0), R, kC), use(SlotRef::own(1), R, kC), use(SlotRef::own(0), R, kC),
                    use(SlotRef::output(Port::Main, SlotRef::kAll, link), W, kC)})};
  if (s[link].ids) f.passes[0].uses.push_back(use(SlotRef::output(Port::Ids, SlotRef::kAll, link), W, kC));
  f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
  f.passes[0].cut = CutAxis{"items", 1, std::nullopt};
  f.passes[0].table = 0;
  f.cpu = true;
  return f;
}
void tabled(Executable& x, Log& log, std::uint32_t items) {
  x.sizes = [items](const SizeContext&) {
    Sizes z;
    z.slots = {kRow, 1024};
    z.counts = {{"items", items, std::nullopt}};
    return z;
  };
  x.cpu = [&log](const CpuContext& c) {
    std::lock_guard l(log.m);
    log.cpu.emplace_back();
    for (const std::span<std::byte> s : c.stream) log.cpu.back().push_back(s.size());
  };
  x.record = [&log](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const TableRow row = c.table(*e);
    std::memset(row.bytes.data(), int(mark(c.pass)), row.bytes.size() - log.leave);
    {
      std::lock_guard l(log.m);
      log.rows.push_back({c.pass, c.chunk, row.bytes.data(), row.address, row.bytes.size()});
    }
    e->dispatch(c.pipelines[0], nullptr, 0, 1);
    e->end();
  };
}

/// The kinds t.tab and t.tab.shared (reuse shared), t.tab.ids (with ids), and forms over t.tint -> t.tab (a table of
/// its own) and t.tint -> t.tab.ids (which writes no ids, so a frame that asks for them has a shadow production).
struct Tables : World {
  Log log;
  explicit Tables(std::uint32_t items = 10, bool fusions = false) {
    for (const std::string id : {"t.tab", "t.tab.shared", "t.tab.ids"}) {
      NodeKind k;
      k.id = id;
      k.stage = Stage::Frame;
      k.inputs = {port("in", display())};
      k.output = as_port(0);
      if (id == "t.tab.shared") k.reuse = Reuse::Shared;
      k.ids = id == "t.tab.ids";
      r.add_kind(k);
      Implementation i = impl(id, id, "", k.ids ? PortForms{"t.rgba16", "t.ids", {}} : kRgba,
                              [](std::span<const NodeShape> s, const PlanContext&) { return tabled(s, 0); });
      tabled(i.exec, log, items);
      add(r, std::move(i));
      line(r, id, {id});
    }
    if (!fusions) return;
    for (const std::string id : {"t.tab", "t.tab.ids"}) {
      FusedForm f;
      f.id = "t.fuse." + id;
      f.chain = {{"t.tint", "t.tint"}, {id, id, 0}};
      f.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
      f.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
        Fragment x = tabled(s, 1);
        std::erase_if(x.passes[0].uses, [](const UseTemplate& u) {
          return u.slot.space == SlotRef::Space::Output && u.slot.index == std::uint32_t(Port::Ids);
        });
        return x;
      };
      runs(f.exec, module("t.module." + f.id));
      tabled(f.exec, log, items);
      std::string e;
      if (!r.add_fused(std::move(f), &e)) throw std::runtime_error(e);
    }
  }
};

/// An instance and what it was made from.
struct Made {
  Graph graph;
  ResolvedPreset preset;
  Planned planned;
  InstanceContext ctx;
  Instantiated in;
};
std::unique_ptr<Made> make(const Tables& w, Graph g, Resolver& res,
                           const std::vector<std::pair<std::string, std::uint64_t>>& tuning, std::uint32_t fill = 0) {
  auto m = std::make_unique<Made>();
  m->graph = std::move(g);
  m->preset = w.preset(tuning);
  m->planned = plan_of(m->graph, m->preset, w.r);
  EXPECT_TRUE(m->planned.plan) << m->planned.error;
  if (!m->planned.plan) return m;
  m->ctx = w.context(m->graph, m->planned.canonical, *m->planned.plan, m->preset, res);
  m->ctx.lifetime_fill = fill;
  m->in = instantiate(m->ctx);
  EXPECT_TRUE(m->in.instance) << m->in.error;
  return m;
}

/// The unit's table slots, each with the rows its passes read, checked: rows 0 to n - 1, one a pass; the slot the bytes
/// of n strides, recorded, and in the reservation.
std::map<std::uint32_t, std::uint32_t> tables_of(const Instance& inst, const Unit& u) {
  std::map<std::uint32_t, std::vector<std::uint32_t>> rows;
  for (std::size_t p = 0; p < u.passes.size(); ++p) {
    const PassSite& s = u.passes[p];
    if (s.kind != PassSite::Kind::Work || !inst.works[s.work].fragment->passes[s.tmpl].table) continue;
    for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k)
      if (const std::uint32_t slot = u.graph.uses[u.graph.passes[p].firstUse + k].slot; u.graph.slots[slot].recorded)
        rows[slot].push_back(s.row);
  }
  std::map<std::uint32_t, std::uint32_t> out;
  std::uint64_t stream = 0;
  for (const gpu::SlotDecl& d : u.graph.slots)
    if (d.memory == gpu::Memory::Stream) stream += d.bytes;
  EXPECT_GE(u.reservation.stream, stream);
  for (auto& [slot, r] : rows) {
    std::vector<std::uint32_t> want(r.size());
    std::iota(want.begin(), want.end(), 0u);
    EXPECT_EQ(r, want);
    EXPECT_EQ(u.graph.slots[slot].bytes, 512 * r.size());
    out[slot] = std::uint32_t(r.size());
  }
  return out;
}

/// Every row the callbacks wrote is a row of its pass alone: apart from every other, at its address, and still holding
/// its own pass's mark once every list is recorded.
void expect_rows(const Log& log, std::size_t n) {
  ASSERT_EQ(log.rows.size(), n);
  std::vector<Written> r = log.rows;
  std::ranges::sort(r, {}, &Written::at);
  for (std::size_t k = 0; k < r.size(); ++k) {
    ASSERT_EQ(r[k].bytes, kRow);
    EXPECT_EQ(r[k].address % kTableAlign, 0u);
    EXPECT_TRUE(std::all_of(r[k].at, r[k].at + kRow - log.leave, [&](std::byte b) { return b == mark(r[k].pass); }));
    if (!k) continue;
    EXPECT_EQ(r[k].at - r[0].at, std::ptrdiff_t(r[k].address - r[0].address)) << "the address is another row's";
    EXPECT_GE(r[k].at, r[k - 1].at + 512);
  }
}

// ---- Rows -------------------------------------------------------------------------------------------------------

TEST(Tables, EachChunkOfACutPassHasARowOfItsOwnWithTheListsRecordedAtOnce) {
  Tables w(10);
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  // 10 items at 1 us + 10 us an item, at most 21 us: 2 a chunk, five chunks, over four lists.
  const auto m = make(w, chain(*w.snapshot(), {{"t.tab", {}}}), res, {{"dispatch_ns", 21'000}, {"lists_per_frame", 4}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = m->in.instance->units[0];
  ASSERT_GT(u.graph.lists.size(), 1u);
  const auto t = tables_of(*m->in.instance, u);
  ASSERT_EQ(t.size(), 1u);
  EXPECT_EQ(t.begin()->second, 5u);
  EXPECT_NE(m->planned.plan->print().find(" table own0"), std::string::npos);
  EXPECT_NE(m->in.instance->print().find(" table last-seg"), std::string::npos);
  Runner run(*w.td);
  run.threads = 4;
  std::string e;
  ASSERT_EQ(run.run(*m->in.instance, m->ctx, &e).size(), 1u) << e;
  expect_rows(w.log, 5);
  std::vector<std::uint64_t> begins;
  for (const Written& r : w.log.rows) begins.push_back(r.chunk.begin);
  std::ranges::sort(begins);
  EXPECT_EQ(begins, (std::vector<std::uint64_t>{0, 2, 4, 6, 8}));
  // CPU work has its own slot, and no view of the table.
  ASSERT_EQ(w.log.cpu.size(), 1u);
  EXPECT_EQ(w.log.cpu[0], (std::vector<std::size_t>{0, 1024}));
  run.release();
  EXPECT_EQ(w.td->device().errorCount(), 0u);
}

TEST(Tables, ATableLargerThanASlotIsRefusedByName) {
  Tables w(10);
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const Graph g = chain(*w.snapshot(), {{"t.tab", {}}});
  // Five rows of 512 bytes, where a slot holds four: the smallest limit the output's readback part allows is above it,
  // so the limit is set by the rows alone.
  const ResolvedPreset pr = w.preset({{"dispatch_ns", 21'000}, {"slot_bytes_limit", 2048}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_FALSE(in.instance);
  EXPECT_NE(in.error.find("5 passes read a row of 300 bytes"), std::string::npos) << in.error;
  ASSERT_TRUE(in.refusal);
  EXPECT_EQ(in.refusal->kind, Refusal::Kind::Unsizable);
}

// Where pipelines are made beside the frames (Pipelines::begin), the callback runs once with no recording, to see which it
// uses. It writes its row as ever, in memory that is no recording's, and then the recording's.
TEST(Tables, ACallbackThatIsOnlySeenHasARowToWrite) {
  Tables w(4);
  w.log.leave = 8;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const auto m = make(w, chain(*w.snapshot(), {{"t.tab", {}}}), res, {{"dispatch_ns", 21'000}});
  ASSERT_TRUE(m->in.instance);
  HoldingDevice device(w.td->device());
  std::string e;
  const auto set = Pipelines::begin(*w.snapshot(), device, nullptr, &e, 1);
  InstanceContext ctx = m->ctx;
  ctx.pipelines = set, ctx.device = &device;
  const Instantiated in = instantiate(ctx);
  const std::vector<gpu::Pipeline*> used = in.instance ? unmade(*in.instance, device) : std::vector<gpu::Pipeline*>{};
  const auto* const early = set->of("t.tab", "t.tab");  // copied before the set can complete and answer with what is made
  const std::vector<gpu::Pipeline*> tab = early ? *early : std::vector<gpu::Pipeline*>{};
  device.let_all();
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_TRUE(std::ranges::any_of(used, [&](gpu::Pipeline* p) { return std::ranges::count(tab, p) > 0; }));
  ASSERT_EQ(w.log.rows.size(), 2u) << "one for each of its passes";
  for (const Written& r : w.log.rows) {
    EXPECT_EQ(r.bytes, kRow);
    EXPECT_EQ(r.address % kTableAlign, 0u);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(r.at) % kTableAlign, 0u);
  }
  w.log.clear();
  EXPECT_EQ(set->await(used), "");
  Runner run(*w.td);
  ASSERT_EQ(run.run(*in.instance, ctx, &e).size(), 1u) << e;
  expect_rows(w.log, 2);
  run.release();
  EXPECT_EQ(w.td->device().errorCount(), 0u);
}

// ---- The forms a work may run in --------------------------------------------------------------------------------

TEST(Tables, AFusedFormHasItsOwn) {
  Tables w(4, true);
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const auto m = make(w, chain(*w.snapshot(), {{"t.tint", tint(0.5f)}, {"t.tab", {}}}), res, {{"dispatch_ns", 21'000}});
  ASSERT_TRUE(m->in.instance);
  EXPECT_TRUE(std::ranges::any_of(m->in.instance->works, [](const Work& x) { return x.links.size() == 2; }))
      << m->in.instance->print();
  const auto t = tables_of(*m->in.instance, m->in.instance->units[0]);
  ASSERT_EQ(t.size(), 1u);
  EXPECT_EQ(t.begin()->second, 2u);
  Runner run(*w.td);
  std::string e;
  ASSERT_EQ(run.run(*m->in.instance, m->ctx, &e).size(), 1u) << e;
  expect_rows(w.log, 2);
  run.release();
}

TEST(Tables, AShadowProductionHasItsOwn) {
  Tables w(4, true);
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  GraphBuilder b(*w.snapshot());
  const NodeRef fill = b.add("t.fill", den1());
  const NodeRef t = b.add("t.tint", tint(0.5f), {{Input::of(fill)}});
  const NodeRef ids = b.add("t.tab.ids", {}, {{Input::of(t)}});
  b.picture(ids);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(ids)}}));
  b.root(RootKind::Ids, ids);
  const auto m = make(w, built(b.build()), res, {{"dispatch_ns", 21'000}});
  ASSERT_TRUE(m->in.instance);
  EXPECT_TRUE(std::ranges::any_of(m->in.instance->works, &Work::shadow)) << m->in.instance->print();
  const auto tables = tables_of(*m->in.instance, m->in.instance->units[0]);
  EXPECT_EQ(tables.size(), 2u) << "the fused form's and the shadow's";
  Runner run(*w.td);
  std::string e;
  ASSERT_EQ(run.run(*m->in.instance, m->ctx, &e).size(), 1u) << e;
  run.release();
  EXPECT_EQ(w.log.rows.size(), 4u);
}

TEST(Tables, AProducersUnitHasItsOwn) {
  Tables w(4);
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const auto m = make(w, chain(*w.snapshot(), {{"t.tab.shared", {}}, {"t.tab", {}}}), res, {{"dispatch_ns", 21'000}});
  ASSERT_TRUE(m->in.instance);
  ASSERT_EQ(m->in.instance->units.size(), 2u);
  for (const Unit& u : m->in.instance->units) EXPECT_EQ(tables_of(*m->in.instance, u).size(), 1u);
  Runner run(*w.td);
  std::string e;
  ASSERT_EQ(run.run(*m->in.instance, m->ctx, &e).size(), 2u) << e;
  EXPECT_EQ(w.log.rows.size(), 4u);
  run.release();
}

// ---- A retry ----------------------------------------------------------------------------------------------------

// A retry writes its rows again, whatever CPU work it skips, and its frame has no region of the table's key.
TEST(Tables, ARetryWritesItsRowsAgain) {
  Tables w(4);
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  const auto m = make(w, chain(*w.snapshot(), {{"t.tab", {}}, {"t.pool", seed(1)}}), res, {{"dispatch_ns", 21'000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = m->in.instance->units[0];
  ASSERT_FALSE(u.judged.empty());
  Runner run(*w.td);
  bool once = true;
  run.before = [&](std::uint32_t, std::uint32_t seg, gpu::Recording& rec) {
    if (once && seg == u.judged[0].segment) {
      gpu::BumpCounterWords over;
      over.used = 1024, over.capacity = 64;
      run.words(rec, u.judged[0].readbacks[0], over);
    }
  };
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*m->in.instance, m->ctx, &e);
  ASSERT_EQ(out.size(), 1u) << e;
  expect_rows(w.log, 2);
  ASSERT_EQ(w.log.cpu.size(), 1u);
  w.log.clear();
  once = false;
  const Instantiated rt = retry(*m->in.instance, out, m->ctx);
  ASSERT_TRUE(rt.instance) << rt.error;
  const Unit& again = rt.instance->units[0];
  ASSERT_TRUE(again.continues);
  EXPECT_EQ(tables_of(*rt.instance, again).size(), 1u) << rt.instance->print();
  EXPECT_EQ(again.written.size(), 1u) << "the CPU work's region, and not the table";
  ASSERT_EQ(run.run(*rt.instance, m->ctx, &e).size(), 1u) << e;
  expect_rows(w.log, 2);
  EXPECT_TRUE(w.log.cpu.empty()) << "the region its CPU work wrote is on the frame still";
  run.release();
  EXPECT_EQ(w.td->device().errorCount(), 0u);
}

// ---- What a callback leaves unwritten ---------------------------------------------------------------------------

// Under the check-only fill a row holds the fill's pattern before the callback runs: the words it leaves unwritten hold
// it after, another under another fill, so two runs that a kernel reads them in differ.
TEST(Tables, WhatACallbackLeavesUnwrittenHoldsTheFill) {
  Tables w(4);
  w.log.leave = 8;
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  std::map<std::uint32_t, std::vector<std::uint32_t>> left;  // per fill, the last word of each row
  for (const std::uint32_t fill : {1u, 2u}) {
    w.log.clear();
    const auto m = make(w, chain(*w.snapshot(), {{"t.tab", {}}}), res, {{"dispatch_ns", 21'000}}, fill);
    ASSERT_TRUE(m->in.instance);
    Runner run(*w.td);
    std::string e;
    ASSERT_EQ(run.run(*m->in.instance, m->ctx, &e).size(), 1u) << e;
    expect_rows(w.log, 2);
    std::ranges::sort(w.log.rows, {}, &Written::at);
    for (std::size_t k = 0; k < w.log.rows.size(); ++k) {
      std::uint32_t v[2];
      std::memcpy(v, w.log.rows[k].at + kRow - 8, 8);
      EXPECT_EQ(v[0], lifetime_fill_pattern(fill, std::uint32_t(k)));
      EXPECT_EQ(v[1], v[0]);
      left[fill].push_back(v[1]);
    }
    run.release();
  }
  EXPECT_NE(left[1], left[2]);
}

// ---- What the lowering refuses ----------------------------------------------------------------------------------

TEST(Tables, AMalformedTableIsADefectNamed) {
  struct Case {
    const char* name;
    std::function<void(Fragment&)> edit;
    const char* want;
  };
  const Case cases[] = {
      {"no such slot", [](Fragment& f) { f.passes[0].table = 7; },
       "names own slot 7 as its table, and the fragment has 2"},
      {"no stream slot", [](Fragment& f) { f.slots[0].memory = gpu::Memory::Scratch; }, "which is no Stream slot"},
      {"not read",
       [](Fragment& f) {
         std::erase_if(f.passes[0].uses, [](const UseTemplate& u) { return u.slot == SlotRef::own(0); });
       },
       "has 0 uses of its table"},
      {"written by the GPU", [](Fragment& f) { f.passes[0].uses[2].access = gpu::Access::ReadWrite; },
       "writes its table"},
      {"read by another pass",
       [](Fragment& f) {
         f.passes.push_back(pass("other", gpu::PassKind::Compute,
                                 {use(SlotRef::own(0), R, kC), use(SlotRef::output(), gpu::Access::ReadWrite, kC)}));
       },
       "pass 1 'other' uses own slot 0, a table it does not name as its own"},
      {"no address", [](Fragment& f) { f.passes[0].flags = gpu::kPassNoAddress; }, "the pass is handed no address"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    Tables w(4);
    NodeKind k;
    k.id = "t.bad";
    k.stage = Stage::Frame;
    k.inputs = {port("in", display())};
    k.output = as_port(0);
    w.r.add_kind(k);
    Implementation i = impl(k.id, k.id, "", kRgba, [edit = c.edit](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f = tabled(s, 0);
      edit(f);
      return f;
    });
    tabled(i.exec, w.log, 4);
    add(w.r, std::move(i));
    line(w.r, k.id, {k.id});
    const Graph g = chain(*w.snapshot(), {{k.id, {}}});
    const Planned p = plan_of(g, w.preset(), w.r);
    defect_at(p, node_of(p, k.id), p.error);
    EXPECT_NE(p.error.find(c.want), std::string::npos) << p.error;
  }
}

}  // namespace
}  // namespace palladion::graph::test
