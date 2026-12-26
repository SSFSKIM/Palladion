// Today's graph and the frame key (key.h, today.h; the plan's M1, "Today's graph and the key", "Identity", "Other
// frames"): the key's equal classes match ir::frame_key's in both directions over K4's closed-form fixtures and
// hand-built snapshots; N1's key contract holds with the graph's key; a root changes no key; goldens pin one node hash
// of each kind and one frame key; a node at its identity is absent; a node reading other frames carries their hashes.
#include <gtest/gtest.h>

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <optional>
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
  ParamDecl surfaces;
  surfaces.name = "surfaces";
  surfaces.type = ParamType::Hash;
  ParamDecl textured;
  textured.name = "textured";
  textured.type = ParamType::Bool;
  textured.shape = true;
  surface.params = {surfaces, textured};
  PortDecl fields;
  fields.name = "fields";
  fields.list = true;
  surface.inputs = {fields};
  surface.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  surface.reuse = Reuse::Shared;
  std::string error;
  if (!r.add_kind(std::move(surface), &error)) throw std::logic_error(error);
}

// The kinds of cpp/render/world2d, likewise: their ports and what of them is hashed.
void register_world_kinds(Registry& r) {
  const ProductType picture{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, Raster{}};
  const auto parameter = [](const char* name, ParamType type, std::uint8_t count = 1) {
    ParamDecl p;
    p.name = name, p.type = type, p.count = count;
    return p;
  };
  const auto port = [](const char* name, Domain domain, Structure structure, Coverage coverage, bool list) {
    PortDecl p;
    p.name = name, p.domain = domain, p.structure = structure, p.coverage = coverage, p.list = p.optional = list;
    return p;
  };
  NodeKind world;
  world.id = kWorld2d, world.stage = Stage::Frame, world.conversion = Conversion::Composite;
  for (const char* name : {"layers", "copies", "drawn"}) world.inputs.push_back(port(name, Domain::Data, Structure::Records, Coverage::None, true));
  world.params = {parameter("layers", ParamType::Hash), parameter("background", ParamType::F32, 3), parameter("frame_size", ParamType::F32, 2)};
  world.output = fixed(picture), world.reuse = Reuse::Shared;
  NodeKind over;
  over.id = kOver2d, over.stage = Stage::Frame, over.conversion = Conversion::Composite;
  over.inputs = {port("world", Domain::DisplayLinear, Structure::PerPixel, Coverage::None, false),
                 port("overlay", Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, false)};
  over.output = fixed(picture);
  std::string error;
  if (!r.add_kind(std::move(world), &error) || !r.add_kind(std::move(over), &error)) throw std::logic_error(error);
}

// A finish, whose nodes are cpp/render/loop's and get what they do from the description (render/source).
void register_finish_kind(Registry& r) {
  NodeKind finish;
  finish.id = "t.finish", finish.stage = Stage::Frame, finish.conversion = Conversion::Composite;
  PortDecl light;
  light.name = "light", light.domain = Domain::DisplayLinear, light.structure = Structure::PerPixel, light.coverage = Coverage::None;
  finish.inputs = {light};
  ParamDecl numbers, above;
  numbers.name = "numbers", numbers.type = ParamType::Hash;
  above.name = "above_white", above.type = ParamType::Bool;
  finish.params = {numbers, above};
  finish.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, Raster{}});
  std::string error;
  if (!r.add_kind(std::move(finish), &error)) throw std::logic_error(error);
}
FinishBy finish_of(const scene::FrameDescription& d) {
  if (!d.finish && !d.above_white) return {};
  return [&d](GraphBuilder& b, NodeRef light, const auto& effects, const auto&, auto) {
    return b.add("t.finish", {Value::of(d.finish ? d.finish->hash : ir::Hash{}), Value::boolean(d.above_white)}, {{Input::of(effects(light))}});
  };
}

const RegistrySnapshot& registry() {
  static const std::shared_ptr<const RegistrySnapshot> r = [] {
    Registry x;
    register_today_kinds(x);
    register_surface_kind(x);
    register_world_kinds(x);
    register_finish_kind(x);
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

// What render/world2d says of a frame's layers, as far as a key goes: theirs, in order.
std::optional<WorldInputs> world_of(const scene::FrameDescription& d) {
  if (d.world.empty()) return std::nullopt;
  scene::Encoder e("test.world");
  e.count(d.world);
  for (const auto& l : d.world) e.hash(l.hash);
  return WorldInputs{.hash = e.done(), .layers = {}, .copies = {}, .drawn = std::nullopt, .drawn_layers = {}};
}

ir::Hash key_of(const scene::FrameDescription& d) {
  const auto world = world_of(d);
  const BuildResult r = build_today(d, registry(), {}, {}, {}, nullptr, {}, world ? &*world : nullptr, finish_of(d));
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

TEST(TodaysGraph, LayersInTheWorldTakeTheBackgroundsPlace) {
  const auto d = describe(scene::testing::world_snapshot());
  ASSERT_TRUE(d);
  const auto count = [](const Graph& g, std::string_view kind) { return std::ranges::count_if(g.nodes(), [&](const Node& n) { return n.kind->id == kind; }); };
  EXPECT_FALSE(build_today(*d, registry()).graph) << "nobody says what they read";
  auto world = world_of(*d);
  const Graph over = [&] { auto r = build_today(*d, registry(), {}, {}, {}, nullptr, {}, &*world); EXPECT_TRUE(r.graph) << all(r); return r.graph ? std::move(*r.graph) : Graph{}; }();
  EXPECT_EQ(count(over, kWorld2d), 1);
  EXPECT_EQ(count(over, kOver2d), 1);
  EXPECT_EQ(count(over, "engine.composite"), 0);
  scene::FrameDescription bare = *d;
  bare.overlay.clear();
  const auto alone = build_today(bare, registry(), {}, {}, {}, nullptr, {}, &*world);
  ASSERT_TRUE(alone.graph) << all(alone);
  EXPECT_EQ(count(*alone.graph, kWorld2d), 1);
  EXPECT_EQ(count(*alone.graph, kOver2d), 0) << "nothing flat, nothing to lay over";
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
  mesh.model.push_back(scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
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
  const NodeRef o = b.add("engine.overlay2d", {Value::of(literal(0x11)), Value::f32s(frame_size), Value::f32s(std::array<float, 2>{})});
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

// Re-pinned when engine.view3d gained its list of surfaces, when engine.composite gained the frame's look, and when
// engine.overlay2d gained its lists of kept layers, of runs, of paints and of views, and the middle of what it shows: the hashes of the kind, and of what reads one, moved.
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
                         {"engine.composite", "fe7f76101f45acc648edad15c595143764ad6016ed3de1879b61514e67c5b828"},
                         {"engine.out.rgba8", "a6dd2f3ff204cc5b8fae24d4ec5b09c3f0a8a3ffc88ee57a73d55fc1464b13a7"},
                         {"engine.overlay2d", "d477714a948c4830b5d43116ca19c94989916e6a046b3871325ddf9b351c118f"},
                         {"engine.view3d", "8098f09fda6afce08176e7f5d2ecc2572560f1462881eb61b6a7d1820ef2cdf3"},
                     }));
  EXPECT_EQ(frame_key(g).hex(), "cdac5329633c97cffc408e27c483a5816bddd96e613900ec5d68d164d3ce774e");

  // The overlay node's preimage, written out by hand from graph.h's definition: the domain, the kind as text,
  // vec(parameter) (the step's hash, frame_size and middle as two f32 each), and vec(port): the lists of kept layers, of runs, of paints and of views,
  // with none.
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
  u64(3);
  const ir::Hash step = literal(0x11);
  want.insert(want.end(), step.bytes.begin(), step.bytes.end());
  for (float f : {16.0f, 9.0f, 0.0f, 0.0f}) {
    std::uint8_t b[4];
    std::memcpy(b, &f, 4);
    want.insert(want.end(), b, b + 4);
  }
  u64(4);
  u64(0);
  u64(0);
  u64(0);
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
  const NodeRef o = b.add("engine.overlay2d", {Value::of(literal(0x11)), Value::f32s(frame_size), Value::f32s(std::array<float, 2>{})});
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

// What it reads of other frames comes along, each at its own offset, though the graph it comes from has one node for equal ones.
TEST(TodaysGraph, AGraftedPictureKeepsWhatItReadsOfOtherFrames) {
  for (const float before : {2.f, 1.f}) {  // another picture then, or this one's
    GraphBuilder g(registry());
    const auto at = [&](std::int32_t frame, float radius) {
      return g.add("t.blur", {Value::f32(radius)}, {{Input::of(g.add("t.fill", {Value::u32(1)}, {}, {}, frame))}}, "src", frame);
    };
    const NodeRef now = at(0, 1), then = at(-1, before);
    g.picture(g.add("t.temporal", {Value::f32(1)}, {{Input::of(now)}, {Input::frame(-1, "src", then)}, {Input::absent()}}));
    const BuildResult built = g.build();
    ASSERT_TRUE(built.graph) << all(built);
    GraphBuilder b(registry());
    b.picture(b.graft(*built.graph));
    const BuildResult again = b.build();
    ASSERT_TRUE(again.graph) << all(again);
    EXPECT_EQ(keys_of(*again.graph), keys_of(*built.graph));
    EXPECT_EQ(again.graph->order_key(), built.graph->order_key());
    // One node of it, as the frame's before this one's.
    GraphBuilder one(registry());
    const auto src = one.graft(*built.graph, "src", -1);
    ASSERT_TRUE(src);
    EXPECT_FALSE(one.graft(*built.graph, "elsewhere", -1));
    one.picture(one.add("t.temporal", {Value::f32(1)}, {{Input::of(one.add("t.blur", {Value::f32(5)}, {{Input::of(one.add("t.fill", {Value::u32(1)}))}}))}, {Input::frame(-1, "src", *src)}, {Input::absent()}}));
    const BuildResult other = one.build();
    ASSERT_TRUE(other.graph) << all(other);
    const Node& n = other.graph->nodes()[other.graph->resolved(*src)];
    EXPECT_EQ(n.frame, -1);
    EXPECT_EQ(n.hash, built.graph->nodes()[built.graph->resolved(now)].hash);
  }
}

// Which list elements' ids a kind reads (kind.h, PortDecl::ids_reads) enters no hash. A compatibility test, which passes
// on the commit before the declaration existed as after it: the eight-step graph's node hashes, frame key and main
// product keys are pinned at that commit, and each ids port's product key beside them.
TEST(TodaysGraph, TheIdsAKindReadsMoveNoNodeHashFrameKeyOrProductKey) {
  EXPECT_EQ(keys_of(eight_step_graph(registry())),
            (std::vector<std::string>{
                "engine.overlay2d d477714a948c4830b5d43116ca19c94989916e6a046b3871325ddf9b351c118f",
                "engine.view3d 8098f09fda6afce08176e7f5d2ecc2572560f1462881eb61b6a7d1820ef2cdf3",
                "engine.view3d a4de8791d78c48281e1d24c28a84fb51a226dd4e075aa69f4ff71888905e233c",
                "engine.view3d 00cfa061718a922d23e021a4159ad3fb39df2b4ce23dd7e5d52834fd60c4b6e7",
                "engine.view3d 4915a83a5ce65d534b7326cfeccee75c14d280dae85f26bcf5cc4030e4a8af65",
                "engine.view3d d3bd06740833f64477e08c43f2e895e9f703594649d3276947f5c6758e26de16",
                "engine.view3d 736394fbf6bb4797b1b3a55dcf7244ac07e46b2e22f72bcbd1ee224a91b4a267",
                "engine.view3d d10fdb7b3ed3aa80d4918356ebd526444edb6209e0f6d2778afd21f8456c77fc",
                "engine.view3d 68895d5a5f931612972f93ecc5e4272e328099496783d84a8767bfc8b2ad2600",
                "engine.composite 41a3adcef4f39683ee74255e1d1c56366e31578eca7bf873a3adfbf3b6d6c327",
                "engine.out.rgba8 0826054c90b2daf4eef4f53fdea881b1ab6d02cc1ecf6dcfa4a3ded77a4112ed",
                "frame 67e9eaee3b94a1218d20eb349534d6bf700b3f69aa18955b9562f7d3541d68db",
                "product d686913ef02d32c3d1834309c17c23dfc01f80a0ceed60bfa5e147a39eb6c1a3",
                "product 24752b9bb214fbb139699b8eea66a129df6ccdac5a11be4d076493399421866b",
                "product 7ae9a61bb9a8f6723205eff39aa9f28546c1bcf06e2b51974eafad1eeecb55fc",
                "product c19c57946ac7b4cea10b03e33bc0488a5633a3333bf36a1061a732513363d306",
                "product 525828ebf972f25333208a4ee96b9e01e786418c546d9cd00ac2a68a17818851",
                "product 54f6c05005ffd66ac68bde0cd271121c17a8c537d56aa374d4f9684760f98acd",
                "product 9fb64a4fea55c5e4a7dcf5d2685d004ff673caf9033b8270336bfe43bb5ec39f",
                "product 74afa5a4331acaadbb66870d4462b2fe2b86ae10cae555a7934de59de9c251d0",
                "product 5c3ed05daceb3eec860894567dc3b9bb8fc8a9789c5c9aa427edc4a3dd48ba21",
                "product e90517c314096760f50c5c0424816a8577341984e9116790d14d2f7fc88183e6",
                "product 91b93bc4758a6840824ae80e8dddca481996ccfc4cc7482e9e3c0cbfe9f5e830",
            }));
  EXPECT_EQ(ids_keys_of(eight_step_graph(registry())),
            (std::vector<std::string>{
                "engine.overlay2d 867424f7ec17d4d02741a352827a767a89af18f38a2b27cb0171ab4029ba0da5",
                "engine.view3d 4fe094899973fb8439d1bb164f5e34bada6420eb066672daeebf200a5eef0412",
                "engine.view3d 55066e853317c154d487c1ead6cbf186f3b02a134744be3752b5e29a92007f9c",
                "engine.view3d 19754028fb8128b0266da8a09e702e8c70e40cad553c36a066fc950810646b44",
                "engine.view3d db79ea353905fcc29cc84da97179ded2af17b5d17d566c8b855a06e96882f6c7",
                "engine.view3d 3f4eb79f266a2ac20d960fee820a9d8a334cbfe60a6455b141960ad4e3024c69",
                "engine.view3d 0c7f0d99b79d86b6836b2490954780c98db211296b91d3359e81d59a067be801",
                "engine.view3d cba7ea00485bb991912a47a175007a8da4cd611ddc93c30a03f05ed4cc209385",
                "engine.view3d c4a53aafe6fc962f94a60a5a5d2f6436de9e66aa6216a3c20fccae170a5195cd",
                "engine.composite 704faf22d52cf8a45558ffbed08619cfea40ec4c3c341c23501716ff0cd22ea3",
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
    scene::Draw3 mesh = golden_description()->scene3->draw(0);
    if (moves) mesh.model.resize(4, mesh.model[0]), mesh.model[3].at[0] = 1;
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

// Surfaces given as a formula: one node for those with leaves and one for those without, whatever stands where, read by
// every step's view.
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
    const auto draw = [&](std::uint32_t samples, std::vector<float> leaves, scene::BlockArray<scene::Pose> model) {
      d.kernel.u_samples = d.kernel.v_samples = samples;
      d.kernel.leaf_count = leaves.empty() ? 0 : 1;
      d.kernel.params = std::move(leaves);
      d.model = std::move(model);
      b.draw3(d);
    };
    auto moved = identity;
    moved[12] = camera;
    draw(4, {1}, {identity});
    draw(0, {1}, {identity});        // an empty grid: nothing to evaluate or to read
    draw(4, {1, 2}, {identity});     // its leaves change inside the shutter
    draw(4, {}, {identity, moved});  // it only moves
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
    ASSERT_EQ(n.inputs.size(), 3u);  // and the pictures of cards and the bodies, none here
    const auto& list = n.inputs[0];
    ASSERT_EQ(list.size(), 2u);
    EXPECT_NE(list[0].node, list[1].node);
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
