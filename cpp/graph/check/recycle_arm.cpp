// graph-check's recycle arm (C12 N3, Fragment::recyclable; arms.h): the recycling row's GPU cells (recycle_cells.h) on
// real kernels (shaders/graph/recycle.slang, kinds.cpp's register_recycle), recycled against staged, byte for byte,
// through every retry an overflow asks for.
#include "arms.h"
#include "frame_admit.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <mutex>
#include <set>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"

namespace palladion::graph::check {

namespace {

constexpr std::uint32_t kRecycleW = 64, kRecycleH = 64;
constexpr std::uint32_t kMaxAttempts = 4;

/// The cell's frame: `steps` views (g.rview, or g.rview.cut for a cut cell; the view of step `overflow` asking for
/// `demand` store records), folded (g.rfold, g.rfold.acc, or g.rfold.4 and .8 for a cell's batch), then g.rsep and two g.rpost, encoded.
BuildResult recycle_graph(const RegistrySnapshot& r, const recycle::Cell& c, int overflow, std::uint32_t demand) {
  GraphBuilder b(r);
  std::vector<Input> views;
  for (std::uint32_t k = 0; k < c.steps; ++k)
    views.push_back(Input::of(b.add(c.cut ? "g.rview.cut" : "g.rview",
                                     {Value::u32(k), Value::u32(int(k) == overflow ? demand : 0)})));
  NodeRef last = b.add(c.accumulate ? "g.rfold.acc" : c.batch > 1 ? "g.rfold." + std::to_string(c.batch) : "g.rfold", {},
                       {views});
  last = b.add("g.rsep", {Value::f32(0.5f)}, {{Input::of(last)}});
  for (std::uint32_t k = 0; k < 2; ++k) last = b.add("g.rpost", {Value::f32(1.0f + float(k))}, {{Input::of(last)}});
  b.picture(last);
  b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(last)}}));
  return b.build();
}

std::optional<ResolvedPreset> recycle_preset(const RegistrySnapshot& r, const gpu::Device& d, const recycle::Cell& c,
                                             std::string* error) {
  std::optional<schema::PresetT> p = builtin_preset("preview", r);
  if (!p) {
    *error = "no built-in preset 'preview'";
    return std::nullopt;
  }
  p->settings->output_width = kRecycleW;
  p->settings->output_height = kRecycleH;
  p->settings->shutter_steps = c.steps;
  std::vector<std::pair<std::string, std::uint64_t>> tuning{{"lists_per_frame", c.lists}, {"stream_steps", c.stream}};
  tuning.push_back({"band_bytes", recycle::band_bytes(c.banded)});
  if (c.dispatch_ns) tuning.push_back({"dispatch_ns", c.dispatch_ns});
  for (const auto& [name, value] : tuning) {
    auto e = std::make_unique<schema::TuningEntryT>();
    e->name = name;
    e->value = value;
    p->tuning->entries.push_back(std::move(e));
  }
  return resolve_preset(*p, r, d.deviceClass(), d.facts(), error);
}

/// The cell folded a view a pass (g.rfold), which a fold of several must equal: other kernels, the same sums in the same
/// order.
recycle::Cell one_at_a_time(recycle::Cell c) {
  c.batch = 1;
  return c;
}

}  // namespace

Exec recycle_exec(const Exec& base, bool declare, std::string* error, RecycleReads reads, bool shared) {
  Registry reg(*(base.registry ? base.registry : world()));
  register_recycle(reg, declare, reads, shared);
  Exec ex = base;
  ex.registry = reg.freeze();
  ex.pipelines = Pipelines::warm(*ex.registry, *base.device, base.pipelines.get(), error);
  return ex;
}

Recycled recycle_run(const Exec& ex, const recycle::Cell& cell, int overflow, const RecycleHook& hook,
                     const std::function<void(std::vector<UnitOutcome>&)>& before_retry) {
  Recycled out;
  gpu::Device& dev = *ex.device;
  const std::shared_ptr<const RegistrySnapshot> snapshot = ex.registry ? ex.registry : world();
  const RegistrySnapshot& r = *snapshot;
  const auto fail = [&](std::string m) {
    out.error = cell.name() + ": " + std::move(m);
    return out;
  };
  const std::uint32_t demand = kRecycleW * kRecycleH / 16 + 100;  // past the store's first size, kRecycleW * kRecycleH / 16
  BuildResult b = recycle_graph(r, cell, overflow, demand);
  if (!b.graph) return fail("the graph did not build: " + (b.errors.empty() ? std::string() : b.errors[0].to_string()));
  const Graph& graph = *b.graph;
  std::string e;
  std::optional<ResolvedPreset> pr = recycle_preset(r, dev, cell, &e);
  if (!pr) return fail("the preset did not resolve: " + e);
  const Canonical canon = canonical(graph);
  const Lowered lowered = lower(canon.shape, *pr, r);
  if (!lowered.plan) return fail("not lowered: " + lowered.error);
  const Plan& plan = *lowered.plan;
  LocalResolver resolver(dev, dev.derivedBudget());
  resolver.policy = ex.policy, resolver.own_unit = ex.own_unit;
  CheckFrame frame_data{kRecycleW, kRecycleH};
  InstanceContext ctx;
  ctx.graph = &graph;
  ctx.canonical = &canon;
  ctx.plan = &plan;
  ctx.registry = snapshot;
  ctx.pipelines = ex.pipelines;
  ctx.device = &dev;
  ctx.preset = &*pr;
  ctx.resolver = &resolver;
  ctx.frame = &frame_data;
  ctx.reuse_scratch = ex.reuse_scratch;
  ctx.placed_by_lifetime = ex.placed_by_lifetime;
  ctx.lifetime_fill = ex.lifetime_fill;

  // Every frame admitted is let go once the run is over, after its last submission completed (each is waited on).
  std::vector<std::shared_ptr<gpu::Frame>> admitted;
  struct Release {
    std::vector<std::shared_ptr<gpu::Frame>>& frames;
    ~Release() {
      std::set<gpu::Frame*> done;
      for (const auto& f : frames)
        if (f && done.insert(f.get()).second) f->release();
    }
  } release{admitted};
  // The frames the arm holds in the root besides `self` while a request of `self`'s waits: every one admitted so far,
  // until the run is over (frame_admit.h, HeldOthers).
  const auto others = [&](const gpu::Frame* self) {
    HeldOthers h;
    std::set<const gpu::Frame*> seen{self};
    for (const auto& f : admitted)
      if (f && seen.insert(f.get()).second) ++h.frames, h.bytes += f->reserved();
    return h;
  };

  std::deque<Instantiated> made;  // every attempt's instance, kept while a later one continues its frames
  made.push_back(instantiate(ctx));
  std::vector<std::shared_ptr<gpu::Frame>> frames;  // per unit of the last attempt
  for (std::uint32_t attempt = 0;; ++attempt) {
    if (!made.back().instance) return fail("attempt " + std::to_string(attempt) + " not instantiated: " + made.back().error);
    const Instance& I = *made.back().instance;
    std::vector<UnitOutcome> outcomes(I.units.size());
    std::vector<std::shared_ptr<gpu::Frame>> next(I.units.size());
    bool again = false;
    for (std::uint32_t ui = 0; ui < I.units.size(); ++ui) {
      const Unit& u = I.units[ui];
      const std::string where = "attempt " + std::to_string(attempt) + " unit " + std::to_string(ui) + ": ";
      std::shared_ptr<gpu::Frame> frame;
      if (u.continues && *u.continues < frames.size()) frame = frames[*u.continues];
      if (frame) {
        // A retry's graph binds while the frame still holds what the previous recording kept: grow first, waiting while
        // the growth waits (frame_admit.h, growWaiting).
        if (const std::uint64_t more = growth(u, *frame); more) {
          const Grown g = growWaiting(dev, frame, 0, more, where + "the continued frame", others(frame.get()));
          if (!g.granted) return fail(g.error);
        }
      } else {
        // Any frame may be continued by a later attempt with what its recording kept, which a readmission would lose:
        // every one is admitted without loans from the start (Reservation::noLoan), so its record never meets its own
        // loan (OwnEvent(LoansEnd)), and recordWaiting is given no readmission.
        gpu::Reservation r = u.reservation;
        r.noLoan = true;
        Admitted adm = admitWaiting(dev, dev.frameBudget(), r, where + "the unit", others(nullptr));
        if (!adm.frame) return fail(adm.error);
        frame = adm.frame;
        admitted.push_back(frame);
      }
      next[ui] = frame;
      // Its stream regions wait for room as its record does; with no readmission (an admission without loans), a
      // LoansEnd is a contract violation (frame_admit.h, prepareWaiting).
      const PrepareUnit unit{&I, ui, &ctx};
      if (const Prepared p = prepareWaiting(dev, frame, unit, where + "the unit", nullptr, others(frame.get()));
          !p.prepared)
        return fail(p.error);
      // The output root's pieces, in part order, where the frame unit holds them.
      std::vector<std::uint32_t> root;
      if (u.kind == Unit::Kind::Frame)
        for (const Root& rt : plan.roots) {
          if (rt.kind != RootKind::Output) continue;
          std::vector<std::pair<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t>> found;
          for (std::uint32_t s = 0; s < u.slots.size(); ++s)
            if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.slots[s].index == *plan.nodes[rt.node].main)
              found.push_back({{u.slots[s].component, u.slots[s].part}, s});
          std::sort(found.begin(), found.end());
          for (const auto& f : found) root.push_back(f.second);
        }
      Recorded recorded = recordWaiting(dev, frame, u.graph, u.bindings, u.labels, where + "the unit", nullptr,
                                        others(frame.get()));
      if (!recorded.rec) return fail(recorded.error);
      std::shared_ptr<gpu::Recording> rec = std::move(recorded.rec);
      UnitOutcome& o = outcomes[ui];
      o.assign(u.graph.segments.size(), SegmentOutcome{false, gpu::Outcome::Completed, {}});
      struct Taken {
        std::mutex m;
        std::vector<std::vector<std::uint8_t>> bytes;
      };
      auto taken = std::make_shared<Taken>();
      taken->bytes.resize(root.size());
      gpu::Recording* raw = rec.get();
      // Each segment: the test's hook (the trace device's kernels' writes), the judge, a rejection where it overflowed,
      // and the root's bytes once readable.
      rec->onSegment([&I, &o, &hook, taken, raw, root, ui, attempt](gpu::SegmentEvent& ev) {
        std::lock_guard<std::mutex> l(taken->m);
        SegmentOutcome& so = o[ev.segment()];
        so.outcome = ev.completion().outcome;
        if (so.outcome != gpu::Outcome::Completed) return;
        if (hook) hook(I, ui, ev.segment(), *raw, attempt);
        so.verdict = judge(I, ui, ev.segment(), *raw);
        if (so.verdict.reject) {
          ev.reject("overflowed");
          return;
        }
        for (std::size_t k = 0; k < root.size(); ++k) {
          if (!taken->bytes[k].empty()) continue;
          std::span<const std::byte> b = raw->readback(root[k]);
          taken->bytes[k].assign(reinterpret_cast<const std::uint8_t*>(b.data()),
                                 reinterpret_cast<const std::uint8_t*>(b.data()) + b.size());
        }
      });
      if (!record(I, ui, *rec, dev, ctx, &e)) {
        rec->drop();
        return fail(where + e);
      }
      // Segment by segment, each completed before the next is submitted; a segment that failed or overflowed ends the
      // unit's submissions (the recording dropped), as N4 ends them, and the attempt's outcomes go to the same retry()
      // the frame loop uses (below).
      for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
        const gpu::SegmentRef ref{rec, s};
        const gpu::Serial serial = dev.submit({&ref, 1});
        if (!serial) return fail(where + "segment " + std::to_string(s) + " was not submitted: " + rec->refusal());
        o[s].submitted = true;
        if (ex.settle) {
          ex.settle();
        } else {
          try {
            dev.wait(serial);
          } catch (const gpu::SubmissionFailed&) {  // a rejected segment: its verdict says so
          }
        }
        bool stop = false;
        {
          std::lock_guard<std::mutex> l(taken->m);
          stop = o[s].outcome != gpu::Outcome::Completed || o[s].verdict.retry;
        }
        if (stop) {
          if (s + 1 < u.graph.segments.size()) rec->drop();
          break;
        }
      }
      const std::optional<std::uint32_t> cut = cutoff(o);
      again |= bool(cut);
      if (u.kind == Unit::Kind::Frame) {
        out.recycling.push_back(u.recycling);
        out.cutoffs.push_back(cut);
        std::uint32_t joined = 0;
        for (const RunSite& x : u.runs) joined += x.works.size() > 1;
        out.joined.push_back(joined);
        out.needed.push_back(u.needed);
        out.units.push_back(std::uint32_t(I.units.size()));
        out.segments.push_back(std::uint32_t(u.graph.segments.size()));
        out.hosted.push_back(std::uint32_t(u.products.size()));
        std::uint32_t fills = 0, of_views = 0;
        for (std::size_t p = 0; p < u.passes.size(); ++p) {
          if (u.passes[p].kind != PassSite::Kind::LifetimeFill) continue;
          const SlotSite& s = u.slots[u.graph.uses[u.graph.passes[p].firstUse].slot];
          ++fills;
          of_views += s.role == SlotSite::Role::Product && !s.shadow && ctx.plan->products[s.index].form == kY10;
        }
        out.fills.push_back(fills);
        out.view_fills.push_back(of_views);
        if (!cut) {
          std::lock_guard<std::mutex> l(taken->m);
          out.picture.clear();
          for (const auto& part : taken->bytes) {
            if (part.empty()) return fail(where + "the output root's bytes were never readable");
            out.picture.insert(out.picture.end(), part.begin(), part.end());
          }
        }
      }
      rec.reset();
    }
    frames = std::move(next);
    if (!again) break;
    if (attempt + 1 >= kMaxAttempts) return fail("still overflowing after " + std::to_string(kMaxAttempts) + " attempts");
    if (before_retry) before_retry(outcomes);
    // The frame loop's own retry() (instance.h): the next instance from these outcomes, its cut units continuing their
    // frames with every demand as the new capacity.
    made.push_back(retry(I, outcomes, ctx));
  }
  return out;
}

void recycle_arm(const Exec& base, const RecycleHook& hook, bool force_off) {
  std::string error;
  const Exec recycled = recycle_exec(base, !force_off, &error);
  ASSERT_TRUE(recycled.pipelines) << error;
  const Exec staged = recycle_exec(base, false, &error);
  ASSERT_TRUE(staged.pipelines) << error;
  std::uint32_t ran = 0;
  std::vector<recycle::GpuCase> cells = recycle::gpu_subset();
  if (!force_off)
    for (const recycle::GpuCase& g : recycle::batch_cells()) cells.push_back(g);
  for (const recycle::GpuCase& g : cells) {
    if (g.cell.cls != base.device->deviceClass()) continue;
    ++ran;
    const std::string where = g.cell.name() + " overflow " + std::to_string(g.overflow);
    const Recycled a = recycle_run(recycled, g.cell, g.overflow, hook), b = recycle_run(staged, g.cell, g.overflow, hook);
    ASSERT_EQ(a.error, "") << where << ", recycled";
    ASSERT_EQ(b.error, "") << where << ", staged";
    // An overflow is retried once: the first attempt cut off at the view's judged segment, the second complete.
    const std::size_t attempts = g.overflow < 0 ? 1 : 2;
    EXPECT_EQ(a.recycling.size(), attempts) << where << ": the recycled run's attempts";
    EXPECT_EQ(b.recycling.size(), attempts) << where << ": the staged run's attempts";
    // One batch of a whole group is recycled for a grant alone (needed_arm), and nothing is stated here.
    const bool one = g.cell.batch >= g.cell.steps;
    for (std::size_t k = 0; k < a.recycling.size(); ++k) {
      if (one) {
        EXPECT_LE(a.recycling[k].views, 1u) << where << ", attempt " << k << ": one batch was recycled for no grant";
        continue;
      }
      EXPECT_EQ(a.recycling[k].views, g.cell.steps) << where << ", attempt " << k << ": recycling did not apply";
      EXPECT_EQ(a.recycling[k].groups, 1u) << where << ", attempt " << k << ": recycling's groups";
      if (!force_off) EXPECT_EQ(a.recycling[k].largest, g.cell.batch) << where << ", attempt " << k << ": the views it holds at a time";
      EXPECT_EQ(a.recycling[k].declined, "") << where << ", attempt " << k << ": recycling declined";
    }
    for (std::size_t k = 0; k < b.recycling.size(); ++k)
      EXPECT_EQ(b.recycling[k].views, 0u) << where << ", attempt " << k << ": the staged run recycled";
    // Banded, the two g.rpost nodes are one run; whole (band_bytes 0), no run joins two stages (the time rule may still
    // cut a regional stage into a run of one, RunSite::kAlone).
    for (const Recycled* x : {&a, &b})
      for (std::size_t k = 0; k < x->joined.size(); ++k) {
        if (g.cell.banded) EXPECT_GT(x->joined[k], 0u) << where << ", attempt " << k << ": the posts are not one run";
        else EXPECT_EQ(x->joined[k], 0u) << where << ", attempt " << k << ": a whole cell joins stages into a run";
      }
    ASSERT_EQ(a.picture.size(), std::size_t(kRecycleW) * kRecycleH * 16) << where;
    ASSERT_EQ(b.picture.size(), a.picture.size()) << where;
    if (!base.kernels) continue;  // the trace device runs no kernel: its bytes are whatever its memory held
    const auto at = std::mismatch(a.picture.begin(), a.picture.end(), b.picture.begin()).first;
    EXPECT_TRUE(at == a.picture.end()) << where << ": the recycled picture differs from the staged one at byte "
                                       << (at - a.picture.begin()) << " (" << differing(a.picture, b.picture)
                                       << " words)";
    if (g.cell.batch == 1) continue;
    const Recycled c = recycle_run(staged, one_at_a_time(g.cell), g.overflow, hook);
    ASSERT_EQ(c.error, "") << where << ", folded a view a pass";
    EXPECT_TRUE(b.picture == c.picture) << where << ": the picture differs from the fold's of a view a pass in "
                                        << differing(b.picture, c.picture) << " words";
  }
  EXPECT_GT(ran, 0u) << "no cell of class " << gpu::className(base.device->deviceClass());
}

void hosted_arm(const Exec& base, const RecycleHook& hook) {
  std::string error;
  const Exec kept = recycle_exec(base, false, &error);
  ASSERT_TRUE(kept.pipelines) << error;
  Exec hosted = recycle_exec(base, true, &error, RecycleReads::Whole, true);
  ASSERT_TRUE(hosted.pipelines) << error;
  hosted.own_unit = [](const ProductRequest&) { return false; };
  std::uint32_t ran = 0;
  std::vector<recycle::GpuCase> cells = recycle::gpu_subset();
  for (const recycle::GpuCase& g : recycle::batch_cells()) cells.push_back(g);
  for (const recycle::GpuCase& g : cells) {
    if (g.cell.cls != base.device->deviceClass()) continue;
    ++ran;
    const std::string where = g.cell.name() + " overflow " + std::to_string(g.overflow);
    const Recycled a = recycle_run(hosted, g.cell, g.overflow, hook), b = recycle_run(kept, g.cell, g.overflow, hook);
    ASSERT_EQ(a.error, "") << where << ", hosted";
    ASSERT_EQ(b.error, "") << where << ", kept";
    const std::size_t attempts = g.overflow < 0 ? 1 : 2;
    EXPECT_EQ(a.units, std::vector<std::uint32_t>(attempts, 1)) << where;
    EXPECT_EQ(a.segments, std::vector<std::uint32_t>(attempts, 1)) << where;
    EXPECT_EQ(a.hosted, std::vector<std::uint32_t>(attempts, g.cell.steps)) << where;
    EXPECT_EQ(b.hosted, std::vector<std::uint32_t>(attempts, 0)) << where;
    for (const Recycling& r : a.recycling) EXPECT_EQ(r.views, 0u) << where << ": a published view was recycled";
    ASSERT_EQ(a.picture.size(), std::size_t(kRecycleW) * kRecycleH * 16) << where;
    ASSERT_EQ(b.picture.size(), a.picture.size()) << where;
    if (base.kernels) EXPECT_EQ(differing(a.picture, b.picture), 0u) << where << ": hosted differs from kept";
  }
  EXPECT_GT(ran, 0u) << "no cell of class " << gpu::className(base.device->deviceClass());
}

void needed_arm(const Exec& base, const RecycleHook& hook) {
  std::string error;
  Exec whole = recycle_exec(base, true, &error, RecycleReads::Unstated);
  ASSERT_TRUE(whole.pipelines) << error;
  Exec honest = recycle_exec(base, true, &error, RecycleReads::Honest);
  ASSERT_TRUE(honest.pipelines) << error;
  Exec lying = recycle_exec(base, true, &error, RecycleReads::Lying);
  ASSERT_TRUE(lying.pipelines) << error;
  whole.lifetime_fill = 0;
  const auto inside = [](const Region& r, std::uint32_t x, std::uint32_t y) {
    return x >= r.x && x - r.x < r.width && y >= r.y && y - r.y < r.height;
  };
  std::uint32_t ran = 0;
  std::vector<recycle::GpuCase> cells = recycle::gpu_subset();
  for (const recycle::GpuCase& g : recycle::batch_cells()) cells.push_back(g);
  for (const recycle::GpuCase& g : cells) {
    if (g.cell.cls != base.device->deviceClass()) continue;
    ++ran;
    const std::string cell = g.cell.name() + " overflow " + std::to_string(g.overflow);
    const std::size_t attempts = g.overflow < 0 ? 1 : 2;
    const Recycled want = recycle_run(whole, g.cell, g.overflow, hook);
    ASSERT_EQ(want.error, "") << cell << ", nothing stated";
    ASSERT_EQ(want.picture.size(), std::size_t(kRecycleW) * kRecycleH * 16) << cell;
    if (g.cell.batch > 1) {
      const Recycled c = recycle_run(whole, one_at_a_time(g.cell), g.overflow, hook);
      ASSERT_EQ(c.error, "") << cell << ", folded a view a pass";
      if (base.kernels)
        EXPECT_TRUE(want.picture == c.picture) << cell << ": the picture differs from the fold's of a view a pass in "
                                               << differing(want.picture, c.picture) << " words";
    }
    for (const std::vector<NeededInput>& n : want.needed) EXPECT_TRUE(n.empty()) << cell << ": a reader that states nothing";
    // The pixels a lying fold reads of some step's view and does not state.
    std::vector<std::uint8_t> lied(std::size_t(kRecycleW) * kRecycleH);
    for (std::uint32_t k = 0; k < g.cell.steps; ++k)
      for (std::uint32_t i = 0; i < lied.size(); ++i)
        lied[i] |= inside(recycle_read(k, kRecycleW, kRecycleH), i % kRecycleW, i / kRecycleW) &&
                   !inside(recycle_stated(k, kRecycleW, kRecycleH), i % kRecycleW, i / kRecycleW);
    for (const bool lie : {false, true})
      for (const std::uint32_t fill : {0u, 1u, 2u}) {
        if (lie && !fill) continue;  // its bytes are undefined: nothing to ask
        const std::string where = cell + (lie ? ", a lying reader" : ", an honest reader") + ", fill " + std::to_string(fill);
        Exec& ex = lie ? lying : honest;
        ex.lifetime_fill = fill;
        const Recycled got = recycle_run(ex, g.cell, g.overflow, hook);
        ASSERT_EQ(got.error, "") << where;
        // Each attempt grants every view but one the fold states whole: step 0's, honestly.
        ASSERT_EQ(got.needed.size(), attempts) << where;
        for (std::size_t a = 0; a < attempts; ++a) {
          EXPECT_EQ(got.recycling[a].largest, g.cell.batch) << where << ", attempt " << a << ": " << got.recycling[a].declined;
          ASSERT_EQ(got.needed[a].size(), g.cell.steps) << where << ", attempt " << a;
          for (const NeededInput& n : got.needed[a]) {
            const bool all = !lie && n.element == 0;
            EXPECT_EQ(n.verdict, all ? NeededInput::Verdict::AnsweredWhole : NeededInput::Verdict::Granted)
                << where << ", attempt " << a << ", step " << n.element << ": " << name(n.verdict) << ": " << n.why;
            if (!all)
              EXPECT_EQ(n.region, lie ? recycle_stated(n.element, kRecycleW, kRecycleH)
                                      : recycle_read(n.element, kRecycleW, kRecycleH))
                  << where << ", attempt " << a << ", step " << n.element;
          }
          // The five slots of y10.v1, once for each view; but of one needed whole and alone in its slots, the four
          // textures.
          const std::uint32_t alone = g.cell.batch >= g.cell.steps && !lie;
          EXPECT_EQ(got.view_fills[a], fill ? 5 * g.cell.steps - alone : 0u) << where << ", attempt " << a;
          if (!fill) EXPECT_EQ(got.fills[a], 0u) << where << ", attempt " << a;
        }
        ASSERT_EQ(got.picture.size(), want.picture.size()) << where;
        if (!base.kernels) continue;  // the trace device runs no kernel: its bytes are whatever its memory held
        std::size_t missed = 0, stray = 0, expected = 0;
        for (std::size_t i = 0; i < lied.size(); ++i) {
          const bool differs = !std::equal(got.picture.begin() + std::ptrdiff_t(i * 16),
                                           got.picture.begin() + std::ptrdiff_t(i * 16 + 16),
                                           want.picture.begin() + std::ptrdiff_t(i * 16));
          expected += lie && lied[i];
          missed += lie && lied[i] && !differs;
          stray += differs && !(lie && lied[i]);
        }
        if (lie) EXPECT_GT(expected, 0u) << where;
        EXPECT_EQ(missed, 0u) << where << ": of " << expected
                              << " pixels read outside what was stated, these show the right picture: the fill does not "
                                 "catch the lie there";
        EXPECT_EQ(stray, 0u) << where << ": pixels read inside what was stated differ from the picture of views written "
                                         "whole";
      }
  }
  EXPECT_GT(ran, 0u) << "no cell of class " << gpu::className(base.device->deviceClass());
}

}  // namespace palladion::graph::check
