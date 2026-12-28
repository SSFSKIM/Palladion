// The learned sizes by themselves: whose they are, what is forgotten and when, and how many are kept.
#include "capacities.h"

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

namespace palladion::render::loop {
namespace {

using Size = std::optional<std::uint64_t>;
graph::CapacityId id(const std::string& role) { return {"engine.view3d", "abuf", role, {}}; }
const graph::CapacityId kNodes = id("nodes"), kEdges = id("edges");

TEST(Capacities, ASizeIsItsScenesOwn) {
  Capacities c;
  c.learn("heavy", 1, kNodes, 5000);
  EXPECT_EQ(c.get("heavy", kNodes), Size(5000));
  EXPECT_EQ(c.get("light", kNodes), std::nullopt);
  EXPECT_EQ(c.get("", kNodes), std::nullopt);
  EXPECT_EQ(c.get("heavy", kEdges), std::nullopt);
  // Another job finds it, and that it is not its own.
  EXPECT_EQ(c.own("heavy", 1, kNodes), Size(5000));
  EXPECT_EQ(c.own("heavy", 2, kNodes), std::nullopt);
}

TEST(Capacities, ANeedThatTheGuessHoldsSaysNothing) {
  Capacities c;
  c.needed("a", 1, kNodes, 900);
  EXPECT_EQ(c.get("a", kNodes), std::nullopt);
  c.learn("a", 1, kNodes, 2000);  // the guess was below this
  EXPECT_EQ(c.get("a", kNodes), Size(2000));
  c.needed("a", 1, kNodes, 3000);
  c.needed("a", 1, kNodes, 2500);
  EXPECT_EQ(c.get("a", kNodes), Size(3000));
}

// A picture smaller than one that was drawn starts from what that one needed: of the nearest size, by its side, and only
// where the larger's guess was too small. From then on it goes by its own.
TEST(Capacities, ASmallerPictureStartsFromALargerOnes) {
  const auto at = [](std::uint8_t preset, std::array<std::uint32_t, 2> extent = {}) {
    graph::CapacityId x = kNodes;
    x.preset.bytes[0] = preset, x.extent = extent;
    return x;
  };
  Capacities c;
  c.drawn_at(at(1).preset, 1920 * 1080);
  c.drawn_at(at(2).preset, 640 * 360);
  c.drawn_at(at(3).preset, 3840 * 2160);
  c.learn("a", 1, at(1), 900'000);
  EXPECT_EQ(c.get("a", at(2)), Size(300'000));
  EXPECT_EQ(c.own("a", 2, at(2)), std::nullopt);
  EXPECT_EQ(c.get("b", at(2)), std::nullopt);
  c.learn("floor", 1, at(1), 5000);  // past a guess of 4096 for any picture, which holds what a small one needs
  EXPECT_EQ(c.get("floor", at(2)), Size(5000));
  EXPECT_EQ(c.get("b\na", at(2)), Size(300'000));
  // Of a film's passage each scene has its own nearest, or what it showed at this very size; the larger of them counts.
  c.drawn_at(at(5).preset, 1280 * 720);
  c.learn("light", 1, at(5), 90'000);
  EXPECT_EQ(c.get("light\na", at(2)), Size(300'000));
  c.learn("light", 1, at(2), 50'000);
  EXPECT_EQ(c.get("light\na", at(2)), Size(300'000));
  c.learn("light\na", 1, at(2), 250'000);
  EXPECT_EQ(c.get("light\na", at(2)), Size(250'000));
  EXPECT_EQ(c.get("a", at(3)), std::nullopt);  // a larger one needs more than anybody knows
  EXPECT_EQ(c.get("a", at(4)), std::nullopt);  // and of this nobody said how large it is
  EXPECT_EQ(c.get("a", at(4, {960, 540})), Size(450'000));
  c.learn("a", 1, at(3), 9'000'000);
  EXPECT_EQ(c.get("a", at(2)), Size(300'000));
  c.needed("a", 2, at(2), 150'000);  // in the size it was given; of its guess nobody knows more
  EXPECT_EQ(c.get("a", at(2)), Size(300'000));
  c.learn("a", 2, at(2), 310'000);
  EXPECT_EQ(c.get("a", at(2)), Size(310'000));
  c.needed("held", 1, at(1), 900'000);
  EXPECT_EQ(c.get("held", at(2)), std::nullopt);
}

// The most of the last four jobs that drew the scene, however many drew others meanwhile, and with two jobs of it that take
// turns.
TEST(Capacities, AFallenNeedIsForgottenWithItsJobs) {
  Capacities c;
  c.learn("a", 1, kNodes, 9000);
  c.learn("b", 1, kNodes, 100);
  for (JobId job = 2; job < 100; ++job) c.needed("b", job, kNodes, 100);
  EXPECT_EQ(c.get("a", kNodes), Size(9000));
  c.learn("a", 100, kNodes, 4000);
  for (int frame = 0; frame < 10; ++frame)
    for (const JobId job : {101, 102}) c.needed("a", job, kNodes, 4000 + job);
  EXPECT_EQ(c.get("a", kNodes), Size(9000));
  c.needed("a", 103, kNodes, 4001);
  EXPECT_EQ(c.get("a", kNodes), Size(4102));
  EXPECT_EQ(c.own("a", 101, kNodes), Size(4101));
}

// A master beside many frame requests of its scene, each a job of its own: it goes on drawing, so it stays, with the most
// that any of its frames needed.
TEST(Capacities, AJobThatStillDrawsIsNotPushedOut) {
  Capacities c;
  c.learn("a", 1, kNodes, 9000);
  for (JobId request = 2; request < 50; ++request) {
    c.needed("a", request, kNodes, 2000);
    c.needed("a", 1, kNodes, 3000);
    EXPECT_EQ(c.get("a", kNodes), Size(9000)) << request;
    EXPECT_EQ(c.own("a", 1, kNodes), Size(9000)) << request;
  }
}

TEST(Capacities, AJobThatAskedForTooMuchIsForgotten) {
  Capacities c;
  c.learn("a", 1, kNodes, 3000);
  c.learn("a", 2, kNodes, 1 << 30);
  c.learn("b", 2, kNodes, 1 << 30);
  c.forget(2);
  EXPECT_EQ(c.get("a", kNodes), Size(3000));
  EXPECT_EQ(c.get("b", kNodes), std::nullopt);
}

// A frame of two scenes' pictures starts from the larger of their sizes, and goes by its own once it has shown them.
TEST(Capacities, AFrameOfTwoScenesStartsFromTheirs) {
  Capacities c;
  c.learn("heavy", 1, kNodes, 5000);
  c.learn("light", 1, kNodes, 200);
  c.learn("light", 2, kEdges, 300);
  for (const char* pair : {"heavy\nlight", "light\nheavy"}) {
    EXPECT_EQ(c.get(pair, kNodes), Size(5000)) << pair;
    EXPECT_EQ(c.get(pair, kEdges), Size(300)) << pair;
    EXPECT_EQ(c.own(pair, 1, kNodes), Size(5000)) << pair;
    EXPECT_EQ(c.own(pair, 1, kEdges), std::nullopt) << pair;
  }
  EXPECT_EQ(c.get("light\nother", kNodes), Size(200));
  EXPECT_EQ(c.get("other\nanother", kNodes), std::nullopt);
  c.learn("heavy\nlight", 1, kNodes, 6000);
  EXPECT_EQ(c.get("heavy\nlight", kNodes), Size(6000));
  EXPECT_EQ(c.get("heavy", kNodes), Size(5000));
  // Frames that the scenes' sizes held say what they need, and that a guess is too small is known from the scenes. One
  // that needed less than what showed it leaves that open, so the scenes' sizes stay.
  c.needed("light\nheavy", 1, kNodes, 199);
  EXPECT_EQ(c.get("light\nheavy", kNodes), Size(5000));
  c.needed("light\nheavy", 1, kNodes, 5200);
  EXPECT_EQ(c.get("light\nheavy", kNodes), Size(5200));
}

// The scenes drawn last stay, each whole; one that had gone starts as one never seen.
TEST(Capacities, TheTableIsBounded) {
  constexpr std::size_t kMost = 20;
  Capacities c(kMost);
  const auto draw = [&](const std::string& scene, JobId job) {
    c.learn(scene, job, kNodes, 1000);
    c.learn(scene, job, kEdges, 2000);
  };
  draw("open", 1);
  for (JobId job = 2; job < 1000; ++job) {
    draw("scene " + std::to_string(job), job);
    c.needed("open", 1, kNodes, 1000);  // a master beside them
    EXPECT_LE(c.size(), kMost);
  }
  for (const char* scene : {"open", "scene 999", "scene 991"}) {
    EXPECT_EQ(c.get(scene, kNodes), Size(1000)) << scene;
    EXPECT_EQ(c.get(scene, kEdges), Size(2000)) << scene;
  }
  EXPECT_EQ(c.get("scene 989", kNodes), std::nullopt);
  EXPECT_EQ(c.get("scene 989", kEdges), std::nullopt);
  // One scene alone, at more sizes than the table holds.
  Capacities one(4);
  for (int k = 0; k < 11; ++k) one.learn("a", 1, id("role " + std::to_string(k)), 100 + k);
  EXPECT_LE(one.size(), 4u);
  EXPECT_EQ(one.get("a", id("role 10")), Size(110));
}

// What a frame reads: its scene's sizes with room to spare, once; and whether frames have shown more since.
TEST(FixedCapacities, AFrameReadsItsScenesSizes) {
  Capacities c;
  c.learn("a", 1, kNodes, 1000);
  FixedCapacities a(c, "a", 2, 12, {}), b(c, "b", 2, 12, {});
  EXPECT_EQ(a.get(kNodes), Size(1120));
  EXPECT_TRUE(a.older());
  EXPECT_EQ(b.get(kNodes), std::nullopt);
  EXPECT_FALSE(b.may_shrink());
  c.learn("a", 1, kNodes, 1060);
  EXPECT_FALSE(a.outgrown());
  c.learn("a", 1, kNodes, 1061);
  EXPECT_TRUE(a.outgrown());
  EXPECT_FALSE(b.outgrown());
  EXPECT_EQ(a.get(kNodes), Size(1120));
  a.shrink();
  EXPECT_EQ(a.get(kNodes), Size(1000)) << "without the spare";
  a.shrink();
  EXPECT_EQ(a.get(kNodes), std::nullopt) << "nothing of its own job's yet";
  a.learn(kNodes, 700);
  EXPECT_EQ(c.own("a", 2, kNodes), Size(700));
}

// A capacity of a node's own (graph::Fragment::node_capacities) is a fact of the node, whichever scene has it and whatever
// became of the job that found it out: no name, no spare, no history.
TEST(FixedCapacities, ANodesOwnCapacityIsReadAsItIs) {
  Capacities c;
  graph::CapacityId mesh = kNodes;
  mesh.node.bytes[0] = 1;
  c.learn("a", 1, mesh, 1000);
  c.needed("b", 2, mesh, 1500);
  c.needed("b", 2, mesh, 1200);
  c.learn("a", 1, kNodes, 1000);
  EXPECT_EQ(c.size(), 1u);
  c.forget(1), c.forget(2);
  for (const char* scene : {"a", "b", "c"}) {
    FixedCapacities of(c, scene, 3, 12, {});
    EXPECT_EQ(of.get(mesh), Size(1500)) << scene;
    EXPECT_FALSE(of.may_shrink()) << scene;
    EXPECT_FALSE(of.outgrown()) << scene;
  }
}

}  // namespace
}  // namespace palladion::render::loop
