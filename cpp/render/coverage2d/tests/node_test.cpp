// The node on the trace devices: its registration, passes, cuts, streams and
// refusals. Nothing a kernel computes is checked here (compose_gpu_test.cpp).
#include <algorithm>
#include <map>
#include <set>

#include "node_fixture.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/regions/counters.h"
#include "palladion/shaders/pld_coverage2d_control_shaders.h"

namespace palladion::render::coverage2d::test {
namespace {

using gpu::DeviceClass;
constexpr DeviceClass kClasses[] = {DeviceClass::AppleTile, DeviceClass::VulkanCore};

scene::Draw2 square(float half, scene::Affine2 at, scene::Vec4 color, uint32_t entity) {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(
      scene::make_path32({0, 1, 1, 1, 4}, {{-half, -half}, {half, -half}, {half, half}, {-half, half}}));
  d.transform = at;
  d.color = color;
  d.opacity = 1;
  d.entity = entity;
  return d;
}
Frame frame(std::vector<std::vector<scene::Draw2>> steps, float w = 160, float h = 96) {
  scene::DescriptionBuilder b;
  scene::View v = overlay2d::test::view(w, h);
  b.view(v);
  for (auto& s : steps) b.overlay_step(std::move(s));
  return b.finish();
}
regions::ResourceFn nothing() {
  return [](const ir::Hash&) { return std::span<const uint8_t>{}; };
}

TEST(CoverageNode, TwoMembersOfAGroupNoPresetNames) {
  const auto reg = registry();
  const auto members = reg->members(kKind, kGroup);
  ASSERT_EQ(members.size(), 2u);
  EXPECT_EQ(members[0]->id, kRecords);
  EXPECT_EQ(members[1]->id, kFinished);
  for (const auto* m : members) {
    EXPECT_EQ(m->forms.main, regions::kOverlay);
    EXPECT_EQ(m->forms.ids, graph::kIds);
    for (const auto& module : m->exec.modules) EXPECT_TRUE(module->noContract) << module->id;
  }
  // The real registration order: the composite, today's node with its line,
  // then ours, which adds none.
  graph::Registry r;
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  EXPECT_THROW(register_coverage2d(r), std::logic_error) << "no overlay form yet";
  regions::register_composite(r);
  overlay2d::register_overlay2d(r);
  register_coverage2d(r);
  const auto both = r.freeze();
  for (const auto c : kClasses) {
    std::string error;
    auto p = graph::builtin_preset("preview", *both);
    const auto resolved = graph::resolve_preset(*p, *both, c, gpu::trace::factsFor(c), &error);
    ASSERT_TRUE(resolved) << error;
    EXPECT_EQ(resolved->group(kKind), "tier0");
  }
}

TEST(CoverageNode, ThePushedBlockIsTheKernels) {
  for (const auto& [entry, threads] : {std::pair{"coverage_flat", 256u}, {"coverage_edged_ids", 256u},
                                       {"coverage_complex", 32u}, {"coverage_complex_ids", 32u}, {"coverage_ids", 64u}}) {
    EXPECT_EQ(gpu::pushBytesOf(*controls::coverage2d_compose_found(), entry), sizeof(ComposePush)) << entry;
    EXPECT_EQ(gpu::groupThreadsOf(*controls::coverage2d_compose_found(), entry), threads) << entry;
  }
}

// What the dispatches of one frame cover, from what the encoder was handed.
struct Seen {
  std::map<std::string, std::vector<uint32_t>> tiles;  // by pass, in order
  std::vector<Options::Dispatched> calls;
};
Options watched(Options o, Seen& seen) {
  o.observe = [&seen](const Options::Dispatched& d) {
    seen.calls.push_back(d);
    auto& t = seen.tiles[std::string(d.pass)];
    for (uint32_t i = 0; i < d.push.count; ++i) t.push_back(d.push.begin + i);
    EXPECT_GE(uint64_t(d.x) * d.y, d.push.count) << d.pass;
    EXPECT_LT(uint64_t(d.x) * d.y - d.push.count, d.y) << d.pass << ": groups with nothing to do";
    EXPECT_EQ(d.push.columns, d.x) << d.pass;
    EXPECT_LE(d.x, 65535u) << d.pass;
  };
  return o;
}

TEST(CoverageNode, EveryChunkOfEveryListIsDispatchedOnce) {
  PathStore paths;
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view());
  b.overlay_step(overlay2d::test::scene_draws(paths, 10));
  const Frame d = b.finish();
  for (const auto c : kClasses)
    for (const bool ids : {false, true})
      for (const bool cut : {false, true}) {
        SCOPED_TRACE(std::string(gpu::className(c)) + (ids ? " ids" : "") + (cut ? " finest" : ""));
        auto dev = gpu::trace::TraceDevice::running(c);
        Seen seen;
        NodeFrame f(*dev, registry(watched(cut ? finest() : Options{}, seen)), d, std::cref(paths), {320, 180}, 1,
                    cut ? finest_bound() : Tuning{}, nullptr, {}, ids);
        ASSERT_TRUE(f.error.empty()) << f.error;
        const auto in = graph::instantiate(f.ic);
        ASSERT_TRUE(in.instance) << in.error;
        const auto& u = in.instance->units.at(0);
        const TileLists& l = f.data->find(d->overlay[0]->hash)->lists;
        ASSERT_GT(l.empty.count, 0u);
        ASSERT_GT(l.flat.count, 0u);
        ASSERT_GT(l.edged.count, 1u);
        ASSERT_GT(l.complex.count, 1u);
        const std::map<std::string, uint32_t> want{
            {kFlatPass, l.empty.count + l.flat.count}, {kEdgedPass, l.edged.count}, {kComplexPass, l.complex.count}};
        Recorded r = record_unit(f, *in.instance, 0);
        ASSERT_TRUE(r.error.empty()) << r.error;
        r.frame->release();
        for (const auto& [pass, n] : want) {
          std::vector<uint32_t> all(n);
          for (uint32_t i = 0; i < n; ++i) all[i] = i;
          EXPECT_EQ(seen.tiles[pass], all) << pass;
          if (cut) EXPECT_EQ(node_passes(u, pass).size(), n) << pass;
        }
        // Only the first pass of the set writes; the rest keep what it wrote.
        const auto passes = node_passes(u);
        for (size_t q = 0; q < passes.size(); ++q) {
          const gpu::PassDecl& p = u.graph.passes[passes[q]];
          ASSERT_EQ(p.useCount, ids ? 5u : 4u);
          for (uint32_t k = 0; k < p.useCount; ++k)
            EXPECT_EQ(u.graph.uses[p.firstUse + k].access, k < 3    ? gpu::Access::Read
                                                           : q == 0 ? gpu::Access::Write
                                                                    : gpu::Access::ReadWrite);
        }
      }
}

TEST(CoverageNode, TheStreamsHoldWhatTheCpuHalfWrites) {
  PathStore paths;
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view());
  b.overlay_step(overlay2d::test::scene_draws(paths, 10));
  const Frame d = b.finish();
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  NodeFrame f(*dev, registry(), d, std::cref(paths));
  ASSERT_TRUE(f.error.empty()) << f.error;
  const auto in = graph::instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  const auto& u = in.instance->units.at(0);
  const StepData& s = *f.data->find(d->overlay[0]->hash);
  const StreamBytes n = stream_bytes(s.lists, *s.drawn);
  std::vector<std::byte> want[3]{std::vector<std::byte>(n.tiles), std::vector<std::byte>(n.words),
                                 std::vector<std::byte>(n.paints)};
  write_streams(s.lists, *s.drawn, want[0], want[1], want[2]);
  regions::ProducerCounts counts;
  Recorded r;
  {
    regions::CounterScope scope(&counts);
    r = record_unit(f, *in.instance, 0);
  }
  ASSERT_TRUE(r.error.empty()) << r.error;
  const gpu::PassDecl& p = u.graph.passes[node_passes(u).at(0)];
  for (uint32_t k = 0; k < 3; ++k) {
    const auto& slot = u.graph.slots[u.graph.uses[p.firstUse + k].slot];
    EXPECT_EQ(slot.memory, gpu::Memory::Stream);
    const auto got = r.frame->stream(slot.key, slot.bytes).bytes;
    ASSERT_EQ(got.size(), want[k].size()) << k;
    EXPECT_EQ(std::memcmp(got.data(), want[k].data(), got.size()), 0) << k;
  }
  EXPECT_EQ(counts.overlay_stream_bytes, n.tiles + n.words + n.paints);
  r.frame->release();
}

// Frames that miss a list. The set's first pass with work is its writer.
TEST(CoverageNode, AnEmptyListGivesNoDispatch) {
  // In pixels: the view is the raster. A square to the frame's edges and
  // past them leaves no edge; one at half a pixel leaves edges.
  const auto whole = square(400, {1, 0, 0, 1, 0, 0}, {0, 0, 1, 1}, 1);
  const auto half = square(400, {1, 0, 0, 1, 380.5f, 0}, {1, 0, 0, .5f}, 2);
  const auto tilted = square(9, {.8f, .6f, -.6f, .8f, 3.3f, 4.7f}, {0, 1, 0, .5f}, 3);
  struct Case {
    const char* name;
    std::vector<scene::Draw2> draws;
    bool flat, edged, complex;
  };
  for (const Case& c : {Case{"nothing", {square(1, {1, 0, 0, 1, 900, 900}, {1, 1, 1, 1}, 1)}, true, false, false},
                        Case{"solid", {whole}, true, false, false}, Case{"one edge", {whole, half}, true, true, false},
                        Case{"two", {whole, tilted, tilted}, true, true, true}})
    for (const auto cls : kClasses) {
      SCOPED_TRACE(std::string(c.name) + " " + gpu::className(cls));
      const Frame d = frame({c.draws});
      auto dev = gpu::trace::TraceDevice::running(cls);
      Seen seen;
      NodeFrame f(*dev, registry(watched({}, seen)), d, nothing(), {160, 96});
      std::string error;
      run(f, error);
      EXPECT_TRUE(error.empty() || error == "not captured") << error;
      EXPECT_EQ(seen.tiles.count(kFlatPass) != 0, c.flat);
      EXPECT_EQ(seen.tiles.count(kEdgedPass) != 0, c.edged);
      EXPECT_EQ(seen.tiles.count(kComplexPass) != 0, c.complex);
    }
  // A frame of one tile, with an edge in it: no flat tile.
  const Frame d = frame({{square(5, {.8f, .6f, -.6f, .8f, .3f, .7f}, {0, 1, 0, .5f}, 3)}}, 16, 16);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  Seen seen;
  NodeFrame f(*dev, registry(watched({}, seen)), d, nothing(), {16, 16});
  std::string error;
  run(f, error);
  EXPECT_TRUE(error.empty() || error == "not captured") << error;
  EXPECT_EQ(seen.tiles.count(kFlatPass), 0u);
  EXPECT_EQ(seen.tiles[kEdgedPass].size(), 1u);
}

TEST(CoverageNode, MoreTilesThanAGridRowTakeTwoFullRows) {
  const Frame d = frame({{square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1)}}, 4112, 4112);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  Seen seen;
  NodeFrame f(*dev, registry(watched({}, seen)), d, nothing(), {4112, 4112});
  std::string error;
  run(f, error);
  EXPECT_TRUE(error.empty() || error == "not captured") << error;
  ASSERT_FALSE(seen.calls.empty());
  EXPECT_GT(seen.calls[0].push.count, 65535u);
  EXPECT_EQ(seen.calls[0].y, 2u);
}

// With stream_steps a step's fold comes before a later step's drawing.
TEST(CoverageNode, SteppedRecordingFoldsAStepBeforeTheNextIsDrawn) {
  PathStore paths;
  for (const Fixture& x : fixtures(paths)) {
    if (x.name != "every-step-different") continue;
    for (const uint64_t stream : {0u, 1u}) {
      auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
      NodeFrame f(*dev, registry({}, kGroup, true), x.d, std::cref(paths), {}, x.steps, {{"stream_steps", stream}}, nullptr, {}, false);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const auto in = graph::instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      const auto& u = in.instance->units.at(0);
      EXPECT_EQ(node_passes(u, "capture.fold").front() < node_passes(u).back(), stream == 1);
    }
  }
}

TEST(CoverageNode, EachDistinctStepIsBuiltAndSentOnce) {
  PathStore paths;
  for (const Fixture& x : fixtures(paths)) {
    std::set<ir::Hash> hashes;
    for (const auto& s : x.d->overlay)
      if (s && !s->draws.empty()) hashes.insert(s->hash);
    for (const char* member : {kRecords, kFinished}) {
      SCOPED_TRACE(x.name + " " + member);
      auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
      Member pick(member);
      NodeFrame f(*dev, registry(), x.d, std::cref(paths), {}, x.steps, {}, &pick);
      ASSERT_TRUE(f.error.empty()) << f.error;
      regions::ProducerCounts counts;
      std::string error;
      {
        regions::CounterScope scope(&counts);
        run(f, error);
      }
      EXPECT_TRUE(error.empty() || error == "not captured") << error;
      uint64_t want = 0;
      for (const auto& h : hashes) {
        const StepData* s = f.data->find(h);
        ASSERT_NE(s, nullptr);
        const StreamBytes n = stream_bytes(s->lists, *s->drawn);
        want += pick.id == kRecords ? n.tiles + n.words + n.paints : 160u * 90 * 16;
      }
      if (pick.id == kFinished && !x.d->overlay.empty() && x.d->overlay[0] && !x.d->overlay[0]->draws.empty())
        want += 160 * 90 * 4;
      EXPECT_EQ(counts.overlay_stream_bytes, want);
    }
  }
}

TEST(CoverageNode, ARetryDrawsAndSendsNothingAgain) {
  PathStore paths;
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view());
  for (int k = 0; k < 4; ++k) b.overlay_step(overlay2d::test::scene_draws(paths, 10, .1f * float(k)));
  const Frame d = b.finish();
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  NodeFrame f(*dev, registry(), d, std::cref(paths), {}, 4);
  ASSERT_TRUE(f.error.empty()) << f.error;
  const auto first = graph::instantiate(f.ic);
  ASSERT_TRUE(first.instance) << first.error;
  std::vector<const StepData*> built;
  for (const auto& s : d->overlay) built.push_back(f.data->find(s->hash));
  regions::ProducerCounts sent, resent;
  Recorded one, two;
  {
    regions::CounterScope scope(&sent);
    one = record_unit(f, *first.instance, 0);
  }
  ASSERT_TRUE(one.error.empty()) << one.error;
  EXPECT_GT(sent.overlay_stream_bytes, 0u);
  // Some neighbour of the node asks for the frame again.
  graph::UnitOutcome out(first.instance->units[0].graph.segments.size());
  out.at(0).verdict.retry = true;
  const auto again = graph::retry(*first.instance, std::span(&out, 1), f.ic);
  ASSERT_TRUE(again.instance) << again.error;
  for (size_t k = 0; k < built.size(); ++k) EXPECT_EQ(f.data->find(d->overlay[k]->hash), built[k]);
  EXPECT_EQ(node_passes(again.instance->units[0]).size(), node_passes(first.instance->units[0]).size());
  {
    regions::CounterScope scope(&resent);
    two = record_unit(f, *again.instance, 0, one.frame);
  }
  EXPECT_TRUE(two.error.empty()) << two.error;
  EXPECT_EQ(resent.overlay_stream_bytes, 0u);
  one.frame->release();
}

TEST(CoverageNode, TheTimedArmsLowerOnBothClasses) {
  const Frame d = frame({{square(9, {.8f, .6f, -.6f, .8f, 3.3f, 4.7f}, {0, 1, 0, .5f}, 3)}});
  for (const auto c : kClasses)
    for (const bool copied : {false, true}) {
      auto dev = gpu::trace::TraceDevice::running(c);
      Options o;
      o.copied = copied, o.one_pass = !copied;
      NodeFrame f(*dev, registry(o), d, nothing(), {160, 96});
      std::string error;
      run(f, error);
      EXPECT_TRUE(error.empty() || error == "not captured") << error;
    }
}

TEST(CoverageNode, RefusalsAreNamed) {
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  const Frame d = frame({{square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1)}});
  {
    NodeFrame f(*dev, registry(), d, nothing(), {160, 96});
    ASSERT_TRUE(f.error.empty()) << f.error;
    regions::FrameContext bare(d, f.settings, nothing(), {});
    f.ic.frame = bare.context();
    const auto in = graph::instantiate(f.ic);
    EXPECT_FALSE(in.instance);
    EXPECT_NE(in.error.find("holds no coverage data"), std::string::npos) << in.error;
  }
  {
    scene::Draw2 lost = square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1);
    ir::Hash h;
    h.bytes[0] = 7;
    lost.geometry = scene::GeometryRef::resource(h);
    NodeFrame f(*dev, registry(), frame({{lost}}), nothing(), {160, 96});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const auto in = graph::instantiate(f.ic);
    EXPECT_FALSE(in.instance);
    EXPECT_FALSE(in.error.empty());
  }
  {
    NodeFrame f(*dev, registry(), d, nothing(), {160, 96}, 1, {{"slot_bytes_limit", 65536}});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const auto in = graph::instantiate(f.ic);
    EXPECT_FALSE(in.instance);
    EXPECT_NE(in.error.find("binds at most 65536"), std::string::npos) << in.error;
  }
}

TEST(CoverageNode, EveryPassHasAPriceForEachOfItsLoops) {
  const auto names = [](const std::optional<graph::Cost>& c) {
    std::set<std::string> out;
    for (const auto& n : c->counts) out.insert(n.name);
    return out;
  };
  for (const CostRow& r : cost_rows()) {
    EXPECT_EQ(names(r.edged), (std::set<std::string>{kEdgedEntries, kEdgedPayload, kEdgedDepth}));
    EXPECT_EQ(names(r.complex), (std::set<std::string>{kComplexEntries, kComplexMasks, kComplexDepth}));
  }
  for (const CostRow& r : cost_rows())
    for (const auto* c : {&r.flat, &r.edged, &r.complex, &r.ids}) {
      ASSERT_TRUE(*c);
      EXPECT_GT((*c)->fixed.value(), 0u);
      EXPECT_GT((*c)->unit.value(), 0u);
      for (const auto& n : (*c)->counts) EXPECT_GT(n.price.value(), 0u) << n.name;
      EXPECT_EQ((*c)->provenance, graph::Cost::Provenance::Provisional);
      EXPECT_EQ((*c)->dispatches, 1u);
    }
  EXPECT_EQ(cost_rows().size(), std::size(kClasses));
}

}  // namespace
}  // namespace palladion::render::coverage2d::test
