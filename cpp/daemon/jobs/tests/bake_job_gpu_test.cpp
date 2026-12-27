// The `bake` job in process, on this host's device (src/bake.cpp): a flag that is worked out by turns of build and bake, as the
// Python runner does it. What the solver itself gives is cpp/sim's to test.
#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <set>

#include "bake_build.h"
#include "jobs_fixture.h"
#include "palladion/ir/shape_block.h"
#include "palladion/sim/run.h"

namespace {

using namespace palladion::daemon::jobs::test;
using palladion::eval::test::Flag;
using palladion::eval::test::Package;
using palladion::eval::test::Plume;
using palladion::daemon::Waiting;
using P = S::PropertyId;

struct Studio {
  Daemon daemon;
  fs::path pkg = daemon.dir / "scene.pldn";
  std::string hash;
  Studio() {
    daemon.roots.cache = daemon.dir / "cache";
    daemon.roots.blobs = daemon.dir / "blobs";
    fs::create_directories(daemon.roots.blobs);
  }
  std::array<std::uint8_t, 32> start() { return palladion::sim::Store{daemon.roots.blobs}.put(std::vector<std::uint8_t>(64, 1)); }
  const W::BuildReply& build(Package& f) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateBuildRequestDirect(b, schema_id(), pkg.c_str(), 1));
    const auto* r = daemon.call<W::BuildReply>("build", b, {f.wire()});
    EXPECT_TRUE(r->outcome()->ok()) << diagnostics(r->outcome());
    hash = r->package_hash()->str();
    return *r;
  }
  const W::BakeReply& bake(std::int64_t until = std::numeric_limits<std::int64_t>::max(), double seconds = 0) {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(W::CreateBakeRequestDirect(b, schema_id(), pkg.c_str(), hash.c_str(), until, seconds));
    return *daemon.call<W::BakeReply>("bake", b);
  }
  std::array<std::uint8_t, 32> nothing() { return palladion::sim::Store{daemon.roots.blobs}.put(std::vector<std::uint8_t>(512, 1)); }
  /// The blobs that the package draws a flag or a smoke from, in order.
  std::vector<std::string> drawn(const Flag& f) { return drawn(f.cloth); }
  std::vector<std::string> drawn(std::uint32_t node) {
    std::ifstream in(pkg, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    ir::Diagnostics d;
    const auto c = ir::parse_container(bytes, ir::Verify::Full, d);
    std::vector<std::string> out;
    const auto add = [&](std::uint32_t blob) {
      const auto* id = c->package()->blobs()->Get(blob)->digest()->bytes();
      out.emplace_back(id->begin(), id->end());
    };
    const S::Node& n = *c->package()->composition()->nodes()->Get(node);
    if (const S::Surface* f = n.kind_as_Surface())
      for (const auto* s : *f->source_as_SampledMesh()->samples()) add(s->points());
    else
      for (const auto* s : *n.kind_as_Density()->gas()->samples()) add(s->bricks());
    return out;
  }
};

TEST(BakeJob, StoppedAgainAndAgainInOtherDaemonsItGivesTheSameFlag) {
  constexpr std::int64_t kFrames = 12;
  Studio whole;
  Flag flag(whole.start(), 64, kFrames, 3);
  const auto& first = whole.build(flag);
  ASSERT_EQ(first.bakes()->size(), 1u);
  EXPECT_EQ(first.bakes()->Get(0)->done(), 0u); EXPECT_EQ(first.bakes()->Get(0)->of(), 13u);
  EXPECT_EQ(first.bakes()->Get(0)->before(), 3u);
  const auto& all = whole.bake();
  ASSERT_TRUE(all.outcome()->ok()) << diagnostics(all.outcome());
  EXPECT_TRUE(all.whole()); EXPECT_EQ(all.worked_out(), 16u); EXPECT_EQ(all.differed(), 0u);
  EXPECT_EQ(whole.build(flag).bakes()->Get(0)->done(), 13u);
  const auto pictures = whole.drawn(flag);
  ASSERT_EQ(pictures.size(), 13u);
  EXPECT_EQ(std::set(pictures.begin(), pictures.end()).size(), 13u);  // it moves
  const auto& again = whole.bake();
  EXPECT_TRUE(again.whole()); EXPECT_EQ(again.worked_out(), 0u);

  Studio parts;  // one that leaves after each step or in the middle of one
  parts.start();
  std::uint32_t turns = 0, steps = 0;
  for (bool done = false; !done && turns < 60; ++turns) {
    parts.build(flag);
    const auto& r = parts.bake(std::numeric_limits<std::int64_t>::max(), 1e-3 * (turns + 1));
    ASSERT_TRUE(r.outcome()->ok()) << diagnostics(r.outcome());
    EXPECT_EQ(r.repeated(), 0u); EXPECT_EQ(r.differed(), 0u);
    EXPECT_GT(r.worked_out(), 0u);
    steps += r.worked_out(), done = r.whole();
  }
  EXPECT_GT(turns, 2u); EXPECT_EQ(steps, 16u);
  parts.build(flag);
  EXPECT_EQ(parts.drawn(flag), pictures);
}

TEST(BakeJob, ItGoesNoFurtherThanAskedAndAnEditCostsWhatFollowsIt) {
  Studio s;
  Flag flag(s.start(), 64, 12, 3);
  s.build(flag);
  const auto& some = s.bake(5 * flag.frame);
  EXPECT_TRUE(some.outcome()->ok()) << diagnostics(some.outcome());
  EXPECT_TRUE(some.whole());  // all that was asked for
  EXPECT_EQ(some.bakes()->Get(0)->done(), 6u);
  EXPECT_EQ(s.build(flag).bakes()->Get(0)->done(), 6u);
  EXPECT_EQ(s.bake(5 * flag.frame - 1).worked_out(), 0u);
  EXPECT_EQ(s.bake(5 * flag.frame + 1).worked_out(), 1u);  // a time between two samples needs both
  // A film isn't made of a run that isn't whole, and says so.
  s.build(flag);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(W::CreateChunkPlanRequestDirect(b, schema_id(), s.pkg.c_str(), s.hash.c_str(), W::CreateRenderSettingsDirect(b, "preview", 64, 36), "readback", "present"));
  const auto* plan = s.daemon.call<W::ChunkPlanReply>("chunk_plan", b);
  EXPECT_FALSE(plan->outcome()->ok());
  EXPECT_TRUE(has_code(plan->outcome(), "BAKE_UNFINISHED")) << diagnostics(plan->outcome());

  EXPECT_EQ(s.bake().worked_out(), 6u);
  // Nor a finished one of a draft.
  flag.run().draft = true;
  s.build(flag);
  flatbuffers::FlatBufferBuilder f;
  f.Finish(W::CreateChunkPlanRequestDirect(f, schema_id(), s.pkg.c_str(), s.hash.c_str(), W::CreateRenderSettingsDirect(f, "master-1080p", 64, 36), "readback", "present"));
  const auto* finished = s.daemon.call<W::ChunkPlanReply>("chunk_plan", f);
  EXPECT_TRUE(has_code(finished->outcome(), "BAKE_DRAFT")) << diagnostics(finished->outcome());
  flag.run().draft = false;
  s.build(flag);
  const auto before = s.drawn(flag);
  Flag turned(s.start(), 64, 12, 3);
  turned.turns(turned.wind, P::Velocity, {6, 1, 0}, {0, 9, 0}, 8, 10);
  EXPECT_EQ(s.build(turned).bakes()->Get(0)->done(), 9u);
  EXPECT_EQ(s.bake().worked_out(), 4u);
  s.build(turned);
  const auto after = s.drawn(turned);
  ASSERT_EQ(after.size(), before.size());
  EXPECT_TRUE(std::equal(before.begin(), before.begin() + 9, after.begin()));
  EXPECT_NE(before[10], after[10]);
}

TEST(BakeJob, OthersWhoWaitGetTheDeviceAndSeveralFlagsGrowTogether) {
  Studio s;
  Flag one(s.start(), 64, 40, 0, 5, 4);
  {  // a second cloth of the same cut and a run of its own, in another fabric
    S::NodeKindUnion k;
    k.Set(S::SurfaceT(*one.pkg->composition->nodes[one.cloth]->kind.AsSurface()));
    const std::uint32_t second = one.add(std::move(k), 0, "Other");
    S::BakeT run(one.run());
    run.gives = {second}, run.space = second;
    one.along_time(second);
    run.solver.AsClothSolver()->parts[0]->fabric->weight = .3;
    k = {};
    k.Set(std::move(run));
    one.add(std::move(k), 0, "Other");
  }
  ASSERT_EQ(s.build(one).bakes()->size(), 2u);
  s.daemon.waiting = [] { return Waiting::PatientJob; };
  int turns = 0;
  for (bool done = false; !done && turns < 40; ++turns) {
    const auto& r = s.bake();
    ASSERT_TRUE(r.outcome()->ok()) << diagnostics(r.outcome());
    done = r.whole();
    const int a = int(r.bakes()->Get(0)->done()), b = int(r.bakes()->Get(1)->done());
    EXPECT_LE(std::abs(a - b), 31) << a << " " << b;  // a turn is a second of the scene
    EXPECT_LT(r.job_seconds(), 30);
  }
  EXPECT_LT(turns, 40);
}

TEST(BakeJob, WhoeverComesWhileAnotherIsAtWorkWaitsAndSaysSo) {
  Studio s;
  Flag flag(s.start(), 64, 6, 0, 5, 4);
  s.build(flag);
  std::ifstream in(s.pkg, std::ios::binary);
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
  ir::Diagnostics d;
  const auto c = ir::parse_container(bytes, ir::Verify::Full, d);
  ir::Hash start;
  std::ranges::copy(*c->package()->composition()->nodes()->Get(flag.bake)->kind_as_Bake()->run()->bytes(), start.bytes.begin());
  {
    palladion::sim::List other(s.daemon.roots.blobs, start);
    ASSERT_TRUE(other.hold({}));
    const auto& r = s.bake(std::numeric_limits<std::int64_t>::max(), .1);
    EXPECT_TRUE(r.outcome()->ok()) << diagnostics(r.outcome());
    EXPECT_EQ(r.waits_for()->str(), "Cloth"); EXPECT_EQ(r.worked_out(), 0u); EXPECT_FALSE(r.whole());
  }
  const auto& r = s.bake();
  EXPECT_TRUE(r.whole()); EXPECT_EQ(r.worked_out(), 7u); EXPECT_EQ(r.waits_for()->str(), "");
}

TEST(BakeJob, TwoThatAreAlikeAreWorkedOutOnce) {
  Studio s;
  Flag flag(s.start(), 64, 6, 0, 5, 4);
  S::NodeKindUnion k;
  k.Set(S::SurfaceT(*flag.pkg->composition->nodes[flag.cloth]->kind.AsSurface()));
  const std::uint32_t second = flag.add(std::move(k), 0, "Cloth");
  flag.base(second, P::Translation, palladion::eval::test::constant({-1, 0, 2}));
  S::BakeT run(flag.run());
  run.gives = {second}, run.space = second;
  flag.along_time(second);
  k = {};
  k.Set(std::move(run));
  flag.add(std::move(k), 0, "Cloth");
  s.build(flag);
  const auto& r = s.bake();
  EXPECT_TRUE(r.whole()) << diagnostics(r.outcome()); EXPECT_EQ(r.worked_out(), 7u); EXPECT_EQ(r.differed(), 0u);
  s.build(flag);
  EXPECT_EQ(s.drawn(flag.cloth), s.drawn(second));
}

TEST(BakeJob, WhatIsLetGoFallsOnWhatStandsAndLiesThere) {
  Studio s;
  palladion::eval::test::Blocks blocks(2, 40, 6);
  EXPECT_EQ(s.build(blocks).bakes()->Get(0)->called()->str(), "Loose");
  const auto& r = s.bake();
  ASSERT_TRUE(r.whole()) << diagnostics(r.outcome());
  EXPECT_EQ(s.build(blocks).bakes()->Get(0)->done(), 41u);
  std::ifstream in(s.pkg, std::ios::binary);
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
  ir::Diagnostics d;
  const auto c = ir::parse_container(bytes, ir::Verify::Full, d);
  const auto e = palladion::eval::SceneEvaluator::create(*c, d);
  ASSERT_TRUE(e);
  const auto high = [&](std::size_t block, double frame) { return e->evaluate(std::int64_t(frame * double(blocks.frame))).nodes[blocks.blocks[block]].world[14]; };
  EXPECT_NEAR(high(1, 5), .4, 1e-6);
  const double t = 3 / 30.;
  EXPECT_NEAR(high(1, 9), .4 - 9.81 * t * t / 2, 2e-3);
  EXPECT_NEAR(high(1, 9.5), .4 - 9.81 * (3.5 / 30) * (3.5 / 30) / 2, 2e-3) << "between two samples too";
  EXPECT_NEAR(high(0, 40), .1, 3e-4);
  EXPECT_NEAR(high(1, 40), .3, 3e-4);
  EXPECT_EQ(high(1, 38), high(1, 40)) << "and rests";
}

// The ground heaves up under them and bends as it does.
TEST(BakeJob, WhatBendsCarriesWhatLiesOnIt) {
  Studio s;
  palladion::eval::test::Blocks blocks(2, 40);
  const auto u = blocks.b.param(0), v = blocks.b.param(1), x = blocks.b.constant(2) * u - blocks.b.constant(1);
  blocks.on().node = blocks.surface(0, x, blocks.b.constant(2) * v - blocks.b.constant(1), blocks.b.time() * (blocks.b.constant(.2) + blocks.b.constant(.3) * x * x));
  blocks.base(blocks.on().node, P::Translation, palladion::eval::test::constant({0, 0, 0}));
  s.build(blocks);
  const auto& r = s.bake();
  ASSERT_TRUE(r.whole()) << diagnostics(r.outcome());
  s.build(blocks);
  std::ifstream in(s.pkg, std::ios::binary);
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
  ir::Diagnostics d;
  const auto c = ir::parse_container(bytes, ir::Verify::Full, d);
  const auto e = palladion::eval::SceneEvaluator::create(*c, d);
  ASSERT_TRUE(e);
  const auto high = [&](std::size_t block, int frame) { return e->evaluate(frame * blocks.frame).nodes[blocks.blocks[block]].world[14]; };
  for (const int frame : {25, 39}) {
    EXPECT_NEAR(high(0, frame), .1 + .2 * frame / 30., 8e-3) << frame;
    EXPECT_NEAR(high(1, frame), .3 + .2 * frame / 30., 8e-3) << frame;
  }
}

// Copies are held where they begin, let go together, each as large as its row says.
TEST(BakeJob, CopiesFallAsLargeAsEachIs) {
  Studio s;
  palladion::eval::test::Blocks blocks(1, 45, 6);
  blocks.more({1, 2, .5f}, .5f);
  blocks.hold(1, {0, 1, 2});
  s.build(blocks);
  const auto& r = s.bake();
  ASSERT_TRUE(r.whole()) << diagnostics(r.outcome());
  s.build(blocks);
  std::ifstream in(s.pkg, std::ios::binary);
  const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
  ir::Diagnostics d;
  const auto c = ir::parse_container(bytes, ir::Verify::Full, d);
  const auto& bake = *c->package()->composition()->nodes()->Get(blocks.bake)->kind_as_Bake();
  ASSERT_EQ(bake.gives()->size(), 2u);
  const auto& piece = *c->package()->composition()->nodes()->Get(bake.gives()->Get(1))->kind_as_Table()->samples()->Get(0);
  const auto high = [&](std::uint32_t row, std::uint32_t frame) { return flatbuffers::GetRoot<S::ColumnData>(c->resource(piece.values()->Get(0)->index()).data())->singles()->Get(3 * (3 * frame + row) + 2); };
  const float sizes[3]{1, 2, .5f};
  for (std::uint32_t row = 0; row < 3; ++row) {
    EXPECT_EQ(high(row, 5), .5f);
    EXPECT_NEAR(high(row, 9), .5 - 9.81 * .01 / 2, 2e-3);
    EXPECT_NEAR(high(row, 45), .05f * sizes[row], 4e-4f) << row;
  }
}

// A cloth that lies askew in its own space over two blocks: it falls on the upper, which stands, and is drawn where it is.
/// What a drawn sample of a cloth says of its points.
template <class File>
std::vector<ir::ShapePoint> points(Studio& s, const File& file) {
  palladion::sim::Digest id;
  std::ranges::copy(file, reinterpret_cast<char*>(id.data()));
  const palladion::sim::Store store{s.daemon.roots.blobs};
  const auto bytes = store.get(id, fs::file_size(store.path(id))).value();
  ir::ShapeHead h;
  std::memcpy(&h, bytes.data(), sizeof h);
  std::vector<ir::ShapePoint> out;
  for (std::uint32_t v = 0; v < h.points; ++v) out.push_back(ir::shape_point(h, bytes.data(), v));
  return out;
}

TEST(BakeJob, AClothAndWhatItFallsOnAreOneRun) {
  Studio s;
  palladion::eval::test::Blocks blocks(2, 30);
  blocks.set(blocks.leads[1], P::Translation, {0, 0, .3});
  blocks.covered(blocks.blocks, .5, s.start(), 64, 17);
  s.build(blocks);
  const auto& r = s.bake();
  ASSERT_TRUE(r.whole()) << diagnostics(r.outcome());
  EXPECT_EQ(s.build(blocks).bakes()->Get(0)->done(), 31u);
  const auto files = s.drawn(blocks.cloth);
  ASSERT_EQ(files.size(), 31u);
  const auto first = points(s, files[0]), soon = points(s, files[3]), last = points(s, files[30]);
  EXPECT_NEAR(first[0].place[2], 0, 1e-4); EXPECT_NEAR(first[16].place[0], 1, 1e-4) << "in its own space";
  // It lies turned over: down is its y. The air holds a sheet that falls flat: half the density of air, 1.6 times its area.
  const double most = std::sqrt(.12 * 9.81 / (.5 * 1.2 * 1.6)), so = 9.81 * .1 / most;
  EXPECT_NEAR(soon[0].place[1], most * most / 9.81 * std::log(std::cosh(so)), 4e-3); EXPECT_NEAR(soon[0].speed[1], most * std::tanh(so), .04);
  EXPECT_NEAR(last[8 * 17 + 8].place[1], .5 - .41, .012) << "its middle lies on the upper block"; EXPECT_GT(last[0].place[1], .3) << "and its corners hang";
}

TEST(BakeJob, WhatIsTiedToALooseThingFallsWithIt) {
  Studio s;
  palladion::eval::test::Blocks blocks(2, 30);
  const std::uint32_t middle = 8 * 17 + 8, its = blocks.covered({blocks.blocks[1]}, .7, s.start(), 64, 17);
  blocks.tied(its, {middle}, blocks.blocks[1]);
  s.build(blocks);
  const auto& r = s.bake();
  ASSERT_TRUE(r.whole()) << diagnostics(r.outcome());
  s.build(blocks);
  const auto files = s.drawn(blocks.cloth);
  ASSERT_EQ(files.size(), 31u);
  EXPECT_NEAR(points(s, files[0])[middle].place[1], 0, 1e-4);
  const auto last = points(s, files[30]);
  EXPECT_NEAR(last[middle].place[1], .1, 5e-3) << "the block falls a tenth of a metre and its place over it goes along";
  EXPECT_GT(last[0].place[1], .3) << "and the rest hangs from there";
}

TEST(BakeJob, AClothTornApartSaysWhenAndKeepsWhatWasSound) {
  Studio s;
  Flag flag(s.start(), 64, 12, 0);
  flag.turns(flag.pole, P::Translation, {-1, 0, 2}, {1e6, 0, 2}, 5, 6);
  s.build(flag);
  const auto& r = s.bake();
  EXPECT_FALSE(r.outcome()->ok()); EXPECT_FALSE(r.whole());
  EXPECT_TRUE(has_code(r.outcome(), "BAKE_FAILED")) << diagnostics(r.outcome());
  EXPECT_NE(diagnostics(r.outcome()).find("Cloth could not be worked out from 0.20 s"), std::string::npos) << diagnostics(r.outcome());
  EXPECT_GE(r.bakes()->Get(0)->done(), 5u);
  EXPECT_EQ(s.build(flag).bakes()->Get(0)->done(), r.bakes()->Get(0)->done());
}

TEST(BakeJob, SmokeInPartsIsTheSmokeInOneGo) {
  Studio whole;
  Plume plume(whole.nothing(), 10, 4);
  EXPECT_EQ(whole.build(plume).bakes()->Get(0)->of(), 11u);
  const auto& all = whole.bake();
  ASSERT_TRUE(all.outcome()->ok()) << diagnostics(all.outcome());
  EXPECT_TRUE(all.whole()); EXPECT_EQ(all.worked_out(), 15u);
  EXPECT_EQ(whole.build(plume).bakes()->Get(0)->done(), 11u);
  const auto pictures = whole.drawn(plume.smoke);
  EXPECT_EQ(std::set(pictures.begin(), pictures.end()).size(), 11u);

  Studio parts;
  parts.nothing();
  std::uint32_t turns = 0;
  for (bool done = false; !done && turns < 40; ++turns) {
    parts.build(plume);
    const auto& r = parts.bake(std::numeric_limits<std::int64_t>::max(), 1e-3 * (40 * turns + 1));
    ASSERT_TRUE(r.outcome()->ok()) << diagnostics(r.outcome());
    EXPECT_EQ(r.differed(), 0u);
    done = r.whole();
  }
  EXPECT_GT(turns, 1u);
  parts.build(plume);
  EXPECT_EQ(parts.drawn(plume.smoke), pictures);
}

}  // namespace
