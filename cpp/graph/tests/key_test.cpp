// Today's graph and the frame key (key.h, today.h; the plan's M1, "Today's graph and the key", "Identity", "Other
// frames"): the key's equal classes match ir::frame_key's in both directions over K4's closed-form fixtures and
// hand-built snapshots; N1's key contract holds with the graph's key; a root changes no key; goldens pin one node hash
// of each kind and one frame key; a node at its identity is absent; a node reading other frames carries their hashes.
#include <gtest/gtest.h>

#include <flatbuffers/flatbuffers.h>

#include <cstring>
#include <map>
#include <set>

#include "palladion/graph/key.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/snapshot.h"
#include "palladion/reference/closedform.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/testing/key_contract.h"
#include "test_kinds.h"

namespace palladion::graph::test {
namespace {

namespace S = palladion::schema;
namespace closedform = palladion::reference::closedform;
using Bytes = std::vector<std::uint8_t>;

// engine.expr_surface as cpp/render/exprnodes declares it, which this library's tests do not link.
void register_surface_kind(Registry& r) {
  NodeKind surface;
  surface.id = kExprSurface;
  surface.stage = Stage::Data;
  for (const auto& [name, type, count] : {std::tuple{"kernel", ParamType::Hash, 1}, {"outputs", ParamType::Hash, 1},
                                          {"u_samples", ParamType::U32, 1}, {"v_samples", ParamType::U32, 1},
                                          {"domain", ParamType::F32, 4}, {"leaf_count", ParamType::U32, 1},
                                          {"leaf_steps", ParamType::U32, 1}, {"leaves", ParamType::Hash, 1}}) {
    ParamDecl p;
    p.name = name;
    p.type = type;
    p.count = std::uint8_t(count);
    surface.params.push_back(p);
  }
  surface.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  surface.reuse = Reuse::Shared;
  std::string error;
  if (!r.add_kind(std::move(surface), &error)) throw std::logic_error(error);
}

const RegistrySnapshot& registry() {
  static const std::shared_ptr<const RegistrySnapshot> r = [] {
    Registry x;
    register_today_kinds(x);
    register_surface_kind(x);
    register_test_kinds(x);
    return x.freeze();
  }();
  return *r;
}

std::string all(const BuildResult& r) {
  std::string s;
  for (const GraphError& e : r.errors) s += e.to_string() + "\n";
  return s;
}

Graph today(const scene::FrameDescription& d, const TodayRoots& roots = {}) {
  BuildResult r = build_today(d, registry(), roots);
  if (!r.graph) ADD_FAILURE() << all(r);
  return r.graph ? std::move(*r.graph) : Graph{};
}

ir::Hash key_of(const scene::FrameDescription& d) {
  const BuildResult r = build_today(d, registry());
  if (!r.graph) {
    ADD_FAILURE() << all(r);
    return {};
  }
  return frame_key(*r.graph);
}

// N1's key contract (palladion/scene/testing/key_contract.h), every case, with the graph's key.
[[maybe_unused]] const bool registered =
    (scene::testing::register_key_contract("GraphKey", [](const scene::FrameDescription& d) { return key_of(d); }),
     true);

std::shared_ptr<const scene::FrameDescription> describe(const Bytes& bytes) {
  ir::Diagnostics d;
  auto out = scene::describe_snapshot(bytes, d);
  for (const auto& item : d.items()) ADD_FAILURE() << item.message;
  return out;
}

Bytes pack(const S::FrameSnapshotT& s) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &s));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

/// A blank frame in the snapshot's one encoding: no overlay draw and an empty 3D section.
Bytes blank(float bg, float width) {
  S::FrameSnapshotT s;
  s.view = std::make_unique<S::ViewSectionT>();
  s.view->background = std::make_unique<S::Vec3f>(bg, bg / 2, 0);
  s.view->frame_size = std::make_unique<S::Vec2f>(width, 8);
  auto sentinel = std::make_unique<S::CameraStepT>();
  const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  sentinel->view_from_world = std::make_unique<S::Mat4f>(flatbuffers::span<const float, 16>(identity));
  s.view->steps.push_back(std::move(sentinel));
  s.tier1 = std::make_unique<S::Tier1SectionT>();
  s.overlay = std::make_unique<S::OverlaySectionT>();
  s.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
  return pack(s);
}

TEST(TodaysGraph, FrameKeyClassesMatchIrFrameKeysInBothDirections) {
  struct Frame {
    std::string name;
    Bytes snapshot;
  };
  std::vector<Frame> frames;
  std::size_t fixtures = 0;
  for (const closedform::Fixture& f : closedform::fixtures()) {
    frames.push_back({f.name, f.build().snapshot});
    ++fixtures;
  }
  EXPECT_GT(fixtures, 10u) << "the closed-form fixtures of S3 and K6 are linked";
  // Every member of every union, at two shutter steps (N1's rich snapshot).
  frames.push_back({"rich", scene::testing::rich_snapshot()});
  // Blank frames that differ in frame_size or the background, each built twice.
  for (float bg : {0.0f, 0.25f})
    for (float width : {14.25f, 16.0f})
      for (int copy : {0, 1})
        frames.push_back({"blank bg " + std::to_string(bg) + " width " + std::to_string(width) + " #" +
                              std::to_string(copy),
                          blank(bg, width)});

  std::vector<ir::Hash> graph_keys, ir_keys;
  for (const Frame& f : frames) {
    SCOPED_TRACE(f.name);
    const auto d = describe(f.snapshot);
    ASSERT_TRUE(d);
    graph_keys.push_back(key_of(*d));
    ir_keys.push_back(*ir::frame_key(std::span<const std::uint8_t>(f.snapshot)));
  }
  std::size_t equal_pairs = 0;
  for (std::size_t i = 0; i < frames.size(); ++i)
    for (std::size_t j = i + 1; j < frames.size(); ++j) {
      const bool same_ir = ir_keys[i] == ir_keys[j];
      equal_pairs += same_ir;
      EXPECT_EQ(graph_keys[i] == graph_keys[j], same_ir) << frames[i].name << " and " << frames[j].name;
    }
  EXPECT_GE(equal_pairs, 4u) << "the classes are tested with some frames equal";
  RecordProperty("frames", int(frames.size()));
  RecordProperty("closed_form_fixtures", int(fixtures));
}

// Which outputs are asked for, and a cache write, are outside the frame key and so the render key: equal render keys
// for {surface}, {rgba8}, {surface, rgba8}, {nv12} and none, each with and without a cache write, with and without ids.
TEST(TodaysGraph, ARootChangesNoKey) {
  std::vector<Bytes> snapshots = {scene::testing::rich_snapshot(), blank(0, 16)};
  for (const closedform::Fixture& f : closedform::fixtures()) snapshots.push_back(f.build().snapshot);
  using O = OutputKind;
  const std::vector<std::set<O>> sets = {{O::Surface}, {O::Rgba8}, {O::Surface, O::Rgba8}, {O::Nv12}, {}};
  for (const Bytes& s : snapshots) {
    const auto d = describe(s);
    ASSERT_TRUE(d);
    const Graph bare = today(*d);
    ir::Hash preset, epoch;
    preset.bytes.fill(7);
    epoch.bytes.fill(8);
    const ir::Hash want = render_key(frame_key(bare), preset, epoch);
    for (const std::set<O>& outputs : sets)
      for (bool cache : {false, true})
        for (bool ids : {false, true}) {
          const Graph g = today(*d, {outputs, cache, ids});
          EXPECT_EQ(frame_key(g), frame_key(bare));
          EXPECT_EQ(render_key(frame_key(g), preset, epoch), want);
          EXPECT_EQ(g.roots().size(), outputs.size() + cache + ids);
          // One node per output asked for, and the cache write's rgba8 node is the frames output's when both are asked.
          std::size_t outs = 0;
          for (const Node& n : g.nodes()) outs += n.kind->stage == Stage::Output;
          EXPECT_EQ(outs, outputs.size() + (cache && !outputs.contains(O::Rgba8)));
        }
  }
}

/// A description by hand: a mesh in 3D and one overlay draw.
std::shared_ptr<const scene::FrameDescription> golden_description() {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {0.125f, 0.25f, 0.5f};
  v.frame_size = {16, 9};
  v.exposure_ev100 = 1;
  scene::CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -5, 1};
  c.vertical_fov = 0.75f;
  c.near = 0.125f;
  c.far = 100;
  v.steps.push_back(c);
  b.view(v);
  b.environment({0.0625f, 0.0625f, 0.0625f});
  scene::Draw3 mesh;
  mesh.mesh.bytes.fill(7);
  mesh.model.push_back({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
  mesh.material.base_color = {1, 0.5f, 0.25f, 1};
  b.draw3(mesh);
  scene::Draw2 d;
  d.geometry = scene::GeometryRef::resource([] {
    ir::Hash h;
    h.bytes.fill(9);
    return h;
  }());
  d.transform = {1, 0, 0, 1, 0.5f, 0};
  d.color = {1, 1, 1, 1};
  d.opacity = 1;
  b.overlay_step({d});
  return b.finish();
}

/// Today's four kinds over made-up section hashes, so that the goldens pin N3's own encoding and never N1's section
/// hashes (whose form N1 may change).
ir::Hash literal(std::uint8_t first) {
  ir::Hash out;
  for (std::size_t k = 0; k < 32; ++k) out.bytes[k] = std::uint8_t(first + 3 * k);
  return out;
}

Graph golden_graph() {
  GraphBuilder b(registry());
  const std::array<float, 2> frame_size{16, 9};
  const NodeRef v = b.add("engine.view3d", {Value::of(literal(0x22)), Value::of(literal(0x33)), Value::u32(0)}, {{}});
  const NodeRef o = b.add("engine.overlay2d", {Value::of(literal(0x11)), Value::f32s(frame_size)});
  const NodeRef c = b.add("engine.composite",
                          {Value::f32s(std::array<float, 3>{0.125f, 0.25f, 0.5f}), Value::f32s(frame_size), Value::u32(0)},
                          {{Input::of(v)}, {Input::of(o)}});
  b.picture(c);
  const NodeRef out = b.add("engine.out.rgba8", {}, {{Input::of(c)}});
  b.root(RootKind::Output, out);
  b.root(RootKind::CacheWrite, out);
  b.root(RootKind::Ids, c);
  BuildResult r = b.build();
  if (!r.graph) ADD_FAILURE() << all(r);
  return std::move(*r.graph);
}

// Re-pinned when engine.view3d gained its list of surfaces, and when engine.composite gained the frame's look: the
// hashes of the kind, and of what reads one, moved.
TEST(TodaysGraph, GoldenNodeHashesAndFrameKey) {
  const Graph g = golden_graph();
  std::map<std::string, std::string> by_kind;
  for (std::uint32_t n = 0; n < g.nodes().size(); ++n) {
    by_kind[g.nodes()[n].kind->id] = g.nodes()[n].hash.hex();
    const Bytes pre = g.preimage(n);
    ASSERT_GE(pre.size(), 8 + kNodeDomain.size());
    EXPECT_EQ(std::string(pre.begin() + 8, pre.begin() + 8 + std::ptrdiff_t(kNodeDomain.size())), kNodeDomain);
  }
  EXPECT_EQ(by_kind, (std::map<std::string, std::string>{
                         {"engine.composite", "a55853807ca354fb58bb835a917dd11e11576580f3f20de546ee9022e7ed28c3"},
                         {"engine.out.rgba8", "f23d066bc4475eb80ffe963ad40ded1fd4b8d0a47c9cae6be3f0e1c8fe667415"},
                         {"engine.overlay2d", "5909ab9ce7c0962edb98bb6db0e0a077c1da98ca2a4a4ba2c24b2421b30f2899"},
                         {"engine.view3d", "9114342cef173e727f4f8f1f35b73f471f053aecbff2db66fd7a6536452a1297"},
                     }));
  EXPECT_EQ(frame_key(g).hex(), "a6f663abe84b46c90bb1711790340d06d61b83a31853cc1ce65d95c7299eea0c");

  // The overlay node's preimage, written out by hand from graph.h's definition: the domain, the kind as text,
  // vec(parameter) (the step's hash, frame_size as two f32), and vec(port) with no port.
  Bytes want;
  const auto u64 = [&](std::uint64_t v) {
    for (int k = 0; k < 8; ++k) want.push_back(std::uint8_t(v >> (8 * k)));
  };
  const auto text = [&](std::string_view t) {
    u64(t.size());
    want.insert(want.end(), t.begin(), t.end());
  };
  text("palladion.graph.node.v1");
  text("engine.overlay2d");
  u64(2);
  const ir::Hash step = literal(0x11);
  want.insert(want.end(), step.bytes.begin(), step.bytes.end());
  for (float f : {16.0f, 9.0f}) {
    std::uint8_t b[4];
    std::memcpy(b, &f, 4);
    want.insert(want.end(), b, b + 4);
  }
  u64(0);
  const auto f32 = [&](float f) {
    std::uint8_t b[4];
    std::memcpy(b, &f, 4);
    want.insert(want.end(), b, b + 4);
  };
  const auto node = [&](std::string_view kind) -> const Node& {
    for (const Node& n : g.nodes())
      if (n.kind->id == kind) return n;
    ADD_FAILURE() << "no " << kind;
    return g.nodes()[0];
  };
  const auto index = [&](std::string_view kind) { return std::uint32_t(&node(kind) - g.nodes().data()); };
  EXPECT_EQ(g.preimage(index("engine.overlay2d")), want);
  EXPECT_EQ(ir::blake3(want), node("engine.overlay2d").hash);

  // The composite's: its two list ports, each vec(opt(hash)) of one element.
  want.clear();
  text("palladion.graph.node.v1");
  text("engine.composite");
  u64(3);
  for (float f : {0.125f, 0.25f, 0.5f, 16.0f, 9.0f}) f32(f);
  want.insert(want.end(), 4, 0);  // the look, a u32
  u64(2);
  for (std::string_view producer : {"engine.view3d", "engine.overlay2d"}) {
    u64(1);
    want.push_back(1);
    want.insert(want.end(), node(producer).hash.bytes.begin(), node(producer).hash.bytes.end());
  }
  EXPECT_EQ(g.preimage(index("engine.composite")), want);
}

/// Today's graph at eight shutter steps over made-up section hashes: a 3D view per step, one overlay broadcast across
/// the steps, the composite with every root (its ids included) and an ids root on step 3's view.
Graph eight_step_graph(const RegistrySnapshot& r) {
  GraphBuilder b(r);
  const std::array<float, 2> frame_size{16, 9};
  const NodeRef o = b.add("engine.overlay2d", {Value::of(literal(0x11)), Value::f32s(frame_size)});
  std::vector<Input> views, overlays;
  std::vector<NodeRef> v;
  for (std::uint32_t k = 0; k < 8; ++k) {
    v.push_back(b.add("engine.view3d", {Value::of(literal(0x22)), Value::of(literal(0x33)), Value::u32(k)}, {{}}));
    views.push_back(Input::of(v.back()));
    overlays.push_back(Input::of(o));
  }
  const NodeRef c = b.add("engine.composite",
                          {Value::f32s(std::array<float, 3>{0.125f, 0.25f, 0.5f}), Value::f32s(frame_size), Value::u32(0)},
                          {std::move(views), std::move(overlays)});
  b.picture(c);
  const NodeRef out = b.add("engine.out.rgba8", {}, {{Input::of(c)}});
  b.root(RootKind::Output, out);
  b.root(RootKind::CacheWrite, out);
  b.root(RootKind::Ids, c);
  b.root(RootKind::Ids, v[3]);
  BuildResult res = b.build();
  if (!res.graph) ADD_FAILURE() << all(res);
  return std::move(*res.graph);
}

/// The node hashes, the frame key and each node's main product key of a graph, as hex, in node order.
std::vector<std::string> keys_of(const Graph& g) {
  std::vector<std::string> out;
  for (const Node& n : g.nodes()) out.push_back(n.kind->id + " " + n.hash.hex());
  out.push_back("frame " + frame_key(g).hex());
  for (const Node& n : g.nodes())
    out.push_back("product " + product_key(n.hash, Port::Main, literal(0x44), literal(0x55), literal(0x66)).hex());
  return out;
}

/// The ids product key of each node with an ids port, as hex, in node order.
std::vector<std::string> ids_keys_of(const Graph& g) {
  std::vector<std::string> out;
  for (const Node& n : g.nodes())
    if (n.kind->ids)
      out.push_back(n.kind->id + " " + product_key(n.hash, Port::Ids, literal(0x44), literal(0x55), literal(0x66)).hex());
  return out;
}

// What a picture reads, added to another graph, is the same nodes under the same hashes: with the roots of the graph it
// came from, the same graph. A node nothing under the picture reads stays behind, and one that both have is one node.
TEST(TodaysGraph, AGraftedPictureIsTheSamePicture) {
  const RegistrySnapshot& r = registry();
  const Graph g = eight_step_graph(r);
  GraphBuilder b(r);
  const NodeRef c = b.graft(g);
  b.picture(c);
  add_roots(b, c, {{OutputKind::Rgba8}, true, true});
  const BuildResult again = b.build();
  ASSERT_TRUE(again.graph) << all(again);
  EXPECT_EQ(keys_of(*again.graph), keys_of(g));

  GraphBuilder twice(r);
  const NodeRef one = twice.graft(g), two = twice.graft(g);
  twice.picture(two);
  const BuildResult both = twice.build();
  ASSERT_TRUE(both.graph) << all(both);
  EXPECT_EQ(both.graph->resolved(one), both.graph->resolved(two));
  EXPECT_EQ(both.graph->nodes().size(), g.nodes().size() - 1) << "all but its output";
}

TEST(TodaysGraph, AGraftedPictureReadsNoOtherFrame) {
  GraphBuilder g(registry());
  const auto at = [&](std::int32_t frame, float radius) {
    return g.add("t.blur", {Value::f32(radius)}, {{Input::of(g.add("t.fill", {Value::u32(1)}, {}, {}, frame))}}, "src", frame);
  };
  const NodeRef now = at(0, 1), before = at(-1, 2);
  g.picture(g.add("t.temporal", {Value::f32(1)}, {{Input::of(now)}, {Input::frame(-1, "src", before)}, {Input::absent()}}));
  const BuildResult built = g.build();
  ASSERT_TRUE(built.graph) << all(built);
  GraphBuilder b(registry());
  b.picture(b.graft(*built.graph));
  const BuildResult refused = b.build();
  EXPECT_FALSE(refused.graph);
  EXPECT_NE(all(refused).find("a node of another frame or context"), std::string::npos) << all(refused);
}

// Which list elements' ids a kind reads (kind.h, PortDecl::ids_reads) enters no hash. A compatibility test, which passes
// on the commit before the declaration existed as after it: the eight-step graph's node hashes, frame key and main
// product keys are pinned at that commit, and each ids port's product key beside them.
TEST(TodaysGraph, TheIdsAKindReadsMoveNoNodeHashFrameKeyOrProductKey) {
  EXPECT_EQ(keys_of(eight_step_graph(registry())),
            (std::vector<std::string>{
                "engine.overlay2d 5909ab9ce7c0962edb98bb6db0e0a077c1da98ca2a4a4ba2c24b2421b30f2899",
                "engine.view3d 9114342cef173e727f4f8f1f35b73f471f053aecbff2db66fd7a6536452a1297",
                "engine.view3d 966eb339205bddcf09b042b3ba5672f3602a7b237ffe6eeeb7ab2f4bc38b98b3",
                "engine.view3d ee8dedc63f9e9904bafa7182f800e69f5e3c0f934d7f586814b455020194e121",
                "engine.view3d af8afd33b68dbc5051c879116831b107d534b3f6f50c90b9a6b20ee181d195a8",
                "engine.view3d 28d0513cd0299b7558cd124049aca18ac444c6decf86632c4491a1f4d9348d73",
                "engine.view3d 6220f4a36fa9203514e250aada51b342c68254e1d7b185f8e1b9865607a5a739",
                "engine.view3d be9848157b0faef8adc905cb286bfebbe262877433d58a36a9d4149c5f34042a",
                "engine.view3d bc17c8324515dc0d4af1ab9bb752c6f1a29199f36ada76d433343486551c89a4",
                "engine.composite 56c21eb58c1886d0cdaa6afa9ad80c68a9d7733e84bdc898c5ddddca33730e84",
                "engine.out.rgba8 0805c6755aef2bab1007562fa5def49d09ddea171c1698dc6f54da11d422b9bb",
                "frame 8d64c57992caaedc8e3bb9c7b980d9892e8575c895d2535250c493d938085378",
                "product 9be90e5cd7c860805f3f045b6a85565cd5e3e85e82e4d94f79b621f9d22c9452",
                "product d25b34ba87858f22685e06ce1549fe8263e10cd5a1b2f0173e1110aef9575e9a",
                "product f7fa2658de58286bc4da51576b31b309662bd4e502c5dbec89ab8a50c6dff770",
                "product 6db98f31cf9b4512e8c8a5ac8af72c79b972b6dd335b2ee6a0d2a4fadcea395a",
                "product 2eda3424a4faf29d3c2f1db87c1e46ad303fad3fa5c655500067753b141af9ec",
                "product 78ea6d4c09c9876ea9d9bdc0802d438edc02e923f2bb117840c9136aa32649e0",
                "product d0f03d7055e327975d323294765dca49d52e7005702fbad668d170ee1cf66b3a",
                "product 27b066723bbd5a03f6f08de49b55bea8435373b64d24502dcf9113359ad6d917",
                "product e5822d99334285b15d3f70d71185f85d6d4eff7ab6706ba21a4ef855c1c3bfc9",
                "product e49e8f72cee4ceded9ec2ab639397b411e6167dd7fa2431e308a262aeb622fd5",
                "product d09d974d9ee187348c19f871a258d78631cda726c2a521e0a87fd118f77f554b",
            }));
  EXPECT_EQ(ids_keys_of(eight_step_graph(registry())),
            (std::vector<std::string>{
                "engine.overlay2d dcc7ac8952e400fab92c23c66fbc9cf7813a4a184e2a2cc10401748b95e79cf4",
                "engine.view3d c3077829716b73e6b470dff0754cc6bb7f6d0d4d13395370b3d03ab92741c383",
                "engine.view3d d719ff4057d06e9e3d3ee491d06d86bcca6e5eaa18cb6e04286636898ee63d00",
                "engine.view3d c164aa87e375ce3e5b158b61f56550c626550b3025f5fdc51b6ef8c7ecfaa439",
                "engine.view3d 540cf55ba70c2f839dfd07579e0d5d87c358c09b36994fb586e68aa11da5a660",
                "engine.view3d a319b7d68be6fe82c4d30b15b150e203d8ba471fa48bcc571d58c67554d5d1a3",
                "engine.view3d c9b81b88c5ad016aa5640fb0d2709dff1c1445fa5efee50a54b037b94668298d",
                "engine.view3d 410eb3b5784be7f7c28c9a56bfafd10e897a180d164d26c8d8126e28da2ed2ca",
                "engine.view3d f2b901e540d62ba887e65400d2a261984654edbdef54da7f52881c98421ceeb6",
                "engine.composite 5924b48ad69f9599228b83604733395bd3ba24de55e8badd84dff58a984549d9",
            }));
}

TEST(TodaysGraph, TheCompositeKeepsFrameSizeSoBlankFramesUnderAZoomKeepTwoKeys) {
  const auto a = describe(blank(0, 14.25f)), b = describe(blank(0, 16));
  ASSERT_TRUE(a && b);
  const Graph ga = today(*a), gb = today(*b);
  EXPECT_EQ(ga.nodes().size(), 1u) << "a blank frame is its composite alone";
  EXPECT_NE(frame_key(ga), frame_key(gb));
}

TEST(TodaysGraph, AnOverlayUnderAMovingCameraKeepsItsHash) {
  const auto d = golden_description();
  auto moved = std::make_shared<scene::FrameDescription>(*d);
  auto view = std::make_shared<scene::View>(*d->view);
  view->steps[0].view_from_world[14] = -6;
  view->hash = scene::view_hash(*view);
  moved->view = view;
  const Graph a = today(*d), b = today(*moved);
  const auto hash_of = [](const Graph& g, std::string_view kind) {
    for (const Node& n : g.nodes())
      if (n.kind->id == kind) return n.hash;
    return ir::Hash{};
  };
  EXPECT_EQ(hash_of(a, "engine.overlay2d"), hash_of(b, "engine.overlay2d"));
  EXPECT_NE(hash_of(a, "engine.view3d"), hash_of(b, "engine.view3d"));
  EXPECT_NE(frame_key(a), frame_key(b));
}

// A still scene under light that changes within the shutter: a view a step, or one where the caller takes two for a
// shutter, under the steps' mean where the light only dims and as it is in the middle where a lamp turns.
TEST(TodaysGraph, LightAloneThatChangesTakesOneViewWhereAShutterTakesTwo) {
  const scene::LampValue on{{0, 0, 1}, {}, {1, 1, 1}, 5}, turned{{0, 1, 0}, {}, {1, 1, 1}, 5};
  const auto frame = [&](const scene::LampValue& between, bool moves, std::size_t labels = 0) {
    scene::DescriptionBuilder b;
    b.view(*golden_description()->view);
    b.lamp({.value = {{on, between}, {0, 1, 1, 0}}});
    scene::Draw3 mesh = golden_description()->scene3->draws[0];
    if (moves) mesh.model.resize(4, mesh.model[0]), mesh.model[3][12] = 1;
    b.draw3(mesh);
    if (!labels) b.overlay_step({});
    for (std::size_t k = 0; k < labels; ++k) {
      scene::Draw2 label = *golden_description()->overlay[0]->draws[0];
      label.transform[4] += float(k);
      b.overlay_step({label});
    }
    return b.finish();
  };
  const auto selectors = [&](const scene::FrameDescription& d, bool two_views, bool ids = false) {
    TodayRoots roots;
    roots.outputs = {OutputKind::Rgba8};
    roots.two_views = two_views, roots.ids = ids;
    const BuildResult r = build_today(d, registry(), roots);
    std::vector<std::uint32_t> out;
    if (!r.graph) ADD_FAILURE() << all(r);
    else
      for (const Node& n : r.graph->nodes())
        if (n.kind->id == "engine.view3d") out.push_back(n.params[2].u);
    std::sort(out.begin(), out.end());
    return out;
  };
  using Steps = std::vector<std::uint32_t>;
  const Steps each{0, 1, 2, 3};
  for (const auto& between : {scene::LampValue{}, scene::LampValue{{0, 0, 1}, {}, {1, 0, 0}, 2}, turned}) {
    const auto still = frame(between, false);
    EXPECT_EQ(selectors(*still, false), each);
    EXPECT_EQ(selectors(*still, true, true), each) << "ids are of a step";
    EXPECT_EQ(selectors(*still, true), Steps{between.direction[1] != 0 ? 2u : 4u});
  }
  EXPECT_EQ(selectors(*frame({}, true), false), each);
  EXPECT_EQ(selectors(*frame({}, false, 1), true), Steps{4}) << "a label that holds still is over the mean as over each step";
  EXPECT_EQ(selectors(*frame({}, false, 4), true), each) << "a label that moves covers each step's own light";
}

// Surfaces given as a formula: one node per distinct evaluation, one list element per draw that has a grid.
TEST(TodaysGraph, SurfacesAreNodesOfTheirOwnReadByEveryStepsView) {
  const auto frame = [](float camera) {
    constexpr scene::Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {16, 9};
    scene::CameraStep c;
    c.view_from_world = identity;
    c.view_from_world[14] = camera;
    c.projection = S::Projection::Orthographic;
    c.near = 1;
    c.far = 9;
    c.ortho_height = 9;
    v.steps = {c};
    b.view(v);
    scene::Draw3 d;
    d.kind = scene::Draw3::Kind::Kernel;
    d.kernel.outputs = {0, 1, 2};
    d.kernel.leaf_count = 1;
    const auto draw = [&](std::uint32_t samples, std::vector<float> leaves, std::vector<scene::Mat4> model) {
      d.kernel.u_samples = d.kernel.v_samples = samples;
      d.kernel.params = std::move(leaves);
      d.model = std::move(model);
      b.draw3(d);
    };
    auto moved = identity;
    moved[12] = 1;
    draw(4, {1}, {identity});
    draw(0, {1}, {identity});         // an empty grid: nothing to evaluate or to read
    draw(4, {1, 2}, {identity});      // its leaves change inside the shutter
    draw(4, {1}, {identity, moved});  // the first's evaluation, moving
    b.overlay_step({});
    return b.finish();
  };
  const Graph a = today(*frame(-5)), b = today(*frame(-6));
  const auto hashes = [](const Graph& g, std::string_view kind) {
    std::vector<ir::Hash> out;
    for (const Node& n : g.nodes())
      if (n.kind->id == kind) out.push_back(n.hash);
    return out;
  };
  EXPECT_EQ(hashes(a, kExprSurface).size(), 2u);
  EXPECT_EQ(hashes(a, kExprSurface), hashes(b, kExprSurface));
  ASSERT_EQ(hashes(a, "engine.view3d").size(), 2u);
  EXPECT_NE(hashes(a, "engine.view3d"), hashes(b, "engine.view3d"));
  for (const Node& n : a.nodes()) {
    if (n.kind->id != "engine.view3d") continue;
    ASSERT_EQ(n.inputs.size(), 1u);
    const auto& list = n.inputs[0];
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(a.nodes()[list[0].node.index].params[6].u, 1u);
    EXPECT_EQ(a.nodes()[list[1].node.index].params[6].u, 2u);
    EXPECT_EQ(list[2].node, list[0].node);
  }

  Registry none;
  register_today_kinds(none);
  const BuildResult without = build_today(*frame(-5), *none.freeze());
  EXPECT_FALSE(without.graph);
  EXPECT_NE(all(without).find(kExprSurface), std::string::npos) << all(without);
}

// ---- Identity -----------------------------------------------------------------------------------------------------

/// Today's graph of `d` with a test blur of `radius` after the composite as the picture (none: no blur).
Graph blurred(const scene::FrameDescription& d, std::optional<float> radius) {
  const Graph base = today(d);
  GraphBuilder b(registry());
  // Rebuild today's nodes through the builder, then the blur.
  std::vector<NodeRef> refs;
  for (const Node& n : base.nodes()) {
    std::vector<std::vector<Input>> inputs;
    for (const auto& port : n.inputs) {
      std::vector<Input> elements;
      for (Input in : port) {
        if (in.from == Input::From::Node) in.node = refs[in.node.index];
        elements.push_back(std::move(in));
      }
      inputs.push_back(std::move(elements));
    }
    refs.push_back(b.add(n.kind->id, n.params, std::move(inputs)));
  }
  NodeRef picture = refs[base.picture_index()];
  if (radius) picture = b.add("t.blur", {Value::f32(*radius)}, {{Input::of(picture)}});
  b.picture(picture);
  BuildResult r = b.build();
  if (!r.graph) ADD_FAILURE() << all(r);
  return std::move(*r.graph);
}

TEST(Identity, ABlurAtRadiusZeroIsAbsentAndFramesDifferingOnlyInItShareAKey) {
  const auto d = golden_description();
  const Graph none = blurred(*d, std::nullopt), zero = blurred(*d, 0.0f), one = blurred(*d, 1.0f);
  EXPECT_EQ(zero.nodes().size(), none.nodes().size());
  for (const Node& n : zero.nodes()) EXPECT_NE(n.kind->id, "t.blur");
  EXPECT_EQ(frame_key(zero), frame_key(none));
  EXPECT_EQ(one.nodes().size(), none.nodes().size() + 1);
  EXPECT_NE(frame_key(one), frame_key(none));
}

TEST(Identity, AnimatingTheBlurLateInARunChangesNoEarlierFramesKey) {
  const auto d = golden_description();
  for (int f = 0; f < 10; ++f) {
    const float animated = f < 7 ? 0.0f : float(f - 6);  // the blur starts at frame 7
    const Graph g = blurred(*d, animated), still = blurred(*d, std::nullopt);
    if (f < 7)
      EXPECT_EQ(frame_key(g), frame_key(still)) << "frame " << f;
    else
      EXPECT_NE(frame_key(g), frame_key(still)) << "frame " << f;
  }
}

// ---- Other frames ---------------------------------------------------------------------------------------------------

/// The node of place "src" at absolute frame `g`: a blur of radius `product(g)` (so its hash follows it) over a fill,
/// added at `g - f` frames from the host frame `f`.
NodeRef source_at(GraphBuilder& b, std::int64_t f, std::int64_t g, const std::function<float(std::int64_t)>& product) {
  const std::int32_t at = std::int32_t(g - f);
  return b.add("t.blur", {Value::f32(product(g))}, {{Input::of(b.add("t.fill", {Value::u32(1)}, {}, {}, at))}}, "src", at);
}

/// The temporal test kind at frame `f` of `scene`, reading the product of place "src" at -1 and +1, each through that
/// frame's node, which the graph holds.
ir::Hash temporal_hash(const SceneFrames& scene, std::int64_t f, const std::function<float(std::int64_t)>& product,
                       std::vector<std::uint8_t>* preimage = nullptr) {
  GraphBuilder b(registry());
  const NodeRef in = b.add("t.fill", {Value::u32(1)}, {}, "base");
  const auto of = [&](std::int64_t at) { return source_at(b, f, at, product); };
  const NodeRef t = b.add("t.temporal", {Value::f32(0.5f)},
                          {{Input::of(in)}, {Input::frame(scene, f, -1, "src", of)}, {Input::frame(scene, f, +1, "src", of)}},
                          "temporal");
  b.picture(t);
  BuildResult r = b.build();
  if (!r.graph) {
    ADD_FAILURE() << all(r);
    return {};
  }
  if (preimage) *preimage = r.graph->preimage(r.graph->picture_index());
  return r.graph->picture().hash;
}

float product_at(std::int64_t f, std::int64_t changed = -100) { return float(f + 1) + (f == changed ? 0.5f : 0.0f); }

TEST(OtherFrames, ATemporalNodesHashChangesWithItsNeighboursProductsAndNothingElse) {
  const SceneFrames scene{0, 10};
  for (std::int64_t f = 0; f < 10; ++f) {
    const ir::Hash base = temporal_hash(scene, f, [](std::int64_t g) { return product_at(g); });
    for (std::int64_t changed = -1; changed <= 10; ++changed) {
      const ir::Hash h = temporal_hash(scene, f, [&](std::int64_t g) { return product_at(g, changed); });
      const bool neighbour = (changed == f - 1 || changed == f + 1) && scene.holds(changed);
      EXPECT_EQ(h != base, neighbour) << "frame " << f << ", product of frame " << changed << " changed";
    }
  }
}

TEST(OtherFrames, AnElementOfAnotherFrameIsItsOffsetThenItsNodesHash) {
  // The encoding did not move when another frame's product came to be read through its node: per element, i32 offset,
  // then opt(hash) of that frame's node.
  const SceneFrames scene{0, 10};
  const auto product = [](std::int64_t g) { return product_at(g); };
  std::vector<std::uint8_t> pre;
  temporal_hash(scene, 4, product, &pre);
  const auto source_hash = [&](std::int64_t g) {
    GraphBuilder b(registry());
    b.picture(source_at(b, g, g, product));
    return b.build().graph->picture().hash;
  };
  const auto contains = [&](std::int32_t offset, const ir::Hash& h) {
    std::vector<std::uint8_t> want;
    for (int i = 0; i < 4; ++i) want.push_back(std::uint8_t(std::uint32_t(offset) >> (8 * i)));
    want.push_back(1);
    want.insert(want.end(), h.bytes.begin(), h.bytes.end());
    return std::search(pre.begin(), pre.end(), want.begin(), want.end()) != pre.end();
  };
  EXPECT_TRUE(contains(-1, source_hash(3)));
  EXPECT_TRUE(contains(+1, source_hash(5)));
}

TEST(OtherFrames, AReadOutsideTheScenesFramesIsAbsentWithOneEncodingWhateverAJobAsks) {
  const SceneFrames scene{0, 10};
  const auto product = [](std::int64_t g) { return product_at(g); };
  // A job over frames [0, 3) or [0, 10) reads the same scene: frame 0's -1 is absent either way, and the encoding is
  // the offset with no hash.
  const ir::Hash first = temporal_hash(scene, 0, product);
  GraphBuilder b(registry());
  const NodeRef in = b.add("t.fill", {Value::u32(1)}, {}, "base");
  b.picture(b.add("t.temporal", {Value::f32(0.5f)},
                  {{Input::of(in)}, {Input::frame(-1, "src", std::nullopt)}, {Input::frame(+1, "src", source_at(b, 0, 1, product))}},
                  "temporal"));
  BuildResult r = b.build();
  ASSERT_TRUE(r.graph) << all(r);
  EXPECT_EQ(r.graph->picture().hash, first);
  // The last frame's +1 likewise; and an absent read differs from a present one.
  EXPECT_NE(temporal_hash(scene, 9, product), temporal_hash(SceneFrames{0, 11}, 9, product));
}

TEST(OtherFrames, AStillSceneCollapsesItsWindowIntoTheHostsNode) {
  // Nodes of equal hash are one node, a neighbour's and the host's alike: the node holds the host's frame.
  const SceneFrames scene{0, 10};
  const auto still = [](std::int64_t) { return 7.0f; };
  GraphBuilder b(registry());
  const auto of = [&](std::int64_t at) { return source_at(b, 4, at, still); };
  const NodeRef prev = of(3);  // the neighbour first: the merged node still holds frame 0
  const NodeRef in = source_at(b, 4, 4, still);
  b.picture(b.add("t.temporal", {Value::f32(0.5f)},
                  {{Input::of(in)}, {Input::frame(-1, "src", prev)}, {Input::frame(scene, 4, +1, "src", of)}}, "temporal"));
  BuildResult r = b.build();
  ASSERT_TRUE(r.graph) << all(r);
  EXPECT_EQ(r.graph->nodes().size(), 3u);  // the fill, the blur, the temporal node
  EXPECT_EQ(r.graph->nodes()[r.graph->resolved(in)].frame, 0);
  EXPECT_EQ(r.graph->resolved(prev), r.graph->resolved(in));
}

// ---- Keys -----------------------------------------------------------------------------------------------------------

ir::Hash h(std::uint8_t b) {
  ir::Hash out;
  out.bytes.fill(b);
  return out;
}

TEST(Keys, TheFrameKeyIsThePictureNodesUnderItsOwnDomain) {
  const auto d = golden_description();
  const Graph g = today(*d);
  EXPECT_EQ(frame_key(g), frame_key(g.picture().hash));
  EXPECT_NE(frame_key(g), g.picture().hash);
  // Not the present path's key, whose domain is v1.
  const Bytes snapshot = scene::to_snapshot(*d);
  EXPECT_NE(frame_key(g), *ir::frame_key(std::span<const std::uint8_t>(snapshot)));
}

TEST(Keys, EachInputOfTheProductKeyChangesIt) {
  const ir::Hash base = product_key(h(1), Port::Main, h(2), h(3), h(4));
  std::set<ir::Hash> keys{base};
  EXPECT_TRUE(keys.insert(product_key(h(9), Port::Main, h(2), h(3), h(4))).second) << "node";
  EXPECT_TRUE(keys.insert(product_key(h(1), Port::Ids, h(2), h(3), h(4))).second) << "port";
  EXPECT_TRUE(keys.insert(product_key(h(1), Port::Main, h(9), h(3), h(4))).second) << "preset key";
  EXPECT_TRUE(keys.insert(product_key(h(1), Port::Main, h(2), h(9), h(4))).second) << "render epoch";
  EXPECT_TRUE(keys.insert(product_key(h(1), Port::Main, h(2), h(3), h(9))).second) << "stored layout";
  EXPECT_TRUE(keys.insert(product_key(h(1), Port::Main, h(2), h(3), h(4), SampleRange{0, 16})).second) << "samples";
  EXPECT_TRUE(keys.insert(product_key(h(1), Port::Main, h(2), h(3), h(4), SampleRange{16, 16})).second) << "first";
  EXPECT_TRUE(keys.insert(product_key(h(1), Port::Main, h(2), h(3), h(4), SampleRange{0, 32})).second) << "count";
}

TEST(Keys, TheRenderEpochChangesWithEachInputTheMathLibraryIncluded) {
  const RenderEpochInputs in{h(1), h(2), h(3), h(4), h(5)};
  const ir::Hash base = render_epoch(in);
  std::set<ir::Hash> seen{base};
  for (int field = 0; field < 5; ++field) {
    RenderEpochInputs x = in;
    ir::Hash* f[] = {&x.engine_build_id, &x.shader_pack, &x.colour_config, &x.device_fingerprint, &x.math_library};
    *f[field] = h(9);
    EXPECT_TRUE(seen.insert(render_epoch(x)).second) << "field " << field;
  }
  // Not the present path's epoch over the same four inputs.
  EXPECT_NE(base, ir::render_epoch({h(1), h(2), h(3), {}}));
  // The render key is the present path's composition.
  EXPECT_EQ(render_key(h(6), h(7), base), ir::render_key(h(6), h(7), base));
}

TEST(Keys, ADevicesFingerprintIsThePresentPaths) {
  gpu::DeviceFacts f;
  f.backend = gpu::Backend::Metal;
  f.adapter = "Apple M2";
  f.driver = "4";
  EXPECT_EQ(device_fingerprint_hash(f), ir::device_fingerprint_hash({S::Backend::Metal, "Apple M2", "4"}));
  f.backend = gpu::Backend::Vulkan;
  EXPECT_EQ(device_fingerprint_hash(f), ir::device_fingerprint_hash({S::Backend::Vulkan, "Apple M2", "4"}));
}

}  // namespace
}  // namespace palladion::graph::test
