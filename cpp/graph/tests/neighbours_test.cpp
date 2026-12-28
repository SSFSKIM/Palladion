// A frame's light shared with the frames beside it (graph/neighbours.h): which records it reads, under which set, and that
// frames of one content read the same ones.
#include "palladion/graph/neighbours.h"

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "palladion/graph/key.h"
#include "palladion/graph/plan.h"
#include "palladion/ir/self_check.h"
#include "support.h"

namespace palladion::graph::test {
namespace {

std::string all(const BuildResult& b) {
  std::string s;
  for (const GraphError& e : b.errors) s += e.to_string() + "\n";
  return s;
}

struct Records : World {
  Records() : World(false) {
    const PortDecl picture = r.kind("t.tint")->inputs.at(0);
    NodeKind record = *r.kind("t.tint_shared");
    record.id = kRecord;
    record.params.push_back({"set", ParamType::U32});
    std::string e;
    EXPECT_TRUE(r.add_kind(record, &e)) << e;
    NodeKind reader = *r.kind("t.window");
    reader.id = "t.reader";
    PortDecl own = picture;
    own.name = "own", own.list = true;
    reader.inputs.insert(reader.inputs.begin() + 1, own);
    EXPECT_TRUE(r.add_kind(reader, &e)) << e;
    for (const auto& [id, of] : {std::pair{std::string(kRecord), "t.tint_shared"}, std::pair{std::string("t.reader"), "t.window"}}) {
      EXPECT_TRUE(r.add_implementation(impl(id, id, "", r.implementation(of, of)->forms, generic), &e)) << e;
      for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) EXPECT_TRUE(r.prefer(id, c, {id}, &e)) << e;
    }
  }
  /// A frame that shows `light` in 3D, none for nothing, under a label at `label`. `on`: how many nodes of that light its record stands on.
  Graph frame(std::optional<float> light, float label, int on = 0) const {
    GraphBuilder b(*snapshot());
    NodeRef shown = b.add("t.fill", {Value::u32(1)});
    if (light) {
      for (int k = 0; k < on; ++k) shown = b.add("t.tint", {Value::f32s(std::array<float, 3>{*light, .1f * float(k), .5f})}, {{Input::of(shown)}}, "under " + std::to_string(k));
      const NodeRef record = b.add(kRecord, {Value::f32s(std::array<float, 3>{*light, .5f, .5f}), Value::u32(0)}, {{Input::of(shown)}}, kRecordPlace);
      shown = b.add("t.reader", {Value::f32(1)}, {{Input::of(shown)}, {Input::of(record)}, {}}, "reader");
    }
    shown = b.add("t.offset", {Value::f32(label)}, {{Input::of(shown)}});
    b.picture(shown);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(shown)}}));
    return built(b.build());
  }
  /// Frame `at` of a scene of these, which jumps at `jumps`, with those beside it. `second`: where a second count of the sets begins.
  Graph among(const std::vector<Graph>& scene, std::int64_t at, std::span<const std::int64_t> jumps = {}, std::int64_t second = 0) const {
    const auto set = [&](std::int64_t f) { return std::uint32_t((f < second ? f : f - second) % kRecordSets); };
    std::vector<Neighbour> near;
    const auto from = frames_beside(at, std::int64_t(scene.size()), jumps);
    for (std::size_t k = 0; k < from.size(); ++k)
      if (from[k] == kNoFrame) near.push_back({kRecordOffsets[k], nullptr});
      else near.push_back({kRecordOffsets[k], &scene[std::size_t(from[k])], set(from[k])});
    const bool was = ir::self_check();
    ir::set_self_check(true);  // made by a builder too, and compared
    BuildResult out = beside(scene[std::size_t(at)], *snapshot(), near, set(at));
    ir::set_self_check(was);
    EXPECT_TRUE(out.graph) << all(out);
    return std::move(*out.graph);
  }
};

/// What the reader reads: of which offset (0: of this frame's content), its light and its set.
using Read = std::tuple<std::int32_t, float, std::uint32_t>;
std::vector<Read> read_by(const Graph& g) {
  const auto reader = std::ranges::find_if(g.nodes(), [](const Node& n) { return n.kind->id == "t.reader"; });
  std::vector<Read> out;
  for (const std::size_t port : {1, 2})
    for (const Input& in : reader->inputs[port]) {
      EXPECT_EQ(in.from, port == 1 ? Input::From::Node : Input::From::OtherFrame);
      const Node& n = g.nodes()[in.node.index];
      EXPECT_EQ(n.kind->id, kRecord);
      EXPECT_EQ(n.frame, in.offset);
      out.push_back({in.offset, n.params[0].f[0], n.params[1].u});
    }
  return out;
}

// Counted along the frames, any five that are read together have five.
TEST(Neighbours, EachBringsItsOwnContentUnderTheSetOfItsPlace) {
  const Records w;
  std::vector<Graph> moving, still, turns;
  for (int k = 0; k < 9; ++k) {
    moving.push_back(w.frame(.1f * float(k), 0));
    still.push_back(w.frame(.5f, float(k)));  // under a label that moves
    turns.push_back(w.frame(k % 2 ? .2f : .4f, 0));
  }
  EXPECT_EQ(read_by(w.among(moving, 4)), (std::vector<Read>{{0, .4f, 4}, {-3, .1f, 1}, {-1, .3f, 3}, {1, .5f, 0}, {3, .7f, 2}}));
  const std::vector<Read> five{{0, .5f, 0}, {0, .5f, 1}, {0, .5f, 2}, {0, .5f, 3}, {0, .5f, 4}};
  for (const std::int64_t k : {3, 4, 5}) EXPECT_EQ(read_by(w.among(still, k)), five) << k;
  // One content on both sides of another.
  EXPECT_EQ(read_by(w.among(turns, 4)), (std::vector<Read>{{0, .4f, 4}, {-3, .2f, 1}, {-1, .2f, 3}, {1, .2f, 0}, {3, .2f, 2}}));
}

// What a neighbour's record stands on comes with it, once for all who have the same; and it is of the nearest of them.
TEST(Neighbours, WhatARecordStandsOnIsThereOnce) {
  const Records w;
  std::vector<Graph> moving, turns, still;
  for (int k = 0; k < 9; ++k) {
    moving.push_back(w.frame(.1f * float(k), 0, 3));
    turns.push_back(w.frame(k % 2 ? .2f : .4f, 0, 3));
    still.push_back(w.frame(.5f, float(k), 3));
  }
  const auto under = [](const Graph& g) {
    std::vector<std::int32_t> frames;
    for (const Node& n : g.nodes())
      if (n.kind->id == "t.tint") frames.push_back(n.frame);
    return frames;
  };
  EXPECT_EQ(under(w.among(moving, 4)), (std::vector<std::int32_t>{0, 0, 0, -3, -3, -3, -1, -1, -1, 1, 1, 1, 3, 3, 3}));
  EXPECT_EQ(under(w.among(turns, 4)), (std::vector<std::int32_t>{0, 0, 0, -1, -1, -1}));
  EXPECT_EQ(under(w.among(still, 4)), (std::vector<std::int32_t>{0, 0, 0}));
}

/// Records whose label may show parts: what it reads of them follows from its parameters, so it isn't in its hash.
struct Labelled : Records {
  Labelled() {
    std::string e;
    NodeKind label = *r.kind("t.tint");
    label.id = "t.label";
    PortDecl parts = label.inputs.at(0);
    parts.name = "parts", parts.list = true, parts.derived = true;
    label.inputs.push_back(parts);
    PortDecl before = *std::ranges::find_if(r.kind("t.window")->inputs, &PortDecl::other_frames);
    before.name = "before";
    label.inputs.push_back(before);
    EXPECT_TRUE(r.add_kind(label, &e)) << e;
  }
  NodeRef tint(GraphBuilder& b, NodeRef on, float by, const std::string& place) const {
    return b.add("t.tint", {Value::f32s(std::array<float, 3>{by, .5f, .5f})}, {{Input::of(on)}}, place);
  }
  /// A frame whose record, of `light`, stands on what `under` lays on the ground.
  Graph on(float light, const std::function<NodeRef(GraphBuilder&, NodeRef)>& under) const {
    GraphBuilder b(*snapshot());
    const NodeRef seen = under(b, b.add("t.fill", {Value::u32(1)}));
    const NodeRef record = b.add(kRecord, {Value::f32s(std::array<float, 3>{light, .5f, .5f}), Value::u32(0)}, {{Input::of(seen)}}, kRecordPlace);
    const NodeRef shown = b.add("t.reader", {Value::f32(1)}, {{Input::of(seen)}, {Input::of(record)}, {}}, "reader");
    b.picture(shown);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(shown)}}));
    return built(b.build());
  }
  NodeRef label(GraphBuilder& b, NodeRef on, std::vector<Input> parts, std::vector<Input> before = {}) const {
    return b.add("t.label", {Value::f32s(std::array<float, 3>{.3f, .3f, .3f})}, {{Input::of(on)}, std::move(parts), std::move(before)}, "label");
  }
};

// Two nodes of one hash may read other nodes, on a port that isn't in it: those of the neighbour come too.
TEST(Neighbours, WhatAnEqualNodeReadsBesideItsHashIsThereToo) {
  const Labelled w;
  const auto plain = [&](GraphBuilder& b, NodeRef ground) { return w.label(b, ground, {}); };
  const auto parted = [&](GraphBuilder& b, NodeRef ground) { return w.label(b, ground, {Input::of(w.tint(b, ground, .9f, "part"))}); };
  for (const bool own : {false, true}) {
    std::vector<Graph> scene;
    for (int k = 0; k < 9; ++k) scene.push_back((k == 4) == own ? w.on(.1f * float(k), parted) : w.on(.1f * float(k), plain));
    const Graph g = w.among(scene, 4);
    EXPECT_EQ(std::ranges::count_if(g.nodes(), [](const Node& n) { return n.place == "part"; }), 1) << own;
  }
}

// A neighbour's node that reads a place at a time where the scene has nothing says that the place is read all the same.
TEST(Neighbours, APlaceThatANeighbourReadsInVainIsRead) {
  const Labelled w;
  std::vector<Graph> scene;
  for (int k = 0; k < 9; ++k)
    scene.push_back(w.on(.1f * float(k), [&](GraphBuilder& b, NodeRef ground) {
      const NodeRef lit = w.tint(b, ground, .9f, "lit");
      return k == 4 ? lit : w.label(b, lit, {}, {Input::frame(-1, "lit", std::nullopt)});
    }));
  const Graph g = w.among(scene, 4);
  const auto lit = std::ranges::find(g.nodes(), std::string("lit"), &Node::place);
  ASSERT_NE(lit, g.nodes().end());
  EXPECT_TRUE(lit->place_read);
}

// Two frames whose records stand on two things in either order: together their places have a cycle, which no plan draws.
TEST(Neighbours, FramesWhosePlacesReadEachOtherAreRefusedTogether) {
  const Labelled w;
  const auto stacked = [&](const char* below, const char* above) {
    return [&w, below, above](GraphBuilder& b, NodeRef ground) { return w.tint(b, w.tint(b, ground, .1f, below), .2f, above); };
  };
  const std::vector<Graph> same{w.on(.1f, stacked("a", "b")), w.on(.2f, stacked("a", "b"))}, turned{w.on(.1f, stacked("a", "b")), w.on(.2f, stacked("b", "a"))};
  const auto beside_it = [&](const std::vector<Graph>& scene) {
    return beside(scene[0], *w.snapshot(), std::array{Neighbour{-3}, Neighbour{-1}, Neighbour{1, &scene[1], 1}, Neighbour{3}}, 0);
  };
  const bool was = ir::self_check();
  ir::set_self_check(false);  // as an author's engine makes them
  EXPECT_TRUE(beside_it(same).graph);
  const BuildResult refused = beside_it(turned);
  ir::set_self_check(was);
  EXPECT_FALSE(refused.graph);
  ASSERT_FALSE(refused.errors.empty());
  EXPECT_EQ(refused.errors[0].rule, "T10");
}

TEST(Neighbours, OneOutsideTheSceneOrWithoutARecordCountsAsThisFrame) {
  const Records w;
  std::vector<Graph> scene;
  for (int k = 0; k < 3; ++k) scene.push_back(w.frame(.1f * float(k + 1), 0));
  EXPECT_EQ(read_by(w.among(scene, 0)), (std::vector<Read>{{0, .1f, 0}, {0, .1f, 1}, {0, .1f, 2}, {0, .1f, 3}, {1, .2f, 1}}));
  scene[1] = w.frame(std::nullopt, 0);
  EXPECT_EQ(read_by(w.among(scene, 0)), (std::vector<Read>{{0, .1f, 0}, {0, .1f, 1}, {0, .1f, 2}, {0, .1f, 3}, {0, .1f, 4}}));
}

// The count begins again at frame 6, where frames 3 to 5 have sets 3, 4 and 0.
TEST(Neighbours, WhereTheCountBeginsAgainNothingIsReadTwice) {
  const Records w;
  std::vector<Graph> still, moving, turns;
  for (int k = 0; k < 12; ++k) {
    still.push_back(w.frame(.5f, float(k)));
    moving.push_back(w.frame(.05f * float(k), 0));
    turns.push_back(w.frame(k == 6 ? .2f : .4f, 0));
  }
  const std::vector<Read> five{{0, .5f, 0}, {0, .5f, 1}, {0, .5f, 2}, {0, .5f, 3}, {0, .5f, 4}};
  for (std::int64_t k = 3; k < 9; ++k) EXPECT_EQ(read_by(w.among(still, k, {}, 6)), five) << k;
  // Its own is what it is without those beside it, and so is that of a frame of other content.
  EXPECT_EQ(read_by(w.among(moving, 6, {}, 6)), (std::vector<Read>{{0, .05f * 6, 0}, {-3, .05f * 3, 3}, {-1, .05f * 5, 0}, {1, .05f * 7, 1}, {3, .05f * 9, 3}}));
  // Of the frames beside frame 6, two of one content have set 3: the record is one, and is read once.
  EXPECT_EQ(read_by(w.among(turns, 6, {}, 6)), (std::vector<Read>{{0, .2f, 0}, {-3, .4f, 3}, {-1, .4f, 0}, {1, .4f, 1}}));
}

TEST(Neighbours, AStillSceneIsOnePictureAtEveryFrame) {
  const Records w;
  const std::vector<Graph> scene(7, w.frame(.5f, 0));
  std::set<ir::Hash> keys;
  for (std::int64_t k = 0; k < 7; ++k) keys.insert(frame_key(w.among(scene, k)));
  EXPECT_EQ(keys.size(), 1u);
}

// A jump is at the first frame that shows the new: that one and those after it read nothing of what stood there before, and
// those before it nothing of what comes.
TEST(Neighbours, NoFrameReadsAcrossAJump) {
  using Beside = std::array<std::int64_t, 4>;
  const std::int64_t none = kNoFrame;
  const std::vector<std::int64_t> one{10}, close{10, 12};
  EXPECT_EQ(frames_beside(10, 20, {}), (Beside{7, 9, 11, 13}));
  EXPECT_EQ(frames_beside(1, 20, {}), (Beside{none, 0, 2, 4}));
  EXPECT_EQ(frames_beside(18, 20, {}), (Beside{15, 17, 19, none}));
  EXPECT_EQ(frames_beside(6, 20, one), (Beside{3, 5, 7, 9}));
  EXPECT_EQ(frames_beside(7, 20, one), (Beside{4, 6, 8, none}));
  EXPECT_EQ(frames_beside(9, 20, one), (Beside{6, 8, none, none}));
  EXPECT_EQ(frames_beside(10, 20, one), (Beside{none, none, 11, 13}));
  EXPECT_EQ(frames_beside(12, 20, one), (Beside{none, 11, 13, 15}));
  EXPECT_EQ(frames_beside(13, 20, one), (Beside{10, 12, 14, 16}));
  EXPECT_EQ(frames_beside(11, 20, close), (Beside{none, 10, none, none}));

  // So two stills with a jump between them are two pictures, up to the jump and from it on.
  const Records w;
  std::vector<Graph> scene;
  for (int k = 0; k < 20; ++k) scene.push_back(w.frame(k < 10 ? .2f : .7f, 0));
  std::vector<ir::Hash> keys;
  for (std::int64_t k = 0; k < 20; ++k) keys.push_back(frame_key(w.among(scene, k, one)));
  for (std::size_t k = 0; k < 20; ++k) EXPECT_EQ(keys[k], keys[k < 10 ? 0 : 19]) << k;
  EXPECT_NE(keys[0], keys[19]);
  EXPECT_EQ(read_by(w.among(scene, 9, one)), (std::vector<Read>{{0, .2f, 0}, {0, .2f, 1}, {0, .2f, 2}, {0, .2f, 3}, {0, .2f, 4}}));
}

// Only the frames that read a frame have another picture for its sake, and under a moving label the records stay the same.
TEST(Neighbours, AFramesKeyMovesWithExactlyTheFramesItReads) {
  const Records w;
  std::vector<Graph> scene;
  for (int k = 0; k < 12; ++k) scene.push_back(w.frame(.05f * float(k), 0));
  std::vector<ir::Hash> before, after;
  for (std::int64_t k = 0; k < 12; ++k) before.push_back(frame_key(w.among(scene, k)));
  scene[5] = w.frame(.9f, 0);
  for (std::int64_t k = 0; k < 12; ++k) after.push_back(frame_key(w.among(scene, k)));
  for (std::int64_t k = 0; k < 12; ++k) {
    const bool reads = k == 5 || std::ranges::any_of(kRecordOffsets, [&](std::int32_t o) { return k + o == 5; });
    EXPECT_EQ(before[std::size_t(k)] != after[std::size_t(k)], reads) << k;
  }
}

// The record of a neighbour has the key that the neighbour's own frame gives it, so that it is made once for all.
TEST(Neighbours, ARecordHasOneHashInEveryGraph) {
  const Records w;
  std::vector<Graph> scene;
  for (int k = 0; k < 9; ++k) scene.push_back(w.frame(.1f * float(k), 0));
  std::set<ir::Hash> own, all_of;
  for (std::int64_t k = 0; k < 9; ++k)
    for (const Node& n : w.among(scene, k).nodes())
      if (n.kind->id == kRecord && !n.frame && n.params[1].u == std::uint32_t(k % kRecordSets)) own.insert(n.hash);
  for (std::int64_t k = 3; k < 6; ++k)
    for (const Node& n : w.among(scene, k).nodes())
      if (n.kind->id == kRecord) all_of.insert(n.hash);
  EXPECT_EQ(own.size(), 9u);
  for (const ir::Hash& h : all_of) EXPECT_TRUE(own.contains(h));
  const Graph g = w.among(scene, 4);
  const Lowered plan = lower(canonical(g).shape, w.preset(), *w.snapshot());
  ASSERT_TRUE(plan.plan) << plan.error;
  EXPECT_EQ(std::ranges::count_if(plan.plan->products, [](const auto& p) { return p.offset_read; }), 4);
}

// One view a step of the shutter, say, each lit with the frame's records.
TEST(Neighbours, SeveralReadersReadTheSameRecords) {
  const Records w;
  const auto frame = [&](float light) {
    GraphBuilder b(*w.snapshot());
    const NodeRef seen = b.add("t.fill", {Value::u32(1)});
    const NodeRef record = b.add(kRecord, {Value::f32s(std::array<float, 3>{light, .5f, .5f}), Value::u32(0)}, {{Input::of(seen)}}, kRecordPlace);
    NodeRef shown = seen;
    for (const float step : {1.f, 2.f}) shown = b.add("t.reader", {Value::f32(step)}, {{Input::of(shown)}, {Input::of(record)}, {}});
    b.picture(shown);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(shown)}}));
    return built(b.build());
  };
  std::vector<Graph> scene;
  for (int k = 0; k < 9; ++k) scene.push_back(frame(.1f * float(k / 2)));
  const Graph g = w.among(scene, 4);
  std::vector<std::vector<std::uint32_t>> read;
  for (const Node& n : g.nodes())
    if (n.kind->id == "t.reader") {
      auto& of = read.emplace_back();
      for (const std::size_t port : {1, 2})
        for (const Input& in : n.inputs[port]) of.push_back(in.node.index);
    }
  ASSERT_EQ(read.size(), 2u);
  EXPECT_EQ(read[0].size(), 5u);
  EXPECT_EQ(read[0], read[1]);
  EXPECT_EQ(std::ranges::count_if(g.nodes(), [](const Node& n) { return n.kind->id == kRecord; }), 5);
}

// A frame that shows a view (graph.h, contexts): the view is drawn from its own rays, whatever the frame's are, and one of what
// the frame itself shows has its picture.
TEST(Neighbours, AViewReadsItsOwnRecordAlone) {
  Records w;
  NodeKind k = *w.r.kind("t.mix");
  k.id = "t.shows";
  for (PortDecl& p : k.inputs) p.other_contexts = true;
  std::string e;
  ASSERT_TRUE(w.r.add_kind(k, &e)) << e;
  ASSERT_TRUE(w.r.add_implementation(impl("t.shows", "t.shows", "", w.r.implementation("t.mix", "t.mix")->forms, generic), &e)) << e;
  for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) ASSERT_TRUE(w.r.prefer("t.shows", c, {"t.shows"}, &e)) << e;
  const auto showing = [&](std::optional<float> light, float seen, std::array<std::uint32_t, 2> size) {
    GraphBuilder b(*w.snapshot());
    const NodeRef view = b.graft(w.frame(seen, 0), 1, size), own = b.graft(w.frame(light, 0));
    const NodeRef shown = b.add("t.shows", {}, {{Input::of(own)}, {Input::of(view)}});
    b.picture(shown);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(shown)}}));
    return built(b.build());
  };
  EXPECT_FALSE(has_record(showing(std::nullopt, .1f, {64, 32})));
  std::vector<Graph> scene;
  for (int f = 0; f < 9; ++f) scene.push_back(showing(.1f * float(f), .5f, {64, 32}));
  const Graph g = w.among(scene, 4);
  std::vector<std::vector<Read>> read(2);
  std::set<ir::Hash> before, after;
  for (const Node& n : scene[4].nodes())
    if (n.context) before.insert(n.hash);
  for (const Node& n : g.nodes()) {
    if (n.context) {
      after.insert(n.hash);
      EXPECT_EQ(n.extent, (std::array<std::uint32_t, 2>{64, 32}));
    }
    if (n.kind->id != "t.reader") continue;
    for (const std::size_t port : {1, 2})
      for (const Input& in : n.inputs[port]) {
        const Node& r = g.nodes()[in.node.index];
        EXPECT_EQ(r.context, n.context);
        read[n.context].push_back({in.offset, r.params[0].f[0], r.params[1].u});
      }
  }
  EXPECT_EQ(read[0], (std::vector<Read>{{0, .4f, 4}, {-3, .1f, 1}, {-1, .3f, 3}, {1, .5f, 0}, {3, .7f, 2}}));
  EXPECT_EQ(read[1], (std::vector<Read>{{0, .5f, 0}}));
  EXPECT_EQ(after, before);
  // Of the same content and size it is the frame's own picture; under another label, only what is under that.
  const Graph same = showing(.5f, .5f, {});
  EXPECT_TRUE(std::ranges::all_of(same.nodes(), [](const Node& n) { return !n.context; }));
  EXPECT_EQ(read_by(w.among(std::vector<Graph>(9, same), 4)).size(), 5u);
}

TEST(Neighbours, WhatHasNoRecordOrNoReaderIsRefused) {
  const Records w;
  EXPECT_FALSE(has_record(w.frame(std::nullopt, 0)));
  EXPECT_THROW((void)beside(w.frame(std::nullopt, 0), *w.snapshot(), {}, 0), std::invalid_argument);
  GraphBuilder b(*w.snapshot());
  const NodeRef record = b.add(kRecord, {Value::f32s(std::array<float, 3>{1, 1, 1}), Value::u32(0)}, {{Input::of(b.add("t.fill", {Value::u32(1)}))}}, kRecordPlace);
  b.picture(b.add("t.offset", {Value::f32(1)}, {{Input::of(record)}}));
  const Graph g = built(b.build());
  EXPECT_THROW((void)beside(g, *w.snapshot(), {}, 0), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::graph::test
