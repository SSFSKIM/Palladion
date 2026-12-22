// engine.overlay2d on the trace device (no GPU: nothing a kernel computes is checked here; that is the identity
// harness's, pld-overlay2d-check): its registration (D1), its fragment, sizes and CPU work (D6), its pushed block and
// declared uses, an empty section (D8), equal steps as one node (D7), the build once per section and the lease (D3),
// the refusals by name (D4, D6), and D12's two proofs that need no other lane.
#include <gtest/gtest.h>

#include <cstring>
#include <latch>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <tuple>

#include "capture.h"
#include "finest.h"
#include "frame_fixture.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion/shaders/pld_overlay2d_control_shaders.h"
#include "palladion/shaders/pld_overlay2d_shaders.h"

namespace palladion::render::overlay2d::test {
namespace {

using namespace graph;
using gpu::DeviceClass;

constexpr DeviceClass kClasses[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};

std::shared_ptr<const scene::FrameDescription> one_step(PathStore& res, std::uint32_t entity = 10) {
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(scene_draws(res, entity));
  return b.finish();
}

/// One frame run whole (instantiated, every unit recorded, submitted and completed) under a CounterScope of its own, as
/// the loop charges one attempt. `published`: each overlay section's product key, where the frame publishes it.
struct Ran {
  regions::ProducerCounts counts;
  std::uint32_t resolves = 0;  // the overlay's resolve passes, a chunk each
};
Ran run_frame(FrameSetup& f, std::map<ir::Hash, ir::Hash>* published = nullptr) {
  Ran r;
  f.recorded->calls.clear();  // the fixture's log of dispatches is one recording's
  regions::CounterScope scope(&r.counts);
  const Instantiated in = instantiate(f.ic);
  EXPECT_TRUE(in.instance) << in.error;
  if (!in.instance) return r;
  std::vector<std::shared_ptr<gpu::Frame>> frames;
  for (std::uint32_t u = 0; u < in.instance->units.size(); ++u) {
    const Unit& unit = in.instance->units[u];
    r.resolves += std::uint32_t(overlay_passes(unit).size());
    if (published && unit.product)
      for (std::uint32_t w : unit.works)
        if (const Node& n = *in.instance->works[w].nodes.front(); n.kind->id == kKind)
          (*published)[n.params[0].hash] = in.instance->answers[*unit.product].key;
    const Recorded rec = record_unit(f, *in.instance, u);
    EXPECT_TRUE(rec.error.empty()) << rec.error;
    if (rec.frame) frames.push_back(rec.frame);
  }
  f.device.wait(f.device.mark());
  for (const auto& frame : frames) frame->release();
  return r;
}

/// The bytes the node's CPU work writes for a section.
std::uint64_t stream_bytes(const Section& s) { return s.words * 4 + s.paints * sizeof(tier0::Paint); }

TEST(Overlay2dNode, OneImplementationInGroupTier0WithTheLineOnEachClass) {
  const auto reg = registry();
  const Implementation* i = reg->implementation(kKind, kImplementation);
  ASSERT_NE(i, nullptr);
  EXPECT_EQ(i->group_id(), "tier0");
  EXPECT_EQ(i->classes, (std::vector<DeviceClass>{DeviceClass::AppleTile, DeviceClass::VulkanCore}));
  EXPECT_EQ(i->forms.main, regions::kOverlay);
  EXPECT_EQ(i->forms.ids, kIds);
  EXPECT_TRUE(i->forms.inputs.empty());
  EXPECT_EQ(reg->members(kKind, "tier0").size(), 1u);
  for (DeviceClass c : kClasses) {
    std::string e;
    auto p = builtin_preset("preview", *reg);
    ASSERT_TRUE(p);
    const auto pr = resolve_preset(*p, *reg, c, gpu::trace::factsFor(c), &e);
    ASSERT_TRUE(pr) << e;
    EXPECT_EQ(pr->group(kKind), "tier0");
  }
  // Built with today's contraction: the modules lack the noContract mark (D5, D14).
  for (const auto& m : i->exec.modules) EXPECT_FALSE(m->noContract) << m->id;
}

TEST(Overlay2dNode, TheOverlayFormIsTheCompositesAndThePushedBlockIs96Bytes) {
  Registry with_composite, alone;
  register_today_kinds(with_composite);
  register_engine_forms(with_composite);
  regions::register_composite(with_composite);
  ensure_overlay_form(alone);
  ASSERT_NE(alone.form(regions::kOverlay), nullptr);
  EXPECT_EQ(*alone.form(regions::kOverlay), *with_composite.form(regions::kOverlay));
  EXPECT_NO_THROW(ensure_overlay_form(with_composite));
  for (auto [m, entries] :
       {std::pair{shaders::overlay2d_resolve(), std::vector<std::string>{"resolve_simple", "resolve_complex", "resolve_fused"}},
        std::pair{shaders::overlay2d_resolve_ids(),
                  std::vector<std::string>{"resolve_simple_entity", "resolve_complex_entity", "resolve_fused_entity"}}})
    for (const std::string& e : entries) {
      EXPECT_EQ(gpu::pushBytesOf(*m, e), sizeof(ResolvePush)) << e;
      EXPECT_EQ(gpu::groupThreadsOf(*m, e), 256u) << e;
    }
}

TEST(Overlay2dNode, RecordsWithItsDeclaredUsesAndTodaysPackedStreams) {
  PathStore res;
  const auto d = one_step(res);
  for (DeviceClass c : kClasses)
    for (bool ids : {false, true})
      for (bool finest : {false, true}) {
        SCOPED_TRACE(std::string(c == DeviceClass::AppleTile ? "apple_tile" : "vulkan_core") + (ids ? " ids" : "") +
                     (finest ? " finest" : ""));
        auto dev = gpu::trace::TraceDevice::running(c);
        std::vector<std::pair<std::string, std::uint64_t>> tuning;
        if (finest) tuning.push_back(stand_in_bound());
        FrameSetup f(*dev, registry(finest ? finest_stand_in() : Options{}), d, std::cref(res), ids, Answer::Keep, 1, 160,
                     90, tuning);
        ASSERT_TRUE(f.error.empty()) << f.error;
        const Instantiated in = instantiate(f.ic);
        ASSERT_TRUE(in.instance) << in.error;
        ASSERT_EQ(in.instance->units.size(), 1u);
        const Unit& u = in.instance->units[0];
        const FrameData& data = *f.data;
        const Section* sec = data.find(d->overlay[0]->hash);
        ASSERT_NE(sec, nullptr);
        ASSERT_TRUE(sec->error.empty()) << sec->error;
        // Production: on apple_tile the chunks its row's estimate gives under the class default (finest.h, the
        // lowering's arithmetic), one pass uncut on vulkan_core; forced to the finest chunk: one pass per workgroup of
        // both lists.
        const auto ps = overlay_passes(u);
        const std::size_t production =
            c == DeviceClass::AppleTile ? std::size_t(cut_of(*declared_cost(cost_rows(), c), sec->work,
                                                             graph::kAppleTileDispatchNs * 1000).chunks)
                                        : 1u;
        ASSERT_EQ(ps.size(), finest ? std::size_t(sec->work.simple.groups) + sec->work.complex.groups : production)
            << in.instance->print();
        // The declared uses: words and paints read, the product (and the ids) written whole by the first pass, and
        // kept by every later chunk (N3 records its Write as a ReadWrite).
        std::vector<gpu::SlotDecl> slots;
        for (std::size_t q = 0; q < ps.size(); ++q) {
          const gpu::PassDecl& pass = u.graph.passes[ps[q]];
          EXPECT_EQ(pass.kind, gpu::PassKind::Compute);
          ASSERT_EQ(pass.useCount, ids ? 4u : 3u);
          for (std::uint32_t k = 0; k < pass.useCount; ++k) {
            const gpu::UseDecl& use = u.graph.uses[pass.firstUse + k];
            if (q == 0) slots.push_back(u.graph.slots[use.slot]);
            EXPECT_EQ(use.access, k < 2 ? gpu::Access::Read : (q == 0 ? gpu::Access::Write : gpu::Access::ReadWrite))
                << q << " " << k;
            EXPECT_EQ(use.stages, gpu::kStageCompute);
            EXPECT_EQ(u.parts[pass.firstUse + k].parts, 0) << "a whole write or read";
          }
        }
        EXPECT_EQ(slots[0].memory, gpu::Memory::Stream);
        EXPECT_EQ(slots[1].memory, gpu::Memory::Stream);
        EXPECT_EQ(slots[0].bytes, sec->words * 4);
        EXPECT_EQ(slots[1].bytes, sec->paints * sizeof(tier0::Paint));
        EXPECT_EQ(slots[2].kind, gpu::SlotKind::Bytes);
        EXPECT_EQ(slots[2].bytes, 160u * 90u * 16u);
        if (ids) {
          EXPECT_EQ(slots[3].kind, gpu::SlotKind::Texture);
          EXPECT_EQ(slots[3].texture.format, gpu::Format::R32Uint);
          EXPECT_EQ(slots[3].texture.width, 160u);
          EXPECT_EQ(slots[3].texture.height, 90u);
        }
        Recorded r = record_unit(f, *in.instance, 0);
        ASSERT_TRUE(r.error.empty()) << r.error;
        // The stream regions hold today's packing (tiles, commands, data, simple, complex; the paints).
        std::vector<std::uint32_t> words(sec->words);
        std::vector<tier0::Paint> paints(sec->paints);
        pack(*sec, words, paints);
        // N2's Frame::StreamAnswer (#455): the region's bytes, empty exactly when refused.
        const auto w = r.frame->stream(slots[0].key, slots[0].bytes).bytes;
        const auto pt = r.frame->stream(slots[1].key, slots[1].bytes).bytes;
        ASSERT_EQ(w.size(), slots[0].bytes);
        EXPECT_EQ(std::memcmp(w.data(), words.data(), words.size() * 4), 0);
        EXPECT_EQ(std::memcmp(pt.data(), paints.data(), paints.size() * sizeof(tier0::Paint)), 0);
        const gpu::Completion done = dev->wait(dev->mark());
        EXPECT_EQ(done.outcome, gpu::Outcome::Completed);
        EXPECT_EQ(dev->errorCount(), 0u);
        r.frame->release();
      }
}

TEST(Overlay2dNode, TheStepUniformsAreTodaysBasesForOneStep) {
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  ASSERT_TRUE(instantiate(f.ic).instance);
  const Section& s = *f.data->find(d->overlay[0]->hash);
  const tier0::StripBuffer& b = s.strips;
  const StepUniforms& u = s.uniforms;
  EXPECT_EQ(u.tile_base, 0u);
  EXPECT_EQ(u.cmd_base, b.tiles.size());
  EXPECT_EQ(u.data_base, b.tiles.size() + b.commands.size());
  EXPECT_EQ(u.simple_base, u.data_base + b.data.size());
  EXPECT_EQ(u.simple_n, b.simple.size());
  EXPECT_EQ(u.complex_base, u.simple_base + b.simple.size());
  EXPECT_EQ(u.complex_n, b.complex.size());
  EXPECT_EQ(u.paint_base, 0u);
  EXPECT_EQ(u.out_base, 0u);
  EXPECT_EQ(u.sample_bits, b.sample_bits);
  EXPECT_EQ(u.wide_w, 64u);
  EXPECT_EQ(u.width, 160u);
  EXPECT_FALSE(b.commands.empty());
  EXPECT_FALSE(b.complex.empty()) << "the fixture reaches the complex kernel";
}

// What one record call's dispatches cover, per list: (complex, first tile, tiles), read back from the pushed blocks.
struct Covered {
  bool complex;
  std::uint32_t base, n;
  bool operator==(const Covered&) const = default;
};
std::vector<Covered> covered(const Options::Dispatched& d) {
  std::vector<Covered> out;
  if (d.form != ResolveForm::Fused) {  // a separate or boundary call: its one list (the other's fields are the step's)
    out.push_back({d.complex, d.complex ? d.push.u.complex_base : d.push.u.simple_base,
                   d.complex ? d.push.u.complex_n : d.push.u.simple_n});
    return out;
  }
  if (d.push.u.simple_n) out.push_back({false, d.push.u.simple_base, d.push.u.simple_n});
  if (d.push.u.complex_n) out.push_back({true, d.push.u.complex_base, d.push.u.complex_n});
  return out;
}

// One dispatch call's grid holds exactly its groups: the fused entry's simple groups then its complex groups on the
// compact grid (fused_grid; bind.py's FUSED reads both back from the pushed lengths), or a separate call's one list on
// today's shape (65,535 a row).
void expect_grid(const Options::Dispatched& d, std::uint32_t tpg, const std::string& where) {
  std::uint64_t groups = 0;
  for (const Covered& c : covered(d)) groups += (std::uint64_t(c.n) + tpg - 1) / tpg;
  if (d.form == ResolveForm::Fused) {
    const Grid g = fused_grid(groups);
    EXPECT_EQ(d.x, g.x) << where;
    EXPECT_EQ(d.y, g.y) << where;
    return;
  }
  EXPECT_EQ(d.x, std::uint32_t(std::min<std::uint64_t>(groups, 65535))) << where;
  EXPECT_EQ(d.y, std::uint32_t((groups + 65534) / 65535)) << where;
}

TEST(Overlay2dNode, TheCutReachesTheDispatchCalls) {
  // At 1920x1080 the fixture's lists span several workgroups. Uncut (vulkan_core holds no bound by default): the whole
  // of both lists, in one fused dispatch (in the Separate arm, one per non-empty list). Forced to the finest chunk
  // through N3's lowering (the stand-in row and its bound): one workgroup's range per chunk, the list's base advancing
  // by it, covering the simple list then the complex list in order, one dispatch a chunk in either form (a workgroup
  // holds one list's tiles).
  PathStore res;
  const auto d = one_step(res);
  for (ResolveForm form : {ResolveForm::Fused, ResolveForm::Separate, ResolveForm::Boundary})
    for (bool finest : {false, true}) {
      SCOPED_TRACE(std::string(form_name(form)) + (finest ? ", finest" : ", uncut"));
      std::vector<Options::Dispatched> calls;
      Options o = finest ? finest_stand_in() : Options{};
      o.form = form;
      o.observe = [&](const Options::Dispatched& x) { calls.push_back(x); };
      auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
      std::vector<std::pair<std::string, std::uint64_t>> tuning;
      if (finest) tuning.push_back(stand_in_bound());
      FrameSetup f(*dev, registry(o), d, std::cref(res), true, Answer::Keep, 1, 1920, 1080, tuning);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      Recorded r = record_unit(f, *in.instance, 0);
      ASSERT_TRUE(r.error.empty()) << r.error;
      dev->wait(dev->mark());
      r.frame->release();
      const Section& s = *f.data->find(d->overlay[0]->hash);
      const std::uint32_t tpg = s.work.tiles_per_group;
      for (const Options::Dispatched& c : calls) {
        EXPECT_EQ(c.form, form);
        expect_grid(c, tpg, "pass " + std::to_string(c.pass));
      }
      for (bool complex : {false, true}) {
        const std::uint32_t base = complex ? s.uniforms.complex_base : s.uniforms.simple_base;
        const std::uint32_t tiles = complex ? s.uniforms.complex_n : s.uniforms.simple_n;
        std::vector<Covered> list;
        for (const Options::Dispatched& c : calls)
          for (const Covered& x : covered(c))
            if (x.complex == complex) list.push_back(x);
        if (!finest) {
          ASSERT_EQ(list.size(), tiles ? 1u : 0u) << complex;
          if (tiles) EXPECT_EQ(list[0], (Covered{complex, base, tiles}));
          continue;
        }
        ASSERT_GT(tiles, tpg) << "the fixture's " << (complex ? "complex" : "simple") << " list spans several workgroups";
        ASSERT_EQ(list.size(), (tiles + tpg - 1) / tpg);
        std::uint32_t next = base;
        for (std::size_t k = 0; k < list.size(); ++k) {
          EXPECT_EQ(list[k].base, next) << k;
          EXPECT_EQ(list[k].n, k + 1 < list.size() ? tpg : tiles - tpg * std::uint32_t(k)) << k;
          next += list[k].n;
        }
        EXPECT_EQ(next, base + tiles);
      }
      if (finest) {
        EXPECT_EQ(calls.size(), (s.uniforms.simple_n + tpg - 1) / tpg + (s.uniforms.complex_n + tpg - 1) / tpg);
        for (const Options::Dispatched& c : calls) EXPECT_EQ(c.x * c.y, 1u) << "one workgroup a chunk";
      } else {
        EXPECT_EQ(calls.size(), form == ResolveForm::Fused ? 1u : 2u);
      }
    }
}

// The encoder per site, on N3's over-count check (InstanceContext::count_dispatches, on in every FrameSetup, its count
// told through recorded_dispatches) and a cut straddling the list boundary: at 1920x1080 a fixture row of k groups a
// chunk, k not dividing the simple list's groups, puts one chunk across the boundary (the simple list's tail and the
// complex list's head). Under the fused form (production, declared 1) every chunk, the straddling one too, is one record
// call that N3 counted at exactly 1 (its Cost::dispatches) and that handed the encoder one dispatch, whose range decodes
// (the simple groups, then the complex groups of its pushed lists) to exactly its PassSite::chunk; the chunks are the
// cut asked for, k groups each but the last, built here from k; and every tile of both lists is covered once. Under the
// Separate comparison arm (declared 2, Provisional as M3's separate form, N3's rule not binding it) the straddling chunk
// records two dispatches and every other chunk one.
TEST(Overlay2dNode, EveryChunkIsOneDispatchOverItsSiteChunkAndAStraddlingChunkTooUnderTheCheck) {
  PathStore res;
  const auto d = one_step(res);
  const std::uint64_t bound_ps = kStandInBoundNs * 1000;
  for (DeviceClass cls : kClasses)
    for (ResolveForm form : {ResolveForm::Fused, ResolveForm::Separate}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + (form == ResolveForm::Fused ? " fused" : " separate"));
      std::uint32_t simple = 0, complex = 0, tpg = 0, simple_tiles = 0, complex_tiles = 0, simple_base = 0, complex_base = 0;
      {
        auto dev = gpu::trace::TraceDevice::running(cls);
        FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Keep, 1, 1920, 1080);
        ASSERT_TRUE(f.error.empty()) << f.error;
        const Instantiated in = instantiate(f.ic);  // sizes builds the section
        ASSERT_TRUE(in.instance) << in.error;
        const Section* sec = f.data->find(d->overlay[0]->hash);
        ASSERT_NE(sec, nullptr);
        simple = sec->work.simple.groups;
        complex = sec->work.complex.groups;
        tpg = sec->work.tiles_per_group;
        simple_tiles = sec->uniforms.simple_n;
        complex_tiles = sec->uniforms.complex_n;
        simple_base = sec->uniforms.simple_base;
        complex_base = sec->uniforms.complex_base;
      }
      ASSERT_GT(simple, 1u);
      ASSERT_GT(complex, 1u);
      std::uint32_t k = 2;
      while (simple % k == 0) ++k;
      ASSERT_LT(k, simple + complex) << "a chunk of k groups crosses the boundary and is not the whole";
      graph::Cost row;  // a fixture: k groups' estimate is the bound, k + 1 are over
      row.unit = graph::Cost::Fs::fs(bound_ps / k * 1000);
      Options o;
      o.form = form;
      o.costs = {{DeviceClass::AppleTile, row}, {DeviceClass::VulkanCore, row}};
      std::vector<Options::Dispatched> calls;
      o.observe = [&](const Options::Dispatched& x) { calls.push_back(x); };
      auto dev = gpu::trace::TraceDevice::running(cls);
      FrameSetup f(*dev, registry(o), d, std::cref(res), true, Answer::Keep, 1, 1920, 1080, {stand_in_bound()});
      ASSERT_TRUE(f.error.empty()) << f.error;
      ASSERT_TRUE(f.ic.count_dispatches);
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units[0];
      const std::vector<std::uint32_t> passes = overlay_passes(u);
      const std::uint64_t total = std::uint64_t(simple) + complex, n = (total + k - 1) / k;
      ASSERT_EQ(passes.size(), n);
      // The cut asked for, built from k: chunk i is [i k, min(total, (i + 1) k)), of n.
      std::vector<graph::Chunk> want, planned;
      for (std::uint64_t i = 0; i < n; ++i) want.push_back({i * k, std::min(total, (i + 1) * k), std::uint32_t(i), std::uint32_t(n)});
      for (std::uint32_t p : passes) planned.push_back(u.passes[p].chunk);
      EXPECT_EQ(planned, want) << "the plan's chunks are not the cut asked for";
      for (std::uint32_t p : passes) EXPECT_EQ(in.instance->works[u.passes[p].work].cuts[u.passes[p].tmpl].dispatches, form_dispatches(form));
      Recorded r = record_unit(f, *in.instance, 0);  // recorded against declared for every chunk (frame_fixture.h)
      ASSERT_TRUE(r.error.empty()) << r.error;
      dev->wait(dev->mark());
      r.frame->release();
      std::map<std::uint32_t, std::uint64_t> counted;
      for (const auto& [unit, p, m] : f.recorded->calls) counted[p] = m;
      std::map<std::uint32_t, std::vector<const Options::Dispatched*>> at;
      for (const Options::Dispatched& c : calls) at[c.pass].push_back(&c);
      std::uint32_t straddling = 0;
      std::vector<std::uint32_t> simple_seen(simple_tiles, 0), complex_seen(complex_tiles, 0);
      for (std::uint32_t p : passes) {
        const graph::Chunk& chunk = u.passes[p].chunk;
        const std::string where = "chunk " + std::to_string(chunk.index);
        const bool crosses = chunk.begin < simple && chunk.end > simple;
        straddling += crosses;
        ASSERT_EQ(counted.count(p), 1u) << where << ": not counted by N3's check";
        const std::size_t want_calls = form == ResolveForm::Fused ? 1 : crosses ? 2 : 1;
        EXPECT_EQ(counted[p], want_calls) << where << ": N3's count";
        ASSERT_EQ(at[p].size(), want_calls) << where << ": the encoder's calls at this site";
        // The calls' ranges decode to the site's chunk: its simple groups, then its complex groups, in order.
        std::uint64_t g = chunk.begin;
        for (const Options::Dispatched* c : at[p]) {
          EXPECT_EQ(c->chunk, chunk) << where;
          expect_grid(*c, tpg, where);
          for (const Covered& x : covered(*c)) {
            const std::uint32_t first = x.base - (x.complex ? complex_base : simple_base);  // the list's tile index
            EXPECT_EQ(first % tpg, 0u) << where << ": a range starts at a workgroup";
            EXPECT_EQ((x.complex ? simple : 0) + first / tpg, g) << where << (x.complex ? ": complex" : ": simple");
            g += (std::uint64_t(x.n) + tpg - 1) / tpg;
            std::vector<std::uint32_t>& seen = x.complex ? complex_seen : simple_seen;
            for (std::uint32_t t = first; t < first + x.n && t < seen.size(); ++t) ++seen[t];
          }
        }
        EXPECT_EQ(g, chunk.end) << where << ": the dispatches decode past or short of the site's chunk";
      }
      EXPECT_EQ(straddling, 1u) << "one chunk straddles the simple/complex boundary";
      for (std::uint32_t t = 0; t < simple_tiles; ++t) EXPECT_EQ(simple_seen[t], 1u) << "simple tile " << t;
      for (std::uint32_t t = 0; t < complex_tiles; ++t) EXPECT_EQ(complex_seen[t], 1u) << "complex tile " << t;
      for (const auto& [p, cs] : at) EXPECT_TRUE(std::find(passes.begin(), passes.end(), p) != passes.end()) << "a dispatch outside a resolve site";
    }
}

// apple_tile's row is the table's provisional figure (Cost::Provenance), and the plan's guard lists the resolve there;
// on vulkan_core, which holds no bound by default, it lists nothing. Test-only Costs default to Provisional too: the
// stand-in row (with its bound in the preset) and the prefill (a Cost of its own) are listed by name.
TEST(Overlay2dNode, ThePlansGuardListsTheResolvesProvisionalRowWhereTheBoundIsHeld) {
  PathStore res;
  const auto d = one_step(res);
  using Names = std::set<std::string>;
  // The node's listed passes (of its fragments with and without ids): those whose Cost is Provisional, and apart,
  // compute passes with no Cost at all (none of the node's, the test-only prefill included).
  const auto names = [](const graph::Plan& p, bool no_cost = false) {
    Names out;
    for (const graph::ProvisionalCost& c : p.provisional_costs())
      if (c.implementation == kImplementation && c.no_cost == no_cost) out.insert(c.name);
    return out;
  };
  const auto row = declared_cost(cost_rows(), DeviceClass::AppleTile);
  ASSERT_TRUE(row);
  EXPECT_EQ(row->provenance, graph::Cost::Provenance::Provisional);
  {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, registry(), d, std::cref(res));
    ASSERT_TRUE(f.error.empty()) << f.error;
    EXPECT_EQ(names(*f.plan), (Names{kResolvePass})) << "production's row on apple_tile";
    EXPECT_TRUE(names(*f.plan, true).empty()) << "no pass of the node's without a Cost";
  }
  {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
    FrameSetup f(*dev, registry(), d, std::cref(res));
    ASSERT_TRUE(f.error.empty()) << f.error;
    EXPECT_TRUE(names(*f.plan).empty()) << "vulkan_core declares none and holds no bound";
    FrameSetup g(*dev, registry(finest_stand_in()), d, std::cref(res), true, Answer::Keep, 1, 160, 90,
                 {stand_in_bound()});
    ASSERT_TRUE(g.error.empty()) << g.error;
    EXPECT_EQ(names(*g.plan), (Names{kResolvePass})) << "the stand-in row, with its bound";
    EXPECT_TRUE(names(*g.plan, true).empty());
  }
  {
    Options o;
    o.prefill = controls::overlay2d_prefill_ids();
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, registry(o), d, std::cref(res));
    ASSERT_TRUE(f.error.empty()) << f.error;
    EXPECT_EQ(names(*f.plan), (Names{"overlay2d.prefill", kResolvePass})) << "the prefill too";
    EXPECT_TRUE(names(*f.plan, true).empty()) << "the prefill has a Cost of its own";
  }
  {
    // The boundary cut: its two list rows, Provisional on apple_tile, listed by their passes' names.
    Options o;
    o.form = ResolveForm::Boundary;
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, registry(o), d, std::cref(res));
    ASSERT_TRUE(f.error.empty()) << f.error;
    EXPECT_EQ(names(*f.plan), (Names{kResolveSimplePass, kResolveComplexPass})) << "the boundary cut's two rows";
    EXPECT_TRUE(names(*f.plan, true).empty());
  }
}

// The count terms, loop by loop (the resolve kernel's loops whose trip counts the input sets, tier0_resolve_common.slang):
// `n` small translucent fills, spread over the frame or stacked in one place (so in one tile, one workgroup).
// - The command loop at wide-tile width 64 (resolveTile's staged chunks) and at width 8 (its per-thread loop): stacked,
//   the heaviest group holds every command, and the finest chunk's estimate rises with it (the lowering's own PassCut,
//   equal to finest.h's); past the hard ceiling on its own, apple_tile refuses the frame by name with DispatchBound, and
//   vulkan_core (no Cost) still instantiates it.
// - The data words a command reads (cover's mask and alpha reads): stars' edges read mask data and pixel-aligned squares
//   none; the estimate's data-word part is the heaviest group's words times the term, and the stars' is the larger.
// - A partial command's fragment update (applyMask, not opaque): per covered pixel, a pass over the six fragments and,
//   for each one the mask cuts, a search for a free slot (the split) or, with none, the sample-weighted merge. Its
//   work per command differs with the input (whether fragments split or merge), but both loops are unrolled over the
//   six fragments, so it is bounded by a constant per covered sample row, and a partial command reads mask or alpha
//   data across exactly the columns it covers: the data-word term bounds it, at the worst branch only once the sweep
//   loads that branch. The sweep's `crossing` pattern (sweep_gpu_test.cpp) does: shifted rows and columns of
//   half-pixel stripes split fragments up to six and merge past them, at stripes' command and data-word counts, and
//   its medians are in the same envelope as the rest.
TEST(Overlay2dNode, ConcentratingCommandsInOneGroupRaisesItsEstimateAndPastTheBoundIsRefused) {
  const auto frame = [](std::uint32_t n, bool stacked, bool squares = false) {
    std::vector<Draw2> draws;
    const auto square = scene::make_path32({M, L, L, L, Z}, {{0, 0}, {0.2f, 0}, {0.2f, 0.2f}, {0, 0.2f}});
    for (std::uint32_t i = 0; i < n; ++i) {
      const float x = stacked ? 0.f : -3.6f + 0.6f * float(i % 13), y = stacked ? 0.05f : -2.f + 0.8f * float(i / 13);
      draws.push_back(fill(squares ? square : star(0.1f), {1, 0, 0, 1, x, y}, {0.2f, 0.4f, 0.9f, 0.5f}, 1, 10 + i));
    }
    scene::DescriptionBuilder b;
    b.view(view());
    b.overlay_step(std::move(draws));
    return b.finish();
  };
  PathStore res;
  const auto row = declared_cost(cost_rows(), DeviceClass::AppleTile);
  ASSERT_TRUE(row);
  // Each count's price in femtoseconds (graph::Cost::Fs): the lowering sums a dispatch's or a chunk's terms in
  // femtoseconds and ceils the sum to picoseconds once.
  std::uint64_t per_command = 0, per_word = 0, per_depth_command = 0, per_depth_word = 0;
  const std::uint64_t fixed_fs = row->fixed.value(), unit_fs = row->unit.value();
  const auto ceil_ps = [](std::uint64_t fs) { return (fs + 999) / 1000; };
  for (const auto& [name, price] : row->counts)
    (name == kCommands               ? per_command
     : name == kDataWords            ? per_word
     : name == kDepthThreadCommands  ? per_depth_command
                                     : per_depth_word) = price.value();
  const std::uint64_t bound_ps = graph::kAppleTileDispatchNs * 1000;
  struct Finest {
    std::uint64_t ps = 0, commands = 0, words = 0;
  };
  const auto finest = [&](const std::shared_ptr<const scene::FrameDescription>& d, int wide_w) {
    Finest r;
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Keep, 1, 160, 90, {}, {}, wide_w);
    EXPECT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    EXPECT_TRUE(in.instance) << in.error;
    if (!in.instance) return r;
    const Section* sec = f.data->find(d->overlay[0]->hash);
    EXPECT_NE(sec, nullptr);
    if (!sec) return r;
    r.commands = std::max(sec->work.simple.worst_commands, sec->work.complex.worst_commands);
    r.words = std::max(sec->work.simple.worst_data_words, sec->work.complex.worst_data_words);
    const std::uint64_t depth = per_depth_command * sec->work.thread_commands + per_depth_word * sec->work.thread_data_words;
    for (const graph::Work& w : in.instance->works)
      for (std::size_t t = 0; w.fragment && t < w.fragment->passes.size() && t < w.cuts.size(); ++t)
        if (w.fragment->passes[t].name == kResolvePass) {
          r.ps = w.cuts[t].single(1);
          EXPECT_EQ(r.ps, cut_of(*row, sec->work, bound_ps).finest_ps) << "finest.h computes the lowering's";
          EXPECT_EQ(r.ps, ceil_ps(fixed_fs + unit_fs + per_command * r.commands + per_word * r.words + depth))
              << "one dispatch of one group: the fixed term, the group, its commands and data words, and one depth";
          EXPECT_EQ(w.cuts[t].at(1), ceil_ps(row->dispatches * (fixed_fs + depth) + unit_fs + per_command * r.commands +
                                             per_word * r.words))
              << "its total: the fixed term and the depth once each declared dispatch";
          return r;
        }
    ADD_FAILURE() << "no resolve";
    return r;
  };
  for (int wide_w : {64, 8}) {
    SCOPED_TRACE("wide-tile width " + std::to_string(wide_w));
    const Finest spread = finest(frame(12, false), wide_w), stacked = finest(frame(12, true), wide_w);
    EXPECT_GE(stacked.commands, 12u) << "every fill in the stacked frame's heaviest group";
    EXPECT_LT(spread.commands, stacked.commands);
    EXPECT_GT(stacked.ps, spread.ps) << "the same fills in one group estimate higher";
    EXPECT_LE(stacked.ps, bound_ps);
    const Finest squares = finest(frame(12, true, true), wide_w);
    EXPECT_GT(stacked.words, squares.words) << "the stars' edges read mask data; aligned squares read less";
    EXPECT_GT(per_word * stacked.words, 0u);
    // 800 masks over one pixel: its deepest thread's 1,600 words alone are 32 ms, past the class's hard ceiling (25 ms).
    const auto heavy = frame(800, true);
    {
      auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
      FrameSetup f(*dev, registry(), heavy, std::cref(res), true, Answer::Keep, 1, 160, 90, {}, {}, wide_w);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_FALSE(in.instance);
      ASSERT_TRUE(in.refusal) << in.error;
      EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound);
      EXPECT_GT(in.refusal->estimate_ps, graph::kAppleTileHardDispatchNs * 1000);
      EXPECT_NE(in.error.find(kResolvePass), std::string::npos) << in.error;
    }
    {
      auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
      FrameSetup f(*dev, registry(), heavy, std::cref(res), true, Answer::Keep, 1, 160, 90, {}, {}, wide_w);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      EXPECT_TRUE(in.instance) << in.error;
    }
  }
}

TEST(Overlay2dNode, TheTestOnlyPrefillIsAPassOfItsOwnBeforeTheResolveWhereIdsAreDemanded) {
  PathStore res;
  const auto d = one_step(res);
  Options o;
  o.prefill = controls::overlay2d_prefill_ids();
  o.prefill_pattern = 0xA5A5A5A5u;
  for (DeviceClass c : kClasses)
    for (bool ids : {false, true}) {
      auto dev = gpu::trace::TraceDevice::running(c);
      FrameSetup f(*dev, registry(o), d, std::cref(res), ids);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const Instantiated in = instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      const Unit& u = in.instance->units[0];
      std::optional<std::size_t> prefill, resolve;
      for (std::size_t p = 0; p < u.labels.passes.size(); ++p) {
        if (u.labels.passes[p].find("overlay2d.prefill") != std::string::npos) prefill = p;
        if (u.labels.passes[p].find("overlay2d.resolve") != std::string::npos) resolve = p;
      }
      ASSERT_TRUE(resolve);
      EXPECT_EQ(bool(prefill), ids) << "a prefill exactly where ids are demanded";
      if (prefill) EXPECT_LT(*prefill, *resolve);
      Recorded r = record_unit(f, *in.instance, 0);
      ASSERT_TRUE(r.error.empty()) << r.error;
      dev->wait(dev->mark());
      r.frame->release();
      EXPECT_TRUE(gpu::testkit::noErrors(*dev));
    }
}

TEST(Overlay2dNode, AnEmptySectionStillResolvesEveryWideTile) {
  // Draws that cover nothing in the frame, off it or transparent: the node exists (its step has draws) and its strips
  // hold no command, so every wide tile is in the simple list and the resolve writes zero records and ids everywhere
  // (D8). The transparent draw leaves no paint either: its paints' region is one unwritten record, which is not counted.
  PathStore res;
  for (const Draw2& draw : {fill(star(0.5f), {1, 0, 0, 1, 40.f, 40.f}, {1, 0, 0, 1}, 1, 3),
                            fill(star(0.5f), {1, 0, 0, 1, 0.f, 0.f}, {1, 0, 0, 1}, 0, 3)}) {
    const bool transparent = draw.opacity == 0;
    SCOPED_TRACE(transparent ? "transparent" : "off the frame");
    scene::DescriptionBuilder b;
    b.view(view());
    b.overlay_step({draw});
    const auto d = b.finish();
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, registry(), d, std::cref(res), false);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Ran r = run_frame(f);
    EXPECT_EQ(r.resolves, 1u);
    const Section& s = *f.data->find(d->overlay[0]->hash);
    EXPECT_TRUE(s.strips.commands.empty());
    EXPECT_TRUE(s.strips.complex.empty());
    EXPECT_EQ(s.strips.simple.size(), std::size_t(s.strips.tiles_x) * s.strips.tiles_y);
    if (transparent) EXPECT_EQ(s.paints, 0u);
    EXPECT_EQ(r.counts.overlay_stream_bytes, stream_bytes(s));
  }
}

TEST(Overlay2dNode, EqualStepsAreOneNodeBuiltOnceWithTheFirstStepsEntities) {
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  for (int k = 0; k < 8; ++k) b.overlay_step(scene_draws(res, k % 2 ? 500 : 100 * std::uint32_t(k), k % 2 ? 0.5f : 0.f));
  const auto d = b.finish();
  // Steps 0, 2, 4, 6 have one hash (their entities differ: entities enter no hash); 1, 3, 5, 7 another.
  ASSERT_EQ(d->overlay[0]->hash, d->overlay[2]->hash);
  ASSERT_NE(d->overlay[0]->hash, d->overlay[1]->hash);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Keep, 8);
  ASSERT_TRUE(f.error.empty()) << f.error;
  std::uint32_t nodes = 0;
  for (const auto& n : f.graph->nodes()) nodes += n.kind->id == kKind;
  EXPECT_EQ(nodes, 2u);
  regions::ProducerCounts counts;
  regions::CounterScope scope(&counts);
  const Instantiated in = instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(f.data->sections(), 2u);
  EXPECT_EQ(counts.strip_builds, 2u);
  const Section& a = *f.data->find(d->overlay[0]->hash);
  EXPECT_EQ(a.step, 0u);
  ASSERT_FALSE(a.strips.paints.empty());
  EXPECT_EQ(a.strips.paints[0].entity, 1u) << "the opening step's entities (base 0 + 1)";
  EXPECT_EQ(f.data->find(d->overlay[1]->hash)->step, 1u);
  Recorded r = record_unit(f, *in.instance, 0);
  ASSERT_TRUE(r.error.empty()) << r.error;
  dev->wait(dev->mark());
  r.frame->release();
}

// What a held overlay saves, and what the loop's record says of it (regions::ProducerCounts): strips are built only for
// the sections whose colour the store does not hold, and for the opening step's where ids are asked for. A section
// nothing needs is never built, whatever its description says.
TEST(Overlay2dNode, AHeldOverlayBuildsNoStripsAndItsCountsSayWhatRan) {
  PathStore res;
  for (DeviceClass c : kClasses)
    for (std::uint32_t steps : {1u, 8u}) {
      SCOPED_TRACE(std::string(gpu::className(c)) + ", " + std::to_string(steps) + " steps");
      auto dev = gpu::trace::TraceDevice::running(c);
      const auto reg = registry();
      LocalResolver store(*dev, dev->derivedBudget());
      store.policy = [](const ProductRequest&) { return Answer::Publish; };
      // Eight steps alternate two sections, one opening and one at step 1; every frame's entities are its own.
      const auto make = [&](std::uint32_t entity) {
        scene::DescriptionBuilder b;
        b.view(view());
        for (std::uint32_t k = 0; k < steps; ++k)
          b.overlay_step(scene_draws(res, entity + 100 * k, k % 2 ? 0.5f : 0.f));
        return b.finish();
      };
      std::vector<std::uint32_t> all{0};
      if (steps > 1) all.push_back(1);
      // The frame `f` ran `r`: exactly the sections of `built` (their first steps) were built, those of `packed` were
      // written to the stream, once for each time they are named, and every count is what those sections hold.
      const auto expect = [&](const FrameSetup& f, const Ran& r, const std::vector<std::uint32_t>& built,
                              const std::vector<std::uint32_t>& packed) {
        std::uint64_t segments = 0, commands = 0, bytes = 0;
        for (std::uint32_t k : built) {
          const Section* s = f.data->find(f.d->overlay[k]->hash);
          ASSERT_TRUE(s && s->error.empty());
          segments += s->strips.stats.segments;
          commands += s->strips.commands.size() / 2;
        }
        for (std::uint32_t k : packed) {
          const Section* s = f.data->find(f.d->overlay[k]->hash);
          ASSERT_TRUE(s && s->error.empty());
          bytes += stream_bytes(*s);
        }
        EXPECT_EQ(r.counts.strip_builds, built.size());
        EXPECT_EQ(r.counts.fresh_builders, built.size()) << "no worker's lease here";
        EXPECT_EQ(r.counts.flat_segments, segments);
        EXPECT_EQ(r.counts.strip_commands, commands);
        EXPECT_EQ(r.counts.overlay_prepare_ns > 0, !built.empty());
        EXPECT_EQ(r.counts.overlay_stream_bytes, bytes);
        EXPECT_EQ(r.resolves > 0, !packed.empty());
      };
      const auto unbuilt = [](const FrameSetup& f, std::uint32_t k) { return !f.data->find(f.d->overlay[k]->hash); };
      const auto setup = [&](std::uint32_t entity, bool ids) {
        auto f = std::make_unique<FrameSetup>(*dev, reg, make(entity), std::cref(res), ids, Answer::Publish, steps);
        EXPECT_TRUE(f->error.empty()) << f->error;
        f->ic.resolver = &store;
        return f;
      };

      std::map<ir::Hash, ir::Hash> keys;  // a section's product in the store
      {
        SCOPED_TRACE("cold: each distinct section once");
        const auto f = setup(1000, false);
        const Ran r = run_frame(*f, &keys);
        expect(*f, r, all, all);
        ASSERT_EQ(keys.size(), all.size());
      }
      {
        SCOPED_TRACE("held, no ids: nothing built, parsed or written");
        const auto f = setup(2000, false);
        const Ran r = run_frame(*f);
        expect(*f, r, {}, {});
        EXPECT_EQ(r.counts.path_parses, 0u);
        for (std::uint32_t k : all) EXPECT_TRUE(unbuilt(*f, k));
      }
      {
        SCOPED_TRACE("held, with ids: the opening step's section alone, with this frame's entities");
        const auto f = setup(3000, true);
        const Ran r = run_frame(*f);
        expect(*f, r, {0}, {0});
        if (steps > 1) EXPECT_TRUE(unbuilt(*f, 1));
        const Section* s = f->data->find(f->d->overlay[0]->hash);
        ASSERT_TRUE(s && !s->strips.paints.empty());
        EXPECT_EQ(s->strips.paints[0].entity, 3001u);
      }
      if (steps > 1) {
        SCOPED_TRACE("one of the two evicted: that one alone");
        store.forget(keys.at(make(0)->overlay[1]->hash));
        const auto f = setup(4000, false);
        const Ran r = run_frame(*f);
        expect(*f, r, {1}, {1});
        EXPECT_TRUE(unbuilt(*f, 0));
      }
      {
        SCOPED_TRACE("cold, with ids: built once, and the opening's written for the store and for this frame's ids");
        store.forget();
        const auto f = setup(5000, true);
        std::vector<std::uint32_t> packed = all;
        packed.push_back(0);
        expect(*f, run_frame(*f), all, packed);
        SCOPED_TRACE("the same frame again, its products gone: written again, from the strips it kept");
        store.forget();
        expect(*f, run_frame(*f), {}, packed);
      }
    }
}

TEST(Overlay2dNode, TheWorkersLeaseBuildsAndAFreshBuilderIsCounted) {
  PathStore res;
  const auto d = one_step(res);
  for (bool leased : {false, true}) {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    FrameSetup f(*dev, registry(), d, std::cref(res));
    ASSERT_TRUE(f.error.empty()) << f.error;
    tier0::ThreadPool pool(2);
    tier0::StripBuilder builder(pool);
    std::optional<regions::WorkerScope> scope;
    if (leased) scope.emplace(&builder, nullptr);
    regions::ProducerCounts counts;
    regions::CounterScope counting(&counts);
    ASSERT_TRUE(instantiate(f.ic).instance);
    EXPECT_EQ(counts.strip_builds, 1u);
    EXPECT_EQ(counts.fresh_builders, leased ? 0u : 1u);
    // A second instance of the frame (a retry's, a shadow production's) builds nothing more.
    ASSERT_TRUE(instantiate(f.ic).instance);
    EXPECT_EQ(counts.strip_builds, 1u);
  }
}

TEST(Overlay2dNode, WorkersBuildingOneSectionAtOnceBuildItOnce) {
  // D3: any worker may reach a section first; the rest wait on the one build and read the same entry. Run under
  // the thread-sanitize preset for the race check.
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  constexpr int kWorkers = 8;
  std::vector<const Section*> seen(kWorkers, nullptr);
  std::vector<regions::ProducerCounts> counts(kWorkers);
  std::vector<std::thread> workers;
  std::latch start(kWorkers);  // every worker ready before any reaches the section: they contend
  for (int i = 0; i < kWorkers; ++i)
    workers.emplace_back([&, i] {
      tier0::ThreadPool pool(1);
      tier0::StripBuilder builder(pool);
      std::optional<regions::WorkerScope> scope;
      if (i % 2) scope.emplace(&builder, nullptr);  // leased and unleased workers alike
      regions::CounterScope counting(&counts[i]);
      start.arrive_and_wait();
      seen[i] = f.data->build(d->overlay[0]->hash, d->view->frame_size, *f.ctx);
    });
  for (auto& w : workers) w.join();
  for (const Section* s : seen) EXPECT_EQ(s, seen[0]);
  ASSERT_NE(seen[0], nullptr);
  EXPECT_TRUE(seen[0]->error.empty()) << seen[0]->error;
  EXPECT_EQ(f.data->find(d->overlay[0]->hash), seen[0]);
  // The worker that built it is charged for all of it, its fresh builder where it had no lease and the one resource its
  // draws share, parsed on its new thread; those that waited for the build or read it are charged nothing.
  int charged = 0;
  for (int i = 0; i < kWorkers; ++i) {
    const regions::ProducerCounts& c = counts[i];
    if (!(c.strip_builds || c.fresh_builders || c.path_parses || c.flat_segments || c.strip_commands ||
          c.overlay_prepare_ns))
      continue;
    ++charged;
    EXPECT_EQ(c.strip_builds, 1u);
    EXPECT_EQ(c.fresh_builders, i % 2 ? 0u : 1u);
    EXPECT_EQ(c.path_parses, 1u);
    EXPECT_EQ(c.flat_segments, seen[0]->strips.stats.segments);
    EXPECT_EQ(c.strip_commands, seen[0]->strips.commands.size() / 2);
    EXPECT_GT(c.overlay_prepare_ns, 0u);
  }
  EXPECT_EQ(charged, 1);
}

TEST(Overlay2dNode, EveryFixtureInstantiatesThroughTheCaptureAMixedFrameIncluded) {
  // The harness's registry has no engine.view3d: a frame with 3D lowers through the overlay-only projection.
  PathStore res;
  bool mixed = false;
  for (DeviceClass c : kClasses) {
    auto dev = gpu::trace::TraceDevice::running(c);
    const auto reg = registry({}, register_capture);
    for (const Fixture& f : fixtures(res)) {
      mixed |= !f.d->scene3->lights.empty();
      FrameSetup s(*dev, reg, f.d, std::cref(res), true, Answer::Keep, f.steps);
      ASSERT_TRUE(s.error.empty()) << f.name << ": " << s.error;
      const Instantiated in = instantiate(s.ic);
      EXPECT_TRUE(in.instance) << f.name << ": " << in.error;
    }
  }
  EXPECT_TRUE(mixed) << "a fixture with a 3D section";
}

TEST(Overlay2dNode, TheBuildersRefusalFailsTheNodeWithTodaysMessage) {
  PathStore res;
  scene::DescriptionBuilder b;
  b.view(view());
  std::vector<Draw2> many(65537, fill(star(0.1f), {1, 0, 0, 1, 40.f, 40.f}, {1, 0, 0, 1}, 1, 1));
  b.overlay_step(std::move(many));
  const auto d = b.finish();
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  regions::ProducerCounts counts;
  regions::CounterScope scope(&counts);
  const Instantiated in = instantiate(f.ic);
  ASSERT_FALSE(in.instance);
  EXPECT_NE(in.error.find("overlay2d.tier0"), std::string::npos) << in.error;
  EXPECT_NE(in.error.find("more than 65536 visible draws in one frame"), std::string::npos) << in.error;
  EXPECT_EQ(counts.strip_builds, 1u) << "a failed build's work is counted";
  EXPECT_GT(counts.overlay_prepare_ns, 0u);
  // A failure is kept by name, never a partial result.
  const Section* s = f.data->find(d->overlay[0]->hash);
  ASSERT_NE(s, nullptr);
  EXPECT_FALSE(s->error.empty());
  EXPECT_TRUE(s->strips.tiles.empty());
  EXPECT_TRUE(s->strips.paints.empty());
  EXPECT_FALSE(instantiate(f.ic).instance);
  EXPECT_EQ(counts.strip_builds, 1u) << "the failure is kept, not built again";
}

TEST(Overlay2dNode, AProductPastTheSlotLimitFailsByName) {
  // The node's own sizes (the composite refuses the same extent for its input, so the instance would name either).
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res));
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Node* node = nullptr;
  for (const Node& n : f.graph->nodes())
    if (n.kind->id == kKind) node = &n;
  ASSERT_NE(node, nullptr);
  const Implementation& impl = *f.reg->implementation(kKind, kImplementation);
  NodeShape shape;
  shape.kind = kKind;
  shape.ids = true;
  const Fragment frag = impl.exec.plan(std::span<const NodeShape>(&shape, 1), PlanContext{});
  const Node* const nodes[] = {node};
  for (auto [limit, want] : {std::pair<std::uint64_t, std::string>{65536, "tier0: the overlay needs 230400 bytes as one buffer; "
                                                                           "the device binds at most 65536"},
                             {230400, ""}}) {
    SizeContext sc{nodes, frag, 160, 90, limit, 0, {}, f.ctx->context()};
    const Sizes s = impl.exec.sizes(sc);
    EXPECT_EQ(s.error, want);
    if (want.empty()) {
      ASSERT_EQ(s.slots.size(), 2u);
      // The product (230400 bytes here) is the record size times the raster, which the instance lays out itself.
      EXPECT_FALSE(impl.exec.outputs);
    }
  }
}

// A section whose lists do not partition the raster's wide tiles fails by name in the node's sizes, before anything
// indexes the strips by a listed tile: a 3 x 2 raster listing tile 6 in place of tile 4 (the counts would read past
// the tiles' words), one missing, one listed twice. The failure is the section's, kept with no partial result.
TEST(Overlay2dNode, AMalformedPartitionFailsTheSectionInSizes) {
  PathStore res;
  const auto d = one_step(res);
  for (auto [simple, complex, want] :
       {std::tuple<std::vector<std::uint32_t>, std::vector<std::uint32_t>, std::string>{{0, 2, 3, 5}, {1, 6},
                                                                                         "tile 6 is outside the raster"},
        {{0, 2, 3, 5}, {1}, "their sizes differ"},
        {{0, 2, 3, 5}, {1, 3}, "tile 3 is listed twice"}}) {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
    FrameSetup f(*dev, registry(), d, std::cref(res));
    ASSERT_TRUE(f.error.empty()) << f.error;
    tier0::StripBuffer strips;
    strips.width = 3 * 64;
    strips.height = 2 * int(tier0::kTileRows);
    strips.wide_w = 64;
    strips.tiles_x = 3;
    strips.tiles_y = 2;
    strips.tiles.assign(4 * tier0::kTileWords, 0);  // words for the four tiles a well-formed 3 x 2 list would not reach
    strips.simple = simple;
    strips.complex = complex;
    ASSERT_TRUE(f.data->build_from(d->overlay[0]->hash, std::move(strips)));
    const Node* node = nullptr;
    for (const Node& n : f.graph->nodes())
      if (n.kind->id == kKind) node = &n;
    ASSERT_NE(node, nullptr);
    const Implementation& impl = *f.reg->implementation(kKind, kImplementation);
    NodeShape shape;
    shape.kind = kKind;
    shape.ids = true;
    const Fragment frag = impl.exec.plan(std::span<const NodeShape>(&shape, 1), PlanContext{});
    const Node* const nodes[] = {node};
    SizeContext sc{nodes, frag, 160, 90, 0, 0, {}, f.ctx->context()};
    const Sizes s = impl.exec.sizes(sc);
    EXPECT_NE(s.error.find("do not partition the raster's 3 x 2 = 6: " + want), std::string::npos) << s.error;
    const Section* sec = f.data->find(d->overlay[0]->hash);
    ASSERT_NE(sec, nullptr);
    EXPECT_EQ(sec->error, s.error);
    EXPECT_TRUE(sec->strips.simple.empty() && sec->strips.complex.empty() && sec->work.simple.groups == 0);
  }
}

// The lowering reads the node's declaration (N3's Cost and CutAxis, cost.h), with rows a test injects through
// Options::costs (fixtures, not the node's table): (a) an estimate over the bound uncut and within it at a few groups
// cuts the pass into the fewest chunks within the bound, covering the axis in order; (b) on apple_tile an estimate over
// the bound at the finest chunk is refused, typed DispatchBound with the pass, its estimate and the bound; (c) the same
// on vulkan_core, with a bound set, is reported and not refused. An unmeasured row's case waits for N3's provenance
// field.
TEST(Overlay2dNode, TheLoweringReadsTheDeclaration) {
  PathStore res;
  const auto d = one_step(res);
  const std::uint64_t bound_ps = kStandInBoundNs * 1000;
  const auto setup = [&](DeviceClass c, const graph::Cost& cost) {
    Options o;
    o.costs = {{DeviceClass::AppleTile, cost}, {DeviceClass::VulkanCore, cost}};
    return std::make_tuple(gpu::trace::TraceDevice::running(c), registry(o));
  };
  {
    SCOPED_TRACE("(a) cut within the bound");
    graph::Cost three;  // a fixture: three groups' estimate is the bound, four are over
    three.unit = graph::Cost::Fs::fs(bound_ps / 3 * 1000);
    auto [dev, reg] = setup(DeviceClass::VulkanCore, three);
    FrameSetup f(*dev, reg, d, std::cref(res), true, Answer::Keep, 1, 1920, 1080, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    const Section& s = *f.data->find(d->overlay[0]->hash);
    const std::uint64_t groups = std::uint64_t(s.work.simple.groups) + s.work.complex.groups;
    ASSERT_GT(groups, 3u) << "the fixture spans several chunks";
    const Unit& u = in.instance->units[0];
    const auto ps = overlay_passes(u);
    ASSERT_EQ(ps.size(), (groups + 2) / 3);
    std::uint64_t next = 0;
    for (std::size_t k = 0; k < ps.size(); ++k) {
      const PassSite& site = u.passes[ps[k]];
      EXPECT_EQ(site.chunk.begin, next) << k;
      EXPECT_EQ(site.chunk.end, std::min(groups, next + 3)) << k;
      EXPECT_EQ(site.chunk.index, k);
      EXPECT_EQ(site.chunk.count, ps.size());
      ASSERT_TRUE(site.estimated);
      EXPECT_EQ(site.estimate_ps, three.unit.value() / 1000 * (site.chunk.end - site.chunk.begin)) << k;
      EXPECT_LE(site.estimate_ps, bound_ps) << k;
      next = site.chunk.end;
    }
    EXPECT_EQ(next, groups);
  }
  graph::Cost over;  // a fixture: over the bound at any chunk
  over.fixed = graph::Cost::Fs::fs(2 * bound_ps * 1000);
  over.unit = graph::Cost::Fs::fs(1'000'000);
  {
    // N3's lowering (graph, from the thirty-sixth landing): a pass over the bound at its finest chunk lowers there as
    // over-bound chunks, reported by name; only above the class's hard ceiling (hard_dispatch_ns) is it refused.
    SCOPED_TRACE("(b) apple_tile, over the bound below its hard ceiling: over-bound chunks, reported");
    auto [dev, reg] = setup(DeviceClass::AppleTile, over);
    FrameSetup f(*dev, reg, d, std::cref(res), true, Answer::Keep, 1, 160, 90, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_FALSE(in.refusal);
    EXPECT_GT(in.instance->over_bound_chunks, 0u);
    bool named = false;
    for (const std::string& r : in.instance->reports) named = named || r.find(kResolvePass) != std::string::npos;
    EXPECT_TRUE(named) << "the over-bound pass is reported";
  }
  {
    SCOPED_TRACE("(b) apple_tile, above its hard ceiling: refused, typed");
    const std::uint64_t ceiling_ps = graph::hard_dispatch_ns(DeviceClass::AppleTile) * 1000;
    graph::Cost past = over;
    past.fixed = graph::Cost::Fs::fs(2 * ceiling_ps * 1000);
    auto [dev, reg] = setup(DeviceClass::AppleTile, past);
    FrameSetup f(*dev, reg, d, std::cref(res), true, Answer::Keep, 1, 160, 90, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_FALSE(in.instance);
    ASSERT_TRUE(in.refusal) << in.error;
    EXPECT_EQ(in.refusal->kind, Refusal::Kind::DispatchBound);
    EXPECT_EQ(in.refusal->pass, 0u) << "overlay2d.resolve, the fragment's only pass";
    EXPECT_EQ(in.refusal->estimate_ps, (past.fixed.value() + past.unit.value()) / 1000);
    EXPECT_EQ(in.refusal->bound_ps, ceiling_ps);
    EXPECT_NE(in.error.find(kResolvePass), std::string::npos) << in.error;
  }
  {
    SCOPED_TRACE("(c) vulkan_core reports");
    auto [dev, reg] = setup(DeviceClass::VulkanCore, over);
    FrameSetup f(*dev, reg, d, std::cref(res), true, Answer::Keep, 1, 160, 90, {stand_in_bound()});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_FALSE(in.refusal);
    bool named = false;
    for (const std::string& r : in.instance->reports) named = named || r.find(kResolvePass) != std::string::npos;
    EXPECT_TRUE(named) << "the over-bound pass is reported";
  }
}

// D12, before recording: a stream region the frame cannot hold fails the node's unit in prepare, so nothing is
// recorded, its product stays Empty, and a reader of it cannot be prepared (L5.read refuses it by name). The rest of
// the proof (every dependent unit's scheduling stops by name; the pending publication retired and its waiters woken)
// is the loop's S3, requested of the loop lane.
TEST(Overlay2dNode, ARefusalBeforeRecordingLeavesTheProductEmptyAndRecordsNothing) {
  PathStore res;
  const auto d = one_step(res);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Publish);
  ASSERT_TRUE(f.error.empty()) << f.error;
  const Instantiated in = instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 2u) << in.instance->print();
  const Unit& producer = in.instance->units[0];
  ASSERT_EQ(producer.kind, Unit::Kind::Producer);
  ASSERT_TRUE(overlay_pass(producer));
  const std::shared_ptr<gpu::Product> product = in.instance->answers[*producer.product].product;
  ASSERT_TRUE(product);
  gpu::Reservation small = producer.reservation;
  small.stream = 0;  // too small for the words
  auto a = dev->admit(dev->frameBudget(), small);
  ASSERT_TRUE(a.frame) << a.what;
  std::string why;
  EXPECT_FALSE(prepare(*in.instance, 0, *a.frame, f.ic, &why));
  EXPECT_NE(why.find("holds no stream region"), std::string::npos) << why;
  EXPECT_EQ(product->state(), gpu::ProductState::Empty);
  // The frame's unit reads it: refused before anything of it is recorded.
  EXPECT_NE(check_reads(*in.instance, 1).find("which is empty"), std::string::npos) << check_reads(*in.instance, 1);
  a.frame->release();
  EXPECT_EQ(dev->errorCount(), 0u);
}

// D12, after binding: a failure injected on the node's submission (the trace device's one test hook) leaves every
// reader recorded while the product was Producing accepted and Invalidated by the layer, with no error counted against
// any dependent.
TEST(Overlay2dNode, AFailureAfterBindingInvalidatesBoundReadersWithNoDependentError) {
  PathStore res;
  const auto d = one_step(res);
  for (DeviceClass c : kClasses) {
    auto dev = gpu::trace::TraceDevice::running(c);
    FrameSetup f(*dev, registry(), d, std::cref(res), true, Answer::Publish);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const Instantiated in = instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_EQ(in.instance->units.size(), 2u);
    const std::shared_ptr<gpu::Product> product = in.instance->answers[*in.instance->units[0].product].product;
    Recorded producer = record_unit(f, *in.instance, 0, false);
    ASSERT_TRUE(producer.error.empty()) << producer.error;
    EXPECT_EQ(product->state(), gpu::ProductState::Producing);
    Recorded reader = record_unit(f, *in.instance, 1, false);  // bound while the product is Producing
    ASSERT_TRUE(reader.error.empty()) << reader.error;
    std::vector<gpu::Completion> readers;
    reader.rec->onDone([&](const gpu::Completion& x) { readers.push_back(x); });
    ASSERT_TRUE(gpu::testkit::armNext(*dev, gpu::testkit::Hook::FailSubmission));
    gpu::Serial failed = 0;
    for (std::uint32_t s = 0; s < in.instance->units[0].graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{producer.rec, s};
      failed = dev->submit({&seg, 1});
    }
    for (std::uint32_t s = 0; s < in.instance->units[1].graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{reader.rec, s};
      ASSERT_NE(dev->submit({&seg, 1}), 0u) << reader.rec->refusal();
    }
    dev->wait(dev->mark());
    ASSERT_EQ(readers.size(), 1u);
    EXPECT_EQ(readers[0].outcome, gpu::Outcome::Invalidated);
    EXPECT_TRUE(readers[0].incidents.empty()) << "no incident counted against the reader's submission";
    EXPECT_EQ(product->state(), gpu::ProductState::Failed);
    EXPECT_EQ(dev->errorCount(), 1u) << "the injected failure only, against the node's submission";
    (void)failed;
    producer.frame->release();
    reader.frame->release();
  }
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
