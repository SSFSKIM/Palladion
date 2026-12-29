// Runs of regional nodes (C12 N3, L8): which chains the plan holds as runs and which it refuses, the lagged row bands an
// instance lowers a run into (every row of every product written once, no read before its rows, the last band, one-row
// bands, reaches summing past a band, a product published in mid-run), the rectangle a record callback is handed, a
// regional stage with CPU work, L5's row bookkeeping refusing, and that neither the plan's memo nor any key moves. And the
// bound on one dispatch (Cost, Cut axis, dispatch_ns): a pass cut into the fewest chunks within the bound, the band
// height the smaller of the bytes rule and the time rule, a run of one node cut too, and the refusals on apple_tile.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "neutral.h"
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
/// The chunk each recorded pass was handed, by template name and chunk index (the last recording's).
std::map<std::string, Chunk>& chunked() {
  static std::map<std::string, Chunk> m;
  return m;
}
int cpu_runs = 0;

/// Records as the test implementations do (exec_kinds.cpp's recorder), keeping the rectangle each pass is handed.
std::function<void(RecordContext&)> capture() {
  return [](RecordContext& c) {
    handed()[std::to_string(c.pass)] = c.region;
    chunked()[c.tmpl.name + "#" + std::to_string(c.chunk.index)] = c.chunk;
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
  // ---- The bound on one dispatch: kinds whose estimates the tests below choose -------------------------------------
  // t.rcost: regional, `reach`, `items` and `worst` (0: no worst row counted); one pass estimated at 1 us, 1 us a row
  // and 0.1 us an item.
  {
    NodeKind k = reaching("t.rcost");
    k.params = {u32("reach"), u32("items"), u32("worst")};
    r.add_kind(k);
    Implementation i = impl("t.rcost", "t.rcost", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {{"items", Cost::Fs::fs(100'000'000)}}};
      return f;
    });
    i.exec.regional = true;
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      const std::uint32_t worst = c.nodes[0]->params[2].u;
      z.counts = {{"items", c.nodes[0]->params[1].u, worst ? std::optional<std::uint64_t>(worst) : std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, "t.rcost", {"t.rcost"});
  }
  // t.list: `in`, `items`; "items" is cut along its own axis (the count `items`, finest 8) and writes per-chunk partials
  // into own scratch, which "combine" reads into the output. Estimated at 1 us and 10 us an item; the combine at 1 us.
  {
    NodeKind k = reaching("t.list");
    k.params = {u32("items")};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl("t.list", "t.list", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("partials")};
      f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                  pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
      f.passes[0].cut = CutAxis{"items", 8, 1};
      f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.counts = {{"items", c.nodes[0]->params[0].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, "t.list", {"t.list"});
  }
  // t.many: `in`, `items`, `declared`, `calls`; as t.list's "items" pass (cut along `items`, finest 8; 1 us and 10 us
  // an item, the output written whole by a combine), whose record call makes `calls` dispatches of a chunk and whose
  // Cost declares `declared` (Cost::dispatches). A shape parameter, so the plan holds the declaration. t.many.cal: the
  // same with a Calibrated Cost (fixed and run swept at `declared`, unit at 0 to 32).
  for (const bool cal : {false, true}) {
    const std::string id = cal ? "t.many.cal" : "t.many";
    NodeKind k = reaching(id);
    ParamDecl declared = u32("declared");
    declared.shape = true;
    k.params = {u32("items"), declared, u32("calls")};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl(id, id, "", rgba, [cal](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("partials")};
      f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                  pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
      const std::uint32_t d = s[0].param("declared")->u;
      f.passes[0].cost->dispatches = d;
      if (cal) {
        f.passes[0].cost->provenance = Cost::Provenance::Calibrated;
        f.passes[0].cost->swept = {{"fixed", d, d}, {"unit", 0, 32}};
        f.passes[0].cost->swept_run = Cost::RunRange{d, d};
        f.passes[0].cost->provisional = Cost::Terms{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
      }
      f.passes[0].cut = CutAxis{"items", 8, 1};
      f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      return f;
    });
    i.exec.record = [](RecordContext& c) {
      chunked()[c.tmpl.name + "#" + std::to_string(c.chunk.index)] = c.chunk;
      gpu::PassEncoder* e = c.open();
      if (!e) return;
      const std::uint32_t calls = c.template_index == 0 ? c.nodes[0]->params[2].u : 1;
      for (std::uint32_t k = 0; k < calls; ++k) e->dispatch(c.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.counts = {{"items", c.nodes[0]->params[0].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, id, {id});
  }
  // t.pair: `in`, `a`, `b`; two passes, each cut on an axis of its own ("a" and "b", finest 1; 1 us and 10 us a unit),
  // that together write the output whole, declared a complementary set (Fragment::complements): each declares a Write
  // of the output, and whichever of them has chunks first holds the set's Write. t.pair.shared: the same, its product
  // shared (Reuse::Shared), so a frame may publish it from a unit of its own. t.pair.cal: the same with Calibrated
  // Costs (fixed and run swept at 1, unit at 0 to 32).
  for (const std::string id : {"t.pair", "t.pair.shared", "t.pair.cal"}) {
    NodeKind k = reaching(id);
    k.params = {u32("a"), u32("b")};
    k.reach = nullptr;
    if (id == "t.pair.shared") k.reuse = Reuse::Shared;
    r.add_kind(k);
    Implementation i = impl(id, id, "", rgba, [cal = id == "t.pair.cal"](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("a", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)}),
                  pass("b", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      for (std::size_t t = 0; t < 2; ++t) {
        f.passes[t].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
        f.passes[t].cut = CutAxis{t ? "b" : "a", 1, std::nullopt};
        if (cal) {
          f.passes[t].cost->provenance = Cost::Provenance::Calibrated;
          f.passes[t].cost->swept = {{"fixed", 1, 1}, {"unit", 0, 32}};
          f.passes[t].cost->swept_run = Cost::RunRange{1, 1};
          f.passes[t].cost->provisional = Cost::Terms{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
        }
      }
      f.complements = {{{0, 1}, {SlotRef::output()}, true}};
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.counts = {{"a", c.nodes[0]->params[0].u, std::nullopt}, {"b", c.nodes[0]->params[1].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, id, {id});
  }
  // t.idcut: `in`, `n`, with ids: "main" writes the output from `in`, and "ids", cut on `n` (finest 1; 1 us and 10 us a
  // unit), writes its ids where they are demanded.
  {
    NodeKind k = reaching("t.idcut");
    k.params = {u32("n")};
    k.reach = nullptr;
    k.ids = true;
    r.add_kind(k);
    Implementation i = impl("t.idcut", "t.idcut", "", {"t.rgba16", "t.ids", {}}, [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      if (s[0].ids) {
        f.passes.push_back(pass("ids", gpu::PassKind::Compute, {use(SlotRef::output(Port::Ids), W, kC)}));
        f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
        f.passes[1].cut = CutAxis{"n", 1, std::nullopt};
      }
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.counts = {{"n", c.nodes[0]->params[0].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, "t.idcut", {"t.idcut"});
  }
  // Kinds whose cut pass "items" (on `items`, finest 1; 1 us and 10 us an item) has a combine of another shape, each
  // `in`, `items`, recording as t.many does:
  //   t.zc.alias    "items" writes the output; "combine" reads its component 0 and writes it (in place, by an alias)
  //   t.zc.init     "init" writes the partials, "items" updates them, "combine" reads them into the output
  //   t.zc.inplace  "items" writes the partials; "combine" keeps them (a ReadWrite) and writes the output
  //   t.zc.huge     t.list's shape (items into partials, combined) over 2^63 + 1 items, estimated at 1 us a dispatch
  const auto zc = [&](const std::string& id, std::function<Fragment()> make, std::uint64_t huge) {
    NodeKind k = reaching(id);
    k.params = {u32("items")};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl(id, id, "", rgba, [make](std::span<const NodeShape>, const PlanContext&) { return make(); });
    i.exec.record = [](RecordContext& c) {
      chunked()[c.tmpl.name + "#" + std::to_string(c.chunk.index)] = c.chunk;
      gpu::PassEncoder* e = c.open();
      if (!e) return;
      e->dispatch(c.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    i.exec.sizes = [huge](const SizeContext& c) {
      Sizes z;
      z.counts = {{"items", huge ? huge : c.nodes[0]->params[0].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, id, {id});
  };
  const auto cut_items = [](PassTemplate& p, std::optional<std::uint32_t> combine, bool unit = true) {
    p.cost = Cost{Cost::Fs::fs(1'000'000'000), unit ? Cost::Fs::fs(10'000'000'000) : Cost::Fs{}, {}};
    p.cut = CutAxis{"items", 1, combine};
  };
  zc("t.zc.alias", [cut_items] {
    Fragment f;
    f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)}),
                pass("combine", gpu::PassKind::Compute,
                     {use(SlotRef::output(Port::Main, 0), R, kC), use(SlotRef::output(), W, kC)})};
    cut_items(f.passes[0], 1);
    f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    return f;
  }, 0);
  zc("t.zc.init", [cut_items] {
    Fragment f;
    f.slots = {bytes("partials")};
    f.passes = {pass("init", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC)}),
                pass("items", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), gpu::Access::ReadWrite, kC)}),
                pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    cut_items(f.passes[1], 2);
    f.passes[2].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    return f;
  }, 0);
  zc("t.zc.inplace", [cut_items] {
    Fragment f;
    f.slots = {bytes("partials")};
    f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                pass("combine", gpu::PassKind::Compute,
                     {use(SlotRef::own(0), gpu::Access::ReadWrite, kC), use(SlotRef::output(), W, kC)})};
    cut_items(f.passes[0], 1);
    f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    return f;
  }, 0);
  zc("t.zc.huge", [cut_items] {
    Fragment f;
    f.slots = {bytes("partials")};
    f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    cut_items(f.passes[0], 1, false);
    f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    return f;
  }, (std::uint64_t(1) << 63) + 1);
  //   t.zc.order    as t.zc.inplace, its combine listing a Write of the partials before its Read of them
  //   t.zc.twice    "init" and "items", both cut on `items`: init writes the partials, items updates them, combined
  //   t.zc.half     "left", uncut, writes part 0 of 2 of the output, and "right", cut on `items`, part 1 of 2
  //   t.zc.readonly "items", cut on `items`, only reads `in`; "main", uncut, writes the output
  zc("t.zc.order", [cut_items] {
    Fragment f;
    f.slots = {bytes("partials")};
    f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                pass("combine", gpu::PassKind::Compute,
                     {use(SlotRef::own(0), W, kC), use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    cut_items(f.passes[0], 1);
    f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    return f;
  }, 0);
  zc("t.zc.twice", [cut_items] {
    Fragment f;
    f.slots = {bytes("partials")};
    f.passes = {pass("init", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC)}),
                pass("items", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), gpu::Access::ReadWrite, kC)}),
                pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    cut_items(f.passes[0], std::nullopt);
    cut_items(f.passes[1], 2);
    f.passes[2].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    return f;
  }, 0);
  zc("t.zc.half", [cut_items] {
    Fragment f;
    f.passes = {pass("left", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC, 2, false, 0)}),
                pass("right", gpu::PassKind::Compute,
                     {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC, 2, false, 1)})};
    f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    cut_items(f.passes[1], std::nullopt);
    return f;
  }, 0);
  zc("t.zc.readonly", [cut_items] {
    Fragment f;
    f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC)}),
                pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
    cut_items(f.passes[0], std::nullopt);
    f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
    return f;
  }, 0);
  // t.zc.wide: one pass cut on `items` over 10^19 + 1 items, at 1 fs an item and no fixed term, so a bound of 10^13 ns
  // holds 10^19 items a chunk: two chunks, the second of one item. No combine.
  zc("t.zc.wide", [] {
    Fragment f;
    f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
    f.passes[0].cost = Cost{Cost::Fs{}, Cost::Fs::fs(1), {}};
    f.passes[0].cut = CutAxis{"items", 1, std::nullopt};
    return f;
  }, std::uint64_t(10'000'000'000'000'000'000u) + 1);
  // t.zc.fused: the fused 2D overlay's declaration (overlay2d.resolve, C12 N4's lane): CPU work into two Stream slots,
  // and one pass "resolve", cut on `groups` (finest 1) with no combine, reading both and writing the output and, where
  // demanded, the ids.
  {
    NodeKind k = reaching("t.zc.fused");
    k.params = {u32("groups")};
    k.reach = nullptr;
    k.ids = true;
    r.add_kind(k);
    Implementation i = impl("t.zc.fused", "t.zc.fused", "", {"t.rgba16", "t.ids", {}},
                            [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.cpu = true;
      f.slots = {bytes("words", gpu::Memory::Stream), bytes("paints", gpu::Memory::Stream)};
      PassTemplate p = pass("resolve", gpu::PassKind::Compute,
                            {use(SlotRef::own(0), R, kC), use(SlotRef::own(1), R, kC), use(SlotRef::output(), W, kC)});
      if (s[0].ids) p.uses.push_back(use(SlotRef::output(Port::Ids), W, kC));
      p.cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
      p.cut = CutAxis{"groups", 1, std::nullopt};
      f.passes = {std::move(p)};
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.slots = {16, 16};
      z.counts = {{"groups", c.nodes[0]->params[0].u, std::nullopt}};
      return z;
    };
    i.exec.cpu = [](const CpuContext& x) {
      for (const auto& b : x.stream)
        if (!b.empty()) std::memset(b.data(), 0, b.size());
    };
    add(r, std::move(i));
    line(r, "t.zc.fused", {"t.zc.fused"});
  }
  // t.zc.steps: a composite (it spans the preset's shutter steps) with no input, `a`, `b`: "a" and "b", repeated per
  // step and cut on their own axes (finest 1; 1 us and 10 us a unit), a complementary set over own scratch; "out",
  // uncut, writes the output, independently of them.
  {
    NodeKind k;
    k.id = "t.zc.steps";
    k.stage = Stage::Frame;
    k.conversion = Conversion::Composite;
    k.output = fixed(display());
    k.params = {u32("a"), u32("b")};
    r.add_kind(k);
    Implementation i = impl("t.zc.steps", "t.zc.steps", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("scratch")};
      f.passes = {pass("a", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC)}, Axis::Step),
                  pass("b", gpu::PassKind::Compute, {use(SlotRef::own(0), W, kC)}, Axis::Step),
                  pass("out", gpu::PassKind::Compute, {use(SlotRef::output(), W, kC)})};
      for (std::size_t t = 0; t < 2; ++t) {
        f.passes[t].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
        f.passes[t].cut = CutAxis{t ? "b" : "a", 1, std::nullopt};
      }
      f.passes[2].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.complements = {{{0, 1}, {SlotRef::own(0)}, false}};
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.slots = {64};
      z.counts = {{"a", c.nodes[0]->params[0].u, std::nullopt}, {"b", c.nodes[0]->params[1].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, "t.zc.steps", {"t.zc.steps"});
  }
  // t.pairids: `in`, `simple`, `complex`, with ids: two passes, cut on their own axes (finest 1; 1 us and 10 us a
  // unit), declared a complementary set over the output and, where demanded, the ids: a list of tiles split between
  // two kinds of work that together write the picture and its ids whole (as C12 N4's separate 2D overlay would).
  {
    NodeKind k = reaching("t.pairids");
    k.params = {u32("simple"), u32("complex")};
    k.reach = nullptr;
    k.ids = true;
    r.add_kind(k);
    Implementation i = impl("t.pairids", "t.pairids", "", {"t.rgba16", "t.ids", {}},
                            [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      std::vector<SlotRef> slots{SlotRef::output()};
      if (s[0].ids) slots.push_back(SlotRef::output(Port::Ids));
      for (const char* name : {"simple", "complex"}) {
        PassTemplate p = pass(name, gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC)});
        for (const SlotRef& x : slots) p.uses.push_back(use(x, W, kC));
        p.cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
        p.cut = CutAxis{name, 1, std::nullopt};
        f.passes.push_back(std::move(p));
      }
      f.complements = {{{0, 1}, slots, true}};
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.counts = {{"simple", c.nodes[0]->params[0].u, std::nullopt}, {"complex", c.nodes[0]->params[1].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, "t.pairids", {"t.pairids"});
  }
  // t.depth: `in`, `fixed_us`, `declared`, `depth`, `flagged`; one compute pass with no cut axis whose Cost is
  // `fixed_us` a dispatch and 1 ns a unit of the count "depth" (total = worst = `depth`, Count::per_dispatch when
  // `flagged`), declaring `declared` dispatches (Cost::dispatches); its record call makes that many.
  {
    NodeKind k = reaching("t.depth");
    ParamDecl fixed = u32("fixed_us"), declared = u32("declared"), twice = u32("twice");  // the terms that claim it: 1 fixed, 2 depth
    fixed.shape = declared.shape = twice.shape = true;
    k.params = {fixed, declared, u32("depth"), u32("flagged"), twice};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl("t.depth", "t.depth", "", rgba, [](std::span<const NodeShape> s, const PlanContext&) {
      Fragment f;
      f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      const auto price = [&](std::uint32_t bit, std::uint64_t fs) {
        return s[0].param("twice")->u & bit ? Cost::Fs::covering_twice(fs) : Cost::Fs::fs(fs);
      };
      f.passes[0].cost = Cost{price(1, std::uint64_t(s[0].param("fixed_us")->u) * 1'000'000'000), {}, {{"depth", price(2, 1'000'000)}}};
      f.passes[0].cost->dispatches = s[0].param("declared")->u;
      return f;
    });
    i.exec.record = [](RecordContext& c) {
      gpu::PassEncoder* e = c.open();
      if (!e) return;
      for (std::uint32_t k = 0; k < c.nodes[0]->params[1].u; ++k) e->dispatch(c.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      const std::uint64_t depth = c.nodes[0]->params[2].u;
      z.counts = {{"depth", depth, depth, c.nodes[0]->params[3].u != 0}};
      return z;
    };
    add(r, std::move(i));
    line(r, "t.depth", {"t.depth"});
  }
  // t.whole: `in`; one compute pass with no cut axis estimated at 0.9 ns a texel of its raster (about 15 ms at
  // 5440 by 3084): its finest unit is the whole pass.
  {
    NodeKind k = reaching("t.whole");
    k.params = {};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl("t.whole", "t.whole", "", rgba, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{{}, {}, {{std::string(kTexels), Cost::Fs::fs(900'000)}}};
      return f;
    });
    i.exec.record = capture();
    add(r, std::move(i));
    line(r, "t.whole", {"t.whole"});
  }
  // t.draw: `in`, `items`; a render pass into own scratch, cut along `items` (finest 1) and estimated at 1 us and 100
  // us an item, then a compute resolve into the output. t.draw.bare: the same with no estimate on either pass but the
  // resolve's.
  for (const bool bare : {false, true}) {
    const std::string id = bare ? "t.draw.bare" : "t.draw";
    NodeKind k = reaching(id);
    k.params = {u32("items")};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl(id, id, "", rgba, [bare](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {texture("canvas", gpu::Format::RGBA16Float, gpu::kTexColorTarget | gpu::kTexSampled)};
      f.passes = {pass("draw", gpu::PassKind::Render, {use(SlotRef::own(0), W, gpu::kStageColorTarget)}),
                  pass("resolve", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = bare ? std::nullopt : std::optional<Cost>(Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(100'000'000'000), {}});
      if (!bare) f.passes[0].cut = CutAxis{"items", 1, std::nullopt};
      f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.counts = {{"items", c.nodes[0]->params[0].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, id, {id});
  }
  // t.rbytes: as t.rcost (reach 0, 1 us and 1 us a row), writing a byte form (t.readback8), which a small
  // slot_bytes_limit cuts into parts.
  {
    r.add_kind(reaching("t.rbytes"));
    Implementation i = impl("t.rbytes", "t.rbytes", "", {"t.readback8", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};
      return f;
    });
    i.exec.regional = true;
    add(r, std::move(i));
    line(r, "t.rbytes", {"t.rbytes"});
  }
  // t.nocost: `in`; one compute pass with no estimate. t.badcut.*: fragments whose cut axis is malformed.
  const auto plain = [&](const std::string& id, bool regional, std::function<void(Fragment&)> edit) {
    r.add_kind(reaching(id));
    Implementation i = impl(id, id, "", rgba, [edit](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("partials")};
      f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                  pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      edit(f);
      return f;
    });
    i.exec.regional = regional;
    add(r, std::move(i));
    line(r, id, {id});
  };
  plain("t.nocost", false, [](Fragment& f) { f.passes[0].cost.reset(); });
  plain("t.badcut.regional", true, [](Fragment& f) { f.passes[0].cut = CutAxis{"items", 1, std::nullopt}; });
  plain("t.badcut.extent", false, [](Fragment& f) { f.passes[0].cut = CutAxis{"", 1, std::nullopt}; });
  plain("t.badcut.finest", false, [](Fragment& f) { f.passes[0].cut = CutAxis{"items", 0, std::nullopt}; });
  plain("t.badcut.combine", false, [](Fragment& f) { f.passes[1].cut = CutAxis{"items", 1, 0}; });
  // Two passes cut on axes of their own, "main" and "more", each naming "combine" as theirs.
  plain("t.badcut.twocombines", false, [](Fragment& f) {
    f.slots.push_back(bytes("more"));
    f.passes.insert(f.passes.begin() + 1,
                    pass("more", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(1), W, kC)}));
    f.passes[2].uses.push_back(use(SlotRef::own(1), R, kC));
    f.passes[0].cut = CutAxis{"items", 1, 2};
    f.passes[1].cut = CutAxis{"items", 1, 2};
  });

  bad("t.rbad.render", [] {
    Fragment f;
    f.passes = {pass("main", gpu::PassKind::Render,
                     {use(SlotRef::input(0), R, gpu::kStageFragment), use(SlotRef::output(), W, gpu::kStageColorTarget)})};
    return f;
  });
}

struct Runs : World {
  explicit Runs(DeviceClass c = DeviceClass::VulkanCore, bool regional = true, bool regional_fused = true, bool shares = true)
      : World(false, c, options(regional, regional_fused), shares) {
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

// A regional node's own slot inside a run is written by rows, so its first Write is a part: declared lifetime-local
// (SlotTemplate::lifetime_local), it is refused at instantiation by name, typed Defect.
TEST(Runs, ALifetimeLocalSlotFirstWrittenByRowsIsRefused) {
  Runs w;
  w.r.add_kind(reaching("t.rscratch.local"));
  Implementation s = impl("t.rscratch.local", "t.rscratch.local", "", {"t.rgba16", "", {}},
                          [](std::span<const NodeShape>, const PlanContext&) {
                            Fragment f;
                            f.slots = {texture("tmp", gpu::Format::RGBA16Float, gpu::kTexStorage)};
                            f.slots[0].lifetime_local = true;
                            f.passes = {pass("prepare", gpu::PassKind::Compute,
                                             {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                                        pass("apply", gpu::PassKind::Compute,
                                             {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
                            return f;
                          });
  s.exec.regional = true;
  s.exec.record = capture();
  add(w.r, std::move(s));
  line(w.r, "t.rscratch.local", {"t.rscratch.local"});
  const Graph g = chain(*w.snapshot(), {{"t.rscratch.local", reach(0)}, {"t.rscratch", reach(2)}});
  const ResolvedPreset pr = w.preset({{"band_bytes", 1}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  const Instantiated in = instantiate(ctx);
  ASSERT_FALSE(in.instance);
  ASSERT_TRUE(in.refusal) << in.error;
  EXPECT_EQ(in.refusal->kind, Refusal::Kind::Defect);
  EXPECT_NE(in.error.find("lifetime-local"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find(".tmp'"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find(".prepare{0+1}'"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find("is a Write of rows [0, 1), not a whole Write"), std::string::npos) << in.error;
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
    // Hosted, the same two runs in one unit: neither goes through the product, whose reader still reads it whole.
    const auto m = make(w, g(), {}, Answer::Publish);
    ASSERT_TRUE(m->in.instance);
    m->res->own_unit = [](const ProductRequest&) { return false; };
    m->in = instantiate(m->ctx);
    ASSERT_TRUE(m->in.instance) << m->in.error;
    ASSERT_EQ(m->instance().units.size(), 1u);
    const Unit& u = frame_unit(*m);
    ASSERT_EQ(u.runs.size(), 2u) << m->instance().print();
    for (const RunSite& x : u.runs) {
      EXPECT_EQ(x.works.size(), 2u);
      EXPECT_EQ(x.order.size(), 1u);
    }
    const std::int64_t s = slot_of(u, "t.tint_shared#");
    ASSERT_GE(s, 0);
    EXPECT_TRUE(u.graph.slots[std::size_t(s)].produced);
    for (std::uint32_t ui = 0; ui < u.graph.uses.size(); ++ui)
      if (u.graph.uses[ui].slot == std::uint32_t(s) && u.graph.uses[ui].access == gpu::Access::Read) EXPECT_EQ(u.parts[ui].rows, 0u);
    EXPECT_EQ(rows_hold(u), "");
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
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

// ---- Records and runs --------------------------------------------------------------------------------------------

ProductType records() { return {Domain::Data, Structure::Records, Coverage::None, {}}; }

/// Beside the run kinds: the byte form t.rrows (16-byte records); t.rrec.make (stage 1, `rows` records, regional by
/// declaration) and t.rrec.use (stage 6: `in` and a Records `table`, regional, writing t.rgba16).
void register_records_kinds(Registry& r) {
  Component rows;
  rows.name = "rows";
  rows.kind = gpu::SlotKind::Bytes;
  rows.record_bytes = 16;
  r.add_form({"t.rrows", {rows}, "", false});
  NodeKind make;
  make.id = "t.rrec.make";
  make.stage = Stage::Data;
  make.params = {u32("rows")};
  make.output = fixed(records());
  r.add_kind(std::move(make));
  NodeKind use;
  use.id = "t.rrec.use";
  use.stage = Stage::Frame;
  use.inputs = {port("in", display()), port("table", records())};
  use.output = as_port(0);
  r.add_kind(std::move(use));
  Implementation m = impl("t.rrec.make", "t.rrec.make", "", {"t.rrows", "", {}}, generic);
  m.exec.regional = true;
  m.exec.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(c.nodes[0]->params[0].u) * 16}};
  };
  add(r, std::move(m));
  line(r, "t.rrec.make", {"t.rrec.make"});
  Implementation u = impl("t.rrec.use", "t.rrec.use", "", {"t.rgba16", "", {{}, {"t.rrows"}}}, generic);
  u.exec.regional = true;
  add(r, std::move(u));
  line(r, "t.rrec.use", {"t.rrec.use"});
}

struct RecordRuns : Runs {
  RecordRuns() { register_records_kinds(r); }
  /// fill -> use(in), make(rows) -> use(table) -> blur -> encode; the blur is the picture.
  Graph graph(std::uint32_t rows = 37) const {
    GraphBuilder b(*snapshot());
    const NodeRef use = b.add("t.rrec.use", {}, {{Input::of(b.add("t.fill", den1()))}, {Input::of(b.add("t.rrec.make", {Value::u32(rows)}))}});
    const NodeRef blur = b.add("t.blur", radius(1), {{Input::of(use)}});
    b.picture(blur);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(blur)}}));
    return built(b.build());
  }
};

// (a) A node that writes Records is in no run, even declared regional, and the plan's print names why beside it.
TEST(RecordsRuns, ANodeThatWritesRecordsIsInNoRunAndThePrintSaysWhy) {
  RecordRuns w;
  const auto m = make(w, w.graph(), {{"band_bytes", 4096}});
  ASSERT_TRUE(m->in.instance);
  const Plan& p = *m->p.plan;
  for (const PlanRun& run : p.runs)
    for (std::uint32_t v : run.nodes) EXPECT_NE(p.nodes[v].shape.kind, "t.rrec.make") << p.print();
  const std::string print = p.print();
  const std::size_t at = print.find(" t.rrec.make ");
  ASSERT_NE(at, std::string::npos);
  const std::string line = print.substr(at, print.find('\n', at) - at);
  EXPECT_NE(line.find("writes Records"), std::string::npos) << line;
  EXPECT_EQ(print.find("writes Records", print.find('\n', at)), std::string::npos) << "only beside that node";
  // Nor does the time rule cut it by rows: a table has no rows.
  for (const Unit& u : m->instance().units)
    for (const RunSite& x : u.runs)
      for (std::uint32_t wk : x.works) EXPECT_NE(m->p.plan->nodes[m->instance().works[wk].node].shape.kind, "t.rrec.make");
}

// (b) A regional consumer in a run reads its Records table whole in every band: no part, no rows, the same slot.
TEST(RecordsRuns, ARegionalConsumerReadsItsRecordsTableWholeInEveryBand) {
  RecordRuns w;
  const auto m = make(w, w.graph(), {{"band_bytes", 4096}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
  ASSERT_EQ(u.runs[0].works.size(), 2u) << "t.rrec.use -> t.blur";
  ASSERT_GT(u.runs[0].bands, 1u);
  std::set<std::uint32_t> slots;
  std::set<std::uint32_t> bands;
  for (std::uint32_t p = 0; p < u.graph.passes.size(); ++p) {
    if (u.passes[p].run < 0 || u.passes[p].work != u.runs[0].works[0]) continue;
    bands.insert(u.passes[p].band);
    bool table = false;
    for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
      const std::uint32_t ui = u.graph.passes[p].firstUse + k;
      if (u.labels.slots[u.graph.uses[ui].slot].find("t.rrows") == std::string::npos) continue;
      table = true;
      slots.insert(u.graph.uses[ui].slot);
      EXPECT_EQ(u.graph.uses[ui].access, gpu::Access::Read);
      EXPECT_EQ(u.parts[ui].parts, 0u) << "no part";
      EXPECT_EQ(u.parts[ui].rows, 0u) << "not by rows: the whole table";
    }
    EXPECT_TRUE(table) << u.labels.passes[p];
  }
  EXPECT_EQ(bands.size(), u.runs[0].bands) << "a pass in every band";
  EXPECT_EQ(slots.size(), 1u) << "the same slot in every band";
  EXPECT_EQ(rows_hold(u), "");
  EXPECT_EQ(check_unit(u, w.cls), "");
}

// (c) A node that writes Records whose group mixes a regional member and one that is not: with the regional one chosen
// it still has no rows, so the time rule makes no run of it, under any bound, and the plan's print names why.
TEST(RecordsRuns, AMixedGroupsRegionalMemberThatWritesRecordsIsNeverCutByRows) {
  RecordRuns w;
  NodeKind k;
  k.id = "t.rrec.mixed";
  k.stage = Stage::Data;
  k.params = {u32("rows")};
  k.output = fixed(records());
  w.r.add_kind(std::move(k));
  for (const bool regional : {false, true}) {
    Implementation i = impl("t.rrec.mixed", regional ? "rmix.rows" : "rmix.plain", "rmix", {"t.rrows", "", {}},
                            [](std::span<const NodeShape> s, const PlanContext& c) {
                              Fragment f = generic(s, c);
                              f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};  // 1 us and 1 us a row
                              return f;
                            });
    i.exec.regional = regional;
    i.exec.outputs = [](const SizeContext& c) {
      return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(c.nodes[0]->params[0].u) * 16}};
    };
    add(w.r, std::move(i));
  }
  line(w.r, "t.rrec.mixed", {"rmix"});
  GraphBuilder b(*w.snapshot());
  const NodeRef use = b.add("t.rrec.use", {}, {{Input::of(b.add("t.fill", den1()))}, {Input::of(b.add("t.rrec.mixed", {Value::u32(64)}))}});
  b.picture(use);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(use)}}));
  const Graph g = built(b.build());
  for (const std::uint64_t band_bytes : {std::uint64_t(0), std::uint64_t(4096)}) {
    const ResolvedPreset pr = w.preset({{"band_bytes", band_bytes}, {"dispatch_ns", 17'000}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    const std::string print = p.plan->print();
    const std::size_t at = print.find(" t.rrec.mixed ");
    ASSERT_NE(at, std::string::npos) << print;
    EXPECT_NE(print.substr(at, print.find('\n', at) - at).find("writes Records"), std::string::npos) << print;
    PickChooser ch(1);
    FixedResolver res(w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res, &ch));
    ASSERT_TRUE(in.instance) << in.error;
    const Instance& I = *in.instance;
    const Unit& u = I.units.back();
    std::optional<std::uint32_t> mixed;
    for (std::uint32_t wk : u.works)
      if (p.plan->nodes[I.works[wk].node].shape.kind == "t.rrec.mixed") mixed = wk;
    ASSERT_TRUE(mixed);
    ASSERT_EQ(I.works[*mixed].implementation, "rmix.rows") << "the regional member is chosen";
    for (const PassCut& c : I.works[*mixed].cuts) EXPECT_NE(c.axis, PassCut::Axis::Rows) << "a table has no rows";
    for (const RunSite& x : u.runs)
      EXPECT_EQ(std::count(x.works.begin(), x.works.end(), *mixed), 0) << "band_bytes " << band_bytes << "\n" << I.print();
    std::size_t passes = 0;
    for (const PassSite& s : u.passes)
      if (s.kind == PassSite::Kind::Work && s.work == *mixed) {
        ++passes;
        EXPECT_LT(s.run, 0);
      }
    EXPECT_EQ(passes, 1u) << "the table is written once, whole\n" << I.print();
  }
}

// ---- The bound on one dispatch (Cost, Cut axis, dispatch_ns) -------------------------------------------------------

Params costed(std::uint32_t reach, std::uint32_t items = 0, std::uint32_t worst = 0) {
  return {Value::u32(reach), Value::u32(items), Value::u32(worst)};
}
Params items(std::uint32_t n) { return {Value::u32(n)}; }

/// The passes of a unit made from template `tmpl` of the work of `kind`, in pass order.
std::vector<const PassSite*> sites_of(const Unit& u, const std::string& kind, std::uint32_t tmpl = 0) {
  std::vector<const PassSite*> out;
  for (std::size_t p = 0; p < u.passes.size(); ++p)
    if (u.passes[p].kind == PassSite::Kind::Work && u.passes[p].tmpl == tmpl && u.labels.passes[p].rfind(kind + "#", 0) == 0)
      out.push_back(&u.passes[p]);
  return out;
}

/// What the lowering may make of a whole pass of t.rcost at 64 rows: 1 us + 1 us a row, items at 0.1 us.
constexpr std::uint64_t us(std::uint64_t n) { return n * 1'000'000; }  // picoseconds

TEST(DispatchBound, ARegionalNodeAloneIsCutIntoTheFewestRowChunksWithinTheBoundEvenAtBandBytes0) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    Runs w(cls);
    // 1 us + r us <= 17 us: 16 rows, so four chunks of 64 rows.
    const auto m = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0)}}), {{"band_bytes", 0}, {"dispatch_ns", 17'000}});
    ASSERT_TRUE(m->in.instance);
    const Unit& u = frame_unit(*m);
    ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
    EXPECT_EQ(u.runs[0].run, RunSite::kAlone) << "a run of one node";
    EXPECT_EQ(u.runs[0].band_rows, 16u);
    EXPECT_EQ(u.runs[0].bands, 4u);
    EXPECT_EQ(bands_of(u, "t.rcost"),
              (std::vector<std::array<std::uint32_t, 3>>{{0, 0, 16}, {1, 16, 16}, {2, 32, 16}, {3, 48, 16}}));
    for (const PassSite* s : sites_of(u, "t.rcost")) {
      EXPECT_TRUE(s->estimated);
      EXPECT_EQ(s->estimate_ps, us(17));
    }
    EXPECT_EQ(rows_hold(u), "");
    EXPECT_EQ(check_unit(u, w.cls), "");
    // Output-neutral against the whole lowering, and the check sees a chunk that is missing.
    const auto whole = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0)}}), {{"band_bytes", 0}, {"dispatch_ns", 25'000'000}});
    ASSERT_TRUE(whole->in.instance);
    EXPECT_TRUE(frame_unit(*whole).runs.empty());
    EXPECT_EQ(neutral(u, frame_unit(*whole)), "");
    Unit gap = u;
    for (PassSite& s : gap.passes)
      if (s.run >= 0 && s.band == 2) s.region.y += 1;
    EXPECT_NE(neutral(gap, frame_unit(*whole)), "");
    // Nor does it miss the last band, or every pass of one work's template and repetition.
    Unit no_last = u;
    std::erase_if(no_last.passes, [&](const PassSite& s) { return s.run >= 0 && s.band + 1 == u.runs[0].bands; });
    EXPECT_NE(neutral(no_last, frame_unit(*whole)), "") << "the last band removed";
    Unit no_work = u;
    std::erase_if(no_work.passes, [&](const PassSite& s) { return s.run >= 0 && s.work == u.runs[0].works[0]; });
    EXPECT_NE(neutral(no_work, frame_unit(*whole)), "") << "every pass of t.rcost's template removed";
    Runner run(*w.td);
    std::string e;
    handed().clear();
    const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
    ASSERT_FALSE(out.empty()) << e;
    EXPECT_EQ(all_completed(out), "");
    run.release();
  }
}

TEST(DispatchBound, AWholePassWithinTheBoundIsNotCutAndCarriesItsEstimate) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0, 30)}}), {{"band_bytes", 0}, {"dispatch_ns", 70'000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  EXPECT_TRUE(u.runs.empty()) << m->instance().print();
  const auto sites = sites_of(u, "t.rcost");
  ASSERT_EQ(sites.size(), 1u);
  EXPECT_EQ(sites[0]->estimate_ps, us(1) + us(64) + 30 * 100'000) << "1 us + 64 rows + 30 items";
  // No bound (vulkan_core's default): nothing is cut, and the estimate is still there for graph-check to compare.
  const auto none = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0, 30)}}), {{"band_bytes", 0}});
  ASSERT_TRUE(none->in.instance);
  EXPECT_TRUE(frame_unit(*none).runs.empty());
  ASSERT_EQ(sites_of(frame_unit(*none), "t.rcost").size(), 1u);
  EXPECT_EQ(sites_of(frame_unit(*none), "t.rcost")[0]->estimate_ps, us(1) + us(64) + 30 * 100'000);
  // A placeholder declaration of the stand-ins: 10 us and 0.5 ns a texel, the lowering's own count.
  const auto blur = make(w, chain(*w.snapshot(), {{"t.blur", radius(1)}}), {{"band_bytes", 0}});
  ASSERT_TRUE(blur->in.instance);
  ASSERT_EQ(sites_of(frame_unit(*blur), "t.blur").size(), 1u);
  EXPECT_EQ(sites_of(frame_unit(*blur), "t.blur")[0]->estimate_ps, us(10) + 64 * 64 * 500);
}

TEST(DispatchBound, ARunsBandHeightIsTheSmallerOfTheBytesRuleAndTheTimeRule) {
  Runs w;
  // Two stages of t.rgba16 at 64 wide: 1,024 bytes a row. band_bytes 8,192: 8 rows by bytes.
  const auto g = [&] { return chain(*w.snapshot(), {{"t.rcost", costed(0)}, {"t.rcost", costed(0)}}); };
  struct Case {
    std::uint64_t band_bytes, dispatch_ns;
    std::uint32_t rows;
  };
  for (const Case c : {Case{8192, 17'000, 8}, Case{8192, 5'000, 4}, Case{std::uint64_t(1) << 30, 17'000, 16},
                       Case{8192, 0, 8}}) {
    const auto m = make(w, g(), {{"band_bytes", c.band_bytes}, {"dispatch_ns", c.dispatch_ns}});
    ASSERT_TRUE(m->in.instance);
    const Unit& u = frame_unit(*m);
    ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
    EXPECT_NE(u.runs[0].run, RunSite::kAlone);
    EXPECT_EQ(u.runs[0].band_rows, c.rows) << "band_bytes " << c.band_bytes << " dispatch_ns " << c.dispatch_ns;
    EXPECT_EQ(rows_hold(u), "");
    if (c.dispatch_ns)
      for (const PassSite& s : u.passes)
        if (s.kind == PassSite::Kind::Work && s.run >= 0) EXPECT_LE(s.estimate_ps, c.dispatch_ns * 1000);
  }
}

TEST(DispatchBound, TheLastBandsFlushIsCutTooSoNoDispatchPassesTheBound) {
  Runs w;
  // Reaches 0 and 6: the second stage lags 6 rows, and the last band carries it 22 rows to the raster's end.
  const auto m = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0)}, {"t.rcost", costed(6)}}),
                      {{"band_bytes", std::uint64_t(1) << 30}, {"dispatch_ns", 17'000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u);
  EXPECT_EQ(u.runs[0].lags, (std::vector<std::uint32_t>{0, 6}));
  EXPECT_EQ(u.runs[0].band_rows, 16u);
  std::uint32_t covered = 0;
  for (const PassSite& s : u.passes) {
    if (s.kind != PassSite::Kind::Work || s.run < 0) continue;  // t.fill and t.encode: whole, within the bound
    EXPECT_LE(s.region.height, 16u) << m->instance().print();
    EXPECT_LE(s.estimate_ps, us(17));
    if (s.work == u.runs[0].works[1]) covered += s.region.height;
  }
  EXPECT_EQ(covered, 64u);
  EXPECT_EQ(rows_hold(u), "");
  EXPECT_EQ(check_unit(u, w.cls), "");
}

TEST(DispatchBound, ThePerRowFigureIsTheWorstRowWhereItIsCountedAndAMarginOtherwise) {
  Runs w;
  // 640 items over 64 rows. Counted, the worst row holds 12: 1 + r * (1 + 1.2) us <= 21 us takes 9 rows. Not counted, a
  // row is taken at 4 times the average of 10: 1 + r + 0.1 * min(640, 40 r) us <= 21 us takes 4 rows.
  const auto counted = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0, 640, 12)}}),
                            {{"band_bytes", 0}, {"dispatch_ns", 21'000}});
  const auto margin = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0, 640, 0)}}),
                           {{"band_bytes", 0}, {"dispatch_ns", 21'000}});
  ASSERT_TRUE(counted->in.instance && margin->in.instance);
  ASSERT_EQ(frame_unit(*counted).runs.size(), 1u);
  ASSERT_EQ(frame_unit(*margin).runs.size(), 1u);
  EXPECT_EQ(frame_unit(*counted).runs[0].band_rows, 9u);
  EXPECT_EQ(frame_unit(*margin).runs[0].band_rows, 4u);
  // The whole pass is estimated with every item once, whichever figure cuts it.
  const auto whole = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0, 640, 0)}}), {{"band_bytes", 0}});
  ASSERT_TRUE(whole->in.instance);
  EXPECT_EQ(sites_of(frame_unit(*whole), "t.rcost")[0]->estimate_ps, us(1) + us(64) + 640 * 100'000);
}

// ---- A cut whole Write is Write-first (C12's writer's ruling) ------------------------------------------------------

/// Beside t.list, for the cut-Write tests: t.list.bump, t.list whose record callback bumps a pool on its partials in
/// every later chunk of "items"; t.list.fixup, t.list with a "fixup" pass after the cut one that updates the partials
/// (a ReadWrite no cut made).
void register_cut_write_kinds(Registry& r) {
  const PortForms rgba{"t.rgba16", "", {}};
  const auto list_kind = [&](const std::string& id, bool fixup, std::function<void(RecordContext&)> record) {
    NodeKind k = reaching(id);
    k.params = {u32("items")};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl(id, id, "", rgba, [fixup](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("partials")};
      f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                  pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(10'000'000'000), {}};
      f.passes[0].cut = CutAxis{"items", 8, 1};
      f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      if (fixup) {
        f.passes.insert(f.passes.begin() + 1,
                        pass("fixup", gpu::PassKind::Compute, {use(SlotRef::own(0), gpu::Access::ReadWrite, kC)}));
        f.passes[1].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
        f.passes[0].cut = CutAxis{"items", 8, 2};
      }
      return f;
    });
    if (record) i.exec.record = std::move(record);
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.counts = {{"items", c.nodes[0]->params[0].u, std::nullopt}};
      z.slots = {4096};
      return z;
    };
    add(r, std::move(i));
    line(r, id, {id});
  };
  list_kind("t.list.bump", false, [](RecordContext& c) {
    if (auto* enc = c.open()) {
      if (c.tmpl.name == "items" && c.chunk.index > 0) enc->bump({.use = c.uses[1][0], .capacity = 16, .maxRequest = 1});
      enc->dispatch(c.pipelines[0], nullptr, 0, 1);
      enc->end();
    }
  });
  list_kind("t.list.fixup", true, nullptr);
}

/// The frame unit's slots whose label names `role`.
std::size_t slots_named(const Unit& u, const std::string& role) {
  std::size_t n = 0;
  for (const std::string& l : u.labels.slots) n += l.find(role) != std::string::npos;
  return n;
}

// A Write the time rule cuts into chunks (CutAxis) is recorded as a Write and then ReadWrites, so its slot looked like
// a possible bump header and was kept to itself. When every ReadWrite use of a slot is a later chunk of one cut Write
// whose chunks exactly cover its axis, the slot is Write-first and reuse shares it: two t.list nodes cut into four
// chunks each share one partials slot, on apple_tile and vulkan_core. A slot with any other ReadWrite (t.list.fixup's
// update after the cut) stays its own.
TEST(CutWrite, TheChunksOfOneCutWholeWriteAreWriteFirstAndTheirSlotIsReused) {
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    SCOPED_TRACE(gpu::className(cls));
    Runs w(cls, true, true, false);  // the graph's own reuse is measured
    register_cut_write_kinds(w.r);
    for (const char* kind : {"t.list.bump", "t.list.fixup"}) {
      const bool fixup = std::string(kind) == "t.list.fixup";
      std::uint64_t scratch[2] = {};
      for (const bool reuse : {false, true}) {
        auto m = make(w, chain(*w.snapshot(), {{kind, items(100)}, {kind, items(100)}}), {{"dispatch_ns", 330'000}});
        ASSERT_TRUE(m->in.instance);
        m->ctx.reuse_scratch = reuse;
        m->in = instantiate(m->ctx);
        ASSERT_TRUE(m->in.instance) << m->in.error;
        const Unit& u = frame_unit(*m);
        ASSERT_EQ(sites_of(u, kind, 0).size(), 8u) << "two nodes cut into four chunks each";
        scratch[reuse] = u.reservation.scratch;
        EXPECT_EQ(slots_named(u, ".partials"), reuse && !fixup ? 1u : 2u) << kind << " reuse " << reuse;
        // The shared slot is one a bump may not name (Unit::no_header); none is where nothing is shared.
        EXPECT_EQ(!u.no_header.empty(), reuse && !fixup) << kind << " reuse " << reuse;
      }
      std::printf("cut whole Write on %s, two %s cut into four chunks each: frame unit scratch %llu bytes with reuse off, "
                  "%llu with reuse on\n",
                  gpu::className(cls), kind, (unsigned long long)scratch[0], (unsigned long long)scratch[1]);
      if (fixup) EXPECT_EQ(scratch[1], scratch[0]);
      else EXPECT_EQ(scratch[0] - scratch[1], 4096u);
    }
  }
}

// The cut widened what a callback may do: the layer refuses a bump on a Write use, and a later chunk's use is a
// ReadWrite. So a unit holding a cut-Write slot that reuse shares records through the checking list, and a later
// chunk's bump on it is refused, typed Defect, naming the slot and the pass. Under the per-lifetime fill, each of the
// shared slot's two lifetimes begins with a fill before its first chunk's Write, and the instance records and
// completes with reuse on and off (the trace device runs no kernel; graph-check compares the bytes on a GPU).
TEST(CutWrite, ABumpOnASharedCutWriteSlotIsRefusedAndEachLifetimeIsFilled) {
  Runs w(DeviceClass::AppleTile);
  register_cut_write_kinds(w.r);
  auto m = make(w, chain(*w.snapshot(), {{"t.list.bump", items(100)}, {"t.list.bump", items(100)}}),
                {{"dispatch_ns", 330'000}});
  ASSERT_TRUE(m->in.instance);
  const std::uint32_t ui = std::uint32_t(m->instance().units.size() - 1);
  const Unit& u = frame_unit(*m);
  gpu::Admission adm = w.td->device().admit(w.td->device().frameBudget(), u.reservation);
  ASSERT_TRUE(adm.frame) << adm.what;
  std::string e;
  ASSERT_TRUE(prepare(m->instance(), ui, *adm.frame, m->ctx, &e)) << e;
  auto rec = w.td->device().record(adm.frame, u.graph, u.bindings, u.labels);
  std::optional<Refusal> refusal;
  EXPECT_FALSE(record(m->instance(), ui, *rec, w.td->device(), m->ctx, &e, &refusal));
  ASSERT_TRUE(refusal) << e;
  EXPECT_EQ(refusal->kind, Refusal::Kind::Defect);
  EXPECT_NE(e.find(".items<1>'"), std::string::npos) << e;
  EXPECT_NE(e.find(".partials"), std::string::npos) << e;
  EXPECT_NE(e.find("cut whole Write"), std::string::npos) << e;
  rec->drop();
  adm.frame->release();

  // t.list, which bumps nothing, under the fill.
  for (const bool reuse : {false, true}) {
    auto f = make(w, chain(*w.snapshot(), {{"t.list", items(100)}, {"t.list", items(100)}}), {{"dispatch_ns", 330'000}});
    ASSERT_TRUE(f->in.instance);
    f->ctx.reuse_scratch = reuse;
    f->ctx.lifetime_fill = 1;
    f->in = instantiate(f->ctx);
    ASSERT_TRUE(f->in.instance) << f->in.error;
    const Unit& v = frame_unit(*f);
    std::vector<std::uint32_t> filled;
    for (std::uint32_t q = 0; q < v.passes.size(); ++q)
      if (v.passes[q].kind == PassSite::Kind::LifetimeFill) {
        // The textures, which the fill reaches whatever their lifetimes, are filled beside it.
        if (v.graph.slots[v.graph.uses[v.graph.passes[q].firstUse].slot].kind == gpu::SlotKind::Texture) continue;
        filled.push_back(q);
        ASSERT_LT(q + 1, v.passes.size());
        EXPECT_NE(v.labels.passes[q + 1].find(".items<0>"), std::string::npos) << v.labels.passes[q + 1];
        EXPECT_NE(v.labels.passes[q].find(".partials"), std::string::npos) << v.labels.passes[q];
      }
    EXPECT_EQ(filled.size(), reuse ? 2u : 0u) << "reuse " << reuse;
    for (const std::uint32_t s : textures_to_fill(v)) EXPECT_TRUE(lifetime_fills(v).contains(s)) << v.labels.slots[s];
    EXPECT_EQ(check_unit(v, w.cls), "");
    Runner run(*w.td);
    const std::vector<UnitOutcome> out = run.run(f->instance(), f->ctx, &e);
    ASSERT_FALSE(out.empty()) << e;
    for (const UnitOutcome& o : out)
      for (const SegmentOutcome& so : o) EXPECT_TRUE(so.submitted && so.outcome == gpu::Outcome::Completed);
    run.release();
  }
}

/// Per list of `u`, its Timestamp passes.
std::vector<std::uint32_t> stamps_per_list(const Unit& u) {
  std::vector<std::uint32_t> out;
  for (const gpu::ListDecl& l : u.graph.lists) {
    std::uint32_t n = 0;
    for (std::uint32_t q = l.firstPass; q < l.firstPass + l.passCount; ++q) n += u.passes[q].kind == PassSite::Kind::Timestamp;
    out.push_back(n);
  }
  return out;
}

// Under time_each_dispatch and the per-lifetime fill together, a dispatch that begins a reused lifetime keeps a
// timestamp pair of its own: its fill goes right before its opening stamp, in whichever list that stamp sits, so the
// interval holds the dispatch alone (dispatch_times' rule: a stamp right before and right after each dispatch, in any
// list), and no stamp changes lists: every list holds the stamps it holds with no fill, so a list at Vulkan's 64
// queries a list (gpu.h, DeviceOptions::timestampsPerList) is never pushed past it.
//   - two t.list, at 1 and 4 lists a frame;
//   - t.list of 100 then 132 items at 2 lists: the second list starts at t.list#2's first chunk, whose opening stamp
//     ends the first list;
//   - fourteen t.list after five t.tint at 3 lists on vulkan_core: the second list holds 64 stamps and starts at
//     t.list#10.items<0>, which begins a reused lifetime.
TEST(CutWrite, UnderTimeEachDispatchALifetimesFillGoesBeforeItsDispatchsOpeningStamp) {
  struct Case {
    const char* name;
    DeviceClass cls;
    std::uint64_t lists;
    std::vector<std::pair<std::string, Params>> mids;
    const char* starts = nullptr;  // the dispatch the second list starts at, whose opening stamp ends the first
    std::uint32_t second_stamps = 0;
  };
  std::vector<Case> cases = {
      {"two t.list, 1 list", DeviceClass::AppleTile, 1, {{"t.list", items(100)}, {"t.list", items(100)}}},
      {"two t.list, 4 lists", DeviceClass::AppleTile, 4, {{"t.list", items(100)}, {"t.list", items(100)}}},
      {"100 then 132 items, 2 lists", DeviceClass::AppleTile, 2, {{"t.list", items(100)}, {"t.list", items(132)}},
       "t.list#2.items<0>"},
  };
  {
    Case cap{"a list of 64 stamps, 3 lists", DeviceClass::VulkanCore, 3, {}, "t.list#10.items<0>", 64};
    for (std::uint32_t k = 0; k < 5; ++k) cap.mids.push_back({"t.tint", tint(0.1f * float(k + 1))});
    for (std::uint32_t k = 0; k < 14; ++k) cap.mids.push_back({"t.list", items(k % 3 == 2 ? 97 : 161)});
    cases.push_back(std::move(cap));
  }
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    Runs w(c.cls);
    std::vector<std::uint32_t> without;
    for (const std::uint32_t fill : {0u, 1u}) {
      auto m = make(w, chain(*w.snapshot(), c.mids), {{"dispatch_ns", 330'000}, {"lists_per_frame", c.lists}});
      ASSERT_TRUE(m->in.instance);
      m->ctx.time_each_dispatch = true;
      m->ctx.lifetime_fill = fill;
      m->in = instantiate(m->ctx);
      ASSERT_TRUE(m->in.instance) << m->in.error;
      const Unit& u = frame_unit(*m);
      if (!fill) {
        without = stamps_per_list(u);
        if (c.starts) {
          ASSERT_EQ(u.graph.lists.size(), c.lists);
          const std::uint32_t f = u.graph.lists[1].firstPass;
          EXPECT_EQ(u.labels.passes[f].rfind(c.starts), u.labels.passes[f].size() - std::strlen(c.starts)) << u.labels.passes[f];
          EXPECT_EQ(u.passes[f - 1].kind, PassSite::Kind::Timestamp);
        }
        if (c.second_stamps) EXPECT_EQ(without[1], c.second_stamps);
        continue;
      }
      EXPECT_EQ(stamps_per_list(u), without) << "a stamp changed lists";
      const auto stamp = [&](std::size_t q) { return q < u.passes.size() && u.passes[q].kind == PassSite::Kind::Timestamp; };
      std::size_t fills = 0, textures = 0, dispatches = 0;
      bool open = false;  // inside a pair
      for (std::size_t q = 0; q < u.passes.size(); ++q) {
        open ^= stamp(q);
        if (u.passes[q].kind == PassSite::Kind::LifetimeFill) {
          EXPECT_FALSE(open) << u.labels.passes[q] << " inside a pair";
          std::size_t n = q + 1;
          while (n < u.passes.size() && u.passes[n].kind == PassSite::Kind::LifetimeFill) ++n;
          ASSERT_LT(n + 1, u.passes.size());
          ASSERT_TRUE(stamp(n)) << u.labels.passes[q] << " is followed by " << u.labels.passes[n];
          const std::uint32_t s = u.graph.uses[u.graph.passes[q].firstUse].slot;
          const gpu::PassDecl& d = u.graph.passes[n + 1];
          EXPECT_TRUE(std::any_of(u.graph.uses.begin() + d.firstUse, u.graph.uses.begin() + d.firstUse + d.useCount,
                                  [s](const gpu::UseDecl& x) { return x.slot == s && x.access == gpu::Access::Write; }))
              << u.labels.passes[q] << " is not before the slot's write, but before " << u.labels.passes[n + 1];
          // The partial counts, whose slot reuse shares; and every texture, whatever its lifetimes.
          if (u.graph.slots[s].kind == gpu::SlotKind::Texture) {
            ++textures;
          } else {
            ++fills;
            EXPECT_NE(u.labels.passes[n + 1].find(".items<0>"), std::string::npos) << u.labels.passes[n + 1];
          }
        }
        if (u.passes[q].kind == PassSite::Kind::Work && u.graph.passes[q].kind != gpu::PassKind::Copy &&
            u.graph.passes[q].kind != gpu::PassKind::Fill) {
          ++dispatches;
          EXPECT_TRUE(q > 0 && stamp(q - 1) && stamp(q + 1)) << u.labels.passes[q] << ": no timestamp pair of its own";
        }
      }
      EXPECT_GE(fills, 2u);
      EXPECT_GE(textures, textures_to_fill(u).size());
      EXPECT_GT(dispatches, 8u);
      if (c.starts) {
        // The fill before the dispatch the second list starts at sits at the end of the first list, before its stamp.
        const gpu::ListDecl& first = u.graph.lists[0];
        const std::uint32_t end = first.firstPass + first.passCount;
        EXPECT_EQ(u.passes[end - 2].kind, PassSite::Kind::LifetimeFill) << u.labels.passes[end - 2];
        EXPECT_EQ(u.passes[end - 1].kind, PassSite::Kind::Timestamp);
        EXPECT_NE(u.labels.passes[end].find(c.starts), std::string::npos) << u.labels.passes[end];
      }
      EXPECT_EQ(gpu::validate(u.graph, u.labels), "");
      EXPECT_EQ(check_unit(u, w.cls), "");
      Runner run(*w.td);
      std::string e;
      const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
      ASSERT_FALSE(out.empty()) << e;
      for (const UnitOutcome& o : out)
        for (const SegmentOutcome& so : o) EXPECT_TRUE(so.submitted && so.outcome == gpu::Outcome::Completed);
      run.release();
    }
  }
}

TEST(DispatchBound, APassOnAnAxisOfItsOwnIsCutAtMultiplesOfItsFinestChunkAndItsCombineIsHandedTheCount) {
  Runs w;
  // 100 items at 1 us + 10 us an item <= 330 us: 32 items a chunk (a multiple of 8), so four chunks.
  const auto m = make(w, chain(*w.snapshot(), {{"t.list", items(100)}}), {{"dispatch_ns", 330'000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  const auto chunks = sites_of(u, "t.list", 0);
  ASSERT_EQ(chunks.size(), 4u) << m->instance().print();
  const std::vector<std::array<std::uint64_t, 2>> want{{0, 32}, {32, 64}, {64, 96}, {96, 100}};
  for (std::size_t k = 0; k < chunks.size(); ++k) {
    EXPECT_EQ(chunks[k]->chunk.begin, want[k][0]);
    EXPECT_EQ(chunks[k]->chunk.end, want[k][1]);
    EXPECT_EQ(chunks[k]->chunk.index, k);
    EXPECT_EQ(chunks[k]->chunk.count, 4u);
    EXPECT_LE(chunks[k]->estimate_ps, us(330));
    // The first chunk writes its partials slot; every later one keeps what the earlier ones wrote.
    const std::size_t p = std::size_t(chunks[k] - u.passes.data());
    for (std::uint32_t x = 0; x < u.graph.passes[p].useCount; ++x) {
      const gpu::UseDecl& use = u.graph.uses[u.graph.passes[p].firstUse + x];
      if (u.labels.slots[use.slot].find("partials") != std::string::npos)
        EXPECT_EQ(use.access, k ? gpu::Access::ReadWrite : gpu::Access::Write) << k;
    }
  }
  const auto combine = sites_of(u, "t.list", 1);
  ASSERT_EQ(combine.size(), 1u);
  EXPECT_EQ(combine[0]->chunk, (Chunk{0, 100, 0, 4}));
  EXPECT_EQ(check_unit(u, w.cls), "");
  // What a record callback is handed.
  chunked().clear();
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  run.release();
  EXPECT_EQ(chunked()["items#2"], (Chunk{64, 96, 2, 4}));
  EXPECT_EQ(chunked()["combine#0"], (Chunk{0, 100, 0, 4}));
  // With no bound the pass is one chunk over its whole extent.
  const auto whole = make(w, chain(*w.snapshot(), {{"t.list", items(100)}}), {{"dispatch_ns", 0}});
  ASSERT_TRUE(whole->in.instance);
  ASSERT_EQ(sites_of(frame_unit(*whole), "t.list", 0).size(), 1u);
  EXPECT_EQ(sites_of(frame_unit(*whole), "t.list", 0)[0]->chunk, (Chunk{0, 100, 0, 1}));
  // Output-neutral against it; and the check sees the last chunk missing, or the combine's every pass.
  EXPECT_EQ(neutral(u, frame_unit(*whole)), "");
  const std::uint32_t list_work = chunks[0]->work;
  Unit no_last = u;
  std::erase_if(no_last.passes,
                [&](const PassSite& s) { return s.work == list_work && s.tmpl == 0 && s.chunk.index == 3; });
  EXPECT_NE(neutral(no_last, frame_unit(*whole)), "") << "the last chunk removed";
  Unit no_combine = u;
  std::erase_if(no_combine.passes, [&](const PassSite& s) { return s.work == list_work && s.tmpl == 1; });
  EXPECT_NE(neutral(no_combine, frame_unit(*whole)), "") << "the combine removed";
}

Params many(std::uint32_t items, std::uint32_t declared, std::uint32_t calls) {
  return {Value::u32(items), Value::u32(declared), Value::u32(calls)};
}

/// The passes of a unit made from template `tmpl` of the work of `kind`, its uses' accesses on the slots whose label
/// names `role`, in pass order.
std::vector<gpu::Access> accesses_of(const Unit& u, const std::string& kind, std::uint32_t tmpl, const std::string& role) {
  std::vector<gpu::Access> out;
  for (std::size_t p = 0; p < u.passes.size(); ++p) {
    if (u.passes[p].kind != PassSite::Kind::Work || u.passes[p].tmpl != tmpl || u.labels.passes[p].rfind(kind + "#", 0) != 0)
      continue;
    for (std::uint32_t x = 0; x < u.graph.passes[p].useCount; ++x) {
      const gpu::UseDecl& use = u.graph.uses[u.graph.passes[p].firstUse + x];
      if (u.labels.slots[use.slot].find(role) != std::string::npos) out.push_back(use.access);
    }
  }
  return out;
}

// ---- The running totals of a count (Count::prefix) -----------------------------------------------------------------

/// What t.uneven's items hold: 1 us of work each a unit of `work`, and `depth`, the longest of which each dispatch waits
/// for, 1 us a unit.
struct Uneven {
  std::vector<std::uint64_t> work, depth;
  std::uint32_t finest = 1;
  bool totals = true, deep = true;   // whether each count has its running totals
  bool swept = false;                // a Calibrated row: work to 150 and depth to 9 a chunk, 5 us a unit past them
  std::vector<Count::Upto> work_as = {}, depth_as = {};  // in place of the true ones

  std::uint64_t sum() const { return std::accumulate(work.begin(), work.end(), std::uint64_t(0)); }
  std::uint64_t deepest() const { return std::ranges::max(depth); }
  std::uint64_t work_in(std::uint64_t begin, std::uint64_t end) const {
    return std::accumulate(work.begin() + std::ptrdiff_t(begin), work.begin() + std::ptrdiff_t(end), std::uint64_t(0));
  }
  std::uint64_t depth_in(std::uint64_t begin, std::uint64_t end) const {
    return *std::max_element(depth.begin() + std::ptrdiff_t(begin), depth.begin() + std::ptrdiff_t(end));
  }
};
const Uneven*& uneven() {
  static const Uneven* u = nullptr;
  return u;
}
/// With an entry for each unit that holds any, or for every unit.
std::vector<Count::Upto> totals_of(const std::vector<std::uint64_t>& units, bool every = false) {
  std::vector<Count::Upto> out;
  std::uint64_t total = 0;
  for (std::size_t k = 0; k < units.size(); ++k)
    if (total += units[k]; units[k] || every) out.push_back({k + 1, total});
  return out;
}

/// t.uneven: `in`; one pass along uneven()'s items, in up to 3 dispatches a chunk, and a combine. 1 us a dispatch.
void register_uneven(Registry& r) {
  NodeKind k = reaching("t.uneven");
  k.params = {};
  k.reach = nullptr;
  r.add_kind(k);
  Implementation i = impl("t.uneven", "t.uneven", "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.slots = {bytes("partials")};
    f.passes = {pass("items", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                pass("combine", gpu::PassKind::Compute, {use(SlotRef::own(0), R, kC), use(SlotRef::output(), W, kC)})};
    const Cost::Fs a_us = Cost::Fs::fs(1'000'000'000), five = Cost::Fs::fs(5'000'000'000);
    Cost c{a_us, {}, {{"work", a_us}, {"depth", a_us}}};
    c.dispatches = 3;
    if (uneven()->swept) {
      c.provenance = Cost::Provenance::Calibrated;
      c.swept = {{"fixed", 3, 3}, {"work", 2, 150}, {"depth", 0, 9}};
      c.swept_run = Cost::RunRange{1, 100};
      c.provisional = Cost::Terms{five, {}, {{"depth", a_us}, {"work", five}}};  // in another order than the row's
    }
    f.passes[0].cost = c;
    f.passes[0].cut = CutAxis{"items", uneven()->finest, 1};
    f.passes[1].cost = Cost{a_us, {}, {}};
    return f;
  });
  i.exec.record = capture();
  i.exec.sizes = [](const SizeContext& c) {
    const Uneven& u = *uneven();
    Sizes z;
    z.counts = {{"items", u.work.size(), 1}, {"work", u.sum(), std::ranges::max(u.work)}, {"depth", u.deepest(), u.deepest(), true}};
    using All = std::vector<Count::Upto>;
    if (c.dispatch_bound_ps && u.totals) z.counts[1].prefix = std::make_shared<const All>(u.work_as.empty() ? totals_of(u.work) : u.work_as);
    if (c.dispatch_bound_ps && u.deep) z.counts[2].prefix = std::make_shared<const All>(u.depth_as.empty() ? totals_of(u.depth, true) : u.depth_as);
    return z;
  };
  add(r, std::move(i));
  line(r, "t.uneven", {"t.uneven"});
}

/// Items with little work, and with much a patch of them, or of an odd seed some apart.
Uneven patchy(std::uint32_t items, std::uint32_t seed, std::uint32_t finest = 1) {
  Uneven u;
  u.finest = finest;
  std::uint32_t x = seed * 2654435761u + 1;
  for (std::uint32_t k = 0; k < items; ++k) {
    x = x * 1664525u + 1013904223u;
    const bool dense = seed % 2 ? k % 37 == seed : k * 32 / items == seed;
    u.work.push_back((x >> 24) % (dense ? 40 : 3));
    u.depth.push_back((x >> 16) % (dense ? 12 : 2));
  }
  return u;
}

// The chunks cover the axis once, in order, at multiples of the finest. Each is charged exactly what it holds, is within
// the bound or as short as a chunk can be, and could be no longer. With no totals a pass is cut as if every unit were the
// worst one.
TEST(RunningTotals, EachChunkIsAsLongAsWhatItHoldsAllows) {
  std::size_t with = 0, without = 0, over = 0;
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    Runs w(cls);
    register_uneven(w.r);
    for (const std::uint32_t finest : {1u, 3u, 8u})
      for (const std::uint32_t items : {100u, 1000u, 1025u})
        for (std::uint32_t seed = 0; seed < 6; ++seed)
          for (const std::uint64_t bound : {30u, 400u}) {
            Uneven u = patchy(items, seed, finest);
            uneven() = &u;
            SCOPED_TRACE(std::to_string(items) + " items, finest " + std::to_string(finest) + ", seed " + std::to_string(seed) + ", bound " + std::to_string(bound));
            std::array<std::size_t, 3> chunks{};
            for (const std::size_t how : {0, 1, 2}) {  // no totals, the work's, both
              u.totals = how > 0, u.deep = how > 1;
              const auto m = make(w, chain(*w.snapshot(), {{"t.uneven", {}}}), {{"dispatch_ns", bound * 1000}});
              ASSERT_TRUE(m->in.instance) << m->in.error;
              const Unit& unit = frame_unit(*m);
              EXPECT_EQ(check_unit(unit, cls), "");
              const auto sites = sites_of(unit, "t.uneven", 0);
              const PassCut& cut = m->instance().works[sites.at(0)->work].cuts[0];
              EXPECT_EQ(cut.ends.empty(), !how || cut.most >= items);
              EXPECT_EQ(cut.chunks(), sites.size());
              EXPECT_EQ(sites_of(unit, "t.uneven", 1).at(0)->chunk, (Chunk{0, items, 0, std::uint32_t(sites.size())}));
              chunks[how] = sites.size();
              std::uint64_t next = 0, longest = 0, above = 0;
              for (std::uint32_t k = 0; k < sites.size(); ++k) {
                const Chunk& c = sites[k]->chunk;
                EXPECT_EQ(c, cut.chunk(k));
                EXPECT_EQ(c.index, k);
                EXPECT_EQ(c.count, sites.size());
                EXPECT_EQ(c.begin, next);
                EXPECT_EQ(c.begin % finest, 0u);
                ASSERT_GT(c.end, c.begin);
                next = c.end, longest = std::max(longest, c.end - c.begin);
                const std::uint64_t units = c.end - c.begin, one = cut.single(units, k), above_was = above;
                const std::uint64_t work = u.work_in(c.begin, c.end), deepest = how > 1 ? u.depth_in(c.begin, c.end) : u.deepest();
                above += one > us(bound);
                EXPECT_GE(one, us(1 + work + u.depth_in(c.begin, c.end))) << "a chunk that holds more than it is charged";
                EXPECT_EQ(sites[k]->estimate_ps, cut.at(units, k));
                if (above > above_was) EXPECT_LE(units, finest) << "over the bound, and no finest chunk";
                if (!how) continue;
                EXPECT_EQ(one, us(1 + work + deepest));
                EXPECT_EQ(sites[k]->estimate_ps, us(3 * (1 + deepest) + work));
                EXPECT_EQ(cut.charged(units, std::nullopt, k), (std::vector<std::uint64_t>{3, units, work, 3 * deepest}));
                EXPECT_EQ(cut.charged(units, 1, k), (std::vector<std::uint64_t>{1, units, work, deepest}));
                if (const std::uint64_t more = std::min<std::uint64_t>(items, c.end + finest); more > c.end)
                  EXPECT_GT(1 + u.work_in(c.begin, more) + (how > 1 ? u.depth_in(c.begin, more) : u.deepest()), bound) << "a longer one fits";
              }
              EXPECT_EQ(next, items);
              if (how) EXPECT_EQ(cut.most, longest);
              EXPECT_EQ(m->instance().over_bound_chunks, above);
              if (how) EXPECT_EQ(cut.over, above != 0);
              EXPECT_EQ(m->instance().reports.size(), cut.over ? 1u : 0u);
              for (const Count& n : m->instance().works[sites[0]->work].sizes.counts) EXPECT_FALSE(n.prefix) << n.name << ": kept past the cut";
              over += how && above;
            }
            EXPECT_LE(chunks[1], chunks[0]);
            EXPECT_LE(chunks[2], chunks[1]);
            without += chunks[0], with += chunks[2];
          }
  }
  EXPECT_LT(3 * with, without);
  EXPECT_GT(over, 0u) << "no case has a finest chunk over the bound beside longer ones";
}

// A chunk of a Calibrated row is held to the swept ranges by its own columns, not the worst that so many units may hold,
// and one outside them is priced by the provisional figure, whose counts are named in an order of their own.
TEST(RunningTotals, ACalibratedRowsRangesAreHeldAgainstEachChunksOwnColumns) {
  Runs w(DeviceClass::AppleTile);
  register_uneven(w.r);
  Uneven u;
  u.swept = true;
  for (std::uint32_t k = 0; k < 200; ++k) {
    const bool dense = k / 20 == 5;
    u.work.push_back(dense ? 7 : k >= 180 ? 0 : 1), u.depth.push_back(dense ? 11 : 1);
  }
  uneven() = &u;
  const auto m = make(w, chain(*w.snapshot(), {{"t.uneven", {}}}), {{"dispatch_ns", 160'000}});
  ASSERT_TRUE(m->in.instance) << m->in.error;
  const auto sites = sites_of(frame_unit(*m), "t.uneven", 0);
  std::size_t inside = 0, outside = 0;
  for (const PassSite* s : sites) {
    const std::uint64_t work = u.work_in(s->chunk.begin, s->chunk.end), deepest = u.depth_in(s->chunk.begin, s->chunk.end);
    if (deepest > 9) {
      ++outside;
      EXPECT_EQ(s->provenance, Cost::Provenance::Provisional);
      EXPECT_NE(s->cost_note.find("depth 11"), std::string::npos) << s->cost_note;
      EXPECT_EQ(s->estimate_ps, us(3 * (5 + deepest) + 5 * work));
      EXPECT_LE(5 + deepest + 5 * work, 160u);
    } else {
      ++inside;
      EXPECT_EQ(s->provenance, Cost::Provenance::Calibrated) << s->cost_note;
      EXPECT_EQ(s->estimate_ps, us(3 * (1 + deepest) + std::max<std::uint64_t>(work, 2)));
    }
  }
  EXPECT_GE(inside, 2u);
  EXPECT_GE(outside, 5u);
  // By the worst unit no chunk is inside: each may hold a depth of 11.
  u.totals = u.deep = false;
  const auto worst = make(w, chain(*w.snapshot(), {{"t.uneven", {}}}), {{"dispatch_ns", 160'000}});
  for (const PassSite* s : sites_of(frame_unit(*worst), "t.uneven", 0)) EXPECT_EQ(s->provenance, Cost::Provenance::Provisional);
  EXPECT_LT(2 * sites.size(), sites_of(frame_unit(*worst), "t.uneven", 0).size());
}

// The slot that several chunks write is one whole Write still, whatever their lengths.
TEST(RunningTotals, AChunkOfAnyLengthKeepsWhatTheOnesBeforeItWrote) {
  Runs w(DeviceClass::AppleTile);
  register_uneven(w.r);
  const Uneven u = patchy(300, 4);
  uneven() = &u;
  const auto m = make(w, chain(*w.snapshot(), {{"t.uneven", {}}}), {{"dispatch_ns", 100'000}});
  ASSERT_TRUE(m->in.instance) << m->in.error;
  const Unit& unit = frame_unit(*m);
  const auto sites = sites_of(unit, "t.uneven", 0);
  std::set<std::uint64_t> lengths;
  for (const PassSite* s : sites) lengths.insert(s->chunk.end - s->chunk.begin);
  EXPECT_GE(lengths.size(), 3u);
  const auto writes = accesses_of(unit, "t.uneven", 0, "partials");
  ASSERT_EQ(writes.size(), sites.size());
  for (std::size_t k = 0; k < writes.size(); ++k) EXPECT_EQ(writes[k], k ? gpu::Access::ReadWrite : gpu::Access::Write);
  chunked().clear();
  Runner run(*w.td);
  std::string e;
  const auto out = run.run(m->instance(), m->ctx, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  run.release();
  for (const PassSite* s : sites) EXPECT_EQ(chunked()["items#" + std::to_string(s->chunk.index)], s->chunk);
  EXPECT_EQ(chunked()["combine#0"], (Chunk{0, 300, 0, std::uint32_t(sites.size())}));
  const auto whole = make(w, chain(*w.snapshot(), {{"t.uneven", {}}}), {{"dispatch_ns", 25'000'000}});
  ASSERT_EQ(sites_of(frame_unit(*whole), "t.uneven", 0).size(), 1u);
  EXPECT_EQ(neutral(unit, frame_unit(*whole)), "");
}

TEST(RunningTotals, TotalsThatCannotBeTrueAreRefusedByName) {
  Runs w(DeviceClass::AppleTile);
  register_uneven(w.r);
  const Uneven good{{3, 0, 5, 2, 0}, {1, 0, 4, 2, 0}};
  Uneven u = good;
  uneven() = &u;
  const auto m = make(w, chain(*w.snapshot(), {{"t.uneven", {}}}), {{"dispatch_ns", 12'000}});
  ASSERT_TRUE(m->in.instance) << m->in.error;
  using All = std::vector<Count::Upto>;
  for (const auto& [work, depth, says] : std::vector<std::tuple<All, All, std::string>>{
           {{{1, 3}, {3, 8}, {3, 10}}, {}, "'work' has running totals (Count::prefix) that go back, from unit 3 to 3"},
           {{{1, 3}, {3, 2}, {4, 10}}, {}, "'work' has running totals (Count::prefix) that fall at unit 2"},
           {{{1, 3}, {4, 10}}, {}, "that rise by 7 at unit 3, more than its worst unit's 5"},
           {{{1, 3}, {3, 8}}, {}, "that end at 8, and not its 10"},
           {{{1, 3}, {3, 8}, {4, 10}, {6, 10}}, {}, "up to unit 6, past the 5 of its axis"},
           {{}, {{1, 1}, {3, 4}, {4, 6}}, "'depth' has running totals (Count::prefix) whose greatest unit holds 3, and not its 4"}}) {
    u.work_as = work, u.depth_as = depth;
    const Instantiated in = instantiate(m->ctx);
    EXPECT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal);
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::Defect);
    EXPECT_NE(in.error.find(says), std::string::npos) << in.error;
  }
  // The same where the bound leaves the pass whole.
  u = good;
  const auto whole = make(w, chain(*w.snapshot(), {{"t.uneven", {}}}), {{"dispatch_ns", 25'000'000}});
  ASSERT_TRUE(whole->in.instance) << whole->in.error;
  EXPECT_EQ(sites_of(frame_unit(*whole), "t.uneven", 0).size(), 1u);
  u.work_as = {{1, 3}, {3, 8}, {4, 10}, {6, 10}};
  const Instantiated past = instantiate(whole->ctx);
  EXPECT_FALSE(past.instance);
  EXPECT_NE(past.error.find("up to unit 6, past the 5 of its axis"), std::string::npos) << past.error;
}

/// Instantiates `g` under `tuning`, expecting no instance.
Instantiated refused(const World& w, const Graph& g, const std::vector<std::pair<std::string, std::uint64_t>>& tuning,
                     Answer answer = Answer::Keep) {
  const ResolvedPreset pr = w.preset(tuning);
  const Planned p = plan_of(g, pr, w.r);
  if (!p.plan) {
    ADD_FAILURE() << "the plan: " << p.error;
    return {};
  }
  FixedResolver res(w.td->device(), answer);
  return instantiate(w.context(g, p.canonical, *p.plan, pr, res));
}

/// What a refusal at an extent of 0 must name: L5.chunks, the kind, the pass, the slot or set, and the reason.
void named(const Instantiated& in, const std::vector<std::string>& wants) {
  ASSERT_FALSE(in.instance);
  ASSERT_TRUE(in.refusal) << in.error;
  EXPECT_EQ(in.refusal->kind, Refusal::Kind::Defect);
  for (const std::string& want : wants) EXPECT_NE(in.error.find(want), std::string::npos) << want << " in: " << in.error;
  EXPECT_NE(in.error.find("a pass lowers to no chunk only where every slot it writes is a slot of a complementary set"),
            std::string::npos)
      << in.error;
}

// A pass at an extent of 0 has no chunks only where a complementary set covers every slot it writes and another member
// has chunks; a cut with a combine is refused there by name, decided before anything is emitted: a combine at a count
// of 0 is not built. t.many and t.many.cal (a combine reading the partials), t.list.fixup (a fixup between), t.zc.alias
// (the combine reading component 0 of the output in place), t.zc.init (an initializer before), t.zc.inplace (the
// combine keeping the partials, a ReadWrite) and t.zc.order (its Write listed before its Read). With items, each lowers.
TEST(ZeroChunks, ACutWithACombineAtAnExtentOf0IsRefusedByName) {
  Runs w;
  register_cut_write_kinds(w.r);
  struct Case {
    std::string kind;
    Params none, some;
    std::string slot;
  };
  const std::string partials = "it writes own slot 0 'partials'";
  for (const Case& c : std::vector<Case>{{"t.many", many(0, 1, 1), many(100, 1, 1), partials},
                                         {"t.many.cal", many(0, 1, 1), many(100, 1, 1), partials},
                                         {"t.list.fixup", items(0), items(3), partials},
                                         {"t.zc.alias", items(0), items(3), "it writes its main output"},
                                         {"t.zc.init", items(0), items(3), "it writes own slot 0 'partials'"},
                                         {"t.zc.inplace", items(0), items(3), partials},
                                         {"t.zc.order", items(0), items(3), partials}}) {
    SCOPED_TRACE(c.kind);
    named(refused(w, chain(*w.snapshot(), {{c.kind, c.none}}), {{"dispatch_ns", 330'000}}),
          {"L5.chunks", c.kind, "'items'", "it has a combine", "'combine'", c.slot});
    const auto some = make(w, chain(*w.snapshot(), {{c.kind, c.some}}), {{"dispatch_ns", 330'000}});
    ASSERT_TRUE(some->in.instance);
    EXPECT_EQ(check_unit(frame_unit(*some), w.cls), "");
  }
}

// A slot a pass at an extent of 0 writes that no complementary set of it covers is refused by name, whatever else
// writes or reads it, and whether or not anything in the unit uses it: t.draw's canvas (its resolve reads it),
// t.zc.half's output (another pass writes its other half), t.zc.twice's partials (two passes cut on one axis, the
// first an initializer), t.idcut's ids under an ids root (nothing in the unit reads them), and the fused 2D overlay's
// shape (one cut, no combine, writing the picture and its ids). With units, each lowers.
TEST(ZeroChunks, ASlotNoComplementarySetCoversIsRefusedByNameAtAnExtentOf0) {
  Runs w;
  const auto with_ids = [&](const std::string& kind, std::uint32_t n) {
    GraphBuilder b(*w.snapshot());
    const NodeRef x = b.add(kind, {Value::u32(n)}, {{Input::of(b.add("t.fill", den1()))}});
    b.picture(x);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(x)}}));
    b.root(RootKind::Ids, x);
    return built(b.build());
  };
  struct Case {
    std::string kind, pass, slot;
    std::function<Graph(std::uint32_t)> graph;
  };
  const auto plain = [&](const std::string& kind) {
    return [&w, kind](std::uint32_t n) { return chain(*w.snapshot(), {{kind, items(n)}}); };
  };
  for (const Case& c : std::vector<Case>{
           {"t.draw", "draw", "own slot 0 'canvas'", plain("t.draw")},
           {"t.zc.half", "right", "its main output", plain("t.zc.half")},
           {"t.zc.twice", "init", "own slot 0 'partials'", plain("t.zc.twice")},
           {"t.idcut", "ids", "its ids output", [&](std::uint32_t n) { return with_ids("t.idcut", n); }},
           {"t.zc.fused", "resolve", "its main output", [&](std::uint32_t n) { return with_ids("t.zc.fused", n); }}}) {
    SCOPED_TRACE(c.kind);
    named(refused(w, c.graph(0), {{"dispatch_ns", 330'000}}),
          {"L5.chunks", c.kind, "'" + c.pass + "'", c.slot, "no complementary set covers", "it is unwritten"});
    const auto some = make(w, c.graph(3), {{"dispatch_ns", 330'000}});
    ASSERT_TRUE(some->in.instance);
    EXPECT_EQ(check_unit(frame_unit(*some), w.cls), "");
  }
}

// A pass at an extent of 0 that declares no write and is a member of no complementary set is refused by name too: no
// set authorizes it to have no chunks, though it would leave nothing unwritten (t.zc.readonly). With items it lowers.
TEST(ZeroChunks, AReadOnlyCutInNoComplementarySetIsRefusedByNameAtAnExtentOf0) {
  Runs w;
  named(refused(w, chain(*w.snapshot(), {{"t.zc.readonly", items(0)}}), {{"dispatch_ns", 330'000}}),
        {"L5.chunks", "t.zc.readonly", "'items'", "it declares no write and is a member of no complementary set"});
  const auto some = make(w, chain(*w.snapshot(), {{"t.zc.readonly", items(3)}}), {{"dispatch_ns", 330'000}});
  ASSERT_TRUE(some->in.instance);
  EXPECT_EQ(check_unit(frame_unit(*some), w.cls), "");
}

// A complementary set whose members all have no chunks this frame is refused by name: t.pair at 0 and 0, and
// t.pair.shared published from a unit of its own at 0 and 0 (nothing in its unit reads the product). With one member's
// units, each lowers, the published one in two units.
TEST(ZeroChunks, AComplementarySetWhoseMembersAllHaveNoChunksIsRefusedByName) {
  Runs w;
  for (const auto& [kind, answer] : {std::pair{std::string("t.pair"), Answer::Keep}, std::pair{std::string("t.pair.shared"), Answer::Publish}}) {
    SCOPED_TRACE(kind);
    named(refused(w, chain(*w.snapshot(), {{kind, {Value::u32(0), Value::u32(0)}}}), {{"dispatch_ns", 33'000}}, answer),
          {"L5.chunks", kind, "'a'", "every member of complementary set 0 has no chunks", "its main output"});
    const auto some = make(w, chain(*w.snapshot(), {{kind, {Value::u32(0), Value::u32(4)}}}), {{"dispatch_ns", 33'000}}, answer);
    ASSERT_TRUE(some->in.instance);
    EXPECT_EQ(some->instance().units.size(), answer == Answer::Publish ? 2u : 1u) << some->instance().print();
    for (const Unit& u : some->instance().units) EXPECT_EQ(check_unit(u, w.cls), "");
  }
}

// The member that has chunks must also be emitted: a set repeated per step, at 0 shutter steps (a composite spans the
// preset's), emits no member, so its member with chunks writes nothing and the one with none is refused by name
// (t.zc.steps at 0 and 1 units). At one step it lowers, the other member's chunk writing the scratch.
TEST(ZeroChunks, AMemberWithChunksButNoRepetitionAuthorizesNoEmptyMember) {
  Runs w;
  const auto graph = [&] {
    GraphBuilder b(*w.snapshot());
    const NodeRef x = b.add("t.zc.steps", {Value::u32(0), Value::u32(1)});
    b.picture(x);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(x)}}));
    return built(b.build());
  };
  const auto instantiate_at = [&](std::uint32_t steps) {
    const Graph g = graph();
    const ResolvedPreset pr = w.preset({{"dispatch_ns", 330'000}}, steps);
    const Planned p = plan_of(g, pr, w.r);
    EXPECT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    return p.plan ? instantiate(w.context(g, p.canonical, *p.plan, pr, res)) : Instantiated{};
  };
  named(instantiate_at(0), {"L5.chunks", "t.zc.steps", "'a'", "own slot 0 'scratch'", "repeat 0 times"});
  const Instantiated one = instantiate_at(1);
  ASSERT_TRUE(one.instance) << one.error;
  EXPECT_EQ(accesses_of(one.instance->units.back(), "t.zc.steps", 1, "scratch"), std::vector<gpu::Access>{gpu::Access::Write});
  EXPECT_EQ(check_unit(one.instance->units.back(), w.cls), "");
}

// Charged nothing: a member with no chunks emits no site, so no fixed term and no run is charged for it, and the
// instance prints it as 0 chunks. Under count_dispatches, a Calibrated member records with its other member's chunks.
TEST(ZeroChunks, AMemberWithNoChunksIsChargedNothingAndACalibratedRowRecordsUnderCountDispatches) {
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    SCOPED_TRACE(gpu::className(cls));
    Runs w(cls);
    for (const std::uint32_t a : {0u, 6u}) {
      SCOPED_TRACE("a " + std::to_string(a));
      auto m = make(w, chain(*w.snapshot(), {{"t.pair.cal", {Value::u32(a), Value::u32(6)}}}), {{"dispatch_ns", 33'000}});
      ASSERT_TRUE(m->in.instance);
      const Unit& u = frame_unit(*m);
      std::uint64_t charged = 0, sites = 0;
      for (const PassSite* s : sites_of(u, "t.pair.cal", 0)) charged += s->estimate_ps, ++sites;
      EXPECT_EQ(sites, a ? 2u : 0u);
      EXPECT_EQ(charged, a ? 2 * us(31) : 0u);
      EXPECT_EQ(m->instance().print().find("pass 'a': 0 chunks") != std::string::npos, a == 0) << m->instance().print();
      EXPECT_EQ(check_unit(u, w.cls), "");
      m->ctx.count_dispatches = true;
      Runner run(*w.td);
      std::string e;
      const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
      EXPECT_FALSE(out.empty()) << e;
      if (!out.empty()) EXPECT_EQ(all_completed(out), "");
      run.release();
    }
  }
}

// A complementary set (Fragment::complements): t.pair's passes "a" and "b", each cut on an axis of its own, declare
// Writes of the output that together write it whole. The first chunk emitted in the set is the Write and every later
// one keeps it (a ReadWrite), whichever member has chunks: with both, a's first; with a empty, b's first. The set is in
// the plan's print.
TEST(ZeroChunks, AComplementarySetsFirstEmittedChunkIsItsWrite) {
  Runs w;
  struct Case {
    std::uint32_t a, b;
    std::vector<gpu::Access> as, bs;
  };
  using gpu::Access;
  // 1 us + 10 us a unit within 33 us: 3 units a chunk.
  for (const Case& c : {Case{6, 4, {Access::Write, Access::ReadWrite}, {Access::ReadWrite, Access::ReadWrite}},
                        Case{0, 4, {}, {Access::Write, Access::ReadWrite}},
                        Case{4, 0, {Access::Write, Access::ReadWrite}, {}}}) {
    SCOPED_TRACE("a " + std::to_string(c.a) + " b " + std::to_string(c.b));
    const auto m = make(w, chain(*w.snapshot(), {{"t.pair", {Value::u32(c.a), Value::u32(c.b)}}}), {{"dispatch_ns", 33'000}});
    ASSERT_TRUE(m->in.instance);
    const Unit& u = frame_unit(*m);
    EXPECT_EQ(accesses_of(u, "t.pair", 0, "t.pair"), c.as) << m->instance().print();
    EXPECT_EQ(accesses_of(u, "t.pair", 1, "t.pair"), c.bs) << m->instance().print();
    EXPECT_EQ(check_unit(u, w.cls), "");
    EXPECT_NE(m->p.plan->print().find("complement 0 1 slots out disjoint"), std::string::npos) << m->p.plan->print();
  }
}

// The consumer the rule is for: a list of tiles split between two kinds of work, each cut on an axis of its own, that
// together write the picture and its ids whole (t.pairids, a complementary set over both, under an ids root). Each
// member empty in turn: the other's first chunk writes both, and the unit records. Both empty: refused by name.
TEST(ZeroChunks, AComplementaryPairOverThePictureAndItsIdsLowersWithEitherMemberEmpty) {
  Runs w;
  const auto graph = [&](std::uint32_t simple, std::uint32_t complex) {
    GraphBuilder b(*w.snapshot());
    const NodeRef x = b.add("t.pairids", {Value::u32(simple), Value::u32(complex)}, {{Input::of(b.add("t.fill", den1()))}});
    b.picture(x);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(x)}}));
    b.root(RootKind::Ids, x);
    return built(b.build());
  };
  using gpu::Access;
  for (const auto& [simple, complex] : {std::pair{0u, 4u}, std::pair{4u, 0u}, std::pair{4u, 4u}}) {
    SCOPED_TRACE("simple " + std::to_string(simple) + " complex " + std::to_string(complex));
    const auto m = make(w, graph(simple, complex), {{"dispatch_ns", 33'000}});
    ASSERT_TRUE(m->in.instance);
    const Unit& u = frame_unit(*m);
    // Each member's chunks on each of the two slots, its main output and its ids: the set's first chunk writes both.
    const std::vector<Access> first{Access::Write, Access::Write, Access::ReadWrite, Access::ReadWrite};
    const std::vector<Access> later{Access::ReadWrite, Access::ReadWrite, Access::ReadWrite, Access::ReadWrite};
    EXPECT_EQ(accesses_of(u, "t.pairids", 0, "t.pairids"), simple ? first : std::vector<Access>{}) << m->instance().print();
    EXPECT_EQ(accesses_of(u, "t.pairids", 1, "t.pairids"), complex ? (simple ? later : first) : std::vector<Access>{})
        << m->instance().print();
    EXPECT_EQ(check_unit(u, w.cls), "");
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
    ASSERT_FALSE(out.empty()) << e;
    EXPECT_EQ(all_completed(out), "");
    run.release();
  }
  named(refused(w, graph(0, 0), {{"dispatch_ns", 33'000}}),
        {"L5.chunks", "t.pairids", "'simple'", "every member of complementary set 0 has no chunks"});
}

// The chunk count does not wrap: an extent of 2^63 + 1 with no bound is one chunk over all of it, and its combine is
// handed a count of 1.
TEST(ZeroChunks, AnExtentNear2To64IsOneChunkNotNone) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.zc.huge", items(0)}}), {{"dispatch_ns", 0}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  const std::uint64_t extent = (std::uint64_t(1) << 63) + 1;
  const auto chunks = sites_of(u, "t.zc.huge", 0);
  ASSERT_EQ(chunks.size(), 1u) << m->instance().print();
  EXPECT_EQ(chunks[0]->chunk, (Chunk{0, extent, 0, 1}));
  const auto combine = sites_of(u, "t.zc.huge", 1);
  ASSERT_EQ(combine.size(), 1u);
  EXPECT_EQ(combine[0]->chunk, (Chunk{0, extent, 0, 1}));
}

// Nor does the last chunk's end: 10^19 + 1 items at 10^19 a chunk is two chunks, the second [10^19, 10^19 + 1).
TEST(ZeroChunks, TheLastChunksEndDoesNotWrap) {
  Runs w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.zc.wide", items(0)}}), {{"dispatch_ns", 10'000'000'000'000}});
  ASSERT_TRUE(m->in.instance);
  const std::uint64_t most = 10'000'000'000'000'000'000u;
  const auto chunks = sites_of(frame_unit(*m), "t.zc.wide", 0);
  ASSERT_EQ(chunks.size(), 2u) << m->instance().print();
  EXPECT_EQ(chunks[0]->chunk, (Chunk{0, most, 0, 2}));
  EXPECT_EQ(chunks[1]->chunk, (Chunk{most, most + 1, 1, 2}));
}

// A complementary set is checked when lowered (check_cost): two or more distinct members in range, each cut on an axis
// of its own on one repetition axis, none a combine, each declaring a Write of each of its slots, and a template in one
// set at most. Each malformed set is refused by name with its kind's.
TEST(ZeroChunks, AMalformedComplementarySetIsRefusedByName) {
  Runs w;
  const PortForms rgba{"t.rgba16", "", {}};
  struct Case {
    std::string id;
    std::function<void(Fragment&)> edit;
    std::string want;
  };
  const std::vector<Case> cases{
      {"t.set.good", [](Fragment&) {}, ""},
      {"t.set.one", [](Fragment& f) { f.complements[0].members = {0}; }, "two or more"},
      {"t.set.twice", [](Fragment& f) { f.complements[0].members = {0, 0}; }, "twice"},
      {"t.set.range", [](Fragment& f) { f.complements[0].members = {0, 5}; }, "no template"},
      {"t.set.noslot", [](Fragment& f) { f.complements[0].slots.clear(); }, "names no slot"},
      {"t.set.uncut", [](Fragment& f) { f.passes[1].cut.reset(); }, "not cut on an axis of its own"},
      {"t.set.repeat", [](Fragment& f) { f.passes[1].repeat = Axis::Band; }, "repeats on another axis"},
      {"t.set.combine", [](Fragment& f) { f.passes[0].cut->combine = 2; f.passes[2].cut.reset(); f.complements[0].members = {1, 2}; },
       "a combine"},
      {"t.set.readwrite", [](Fragment& f) { f.complements[0].members = {0, 2}; }, "declares no Write of"},
      {"t.set.two", [](Fragment& f) { f.passes[2].uses[1].access = W; f.complements.push_back({{1, 2}, {SlotRef::output()}, false}); },
       "two sets"},
      // A member reading a slot of its set, which it may have to initialize: the slot, or a component of it.
      {"t.set.reads", [](Fragment& f) { f.passes[1].uses.push_back(use(SlotRef::output(), R, kC)); }, "member 1 'b' reads out,"},
      {"t.set.readspart", [](Fragment& f) { f.passes[1].uses.push_back(use(SlotRef::output(Port::Main, 0), R, kC)); },
       "member 1 'b' reads out.0,"}};
  for (const Case& c : cases) {
    w.r.add_kind(reaching(c.id));
    Implementation i = impl(c.id, c.id, "", rgba, [edit = c.edit](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("a", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)}),
                  pass("b", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)}),
                  pass("c", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), R, kC), use(SlotRef::output(), gpu::Access::ReadWrite, kC)})};
      for (PassTemplate& p : f.passes) {
        p.cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
        p.cut = CutAxis{"n", 1, std::nullopt};
      }
      f.complements = {{{0, 1}, {SlotRef::output()}, false}};
      edit(f);
      return f;
    });
    i.exec.sizes = [](const SizeContext&) {
      Sizes z;
      z.counts = {{"n", 4, std::nullopt}};
      return z;
    };
    add(w.r, std::move(i));
    line(w.r, c.id, {c.id});
  }
  for (const Case& c : cases) {
    SCOPED_TRACE(c.id);
    const Planned p = plan_of(chain(*w.snapshot(), {{c.id, reach(0)}}), w.preset(), w.r);
    if (c.want.empty()) {
      EXPECT_TRUE(p.plan) << p.error;
      continue;
    }
    EXPECT_FALSE(p.plan);
    EXPECT_NE(p.error.find(c.id), std::string::npos) << p.error;
    EXPECT_NE(p.error.find(c.want), std::string::npos) << p.error;
  }
}

// A record call of several dispatches (Cost::dispatches) is one chunk whose worst single dispatch, fixed + unit x e, is
// held within dispatch_ns; its estimate, the total, is dispatches x fixed + unit x e. 100 items at 10 us an item under
// 322 us: 1 + 10 e <= 322 gives 32 items a chunk (four chunks) whether one dispatch or three is declared; declaring
// three, the first chunk totals 3 + 320 us.
TEST(DispatchBound, APassDeclaringSeveralDispatchesIsCutAgainstOneOfThem) {
  Runs w;
  const auto one = make(w, chain(*w.snapshot(), {{"t.many", many(100, 1, 1)}}), {{"dispatch_ns", 322'000}});
  const auto three = make(w, chain(*w.snapshot(), {{"t.many", many(100, 3, 3)}}), {{"dispatch_ns", 322'000}});
  ASSERT_TRUE(one->in.instance && three->in.instance);
  const auto ones = sites_of(frame_unit(*one), "t.many", 0), threes = sites_of(frame_unit(*three), "t.many", 0);
  ASSERT_EQ(ones.size(), 4u);
  EXPECT_EQ(ones[0]->estimate_ps, us(1) + 32 * us(10));
  ASSERT_EQ(threes.size(), 4u) << three->instance().print();
  EXPECT_EQ(threes[0]->chunk, (Chunk{0, 32, 0, 4}));
  EXPECT_EQ(threes[0]->estimate_ps, 3 * us(1) + 32 * us(10));
  EXPECT_EQ(threes[3]->estimate_ps, 3 * us(1) + 4 * us(10));
  // The combine declares one dispatch: estimated at its fixed term once.
  EXPECT_EQ(sites_of(frame_unit(*three), "t.many", 1)[0]->estimate_ps, us(1));
  // On apple_tile, one dispatch of its finest chunk is 1 us + 8 x 10 us = 81 us: within a bound of 81 us. Above one of
  // 80 us it is cut into 13 chunks of 8: the 12 whole ones are over-bound chunks, counted; the last, of 4 items
  // (41 us), is within the bound, and the print tells the two apart.
  Runs apple(DeviceClass::AppleTile);
  const Graph g = chain(*apple.snapshot(), {{"t.many", many(100, 3, 3)}});
  FixedResolver res(apple.td->device(), Answer::Keep);
  const ResolvedPreset at = apple.preset({{"dispatch_ns", 81'000}});
  const Planned p = plan_of(g, at, apple.r);
  ASSERT_TRUE(p.plan) << p.error;
  const Instantiated fits = instantiate(apple.context(g, p.canonical, *p.plan, at, res));
  ASSERT_TRUE(fits.instance) << fits.error;
  EXPECT_EQ(fits.instance->over_bound_chunks, 0u);
  const ResolvedPreset tight = apple.preset({{"dispatch_ns", 80'000}});
  const Planned q = plan_of(g, tight, apple.r);
  ASSERT_TRUE(q.plan) << q.error;
  const Instantiated over = instantiate(apple.context(g, q.canonical, *q.plan, tight, res));
  ASSERT_TRUE(over.instance) << over.error;
  const auto chunks = sites_of(over.instance->units.back(), "t.many", 0);
  ASSERT_EQ(chunks.size(), 13u) << over.instance->print();
  EXPECT_EQ(chunks[0]->chunk, (Chunk{0, 8, 0, 13}));
  EXPECT_EQ(chunks[12]->chunk, (Chunk{96, 100, 12, 13}));
  EXPECT_EQ(over.instance->over_bound_chunks, 12u);
  const std::string print = over.instance->print();
  EXPECT_NE(print.find(" over-bound pass{8 units, one dispatch 81000000 ps > 80000000 ps: chunk over}"), std::string::npos)
      << print;
  EXPECT_NE(print.find(" over-bound pass{4 units, one dispatch 41000000 ps <= 80000000 ps: chunk within}"),
            std::string::npos)
      << print;
  ASSERT_EQ(over.instance->reports.size(), 1u);
  EXPECT_NE(over.instance->reports[0].find("estimated at 81000 ns, above dispatch_ns 80000"), std::string::npos)
      << over.instance->reports[0];
}

Params depth(std::uint32_t fixed_us, std::uint32_t declared, std::uint32_t units, bool flagged, std::uint32_t twice = 0) {
  return {Value::u32(fixed_us), Value::u32(declared), Value::u32(units), Value::u32(flagged ? 1 : 0), Value::u32(twice)};
}

/// t.depth instantiated on apple_tile under `bound_ns`: the instance, or the refusal.
Instantiated depth_at(Runs& apple, const Params& p, std::uint64_t bound_ns) {
  const Graph g = chain(*apple.snapshot(), {{"t.depth", p}});
  const ResolvedPreset pr = apple.preset({{"dispatch_ns", bound_ns}});
  const Planned pl = plan_of(g, pr, apple.r);
  EXPECT_TRUE(pl.plan) << pl.error;
  if (!pl.plan) return {};
  FixedResolver res(apple.td->device(), Answer::Keep);
  return instantiate(apple.context(g, pl.canonical, *pl.plan, pr, res));
}

// The dispatch bound holds the worst single dispatch of a chunk's record call to dispatch_ns: one fixed term with the
// chunk's unit and count terms. Totals (the site's estimate, which the list rule and a submission's size read) keep the
// fixed term once a declared dispatch. Three dispatches of 3 ms are accepted at 8 ms on apple_tile and total 9 ms.
TEST(DispatchBound, TheBoundHoldsOneDispatchAndTotalsCountEveryOne) {
  Runs apple(DeviceClass::AppleTile);
  const Instantiated three = depth_at(apple, depth(3'000, 3, 0, false), 8'000'000);
  ASSERT_TRUE(three.instance) << three.error;
  const auto sites = sites_of(three.instance->units.back(), "t.depth", 0);
  ASSERT_EQ(sites.size(), 1u);
  EXPECT_EQ(sites[0]->estimate_ps, 3 * us(3'000)) << "the total counts each declared dispatch's fixed term";
}

// One dispatch of 9 ms at 8 ms on apple_tile, however many are declared, is one over-bound chunk, counted, printed and
// reported by name with its single-dispatch figure; one of 26 ms, above apple_tile's hard ceiling of 25 ms, is refused
// as DispatchBound, naming 26 ms, the ceiling and the remedy.
TEST(DispatchBound, ASingleDispatchOverTheBoundIsOneOverBoundChunkAndAboveTheHardCeilingIsRefused) {
  Runs apple(DeviceClass::AppleTile);
  const Instantiated over = depth_at(apple, depth(9'000, 3, 0, false), 8'000'000);
  ASSERT_TRUE(over.instance) << over.error;
  ASSERT_EQ(sites_of(over.instance->units.back(), "t.depth", 0).size(), 1u);
  EXPECT_EQ(over.instance->over_bound_chunks, 1u);
  const std::string print = over.instance->print();
  EXPECT_NE(print.find(" over-bound pass{1 units, one dispatch 9000000000 ps > 8000000000 ps: chunk over}"),
            std::string::npos)
      << print;
  EXPECT_NE(print.find("over-bound chunks 1\n"), std::string::npos) << print;
  ASSERT_EQ(over.instance->reports.size(), 1u);
  EXPECT_EQ(over.instance->reports[0].rfind("over-bound chunk: kind 't.depth', node ", 0), 0u) << over.instance->reports[0];
  EXPECT_NE(over.instance->reports[0].find(", implementation 't.depth', pass 0 'main': 1 units a chunk, estimated at "
                                           "9000000 ns, above dispatch_ns 8000000"),
            std::string::npos)
      << over.instance->reports[0];
  const Instantiated ceiling = depth_at(apple, depth(25'000, 3, 0, false), 8'000'000);
  ASSERT_TRUE(ceiling.instance) << "at the ceiling, not above it: " << ceiling.error;
  const Instantiated refused = depth_at(apple, depth(26'000, 3, 0, false), 8'000'000);
  ASSERT_FALSE(refused.instance);
  ASSERT_TRUE(refused.refusal);
  EXPECT_EQ(refused.refusal->kind, Refusal::Kind::DispatchBound);
  EXPECT_EQ(refused.refusal->estimate_ps, us(26'000)) << "the single-dispatch figure";
  EXPECT_EQ(refused.refusal->bound_ps, us(25'000)) << "the hard ceiling it is above";
  for (const char* want : {"t.depth", "'main'", "estimated at 26000000 ns", "hard ceiling of 25000000 ns", "finer cut axis"})
    EXPECT_NE(refused.error.find(want), std::string::npos) << want << ": " << refused.error;
}

// A price that covers twice the time is held to 150 ms on apple_tile and any other to 25, by the graph and by a fit check
// alike; one term without the claim takes it from the whole price, and a price worked out from a claimed one has none.
TEST(DispatchBound, OnlyAPriceWhoseEveryTermCoversTwiceTheTimeHasTheLongerCeiling) {
  Runs apple(DeviceClass::AppleTile);
  const auto at = [&](std::uint32_t fixed_us, std::uint32_t twice) { return depth_at(apple, depth(fixed_us, 1, 1'000, false, twice), 8'000'000); };
  const Instantiated plain = at(24'999, 0), claimed = at(149'999, 3);
  ASSERT_TRUE(plain.instance) << plain.error;
  ASSERT_TRUE(claimed.instance) << "at the longer ceiling, not above it: " << claimed.error;
  EXPECT_EQ(claimed.instance->over_bound_chunks, 1u) << "the bound that passes are cut by is the same";
  for (const std::uint32_t twice : {0u, 1u, 2u, 3u}) {
    const Instantiated in = at(twice == 3 ? 150'000 : 25'000, twice);
    ASSERT_TRUE(in.refusal) << twice << ": " << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound);
    EXPECT_EQ(in.refusal->bound_ps, twice == 3 ? us(150'000) : us(25'000)) << twice;
    EXPECT_NE(in.error.find(twice == 3 ? "of a price that covers twice the time" : "doesn't claim to cover twice the time"), std::string::npos) << in.error;
  }

  using Fs = Cost::Fs;
  const auto cost = [](Fs fixed, Fs unit, Fs count) { return Cost{fixed, unit, {{"n", count}}}; };
  const Fs yes = Fs::covering_twice(30'000'000'000'000), no = Fs::fs(30'000'000'000'000);  // 30 ms
  EXPECT_TRUE(cost(yes, {}, yes).covers_twice()) << "a term that charges nothing asks nothing";
  EXPECT_FALSE(cost({}, {}, {}).covers_twice());
  EXPECT_FALSE(cost(yes, Fs::fs(yes.value() + 1), yes).covers_twice());
  Cost outside = cost(yes, yes, yes);
  outside.provisional = Cost::Terms{no, yes, {{"n", yes}}};
  EXPECT_FALSE(outside.covers_twice()) << "what it charges outside of the swept ranges counts too";

  Fragment f;
  f.passes = {pass("first", gpu::PassKind::Compute, {}), pass("second", gpu::PassKind::Compute, {})};
  for (const auto& [a, b, misfit] : {std::tuple{yes, yes, ~0u}, std::tuple{yes, no, 1u}, std::tuple{no, yes, 0u}}) {
    f.passes[0].cost = Cost{a, {}, {}}, f.passes[1].cost = Cost{b, {}, {}};
    const FitContext c{.nodes = {}, .fragment = f, .width = 64, .height = 64, .hard_ceiling_ps = us(25'000), .twice_ceiling_ps = us(150'000)};
    EXPECT_EQ(c.within(std::span<const Count>{}), misfit == ~0u) << misfit;
    EXPECT_EQ(c.misfit.pass, misfit) << "each pass by its own price";
  }

  // The plan says so, and only where it is so: no other plan's text or hash moves.
  for (const std::uint32_t twice : {0u, 1u, 3u}) {
    const Planned p = plan_of(chain(*apple.snapshot(), {{"t.depth", depth(9'000, 1, 1'000, false, twice)}}), apple.preset(), apple.r);
    ASSERT_TRUE(p.plan) << p.error;
    EXPECT_EQ(p.plan->print().find("covering twice the time") != std::string::npos, twice == 3) << p.plan->print();
  }
}

// Count::per_dispatch: with three declared dispatches, a flagged count is charged three times in the total and once
// in the bound test; an unflagged count once in both. Fixed 1 ms a dispatch, 2 ms of depth (2,000,000 units at 1 ns).
TEST(DispatchBound, APerDispatchCountIsChargedOnceInTheBoundAndPerDispatchInTotals) {
  Runs apple(DeviceClass::AppleTile);
  for (const bool flagged : {false, true}) {
    SCOPED_TRACE(flagged ? "flagged" : "unflagged");
    const Instantiated in = depth_at(apple, depth(1'000, 3, 2'000'000, flagged), 8'000'000);
    ASSERT_TRUE(in.instance) << in.error;
    const auto sites = sites_of(in.instance->units.back(), "t.depth", 0);
    ASSERT_EQ(sites.size(), 1u);
    EXPECT_EQ(sites[0]->estimate_ps, 3 * us(1'000) + (flagged ? 3 : 1) * us(2'000));
    // Above 2.5 ms: one over-bound chunk, its single dispatch one fixed term and one depth.
    const Instantiated over = depth_at(apple, depth(1'000, 3, 2'000'000, flagged), 2'500'000);
    ASSERT_TRUE(over.instance) << over.error;
    EXPECT_EQ(over.instance->over_bound_chunks, 1u);
    ASSERT_EQ(over.instance->reports.size(), 1u);
    EXPECT_NE(over.instance->reports[0].find("estimated at 3000000 ns, above dispatch_ns 2500000"), std::string::npos)
        << over.instance->reports[0];
  }
}

// The declaration is in the plan's print only where it is not 1, so a plan of default declarations prints as before.
TEST(DispatchBound, ThePlanPrintsADispatchCountOnlyWhereItIsNotOne) {
  Runs w;
  const Planned one = plan_of(chain(*w.snapshot(), {{"t.many", many(100, 1, 1)}}), w.preset(), w.r);
  const Planned three = plan_of(chain(*w.snapshot(), {{"t.many", many(100, 3, 3)}}), w.preset(), w.r);
  ASSERT_TRUE(one.plan && three.plan);
  EXPECT_EQ(one.plan->print().find("dispatches"), std::string::npos) << one.plan->print();
  EXPECT_NE(three.plan->print().find("cost fs 1000000000+10000000000/unit x3 dispatches"), std::string::npos) << three.plan->print();
  // A declaration of no dispatch is refused by name.
  const Planned none = plan_of(chain(*w.snapshot(), {{"t.many", many(100, 0, 0)}}), w.preset(), w.r);
  EXPECT_FALSE(none.plan);
  EXPECT_NE(none.error.find("declares 0 dispatches"), std::string::npos) << none.error;
}

// The over-count check (InstanceContext::count_dispatches, test-only): a record call that makes more dispatches than
// its Cost declares fails the recording by name; as many as declared, or fewer, records. Without the check (production)
// nothing is counted.
TEST(DispatchBound, ARecordCallMakingMoreDispatchesThanDeclaredIsRefusedWhenCounted) {
  Runs w;
  for (const auto& [calls, counted, refused] :
       {std::tuple{3u, true, false}, std::tuple{2u, true, false}, std::tuple{4u, true, true}, std::tuple{4u, false, false}}) {
    auto m = make(w, chain(*w.snapshot(), {{"t.many", many(100, 3, calls)}}), {{"dispatch_ns", 322'000}});
    ASSERT_TRUE(m->in.instance);
    m->ctx.count_dispatches = counted;
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
    const std::string where = "calls " + std::to_string(calls) + (counted ? ", counted" : ", not counted");
    if (refused) {
      EXPECT_TRUE(out.empty()) << where;
      EXPECT_NE(e.find("t.many#"), std::string::npos) << where << ": " << e;
      EXPECT_NE(e.find("made 4 dispatches, and its Cost declares at most 3"), std::string::npos) << where << ": " << e;
    } else {
      EXPECT_FALSE(out.empty()) << where << ": " << e;
      if (!out.empty()) EXPECT_EQ(all_completed(out), "") << where;
    }
    run.release();
  }
}

// A compute pass above the bound at its finest cut lowers on every class, apple_tile included, cut as finely as it can
// be: each chunk over the bound an over-bound chunk (each of t.rcost's 64 rows; 12 of t.list's 13 chunks of 8 items, its
// last chunk, of 4, within the bound), counted, marked in the print and reported by name. Above apple_tile's hard ceiling it is refused there, by name; vulkan_core has none.
TEST(DispatchBound, AComputePassAboveTheBoundAtItsFinestCutIsOverBoundAndCountedOnEveryClass) {
  // One row of t.rcost whose worst row holds 1,000 items is 1 + 1 + 100 us; the finest chunk of t.list is 1 + 80 us. The
  // bound, 50 us, is above the placeholder estimates of t.fill and t.encode at 64 by 64 (12 us).
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    Runs w(cls);
    for (const auto& [kind, params, chunks, over] : std::vector<std::tuple<std::string, Params, std::uint32_t, std::uint32_t>>{
             {"t.rcost", costed(0, 64'000, 1'000), 64, 64}, {"t.list", items(100), 13, 12}}) {
      const std::string where = std::string(gpu::className(cls)) + " " + kind;
      const auto m = make(w, chain(*w.snapshot(), {{kind, params}}), {{"dispatch_ns", 50'000}});
      ASSERT_TRUE(m->in.instance) << where << ": " << m->in.error;
      const Unit& u = frame_unit(*m);
      EXPECT_EQ(sites_of(u, kind, 0).size(), chunks) << where << "\n" << m->instance().print();
      EXPECT_EQ(m->instance().over_bound_chunks, over) << where;
      EXPECT_NE(m->instance().print().find("over-bound chunks " + std::to_string(over) + "\n"), std::string::npos)
          << where;
      ASSERT_EQ(m->instance().reports.size(), 1u) << where;
      EXPECT_EQ(m->instance().reports[0].rfind("over-bound chunk: kind '" + kind + "'", 0), 0u) << m->instance().reports[0];
      EXPECT_NE(m->instance().reports[0].find("'" + std::string(kind == "t.list" ? "items" : "main") + "'"),
                std::string::npos) << m->instance().reports[0];
      EXPECT_EQ(check_unit(u, w.cls), "") << where;
    }
    // One row whose worst holds 300,000 items, 1 + 1 + 30,000 us: above apple_tile's hard ceiling of 25 ms.
    const Graph g = chain(*w.snapshot(), {{"t.rcost", costed(0, 19'200'000, 300'000)}});
    const ResolvedPreset pr = w.preset({{"dispatch_ns", 50'000}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    if (cls == DeviceClass::VulkanCore) {
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(in.instance->over_bound_chunks, 64u);
      continue;
    }
    ASSERT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound);
    for (const char* want : {"t.rcost", "'main'", "estimated at 30002000 ns", "apple_tile's hard ceiling of 25000000 ns",
                             "finer cut axis"})
      EXPECT_NE(in.error.find(want), std::string::npos) << want << ": " << in.error;
  }
}

// The price an executable's fit check asks for (exec.h, finest_dispatches) is the figure the lowering cuts by: what one
// chunk of the finest size is charged, from the fragment and the counts alone.
TEST(FinestDispatches, PricesEachPassAtItsFinestChunkAsTheCutDoes) {
  Runs w;
  using Prices = std::vector<FinestDispatch>;
  struct Case {
    std::string kind;
    Params params;
    Prices want;
  };
  const std::vector<Case> cases{
      // A row of a regional work: with the worst row counted, else the average with the margin (640 x 4 / 64 rows).
      {"t.rcost", costed(0, 640, 12), {{1, us(2) + 12 * 100'000, true, true}}},
      {"t.rcost", costed(0, 640), {{1, us(2) + 40 * 100'000, true, true}}},
      // Along its own axis: 8 items, or all there are of fewer; its combine has no axis.
      {"t.list", items(100), {{8, us(81), true, true}, {1, us(1), true, true}}},
      {"t.list", items(5), {{5, us(51), true, true}, {1, us(1), true, true}}},
      // Several dispatches a chunk: one of them.
      {"t.many", {Value::u32(100), Value::u32(3), Value::u32(3)}, {{8, us(81), true, true}, {1, us(1), true, true}}},
      // A render pass, priced and without an estimate.
      {"t.draw", items(4), {{1, us(101), true, false}, {1, us(1), true, true}}},
      {"t.draw.bare", items(4), {{1, 0, false, false}, {1, us(1), true, true}}},
  };
  for (const Case& c : cases) {
    // A bound every pass is above, so each is cut at its finest chunk and the works hold what the cut used.
    const auto m = make(w, chain(*w.snapshot(), {{c.kind, c.params}}), {{"dispatch_ns", 1}});
    ASSERT_TRUE(m->in.instance) << c.kind;
    std::size_t seen = 0;
    for (const Work& x : m->instance().works) {
      if (x.implementation != c.kind) continue;
      ++seen;
      const FinestDispatches got = finest_dispatches(*x.fragment, x.sizes.counts, x.width, x.height, x.exec->regional);
      EXPECT_EQ(got.error, "") << c.kind;
      ASSERT_EQ(got.passes.size(), c.want.size()) << c.kind;
      for (std::size_t t = 0; t < c.want.size(); ++t) {
        const FinestDispatch& g = got.passes[t];
        EXPECT_EQ(g, c.want[t]) << c.kind << ", pass " << t << ": " << g.units << " units, " << g.ps << " ps";
        if (g.units && g.estimated) {
          EXPECT_TRUE(x.cuts[t].over) << c.kind;
          EXPECT_EQ(x.cuts[t].most, g.units) << c.kind;
          EXPECT_EQ(x.cuts[t].single(g.units), g.ps) << c.kind;
        }
      }
      // A count left out, and one under the lowering's own name, are named: neither is a pass that fits.
      std::vector<Count> none = x.sizes.counts;
      none.erase(none.begin());
      if (c.kind != "t.draw.bare") {
        const FinestDispatches missing = finest_dispatches(*x.fragment, none, x.width, x.height, x.exec->regional);
        EXPECT_NE(missing.error.find("'" + x.sizes.counts[0].name + "'"), std::string::npos) << c.kind << missing.error;
        EXPECT_TRUE(missing.passes.empty());
      }
      none = x.sizes.counts;
      none.push_back({std::string(kTexels), 1, std::nullopt});
      EXPECT_NE(finest_dispatches(*x.fragment, none, x.width, x.height, x.exec->regional).error, "") << c.kind;
    }
    EXPECT_EQ(seen, 1u) << c.kind;
  }
  // A row quantum is the finest chunk of a work cut by rows; the same fragment cut whole is one unit. The lowering's own
  // count is the raster's texels. A Copy and a Fill hold no dispatch.
  Fragment f;
  f.row_quantum = 4;
  f.passes = {pass("rows", gpu::PassKind::Compute, {}), pass("copy", gpu::PassKind::Copy, {}), pass("fill", gpu::PassKind::Fill, {})};
  f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000), Cost::Fs::fs(2'000'000), {{std::string(kTexels), Cost::Fs::fs(1'000)}}};
  EXPECT_EQ(finest_dispatches(f, {}, 100, 60, true).passes, (Prices{{4, 1'000 + 4 * 2'000 + 4 * 100, true, true}, {}, {}}));
  EXPECT_EQ(finest_dispatches(f, {}, 100, 60, false).passes, (Prices{{1, 1'000 + 100 * 60, true, true}, {}, {}}));
  EXPECT_EQ(finest_dispatches(f, {}, 100, 3, true).passes[0].units, 3u);
  // A provisional figure of other counts than its estimate's is an error, not a price.
  for (const std::vector<Cost::CountPrice>& own : {std::vector<Cost::CountPrice>{{"other", Cost::Fs::fs(1)}}, {}, {{std::string(kTexels), Cost::Fs::fs(1)}, {"other", Cost::Fs::fs(1)}}}) {
    Fragment odd = f;
    odd.passes[0].cost->provisional = Cost::Terms{Cost::Fs::fs(1), Cost::Fs::fs(1), own};
    EXPECT_NE(finest_dispatches(odd, {}, 100, 60, true).error.find("provisional figure"), std::string::npos);
  }
  // An extent of 0 on an axis of its own dispatches nothing, so costs nothing.
  f.passes[0].cut = CutAxis{"n", 8, std::nullopt};
  EXPECT_EQ(finest_dispatches(f, std::vector<Count>{{"n", 0, std::nullopt}}, 100, 60, false).passes[0], (FinestDispatch{0, 0, true, true}));
}

// The stall at 5440 by 3084: a pass with no cut axis whose one dispatch is about 15 ms (0.9 ns a texel), above a
// dispatch_ns of 10 ms on apple_tile and below its hard ceiling, lowers as one over-bound chunk; the placeholder
// estimates of t.fill and t.encode there (about 8.4 ms) are within the bound.
TEST(DispatchBound, AWholePassOfAbout15MsAt5440By3084LowersAsOneOverBoundChunk) {
  Runs apple(DeviceClass::AppleTile);
  apple.width = 5440;
  apple.height = 3084;
  const Graph g = chain(*apple.snapshot(), {{"t.whole", {}}});
  const ResolvedPreset pr = apple.preset({{"dispatch_ns", 10'000'000}});
  const Planned p = plan_of(g, pr, apple.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(apple.td->device(), Answer::Keep);
  const Instantiated in = instantiate(apple.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  const auto sites = sites_of(in.instance->units.back(), "t.whole", 0);
  ASSERT_EQ(sites.size(), 1u) << in.instance->print();
  EXPECT_EQ(sites[0]->estimate_ps, std::uint64_t(5440) * 3084 * 900);
  EXPECT_EQ(in.instance->over_bound_chunks, 1u) << in.instance->print();
  ASSERT_EQ(in.instance->reports.size(), 1u);
  EXPECT_NE(in.instance->reports[0].find("kind 't.whole'"), std::string::npos) << in.instance->reports[0];
  EXPECT_NE(in.instance->reports[0].find("estimated at 15099264 ns, above dispatch_ns 10000000"), std::string::npos)
      << in.instance->reports[0];
}

// A regional work whose product is in parts cannot be cut by rows: refused on apple_tile only where the time rule would
// cut it, never for being regional and in parts.
TEST(DispatchBound, ARegionalWorkInPartsIsRefusedOnlyWhereTheTimeRuleWouldCutIt) {
  Runs apple(DeviceClass::AppleTile), vulkan;
  // 64 x 64 records of 4 bytes under a 4 KiB slot: four parts.
  const auto graph = [](const World& w) {
    GraphBuilder b(*w.snapshot());
    const NodeRef x = b.add("t.rbytes", reach(0), {{Input::of(b.add("t.fill", den1()))}});
    b.picture(x);
    return built(b.build());
  };
  const auto at = [&](const World& w, std::uint64_t bound) {
    const Graph g = graph(w);
    const ResolvedPreset pr = w.preset({{"slot_bytes_limit", 4096}, {"dispatch_ns", bound}});
    const Planned p = plan_of(g, pr, w.r);
    EXPECT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    return p.plan ? instantiate(w.context(g, p.canonical, *p.plan, pr, res)) : Instantiated{};
  };
  // Within the bound whole (1 + 64 us): lowered whole, in parts, on both classes.
  for (const World* w : {static_cast<const World*>(&apple), static_cast<const World*>(&vulkan)}) {
    const Instantiated in = at(*w, 8'000'000);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_TRUE(in.instance->reports.empty());
    std::size_t parts = 0;
    for (const SlotSite& x : in.instance->units.back().slots) parts = std::max<std::size_t>(parts, x.parts);
    EXPECT_EQ(parts, 4u) << in.instance->print();
  }
  // Above it (17 us wants rows of 16): refused on apple_tile, by name; reported elsewhere.
  const Instantiated refused = at(apple, 17'000);
  EXPECT_FALSE(refused.instance);
  EXPECT_NE(refused.error.find("t.rbytes"), std::string::npos) << refused.error;
  EXPECT_NE(refused.error.find("in parts"), std::string::npos) << refused.error;
  const Instantiated reported = at(vulkan, 17'000);
  ASSERT_TRUE(reported.instance) << reported.error;
  ASSERT_EQ(reported.instance->reports.size(), 1u);
  EXPECT_NE(reported.instance->reports[0].find("in parts"), std::string::npos) << reported.instance->reports[0];
  // With no slot limit the same work is whole, so the time rule cuts it into a run of one node; what the instance laid
  // out for its product (Sizes::output_bytes, written before the cut) is still the whole product's bytes.
  {
    const Graph g = graph(apple);
    const ResolvedPreset pr = apple.preset({{"dispatch_ns", 17'000}});
    const Planned p = plan_of(g, pr, apple.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(apple.td->device(), Answer::Keep);
    const Instantiated cut = instantiate(apple.context(g, p.canonical, *p.plan, pr, res));
    ASSERT_TRUE(cut.instance) << cut.error;
    const Unit& u = cut.instance->units.back();
    ASSERT_EQ(u.runs.size(), 1u) << cut.instance->print();
    EXPECT_EQ(u.runs[0].run, RunSite::kAlone);
    EXPECT_EQ(u.runs[0].bands, 4u);
    const Work& work = cut.instance->works[u.runs[0].works[0]];
    EXPECT_EQ(work.sizes.output_bytes, (std::vector<std::vector<std::uint64_t>>{{64u * 64 * 4}, {}}));
    ASSERT_EQ(work.sizes.link_output_bytes.size(), 1u);
    EXPECT_EQ(work.sizes.link_output_bytes.back(), work.sizes.output_bytes);
  }
}

// An ids-only production (a shadow: the main product is read, its ids are still demanded) writes the main product at
// this frame's own split, not the stored product's: whether the time rule may cut it by rows is judged on that split.
// Stored whole (its capacity at 16, 4 KiB), read by a frame that counts 64 (16 KiB under a 4 KiB slot limit): the
// shadow's own main product is in four parts, so it is not cut into a run of one node, and the bound it cannot hold is
// reported.
TEST(DispatchBound, AShadowProductionIsJudgedInPartsAtItsOwnSplitNotTheStoredOne) {
  Runs w;
  NodeKind k = reaching("t.rshadow");
  k.params = {};
  k.reach = nullptr;
  k.reuse = Reuse::Shared;
  k.ids = true;
  w.r.add_kind(std::move(k));
  Implementation i = impl("t.rshadow", "t.rshadow", "", {"t.readback8", "t.ids", {}},
                          [](std::span<const NodeShape> s, const PlanContext& c) {
                            Fragment f = generic(s, c);
                            f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};  // 1 us and 1 us a row
                            f.capacities = {"n"};
                            return f;
                          });
  i.exec.regional = true;
  i.exec.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<std::uint64_t>>{{c.learned[0].value_or(16) * 256}, {0}};
  };
  add(w.r, std::move(i));
  line(w.r, "t.rshadow", {"t.rshadow"});
  const auto graph = [&](bool ids) {
    GraphBuilder b(*w.snapshot());
    const NodeRef x = b.add("t.rshadow", {}, {{Input::of(b.add("t.fill", den1()))}});
    b.picture(x);
    if (ids) b.root(RootKind::Ids, x);
    return built(b.build());
  };
  LocalResolver res(w.td->device(), w.td->device().derivedBudget());
  // Produced and stored whole, with no bound.
  const Graph g0 = graph(false);
  const ResolvedPreset p0 = w.preset({{"slot_bytes_limit", 4096}});
  const Planned pl0 = plan_of(g0, p0, w.r);
  ASSERT_TRUE(pl0.plan) << pl0.error;
  const InstanceContext c0 = w.context(g0, pl0.canonical, *pl0.plan, p0, res);
  const Instantiated made = instantiate(c0);
  ASSERT_TRUE(made.instance) << made.error;
  LocalCapacityTable big;
  for (const CapacityId& id : made.instance->capacities)
    if (id.kind == "t.rshadow" && id.role == "n") big.learn(id, 64);
  ASSERT_EQ(big.size(), 1u);
  Runner run(*w.td);
  std::string e;
  ASSERT_FALSE(run.run(*made.instance, c0, &e).empty()) << e;
  // Read, with its ids demanded, under the same slot limit and a bound that wants rows of 16.
  const Graph g1 = graph(true);
  const ResolvedPreset p1 = w.preset({{"slot_bytes_limit", 4096}, {"dispatch_ns", 17'000}});
  const Planned pl1 = plan_of(g1, p1, w.r);
  ASSERT_TRUE(pl1.plan) << pl1.error;
  const Instantiated read = instantiate(w.context(g1, pl1.canonical, *pl1.plan, p1, res, nullptr, &big));
  ASSERT_TRUE(read.instance) << read.error;
  const Instance& I = *read.instance;
  std::optional<std::uint32_t> node;
  for (std::uint32_t v = 0; v < pl1.plan->nodes.size(); ++v)
    if (pl1.plan->nodes[v].shape.kind == "t.rshadow") node = v;
  ASSERT_TRUE(node);
  ASSERT_EQ(I.answers[*pl1.plan->nodes[*node].main].answer, Answer::Read) << I.print();
  const Unit& u = I.units.back();
  std::optional<std::uint32_t> shadow;
  for (std::uint32_t wk : u.works)
    if (I.works[wk].node == *node && I.works[wk].shadow) shadow = wk;
  ASSERT_TRUE(shadow) << I.print();
  std::size_t own_parts = 0;
  for (std::size_t sl = 0; sl < u.labels.slots.size(); ++sl)
    if (u.labels.slots[sl].find("t.rshadow#" + std::to_string(*node) + ".shadow.t.readback8") != std::string::npos) ++own_parts;
  EXPECT_EQ(own_parts, 4u) << "the shadow's main product, at this frame's split\n" << I.print();
  for (const RunSite& x : u.runs)
    EXPECT_EQ(std::count(x.works.begin(), x.works.end(), *shadow), 0) << "no rows over parts\n" << I.print();
  bool reported = false;
  for (const std::string& r : I.reports) reported |= r.find("t.rshadow") != std::string::npos && r.find("in parts") != std::string::npos;
  EXPECT_TRUE(reported) << I.print();
  run.release();
}

TEST(DispatchBound, OnAppleTileAComputePassWithNoEstimateIsRefusedWhenLowered) {
  Runs apple(DeviceClass::AppleTile), vulkan;
  const Graph g = chain(*apple.snapshot(), {{"t.nocost", reach(0)}});
  const Planned p = plan_of(g, apple.preset(), apple.r);
  ASSERT_FALSE(p.plan);
  EXPECT_NE(p.error.find("t.nocost"), std::string::npos) << p.error;
  EXPECT_NE(p.error.find("'main'"), std::string::npos) << p.error;
  EXPECT_NE(p.error.find("no estimate"), std::string::npos) << p.error;
  EXPECT_NE(p.error.find("dispatch_ns"), std::string::npos) << p.error;
  // vulkan_core holds no bound by default, and with one it does not refuse: the pass is lowered uncut and reported.
  EXPECT_TRUE(plan_of(chain(*vulkan.snapshot(), {{"t.nocost", reach(0)}}), vulkan.preset(), vulkan.r).plan);
  const auto m = make(vulkan, chain(*vulkan.snapshot(), {{"t.nocost", reach(0)}}), {{"dispatch_ns", 8'000'000}});
  ASSERT_TRUE(m->in.instance);
  ASSERT_EQ(m->instance().reports.size(), 1u);
  EXPECT_NE(m->instance().reports[0].find("no estimate"), std::string::npos) << m->instance().reports[0];
}

TEST(DispatchBound, ARenderPassIsReportedAgainstTheBoundAndNotRefused) {
  Runs apple(DeviceClass::AppleTile);
  // No estimate: lowered, and reported.
  const auto bare = make(apple, chain(*apple.snapshot(), {{"t.draw.bare", items(4)}}));
  ASSERT_TRUE(bare->in.instance);
  ASSERT_EQ(bare->instance().reports.size(), 1u);
  EXPECT_NE(bare->instance().reports[0].find("'draw'"), std::string::npos) << bare->instance().reports[0];
  EXPECT_NE(bare->instance().reports[0].find("no estimate"), std::string::npos) << bare->instance().reports[0];
  // Above the bound at its finest chunk (1 + 100 us an item against 50 us): cut item by item, and reported.
  const auto over = make(apple, chain(*apple.snapshot(), {{"t.draw", items(4)}}), {{"dispatch_ns", 50'000}});
  ASSERT_TRUE(over->in.instance);
  EXPECT_EQ(sites_of(frame_unit(*over), "t.draw", 0).size(), 4u);
  ASSERT_EQ(over->instance().reports.size(), 1u);
  EXPECT_NE(over->instance().reports[0].find("'draw'"), std::string::npos) << over->instance().reports[0];
  // Within it: cut into the fewest chunks, a later chunk loading what an earlier one drew.
  const auto within = make(apple, chain(*apple.snapshot(), {{"t.draw", items(4)}}), {{"dispatch_ns", 250'000}});
  ASSERT_TRUE(within->in.instance);
  EXPECT_TRUE(within->instance().reports.empty());
  EXPECT_EQ(sites_of(frame_unit(*within), "t.draw", 0).size(), 2u);
  EXPECT_EQ(check_unit(frame_unit(*within), apple.cls), "");
}

TEST(DispatchBound, AMalformedCutAxisIsRefusedByNameWhenLowered) {
  Runs w;
  for (const auto& [kind, what] : std::vector<std::pair<std::string, std::string>>{
           {"t.badcut.regional", "regional"},
           {"t.badcut.extent", "names no work count"},
           {"t.badcut.finest", "finest chunk of 0"},
           {"t.badcut.combine", "combine"}}) {
    const Planned p = plan_of(chain(*w.snapshot(), {{kind, reach(0)}}), w.preset(), w.r);
    EXPECT_FALSE(p.plan) << kind;
    EXPECT_NE(p.error.find(kind), std::string::npos) << p.error;
    EXPECT_NE(p.error.find(what), std::string::npos) << kind << ": " << p.error;
  }
}

// A registry that never registered the graph tuning still holds apple_tile's bound: an absent dispatch_ns there is the
// class's default (kAppleTileDispatchNs), the value resolution would give, not "no bound".
TEST(DispatchBound, OnAppleTileAnAbsentDispatchNsIsTheClassDefault) {
  ExecOptions o = Runs::options(true, true);
  o.tuning = false;
  World w(false, DeviceClass::AppleTile, o);
  register_run_kinds(w.r);
  // The worst row holds 2,000 items: 1 us + r * (1 + 200) us <= 8 ms takes 39 rows, so two chunks of 64 rows.
  const auto m = make(w, chain(*w.snapshot(), {{"t.rcost", costed(0, 100'000, 2'000)}}));
  ASSERT_TRUE(m->in.instance);
  EXPECT_TRUE(m->p.plan->context.tuning.empty()) << "no tuning field is registered";
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
  EXPECT_EQ(u.runs[0].run, RunSite::kAlone);
  EXPECT_EQ(u.runs[0].band_rows, 39u);
  for (const PassSite* s : sites_of(u, "t.rcost")) EXPECT_LE(s->estimate_ps, kAppleTileDispatchNs * 1000);
  // Above the default at its finest cut (one row of 1 + 1 + 10,000 us): each row an over-bound chunk, reported against
  // the default.
  const auto over = chain(*w.snapshot(), {{"t.rcost", costed(0, 6'400'000, 100'000)}});
  const ResolvedPreset pr = w.preset();
  const Planned p = plan_of(over, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  const Instantiated in = instantiate(w.context(over, p.canonical, *p.plan, pr, res));
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(in.instance->over_bound_chunks, 64u);
  ASSERT_EQ(in.instance->reports.size(), 1u);
  EXPECT_NE(in.instance->reports[0].find("dispatch_ns 8000000"), std::string::npos) << in.instance->reports[0];
}

// A node sizes its own work quanta from the bound the cut holds it to (SizeContext::dispatch_bound_ps), never from a
// tuning value of its own: apple_tile with dispatch_ns given (the default's value, and another), apple_tile with no
// tuning registered (the class default), and vulkan_core, which holds none by default.
TEST(DispatchBound, SizesSeesTheBoundTheCutUses) {
  struct Case {
    DeviceClass cls;
    bool tuning;
    std::vector<std::pair<std::string, std::uint64_t>> given;
    std::uint64_t bound_ps;
  };
  for (const Case& c : std::vector<Case>{{DeviceClass::AppleTile, true, {{"dispatch_ns", 8'000'000}}, us(8'000)},
                                         {DeviceClass::AppleTile, true, {{"dispatch_ns", 3'000'000}}, us(3'000)},
                                         {DeviceClass::AppleTile, false, {}, us(8'000)},
                                         {DeviceClass::VulkanCore, true, {}, 0}}) {
    auto seen = std::make_shared<std::vector<std::uint64_t>>();
    ExecOptions o;
    o.tuning = c.tuning;
    o.wrap = [seen](const std::string& id, Executable& e) {
      if (id != "t.blur") return;
      e.sizes = [seen, sizes = e.sizes](const SizeContext& x) {
        seen->push_back(x.dispatch_bound_ps);
        return sizes ? sizes(x) : Sizes{};
      };
    };
    World w(false, c.cls, o);
    const auto m = make(w, chain(*w.snapshot(), {{"t.blur", radius(1)}}), c.given);
    ASSERT_TRUE(m->in.instance);
    const std::string where = std::string(c.cls == DeviceClass::AppleTile ? "apple_tile" : "vulkan_core") +
                              (c.tuning ? "" : ", no tuning registered") +
                              (c.given.empty() ? "" : ", dispatch_ns " + std::to_string(c.given[0].second));
    ASSERT_EQ(*seen, std::vector<std::uint64_t>{c.bound_ps}) << where << ": sized once, handed the cut's bound";
    // The cut holds the same bound: one row of t.rcost at 1 + 1 + 10,000 us is above it on apple_tile, each row an
    // over-bound chunk whose report names the bound.
    register_run_kinds(w.r);
    const Graph over = chain(*w.snapshot(), {{"t.rcost", costed(0, 6'400'000, 100'000)}});
    const ResolvedPreset pr = w.preset(c.given);
    const Planned p = plan_of(over, pr, w.r);
    ASSERT_TRUE(p.plan) << where << ": " << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(w.context(over, p.canonical, *p.plan, pr, res));
    ASSERT_TRUE(in.instance) << where << ": " << in.error;
    if (!c.bound_ps) {
      EXPECT_TRUE(in.instance->reports.empty()) << where << ": " << in.instance->reports[0];
      continue;
    }
    ASSERT_EQ(in.instance->reports.size(), 1u) << where;
    EXPECT_NE(in.instance->reports[0].find("above dispatch_ns " + std::to_string(c.bound_ps / 1000)), std::string::npos)
        << where << ": " << in.instance->reports[0];
    EXPECT_EQ(in.instance->over_bound_chunks, 64u) << where;
  }
}

// A node that cuts its own work along Axis::Band, each band an indirect dispatch whose groups an earlier pass of the
// unit writes (engine.view3d's resolve tail, as the advisor sizes it): its `sizes` counts the work one band may hold at
// most (the largest page, which the argument writer clamps to), and the lowering estimates each band's dispatch from
// that declared count: once per repetition, never summed over the bands, never at 0, with no margin (the pass has no
// axis of its own, so the count's total is the one dispatch's work). It is neither cut by rows nor cut again; above the
// bound each band is an over-bound chunk, and above apple_tile's hard ceiling it is refused there, typed DispatchBound.
TEST(DispatchBound, AnIndirectDispatchPerBandIsEstimatedOncePerBandAtItsDeclaredMaximum) {
  const auto add_paged = [](Registry& r) {
    NodeKind k = reaching("t.paged");
    k.params = {u32("bands"), u32("page")};
    k.reach = nullptr;
    r.add_kind(k);
    Implementation i = impl("t.paged", "t.paged", "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.slots = {bytes("args")};
      f.passes = {pass("args", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::own(0), W, kC)}),
                  pass("resolve", gpu::PassKind::Compute,
                       {use(SlotRef::own(0), R, gpu::kStageIndirect), use(SlotRef::input(0), R, kC),
                        use(SlotRef::output(), W, kC, 0, true)},
                       Axis::Band)};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), {}, {}};
      f.passes[1].cost = Cost{Cost::Fs::fs(2'000'000'000), {}, {{"page", Cost::Fs::fs(10'000'000)}}};  // 2 us, and 10 ns a texel of its band's page
      return f;
    });
    i.exec.record = capture();
    i.exec.sizes = [](const SizeContext& c) {
      Sizes z;
      z.bands = c.nodes[0]->params[0].u;
      // The largest page any band may hold (the argument writer's clamp), not the pages' sum.
      z.counts = {{"page", c.nodes[0]->params[1].u, std::nullopt}};
      return z;
    };
    add(r, std::move(i));
    line(r, "t.paged", {"t.paged"});
  };
  const auto paged = [](std::uint32_t bands, std::uint32_t page) { return Params{Value::u32(bands), Value::u32(page)}; };
  for (const DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    Runs w(cls);
    add_paged(w.r);
    // Five bands of at most 100,000 texels: 2 us + 1,000 us a band, within a bound of 2 ms.
    const auto m = make(w, chain(*w.snapshot(), {{"t.paged", paged(5, 100'000)}}), {{"dispatch_ns", 2'000'000}});
    ASSERT_TRUE(m->in.instance);
    const Unit& u = frame_unit(*m);
    EXPECT_TRUE(u.runs.empty()) << "no rows cut";
    EXPECT_TRUE(m->instance().reports.empty()) << m->instance().reports[0];
    const auto bands = sites_of(u, "t.paged", 1);
    ASSERT_EQ(bands.size(), 5u) << "one dispatch per band, none cut again\n" << m->instance().print();
    for (std::size_t k = 0; k < bands.size(); ++k) {
      EXPECT_EQ(bands[k]->repetition, k);
      EXPECT_EQ(bands[k]->count, 5u);
      EXPECT_EQ(bands[k]->chunk.count, 1u);
      EXPECT_TRUE(bands[k]->estimated);
      EXPECT_EQ(bands[k]->estimate_ps, us(2) + us(1'000)) << "band " << k;
    }
    for (const PassCut& c : m->instance().works[bands[0]->work].cuts) EXPECT_EQ(c.axis, PassCut::Axis::None);
    EXPECT_EQ(check_unit(u, w.cls), "");
    // A band above the bound (2 + 3,000 us): five over-bound chunks on either class, one a band, reported.
    const auto at = [&](std::uint32_t page) {
      const Graph over = chain(*w.snapshot(), {{"t.paged", paged(5, page)}});
      const ResolvedPreset pr = w.preset({{"dispatch_ns", 2'000'000}});
      const Planned p = plan_of(over, pr, w.r);
      EXPECT_TRUE(p.plan) << p.error;
      FixedResolver res(w.td->device(), Answer::Keep);
      return p.plan ? instantiate(w.context(over, p.canonical, *p.plan, pr, res)) : Instantiated{};
    };
    const Instantiated in = at(300'000);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(in.instance->reports.size(), 1u);
    EXPECT_EQ(sites_of(in.instance->units.back(), "t.paged", 1).size(), 5u);
    EXPECT_EQ(in.instance->over_bound_chunks, 5u);
    // A band of 2 + 30,000 us: above apple_tile's hard ceiling, refused there, typed, with the band's estimate and the
    // ceiling; lowered and reported on vulkan_core, which has none.
    const Instantiated above = at(3'000'000);
    if (cls == DeviceClass::VulkanCore) {
      ASSERT_TRUE(above.instance) << above.error;
      EXPECT_EQ(above.instance->over_bound_chunks, 5u);
      continue;
    }
    ASSERT_FALSE(above.instance);
    ASSERT_TRUE(above.refusal) << above.error;
    EXPECT_EQ(above.refusal->kind, Refusal::Kind::DispatchBound);
    EXPECT_EQ(above.refusal->pass, 1u);
    EXPECT_EQ(above.refusal->estimate_ps, us(2) + us(30'000));
    EXPECT_EQ(above.refusal->bound_ps, us(25'000));
  }
}

// Every refusal of the lowering is typed Defect and names its node, whatever the text: a compute pass with no estimate
// on apple_tile, each malformed cut axis, two passes naming one combine, each regional misdeclaration, and a fused
// form's fragment (its node: its last link).
TEST(LoweringRefusals, CostAndCutAxisRefusalsAreDefectsNamingTheirNode) {
  {
    Runs apple(DeviceClass::AppleTile);
    const Planned p = plan_of(chain(*apple.snapshot(), {{"t.nocost", reach(0)}}), apple.preset(), apple.r);
    defect_at(p, node_of(p, "t.nocost"), "t.nocost on apple_tile");
  }
  Runs w;
  for (const char* kind : {"t.badcut.regional", "t.badcut.extent", "t.badcut.finest", "t.badcut.combine",
                           "t.badcut.twocombines"}) {
    const Planned p = plan_of(chain(*w.snapshot(), {{kind, reach(0)}}), w.preset(), w.r);
    defect_at(p, node_of(p, kind), kind);
  }
}

TEST(LoweringRefusals, RegionalMisdeclarationsAreDefectsNamingTheirNode) {
  for (const char* kind : {"t.rbad.axis", "t.rbad.judged", "t.rbad.render", "t.rbad.twice"}) {
    Runs w;
    const Planned p = plan_of(chain(*w.snapshot(), {{"t.blur", radius(1)}, {kind, reach(0)}}), w.preset(), w.r);
    defect_at(p, node_of(p, kind), kind);
  }
}

TEST(LoweringRefusals, AFusedFormsFragmentRefusalIsADefectNamingItsLastLink) {
  World w;
  // A fused form whose fragment declares a cut axis with no extent.
  fused(w.r, "t.fuse.badcut", {{"t.tint", "t.tint", 0}, {"t.offset", "t.offset", 0}}, true, nullptr, false, false,
        [](const std::string&, Executable& e) {
          e.plan = [plan = e.plan](std::span<const NodeShape> s, const PlanContext& c) {
            Fragment f = plan(s, c);
            f.passes[0].cut = CutAxis{"", 1, std::nullopt};
            return f;
          };
        });
  const Planned p = plan_of(chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.offset", amount(0.5f)}}), w.preset(), w.r);
  defect_at(p, node_of(p, "t.offset"), "t.fuse.badcut");
}

// No progress is possible past a demand no size can meet (kUnmeetableDemand: a judge's request at a capacity held to
// zero): growing cannot help, so a retry would repeat identical work. The work is refused at sizing, typed Unsizable,
// naming its node and the capacity, on either class and whatever the bound; a finite demand sizes as before.
TEST(Refusals, AnUnmeetableDemandIsATerminalSizingRefusalOnEveryClass) {
  for (const DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
    Runs w(cls);
    const Graph g = chain(*w.snapshot(), {{"t.pool", seed(1)}});
    const ResolvedPreset pr = w.preset();
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const CapacityId id{"t.pool", "t.pool", "pool", pr.key};
    for (const std::uint64_t demand : {std::uint64_t(4'096), kUnmeetableDemand}) {
      const std::string where = std::string(gpu::className(cls)) + " demand " + std::to_string(demand);
      InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
      ctx.demands[id] = demand;
      const Instantiated in = instantiate(ctx);
      if (demand != kUnmeetableDemand) {
        EXPECT_TRUE(in.instance) << where << ": " << in.error;
        continue;
      }
      ASSERT_FALSE(in.instance) << where;
      ASSERT_TRUE(in.refusal) << where << ": " << in.error;
      EXPECT_EQ(in.refusal->kind, Refusal::Kind::Unsizable) << where;
      EXPECT_EQ(in.refusal->node, node_of(p, "t.pool")) << where;
      for (const char* want : {"t.pool", "capacity 'pool'", "beyond any size", "repeat identical work"})
        EXPECT_NE(in.error.find(want), std::string::npos) << where << ": " << want << ": " << in.error;
    }
  }
}

// The frame loop routes a refusal by its type, never by its text: a compute dispatch above apple_tile's hard ceiling at
// its finest chunk is DispatchBound, naming its node and pass template with its estimate at that chunk and the ceiling;
// so is a regional work in parts that the time rule would cut (its finest chunk is the whole raster), with the bound.
TEST(Refusals, AboveTheBoundIsTypedDispatchBoundWithItsNodePassAndBothFigures) {
  Runs apple(DeviceClass::AppleTile);
  const auto node_of = [](const Plan& p, const std::string& kind) {
    for (std::uint32_t v = 0; v < p.nodes.size(); ++v)
      if (p.nodes[v].shape.kind == kind) return v;
    return Refusal::kUnknown;
  };
  // t.rcost: one row whose worst holds 300,000 items, 1 + 1 + 30,000 us; t.depth: one dispatch of 26 ms, no axis.
  for (const auto& [kind, params, estimate] : std::vector<std::tuple<std::string, Params, std::uint64_t>>{
           {"t.rcost", costed(0, 19'200'000, 300'000), us(30'002)}, {"t.depth", depth(26'000, 1, 0, false), us(26'000)}}) {
    const Graph g = chain(*apple.snapshot(), {{kind, params}});
    const ResolvedPreset pr = apple.preset({{"dispatch_ns", 50'000}});
    const Planned p = plan_of(g, pr, apple.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(apple.td->device(), Answer::Keep);
    const Instantiated in = instantiate(apple.context(g, p.canonical, *p.plan, pr, res));
    ASSERT_FALSE(in.instance) << kind;
    ASSERT_TRUE(in.refusal) << kind;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound) << kind;
    EXPECT_EQ(in.refusal->node, node_of(*p.plan, kind)) << kind;
    EXPECT_EQ(in.refusal->pass, 0u) << kind;
    EXPECT_EQ(in.refusal->estimate_ps, estimate) << kind;
    EXPECT_EQ(in.refusal->bound_ps, us(25'000)) << kind;
  }
  // t.rbytes in four parts under a 4 KiB slot, which 17 us would cut into rows of 16: its whole pass, 1 + 64 us.
  GraphBuilder b(*apple.snapshot());
  b.picture(b.add("t.rbytes", reach(0), {{Input::of(b.add("t.fill", den1()))}}));
  const Graph g = built(b.build());
  const ResolvedPreset pr = apple.preset({{"slot_bytes_limit", 4096}, {"dispatch_ns", 17'000}});
  const Planned p = plan_of(g, pr, apple.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(apple.td->device(), Answer::Keep);
  const Instantiated in = instantiate(apple.context(g, p.canonical, *p.plan, pr, res));
  ASSERT_FALSE(in.instance);
  ASSERT_TRUE(in.refusal);
  EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound);
  EXPECT_EQ(in.refusal->node, node_of(*p.plan, "t.rbytes"));
  EXPECT_EQ(in.refusal->pass, 0u);
  EXPECT_EQ(in.refusal->estimate_ps, us(65));
  EXPECT_EQ(in.refusal->bound_ps, us(17));
}

// A combine is handed the extent and count of the one pass it combines: two passes naming the same combine are refused
// by name, both named, rather than the later silently taking it.
TEST(DispatchBound, TwoPassesNamingOneCombineAreRefusedByName) {
  Runs w;
  const Planned p = plan_of(chain(*w.snapshot(), {{"t.badcut.twocombines", reach(0)}}), w.preset(), w.r);
  ASSERT_FALSE(p.plan);
  EXPECT_NE(p.error.find("t.badcut.twocombines"), std::string::npos) << p.error;
  EXPECT_NE(p.error.find("'main'"), std::string::npos) << p.error;
  EXPECT_NE(p.error.find("'more'"), std::string::npos) << p.error;
  EXPECT_NE(p.error.find("'combine'"), std::string::npos) << p.error;
}

TEST(DispatchBound, DispatchNsMovesThePlansMemoKeyAndNoOtherKey) {
  const auto g = [](const RegistrySnapshot& r) {
    return chain(r, {{"t.blur", radius(1)}, {"t.tint_shared", tint(0.2f)}, {"t.blur", radius(2)}});
  };
  Runs w(DeviceClass::AppleTile);
  const ResolvedPreset a = w.preset(), b = w.preset({{"dispatch_ns", 1'000'000}});
  EXPECT_EQ(a.key, b.key) << "tuning, outside the preset key";
  EXPECT_NE(tuning_hash(a), tuning_hash(b));
  const Graph x = g(*w.snapshot());
  EXPECT_NE(plan_key(canonical(x).shape, a, *w.snapshot()), plan_key(canonical(x).shape, b, *w.snapshot()));
  const auto ma = make(w, g(*w.snapshot()), {}, Answer::Publish);
  const auto mb = make(w, g(*w.snapshot()), {{"dispatch_ns", 1'000'000}}, Answer::Publish);
  ASSERT_TRUE(ma->in.instance && mb->in.instance);
  EXPECT_EQ(frame_key(ma->g), frame_key(mb->g));
  for (std::size_t q = 0; q < ma->instance().answers.size(); ++q)
    if (ma->instance().answers[q].asked) EXPECT_EQ(ma->instance().answers[q].key, mb->instance().answers[q].key) << q;
}

// The brackets of a unit's Timestamp passes, as consecutive pairs: per pair, the Work passes between its two stamps.
std::vector<std::vector<std::uint32_t>> brackets(const Unit& u) {
  std::vector<std::vector<std::uint32_t>> out;
  bool open = false;
  for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
    if (u.passes[p].kind == PassSite::Kind::Timestamp) {
      if (!open) out.emplace_back();
      open = !open;
    } else if (open && u.passes[p].kind == PassSite::Kind::Work) {
      out.back().push_back(p);
    }
  }
  EXPECT_FALSE(open) << "a bracket left open";
  return out;
}

// graph-check's case (f) compares one dispatch's estimate with its measured time, so it needs a timestamp pair around
// each dispatch: with InstanceContext::time_each_dispatch, t.list cut into four chunks gives four intervals of one
// chunk each (and its combine one of its own); without it, `timed` brackets the node's five passes as one interval,
// as it always has, and an instance with neither holds no timestamp.
TEST(DispatchBound, TimeEachDispatchBracketsEveryChunkOnItsOwnAndTimedStillBracketsTheNode) {
  Runs w;
  const auto list_passes = [](const Made& m, const std::vector<std::uint32_t>& b) {
    std::size_t n = 0;
    for (std::uint32_t p : b) n += frame_unit(m).labels.passes[p].rfind("t.list#", 0) == 0;
    return n;
  };
  // Off, under `timed`: today's one interval around the node.
  const auto node = make(w, chain(*w.snapshot(), {{"t.list", items(100)}}), {{"dispatch_ns", 330'000}, {"timed", 1}});
  ASSERT_TRUE(node->in.instance);
  ASSERT_EQ(sites_of(frame_unit(*node), "t.list", 0).size(), 4u) << node->instance().print();
  std::vector<std::vector<std::uint32_t>> b = brackets(frame_unit(*node));
  std::size_t holding = 0;
  for (const auto& x : b)
    if (list_passes(*node, x)) {
      ++holding;
      EXPECT_EQ(x.size(), 5u) << "four chunks and the combine, together";
    }
  EXPECT_EQ(holding, 1u) << node->instance().print();
  // Neither: no timestamp at all.
  const auto plain = make(w, chain(*w.snapshot(), {{"t.list", items(100)}}), {{"dispatch_ns", 330'000}});
  ASSERT_TRUE(plain->in.instance);
  EXPECT_TRUE(brackets(frame_unit(*plain)).empty());
  // On, with or without `timed`: one interval per dispatch, each holding that dispatch alone.
  for (const std::uint64_t timed : {0u, 1u}) {
    auto m = make(w, chain(*w.snapshot(), {{"t.list", items(100)}}), {{"dispatch_ns", 330'000}, {"timed", timed}});
    m->ctx.time_each_dispatch = true;
    m->in = instantiate(m->ctx);
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Unit& u = frame_unit(*m);
    b = brackets(u);
    std::size_t chunks = 0, combines = 0, work = 0;
    for (const auto& x : b) {
      ASSERT_EQ(x.size(), 1u) << "timed " << timed << ": a bracket of one dispatch\n" << m->instance().print();
      if (list_passes(*m, x)) (u.passes[x[0]].tmpl == 0 ? chunks : combines) += 1;
    }
    for (std::size_t p = 0; p < u.passes.size(); ++p)
      work += u.passes[p].kind == PassSite::Kind::Work && u.graph.passes[p].kind != gpu::PassKind::Copy &&
              u.graph.passes[p].kind != gpu::PassKind::Fill;
    EXPECT_EQ(chunks, 4u) << "timed " << timed;
    EXPECT_EQ(combines, 1u) << "timed " << timed;
    EXPECT_EQ(b.size(), work) << "timed " << timed << ": every dispatch of the unit, t.fill's and t.encode's too";
    EXPECT_EQ(check_unit(u, w.cls), "");
    // Recorded and completed on the trace device, each pair gives an interval.
    Runner run(*w.td);
    std::string e;
    const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
    ASSERT_FALSE(out.empty()) << e;
    EXPECT_EQ(all_completed(out), "");
    const gpu::Recording& rec = *run.recordings.back();
    std::size_t intervals = 0;
    for (std::uint32_t p = 0; p + 2 < u.passes.size(); ++p)
      if (u.passes[p].kind == PassSite::Kind::Timestamp && u.passes[p + 2].kind == PassSite::Kind::Timestamp) {
        const std::optional<std::uint64_t> a = rec.timestamp(p), z = rec.timestamp(p + 2);
        intervals += a && z && *z > *a;
      }
    EXPECT_EQ(intervals, work) << "timed " << timed;
    run.release();
  }
}

// The stamp-free calibration's brackets (dispatch_timing.h, run_times): with InstanceContext::time_each_pass, one pair
// around each pass template's consecutive dispatches within a node, nothing inside (t.list's four chunks together, its
// combine on its own); with ::empty_bracket, a pair with nothing between opens the unit (Unit::empty_bracket); with
// ::bracket_only, only the works it accepts are bracketed. The unit still passes L5, and every chunk's estimate is
// its columns priced (PassCut::charged).
TEST(DispatchBound, TimeEachPassBracketsEachTemplatesDispatchesOnceAndTheEmptyPairOpensTheUnit) {
  Runs w;
  for (const bool only : {false, true}) {
    auto m = make(w, chain(*w.snapshot(), {{"t.list", items(100)}}), {{"dispatch_ns", 330'000}});
    m->ctx.time_each_pass = true;
    m->ctx.empty_bracket = true;
    if (only) m->ctx.bracket_only = [](const Work& x) { return x.implementation == "t.list"; };
    m->in = instantiate(m->ctx);
    ASSERT_TRUE(m->in.instance) << m->in.error;
    const Unit& u = frame_unit(*m);
    EXPECT_EQ(u.empty_bracket, 0);
    ASSERT_GE(u.passes.size(), 2u);
    EXPECT_EQ(u.passes[0].kind, PassSite::Kind::Timestamp);
    EXPECT_EQ(u.passes[1].kind, PassSite::Kind::Timestamp);
    const std::vector<std::vector<std::uint32_t>> b = brackets(u);
    ASSERT_FALSE(b.empty());
    EXPECT_TRUE(b[0].empty()) << "the empty pair first";
    std::vector<std::size_t> list;  // the brackets holding t.list's passes: their sizes
    std::size_t others = 0;
    for (std::size_t k = 1; k < b.size(); ++k) {
      if (u.labels.passes[b[k][0]].rfind("t.list#", 0) == 0) {
        list.push_back(b[k].size());
        for (std::uint32_t p : b[k]) EXPECT_EQ(u.passes[p].tmpl, u.passes[b[k][0]].tmpl) << "one template a bracket";
      } else {
        ++others;
      }
    }
    EXPECT_EQ(list, (std::vector<std::size_t>{4, 1})) << "only " << only << ": the four chunks, then the combine\n"
                                                       << m->instance().print();
    EXPECT_EQ(others == 0, only) << "bracket_only leaves t.fill and t.encode unbracketed";
    EXPECT_EQ(check_unit(u, w.cls), "");
    for (const PassSite& s : u.passes) {
      if (s.kind != PassSite::Kind::Work || !s.estimated) continue;
      const Work& work = m->instance().works[s.work];
      const PassCut& c = work.cuts[s.tmpl];
      const std::vector<std::uint64_t> cols = c.charged(s.units);
      std::uint64_t priced = c.fixed.value() * cols[0] + c.unit.value() * cols[1];
      for (std::size_t k = 0; k < c.terms.size(); ++k) priced += c.terms[k].coefficient.value() * cols[2 + k];
      EXPECT_EQ(priced, 1000 * s.estimate_ps) << work.implementation << " " << s.tmpl;
      EXPECT_EQ(c.charged(s.units, 1)[0], 1u);
    }
  }
  // Off, nothing moves: no empty pair, and today's brackets.
  const auto plain = make(w, chain(*w.snapshot(), {{"t.list", items(100)}}), {{"dispatch_ns", 330'000}});
  EXPECT_EQ(frame_unit(*plain).empty_bracket, -1);
  EXPECT_TRUE(brackets(frame_unit(*plain)).empty());
}

// A per-dispatch count is charged once a dispatch: t.depth's "depth" column is its depth times the dispatches charged,
// whatever the chunk's units, as the fixed term's is the dispatches.
TEST(DispatchBound, APerDispatchCountsColumnIsItsDepthTimesTheDispatches) {
  PassCut c;
  c.axis = PassCut::Axis::Own;
  c.extent = 100;
  c.fixed = Cost::Fs::fs(1'000'000);
  c.dispatches = 3;
  c.terms = {{Cost::Fs::fs(1'000'000), 5'010, 5'010, true}, {Cost::Fs::fs(7'000), 100, 1, false}};
  for (const std::uint64_t units : {1u, 35u}) {
    EXPECT_EQ(c.charged(units), (std::vector<std::uint64_t>{3, units, 3 * 5'010, units})) << units;
    EXPECT_EQ(c.charged(units, 1), (std::vector<std::uint64_t>{1, units, 5'010, units})) << units;
    EXPECT_EQ(c.at(units), 3 * 1'000 + 3 * 5'010 * 1'000 + 7 * units);
  }
}

// ---- Acceptance: today's graphs on apple_tile at the default bound ------------------------------------------------

// Today's graphs over the stand-ins, at 1080p, 1440p and 4K, at 1 and 8 steps, on apple_tile at its default bound (8
// ms): nothing is refused, and every cut is output-neutral against the whole lowering. (The motion composite's half is
// cpp/render/regions' composite_test.)
TEST(DispatchBound, TodaysGraphsOnAppleTileAtTheDefaultBoundAreNeverRefusedAndEveryCutIsNeutral) {
  for (const auto [width, height] : {std::pair{1920u, 1080u}, std::pair{2560u, 1440u}, std::pair{3840u, 2160u}})
    for (const std::uint32_t steps : {1u, 8u})
      for (const bool three : {false, true}) {
        World w(true, DeviceClass::AppleTile);
        w.width = width, w.height = height;
        const Graph g = built(three ? today_3d(*w.snapshot(), steps) : today_2d(*w.snapshot()));
        const std::string where = std::string(three ? "3d" : "2d") + " " + std::to_string(width) + "x" +
                                  std::to_string(height) + " steps " + std::to_string(steps);
        const auto inst = [&](const std::vector<std::pair<std::string, std::uint64_t>>& tuning, Instantiated& out) {
          const ResolvedPreset pr = w.preset(tuning, steps);
          ASSERT_EQ(pr.tuning("dispatch_ns"), tuning.empty() ? 8'000'000u : 25'000'000u);
          const Planned p = plan_of(g, pr, w.r);
          ASSERT_TRUE(p.plan) << where << ": " << p.error;
          FixedResolver res(w.td->device(), Answer::Keep);
          InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
          ctx.reuse_scratch = false;
          out = instantiate(ctx);
          ASSERT_TRUE(out.instance) << where << ": " << out.error;
        };
        Instantiated cut, whole;
        ASSERT_NO_FATAL_FAILURE(inst({}, cut));
        ASSERT_NO_FATAL_FAILURE(inst({{"band_bytes", 0}, {"dispatch_ns", 25'000'000}}, whole));
        EXPECT_TRUE(cut.instance->reports.empty()) << where << ": " << cut.instance->reports[0];
        ASSERT_EQ(cut.instance->units.size(), whole.instance->units.size()) << where;
        for (std::size_t k = 0; k < cut.instance->units.size(); ++k) {
          EXPECT_EQ(neutral(cut.instance->units[k], whole.instance->units[k]), "") << where;
          for (const PassSite& s : cut.instance->units[k].passes)
            if (s.kind == PassSite::Kind::Work && s.estimated) EXPECT_LE(s.estimate_ps, 8'000'000'000u) << where;
        }
      }
}

// ---- The row quantum (Fragment::row_quantum; M6 item 4) -----------------------------------------------------------

/// Beside the run kinds: the forms t.rgba32 (RGBA32Float, 16 bytes a texel) and t.nv12 (one byte component of 1.5 bytes a
/// texel, a 4:2:0 frame's luma and chroma together); t.rpic (`in`, `reach`, regional, writing t.rgba32: a 16-byte
/// picture) and t.nv12 (`in`, `reach`, regional, writing t.nv12 at a row quantum of 2; one pass at 1 us and 1 us a row).
/// t.nv12 is a fixture of the quantum alone: the loop's NV12 kinds (S16) are not it.
void register_quantum_kinds(Registry& r) {
  Component rgba32;
  rgba32.name = "rgba";
  rgba32.format = gpu::Format::RGBA32Float;
  rgba32.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexColorTarget | gpu::kTexCopySrc;
  r.add_form({"t.rgba32", {rgba32}, "", false});
  Component yuv;
  yuv.name = "yuv";
  yuv.kind = gpu::SlotKind::Bytes;
  yuv.record_bytes = 1;
  r.add_form({"t.nv12", {yuv}, "", false});
  r.add_kind(reaching("t.rpic"));
  Implementation pic = impl("t.rpic", "t.rpic", "", {"t.rgba32", "", {}}, generic);
  pic.exec.regional = true;
  pic.exec.record = capture();
  add(r, std::move(pic));
  line(r, "t.rpic", {"t.rpic"});
  r.add_kind(reaching("t.nv12"));
  Implementation nv = impl("t.nv12", "t.nv12", "", {"t.nv12", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
    f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};
    f.row_quantum = 2;
    return f;
  });
  nv.exec.regional = true;
  nv.exec.record = capture();
  nv.exec.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(c.width) * c.height * 3 / 2}};
  };
  add(r, std::move(nv));
  line(r, "t.nv12", {"t.nv12"});
  // t.rq4, t.rq6: `in`, `reach`, regional, writing t.rgba16 at a row quantum of 4 and of 6; one pass at 1 us and 1 us a
  // row.
  for (const auto& [id, q] : {std::pair{"t.rq4", 4u}, std::pair{"t.rq6", 6u}}) {
    r.add_kind(reaching(id));
    Implementation i = impl(id, id, "", {"t.rgba16", "", {}}, [q](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
      f.passes[0].cost = Cost{Cost::Fs::fs(1'000'000'000), Cost::Fs::fs(1'000'000'000), {}};
      f.row_quantum = q;
      return f;
    });
    i.exec.regional = true;
    i.exec.record = capture();
    add(r, std::move(i));
    line(r, id, {id});
  }
}

struct QuantumRuns : Runs {
  explicit QuantumRuns(DeviceClass c = DeviceClass::VulkanCore) : Runs(c) { register_quantum_kinds(r); }
};

/// Where a pass of `kind` inside a run computes a rectangle that does not start and end on multiples of `q` rows: its
/// label and rows, or "".
std::string off_quantum(const Unit& u, const std::string& kind, std::uint32_t q) {
  for (std::size_t p = 0; p < u.passes.size(); ++p) {
    const PassSite& s = u.passes[p];
    if (s.kind != PassSite::Kind::Work || s.run < 0 || u.labels.passes[p].rfind(kind + "#", 0) != 0) continue;
    if (s.region.y % q || s.region.height % q)
      return u.labels.passes[p] + ": rows [" + std::to_string(s.region.y) + ", " +
             std::to_string(s.region.y + s.region.height) + ")";
  }
  return {};
}

std::size_t passes_of(const Unit& u, const std::string& kind) {
  std::size_t n = 0;
  for (std::size_t p = 0; p < u.passes.size(); ++p)
    n += u.passes[p].kind == PassSite::Kind::Work && u.passes[p].run >= 0 && u.labels.passes[p].rfind(kind + "#", 0) == 0;
  return n;
}

// Odd band rows are refused. A node whose height is not a multiple of its quantum is refused at sizing, by name, on
// every class; a band the bytes rule would make odd (5 rows) is rounded down to the quantum (4), so no rectangle of the
// NV12 stage starts or ends on an odd row.
TEST(RowQuantum, OddBandRowsAreRefused) {
  for (DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    QuantumRuns w(cls);
    w.height = 63;
    const Graph g = chain(*w.snapshot(), {{"t.rpic", reach(0)}, {"t.nv12", reach(0)}});
    const ResolvedPreset pr = w.preset({{"dispatch_ns", 25'000'000}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    const Instantiated in = instantiate(w.context(g, p.canonical, *p.plan, pr, res));
    ASSERT_FALSE(in.instance) << gpu::className(cls) << "\n" << in.instance->print();
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::Unsizable) << in.error;
    EXPECT_EQ(in.refusal->node, node_of(p, "t.nv12")) << in.error;
    EXPECT_NE(in.error.find("(t.nv12), implementation 't.nv12' cannot be sized: its height of 63 rows is not a multiple "
                            "of its row quantum of 2 (Fragment::row_quantum)"),
              std::string::npos)
        << in.error;
  }
  // At 64 wide: 1,024 bytes a row of t.rgba32 and 96 of t.nv12, so 5,600 bytes make 5 rows by bytes, and the band is 4.
  QuantumRuns w;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rpic", reach(0)}, {"t.nv12", reach(0)}}), {{"band_bytes", 5600}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
  EXPECT_EQ(u.runs[0].band_rows, 4u) << m->instance().print();
  EXPECT_EQ(u.runs[0].bands, 16u);
  EXPECT_EQ(u.runs[0].quanta, (std::vector<std::uint32_t>{1, 2}));
  EXPECT_EQ(off_quantum(u, "t.nv12", 2), "") << m->instance().print();
  EXPECT_EQ(passes_of(u, "t.nv12"), 16u);
  EXPECT_EQ(rows_hold(u), "");
  EXPECT_EQ(check_unit(u, w.cls), "");
}

// A reach-1 blur ahead of an NV12 stage: the blur lags 1 row, so the NV12 stage's lag, 1 + its reach of 0, rounds up
// to 2, and every rectangle of it starts and ends on an even row; every row is still written once and read after it is.
TEST(RowQuantum, AReachOneBlurAheadOfAnNv12StageStaysAligned) {
  QuantumRuns w;
  // 64 wide: t.rgba32 1,024, t.rgba16 512 and t.nv12 96 bytes a row: 1,632 a row, so 13,056 bytes make bands of 8.
  const auto m = make(w, chain(*w.snapshot(), {{"t.rpic", reach(0)}, {"t.blur", radius(0.3f)}, {"t.nv12", reach(0)}}),
                      {{"band_bytes", 13056}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
  const RunSite& x = u.runs[0];
  EXPECT_EQ(x.reaches, (std::vector<std::uint32_t>{0, 1, 0}));
  EXPECT_EQ(x.lags, (std::vector<std::uint32_t>{0, 1, 2})) << "without the quantum the NV12 stage lags 1, on odd rows";
  EXPECT_EQ(x.quanta, (std::vector<std::uint32_t>{1, 1, 2}));
  EXPECT_EQ(x.band_rows, 8u);
  EXPECT_EQ(off_quantum(u, "t.nv12", 2), "") << m->instance().print();
  // The first band: the NV12 stage on [0, 6); the last carries it from 54 to the raster's end.
  const std::vector<std::array<std::uint32_t, 3>> nv = bands_of(u, "t.nv12");
  ASSERT_FALSE(nv.empty());
  EXPECT_EQ(nv.front(), (std::array<std::uint32_t, 3>{0, 0, 6}));
  EXPECT_EQ(nv.back(), (std::array<std::uint32_t, 3>{7, 54, 10}));
  EXPECT_EQ(rows_hold(u), "");
  EXPECT_EQ(check_unit(u, w.cls), "");
  EXPECT_NE(m->instance().print().find(" lag 2 quantum 2)"), std::string::npos) << m->instance().print();
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(m->instance(), m->ctx, &e);
  ASSERT_FALSE(out.empty()) << e;
  EXPECT_EQ(all_completed(out), "");
  run.release();
}

// 4K NV12 on vulkan_core at the class's band_bytes (16 MiB): a 16-byte picture and its NV12 frame hold 3,840 x 17.5 =
// 67,200 bytes a row, so the bytes rule gives 249 rows, odd, and the quantum makes the band 248: 9 bands, the last 176.
TEST(RowQuantum, FourKNv12OnVulkanGets248Rows) {
  QuantumRuns w;
  w.width = 3840, w.height = 2160;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rpic", reach(0)}, {"t.nv12", reach(0)}}));
  ASSERT_TRUE(m->in.instance);
  ASSERT_EQ(m->pr.tuning("band_bytes"), std::uint64_t(16) << 20);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
  EXPECT_EQ(u.runs[0].band_rows, 248u);
  EXPECT_EQ(u.runs[0].bands, 9u);
  EXPECT_EQ(off_quantum(u, "t.nv12", 2), "");
  EXPECT_EQ(rows_hold(u), "");
}

// Mixed quanta: 4 and 6 make a run's quantum of 12, larger than either. At 24 rows, the second stage reaching 1 row,
// and a time limit of 9 us (8 rows of the first stage, 6 of the second, both under 12), the band is the floor of 12
// rows; the second stage's lag of 1 rounds up to 6; and each band's rectangle of each stage, the last one carried to
// the raster's end included, is cut again at its time rule into dispatches that start and end on its own quantum.
TEST(RowQuantum, MixedQuantaTakeTheirLeastCommonMultipleAndATimeLimitedLastBandStaysAligned) {
  QuantumRuns w;
  w.height = 24;
  const auto m = make(w, chain(*w.snapshot(), {{"t.rq4", reach(0)}, {"t.rq6", reach(1)}}),
                      {{"band_bytes", std::uint64_t(1) << 30}, {"dispatch_ns", 9'000}});
  ASSERT_TRUE(m->in.instance);
  const Unit& u = frame_unit(*m);
  ASSERT_EQ(u.runs.size(), 1u) << m->instance().print();
  const RunSite& x = u.runs[0];
  EXPECT_NE(x.run, RunSite::kAlone);
  EXPECT_EQ(x.quanta, (std::vector<std::uint32_t>{4, 6}));
  EXPECT_EQ(x.cut_rows, (std::vector<std::uint32_t>{8, 6}));
  EXPECT_EQ(x.lags, (std::vector<std::uint32_t>{0, 6}));
  EXPECT_EQ(x.band_rows, 12u) << "the floor of the run's quantum, above both stages' time rules";
  EXPECT_EQ(x.bands, 2u);
  EXPECT_EQ(off_quantum(u, "t.rq4", 4), "") << m->instance().print();
  EXPECT_EQ(off_quantum(u, "t.rq6", 6), "") << m->instance().print();
  EXPECT_EQ(bands_of(u, "t.rq4"), (std::vector<std::array<std::uint32_t, 3>>{{0, 0, 8}, {0, 8, 4}, {1, 12, 8}, {1, 20, 4}}));
  EXPECT_EQ(bands_of(u, "t.rq6"), (std::vector<std::array<std::uint32_t, 3>>{{0, 0, 6}, {1, 6, 6}, {1, 12, 6}, {1, 18, 6}}))
      << "the last band carries the second stage from 6 to the raster's end, in dispatches of 6";
  for (const PassSite& s : u.passes)
    if (s.kind == PassSite::Kind::Work && s.run >= 0) EXPECT_LE(s.estimate_ps, us(9));
  EXPECT_EQ(rows_hold(u), "");
  EXPECT_EQ(check_unit(u, w.cls), "");
}

// The time rule's rows per dispatch are whole quanta, at least one: 1 us + 1 us a row within 6 us is 5 rows, so 4; and
// a quantum above the bound (3 us against 2.5) is one over-bound chunk of 2 rows, counted per chunk emitted. (t.fill's
// and t.encode's whole passes, 12 us at their placeholder, are over both bounds: one over-bound chunk each, in both.)
TEST(RowQuantum, TheTimeRulesRowsPerDispatchAreWholeQuantaAndAQuantumAboveTheBoundIsOverBound) {
  QuantumRuns w;
  const auto within = make(w, chain(*w.snapshot(), {{"t.nv12", reach(0)}}), {{"band_bytes", 0}, {"dispatch_ns", 6'000}});
  ASSERT_TRUE(within->in.instance);
  const Unit& u = frame_unit(*within);
  ASSERT_EQ(u.runs.size(), 1u) << within->instance().print();
  EXPECT_EQ(u.runs[0].run, RunSite::kAlone);
  EXPECT_EQ(u.runs[0].band_rows, 4u);
  EXPECT_EQ(u.runs[0].bands, 16u);
  EXPECT_EQ(off_quantum(u, "t.nv12", 2), "");
  // A Work pass of t.nv12 over the bound at its finest chunk (PassCut::over), in the unit of `m`.
  const auto nv12_over = [](const Made& m) {
    std::size_t n = 0;
    const Unit& x = frame_unit(m);
    for (std::size_t p = 0; p < x.passes.size(); ++p)
      if (x.passes[p].kind == PassSite::Kind::Work && x.labels.passes[p].rfind("t.nv12#", 0) == 0)
        n += m.instance().works[x.passes[p].work].cuts[x.passes[p].tmpl].over;
    return n;
  };
  EXPECT_EQ(nv12_over(*within), 0u);
  const auto over = make(w, chain(*w.snapshot(), {{"t.nv12", reach(0)}}), {{"band_bytes", 0}, {"dispatch_ns", 2'500}});
  ASSERT_TRUE(over->in.instance);
  const Unit& v = frame_unit(*over);
  ASSERT_EQ(v.runs.size(), 1u) << over->instance().print();
  EXPECT_EQ(v.runs[0].band_rows, 2u);
  EXPECT_EQ(v.runs[0].bands, 32u);
  EXPECT_EQ(off_quantum(v, "t.nv12", 2), "");
  EXPECT_EQ(nv12_over(*over), 32u) << over->instance().print();
  EXPECT_EQ(over->instance().over_bound_chunks, within->instance().over_bound_chunks + 32) << over->instance().print();
  bool named = false;
  for (const std::string& r : over->instance().reports)
    named |= r.find("over-bound chunk: kind 't.nv12'") != std::string::npos && r.find(": 2 rows a chunk") != std::string::npos;
  EXPECT_TRUE(named) << over->instance().print();
  EXPECT_EQ(rows_hold(v), "");
}

// A row quantum on a node that writes Records is refused when lowered, by name and typed Defect: a table has no rows, so
// it would take no effect at an even height and refuse an odd one. The same kind at the default quantum lowers.
TEST(RowQuantum, AQuantumOnANodeThatWritesRecordsIsRefusedByName) {
  RecordRuns w;
  NodeKind make;
  make.id = "t.rrec.q2";
  make.stage = Stage::Data;
  make.params = {u32("rows")};
  make.output = fixed(records());
  w.r.add_kind(std::move(make));
  Implementation i = impl("t.rrec.q2", "t.rrec.q2", "", {"t.rrows", "", {}}, [](std::span<const NodeShape> s, const PlanContext& c) {
    Fragment f = generic(s, c);
    f.row_quantum = 2;
    return f;
  });
  i.exec.regional = true;
  i.exec.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(c.nodes[0]->params[0].u) * 16}};
  };
  add(w.r, std::move(i));
  line(w.r, "t.rrec.q2", {"t.rrec.q2"});
  const auto graph = [&](const std::string& table) {
    GraphBuilder b(*w.snapshot());
    const NodeRef use = b.add("t.rrec.use", {}, {{Input::of(b.add("t.fill", den1()))}, {Input::of(b.add(table, {Value::u32(37)}))}});
    b.picture(use);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(use)}}));
    return built(b.build());
  };
  const Graph g = graph("t.rrec.q2");
  const Planned p = plan_of(g, w.preset(), w.r);
  defect_at(p, node_of(p, "t.rrec.q2"), "t.rrec.q2");
  EXPECT_NE(p.error.find("(t.rrec.q2), implementation 't.rrec.q2': it declares a row quantum of 2 "
                         "(Fragment::row_quantum), and it writes Records"),
            std::string::npos)
      << p.error;
  const Graph plain = graph("t.rrec.make");
  const Planned ok = plan_of(plain, w.preset(), w.r);
  EXPECT_TRUE(ok.plan) << ok.error;
}

// Quantum-free plans keep their hashes: a quantum of 1 is printed nowhere, so a plan with none prints and hashes as it
// did before the field (the plan probe checks that against the base's own outputs); one other than 1 is printed once
// per fragment declaring it, and only there. A quantum of 0, or one other than 1 on an implementation that is not
// regional, is refused when lowered, by name.
TEST(RowQuantum, QuantumFreePlansKeepTheirHashes) {
  // A plan both revisions hold, pinned at 992fb32f1 (before the field), so drift of the print elsewhere fails too.
  // Re-pinned when `abreast_bytes` joined the tuning that a plan prints.
  for (const auto& [cls, hex] : {std::pair{DeviceClass::VulkanCore, "ae5cf977f51dad2896d5925daaed152d4c0985474edf84d34ebcdec08f0fef26"}, std::pair{DeviceClass::AppleTile, "405fc5de679778a3e10b0568ff33bf847574a35ab2a49dd1ce6715c3dcb5ad95"}}) {
    Runs r(cls);
    const Graph g = chain(*r.snapshot(), {{"t.blur", radius(1)}, {"t.tint", tint(0.3f)}});
    const Planned q = plan_of(g, r.preset(), r.r);
    ASSERT_TRUE(q.plan) << q.error;
    EXPECT_EQ(q.plan->hash().hex(), hex) << gpu::className(cls) << "\n" << q.plan->print();
  }
  QuantumRuns w;
  const Graph plain = chain(*w.snapshot(), {{"t.rpic", reach(0)}, {"t.blur", radius(1)}, {"t.tint", tint(0.3f)}});
  const Planned a = plan_of(plain, w.preset(), w.r);
  ASSERT_TRUE(a.plan) << a.error;
  EXPECT_EQ(a.plan->print().find("quantum"), std::string::npos) << a.plan->print();
  const auto inst = make(w, chain(*w.snapshot(), {{"t.rpic", reach(0)}, {"t.blur", radius(1)}, {"t.tint", tint(0.3f)}}),
                         {{"band_bytes", 4096}});
  ASSERT_TRUE(inst->in.instance);
  ASSERT_FALSE(frame_unit(*inst).runs.empty());
  EXPECT_EQ(inst->instance().print().find("quantum"), std::string::npos) << inst->instance().print();
  const Graph with = chain(*w.snapshot(), {{"t.rpic", reach(0)}, {"t.nv12", reach(0)}});
  const Planned b = plan_of(with, w.preset(), w.r);
  ASSERT_TRUE(b.plan) << b.error;
  const std::string printed = b.plan->print();
  std::size_t lines = 0;
  for (std::size_t at = printed.find("row-quantum"); at != std::string::npos; at = printed.find("row-quantum", at + 1))
    ++lines;
  EXPECT_EQ(lines, 1u) << printed;
  EXPECT_NE(printed.find("    row-quantum 2\n"), std::string::npos) << printed;
  // Refused when lowered: a quantum of 0, and one of 2 on an implementation that is not regional.
  for (const auto& [id, regional, q, what] :
       {std::tuple{"t.q0", true, 0u, "declares a row quantum of 0 (Fragment::row_quantum)"},
        std::tuple{"t.q2.whole", false, 2u, "declares a row quantum of 2 (Fragment::row_quantum), and its implementation is not regional"}}) {
    QuantumRuns z;
    z.r.add_kind(reaching(id));
    Implementation i = impl(id, id, "", {"t.rgba16", "", {}}, [q](std::span<const NodeShape> s, const PlanContext& c) {
      Fragment f = generic(s, c);
      f.row_quantum = q;
      return f;
    });
    i.exec.regional = regional;
    add(z.r, std::move(i));
    line(z.r, id, {id});
    const Graph g = chain(*z.snapshot(), {{id, reach(0)}});
    const Planned p = plan_of(g, z.preset(), z.r);
    EXPECT_FALSE(p.plan) << id;
    EXPECT_NE(p.error.find(what), std::string::npos) << p.error;
    EXPECT_NE(p.error.find(id), std::string::npos) << p.error;
  }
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

// Round the chunk, not its terms or its dispatches. The first dispatch costs 125 + 2 x 100 + 3 x 75
// + 4 x 50 = 750 fs. A second dispatch repeats only fixed and the last count, bringing it to 1075 fs.
TEST(PassCutEstimate, FemtosecondsAreSummedBeforeCeilingToPicoseconds) {
  using palladion::graph::Cost;
  using palladion::graph::PassCut;
  PassCut c;
  c.axis = PassCut::Axis::Own;
  c.fixed = Cost::Fs::fs(125);
  c.unit = Cost::Fs::fs(100);
  c.dispatches = 2;
  c.terms = {{Cost::Fs::fs(75), 3, 3, false}, {Cost::Fs::fs(50), 4, 4, true}};
  EXPECT_EQ(c.single(2), 1u);
  EXPECT_EQ(c.at(2), 2u);
  c.swept = {{}, {true, 1, 1}};
  c.provisional = PassCut::Provisional{Cost::Fs::fs(600), Cost::Fs::fs(400), {{Cost::Fs::fs(1), 3, 3, false}, {{}, 4, 4, true}}};
  EXPECT_EQ(c.at(2), 3u) << "2003 fs outside the swept range";
  // More than 64 bits in fs is not yet saturation in ps.
  c = PassCut{};
  c.fixed = Cost::Fs::fs(std::numeric_limits<std::uint64_t>::max());
  c.dispatches = 100;
  EXPECT_EQ(c.at(1), 1'844'674'407'370'955'162ull);
}

// A flagged count's charge times the declared dispatches saturates at the largest estimate before it can wrap: four
// dispatches of a 2^63 x 2^63 term is 2^128 fs, which an unsaturated 128-bit product wraps to 0.
TEST(PassCutEstimate, AFlaggedCountTimesItsDispatchesSaturates) {
  using palladion::graph::Cost;
  palladion::graph::PassCut c;
  c.dispatches = 4;
  c.terms.push_back({Cost::Fs::fs(std::uint64_t(1) << 63), std::uint64_t(1) << 63, std::uint64_t(1) << 63, true});
  EXPECT_EQ(c.at(1), std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(c.single(1), std::numeric_limits<std::uint64_t>::max());
  c.terms.back().per_dispatch = false;
  EXPECT_EQ(c.at(1), std::numeric_limits<std::uint64_t>::max());
  // Several saturated terms summed stay saturated.
  c.terms.push_back(c.terms.back());
  c.terms.back().per_dispatch = true;
  c.fixed = Cost::Fs::fs(std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(c.at(1), std::numeric_limits<std::uint64_t>::max());
}
