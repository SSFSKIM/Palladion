// The type checks (graph.h, T1 to T12; root I4's list): each rule has a graph built to break it, which is refused
// naming that rule and no other, with the node and the port; and a graph with a test kind inserted at each of stages
// 1, 6 and 7 is accepted.
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "test_kinds.h"

namespace palladion::graph::test {
namespace {

using Strings = std::vector<std::string>;

std::string all(const BuildResult& r) {
  std::string s;
  for (const GraphError& e : r.errors) s += e.to_string() + "\n";
  return s;
}

ProductType triple() {
  return {Domain::BackdropTriple, Structure::PerSample, Coverage::TripleW, frame_raster(true)};
}
ProductType overlay(std::uint32_t pattern = 0) {
  Raster r = frame_raster(true);
  r.pattern = pattern;
  return {Domain::SrgbEncoded, Structure::PerPixel, Coverage::Overlay, r};
}
ProductType encoded() { return {Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, frame_raster()}; }

/// Today's kinds, the test kinds, and the kinds the cases below break rules with.
class Types : public ::testing::Test {
 protected:
  void SetUp() override {
    Registry r;
    register_today_kinds(r);
    register_test_kinds(r);
    const auto add = [&](NodeKind k) {
      std::string error;
      ASSERT_TRUE(r.add_kind(std::move(k), &error)) << error;
    };
    NodeKind k;

    // An output encode that reads the picture and, on a second port, another frame's picture: an output kind may read
    // nothing but the picture (`roots`).
    k = {};
    k.id = "t.out.prev";
    k.stage = Stage::Output;
    k.conversion = Conversion::OutputEncode;
    {
      PortDecl prev = port("prev", display());
      prev.other_frames = prev.optional = true;
      k.inputs = {port("picture", display()), prev};
    }
    k.output = fixed(encoded());
    add(k);

    // A stage 6 kind with an enum parameter of two listed values (T12).
    k = {};
    k.id = "t.mode";
    k.stage = Stage::Frame;
    k.inputs = {port("in", display())};
    {
      ParamDecl mode;
      mode.name = "mode";
      mode.type = ParamType::Enum;
      mode.values = {0, 1};
      k.params = {mode};
    }
    k.output = as_port(0);
    add(k);

    // A stage 7 source that converts nothing, and a stage 6 kind that reads it as if it were display-linear.
    k = {};
    k.id = "t.stamp";
    k.stage = Stage::Output;
    k.output = fixed(encoded());
    add(k);
    k = {};
    k.id = "t.decode";
    k.stage = Stage::Frame;
    k.inputs = {port("in", encoded())};
    k.output = fixed(display());
    add(k);

    // A stage 2 source, and a composite that takes it for the triple.
    k = {};
    k.id = "t.material";
    k.stage = Stage::Sample;
    k.output = fixed({Domain::SceneLinear, Structure::PerSample, Coverage::SampleOA, frame_raster(true)});
    add(k);
    k = {};
    k.id = "t.composite_samples";
    k.stage = Stage::Frame;
    k.conversion = Conversion::Composite;
    k.inputs = {port("samples", {Domain::SceneLinear, Structure::PerSample, Coverage::SampleOA, {}})};
    k.output = fixed(display());
    add(k);

    // A spreading stage 3 kind that resolves the samples itself.
    k = {};
    k.id = "t.spread_resolve";
    k.stage = Stage::Scene;
    k.scene_form = SceneForm::Spreading;
    k.inputs = {port("in", triple())};
    k.output = fixed({Domain::BackdropTriple, Structure::PerPixel, Coverage::TripleW, frame_raster(true)});
    add(k);

    // A layer kind that drops its coverage.
    k = {};
    k.id = "t.flatten";
    k.stage = Stage::Layer;
    k.inputs = {port("in", overlay())};
    k.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, frame_raster(true)});
    add(k);

    // A stage 6 source that writes a layer's type, and a stage 3 kind of no restricted form.
    k = {};
    k.id = "t.misstaged";
    k.stage = Stage::Frame;
    k.output = fixed(overlay());
    add(k);
    k = {};
    k.id = "t.free_scene";
    k.stage = Stage::Scene;
    k.inputs = {port("in", triple())};
    k.output = as_port(0);
    add(k);

    // Two pictures mixed; a placed picture read resampled.
    k = {};
    k.id = "t.mix";
    k.stage = Stage::Frame;
    k.inputs = {port("a", display()), port("b", display())};
    k.output = as_port(0);
    add(k);
    k = {};
    k.id = "t.place";
    k.stage = Stage::Frame;
    PortDecl placed = port("placed", data());
    placed.resampled = true;
    k.inputs = {port("in", display()), placed};
    k.output = as_port(0);
    add(k);
    // A picture made a texture (render-to-texture: an image into Data, at the image's raster).
    k = {};
    k.id = "t.texture";
    k.stage = Stage::Data;
    k.conversion = Conversion::RenderToTexture;
    k.inputs = {port("image", display())};
    k.output = [](const TypeArgs& a) {
      ProductType t = data();
      if (const ProductType* in = a.first(0)) t.raster = in->raster;
      return t;
    };
    add(k);
    // A bool parameter.
    k = {};
    k.id = "t.switch";
    k.stage = Stage::Frame;
    k.inputs = {port("in", display())};
    ParamDecl on;
    on.name = "on";
    on.type = ParamType::Bool;
    k.params = {on};
    k.output = as_port(0);
    add(k);

    // A stage 5 source with a pattern of its own, and a composite whose ports take the node's raster.
    k = {};
    k.id = "t.layer";
    k.stage = Stage::Layer;
    k.params = {u32("pattern")};
    k.output = [](const TypeArgs& a) { return overlay(a.params[0].u); };
    add(k);
    k = {};
    k.id = "t.composite";
    k.stage = Stage::Frame;
    k.conversion = Conversion::Composite;
    k.inputs = {port("view3d", triple()), port("overlay", overlay())};
    k.output = fixed(display());
    add(k);

    // A stage 7 kind after an encode.
    k = {};
    k.id = "t.after";
    k.stage = Stage::Output;
    k.inputs = {port("in", encoded())};
    k.output = as_port(0);
    add(k);

    // Absent over an optional base when transparent.
    k = {};
    k.id = "t.over";
    k.stage = Stage::Frame;
    PortDecl base = port("base", display());
    base.optional = true;
    k.inputs = {base, port("top", display())};
    k.params = {f32("opacity")};
    k.output = as_port(1);
    k.identity = NodeKind::Identity{[](std::span<const Value> p) { return p[0].f[0] == 0.0f; }, 0};
    add(k);

    // A spread with no entity rule.
    k = {};
    k.id = "t.smear";
    k.stage = Stage::Frame;
    k.inputs = {port("in", display())};
    k.params = {u32("radius")};
    k.output = as_port(0);
    k.reach = [](std::span<const Value> p) { return p[0].u; };
    add(k);
    snapshot = r.freeze();  // graphs are built against the frozen registry, as frames build them
  }

  NodeRef fill(GraphBuilder& b, std::uint32_t den = 1) { return b.add("t.fill", {Value::u32(den)}); }
  NodeRef view3d(GraphBuilder& b) {
    ir::Hash v, s;
    v.bytes.fill(1);
    s.bytes.fill(2);
    return b.add("engine.view3d", {Value::of(v), Value::of(s), Value::u32(0)}, {{}});
  }
  NodeRef overlay2d(GraphBuilder& b) {
    ir::Hash h;
    h.bytes.fill(3);
    return b.add("engine.overlay2d", {Value::of(h), Value::f32s(std::array<float, 2>{16, 9}), Value::f32s(std::array<float, 2>{})});
  }

  /// Builds `b` with `picture` and expects exactly `rules`.
  void expect(GraphBuilder& b, NodeRef picture, const Strings& rules) {
    b.picture(picture);
    const BuildResult r = b.build();
    EXPECT_EQ(r.rules(), rules) << all(r);
    EXPECT_EQ(r.graph.has_value(), rules.empty());
    last = r;
  }

  /// The registry as a frame reads it (graph building takes a snapshot, never the builder).
  const RegistrySnapshot& snap() const { return *snapshot; }
  std::shared_ptr<const RegistrySnapshot> snapshot;
  BuildResult last;
};

TEST_F(Types, T1AnEdgeOfAnotherTypeIsRefusedNamingThePort) {
  GraphBuilder b(snap());
  const NodeRef blur = b.add("t.blur", {Value::f32(1)}, {{Input::of(overlay2d(b))}});
  expect(b, blur, {"T1"});
  ASSERT_EQ(last.errors.size(), 1u);
  EXPECT_EQ(last.errors[0].port, "in");
  EXPECT_EQ(last.errors[0].kind, "t.blur");
  EXPECT_NE(last.errors[0].to_string().find("T1: node 1 (t.blur), port 'in'"), std::string::npos)
      << last.errors[0].to_string();
}

TEST_F(Types, T2ADomainChangesOnlyAcrossAConversionInItsOwnDirection) {
  {
    GraphBuilder b(snap());
    expect(b, b.add("t.decode", {}, {{Input::of(b.add("t.stamp", {}))}}), {"T2"});
  }
  {
    GraphBuilder b(snap());
    expect(b, b.add("t.composite_samples", {}, {{Input::of(b.add("t.material", {}))}}), {"T2"});
  }
}

TEST_F(Types, T3StructureIsReducedOnlyByTheViewsResolveAndTheComposite) {
  GraphBuilder b(snap());
  expect(b, b.add("t.spread_resolve", {}, {{Input::of(view3d(b))}}), {"T3"});
}

TEST_F(Types, T4CoverageTravels) {
  GraphBuilder b(snap());
  expect(b, b.add("t.flatten", {}, {{Input::of(overlay2d(b))}}), {"T4"});
}

TEST_F(Types, T5AKindWritesItsStagesTypesAndStage3IsRestricted) {
  {
    GraphBuilder b(snap());
    expect(b, b.add("t.misstaged", {}), {"T5"});
  }
  {
    GraphBuilder b(snap());
    expect(b, b.add("t.free_scene", {}, {{Input::of(view3d(b))}}), {"T5"});
  }
}

TEST_F(Types, T6InputsShareTheNodesRaster) {
  {
    GraphBuilder b(snap());
    expect(b, b.add("t.mix", {}, {{Input::of(fill(b))}, {Input::of(fill(b, 2))}}), {"T6"});
  }
  {
    GraphBuilder b(snap());  // resampled, but no render-to-texture kind on the edge
    expect(b, b.add("t.place", {}, {{Input::of(fill(b))}, {Input::of(b.add("t.field", {Value::u32(1)}))}}), {"T6"});
  }
  {
    GraphBuilder b(snap());  // a half-size picture made a texture and placed: accepted
    const NodeRef texture = b.add("t.texture", {}, {{Input::of(fill(b, 2))}});
    expect(b, b.add("t.place", {}, {{Input::of(fill(b))}, {Input::of(texture)}}), {});
  }
  {
    GraphBuilder b(snap());  // a rendered image at another raster on a Data port not declared resampled
    const NodeRef texture = b.add("t.texture", {}, {{Input::of(fill(b, 2))}});
    expect(b, b.add("t.grade", {Value::f32(1)}, {{Input::of(fill(b))}, {Input::of(texture)}}), {"T6"});
  }
  {
    Registry x;  // an image port cannot be declared resampled
    NodeKind k;
    k.id = "t.bad_place";
    k.output = fixed(display());
    k.inputs = {port("placed", display())};
    k.inputs[0].resampled = true;
    std::string error;
    EXPECT_FALSE(x.add_kind(k, &error));
    EXPECT_NE(error.find("resampled"), std::string::npos) << error;
  }
}

TEST_F(Types, T7AnOverlaysPatternIsItsViews) {
  GraphBuilder b(snap());
  const NodeRef v = view3d(b), o = b.add("t.layer", {Value::u32(7)});
  expect(b, b.add("t.composite", {}, {{Input::of(v)}, {Input::of(o)}}), {"T7"});
  GraphBuilder same(snap());
  const NodeRef v2 = view3d(same), o2 = same.add("t.layer", {Value::u32(0)});
  expect(same, same.add("t.composite", {}, {{Input::of(v2)}, {Input::of(o2)}}), {});
}

TEST_F(Types, T8AnEncodedRootHasExactlyOneEncodeAndNothingAfterIt) {
  {
    GraphBuilder b(snap());  // an output root with no encode
    const NodeRef blur = b.add("t.blur", {Value::f32(1)}, {{Input::of(fill(b))}});
    b.root(RootKind::Output, blur);
    expect(b, blur, {"T8"});
  }
  {
    GraphBuilder b(snap());  // something after the encode
    const NodeRef pic = fill(b);
    const NodeRef enc = b.add("engine.out.rgba8", {}, {{Input::of(pic)}});
    b.root(RootKind::Output, b.add("t.after", {}, {{Input::of(enc)}}));
    expect(b, pic, {"T8"});
  }
}

TEST_F(Types, T9ANodeAtItsIdentityWithNothingToReadIsRefused) {
  GraphBuilder b(snap());
  expect(b, b.add("t.over", {Value::f32(0)}, {{Input::absent()}, {Input::of(fill(b))}}), {"T9"});
  GraphBuilder present(snap());  // not at its identity: present, and the base may be absent
  expect(present, present.add("t.over", {Value::f32(0.5f)}, {{Input::absent()}, {Input::of(fill(present))}}), {});
}

TEST_F(Types, T10ANodeReadingItselfThroughOtherFramesIsRefused) {
  const auto fill_at = [](GraphBuilder& b, std::int32_t frame) { return b.add("t.fill", {Value::u32(1)}, {}, {}, frame); };
  {
    GraphBuilder b(snap());  // N reads its own output at -1, outside the scene's frames: refused by its place all the same
    const NodeRef n = b.add("t.temporal", {Value::f32(1)},
                            {{Input::of(fill(b))}, {Input::frame(-1, "N", std::nullopt)}, {Input::absent()}}, "N");
    expect(b, n, {"T10"});
  }
  {
    GraphBuilder b(snap());  // N reads its own output at -1 through the previous frame's N, which reads the one before it
    const NodeRef older = b.add("t.temporal", {Value::f32(2)},
                                {{Input::of(fill_at(b, -1))}, {Input::frame(-1, "N", std::nullopt)}, {Input::absent()}}, "N", -1);
    const NodeRef n = b.add("t.temporal", {Value::f32(1)},
                            {{Input::of(fill(b))}, {Input::frame(-1, "N", older)}, {Input::absent()}}, "N");
    expect(b, n, {"T10"});
  }
  {
    GraphBuilder b(snap());  // N reads M at -1, M reads P, P reads N at -1
    const NodeRef p = b.add("t.temporal", {Value::f32(1)},
                            {{Input::of(fill(b))}, {Input::frame(-1, "N", std::nullopt)}, {Input::absent()}}, "P");
    b.add("t.blur", {Value::f32(1)}, {{Input::of(p)}}, "M");  // M reads P
    const NodeRef n = b.add("t.temporal", {Value::f32(1)},
                            {{Input::of(fill(b))}, {Input::frame(-1, "M", std::nullopt)}, {Input::absent()}}, "N");
    expect(b, n, {"T10"});
  }
  {
    GraphBuilder b(snap());  // reading another place's earlier product, through that frame's node, is no cycle
    const NodeRef earlier = b.add("t.blur", {Value::f32(2)}, {{Input::of(fill_at(b, -1))}}, "M", -1);
    const NodeRef m = b.add("t.blur", {Value::f32(1)}, {{Input::of(fill(b))}}, "M");
    expect(b, b.add("t.temporal", {Value::f32(1)}, {{Input::of(m)}, {Input::frame(-1, "M", earlier)}, {Input::absent()}}, "N"),
           {});
  }
}

TEST_F(Types, AnotherFramesNodeIsWiredAtItsPlaceAndFrame) {
  const auto blur_at = [&](GraphBuilder& b, std::int32_t frame, std::string place) {
    return b.add("t.blur", {Value::f32(float(2 - frame))}, {{Input::of(b.add("t.fill", {Value::u32(1)}, {}, {}, frame))}},
                 std::move(place), frame);
  };
  const auto reading = [&](GraphBuilder& b, NodeRef prev) {
    return b.add("t.temporal", {Value::f32(1)}, {{Input::of(fill(b))}, {Input::frame(-1, "M", prev)}, {Input::absent()}}, "N");
  };
  {
    GraphBuilder b(snap());  // at its place, at frame -1
    expect(b, reading(b, blur_at(b, -1, "M")), {});
  }
  {
    GraphBuilder b(snap());  // another place
    expect(b, reading(b, blur_at(b, -1, "Q")), {"wiring"});
  }
  {
    GraphBuilder b(snap());  // another frame
    expect(b, reading(b, blur_at(b, -2, "M")), {"wiring"});
  }
  {
    GraphBuilder b(snap());  // a node of frame -1 read as a node of this frame
    const NodeRef old = blur_at(b, -1, "M");
    expect(b, b.add("t.blur", {Value::f32(1)}, {{Input::of(old)}}), {"wiring"});
  }
  {
    GraphBuilder b(snap());  // one place twice in one frame is refused; in two frames it is two nodes
    blur_at(b, -1, "M");
    expect(b, reading(b, blur_at(b, -1, "M")), {"wiring"});
  }
  {
    GraphBuilder b(snap());  // the picture is the host's
    expect(b, blur_at(b, -1, "M"), {"wiring"});
  }
}

TEST_F(Types, T11ANodeWithReachDeclaresAnEntityRule) {
  GraphBuilder b(snap());
  expect(b, b.add("t.smear", {Value::u32(4)}, {{Input::of(fill(b))}}), {"T11"});
  GraphBuilder pointwise(snap());  // a reach of zero needs no rule
  expect(pointwise, pointwise.add("t.smear", {Value::u32(0)}, {{Input::of(fill(pointwise))}}), {});
}

TEST_F(Types, T12AParameterIsFiniteAndAnEnumHoldsAListedValue) {
  for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    GraphBuilder b(snap());
    expect(b, b.add("t.blur", {Value::f32(bad)}, {{Input::of(fill(b))}}), {"T12"});
  }
  GraphBuilder b(snap());
  const NodeRef pic = fill(b);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(b.add("t.mode", {Value::enumeration(9)}, {{Input::of(pic)}}))}}));
  expect(b, pic, {"T12"});
  GraphBuilder c(snap());  // a bool is 0 or 1: anything else would hash as one value and mean another
  Value two = Value::boolean(true);
  two.u = 256;
  expect(c, c.add("t.switch", {two}, {{Input::of(fill(c))}}), {"T12"});
  GraphBuilder d(snap());
  expect(d, d.add("t.switch", {Value::boolean(true)}, {{Input::of(fill(d))}}), {});
}

TEST_F(Types, RootsHangOffThePicture) {
  {
    GraphBuilder b(snap());  // the encode reads a node after the declared picture: its bytes would be outside the key
    const NodeRef pic = fill(b);
    const NodeRef after = b.add("t.blur", {Value::f32(1)}, {{Input::of(pic)}});
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(after)}}));
    expect(b, pic, {"roots"});
    ASSERT_EQ(last.errors.size(), 1u);
    EXPECT_NE(last.errors[0].to_string().find("roots: node 2 (t.encode): an output root on a node that reads node 1 "
                                              "(t.blur), not the picture (node 0)"),
              std::string::npos)
        << last.errors[0].to_string();
  }
  {
    GraphBuilder b(snap());  // a cache write on a node that is no output kind
    const NodeRef pic = fill(b);
    b.root(RootKind::CacheWrite, b.add("t.blur", {Value::f32(1)}, {{Input::of(pic)}}));
    expect(b, pic, {"roots"});
    ASSERT_EQ(last.errors.size(), 1u);
    EXPECT_NE(last.errors[0].to_string().find("a cache write on a node that is no output kind"), std::string::npos)
        << last.errors[0].to_string();
  }
  {
    GraphBuilder b(snap());  // a cache write on the picture itself: the cache stores the rgba8 output, not the picture
    const NodeRef pic = fill(b);
    b.root(RootKind::CacheWrite, pic);
    expect(b, pic, {"roots"});
    ASSERT_EQ(last.errors.size(), 1u);
    EXPECT_NE(last.errors[0].to_string().find("roots: node 0 (t.fill): a cache write on a node that is no output kind"),
              std::string::npos)
        << last.errors[0].to_string();
  }
  {
    GraphBuilder b(snap());  // a cache write on an output kind that does not declare the cache's layout
    const NodeRef pic = fill(b);
    b.root(RootKind::CacheWrite, b.add("engine.out.nv12", {}, {{Input::of(pic)}}));
    expect(b, pic, {"roots"});
    ASSERT_EQ(last.errors.size(), 1u);
    EXPECT_NE(last.errors[0].to_string().find(
                  "(engine.out.nv12): a cache write on an output kind that does not declare the frame cache's layout"),
              std::string::npos)
        << last.errors[0].to_string();
  }
  {
    GraphBuilder b(snap());  // a cache write on the rgba8 output of a node after the picture
    const NodeRef pic = fill(b);
    const NodeRef after = b.add("t.blur", {Value::f32(1)}, {{Input::of(pic)}});
    b.root(RootKind::CacheWrite, b.add("engine.out.rgba8", {}, {{Input::of(after)}}));
    expect(b, pic, {"roots"});
    ASSERT_EQ(last.errors.size(), 1u);
    EXPECT_NE(last.errors[0].to_string().find("a cache write on a node that reads node 1 (t.blur), not the picture"),
              std::string::npos)
        << last.errors[0].to_string();
  }
  for (bool present : {true, false}) {
    GraphBuilder b(snap());  // an output kind that also reads another frame's product (or the empty slot for one)
    const NodeRef pic = b.add("t.blur", {Value::f32(1)}, {{Input::of(fill(b))}}, "P");
    std::optional<NodeRef> prev;
    if (present) prev = b.add("t.blur", {Value::f32(2)}, {{Input::of(b.add("t.fill", {Value::u32(1)}, {}, {}, -1))}}, "P", -1);
    b.root(RootKind::Output, b.add("t.out.prev", {}, {{Input::of(pic)}, {Input::frame(-1, "P", prev)}}));
    expect(b, pic, {"roots"});
    ASSERT_EQ(last.errors.size(), 1u) << present;
    EXPECT_NE(last.errors[0].to_string().find("(t.out.prev): an output root on a node that reads another frame's product "
                                              "(at -1), not the picture alone"),
              std::string::npos)
        << last.errors[0].to_string();
  }
  {
    GraphBuilder b(snap());  // the cache write and a frames output on the rgba8 node of the picture: one node, accepted
    const NodeRef pic = fill(b);
    b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(pic)}}));
    b.root(RootKind::CacheWrite, b.add("engine.out.rgba8", {}, {{Input::of(pic)}}));
    expect(b, pic, {});
    ASSERT_TRUE(last.graph);
    EXPECT_EQ(last.graph->nodes().size(), 2u);
  }
  {
    GraphBuilder b(snap());  // a picture that is no picture
    expect(b, view3d(b), {"roots"});
  }
  {
    GraphBuilder b(snap());  // an ids root on a node with no ids port
    const NodeRef pic = fill(b);
    b.root(RootKind::Ids, pic);
    expect(b, pic, {"roots"});
  }
  {
    GraphBuilder b(snap());  // the encode reads a second copy of the picture: merged, it is the picture
    const NodeRef pic = b.add("t.blur", {Value::f32(1)}, {{Input::of(fill(b))}});
    const NodeRef copy = b.add("t.blur", {Value::f32(1)}, {{Input::of(fill(b))}});
    const NodeRef enc = b.add("t.encode", {}, {{Input::of(copy)}});
    b.root(RootKind::Output, enc);
    b.root(RootKind::CacheWrite, enc);
    expect(b, pic, {});
    ASSERT_TRUE(last.graph);
    EXPECT_EQ(last.graph->nodes().size(), 3u);
  }
  {
    GraphBuilder b(snap());  // an ids root may hang on any node with an ids port
    const NodeRef o = overlay2d(b);
    const NodeRef comp = b.add("engine.composite",
                               {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(std::array<float, 2>{16, 9}), Value::u32(0)},
                               {{Input::absent()}, {Input::of(o)}});
    b.root(RootKind::Ids, o);
    b.root(RootKind::CacheWrite, b.add("engine.out.rgba8", {}, {{Input::of(comp)}}));
    expect(b, comp, {});
  }
}

TEST_F(Types, AGraphThatIsNotWellFormedIsRefusedAsWiring) {
  GraphBuilder b(snap());
  expect(b, b.add("t.nothing", {}), {"wiring"});
  GraphBuilder c(snap());
  expect(c, c.add("t.blur", {Value::u32(1)}, {{Input::of(fill(c))}}), {"wiring"});  // a parameter of another type
  GraphBuilder d(snap());
  expect(d, d.add("t.blur", {Value::f32(1)}, {{Input::absent()}}), {"wiring"});  // a required port absent
}

TEST_F(Types, ATestKindAtEachOfStages1And6And7IsAccepted) {
  GraphBuilder b(snap());
  const NodeRef field = b.add("t.field", {Value::u32(5)});                                       // stage 1
  const NodeRef graded = b.add("t.grade", {Value::f32(1.5f)}, {{Input::of(fill(b))}, {Input::of(field)}});  // stage 6
  const NodeRef blurred = b.add("t.blur", {Value::f32(2)}, {{Input::of(graded)}});              // stage 6
  const NodeRef enc = b.add("t.encode", {}, {{Input::of(blurred)}});                              // stage 7
  b.root(RootKind::Output, enc);
  b.root(RootKind::CacheWrite, enc);
  expect(b, blurred, {});
  ASSERT_TRUE(last.graph);
  EXPECT_EQ(last.graph->nodes().size(), 5u);
  EXPECT_EQ(last.graph->picture().kind->id, "t.blur");
  EXPECT_EQ(last.graph->picture().reach, 6u);
}

TEST_F(Types, TodaysKindsTypeCheckAroundATestKindAtStage6) {
  GraphBuilder b(snap());
  const NodeRef v = view3d(b), o = overlay2d(b);
  const NodeRef comp = b.add("engine.composite",
                             {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(std::array<float, 2>{16, 9}), Value::u32(0)},
                             {{Input::of(v), Input::absent()}, {Input::of(o), Input::of(o)}});
  const NodeRef blur = b.add("t.blur", {Value::f32(1)}, {{Input::of(comp)}});
  b.root(RootKind::Output, b.add("engine.out.nv12", {}, {{Input::of(blur)}}));
  b.root(RootKind::Ids, comp);
  expect(b, blur, {});
}

TEST(Kinds, ADeclarationThatIsNotWellFormedIsNotRegistered) {
  Registry r;
  register_test_kinds(r);
  std::string error;
  NodeKind k;
  k.id = "t.blur";
  k.output = fixed(display());
  EXPECT_FALSE(r.add_kind(k, &error)) << "a taken id";
  k.id = "t.bad";
  k.inputs = {port("in", display())};
  k.inputs[0].list = true;
  k.identity = NodeKind::Identity{[](std::span<const Value>) { return true; }, 0};
  EXPECT_FALSE(r.add_kind(k, &error)) << "an identity reading a list";
  EXPECT_NE(error.find("identity"), std::string::npos) << error;
  k.inputs[0].list = false, k.inputs[0].other_contexts = true;
  EXPECT_FALSE(r.add_kind(k, &error)) << "an identity reading a whole picture";
  EXPECT_NE(error.find("identity"), std::string::npos) << error;
  k.identity.reset();
  EXPECT_TRUE(well_formed(k, &error)) << error;
  k.inputs[0].ids_reads = IdsRead::First;
  EXPECT_FALSE(r.add_kind(k, &error)) << "whole pictures, and which elements' ids";
  k.inputs[0].ids_reads = IdsRead::All, k.inputs[0].other_frames = true;
  EXPECT_FALSE(r.add_kind(k, &error)) << "whole pictures, and other frames";
  k.inputs[0].other_contexts = k.inputs[0].other_frames = false, k.inputs[0].list = true;
  k.scene_form = SceneForm::Radiance;
  EXPECT_FALSE(r.add_kind(k, &error)) << "a scene form outside stage 3";
}

// What a shader reads as a texture: another's texels, at the node's own raster, and a table that is a texture of its own extent.
TEST(Kinds, APortThatTakesTablesTakesThemBesideTextures) {
  Registry r;
  register_test_kinds(r);
  std::string error;
  NodeKind table, texels, reads;
  table.id = "t.map", table.stage = texels.stage = reads.stage = Stage::Data;
  table.conversion = Conversion::RenderToTexture;
  table.inputs = {port("picture", display())};
  table.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  texels.id = "t.texels";
  texels.output = reads.output = fixed(ProductType{Domain::Data, Structure::PerPixel, Coverage::None, {}});
  PortDecl textures;
  textures.name = "textures", textures.list = true;
  reads.id = "t.reads", reads.inputs = {textures};
  ASSERT_TRUE(r.add_kind(table, &error)) << error;
  ASSERT_TRUE(r.add_kind(texels, &error)) << error;
  ASSERT_TRUE(r.add_kind(reads, &error)) << error;
  reads.id = "t.reads_both", reads.inputs[0].tables = true;
  ASSERT_TRUE(r.add_kind(reads, &error)) << error;
  const auto snapshot = r.snapshot();
  for (const bool both : {false, true}) {
    GraphBuilder b(*snapshot);
    const NodeRef picture = b.add("t.fill", {Value::u32(1)});
    const Input map = Input::of(b.add("t.map", {}, {{Input::of(picture)}}));
    b.add(both ? "t.reads_both" : "t.reads", {}, {{Input::of(b.add("t.texels", {})), map}});
    b.picture(picture);
    EXPECT_EQ(b.build().rules(), both ? std::vector<std::string>{} : std::vector<std::string>{"T1"});
  }
  reads.id = "t.bad_tables", reads.inputs[0].domain = Domain::DisplayLinear;
  EXPECT_FALSE(r.add_kind(reads, &error)) << "tables on a port of pictures";
}

// Which elements' ids a port reads (PortDecl::ids_reads): a closed set of forms over the element's index, reading no
// parameter, so there is nothing to call before T12 and nothing to probe.
TEST(Kinds, EachIdsFormReadsItsElementsAndASinglePortsOne) {
  PortDecl single = port("in", display());
  PortDecl list = single;
  list.list = true;
  for (IdsRead form : {IdsRead::All, IdsRead::First}) {
    single.ids_reads = list.ids_reads = form;
    // A single port has one element, whose ids both forms read (absent or present alike: the index decides).
    EXPECT_TRUE(reads_ids(single, 0));
    // Of a list: element 0 under both; a later element under All alone. An empty list has no element to read.
    EXPECT_TRUE(reads_ids(list, 0));
    for (std::uint32_t e : {1u, 2u, 7u, 16u, 17u}) EXPECT_EQ(reads_ids(list, e), form == IdsRead::All) << e;
  }
  EXPECT_EQ(PortDecl{}.ids_reads, IdsRead::All) << "every element unless declared otherwise";
}

TEST(Kinds, AnIdsDeclarationOnAPortThatReadsOtherFramesIsRefused) {
  NodeKind k;
  k.id = "t.pick";
  k.stage = Stage::Frame;
  k.inputs = {port("in", display())};
  k.inputs[0].list = k.inputs[0].optional = k.inputs[0].other_frames = true;
  k.output = as_port(0);
  k.ids = true;
  std::string error;
  EXPECT_TRUE(well_formed(k, &error)) << error;
  k.inputs[0].ids_reads = IdsRead::First;
  EXPECT_FALSE(well_formed(k, &error));
  EXPECT_NE(error.find("port 'in' reads other frames and declares which elements' ids it reads; ids are frame-local"),
            std::string::npos)
      << error;
}

}  // namespace
}  // namespace palladion::graph::test
