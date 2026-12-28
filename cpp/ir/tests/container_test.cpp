// The C++ half of G2's round trip: a package with awkward values goes through the
// wire form, the build and a reload bit for bit; plus the container's refusals.
#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <thread>
#include <tuple>

#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/reflect.h"
#include "test_support.h"

namespace palladion::ir {
namespace {

namespace S = palladion::schema;
using test::bits;
using test::bits_of;

constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();

const std::vector<std::uint64_t> kAwkward = {
    0x8000000000000000ull,  // -0.0
    0x7ff8000000000123ull,  // quiet NaN with a payload
    0xfff0000000000001ull,  // signalling NaN, sign set
    0x0000000000000001ull,  // smallest denormal
    0x800fffffffffffffull,  // largest negative denormal
    0x7ff0000000000000ull,  // +inf
    0x7fefffffffffffffull,  // max double
};

std::vector<std::uint8_t> bytes_of(std::string_view s) { return {s.begin(), s.end()}; }

/// A scene exercising the value paths: properties, expression constants, Flicks
/// extremes, strings, three resources of which two are equal.
std::unique_ptr<S::ScenePackageT> awkward_package() {
  auto pkg = test::minimal_package();
  pkg->frame_rate = std::make_unique<S::Rational>(24000, 1001);
  auto& comp = *pkg->composition;
  comp.background = std::make_unique<S::Vec3>(bits(kAwkward[0]), 0.5, 1.0);
  comp.frame_size = std::make_unique<S::Vec2>(8.0 * 16 / 9, 8.0);

  comp.nodes.push_back(test::node(-1, "Scene"));
  for (std::uint32_t r = 0; r < 3; ++r) {
    auto n = test::node(0, "Path", "", 20 + r);
    S::Path2DT path;
    S::PathResourceT src;
    src.data = std::make_unique<S::ResourceRef>(r);
    path.source.Set(std::move(src));
    path.fill_rule = S::FillRule::EvenOdd;
    n->kind.Set(std::move(path));
    // The awkward values split over two properties of their component counts:
    // rotation (id 1) takes the last four, fill colour (id 7) the first three.
    for (auto [id, first, count] : {std::tuple{S::PropertyId::Rotation, 3, 4}, {S::PropertyId::FillColor, 0, 3}}) {
      S::PropertyT p;
      p.id = id;
      S::ConstantT c;
      for (int i = first; i < first + count; ++i) c.values.push_back(bits(kAwkward[std::size_t(i)]));
      p.value.Set(std::move(c));
      n->properties.push_back(std::make_unique<S::PropertyT>(std::move(p)));
    }
    comp.nodes.push_back(std::move(n));
  }
  auto text = test::node(0, "MathTex", "eq");
  S::EquationT eq;
  eq.source = "e^{i\\pi} + 1 = 0 \xcf\x80";
  text->kind.Set(std::move(eq));
  comp.nodes.push_back(std::move(text));

  comp.expr = std::make_unique<S::ExprGraphT>();
  for (std::uint64_t b : kAwkward) {
    auto e = std::make_unique<S::ExprNodeT>();
    e->op = S::ExprOp::Const;
    e->value = bits(b);
    comp.expr->nodes.push_back(std::move(e));
  }

  comp.timing = std::make_unique<S::TimingT>();
  auto iv = std::make_unique<S::IntervalT>();
  iv->min = kMin;
  iv->preferred = 0;  // the timing solve refuses a negative preference
  iv->max = kMax;
  iv->weight = 0x1p-16;  // the finest weight the timing contract accepts
  comp.timing->intervals.push_back(std::move(iv));
  auto cue = std::make_unique<S::CueT>();
  cue->name = "riemann";
  cue->time = kMin + 1;
  comp.cues.push_back(std::move(cue));
  return pkg;
}

/// A well-formed PathData (the build checks every geometry resource's payload):
/// a segment from the origin to (x, 0).
std::vector<std::uint8_t> segment(double x) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  const std::vector<std::uint8_t> verbs = {std::uint8_t(S::PathVerb::MoveTo), std::uint8_t(S::PathVerb::LineTo)};
  const std::vector<double> points = {0, 0, x, 0};
  fbb.Finish(S::CreatePathDataDirect(fbb, &verbs, &points));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

const std::vector<std::vector<std::uint8_t>> kResources = {segment(2), segment(1), segment(2)};

BuiltPackage build_ok(const std::vector<std::uint8_t>& w) {
  Diagnostics d;
  auto built = build_package(w, d);
  EXPECT_FALSE(d.has_errors());
  for (const auto& x : d.items()) ADD_FAILURE() << x.to_json();
  return built ? *built : BuiltPackage{};
}

TEST(Container, RoundTripIsBitExact) {
  const auto w = test::wire(*awkward_package(), kResources);
  const BuiltPackage built = build_ok(w);
  ASSERT_FALSE(built.file.empty());

  Diagnostics d;
  auto c = parse_container(built.file, Verify::Full, d);
  ASSERT_TRUE(c) << (d.items().empty() ? "" : d.items()[0].to_json());
  EXPECT_TRUE(c->built());
  EXPECT_EQ(c->package_hash, built.package_hash);
  const S::ScenePackage& pkg = *c->package();
  EXPECT_EQ(canonical_hash(pkg), built.ir_hash);
  EXPECT_EQ(pkg.frame_rate()->num(), 24000);
  EXPECT_EQ(pkg.frame_rate()->den(), 1001);

  const auto* comp = pkg.composition();
  EXPECT_EQ(bits_of(comp->background()->x()), kAwkward[0]);
  for (std::uint32_t n = 1; n <= 3; ++n) {
    std::vector<std::uint64_t> stored;
    for (std::uint32_t p : {1u, 0u})  // fill colour, then rotation
      for (double v : *comp->nodes()->Get(n)->properties()->Get(p)->value_as_Constant()->values())
        stored.push_back(bits_of(v));
    EXPECT_EQ(stored, kAwkward);
  }
  for (std::size_t i = 0; i < kAwkward.size(); ++i)
    EXPECT_EQ(bits_of(comp->expr()->nodes()->Get(std::uint32_t(i))->value()), kAwkward[i]);
  const auto* iv = comp->timing()->intervals()->Get(0);
  EXPECT_EQ(iv->min(), kMin);
  EXPECT_EQ(iv->max(), kMax);
  EXPECT_EQ(iv->preferred(), 0);
  EXPECT_EQ(iv->weight(), 0x1p-16);
  EXPECT_EQ(comp->cues()->Get(0)->time(), kMin + 1);
  EXPECT_EQ(comp->nodes()->Get(4)->kind_as_Equation()->source()->str(), "e^{i\\pi} + 1 = 0 \xcf\x80");

  // Resources: hashed, sorted, the two equal ones merged, references rewritten.
  ASSERT_EQ(c->resources.size(), 2u);
  EXPECT_LT(c->resources[0].hash, c->resources[1].hash);
  for (std::uint32_t n = 1; n <= 3; ++n) {
    const auto idx = comp->nodes()->Get(n)->kind_as_Path2D()->source_as_PathResource()->data()->index();
    auto bytes = c->resource(idx);
    EXPECT_EQ(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), kResources[n - 1]) << n;
  }

  // Ids are assigned; the build is deterministic.
  for (const auto* n : *comp->nodes()) EXPECT_NE(n->id(), 0u);
  EXPECT_EQ(build_ok(w).file, built.file);
}

TEST(Container, ReloadedPackageRebuildsToTheSameHash) {
  // A package's IR wrapped back into the wire form, with what the build writes
  // (baked results, the entity table) cleared, builds to the same IR hash; wrapped
  // back as it is, it is refused (FD4: the wire carries no baked results).
  const BuiltPackage built = build_ok(test::wire(*awkward_package(), kResources));
  Diagnostics d;
  auto c = parse_container(built.file, Verify::Full, d);
  ASSERT_TRUE(c);
  std::unique_ptr<S::ScenePackageT> again(c->package()->UnPack());
  std::vector<std::vector<std::uint8_t>> res;
  for (std::size_t i = 0; i < c->resources.size(); ++i) res.emplace_back(c->resource(i).begin(), c->resource(i).end());
  Diagnostics refused;
  EXPECT_FALSE(build_package(test::wire(*again, res), refused));
  EXPECT_TRUE(refused.contains("PACKAGE_INVALID"));
  again->baked.reset();
  again->entities.clear();
  EXPECT_EQ(build_ok(test::wire(*again, res)).ir_hash, built.ir_hash);
}

TEST(Container, FrameRateIsInThePackageHash) {
  auto a = awkward_package();
  auto b = awkward_package();
  b->frame_rate = std::make_unique<S::Rational>(30000, 1001);
  EXPECT_NE(build_ok(test::wire(*a, kResources)).package_hash, build_ok(test::wire(*b, kResources)).package_hash);
}

TEST(Container, NonSemanticEditsKeepTheHash) {
  auto a = awkward_package();
  auto b = awkward_package();
  b->composition->nodes[1]->provenance->line = 999;
  b->composition->nodes[1]->label = "renamed";
  b->build_info = std::make_unique<S::BuildInfoT>();
  b->build_info->sdk = "palladion 0.0.0";
  EXPECT_EQ(build_ok(test::wire(*a, kResources)).package_hash, build_ok(test::wire(*b, kResources)).package_hash);
}

TEST(Container, RefusesMalformedInput) {
  const auto w = test::wire(*awkward_package(), kResources);
  auto refused = [](std::span<const std::uint8_t> bytes, Verify v = Verify::Structure) {
    Diagnostics d;
    const bool ok = parse_container(bytes, v, d).has_value();
    return !ok && d.contains("PACKAGE_INVALID");
  };
  EXPECT_TRUE(refused(std::span(w).first(w.size() - 1)));  // truncated
  auto bad_magic = w;
  bad_magic[0] = 'X';
  EXPECT_TRUE(refused(bad_magic));
  auto bad_ir = w;
  std::uint64_t ir_offset;
  std::memcpy(&ir_offset, w.data() + 16, 8);
  bad_ir[ir_offset] ^= 0xff;  // the root offset
  EXPECT_TRUE(refused(bad_ir));

  // A built package whose resource bytes changed passes the structural check only.
  auto built = build_ok(w).file;
  Diagnostics d;
  auto c = parse_container(built, Verify::Full, d);
  ASSERT_TRUE(c);
  const std::uint64_t off = c->resources[0].offset;
  built[off] ^= 1;
  EXPECT_FALSE(refused(built, Verify::Structure));
  EXPECT_TRUE(refused(built, Verify::Full));
}

// FlatBuffers verifies a union whose tag names a member and whose value is absent;
// the build's object API, and every reader after it, would dereference it.
TEST(Container, RefusesAUnionTagWithoutItsValue) {
  auto set_tag = [](const void* table, flatbuffers::voffset_t field, std::uint8_t tag) {
    auto* t = reinterpret_cast<flatbuffers::Table*>(const_cast<void*>(table));
    return t->SetField<std::uint8_t>(field, tag, 0);
  };
  // The wire: a clip whose content is NONE (stored, as every builder stores it),
  // then tagged Tween in place.
  auto pkg = test::minimal_package();
  pkg->composition->nodes.push_back(test::node(-1, "Scene"));
  auto track = std::make_unique<S::TrackT>();
  track->property = S::PropertyId::Opacity;
  track->clips.push_back(std::make_unique<S::ClipT>());
  pkg->composition->tracks.push_back(std::move(track));
  auto w = test::wire(*pkg, {});
  {
    Diagnostics d;
    const auto c = parse_container(w, Verify::Structure, d);
    ASSERT_TRUE(c) << d.items().front().message;
    ASSERT_TRUE(set_tag(c->package()->composition()->tracks()->Get(0)->clips()->Get(0), S::Clip::VT_CONTENT_TYPE,
                        std::uint8_t(S::ClipContent::Tween)));
  }
  Diagnostics d;
  EXPECT_FALSE(parse_container(w, Verify::Structure, d));
  ASSERT_TRUE(d.contains("PACKAGE_INVALID"));
  EXPECT_NE(d.items().front().message.find("composition.tracks[0].clips[0].content"), std::string::npos)
      << d.items().front().message;
  Diagnostics db;
  EXPECT_FALSE(build_package(w, db));
  EXPECT_TRUE(db.contains("PACKAGE_INVALID"));

  // A built package: a node whose kind is NONE, tagged Path2D in place.
  auto built_pkg = test::minimal_package();
  built_pkg->composition->nodes.push_back(test::node(-1, "Scene"));
  built_pkg->composition->nodes[0]->kind.Reset();
  auto file = build_ok(test::wire(*built_pkg, {})).file;
  {
    Diagnostics d0;
    const auto c = parse_container(file, Verify::Structure, d0);
    ASSERT_TRUE(c);
    ASSERT_TRUE(set_tag(c->package()->composition()->nodes()->Get(0), S::Node::VT_KIND_TYPE,
                        std::uint8_t(S::NodeKind::Path2D)));
  }
  Diagnostics dp;
  EXPECT_FALSE(parse_container(file, Verify::Structure, dp));
  EXPECT_TRUE(dp.contains("PACKAGE_INVALID"));
}

/// The message of a wire's refusal at parse_container, or empty when it loads.
std::string refusal(const std::vector<std::uint8_t>& w) {
  Diagnostics d;
  if (parse_container(w, Verify::Structure, d)) return {};
  EXPECT_TRUE(d.contains("PACKAGE_INVALID"));
  return d.items().empty() ? std::string("?") : d.items().front().message;
}

TEST(Container, RefusesAnEnumValueNoMemberDeclares) {
  // A table's field: a track's property.
  {
    auto pkg = test::minimal_package();
    pkg->composition->nodes.push_back(test::node(-1, "Scene"));
    auto track = std::make_unique<S::TrackT>();
    track->property = S::PropertyId(999);
    pkg->composition->tracks.push_back(std::move(track));
    const auto w = test::wire(*pkg, {});
    EXPECT_NE(refusal(w).find("composition.tracks[0].property: 999, not a member of PropertyId"), std::string::npos)
        << refusal(w);
    Diagnostics db;
    EXPECT_FALSE(build_package(w, db));  // the build reads the wire through the same check
    EXPECT_TRUE(db.contains("PACKAGE_INVALID"));
  }
  // A struct's field: a constraint's anchor.
  {
    auto pkg = test::minimal_package();
    pkg->composition->nodes.push_back(test::node(-1, "Scene"));
    auto c = std::make_unique<S::ConstraintT>();
    c->a = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind(9), 0);
    c->b = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::SceneStart, 0);
    pkg->composition->timing = std::make_unique<S::TimingT>();
    pkg->composition->timing->constraints.push_back(std::move(c));
    EXPECT_NE(refusal(test::wire(*pkg, {})).find("composition.timing.constraints[0].a.kind: 9, not a member of TimeAnchorKind"),
              std::string::npos)
        << refusal(test::wire(*pkg, {}));
  }
  // A field of a union's member: a StepClip's sample_mode past Hold (the redraw floor's SampleMode, whose
  // values are only appended).
  {
    auto pkg = test::minimal_package();
    pkg->composition->nodes.push_back(test::node(-1, "Scene"));
    auto track = std::make_unique<S::TrackT>();
    track->property = S::PropertyId::Opacity;
    auto clip = std::make_unique<S::ClipT>();
    S::StepClipT step;
    step.sample_mode = S::SampleMode(2);
    clip->content.Set(std::move(step));
    track->clips.push_back(std::move(clip));
    pkg->composition->tracks.push_back(std::move(track));
    const auto w = test::wire(*pkg, {});
    EXPECT_NE(refusal(w).find("composition.tracks[0].clips[0].content.sample_mode: 2, not a member of SampleMode"),
              std::string::npos)
        << refusal(w);
  }
  // A union's tag naming no member, its value present: a clip tagged 200 in place.
  {
    auto pkg = test::minimal_package();
    pkg->composition->nodes.push_back(test::node(-1, "Scene"));
    auto track = std::make_unique<S::TrackT>();
    track->property = S::PropertyId::Opacity;
    auto clip = std::make_unique<S::ClipT>();
    clip->content.Set(S::TweenT());
    track->clips.push_back(std::move(clip));
    pkg->composition->tracks.push_back(std::move(track));
    auto w = test::wire(*pkg, {});
    {
      Diagnostics d;
      const auto c = parse_container(w, Verify::Structure, d);
      ASSERT_TRUE(c) << d.items().front().message;  // loads until the tag is broken
      auto* t = reinterpret_cast<flatbuffers::Table*>(
          const_cast<S::Clip*>(c->package()->composition()->tracks()->Get(0)->clips()->Get(0)));
      ASSERT_TRUE(t->SetField<std::uint8_t>(S::Clip::VT_CONTENT_TYPE, 200, 0));
    }
    EXPECT_NE(refusal(w).find("composition.tracks[0].clips[0].content: 200, not a member of ClipContent"),
              std::string::npos)
        << refusal(w);
  }
  // The same tag with no value is named for its tag, not as a member without a value.
  {
    auto pkg = test::minimal_package();
    pkg->composition->nodes.push_back(test::node(-1, "Scene"));
    auto track = std::make_unique<S::TrackT>();
    track->property = S::PropertyId::Opacity;
    track->clips.push_back(std::make_unique<S::ClipT>());
    pkg->composition->tracks.push_back(std::move(track));
    auto w = test::wire(*pkg, {});
    {
      Diagnostics d;
      const auto c = parse_container(w, Verify::Structure, d);
      ASSERT_TRUE(c);
      auto* t = reinterpret_cast<flatbuffers::Table*>(
          const_cast<S::Clip*>(c->package()->composition()->tracks()->Get(0)->clips()->Get(0)));
      ASSERT_TRUE(t->SetField<std::uint8_t>(S::Clip::VT_CONTENT_TYPE, 200, 0));
    }
    EXPECT_NE(refusal(w).find("composition.tracks[0].clips[0].content: 200, not a member of ClipContent"),
              std::string::npos)
        << refusal(w);
  }
  // A built package is read by the same check at load: a track's property set in place.
  {
    auto pkg = test::minimal_package();
    pkg->composition->nodes.push_back(test::node(-1, "Scene"));
    auto track = std::make_unique<S::TrackT>();
    track->property = S::PropertyId::Opacity;
    pkg->composition->tracks.push_back(std::move(track));
    auto file = build_ok(test::wire(*pkg, {})).file;
    EXPECT_EQ(refusal(file), "");
    {
      Diagnostics d;
      const auto c = parse_container(file, Verify::Structure, d);
      ASSERT_TRUE(c);
      auto* t = reinterpret_cast<flatbuffers::Table*>(const_cast<S::Track*>(c->package()->composition()->tracks()->Get(0)));
      ASSERT_TRUE(t->SetField<std::uint16_t>(S::Track::VT_PROPERTY, 999, 0));
    }
    EXPECT_NE(refusal(file).find("composition.tracks[0].property: 999"), std::string::npos) << refusal(file);
  }
}

// The walk reports the first fault in its order: a table's fields as the reflection schema lists them
// (flatc sorts them by name), depth first, a vector's elements by index.
TEST(Container, AWalkReportsTheFirstFaultInItsOrder) {
  // Three nodes; a constraint; a track whose one clip is a Tween. Every fault is set in place, after a load.
  auto pkg = test::minimal_package();
  for (int i = 0; i < 3; ++i) pkg->composition->nodes.push_back(test::node(i == 0 ? -1 : 0, "Group"));
  pkg->composition->timing = std::make_unique<S::TimingT>();
  auto c = std::make_unique<S::ConstraintT>();
  c->a = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::SceneStart, 0);
  c->b = std::make_unique<S::TimeAnchor>(S::TimeAnchorKind::SceneStart, 0);
  pkg->composition->timing->constraints.push_back(std::move(c));
  auto track = std::make_unique<S::TrackT>();
  track->property = S::PropertyId::Opacity;
  auto clip = std::make_unique<S::ClipT>();
  clip->content.Set(S::TweenT());
  track->clips.push_back(std::move(clip));
  pkg->composition->tracks.push_back(std::move(track));

  enum Fault { kAnchorKind, kClipUnderNone, kNode1UnderNone, kNode2UnderNone, kTrackProperty };
  auto refusal_with = [&](std::initializer_list<Fault> faults) {
    auto w = test::wire(*pkg, {});
    {
      Diagnostics d;
      const auto loaded = parse_container(w, Verify::Structure, d);
      if (!loaded) return "refused before any fault: " + (d.items().empty() ? "" : d.items().front().message);
      const S::Composition& comp = *loaded->package()->composition();
      auto table = [](const void* t) { return reinterpret_cast<flatbuffers::Table*>(const_cast<void*>(t)); };
      for (Fault f : faults) {
        bool set = true;
        switch (f) {
          case kAnchorKind:  // a struct's ubyte enum, its first field
            *reinterpret_cast<std::uint8_t*>(
                const_cast<S::TimeAnchor*>(comp.timing()->constraints()->Get(0)->a())) = 9;
            break;
          case kClipUnderNone:
            set = table(comp.tracks()->Get(0)->clips()->Get(0))->SetField<std::uint8_t>(S::Clip::VT_CONTENT_TYPE, 0, 0);
            break;
          case kNode1UnderNone:
          case kNode2UnderNone:
            set = table(comp.nodes()->Get(f == kNode1UnderNone ? 1 : 2))
                      ->SetField<std::uint8_t>(S::Node::VT_KIND_TYPE, 0, 0);
            break;
          case kTrackProperty:
            set = table(comp.tracks()->Get(0))->SetField<std::uint16_t>(S::Track::VT_PROPERTY, 999, 0);
            break;
        }
        if (!set) return std::string("a fault's field is not stored");
      }
    }
    Diagnostics d;
    if (parse_container(w, Verify::Structure, d)) return std::string("loads");
    EXPECT_EQ(d.items().size(), 1u);
    return d.items().empty() ? std::string("no diagnostic") : d.items().front().message;
  };
  auto names = [](const std::string& message, const std::string& fault) {
    return message.find(fault) != std::string::npos;
  };
  const std::string anchor = "composition.timing.constraints[0].a.kind: 9, not a member of TimeAnchorKind";
  const std::string clip_none = "composition.tracks[0].clips[0].content: a union holds a value but its tag is NONE";
  const std::string node1_none = "composition.nodes[1].kind: a union holds a value but its tag is NONE";
  const std::string property = "composition.tracks[0].property: 999, not a member of PropertyId";

  // Each fault alone is refused, for itself.
  EXPECT_PRED2(names, refusal_with({kAnchorKind}), anchor);
  EXPECT_PRED2(names, refusal_with({kClipUnderNone}), clip_none);
  EXPECT_PRED2(names, refusal_with({kNode1UnderNone}), node1_none);
  EXPECT_PRED2(names, refusal_with({kTrackProperty}), property);
  // Timing, declared after tracks, precedes it by name; its deeper fault precedes the shallower one in tracks.
  EXPECT_PRED2(names, refusal_with({kClipUnderNone, kAnchorKind}), anchor);
  // A value under NONE is found in the same walk as an enum value, not in a pass after it.
  EXPECT_PRED2(names, refusal_with({kTrackProperty, kNode1UnderNone}), node1_none);
  // A vector's elements by index; in a track, clips, declared after property, precede it by name.
  EXPECT_PRED2(names, refusal_with({kNode2UnderNone, kNode1UnderNone}), node1_none);
  EXPECT_PRED2(names, refusal_with({kTrackProperty, kClipUnderNone}), clip_none);
}

TEST(Container, NoSchemaHasAVectorOfUnions) {
  // first_invalid_enum_or_union (reflect.cpp, and walk_plan.cpp) checks a vector of unions' tags as
  // enum values but does not follow its values or find a tag without one. A schema
  // diff that adds such a field extends that walk, and this test, in the same diff.
  for (const reflection::Object* o : *schema().objects())
    for (const reflection::Field* f : *o->fields())
      EXPECT_FALSE(f->type()->base_type() == reflection::Vector && f->type()->element() == reflection::Union)
          << o->name()->str() << "." << f->name()->str()
          << " is a vector of unions: extend first_invalid_enum_or_union to follow it";
}

TEST(Container, BuildRefusesBadReferencesVersionsAndPackages) {
  auto expect_refused = [](const std::vector<std::uint8_t>& w, const char* why) {
    Diagnostics d;
    EXPECT_FALSE(build_package(w, d)) << why;
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << why;
  };
  auto pkg = awkward_package();
  expect_refused(test::wire(*pkg, {bytes_of("only one")}), "a reference past the resource table");
  auto old = awkward_package();
  old->schema_version = kSchemaVersion + 1;
  expect_refused(test::wire(*old, kResources), "another schema version");
  auto orphan = awkward_package();
  orphan->composition->nodes[1]->parent = 3;
  expect_refused(test::wire(*orphan, kResources), "a parent after its child");
  expect_refused(build_ok(test::wire(*awkward_package(), kResources)).file, "a built package as input");
}

TEST(Container, ReaderRefusesAnotherSchemaVersion) {
  // A built package, hashes all correct, written under another schema version.
  const auto built = build_ok(test::wire(*awkward_package(), kResources));
  Diagnostics d;
  auto c = parse_container(built.file, Verify::Full, d);
  ASSERT_TRUE(c);
  std::vector<std::span<const std::uint8_t>> res;
  std::vector<Hash> hashes;
  for (std::size_t i = 0; i < c->resources.size(); ++i) {
    res.push_back(c->resource(i));
    hashes.push_back(c->resources[i].hash);
  }
  std::unique_ptr<S::ScenePackageT> pkg(c->package()->UnPack());
  // An older one too: what it leaves unsaid may mean something else by now.
  for (const std::uint32_t version : {kSchemaVersion - 1, kSchemaVersion + 1}) {
    pkg->schema_version = version;
    const auto ir = test::pack(*pkg);
    const auto file = serialize_container(ir, res, hashes, kFlagBuilt, package_hash(canonical_hash(*S::GetScenePackage(ir.data()))));
    for (Verify v : {Verify::Structure, Verify::Full}) {
      Diagnostics e;
      EXPECT_FALSE(parse_container(file, v, e));
      ASSERT_TRUE(e.contains("PACKAGE_INVALID"));
      EXPECT_NE(e.items()[0].message.find("schema version"), std::string::npos) << e.items()[0].message;
    }
  }
}

TEST(Container, BuildRefusesAPresentEmptyKey) {
  // The object API omits an empty string, so the wire is written by hand here.
  auto wire_with_key = [](const char* key) {
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    std::vector<flatbuffers::Offset<S::Node>> nodes;
    for (int i = 0; i < 2; ++i) {
      auto k = key ? fbb.CreateString(key) : flatbuffers::Offset<flatbuffers::String>();
      auto type = fbb.CreateString("Circle");
      auto group = S::CreateGroup(fbb);
      S::NodeBuilder n(fbb);
      n.add_parent(-1);
      n.add_key(k);
      n.add_type_name(type);
      n.add_kind_type(S::NodeKind::Group);
      n.add_kind(group.Union());
      nodes.push_back(n.Finish());
    }
    auto comp = S::CreateComposition(fbb, fbb.CreateVector(nodes));
    S::Rational fps(60, 1);
    S::ScenePackageBuilder p(fbb);
    p.add_schema_version(kSchemaVersion);
    p.add_frame_rate(&fps);
    p.add_composition(comp);
    fbb.Finish(p.Finish(), S::ScenePackageIdentifier());
    std::span<const std::uint8_t> ir(fbb.GetBufferPointer(), fbb.GetSize());
    return serialize_container(ir, {}, {}, 0, Hash{});
  };
  Diagnostics ok;
  EXPECT_TRUE(build_package(wire_with_key(nullptr), ok)) << "two unkeyed roots are fine";
  Diagnostics d;
  EXPECT_FALSE(build_package(wire_with_key(""), d));
  ASSERT_TRUE(d.contains("PACKAGE_INVALID"));
  EXPECT_NE(d.items()[0].message.find("empty key"), std::string::npos);
}

TEST(Container, DumpShowsExactBits) {
  const auto built = build_ok(test::wire(*awkward_package(), kResources));
  Diagnostics d;
  auto c = parse_container(built.file, Verify::Full, d);
  ASSERT_TRUE(c);
  const std::string json = dump_json(object_of<S::ScenePackage>(), reinterpret_cast<const flatbuffers::Table&>(*c->package()));
  EXPECT_NE(json.find("\"f64:7ff8000000000123\""), std::string::npos);
  EXPECT_NE(json.find("\"f64:8000000000000000\""), std::string::npos);
  EXPECT_NE(json.find("-9223372036854775808"), std::string::npos);
  EXPECT_NE(json.find("9223372036854775807"), std::string::npos);
  EXPECT_NE(json.find("{\"type\":\"PathResource\""), std::string::npos) << json.substr(0, 2000);
}

// What is read is what the file gives until it ends, whatever size it states.
TEST(ReadFile, GivesTheBytesOfAnyKindOfFile) {
  const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("pld-read-file-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  std::string error;
  for (const std::size_t size : {std::size_t(0), std::size_t(1), std::size_t(65536), std::size_t(3'000'001)}) {
    std::vector<std::uint8_t> bytes(size);
    for (std::size_t i = 0; i < size; ++i) bytes[i] = std::uint8_t(i * 31 + i / 251);
    ASSERT_TRUE(write_file_atomic(dir / "file", bytes, error)) << error;
    const auto read = read_file(dir / "file", error);
    ASSERT_TRUE(read) << error;
    EXPECT_TRUE(*read == bytes) << size;

    // A pipe states no size and gives its bytes in pieces.
    const std::string pipe = (dir / ("pipe-" + std::to_string(size))).string();
    ASSERT_EQ(::mkfifo(pipe.c_str(), 0600), 0);
    std::thread writer([&] {
      const int fd = ::open(pipe.c_str(), O_WRONLY);
      for (std::size_t at = 0; at < size;) {
        const ssize_t n = ::write(fd, bytes.data() + at, std::min<std::size_t>(size - at, 1000));
        if (n <= 0) break;
        at += std::size_t(n);
      }
      ::close(fd);
    });
    const auto piped = read_file(pipe, error);
    writer.join();
    ASSERT_TRUE(piped) << error;
    EXPECT_TRUE(*piped == bytes) << size;
  }
  // Linux's sysfs states 4096 for a file of a few bytes: as one that shrank before it was read.
  if (struct stat st; ::stat("/sys/devices/system/cpu/online", &st) == 0) {
    const auto read = read_file("/sys/devices/system/cpu/online", error);
    ASSERT_TRUE(read) << error;
    EXPECT_GT(read->size(), 0u);
    EXPECT_LT(read->size(), std::size_t(st.st_size));
    EXPECT_EQ(read->back(), '\n');
  }
  EXPECT_FALSE(read_file(dir / "missing", error));
  EXPECT_EQ(error, "cannot open " + (dir / "missing").string());
  EXPECT_FALSE(read_file(dir, error));
  EXPECT_EQ(error, "cannot read " + dir.string());
  std::filesystem::remove_all(dir);
}

TEST(MoveOver, PutsAFileWhereNoneOneOrALinkWasAndLeavesNothingBeside) {
  const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("pld-move-over-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir / "made" / "kept");
  std::ofstream(dir / "elsewhere") << "elsewhere";
  std::filesystem::create_symlink(dir / "elsewhere", dir / "link");
  const auto content = [](const std::filesystem::path& p) {
    return std::string(std::istreambuf_iterator<char>(std::ifstream(p).rdbuf()), {});
  };
  for (const char* to : {"file", "file", "link"}) {
    std::ofstream(dir / "new") << "new for " << to;
    ASSERT_TRUE(move_over(dir / "new", dir / to)) << to;
    EXPECT_EQ(content(dir / to), std::string("new for ") + to);
    EXPECT_FALSE(std::filesystem::is_symlink(dir / to)) << to;
    EXPECT_FALSE(std::filesystem::exists(dir / "new")) << to;
  }
  EXPECT_EQ(content(dir / "elsewhere"), "elsewhere");  // a link is replaced, not what it names
  std::ofstream(dir / "new") << "new";
  EXPECT_FALSE(move_over(dir / "new", dir / "made"));  // a directory is refused as rename refuses it, and stays
  EXPECT_TRUE(std::filesystem::is_directory(dir / "made" / "kept"));
  EXPECT_EQ(content(dir / "new"), "new");
  std::filesystem::remove_all(dir);
}

TEST(FileHolds, IsWhetherTheFileIsTheseBytes) {
  const std::filesystem::path path = std::filesystem::temp_directory_path() / ("pld-file-holds-" + std::to_string(::getpid()));
  std::string error;
  for (const std::size_t size : {std::size_t(1), std::size_t(1) << 18, std::size_t(700'001)}) {  // around what it reads at once
    std::vector<std::uint8_t> bytes(size);
    for (std::size_t i = 0; i < size; ++i) bytes[i] = std::uint8_t(i * 31 + i / 251);
    ASSERT_TRUE(write_file_atomic(path, bytes, error)) << error;
    EXPECT_TRUE(file_holds(path, bytes)) << size;
    for (const std::size_t at : {std::size_t(0), size / 2, size - 1}) {
      std::vector<std::uint8_t> other = bytes;
      other[at] ^= 1;
      EXPECT_FALSE(file_holds(path, other)) << size << " at " << at;
    }
    EXPECT_FALSE(file_holds(path, std::span(bytes).first(size - 1)));
    bytes.push_back(0);
    EXPECT_FALSE(file_holds(path, bytes));
  }
  std::filesystem::remove(path);
  EXPECT_FALSE(file_holds(path, {}));
  EXPECT_FALSE(file_holds(path.parent_path(), {}));  // a directory gives no bytes, and is no empty file
}

}  // namespace
}  // namespace palladion::ir
