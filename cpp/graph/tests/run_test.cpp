// Runs of regional nodes (C12 N3, L8): which chains the plan holds as runs and which it refuses, the lagged row bands an
// instance lowers a run into (every row of every product written once, no read before its rows, the last band, one-row
// bands, reaches summing past a band, a product published in mid-run), the rectangle a record callback is handed, a
// regional stage with CPU work, L5's row bookkeeping refusing, and that neither the plan's memo nor any key moves.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "palladion/graph/key.h"
#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;
constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute;

// ---- Kinds of this test's own --------------------------------------------------------------------------------------

/// The rectangle each recorded pass was handed, by pass label (the last recording's).
std::map<std::string, Region>& handed() {
  static std::map<std::string, Region> m;
  return m;
}
int cpu_runs = 0;

/// Records as the test implementations do (exec_kinds.cpp's recorder), keeping the rectangle each pass is handed.
std::function<void(RecordContext&)> capture() {
  return [](RecordContext& c) {
    handed()[std::to_string(c.pass)] = c.region;
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    if (!c.pipelines.empty()) e->dispatch(c.pipelines[0], nullptr, 0, 1);
    e->end();
  };
}

/// A kind reading `in`, with a `reach` parameter of its own (its reach in rows), its entity kept.
NodeKind reaching(std::string id) {
  NodeKind k;
  k.id = std::move(id);
  k.stage = Stage::Frame;
  k.inputs = {port("in", display())};
  k.params = {u32("reach")};
  k.output = as_port(0);
  k.reach = [](std::span<const Value> p) { return p[0].u; };
  k.entity = EntityRule::Keep;
  return k;
}

/// Beside register_exec's kinds:
///   t.rscratch  regional, with own texture scratch: "prepare" writes it from `in`, "apply" reads it into the output
///   t.rcpu      regional, with CPU work: it writes a Stream slot once per instance, which every pass reads
/// and, for refusals, kinds declared regional whose fragments are not: t.rbad.axis (a pass per step), t.rbad.judged (a
/// judged point), t.rbad.render (a render pass).
void register_run_kinds(Registry& r) {
  const PortForms rgba{"t.rgba16", "", {}};
  r.add_kind(reaching("t.rscratch"));
  Implementation s = impl("t.rscratch", "t.rscratch", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {texture("tmp", gpu::Format::RGBA16Float, gpu::kTexStorage)};
    f.passes = {pass("prepare", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                pass("apply", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    return f;
  });
  s.exec.regional = true;
  s.exec.record = capture();
  add(r, std::move(s));
  line(r, "t.rscratch", {"t.rscratch"});

  r.add_kind(reaching("t.rcpu"));
  Implementation c = impl("t.rcpu", "t.rcpu", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {bytes("table", gpu::Memory::Stream)};
    f.cpu = true;
    f.passes = {pass("main", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    return f;
  });
  c.exec.regional = true;
  c.exec.record = capture();
  c.exec.sizes = [](const SizeContext&) {
    Sizes z;
    z.slots = {64};
    return z;
  };
  c.exec.cpu = [](const CpuContext& x) {
    ++cpu_runs;
    if (!x.stream.empty() && !x.stream[0].empty()) std::memset(x.stream[0].data(), 7, x.stream[0].size());
  };
  add(r, std::move(c));
  line(r, "t.rcpu", {"t.rcpu"});

  const auto bad = [&](const std::string& id, std::function<Fragment()> f) {
    r.add_kind(reaching(id));
    Implementation i = impl(id, id, "", rgba, [f](std::span<const NodeShape>, const PlanContext&) { return f(); });
    i.exec.regional = true;
    add(r, std::move(i));
    line(r, id, {id});
  };
  bad("t.rbad.axis", [] {
    Fragment f;
    f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)}, Axis::Band)};
    return f;
  });
  bad("t.rbad.judged", [] {
    Fragment f;
    f.slots = {bytes("report", gpu::Memory::Readback)};
    f.passes = {pass("main", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC), use(SlotRef::output(), W, kC)})};
    f.judged = {{"fits", {0}}};
    return f;
  });
  bad("t.rbad.twice", [] {
    Fragment f;
    f.passes = {pass("first", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)}),
                pass("again", gpu::PassKind::Compute, {use(SlotRef::output(), gpu::Access::ReadWrite, kC)})};
    return f;
  });
  bad("t.rbad.render", [] {
    Fragment f;
    f.passes = {pass("main", gpu::PassKind::Render,
                     {use(SlotRef::input(0), R, gpu::kStageFragment), use(SlotRef::output(), W, gpu::kStageColorTarget)})};
    return f;
  });
}

struct Runs : World {
  explicit Runs(DeviceClass c = DeviceClass::VulkanCore, bool regional = true, bool regional_fused = true)
      : World(false, c, options(regional, regional_fused)) {
    register_run_kinds(r);
  }
  static ExecOptions options(bool regional, bool regional_fused) {
    ExecOptions o;
    o.regional = regional;
    o.regional_fused = regional_fused;
    return o;
  }
};

Params radius(float v) { return {Value::f32(v)}; }
Params reach(std::uint32_t v) { return {Value::u32(v)}; }

/// A graph, its plan and an instance of it, kept together (the context points into it).
struct Made {
  Graph g;
  ResolvedPreset pr;
  Planned p;
  std::unique_ptr<FixedResolver> res;
  InstanceContext ctx;
  Instantiated in;
  const Instance& instance() const { return *in.instance; }
};

std::unique_ptr<Made> make(const World& w, Graph g, const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {},
                           Answer a = Answer::Keep) {
  auto m = std::make_unique<Made>();
  m->g = std::move(g);
  m->pr = w.preset(tuning);
  m->p = plan_of(m->g, m->pr, w.r);
  if (!m->p.plan) {
    ADD_FAILURE() << "the plan: " << m->p.error;
    return m;
  }
  m->res = std::make_unique<FixedResolver>(w.td->device(), a);
  m->ctx = w.context(m->g, m->p.canonical, *m->p.plan, m->pr, *m->res);
  m->in = instantiate(m->ctx);
  if (!m->in.instance) ADD_FAILURE() << "the instance: " << m->in.error;
  return m;
}

/// The kinds of a plan run's nodes, in chain order.
std::vector<std::string> kinds_of(const Plan& p, const PlanRun& r) {
  std::vector<std::string> out;
  for (std::uint32_t v : r.nodes) out.push_back(p.nodes[v].shape.kind);
  return out;
}
std::vector<std::vector<std::string>> runs_of(const Plan& p) {
  std::vector<std::vector<std::string>> out;
  for (const PlanRun& r : p.runs) out.push_back(kinds_of(p, r));
  return out;
}

/// The frame's unit (the last).
const Unit& frame_unit(const Made& m) { return m.instance().units.back(); }

/// L8's row properties, checked from the unit's uses in pass order, independently of L5: every row of each slot written
/// by rows is written exactly once and all of them are, and every read by rows follows writes covering its rows.
std::string rows_hold(const Unit& u) {
  std::map<std::uint32_t, std::vector<std::uint32_t>> times;  // slot -> per row, how often written
  for (std::uint32_t p = 0; p < u.graph.passes.size(); ++p) {
    const gpu::PassDecl& pd = u.graph.passes[p];
    for (std::uint32_t k = 0; k < pd.useCount; ++k) {
      const std::uint32_t ui = pd.firstUse + k;
      const UsePart& part = u.parts[ui];
      if (!part.rows) continue;
      const gpu::UseDecl& use = u.graph.uses[ui];
      std::vector<std::uint32_t>& t = times[use.slot];
      t.resize(part.rows, 0);
      const std::string where = "pass '" + u.labels.passes[p] + "', slot '" + u.labels.slots[use.slot] + "'";
      if (part.row0 >= part.row1 || part.row1 > part.rows) return where + ": rows out of the raster";
      if (use.access != gpu::Access::Write)
        for (std::uint32_t y = part.row0; y < part.row1; ++y)
          if (!t[y] && u.slots[use.slot].role == SlotSite::Role::Product)
            return where + ": reads row " + std::to_string(y) + " before it is written";
      if (use.access != gpu::Access::Read)
        for (std::uint32_t y = part.row0; y < part.row1; ++y) {
          if (u.slots[use.slot].role == SlotSite::Role::Product && t[y])
            return where + ": writes row " + std::to_string(y) + " again";
          ++t[y];
        }
    }
  }
  for (const auto& [slot, t] : times)
    for (std::uint32_t y = 0; y < t.size(); ++y)
      if (!t[y]) return "slot '" + u.labels.slots[slot] + "': row " + std::to_string(y) + " is never written";
  return {};
}

/// The rows a run's passes of one work cover, per band: (band, y, height) of each pass of template `tmpl`.
std::vector<std::array<std::uint32_t, 3>> bands_of(const Unit& u, const std::string& kind, std::uint32_t tmpl = 0) {
  std::vector<std::array<std::uint32_t, 3>> out;
  for (const PassSite& s : u.passes)
    if (s.kind == PassSite::Kind::Work && s.run >= 0 && s.tmpl == tmpl &&
        u.labels.passes[&s - u.passes.data()].rfind(kind + "#", 0) == 0)
      out.push_back({s.band, s.region.y, s.region.height});
  return out;
}

std::string all_completed(const std::vector<UnitOutcome>& out) {
  for (std::size_t u = 0; u < out.size(); ++u)
    for (const SegmentOutcome& o : out[u])
      if (!o.submitted || o.outcome != gpu::Outcome::Completed || o.verdict.retry) return "unit " + std::to_string(u);
  return {};
}

// ---- Found, and refused --------------------------------------------------------------------------------------------

TEST(Runs, AChainOfRegionalNodesIsARunAndTheProductsInsideItAreInRunOrder) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.blur", radius(1)}, {"t.tint", tint(0.3f)}, {"t.blur", radius(2)}}));
  ASSERT_TRUE(m->in.instance);
  const Plan& p = *m->p.plan;
  ASSERT_EQ(runs_of(p), (std::vector<std::vector<std::string>>{{"t.blur", "t.tint", "t.blur"}})) << p.print();
  EXPECT_EQ(p.runs[0].order.size(), 2u) << "the first blur's and the tint's products: one read each, no root";
  EXPECT_TRUE(p.runs[0].shared.empty());
  EXPECT_NE(p.print().find("run 0 nodes"), std::string::npos);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
  EXPECT_EQ(u.runs[0].works.size(), 3u);
  EXPECT_EQ(u.runs[0].reaches, (std::vector<std::uint32_t>{3, 0, 6}));
  EXPECT_EQ(u.runs[0].lags, (std::vector<std::uint32_t>{0, 0, 6}));
  EXPECT_EQ(u.runs[0].order.size(), 2u);
  EXPECT_EQ(rows_hold(u), "");
}

TEST(Runs, NoneWithoutTheDeclarationOrWithBandBytesZero) {
  const auto blurs = [](const RegistrySnapshot& r) {
    return chain(r, {{"t.blur", radius(1)}, {"t.tint", tint(0.3f)}, {"t.blur", radius(2)}});
  };
  {
    Runs w(DeviceClass::VulkanCore, false);
    const auto m = make(w, blurs(*w.snapshot()));
    EXPECT_TRUE(m->p.plan->runs.empty());
    EXPECT_TRUE(frame_unit(*m).runs.empty());
  }
  {
    Runs w;
    const auto m = make(w, blurs(*w.snapshot()), {{"band_bytes", 0}});
    EXPECT_TRUE(m->p.plan->runs.empty()) << "band_bytes 0 is the whole-extent lowering";
    for (const PassSite& s : frame_unit(*m).passes) EXPECT_EQ(s.run, -1);
  }
}

TEST(Runs, ANodeThatIsNotRegionalCutsTheChain) {
  Runs w;
  // t.rawtint declares nothing: [blur] alone is no run, [blur, tint] is one.
  const auto m = make(w, chain(*w.snapshot(), {{"t.blur", radius(1)}, {"t.rawtint", tint(0.3f)}, {"t.blur", radius(2)},
                                               {"t.tint", tint(0.5f)}}));
  EXPECT_EQ(runs_of(*m->p.plan), (std::vector<std::vector<std::string>>{{"t.blur", "t.tint"}}));
}

TEST(Runs, ARunIsCutWhereANodeReadsAnEarlierStageThroughANodeOutsideIt) {
  Runs w;
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef a = b.add("t.blur", radius(1), {{Input::of(f)}});
  const NodeRef x = b.add("t.rawtint", tint(0.2f), {{Input::of(a)}});  // outside: not regional
  const NodeRef mx = b.add("t.mix", {}, {{Input::of(a)}, {Input::of(x)}});
  b.picture(mx);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(mx)}}));
  const auto m = make(w, built(b.build()));
  EXPECT_TRUE(m->p.plan->runs.empty()) << "mix's band would read the rawtint before its rows exist: " << m->p.plan->print();
}

TEST(Runs, AProductReadTwiceIsWrittenByRowsAndTheRunContinuesPastIt) {
  Runs w;
  // A is read by the tint and by the mix, which reads it directly (an earlier stage, within its lag) beside C.
  GraphBuilder b(*w.snapshot());
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef a = b.add("t.blur", radius(1), {{Input::of(f)}});
  const NodeRef t = b.add("t.tint", tint(0.2f), {{Input::of(a)}});
  const NodeRef c = b.add("t.blur", radius(2), {{Input::of(t)}});
  const NodeRef mx = b.add("t.mix", {}, {{Input::of(c)}, {Input::of(a)}});
  b.picture(mx);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(mx)}}));
  for (std::uint64_t budget : {std::uint64_t(1), std::uint64_t(4096), std::uint64_t(1) << 20}) {
    const auto m = make(w, built(b.build()), {{"band_bytes", budget}});
    ASSERT_TRUE(m->in.instance);
    const Plan& p = *m->p.plan;
    ASSERT_EQ(runs_of(p), (std::vector<std::vector<std::string>>{{"t.blur", "t.tint", "t.blur", "t.mix"}})) << p.print();
    EXPECT_EQ(p.runs[0].order.size(), 2u) << "A is read twice: written by rows for the mix, not in run order";
    const Unit& u = frame_unit(*m);
    ASSERT_EQ(u.runs.size(), 1u);
    EXPECT_EQ(u.runs[0].works.size(), 4u);
    EXPECT_EQ(rows_hold(u), "") << "band_bytes " << budget;
  }
}

TEST(Runs, AFusedFormIsOneStageWhereItIsRegionalAndCutsTheRunWhereItIsNot) {
  const auto g = [](const RegistrySnapshot& r) {
    return chain(r, {{"t.blur", radius(1)}, {"t.tint", tint(0.3f)}, {"t.offset", amount(0.5f)}, {"t.blur", radius(1)}});
  };
  {
    Runs w;
    const auto m = make(w, g(*w.snapshot()));
    ASSERT_TRUE(m->in.instance);
    ASSERT_EQ(m->instance().chains.size(), 1u) << "t.fuse.tint_offset is taken";
    EXPECT_EQ(runs_of(*m->p.plan), (std::vector<std::vector<std::string>>{{"t.blur", "t.tint", "t.offset", "t.blur"}}));
    const Unit& u = frame_unit(*m);
    ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
    EXPECT_EQ(u.runs[0].works.size(), 3u) << "blur, the fused tint and offset, blur";
    EXPECT_EQ(rows_hold(u), "");
  }
  {
    Runs w(DeviceClass::VulkanCore, true, false);
    const auto m = make(w, g(*w.snapshot()));
    ASSERT_TRUE(m->in.instance);
    ASSERT_EQ(m->instance().chains.size(), 1u);
    EXPECT_TRUE(frame_unit(*m).runs.empty()) << "a fused form that is not regional leaves [blur] and [blur]";
  }
}

TEST(Runs, AnImplementationDeclaredRegionalWhoseFragmentIsNotIsRefusedByName) {
  for (const auto& [kind, why] : std::vector<std::pair<std::string, std::string>>{
           {"t.rbad.axis", "repeats per band"}, {"t.rbad.judged", "has judged point 'fits'"},
           {"t.rbad.render", "is a render pass"},
           {"t.rbad.twice", "passes 0 'first' and 1 'again' both write out: a regional fragment has one writer per "
                            "product component"}}) {
    Runs w;
    const Graph g = chain(*w.snapshot(), {{"t.blur", radius(1)}, {kind, reach(0)}});
    const Planned p = plan_of(g, w.preset(), w.r);
    EXPECT_FALSE(p.plan) << kind;
    EXPECT_NE(p.error.find("implementation '" + kind + "': it is declared regional"), std::string::npos) << p.error;
    EXPECT_NE(p.error.find(why), std::string::npos) << p.error;
  }
}

// ---- The lagged schedule -------------------------------------------------------------------------------------------

TEST(Runs, EveryRowOfEveryProductIsWrittenOnceAndNoReadComesBeforeItsRows) {
  std::size_t checked = 0;
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
    for (const auto& [wd, ht] : std::vector<std::pair<std::uint32_t, std::uint32_t>>{{64, 64}, {61, 37}, {16, 200}})
      for (std::uint64_t budget : {std::uint64_t(0), std::uint64_t(1), std::uint64_t(700), std::uint64_t(5000),
                                   std::uint64_t(1) << 16, std::uint64_t(1) << 30})
        for (const auto& reaches : std::vector<std::vector<std::uint32_t>>{{0, 0, 0}, {2, 0, 5}, {9, 13, 1}, {40, 0, 300}}) {
          Runs w(cls);
          w.width = wd;
          w.height = ht;
          const auto m = make(w, chain(*w.snapshot(), {{"t.rscratch", reach(reaches[0])}, {"t.rcpu", reach(reaches[1])},
                                                       {"t.rscratch", reach(reaches[2])}}),
                              {{"band_bytes", budget}});
          ASSERT_TRUE(m->in.instance);
          const std::string where = std::string(gpu::className(cls)) + " " + std::to_string(wd) + "x" + std::to_string(ht) +
                                    " band_bytes " + std::to_string(budget) + " reaches " + std::to_string(reaches[0]) +
                                    "," + std::to_string(reaches[1]) + "," + std::to_string(reaches[2]);
          const Unit& u = frame_unit(*m);
          ASSERT_EQ(u.runs.size(), budget ? 1u : 0u) << where;
          EXPECT_EQ(rows_hold(u), "") << where << "\n" << m->instance().print();
          EXPECT_EQ(check_unit(u, cls), "") << where;
          Runner run(*w.td);
          std::string e;
          const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
          ASSERT_FALSE(out.empty()) << where << ": " << e;
          EXPECT_EQ(all_completed(out), "") << where;
          run.release();
          ++checked;
        }
  EXPECT_EQ(checked, 2u * 3 * 6 * 4);
}

TEST(Runs, TheLastBandCarriesEachStageToTheFramesEnd) {
  Runs w;
  // Three products of RGBA16Float at 64 texels a row: 1536 bytes a row, so 15360 bytes make bands of 10 rows: 7 bands,
  // the last [60, 64).
  const auto m = make(w, chain(*w.snapshot(), {{"t.rscratch", reach(0)}, {"t.rcpu", reach(4)}, {"t.rscratch", reach(3)}}),
                      {{"band_bytes", 15360}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  const RunSite& x = u.runs[0];
  EXPECT_EQ(x.band_rows, 10u);
  EXPECT_EQ(x.bands, 7u);
  EXPECT_EQ(x.lags, (std::vector<std::uint32_t>{0, 4, 7}));
  const auto last = [&](const std::string& kind, std::size_t nth) {
    std::vector<std::array<std::uint32_t, 3>> b = bands_of(u, kind);
    std::vector<std::array<std::uint32_t, 3>> in_last;
    for (const auto& r : b)
      if (r[0] == 6) in_last.push_back(r);
    return nth < in_last.size() ? in_last[nth] : std::array<std::uint32_t, 3>{};
  };
  EXPECT_EQ(last("t.rscratch", 0), (std::array<std::uint32_t, 3>{6, 60, 4})) << m->instance().print();
  EXPECT_EQ(last("t.rcpu", 0), (std::array<std::uint32_t, 3>{6, 56, 8}));
  EXPECT_EQ(last("t.rscratch", 1), (std::array<std::uint32_t, 3>{6, 53, 11}));
  // The first band: the second stage on [0, 6), the third on [0, 3).
  const std::vector<std::array<std::uint32_t, 3>> cpu = bands_of(u, "t.rcpu");
  ASSERT_FALSE(cpu.empty());
  EXPECT_EQ(cpu.front(), (std::array<std::uint32_t, 3>{0, 0, 6}));
  EXPECT_EQ(rows_hold(u), "");
}

TEST(Runs, OneRowBands) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rscratch", reach(0)}, {"t.rscratch", reach(2)}}), {{"band_bytes", 1}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  EXPECT_EQ(u.runs[0].band_rows, 1u);
  EXPECT_EQ(u.runs[0].bands, 64u);
  // The second stage, two rows behind, is empty in the first two bands and flushes three rows in the last.
  std::size_t passes = 0, one_row = 0;
  for (const PassSite& s : u.passes)
    if (s.run >= 0) {
      ++passes;
      one_row += s.region.height == 1;
    }
  EXPECT_EQ(passes, 2u * (64 + 62)) << "two templates a stage: 64 bands of the first, 62 non-empty of the second";
  EXPECT_EQ(one_row, passes - 2) << "every pass one row but the second stage's last two (its flush of three rows)";
  EXPECT_EQ(rows_hold(u), "");
}

TEST(Runs, ReachesSummingPastABand) {
  Runs w;
  // Bands of 4 rows; lags 0, 6 and 15: the last stage's first rows come four bands after the first stage's.
  const RegistrySnapshot& r = *w.snapshot();
  const auto m = make(w, chain(r, {{"t.rscratch", reach(1)}, {"t.rscratch", reach(6)}, {"t.rscratch", reach(9)}}),
                      {{"band_bytes", 4 * 3 * 64 * 8}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  EXPECT_EQ(u.runs[0].band_rows, 4u);
  EXPECT_EQ(u.runs[0].lags, (std::vector<std::uint32_t>{0, 6, 15}));
  std::uint32_t first_band_of_last = ~0u;
  for (const PassSite& s : u.passes)
    if (s.run >= 0 && s.work == u.runs[0].works[2]) first_band_of_last = std::min(first_band_of_last, s.band);
  EXPECT_EQ(first_band_of_last, 3u) << "band 3 is [12, 16): less 15, rows [0, 1)";
  EXPECT_EQ(rows_hold(u), "");
  EXPECT_EQ(check_unit(u, w.cls), "");
}

TEST(Runs, AProductPublishedInMidRunIsWrittenByRowsInItsProducersUnitAndReadWholeAfter) {
  Runs w;
  const auto g = [&] {
    return chain(*w.snapshot(), {{"t.blur", radius(1)}, {"t.tint_shared", tint(0.2f)}, {"t.blur", radius(1)},
                                 {"t.tint", tint(0.4f)}});
  };
  {
    const auto m = make(w, g(), {}, Answer::Publish);
    ASSERT_TRUE(m->in.instance);
    const Plan& p = *m->p.plan;
    ASSERT_EQ(p.runs.size(), 1u);
    EXPECT_EQ(p.runs[0].shared.size(), 1u) << "the shared tint is in run order only when kept";
    const Instance& in = m->instance();
    ASSERT_EQ(in.units.size(), 2u) << in.print();
    const Unit& producer = in.units[0];
    ASSERT_EQ(producer.runs.size(), 1u) << in.print();
    EXPECT_EQ(producer.runs[0].works.size(), 2u) << "blur, then the shared tint it publishes, by rows";
    EXPECT_EQ(producer.runs[0].order.size(), 1u) << "the blur's product; the published one is no product inside it";
    const std::int64_t published = slot_of(producer, "t.tint_shared#");
    ASSERT_GE(published, 0);
    EXPECT_TRUE(producer.graph.slots[std::size_t(published)].produced);
    EXPECT_EQ(rows_hold(producer), "");
    const Unit& frame = in.units[1];
    ASSERT_EQ(frame.runs.size(), 1u);
    EXPECT_EQ(frame.runs[0].works.size(), 2u) << "blur, tint: the run continues after the product, read whole";
    const std::int64_t read = slot_of(frame, "t.tint_shared#");
    ASSERT_GE(read, 0);
    for (std::uint32_t ui = 0; ui < frame.graph.uses.size(); ++ui)
      if (frame.graph.uses[ui].slot == std::uint32_t(read)) EXPECT_EQ(frame.parts[ui].rows, 0u);
    EXPECT_EQ(rows_hold(frame), "");
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(in, m->ctx, &e);
    ASSERT_FALSE(out.empty()) << e;
    EXPECT_EQ(all_completed(out), "");
    run.release();
  }
  {
    const auto m = make(w, g(), {}, Answer::Keep);
    ASSERT_TRUE(m->in.instance);
    ASSERT_EQ(m->instance().units.size(), 1u);
    const Unit& u = frame_unit(*m);
    ASSERT_EQ(u.runs.size(), 1u);
    EXPECT_EQ(u.runs[0].works.size(), 4u) << "kept: one run of four";
    EXPECT_EQ(u.runs[0].order.size(), 3u) << "the shared tint kept is in run order";
  }
}

// ---- What a stage is handed ----------------------------------------------------------------------------------------

TEST(Runs, ARecordCallbackIsHandedItsRectangle) {
  Runs w;
  w.width = 40;
  w.height = 30;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rscratch", reach(2)}, {"t.rcpu", reach(1)}, {"t.blur", radius(1)}}),
                      {{"band_bytes", 3000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  handed().clear();
  Runner run(*w.td);
  std::string e;
  ASSERT_FALSE(run.run(m->instance(), m->ctx, &e).empty()) << e;
  run.release();
  std::size_t seen = 0;
  for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
    const PassSite& s = u.passes[p];
    if (s.kind != PassSite::Kind::Work) continue;
    const Work& work = m->instance().works[s.work];
    if (work.exec->record && handed().count(std::to_string(p))) {
      EXPECT_EQ(handed()[std::to_string(p)], s.region) << u.labels.passes[p];
      ++seen;
    }
    if (s.run < 0) EXPECT_EQ(s.region, (Region{0, 0, work.width, work.height})) << u.labels.passes[p];
    else EXPECT_TRUE(s.region.x == 0 && s.region.width == 40 && s.region.height > 0) << u.labels.passes[p];
  }
  EXPECT_GT(seen, 4u);
}

TEST(Runs, ARegionalStageWithCpuWorkRunsItOnceAndEveryRectangleReadsItsStreamWhole) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.blur", radius(1)}, {"t.rcpu", reach(0)}, {"t.blur", radius(1)}}),
                      {{"band_bytes", 4000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  EXPECT_EQ(u.runs[0].works.size(), 3u) << "CPU work does not keep a node out of a run";
  const std::int64_t table = slot_of(u, "t.rcpu#");
  std::int64_t stream = -1;
  for (std::size_t s = 0; s < u.graph.slots.size(); ++s)
    if (u.labels.slots[s].find(".table") != std::string::npos) stream = std::int64_t(s);
  ASSERT_GE(table, 0);
  ASSERT_GE(stream, 0);
  std::size_t reads = 0;
  for (std::uint32_t ui = 0; ui < u.graph.uses.size(); ++ui)
    if (u.graph.uses[ui].slot == std::uint32_t(stream)) {
      EXPECT_EQ(u.graph.uses[ui].access, gpu::Access::Read);
      EXPECT_EQ(u.parts[ui].rows, 0u) << "a Stream slot is read whole by every rectangle";
      ++reads;
    }
  EXPECT_EQ(reads, u.runs[0].bands) << "one read a band (its lag is 0, so none of its rectangles is empty)";
  cpu_runs = 0;
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  run.release();
  EXPECT_EQ(cpu_runs, 1) << "the instance's CPU work runs once, before any pass";
}

TEST(Runs, OwnScratchIsWrittenThenReadByEachRectanglesRowsOnly) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rscratch", reach(1)}, {"t.rscratch", reach(1)}}), {{"band_bytes", 2048}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  for (std::size_t s = 0; s < u.graph.slots.size(); ++s) {
    if (u.labels.slots[s].find(".tmp") == std::string::npos) continue;
    std::uint32_t written_to = 0;
    for (std::uint32_t p = 0; p < u.graph.passes.size(); ++p)
      for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
        const std::uint32_t ui = u.graph.passes[p].firstUse + k;
        if (u.graph.uses[ui].slot != s) continue;
        const UsePart& part = u.parts[ui];
        ASSERT_NE(part.rows, 0u);
        EXPECT_EQ(part.row0, u.passes[p].region.y);
        EXPECT_EQ(part.row1, u.passes[p].region.y + u.passes[p].region.height);
        if (u.graph.uses[ui].access == gpu::Access::Write) written_to = part.row1;
        else EXPECT_EQ(written_to, part.row1) << "read after its own rectangle's write";
      }
  }
  EXPECT_EQ(check_unit(u, w.cls), "");
}

// ---- L5 -------------------------------------------------------------------------------------------------------------

TEST(Runs, L5RefusesAReadByRowsBeforeItsRowsAreWritten) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.blur", radius(1)}, {"t.blur", radius(1)}}), {{"band_bytes", 4096}});
  ASSERT_TRUE(m->in.instance);
  Unit u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  // The second blur's first pass reads its input by rows: make it read past what the first blur has written.
  bool tampered = false;
  for (std::uint32_t p = 0; p < u.graph.passes.size() && !tampered; ++p) {
    if (u.passes[p].run < 0 || u.passes[p].work != u.runs[0].works[1]) continue;
    for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
      UsePart& part = u.parts[u.graph.passes[p].firstUse + k];
      if (u.graph.uses[u.graph.passes[p].firstUse + k].access == gpu::Access::Read && part.rows) {
        part.row1 = part.rows;
        tampered = true;
      }
    }
  }
  ASSERT_TRUE(tampered);
  const std::string e = check_unit(u, w.cls);
  EXPECT_NE(e.find("L5.parts: "), std::string::npos) << e;
  EXPECT_NE(e.find("a read by rows follows writes covering those rows"), std::string::npos) << e;
}

TEST(Runs, L5RefusesARowOfAProductWrittenTwice) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.blur", radius(1)}, {"t.blur", radius(1)}}), {{"band_bytes", 4096}});
  ASSERT_TRUE(m->in.instance);
  Unit u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  // The first blur's product: its second band's write made to start where its first band's did.
  std::int64_t first = -1;
  bool tampered = false;
  for (std::uint32_t p = 0; p < u.graph.passes.size() && !tampered; ++p)
    for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
      const std::uint32_t ui = u.graph.passes[p].firstUse + k;
      UsePart& part = u.parts[ui];
      if (u.passes[p].work != u.runs[0].works[0] || u.graph.uses[ui].access == gpu::Access::Read || !part.rows ||
          u.slots[u.graph.uses[ui].slot].role != SlotSite::Role::Product)
        continue;
      if (first < 0) {
        first = part.row0;
      } else {
        part.row0 = std::uint32_t(first);
        tampered = true;
      }
    }
  ASSERT_TRUE(tampered);
  const std::string e = check_unit(u, w.cls);
  EXPECT_NE(e.find("L5.parts: "), std::string::npos) << e;
  EXPECT_NE(e.find("again: a product's row is written once"), std::string::npos) << e;
}

TEST(Runs, OwnScratchWrittenAndReadByTwoPassesIsStillARun) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rscratch", reach(0)}, {"t.rscratch", reach(2)}}), {{"band_bytes", 3000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << "two passes, one writer of the output: a run";
  EXPECT_EQ(check_unit(u, w.cls), "");
  EXPECT_EQ(rows_hold(u), "");
}

// ---- The memo and the keys ---------------------------------------------------------------------------------------

TEST(Runs, ThePlanIsTheSameColdAndWarm) {
  Runs w;
  const Graph g = chain(*w.snapshot(), {{"t.blur", radius(1)}, {"t.tint", tint(0.3f)}, {"t.blur", radius(2)}});
  const ResolvedPreset pr = w.preset();
  PlanMemo memo;
  const ShapedPlan cold = memo.get(g, pr, *w.snapshot());
  const ShapedPlan warm = memo.get(g, pr, *w.snapshot());
  ASSERT_TRUE(cold.plan) << cold.error;
  EXPECT_EQ(cold.plan, warm.plan);
  EXPECT_EQ(memo.order_hits(), 1u);
  const Lowered fresh = lower(cold.canonical->shape, pr, *w.snapshot());
  ASSERT_TRUE(fresh.plan);
  EXPECT_EQ(*fresh.plan, *cold.plan);
  EXPECT_EQ(fresh.plan->hash(), cold.plan->hash());
  EXPECT_EQ(cold.plan->runs.size(), 1u);
  // band_bytes is tuning: another value is another plan, none at 0.
  const ResolvedPreset off = w.preset({{"band_bytes", 0}});
  EXPECT_NE(tuning_hash(off), tuning_hash(pr));
  const ShapedPlan none = memo.get(g, off, *w.snapshot());
  ASSERT_TRUE(none.plan);
  EXPECT_TRUE(none.plan->runs.empty());
  EXPECT_NE(none.plan->hash(), cold.plan->hash());
}

TEST(Runs, NoKeyMoves) {
  const auto g = [](const RegistrySnapshot& r) {
    return chain(r, {{"t.blur", radius(1)}, {"t.tint_shared", tint(0.2f)}, {"t.blur", radius(2)}});
  };
  Runs on, off(DeviceClass::VulkanCore, false);
  const Graph a = g(*on.snapshot()), b = g(*off.snapshot());
  ASSERT_EQ(a.nodes().size(), b.nodes().size());
  for (std::size_t i = 0; i < a.nodes().size(); ++i) EXPECT_EQ(a.nodes()[i].hash, b.nodes()[i].hash) << i;
  EXPECT_EQ(frame_key(a), frame_key(b));
  EXPECT_EQ(on.preset().key, off.preset().key);
  EXPECT_EQ(on.preset().key, on.preset({{"band_bytes", 0}}).key) << "band_bytes is tuning, outside the preset key";
  const auto ma = make(on, g(*on.snapshot()), {}, Answer::Publish);
  const auto mz = make(on, g(*on.snapshot()), {{"band_bytes", 0}}, Answer::Publish);
  const auto mb = make(off, g(*off.snapshot()), {}, Answer::Publish);
  ASSERT_TRUE(ma->in.instance && mz->in.instance && mb->in.instance);
  EXPECT_FALSE(ma->instance().units.front().runs.empty()) << "the run is taken";
  std::size_t keys = 0;
  for (std::size_t q = 0; q < ma->instance().answers.size(); ++q) {
    if (!ma->instance().answers[q].asked) continue;
    EXPECT_EQ(ma->instance().answers[q].key, mb->instance().answers[q].key) << q;
    EXPECT_EQ(ma->instance().answers[q].key, mz->instance().answers[q].key) << q;
    ++keys;
  }
  EXPECT_EQ(keys, 1u) << "the shared tint's product key";
}

}  // namespace
}  // namespace palladion::graph
