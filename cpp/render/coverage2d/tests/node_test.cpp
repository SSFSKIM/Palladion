// The node on the trace devices: its registration, passes, cuts, streams and
// refusals. Nothing a kernel computes is checked here (compose_gpu_test.cpp).
#include <algorithm>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>

#include "../../view3d/tests/store.h"
#include "../src/front_cost.h"
#include "../src/wide.h"
#include "chunk_work.h"
#include "groups_fixture.h"
#include "palladion/scene/rest.h"
#include "kept_scenes.h"
#include "layers2d_fixture.h"
#include "node_fixture.h"
#include "paint_scenes.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/render/coverage2d/drawn_cards.h"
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


TEST(CoverageNode, TheGatherBudgetCountsBothTheWalkAndItsDepth) {
  // A packed room with 32x32 opaque leaves per wall and one sky. No
  // shader or CPU integral runs for the case that would trip the watchdog.
  auto budget=[](uint32_t walls, uint32_t sites, uint64_t ps, uint64_t groups=65535) {
    auto field=std::make_shared<WideField>();
    auto rows=std::make_shared<std::vector<WideRow>>(1+6*walls);
    rows->front()={float(walls),float(rows->size()),float(rows->size()+4),0};
    for(uint32_t i=0;i<walls;++i) (*rows)[6*(i+1)]={0,6*1024,0,0};
    field->room=rows;
    field->most.assign(walls,1024);
    field->header={0,0,0,0,0,0,4,sites};
    field->input.resize(13+sites+walls);
    field->input[1].w=float(13+sites);
    PaintTable table;
    table.wide_words=1;
    table.wide.push_back({field,0,0,0,sites});
    graph::Sizes s;
    parts::gather_counts(s.counts,table);
    graph::Fragment fragment;
    return parts::size_gathers({.nodes={},.fragment=fragment,.dispatch_limit=groups,.dispatch_bound_ps=ps},std::move(s));
  };
  auto many=budget(100,1,0);
  EXPECT_NE(many.error.find("one light probe"),std::string::npos) << many.error;
  auto one=budget(1,1,0), several=budget(1,12000,0);
  ASSERT_TRUE(one.error.empty()) << one.error;
  ASSERT_TRUE(several.error.empty()) << several.error;
  EXPECT_EQ(one.tiles,1u);
  EXPECT_GT(several.tiles,1u);
  auto shorter=budget(1,12000,4'000'000'000);
  EXPECT_TRUE(shorter.error.empty()) << shorter.error;
  EXPECT_GT(shorter.tiles,several.tiles);
  EXPECT_GE(budget(1,4097,0,1).tiles,129u);
  EXPECT_FALSE(budget(1,1,1000).error.empty());
}

TEST(CoverageNode, MovingOneReceiverLeavesTheOtherOnTheCard) {
  auto dev=gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  const auto reg=registry();
  graph::LocalResolver store(*dev,dev->derivedBudget());
  store.policy=[](const auto& ask){return ask.label.starts_with("coverage2d.field.") ? graph::Answer::Publish : graph::Answer::Keep;};
  store.own_unit=[](const auto&){return false;};
  const auto make=[&](float at, double intensity) {
    auto room=std::make_shared<scene::WideRoom>();
    room->skies.push_back({{0,1,0,intensity,.2,.4}});
    scene::FormPiece plane;
    plane.shape=scene::FormPiece::Shape::Plane;
    plane.from={0.,0.,1.,0.};
    scene::FormUse f;
    f.form=scene::make_form(0,{plane});
    f.surface=std::make_shared<const scene::FormSurface>(scene::FormSurface{scene::PaintKind::Solid,{1,1,1,1}});
    f.wide=std::make_shared<const scene::WideUse>(scene::WideUse{room,{1,0,0,1,0,0},{0,0,0,1},{}});
    auto a=square(10,{1,0,0,1,-25,0},{1,1,1,1},1);
    a.paint=scene::PaintKind::Form;
    a.form=scene::make_form_use(std::move(f));
    auto b=a;
    b.transform[4]=at;
    b.entity=2;
    return frame({{a,b}});
  };
  // Force more than one range on both paths, including a cut in the
  // middle of the second inline field. The trace checks accumulations
  // and the pass declaration's dispatch cap without running a kernel.
  for (const bool shared : {false, true}) {
    NodeFrame f(*dev,reg,make(25,.1),nothing(),{160,96},1,Tuning{{"dispatch_limit",4}},
                nullptr,{},true,LightSteps::Cpu,nullptr,{},false,false,shared);
    ASSERT_TRUE(f.error.empty()) << f.error;
    const auto in=graph::instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_EQ(in.instance->units.size(),1u);
    EXPECT_GT(node_passes(in.instance->units[0],shared ? "coverage2d.gather" : "coverage2d.places").size(),2u);
    const auto recorded=record_unit(f,*in.instance,0);
    EXPECT_TRUE(recorded.error.empty()) << recorded.error;
  }
  for (auto [x,power,expected]:std::array<std::tuple<float,double,size_t>,4>{{{25,.1,2},{25,.1,0},{26,.1,1},{26,.2,2}}}) {
    NodeFrame f(*dev,reg,make(x,power),nothing(),{160,96});
    ASSERT_TRUE(f.error.empty()) << f.error;
    // Check the bytes consumed by the front passes, not the host table
    // from which they were copied. Two distinct products require two
    // live offsets in the places allocation, even on a full cache hit.
    const auto& upload=f.data->front(f.d->overlay[0]->hash,*f.context)->upload;
    ASSERT_TRUE(upload) << upload.refusal;
    const auto& paint=upload.paints;
    ASSERT_EQ(paint.wide.size(),2u);
    ASSERT_EQ(paint.forms.size(),2u);
    for (size_t k=0;k<2;++k) {
      const auto word=paint.forms[k]+FORM_WIDE-upload.draws.size()*sizeof(bin::Draw)/4;
      const auto offset=upload.tables.at(word);
      ASSERT_EQ(offset,1+paint.wide[k].output);
      ASSERT_LE(size_t(offset-1)+8,paint.places.size()*PICTURE_WORDS+paint.probe_words);
    }
    f.ic.resolver=&store;
    const auto in=graph::instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    ASSERT_EQ(in.instance->units.size(),1u);
    EXPECT_EQ(node_passes(in.instance->units[0],"coverage2d.gather").size(),expected);
    auto done=record_unit(f,*in.instance,0);
    ASSERT_TRUE(done.error.empty()) << done.error;
    gpu::Serial last=0;
    for (uint32_t i=0;i<in.instance->units[0].graph.segments.size();++i) {
      const gpu::SegmentRef segment{done.recording,i};
      last=dev->submit({&segment,1});
      ASSERT_NE(last,0u);
    }
    ASSERT_EQ(dev->wait(last).outcome,gpu::Outcome::Completed);
    done.frame->release();
  }
}

TEST(CoverageNode, OneMemberOfAGroupNoPresetNames) {
  const auto reg = registry();
  const auto members = reg->members(kKind, kGroup);
  ASSERT_EQ(members.size(), 2u);
  EXPECT_EQ(members[0]->id, kStack);
  EXPECT_EQ(members[1]->id, kRecords);
  for (const auto* m : members) {
    EXPECT_EQ(m->forms.main, regions::kOverlayTiled);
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
  for (const auto& [entry, threads] : {std::pair{"coverage_records", 64u}, {"coverage_flat_ids", 256u}, {"coverage_edged_ids", 256u},
                                       {"coverage_complex", 32u}, {"coverage_complex_ids", 32u}}) {
    EXPECT_EQ(gpu::pushBytesOf(*controls::coverage2d_compose_found(), entry), sizeof(ComposePush)) << entry;
    EXPECT_EQ(gpu::groupThreadsOf(*controls::coverage2d_compose_found(), entry), threads) << entry;
  }
}

// What the dispatches of one frame cover, from what the encoder was handed.
struct Seen {
  std::map<std::string, std::vector<uint32_t>> tiles;  // by list, in order
  std::vector<Options::Dispatched> calls;
};
Options watched(Options o, Seen& seen) {
  o.observe = [&seen](const Options::Dispatched& d) {
    seen.calls.push_back(d);
    auto& t = seen.tiles[std::string(d.list)];
    for (uint32_t i = 0; i < d.push.count; ++i) t.push_back(d.push.begin + i);
    const uint64_t groups = (d.push.count + d.each - 1) / d.each;
    EXPECT_GE(uint64_t(d.x) * d.y, groups) << d.list;
    EXPECT_LT(uint64_t(d.x) * d.y - groups, d.y) << d.list << ": groups with nothing to do";
    EXPECT_EQ(d.push.columns, d.x) << d.list;
    EXPECT_LE(d.x, 65535u) << d.list;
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
        NodeFrame f(*dev, registry(watched(cut ? finest() : records(), seen)), d, std::cref(paths), {320, 180}, 1,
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
            {"records", l.empty.count + l.flat.count + l.edged.count}, {"edged", l.edged.count}, {"complex", l.complex.count},
            {"flat ids", ids ? l.empty.count + l.flat.count : 0}};
        Recorded r = record_unit(f, *in.instance, 0);
        ASSERT_TRUE(r.error.empty()) << r.error;
        r.frame->release();
        uint32_t tiles = 0;
        for (const auto& [list, n] : want) {
          std::vector<uint32_t> all(n);
          for (uint32_t i = 0; i < n; ++i) all[i] = i;
          EXPECT_EQ(seen.tiles[list], all) << list;
          if (list != "flat ids") tiles += n;
        }
        const auto passes = node_passes(u, kComposePass);
        EXPECT_EQ(passes.size(), cut ? tiles : 1u);
        // The first chunk writes; the rest keep what it wrote.
        for (size_t q = 0; q < passes.size(); ++q) {
          const gpu::PassDecl& p = u.graph.passes[passes[q]];
          ASSERT_EQ(p.useCount, ids ? 7u : 6u);  // the overlay is two slots
          for (uint32_t k = 0; k < p.useCount; ++k)
            EXPECT_EQ(u.graph.uses[p.firstUse + k].access, k < 4    ? gpu::Access::Read
                                                           : q == 0 ? gpu::Access::Write
                                                                    : gpu::Access::ReadWrite);
        }
      }
}

// A chunk that begins in one list and ends in another has a dispatch in each.
TEST(CoverageNode, AChunkMayRunFromOneListIntoTheNext) {
  PathStore paths;
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view());
  b.overlay_step(overlay2d::test::scene_draws(paths, 10));
  const Frame d = b.finish();
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  Seen seen;
  Options o = watched(finest(), seen);
  for (auto& row : o.costs) row.compose.unit = graph::Cost::Fs::fs(kFinestNs * 1'000'000 / 7);
  NodeFrame f(*dev, registry(o), d, std::cref(paths), {320, 180}, 1, finest_bound());
  std::string error;
  run(f, error);
  EXPECT_TRUE(error.empty() || error == "not captured") << error;
  const TileLists& l = f.data->find(d->overlay[0]->hash)->lists;
  std::map<uint32_t, std::set<std::string_view>> of;
  for (const auto& c : seen.calls) of[c.index].insert(c.list);
  EXPECT_LT(of.size(), size_t(l.empty.count) + l.flat.count + 2 * l.edged.count + l.complex.count);
  EXPECT_TRUE(std::ranges::any_of(of, [](const auto& p) { return p.second.size() > 1; }));
  for (const auto& [list, n] : {std::pair{"records", l.empty.count + l.flat.count + l.edged.count}, {"flat ids", l.empty.count + l.flat.count},
                               {"edged", l.edged.count}, {"complex", l.complex.count}}) {
    std::vector<uint32_t> all(n);
    for (uint32_t i = 0; i < n; ++i) all[i] = i;
    EXPECT_EQ(seen.tiles[list], all) << list;
  }
}

// An opaque form that covers whole tiles by itself, with strokes or without.
scene::Draw2 form(float x, float y, float half, bool strokes, uint32_t entity) {
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{x - half, y - half}, {x + half, y - half}, {x + half, y + half}, {x - half, y + half}}));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = {.2f, .3f, .7f, 1}, d.opacity = 1, d.entity = entity;
  scene::FormPiece ball;
  ball.from = ball.to = {x, y, 5, 25};
  scene::FormUse f;
  f.form = scene::make_form(4, {ball}), f.base = {.3f, .2f, .5f, 1};
  scene::FormLight l;
  l.stops = scene::make_stop_list({{.4f, {1, .8f, .5f, 1}}, {.6f, {1, .8f, .5f, 0}}}, schema::Interpolation::Encoded, false);
  l.lamp = {x + 40, y + 50, 60}, l.at = .3, l.softness = .2;
  if (strokes) f.strokes = coverage2d::testing::scene_image(2), f.stroke_reach = 7, f.strokes_place = {1.7, 0, .2, -1.5, -100, 45}, l.grain = .7;
  f.lights = {l};
  d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(f));
  return d;
}
// Tiles for each of the ten lists: draws with and without complex pixels, in groups below one another, some with soft
// edges, most of them in one place, some striped, and two forms.
Frame leveled(int width, int height) {
  std::vector<scene::Draw2> draws;
  for (uint32_t i = 0; i < 90; ++i) {
    const float t = float(i), near = i < 60 ? 6.f : 60.f;
    draws.push_back(square(i % 3 ? 4.f : 11.f, {.8f, .6f, -.6f, .8f, near * std::sin(2.4f * t), near * .6f * std::cos(1.7f * t)}, {1, .5f, 0, .5f}, i + 1));
    if (i > 80) draws.back().edge = scene::make_edge({.softness = 2});
  }
  scene::Gradient stripes;  // which repeat, so that no kernel for the common paints draws them
  stripes.stops = scene::make_stop_list({{0, {1, 1, 1, .2f}}, {.5f, {.2f, .5f, 1, .9f}}, {1, {1, 1, 1, .2f}}}, schema::Interpolation::Encoded, true);
  stripes.spread = schema::Spread::Repeat, stripes.from = {0, 0}, stripes.to = {5, 2};
  for (uint32_t i = 0; i < 6; ++i) {  // above the others, over one another
    draws.push_back(square(9, {.8f, .6f, -.6f, .8f, 4 * float(i) - 10, .5f * float(height) - 14 + float(i % 2)}, {0, 0, 0, 1}, 100 + i));
    draws.back().paint = scene::PaintKind::Linear, draws.back().gradient = std::make_shared<scene::Gradient>(stripes);
  }
  for (const bool strokes : {false, true}) draws.push_back(form((strokes ? 1.f : -1.f) * (.5f * float(width) - 24), 0, 22, strokes, 200 + strokes));  // beside the draws, in a wide frame
  return testing::KeptScenes::frame(std::move(draws), width, height, {{.first = 5, .last = 40, .opacity = .5f}, {.first = 10, .last = 30, .opacity = .5f}, {.first = 12, .last = 20, .opacity = .5f}});
}
// The composite's cut in the one work of `member` that the instance has, and its template.
std::pair<const graph::PassTemplate*, const graph::PassCut*> compose_cut(const graph::Instance& in, std::string_view member) {
  for (const graph::Work& w : in.works)
    if (w.implementation == member)
      for (size_t p = 0; p < w.cuts.size(); ++p)
        if (w.fragment->passes[p].name == kComposePass) return {&w.fragment->passes[p], &w.cuts[p]};
  throw std::logic_error("no composite in the instance");
}

// Every chunk is charged what the tiles hold that it dispatches, to the unit: every tile's record lies first on the axis,
// then each list as it is dispatched, a tile with complex pixels in two of them, and one picture behind the other.
TEST(CoverageNode, AChunkIsChargedWhatItsOwnTilesHold) {
  const Frame d = leveled(256, 160);
  for (const DeviceClass cls : kClasses)
    for (const uint64_t bound : {101'000, 130'000, 400'000, 25'000'000}) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + ", " + std::to_string(bound));
      auto dev = gpu::trace::TraceDevice::running(cls);
      Seen seen;
      NodeFrame f(*dev, registry(watched(records(), seen)), d, coverage2d::testing::scene_images, {256, 160}, 1, {{"dispatch_ns", bound}});
      ASSERT_TRUE(f.error.empty()) << f.error;
      const auto in = graph::instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      const StepData* step = f.data->find(d->overlay[0]->hash);
      const TileLists& l = step->lists;
      const std::map<std::string, uint32_t> lists{{"edged", l.edged.count}, {"few", l.few.count}, {"many", l.many.count}, {"drawn", l.drawn.count}, {"lit", l.lit.count}, {"brush", l.brush.count},
                                                  {"complex", l.complex.count}, {"few complex", l.few_complex.count}, {"many complex", l.many_complex.count},
                                                  {"drawn complex", l.drawn_complex.count}};
      for (const auto& [name, count] : lists) EXPECT_GT(count, 0u) << name;
      const auto [pass, cut] = compose_cut(*in.instance, kRecords);
      ChunkWork held;
      add_chunk_work(held, *pass, *cut, axis_work({&step, 1}), bound * 1000, !cut->ends.empty());
      EXPECT_EQ(held.wrong, "");
      if (cls == DeviceClass::AppleTile && bound < 200'000) EXPECT_GT(cut->chunks(), 1u);
      EXPECT_EQ(cut->ends.empty(), cut->single(cut->extent) <= bound * 1000);
      Recorded r = record_unit(f, *in.instance, 0);
      ASSERT_TRUE(r.error.empty()) << r.error;
      r.frame->release();
      std::map<uint32_t, uint64_t> units;  // by chunk
      for (const auto& c : seen.calls) units[c.chunk.index] += c.list == "flat ids" ? 0 : c.push.count;  // of units that "records" has
      EXPECT_EQ(units.size(), cut->chunks());
      for (const auto& [k, n] : units) EXPECT_EQ(n, cut->chunk(k).end - cut->chunk(k).begin) << k;
      for (const auto& [name, count] : lists) {
        std::vector<uint32_t> every(count);
        std::iota(every.begin(), every.end(), 0);
        EXPECT_EQ(seen.tiles[name], every) << name;
      }
    }
  const std::vector<LayerPicture> list{{d->overlay[0], 256, 160, 1}, {leveled(48, 80)->overlay[0], 48, 80, 1}, {d->overlay[0], 256, 160, 1}};
  const auto drawn = DrawnLayers::make(list, coverage2d::testing::scene_images, nullptr);
  size_t looked = 0;
  for (const uint64_t bound : {101'000, 130'000, 400'000, 25'000'000}) {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    PicturesWorld world(*dev, records(), false, {{"dispatch_ns", bound}});
    world.look = [&](const graph::Instance& in, const FrameData& data) {
      ++looked;
      const std::array steps{data.find_picture(0), data.find_picture(1), data.find_picture(2)};
      const auto [pass, cut] = compose_cut(in, "coverage2d.layers.records");
      ChunkWork held;
      add_chunk_work(held, *pass, *cut, axis_work(steps), bound * 1000, !cut->ends.empty());
      EXPECT_EQ(held.wrong, "") << bound;
      if (bound < 200'000) EXPECT_GT(cut->chunks(), 1u) << bound;
      EXPECT_EQ(cut->ends.empty(), cut->single(cut->extent) <= bound * 1000) << bound;
    };
    EXPECT_EQ(run_pictures(world, drawn, coverage2d::testing::scene_images, {}, false).error, "");
  }
  EXPECT_EQ(looked, 4u);
}

// A frame whose work lies in one place is cut there and hardly elsewhere. Without a bound nothing is cut or counted.
TEST(CoverageNode, ADenseSpotShortensNoChunkBesideIt) {
  uint64_t chunks = 0, before = 0;
  for (const auto& [d, size] : {std::pair{knots(3000, 3), Size{1920, 1080}}, {leveled(320, 180), Size{320, 180}}})
    for (const DeviceClass cls : kClasses) {
      SCOPED_TRACE(std::string(gpu::className(cls)) + ", " + std::to_string(size.width));
      auto dev = gpu::trace::TraceDevice::running(cls);
      uint64_t least = 0, whole = 0;  // the estimate of the worst tile, and of the pass
      const auto check = [&](uint64_t bound_ns) {
        SCOPED_TRACE(bound_ns);
        NodeFrame f(*dev, registry(records()), d, coverage2d::testing::scene_images, size, 1, {{"dispatch_ns", bound_ns}});
        ASSERT_TRUE(f.error.empty()) << f.error;
        const auto in = graph::instantiate(f.ic);
        ASSERT_TRUE(in.instance) << in.error;
        const StepData* step = f.data->find(d->overlay[0]->hash);
        const auto [pass, cut] = compose_cut(*in.instance, kRecords);
        least = cut->single(1), whole = cut->single(cut->extent);
        ChunkWork held;
        add_chunk_work(held, *pass, *cut, axis_work({&step, 1}), bound_ns * 1000, !cut->ends.empty());
        EXPECT_EQ(held.wrong, "");
        EXPECT_EQ(held.over, 0u);
        EXPECT_EQ(cut->ends.empty(), !bound_ns || whole <= bound_ns * 1000);
        if (cut->ends.empty()) return;
        uint64_t equal = 1;  // the longest chunk that is within the bound anywhere
        while (cut->single(equal + 1) <= bound_ns * 1000) ++equal;
        chunks += held.chunks, before += (cut->extent - 1) / equal + 1;
      };
      if (cls == DeviceClass::VulkanCore) check(0);  // Metal always holds one
      check(25'000'000);
      for (const uint64_t part : {2, 5, 20}) check((least + (whole - least) / part) / 1000 + 1);
    }
  EXPECT_GT(before, 3 * chunks);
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
  const gpu::PassDecl& p = u.graph.passes[node_passes(u, kComposePass).at(0)];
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

// Frames that miss a list.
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
      NodeFrame f(*dev, registry(watched(records(), seen)), d, nothing(), {160, 96});
      std::string error;
      run(f, error);
      EXPECT_TRUE(error.empty() || error == "not captured") << error;
      EXPECT_EQ(seen.tiles.count("flat ids") != 0, c.flat);
      EXPECT_EQ(seen.tiles.count("edged") != 0, c.edged);
      EXPECT_EQ(seen.tiles.count("complex") != 0, c.complex);
    }
  // A frame of one tile, with an edge in it: no flat tile.
  const Frame d = frame({{square(5, {.8f, .6f, -.6f, .8f, .3f, .7f}, {0, 1, 0, .5f}, 3)}}, 16, 16);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
  Seen seen;
  NodeFrame f(*dev, registry(watched(records(), seen)), d, nothing(), {16, 16});
  std::string error;
  run(f, error);
  EXPECT_TRUE(error.empty() || error == "not captured") << error;
  EXPECT_EQ(seen.tiles.count("flat ids"), 0u);
  EXPECT_EQ(seen.tiles["edged"].size(), 1u);
}

TEST(CoverageNode, MoreTilesThanAGridRowTakeTwoFullRows) {
  const Frame d = frame({{square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1)}}, 4112, 4112);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  Seen seen;
  NodeFrame f(*dev, registry(watched(records(), seen)), d, nothing(), {4112, 4112});
  std::string error;
  run(f, error);
  EXPECT_TRUE(error.empty() || error == "not captured") << error;
  bool seen_long = false;
  for (const auto& c : seen.calls)
    if (c.list == "flat ids") seen_long = c.push.count > 65535 && c.y == 2;
  EXPECT_TRUE(seen_long);
}

// With stream_steps a step's fold comes before a later step's drawing.
TEST(CoverageNode, SteppedRecordingFoldsAStepBeforeTheNextIsDrawn) {
  PathStore paths;
  for (const Fixture& x : fixtures(paths)) {
    if (x.name != "every-step-different") continue;
    for (const uint64_t stream : {0u, 1u}) {
      auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
      NodeFrame f(*dev, registry(records(), true), x.d, std::cref(paths), {}, x.steps, {{"stream_steps", stream}}, nullptr, {}, false);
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
    SCOPED_TRACE(x.name);
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::AppleTile);
    NodeFrame f(*dev, registry(), x.d, std::cref(paths), {}, x.steps);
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
      want += n.tiles + n.words + n.paints;
    }
    EXPECT_EQ(counts.overlay_stream_bytes, want);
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

// All members, as production registers them: the front passes take what
// they can prove, and the CPU's records the rest.
TEST(CoverageNode, TheFrontPassesDrawWhatFitsThem) {
  const auto reg = registry(fronted());
  const auto members = reg->members(kKind, kGroup);
  ASSERT_EQ(members.size(), 4u);
  EXPECT_EQ(members[0]->id, kStack);
  EXPECT_EQ(members[1]->id, kFront);
  EXPECT_EQ(members[2]->id, kFrontGroups);
  for (const auto* m : members) EXPECT_EQ(m->forms, members[0]->forms);
  for (const auto& module : members[2]->exec.modules) EXPECT_TRUE(module->noContract) << module->id;
  const scene::Draw2 one = square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1);
  const Frame shallow = frame({{one}}), deep = frame({std::vector<scene::Draw2>(G2_MAX_ENT + 1, one)});
  for (const DeviceClass c : kClasses)
    for (const Frame& d : {shallow, deep}) {
      auto dev = gpu::trace::TraceDevice::running(c);
      NodeFrame f(*dev, reg, d, nothing(), {160, 96});
      ASSERT_TRUE(f.error.empty()) << f.error;
      const auto in = graph::instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(f.fronted(*in.instance), c == DeviceClass::VulkanCore);  // however deep
      // The CPU draws nothing the front passes will.
      EXPECT_EQ(f.data->find(d->overlay[0]->hash) == nullptr, f.fronted(*in.instance));
      const auto r = record_unit(f, *in.instance, 0);
      EXPECT_TRUE(r.error.empty()) << r.error;
      if (r.frame) r.frame->release();
    }
  // A group that neither clips nor sets its draws apart is none; one that does has passes of its own.
  for (const float opacity : {1.f, .5f}) {
    scene::DescriptionBuilder b;
    b.view(overlay2d::test::view(160, 96));
    b.overlay_step({one, one}, std::nullopt, std::nullopt, {{.last = 2, .opacity = opacity}});
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
    NodeFrame f(*dev, reg, b.finish(), nothing(), {160, 96});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const auto in = graph::instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_TRUE(f.fronted(*in.instance));
    EXPECT_EQ(node_passes(in.instance->units.at(0), "coverage2d.lay").size(), opacity < 1 ? 1u : 0u);
  }
  // But not a path of more segments in a tile than its slowest kernel is let have.
  for (const uint32_t points : {4000u, 160000u}) {
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
    NodeFrame f(*dev, reg, knots(points), nothing(), {1920, 1080});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const auto in = graph::instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(f.fronted(*in.instance), points == 4000);
  }
  // Alone, it says what is too much.
  Options o;
  o.members = Options::Members::Front;
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  NodeFrame f(*dev, registry(o), knots(160000), nothing(), {1920, 1080});
  ASSERT_TRUE(f.error.empty()) << f.error;
  const auto in = graph::instantiate(f.ic);
  EXPECT_FALSE(in.instance);
  EXPECT_NE(in.error.find("P6 tile segments"), std::string::npos) << in.error;
}

// The dispatches of each pass as it was recorded, by its label.
std::map<std::string, uint64_t> dispatches_of(NodeFrame& f, const graph::Instance& in) {
  std::map<std::string, uint64_t> out;
  std::mutex mutex;
  f.ic.recorded_dispatches = [&](uint32_t, uint32_t pass, uint64_t n) {
    const std::lock_guard lock(mutex);
    out[in.units.at(0).labels.passes.at(pass)] += n;
  };
  const auto r = record_unit(f, in, 0);
  EXPECT_TRUE(r.error.empty()) << r.error;
  if (r.frame) r.frame->release();
  f.ic.recorded_dispatches = {};
  return out;
}
bin::Upload upload_of(const Frame& d, Size size = {1920, 1080}) { return bin::build(*d, 0, int(size.width), int(size.height)); }
uint64_t count_of(const std::vector<graph::Count>& all, std::string_view name) { return std::ranges::find(all, name, &graph::Count::name)->total; }

// On apple_tile, whose watchdog ends a long dispatch, a list that may take long is drawn in several, each priced below the
// graph's ceiling; and at once on vulkan_core, which has none.
TEST(CoverageNode, ALongListIsDrawnInPartsOnAppleTile) {
  using namespace parts;
  const Frame light = knots(40), heavy = knots(300, 400);
  EXPECT_EQ(timed(FineAny, upload_of(light)).parts, 1u);
  const Timed any = timed(FineAny, upload_of(heavy));
  EXPECT_GT(any.parts, 4u);
  EXPECT_LE(any.parts, kMostParts);
  EXPECT_GT(any.parts * any.ns, 54'618'000u);  // what the list took at once on an M2 Pro
  EXPECT_LT(any.ns, graph::kAppleTileHardDispatchNs);
  EXPECT_EQ(count_of(front_counts(upload_of(heavy)), "any_ns"), any.ns);
  Options o = fronted();
  o.steps_everywhere = true;
  for (const DeviceClass c : kClasses) {
    auto dev = gpu::trace::TraceDevice::running(c);
    for (const Frame& d : {light, heavy}) {
      NodeFrame f(*dev, registry(o), d, nothing(), {1920, 1080});
      ASSERT_TRUE(f.error.empty()) << f.error;
      const auto in = graph::instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      ASSERT_TRUE(f.fronted(*in.instance));
      const bool cut = c == DeviceClass::AppleTile && d == heavy;
      for (const auto& [label, n] : dispatches_of(f, *in.instance)) {
        if (label.ends_with(".any")) EXPECT_EQ(n, cut ? any.parts : 1u) << label;
        if (label.ends_with(".draws")) EXPECT_EQ(n, 1u) << label;
      }
    }
  }
}

// A group a tile in foldAny: a part past the last tile can do no work. Depth alone is not parallelism.
TEST(CoverageNode, DeepFoldsHaveNoEmptyParts) {
  for (const uint32_t tiles : {1u, 8u, 32u}) {
    const auto u = upload_of(heaps({.depth = 720, .tiles = tiles, .radius = .5f, .held = true}));
    ASSERT_TRUE(u) << u.refusal;
    ASSERT_EQ(u.bounds.deep_tiles, tiles);
    const auto fold = parts::timed(parts::FoldAny, u);
    EXPECT_LE(fold.parts, tiles);
    EXPECT_GT(fold.ns, 2'131'700u);  // least time for one of these tiles alone on an M2 Pro
    EXPECT_LT(fold.ns, graph::kAppleTileHardDispatchNs);
  }
}

// A kept layer with a tile that would take too long by itself, which no parts help, is drawn by the CPU there, and by the front
// passes elsewhere; and so is one that a frame makes for itself alone.
TEST(CoverageNode, ALayerTooLongForAppleTileIsTheCpus) {
  using coverage2d::testing::KeptScenes;
  std::vector<scene::Draw2> dense = knot_draws(20'000, 1);
  dense[0].transform = {1, 0, 0, 1, 0, 0};  // in the middle
  const auto kept = scene::make_picture_content(std::move(dense), {});
  const Frame d = KeptScenes::frame({KeptScenes::layer(kept, KeptScenes::even(1, 0, false, 0, 0), 1, 1)}, 160, 96);
  for (const DeviceClass c : kClasses)
    for (const bool alone : {false, true}) {
      auto dev = gpu::trace::TraceDevice::running(c);
      NodeFrame f(*dev, registry(fronted()), d, nothing(), {160, 96}, 1, {}, nullptr, {}, true, LightSteps::Cpu, nullptr, {}, alone);
      ASSERT_TRUE(f.error.empty()) << f.error;
      const auto in = graph::instantiate(f.ic);
      ASSERT_TRUE(in.instance) << in.error;
      std::set<std::string> by;
      for (const graph::Work& w : in.instance->works) by.insert(w.implementation);
      const bool cpu = c == DeviceClass::AppleTile;
      EXPECT_EQ(by.contains("coverage2d.layer.packed"), cpu);
      EXPECT_EQ(by.contains(alone ? "coverage2d.parts" : "coverage2d.layer"), !cpu);
      EXPECT_EQ(f.makers, alone && !cpu ? 1u : 0u);
    }
}

// Each of several uploads is drawn by dispatches of its own: what one lasts is the longest's, and their work the sum.
TEST(CoverageNode, SeveralUploadsLastAsLongAsTheLongest) {
  using namespace parts;
  const auto one = front_counts(upload_of(knots(300, 100))), other = front_counts(upload_of(knots(300, 40)));
  std::vector<graph::Count> all;
  join_counts(all, other), join_counts(all, one);
  ASSERT_EQ(all.size(), one.size());
  for (size_t k = 0; k < all.size(); ++k)
    EXPECT_EQ(all[k].total, one[k].per_dispatch ? std::max(one[k].total, other[k].total) : one[k].total + other[k].total) << all[k].name;
  EXPECT_LT(count_of(all, "any_ns"), count_of(one, "any_ns") + count_of(other, "any_ns"));
  // The pictures of the layers that change are drawn so, and by the CPU's records where one of them would last too long.
  for (const DeviceClass c : kClasses)
    for (const bool dense : {false, true}) {
      auto dev = gpu::trace::TraceDevice::running(c);
      PicturesWorld world(*dev, fronted());
      const Frame a = knots(300, 100), b = dense ? knots(12'000) : knots(300, 40);
      const auto drawn = DrawnLayers::make({{a->overlay[0], 1920, 1080, 1}, {b->overlay[0], 1920, 1080, 1}}, nothing(), nullptr);
      const auto got = run_pictures(world, drawn, nothing(), nullptr, false);
      EXPECT_EQ(got.error, "");
      EXPECT_EQ(got.member, dense && c == DeviceClass::AppleTile ? "coverage2d.layers.records" : "coverage2d.layers");
    }
}

// A pass that reads the places reads the pictures too, at the addresses in them, so it names them as the places pass does: the
// memory of a picture is given on after the last pass that names it, and one that is not named is drawn as what lies there since.
TEST(CoverageNode, WhatReadsThePlacesNamesThePictures) {
  graph::Registry all(*registry(fronted()));
  register_layers2d(all, fronted());
  std::string error;
  const auto reg = all.freeze(&error);
  ASSERT_TRUE(reg) << error;
  const auto pictures = [](const graph::PassTemplate& p) {
    std::set<std::pair<uint32_t, int32_t>> out;  // by port and element
    for (const graph::UseTemplate& u : p.uses)
      if (u.slot.space == graph::SlotRef::Space::Input) out.insert({u.slot.index, u.slot.element});
    return out;
  };
  const std::tuple<std::string, size_t, std::set<std::string>> kinds[] = {
      {kKind, 5, {kRecords, kFrontGroups}}, {kLayersKind, 4, {"coverage2d.layers.records", "coverage2d.layers.groups"}}, {kSoftKind, 1, {"coverage2d.soft"}}};
  for (const auto& [kind, ports, expected] : kinds) {
    std::set<std::string> seen;
    for (const graph::Implementation* m : reg->members(kind, kGroup)) {
      graph::InputShape made;
      made.from = graph::InputShape::From::Node;
      graph::NodeShape shape;
      shape.kind = kind;
      shape.shape = {{"room", graph::Value::u32(2)}};
      shape.inputs.assign(ports, {made, made});
      graph::PlanContext pc;
      for (const DeviceClass c : kClasses) {
        if (!m->runs_on(c)) continue;
        pc.device_class = c;
        const graph::Fragment f = m->exec.plan(std::span(&shape, 1), pc);
        const auto places = std::ranges::find(f.slots, "places", &graph::SlotTemplate::role);
        const auto writes = std::ranges::find(f.passes, kPlacesPass, &graph::PassTemplate::name);
        EXPECT_EQ(places == f.slots.end(), writes == f.passes.end()) << m->id;
        if (places == f.slots.end() || writes == f.passes.end()) continue;
        const auto named = pictures(*writes);
        EXPECT_EQ(named.size(), kind == kSoftKind ? 2u : 4u) << m->id;
        size_t readers = 0;
        for (const graph::PassTemplate& p : f.passes) {
          const auto reads = [&](const graph::UseTemplate& u) { return u.access == gpu::Access::Read && u.slot == graph::SlotRef::own(uint32_t(places - f.slots.begin())); };
          if (std::ranges::none_of(p.uses, reads)) continue;
          ++readers;
          const auto own = pictures(p);
          for (const auto& [port, element] : named) EXPECT_TRUE(own.contains({port, element})) << m->id << ": " << p.name << " says nothing of element " << element << " of port " << port;
        }
        EXPECT_GT(readers, 0u) << m->id;
        seen.insert(m->id);
      }
    }
    EXPECT_EQ(seen, expected);
  }
}

// A step with kept layers is one pass that lays them and what its runs show, each a node of its own; what shows nothing is
// in neither. A draw that blends by what lies below it is one run with all of that.
TEST(CoverageNode, AStepWithKeptLayersIsLaidOfItsRuns) {
  testing::KeptScenes make(3);
  const auto ground = make.content(200, 2, true, false), small = make.content(20, 2, false, false);
  using K = testing::KeptScenes;
  const auto layer = [](const K::Content& c, double x, uint32_t entity) { return K::layer(c, K::even(1, 0, false, x, 0), 1, entity); };
  const scene::Draw2 one = square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 9);
  auto clear = one, shade = one, light = layer(small, 3, 3);
  clear.opacity = 0;
  shade.blend = schema::BlendMode::Multiply;
  light.blend = schema::BlendMode::Plus;
  const auto below = layer(ground, 0, 1), over = layer(small, 5.5, 2), beside = layer(small, 4000, 4);
  struct Found {
    std::vector<uint32_t> under;  // by run
    std::vector<size_t> draws;
    uint32_t layers = 0, ends = 0;  // of groups that are laid
    bool operator==(const Found&) const = default;
  };
  const auto found = [&](std::vector<scene::Draw2> draws, std::vector<scene::DrawGroup> groups = {}) {
    const Frame d = K::frame(std::move(draws), 160, 96, std::move(groups));
    auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
    NodeFrame f(*dev, registry(fronted()), d, nothing(), {160, 96});
    EXPECT_TRUE(f.error.empty()) << f.error;
    const auto in = graph::instantiate(f.ic);
    EXPECT_TRUE(in.instance) << in.error;
    if (!in.instance) return Found{};
    // What one part's pack pass asks for sizes that part and no other.
    for (const graph::CapacityId& c : in.instance->capacities)
      if (c.kind == kLayerKind) EXPECT_FALSE(c.node.is_zero()) << c.role;
    const auto r = record_unit(f, *in.instance, 0);
    EXPECT_TRUE(r.error.empty()) << r.error;
    if (r.frame) r.frame->release();
    const FrameLayers::Step* s = f.data->cut(d->overlay[0]->hash);
    const graph::Unit& u = in.instance->units.at(0);
    EXPECT_EQ(node_passes(u, kStackPass).size(), s ? 1u : 0u);
    const size_t drawn = node_passes(u, "coverage2d.draws").size() + node_passes(u, kComposePass).size();
    if (!s) {
      EXPECT_EQ(drawn, 1u);
      return Found{};
    }
    Found out{{}, {}, uint32_t(s->stack->paints.size())};
    for (const LayerStack::Piece& p : s->stack->pieces)
      if (p.kind != LayerStack::Piece::Run) ++out.ends;
      else out.under.push_back(p.at);
    std::set<ir::Hash> steps;  // two runs of the same draws are one node
    for (uint32_t k = 0; k < s->runs; ++k) {
      const auto& run = *f.data->drawn()->overlay[s->first + k];
      out.draws.push_back(run.draws.size()), steps.insert(run.hash);
    }
    EXPECT_EQ(drawn, steps.size());
    return out;
  };
  EXPECT_EQ(found({below, over, clear, beside}), (Found{{}, {}, 2}));
  EXPECT_EQ(found({below, over, clear, beside, one, over}), (Found{{2}, {1}, 3}));
  EXPECT_EQ(found({below, over, light, one, over}), (Found{{2}, {2}, 3}));  // one that adds light is as any draw
  EXPECT_EQ(found({one, below, clear, one, beside, one, over, one}), (Found{{0, 1, 2}, {1, 2, 1}, 2}));
  EXPECT_EQ(found({below, one, over, shade, one, over, one}), (Found{{0, 1}, {5, 1}, 1}));
  EXPECT_EQ(found({below, shade}), Found{});
  // A group with layers is laid with them, its clip and its mask runs of their own; one that multiplies inside it leaves it drawn.
  EXPECT_EQ(found({below, over, one}, {{.first = 0, .last = 2, .opacity = .5f}}), (Found{{2}, {1}, 2, 2}));
  EXPECT_EQ(found({below, one, over, one, over, one, one}, {{.first = 1, .last = 7, .mask_first = 5, .mask = schema::MaskKind::Alpha, .clipped = true}, {.first = 3, .last = 5, .opacity = .5f}}),
            (Found{{2}, {1, 1, 2}, 3, 4}));
  EXPECT_EQ(found({below, over, shade, one}, {{.first = 1, .last = 3, .opacity = .5f}}), (Found{{1}, {3}, 1}));
  EXPECT_EQ(found({below, one, over}, {{.first = 1, .last = 3, .clipped = true}}), (Found{{1}, {2}, 1}));  // it cuts each draw
  // One set apart is as one draw; a multiplied one inside it needs nothing of what is below the group. A clip holds all of its.
  EXPECT_EQ(found({below, shade, over, one, over}, {{.first = 1, .last = 4, .opacity = .5f}}), (Found{{1}, {3}, 2}));
  EXPECT_EQ(found({over, one, shade, one, over}, {{.first = 1, .last = 4, .clipped = true}}), (Found{{0}, {4}, 1}));
  // Past the most runs the lowest are one.
  std::vector<scene::Draw2> many;
  for (uint32_t i = 0; i < kMostRuns + 2; ++i) many.push_back(one), many.push_back(over);
  Found lowest;
  for (uint32_t i = 0; i < kMostRuns; ++i) lowest.under.push_back(i), lowest.draws.push_back(i ? 1 : 5);
  lowest.layers = kMostRuns;
  EXPECT_EQ(found(many), lowest);
  // Of many groups the front ones are laid, as far as runs go: here a run and a mask each.
  many.clear();
  std::vector<scene::DrawGroup> shots;
  for (uint32_t i = 0; i < 40; ++i) {
    shots.push_back({.first = 3 * i, .last = 3 * i + 3, .mask_first = 3 * i + 2, .mask = schema::MaskKind::Alpha});
    many.push_back(over), many.push_back(one), many.push_back(one);
  }
  const Found front = found(many, shots);
  EXPECT_EQ(front.layers, 3u);
  EXPECT_EQ(front.ends, 6u);
  EXPECT_EQ(front.under, (std::vector<uint32_t>{0, 1, 2, 3}));
}

// Of layers that would take more than a frame's share of memory the largest are drawn in the frame, whoever drew before.
// Frames that are begun at once name the same new parts: one of them lays each out, and the others take what it found.
TEST(CoverageNode, FramesBegunTogetherLayAPartOutOnce) {
  using coverage2d::testing::KeptScenes;
  KeptScenes make(9);
  const auto content = make.content(300, 30, true, false);
  const Frame f = KeptScenes::frame({KeptScenes::layer(content, KeptScenes::even(1, 0, false, .4, 0), 1, 1)}, 640, 400);
  const auto store = std::make_shared<LayerStore>();
  std::vector<FrameReads> reads(8);
  {
    std::vector<std::jthread> frames;
    for (FrameReads& r : reads) frames.emplace_back([&] { r = read_layers(*f, 640, 400, coverage2d::testing::scene_images, store); });
  }
  ASSERT_TRUE(reads[0].layers);
  EXPECT_GT(reads[0].layers->parts(), 0u);
  EXPECT_EQ(store->laid_out(), reads[0].layers->parts());
}

// The pictures of cards that are drawn for every frame lie in resident memory from the second frame on that has them: not one that comes for one frame, nor one without room.
TEST(CoverageNode, ThePicturesOfDrawnCardsThatStandLieInResidentMemory) {
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  view3d::TestStore residents(*dev);
  PicturesSeen seen;
  const auto spot = scene::make_picture_content({square(200, {1, 0, 0, 1, 0, 0}, {1, .5f, .2f, 1}, 0)});
  const auto cards = [&](std::vector<double> blurs) {
    std::vector<DrawnCard> all;
    std::vector<DrawnCards::Input> laid;
    for (const double by : blurs) {
      scene::Draw2 blurred = square(200, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 0);
      scene::paint_with(blurred, scene::make_soft_picture(spot, {by, by}, schema::Interpolation::Encoded, true), {1, 0, 0, 1, 0, 0}, scene::Vec4{.2f, .3f, .4f, 1}, 1, false);
      DrawnCard& c = all.emplace_back();
      c.content = scene::make_picture_content({blurred}), c.to = {1, 0, 0, -1, 320, 200};
      c.place = drawn_place({-100, -100, 100, 100}, c.to, 640, 400);
      laid.push_back(DrawnCards::lay(c, coverage2d::testing::scene_images));
      EXPECT_TRUE(laid.back().upload) << laid.back().upload.refusal;
    }
    return std::make_shared<DrawnCards>(std::move(all), std::move(laid));
  };
  // By card, how many of its pictures lie there, and whether the frame carries words of its own.
  const auto after = [&](std::vector<double> blurs, uint64_t room) {
    const auto frame = cards(std::move(blurs));
    DrawnCards::keep_pictures({&frame, 1}, residents, seen, room);
    std::vector<std::pair<size_t, bool>> out;
    for (const auto& in : frame->laid()) {
      const auto& of = in.upload.paints.sources;
      EXPECT_FALSE(of.empty());
      out.push_back({size_t(std::ranges::count_if(of, [](const auto& s) { return s.resident.has_value(); })), in.upload.paints.own_words != 0});
    }
    EXPECT_EQ(frame->residents() != nullptr, std::ranges::any_of(out, [](const auto& o) { return o.first > 0; }));
    return out;
  };
  using Out = std::vector<std::pair<size_t, bool>>;
  constexpr uint64_t kRoom = uint64_t(1) << 30;
  EXPECT_EQ(after({9, 12}, kRoom), (Out{{0, true}, {0, true}}));
  EXPECT_EQ(after({9, 15}, kRoom), (Out{{1, false}, {0, true}}));
  EXPECT_EQ(after({9, 18}, kRoom), (Out{{1, false}, {0, true}}));
  EXPECT_EQ(after({9, 18}, 100), (Out{{0, true}, {0, true}}));
  EXPECT_EQ(after({9, 18}, kRoom), (Out{{1, false}, {1, false}}));
  DrawnCards::keep_pictures({}, residents, seen, kRoom);  // a frame without any
  EXPECT_EQ(after({9, 18}, kRoom), (Out{{0, true}, {0, true}}));
  // What comes beside them has none of theirs written again.
  const auto lie = [&](const std::vector<double>& blurs) {
    std::set<ir::Hash> out;
    for (int frames = 2; frames--;) {
      const auto frame = cards(blurs);
      DrawnCards::keep_pictures({&frame, 1}, residents, seen, kRoom);
      for (uint32_t i = 0; frame->residents() && i < frame->residents()->size(); ++i) out.insert(frame->residents()->key(i).content);
    }
    return out;
  };
  const auto two = lie({9, 12}), three = lie({15, 9, 12});
  EXPECT_EQ(two.size(), 2u);
  EXPECT_EQ(three.size(), 3u);
  EXPECT_TRUE(std::ranges::includes(three, two));
}

// What paints a new part's draws lies in resident memory once, for all its parts and for the frames that may make them: not for one that is made again long after.
TEST(CoverageNode, ThePartsOfALayerReadTheirPicturesFromResidentMemory) {
  using coverage2d::testing::KeptScenes;
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  view3d::TestStore residents(*dev);
  const auto spot = scene::make_picture_content({square(200, {1, 0, 0, 1, 0, 0}, {1, .5f, .2f, 1}, 0)});
  scene::Draw2 blurred = square(1500, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 0);
  scene::paint_with(blurred, scene::make_soft_picture(spot, {9., 9.}, schema::Interpolation::Encoded, true), {1, 0, 0, 1, 0, 0}, scene::Vec4{.2f, .3f, .4f, 1}, 1, false);
  const Frame f = KeptScenes::frame({KeptScenes::layer(scene::make_picture_content({blurred}), KeptScenes::even(1, 0, false, .4, 0), 1, 1)}, 3000, 400);
  const auto store = std::make_shared<LayerStore>();
  std::shared_ptr<const LayerData> before;  // the frame begun last
  for (uint32_t frame = 0; frame <= LayerStore::kBegun; ++frame) {
    const FrameReads reads = read_layers(*f, 3000, 400, coverage2d::testing::scene_images, store);
    ASSERT_TRUE(reads.layers);
    std::vector<LayerName> names = reads.layers->steps.at(0).laid.names;
    for (const StepLayers& r : reads.layers->read) names.insert(names.end(), r.names.begin(), r.names.end());
    ASSERT_GT(names.size(), 1u);
    const LayerResidents lie{residents, uint64_t(1) << 30, names};
    const auto data = LayerData::make(reads.layers->contents, store, nullptr, nullptr, {&reads.data, 1}, &lie);
    const bool young = frame < LayerStore::kBegun;
    ASSERT_EQ(data->residents() != nullptr, young) << frame;
    before = data;
    if (frame && young) continue;  // it reads what another made
    size_t read = 0;
    for (const LayerName& n : names) {
      const LayerInput* in = data->build(n, coverage2d::testing::scene_images);
      ASSERT_TRUE(in && in->upload) << in->upload.refusal;
      const PaintTable& t = in->upload.paints;
      read += t.sources.size();
      for (const auto& s : t.sources) EXPECT_EQ(s.resident.has_value(), young);
      EXPECT_EQ(t.own_words == 0, young || t.sources.empty());
    }
    EXPECT_GT(read, young ? data->residents()->size() : 0);
  }
  // They hold the package, so none outlives the frames.
  before = nullptr;
  std::vector<LayerName> names;
  {
    const FrameReads reads = read_layers(*f, 3000, 400, coverage2d::testing::scene_images, store);
    names = reads.layers->steps.at(0).laid.names;
    for (const LayerName& n : names) ASSERT_TRUE(reads.data->build(n, coverage2d::testing::scene_images));  // made again
    EXPECT_TRUE(std::ranges::any_of(names, [&](const LayerName& n) { return !store->begun(n).empty(); }));
  }
  EXPECT_TRUE(std::ranges::all_of(names, [&](const LayerName& n) { return store->begun(n).empty(); }));
}

TEST(CoverageNode, AFrameReadsNoMoreThanItsShareOfMemory) {
  coverage2d::testing::KeptScenes make(7);
  const std::array contents{make.content(400, 3, true, false), make.content(60, 3, true, false)};
  std::vector<scene::Draw2> draws;
  for (uint32_t i = 0; i < 2; ++i) draws.push_back(coverage2d::testing::KeptScenes::layer(contents[i], coverage2d::testing::KeptScenes::even(1, 0, false, 3, 0), 1, i + 1, .5f));
  const auto f = coverage2d::testing::KeptScenes::frame(std::move(draws), 160, 96);
  const auto store = std::make_shared<LayerStore>();
  const auto read = [&](uint64_t most, const std::shared_ptr<LayerStore>& by) {
    std::vector<ir::Hash> out;
    if (const auto got = read_layers(*f, 160, 96, coverage2d::testing::scene_images, by, nullptr, nullptr, most); got.layers) {
      EXPECT_TRUE(got.data);
      for (const auto& c : got.layers->contents) out.push_back(c->hash);
    }
    return out;
  };
  EXPECT_EQ(read(kMostLayerBytes, store).size(), 2u);
  std::array<std::array<uint64_t, 2>, 3> takes{};  // of each, and of both: what they are taken to need, and the most
  const auto all = read_layers(*f, 160, 96, coverage2d::testing::scene_images, store);
  for (const LayerName& n : all.layers->steps.at(0).laid.names)
    if (const auto facts = all.data->facts(n, coverage2d::testing::scene_images)) {
      for (const size_t of : {size_t(n.content == contents[1]->hash), size_t(2)})
        takes[of][0] += 4 * (uint64_t(facts->place.first()) + facts->words), takes[of][1] += 4 * (uint64_t(facts->place.first()) + facts->most_words);
    }
  // The least limit that they are within: the most that they take stays under 15/8 of it.
  const auto least = [&](size_t of) { return std::max(takes[of][0], (takes[of][1] + 14) / 15 * 8); };
  const uint64_t bytes = least(2), own[2] = {least(0), least(1)};
  ASSERT_LT(own[1], own[0]);
  EXPECT_EQ(read(bytes, store).size(), 2u);
  EXPECT_EQ(read(bytes - 1, store), std::vector{contents[1]->hash});
  EXPECT_EQ(read(bytes - 1, std::make_shared<LayerStore>()), std::vector{contents[1]->hash});
  EXPECT_TRUE(read(16, store).empty());

  // It is the lowest that the frame draws itself, whatever its size, but for one that takes too much alone.
  const auto over = [&](size_t lowest, uint64_t most) {
    std::vector<scene::Draw2> by;
    for (uint32_t i = 0; i < 2; ++i) by.push_back(coverage2d::testing::KeptScenes::layer(contents[(lowest + i) % 2], coverage2d::testing::KeptScenes::even(1, 0, false, 3, 0), 1, i + 1, .5f));
    return read_layers(*coverage2d::testing::KeptScenes::frame(std::move(by), 160, 96), 160, 96, coverage2d::testing::scene_images, store, nullptr, nullptr, most).drawn;
  };
  EXPECT_EQ(over(0, bytes - 1), std::vector{contents[0]->hash});
  EXPECT_EQ(over(1, bytes - 1), std::vector{contents[1]->hash});
  EXPECT_EQ(over(1, own[0] - 1), std::vector{contents[0]->hash});
  EXPECT_TRUE(over(0, bytes).empty());

  // One of gradients may need far more than it is taken to. It is read only where all its tiles would find room if full.
  for (int k = 0; k < 20; ++k) {
    const auto ground = make.content(900, 0, true, false);
    const auto g = coverage2d::testing::KeptScenes::frame({coverage2d::testing::KeptScenes::layer(ground, coverage2d::testing::KeptScenes::even(1, 0, false, 3, 0), 1, 1, 1)}, 160, 96);
    const auto reads = read_layers(*g, 160, 96, coverage2d::testing::scene_images, store);
    uint64_t need = 0, full = 0;
    for (const LayerName& n : reads.layers->steps.empty() ? reads.layers->read.at(0).names : reads.layers->steps.at(0).laid.names) {
      const auto facts = reads.data->facts(n, coverage2d::testing::scene_images);
      need += 4 * (uint64_t(facts->place.first()) + facts->words), full += 4 * (uint64_t(facts->place.first()) + facts->most_words);
    }
    if (full < 3 * need) continue;  // of one colour
    const auto drawn = [&](uint64_t most) { return read_layers(*g, 160, 96, coverage2d::testing::scene_images, store, nullptr, nullptr, most).drawn; };
    EXPECT_EQ(drawn(need), std::vector{ground->hash});
    EXPECT_EQ(drawn(full / 2), std::vector{ground->hash});
    EXPECT_TRUE(drawn(full / 15 * 8 + 16).empty());
    return;
  }
  FAIL() << "no ground of a gradient";
}

// A part is given half as much room again as it is taken to need. Where one took more, the others of its content are given as
// much for their size, but not in a frame that had asked, whose sizes must agree. None is given more than it can take.
TEST(CoverageNode, APartsRoomFollowsWhatOthersOfItsContentTook) {
  coverage2d::testing::KeptScenes make(7);
  const auto content = make.content(60, 3, true, false);
  const LayerName one{content->hash, {1, 1}, 0, 0}, other{content->hash, {2, 2}, 0, 0}, foreign{make.content(30, 3, true, false)->hash, {1, 1}, 0, 0};
  LayerFacts facts;
  facts.words = 1000, facts.most_words = 4000;
  const auto store = std::make_shared<LayerStore>();
  const auto began = LayerData::make({content}, store);
  EXPECT_EQ(began->room(one, facts, std::nullopt), 1500u);
  EXPECT_EQ(began->room(one, facts, 2000), 2000u);  // it is made again with what it took
  EXPECT_EQ(began->room(one, facts, std::nullopt), 1500u);
  const auto next = LayerData::make({content}, store);
  EXPECT_EQ(next->room(other, facts, std::nullopt), 2200u);
  EXPECT_EQ(next->room(foreign, facts, std::nullopt), 1500u);
  store->found(one, facts, 3990);
  EXPECT_EQ(LayerData::make({content}, store)->room(other, facts, std::nullopt), 4000u);
  EXPECT_EQ(next->room(other, facts, std::nullopt), 2200u);
  facts.packed = true;
  EXPECT_EQ(store->room(foreign, facts), 1000u);  // as it was counted
}

// The pictures of the layers that change go through one node: by the front passes, or all by the CPU's records where they
// refuse one of them. Kept pictures among their draws are its inputs, once each.
TEST(CoverageNode, TheLayersThatChangeAreDrawnTogether) {
  using coverage2d::testing::KeptScenes;
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  test::PicturesWorld world(*dev, fronted());
  const auto step = [](std::vector<scene::Draw2> draws) { return frame({std::move(draws)})->overlay[0]; };
  const auto plain = step({square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1)});
  scene::Draw2 light = square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1);
  light.blend = schema::BlendMode::Plus;
  const auto adds = step({light});
  KeptScenes make(7);
  const auto kept = make.content(60, 3, true, false);
  std::vector<scene::Draw2> held{KeptScenes::layer(kept, KeptScenes::even(1, 0, false, 3, 0), 1, 1, .5f)};
  const auto reads = KeptScenes::frame(std::move(held), 160, 96)->overlay[0];
  const auto run = [&](std::vector<LayerPicture> list, bool cells = true) {
    const auto store = std::make_shared<LayerStore>();
    const auto drawn = DrawnLayers::make(list, coverage2d::testing::scene_images, cells ? store->cells() : nullptr);
    auto got = test::run_pictures(world, drawn, coverage2d::testing::scene_images, store, false);
    EXPECT_EQ(got.error, "");
    return std::pair{drawn, got.member};
  };
  LayerCells cells;
  EXPECT_EQ(cells.box(*plain, coverage2d::testing::scene_images), (std::array<double, 4>{-9, -9, 9, 9}));
  EXPECT_EQ(cells.box(*step({}), coverage2d::testing::scene_images), std::nullopt);
  EXPECT_EQ(run({{plain, 160, 96, 1}, {plain, 40, 500, 2}, {plain, 17, 16, 1}}).second, "coverage2d.layers");
  const auto [mixed, member] = run({{plain, 160, 96, 1}, {adds, 33, 16, 1}, {plain, 16, 16, 1}});
  EXPECT_EQ(member, "coverage2d.layers.groups");
  EXPECT_EQ(mixed->tiles(), 60u + 3 + 1);
  EXPECT_EQ(mixed->pictures()[2].tile, 63u);
  const auto [twice, by] = run({{reads, 160, 96, 1}, {plain, 16, 16, 1}, {reads, 160, 96, 1}});
  EXPECT_EQ(by, "coverage2d.layers.groups");
  EXPECT_FALSE(twice->names().empty());
  EXPECT_EQ(twice->pictures()[0].reads, twice->pictures()[2].reads);
  EXPECT_EQ(twice->names().size(), twice->pictures()[0].reads.size());
  EXPECT_TRUE(run({{reads, 160, 96, 1}}, false).first->names().empty());
  std::vector<scene::Draw2> deep;  // more in a tile than the front passes take
  for (uint32_t i = 0; i < 600; ++i) deep.push_back(square(9, {1, 0, 0, 1, .01f * float(i), 0}, {1, 1, 1, .01f}, i + 1));
  EXPECT_EQ(run({{plain, 160, 96, 1}, {step(deep), 32, 32, 1}}).second, "coverage2d.layers.records");
  EXPECT_THROW(DrawnLayers::make({{plain, 0, 16, 1}}, coverage2d::testing::scene_images, nullptr), std::invalid_argument);
}

// Of what the front passes could draw, the CPU keeps the steps of few points, unless the frame leaves those to the GPU.
TEST(CoverageNode, AStepOfFewPointsIsTheCpusWhereTheFrameSaysSo) {
  const scene::Draw2 one = square(9, {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1);
  scene::Draw2 clear = one;
  clear.opacity = 0;
  const Frame few = frame({{one, clear}}), enough = frame({{one, one}});
  Options o;
  o.front_from = bin::drawn_points(*enough, 0);
  EXPECT_EQ(*o.front_from, 2 * bin::drawn_points(*few, 0));
  const auto reg = registry(o);
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  for (const Frame& d : {few, enough}) {
    NodeFrame f(*dev, reg, d, nothing(), {160, 96});
    ASSERT_TRUE(f.error.empty()) << f.error;
    const auto in = graph::instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(f.fronted(*in.instance), d == enough);
    EXPECT_EQ(f.data->find_front(d->overlay[0]->hash) != nullptr, d == enough);  // nor is its input laid out
  }
  // The steps of a blurred frame count together, equal ones once; one that draws nothing stays the CPU's.
  scene::Draw2 moved = one;
  moved.transform[4] += .5f;
  for (const auto& [d, front] : {std::pair{frame({{one}, {moved}}), true}, {frame({{one}, {one}}), false}, {frame({{one}, {moved}, {clear}}), true}}) {
    NodeFrame f(*dev, reg, d, nothing(), {160, 96}, uint32_t(d->overlay.size()));
    ASSERT_TRUE(f.error.empty()) << f.error;
    const auto in = graph::instantiate(f.ic);
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(f.data->find_front(d->overlay[0]->hash) != nullptr, front);
    if (d->overlay.size() == 3) EXPECT_EQ(f.data->find_front(d->overlay[2]->hash), nullptr);
  }
  // As shipped, neither is enough.
  NodeFrame f(*dev, registry(Options{}), enough, nothing(), {160, 96});
  ASSERT_TRUE(f.error.empty()) << f.error;
  const auto in = graph::instantiate(f.ic);
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_FALSE(f.fronted(*in.instance));
  // Of a step that draws nothing the front passes have nothing to draw either way.
  for (const auto& [d, front] : {std::pair{few, true}, {enough, true}, {frame({{clear}}), false}}) {
    NodeFrame g(*dev, registry(Options{}), d, nothing(), {160, 96}, 1, {}, nullptr, {}, true, LightSteps::Gpu);
    ASSERT_TRUE(g.error.empty()) << g.error;
    const auto at = graph::instantiate(g.ic);
    ASSERT_TRUE(at.instance) << at.error;
    EXPECT_EQ(g.fronted(*at.instance), front);
  }
}

TEST(CoverageNode, ABrokenPromiseIsNamed) {
  const auto reg = registry(Options{});
  const auto judge = reg->members(kKind, kGroup)[1]->exec.judge;
  std::array<uint32_t, K_WORDS> report{};
  const auto say = [&] {
    const std::span<const std::byte> bytes = std::as_bytes(std::span(report));
    return judge(0, std::span(&bytes, 1));
  };
  for (uint32_t k = 0; k < B_COUNT; ++k) report[K_PAIRS + 2 * k] = report[K_PAIRS + 2 * k + 1] = k;
  EXPECT_TRUE(say().fits());
  report[K_PAIRS + 2 * B_ENTRIES + 1] = 40;
  const auto entries = say();
  ASSERT_TRUE(entries.broken);
  EXPECT_STREQ(entries.broken->what.text(), "coverage2d: tile entries");
  EXPECT_EQ(entries.broken->promised, uint64_t(B_ENTRIES));
  EXPECT_EQ(entries.broken->reported, 40u);
  report[K_PAIRS + 2 * B_ENTRIES + 1] = 0;
  report[K_ERROR + 5] = 1;
  EXPECT_FALSE(say().fits());
  EXPECT_FALSE(judge(0, {}).fits());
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

TEST(CoverageNode, SeveralOverlaysHaveRoomForTheirStoredTilesAlone) {
  auto dev = gpu::trace::TraceDevice::running(DeviceClass::VulkanCore);
  const auto at = [](float x) { return square(9, {1, 0, 0, 1, x, 0}, {1, 1, 1, 1}, 1); };
  // What RefusalsAreNamed's single one is refused for: that would have to be drawn to know its size.
  NodeFrame f(*dev, registry(), frame({{at(0)}, {at(0.5f)}}), nothing(), {160, 96}, 2, {{"slot_bytes_limit", 65536}});
  ASSERT_TRUE(f.error.empty()) << f.error;
  const auto in = graph::instantiate(f.ic);
  EXPECT_TRUE(in.instance) << in.error;
}

// A tile of a thousand draws in groups is no longer than either device lets a dispatch be (hard_dispatch_ns).
TEST(CoverageNode, DeepTilesAreNotRefused) {
  for (const DeviceClass c : kClasses)
    for (int kind = 0; kind < 5; ++kind) {
      const auto s = kind < 4 ? testing::stacked(kind) : testing::loops();
      auto dev = gpu::trace::TraceDevice::running(c);
      NodeFrame f(*dev, registry(), testing::frame_of(s), nothing(), {uint32_t(s.width), uint32_t(s.height)});
      ASSERT_TRUE(f.error.empty()) << f.error;
      const auto in = graph::instantiate(f.ic);
      EXPECT_TRUE(in.instance) << kind << ": " << in.error;
    }
}

TEST(CoverageNode, EveryLoopHasAPrice) {
  for (const CostRow& r : cost_rows()) {
    std::set<std::string> names;
    for (const auto& n : r.compose.counts) {
      EXPECT_GT(n.price.value(), 0u) << n.name;
      names.insert(n.name);
    }
    EXPECT_EQ(names, (std::set<std::string>{kEdgedTiles, kEdgedEntries, kEdgedPayload, kEdgedDepth, kComplexTiles,
                                            kComplexEntries, kComplexMasks, kComplexDepth, kLevelEntries}));
    EXPECT_GT(r.compose.fixed.value(), 0u);
    EXPECT_GT(r.compose.unit.value(), 0u);
    EXPECT_EQ(r.compose.provenance, graph::Cost::Provenance::Provisional);
    EXPECT_EQ(r.compose.dispatches, kComposeDispatches);
    EXPECT_GT(r.ids.value(), 0u);
  }
  EXPECT_EQ(cost_rows().size(), std::size(kClasses));
}

}  // namespace
}  // namespace palladion::render::coverage2d::test
