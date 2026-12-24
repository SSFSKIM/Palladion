// The snapshot bridge (bridge.h): K4's closed-form fixtures and a snapshot holding every field
// go snapshot -> description -> snapshot with the same bytes.
#include <gtest/gtest.h>

#include <flatbuffers/flatbuffers.h>

#include "palladion/ir/snapshot.h"
#include "palladion/reference/closedform.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/testing/key_contract.h"

namespace palladion::scene {
namespace {

namespace S = palladion::schema;
namespace closedform = palladion::reference::closedform;

std::string messages(const ir::Diagnostics& d) {
  std::string out;
  for (const auto& item : d.items()) out += item.message + "\n";
  return out;
}

std::vector<std::uint8_t> pack(const S::FrameSnapshotT& s) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, &s));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

S::FrameSnapshotT unpacked(const std::vector<std::uint8_t>& bytes) {
  S::FrameSnapshotT s;
  flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data())->UnPackTo(&s);
  return s;
}

// The plan's D10 and M1: every fixture of pld_closedform_s3 (S3's) and pld_closedform_k6 (K6's),
// linked here from their OBJECT libraries as any renderer's runner links them.
TEST(SceneBridge, EveryClosedFormFixtureRoundTripsByteForByteAndValidates) {
  std::size_t s3 = 0, k6 = 0;
  for (const closedform::Fixture& f : closedform::fixtures()) {
    SCOPED_TRACE(f.name);
    const closedform::Built b = f.build();
    const auto* preset = flatbuffers::GetRoot<S::Preset>(b.preset.data());
    ASSERT_TRUE(preset && preset->settings());
    const std::uint32_t steps = preset->settings()->shutter_steps();
    ASSERT_TRUE(ir::validate_snapshot(b.snapshot, steps).items().empty()) << "the fixture's own snapshot";

    ir::Diagnostics refused;
    const auto d = describe_snapshot(b.snapshot, refused);
    ASSERT_TRUE(d) << messages(refused);
    EXPECT_TRUE(refused.items().empty());
    EXPECT_EQ(to_snapshot(*d), b.snapshot) << "the round trip changed the bytes";
    const ir::Diagnostics v = validate_description(*d, steps);
    EXPECT_TRUE(v.items().empty()) << messages(v);
    (f.name.starts_with("k6-") ? k6 : s3)++;
  }
  EXPECT_GT(s3, 0u) << "no fixture of pld_closedform_s3 is linked";
  EXPECT_GT(k6, 0u) << "no fixture of pld_closedform_k6 is linked";
  RecordProperty("s3_fixtures", int(s3));
  RecordProperty("k6_fixtures", int(k6));
}

TEST(SceneBridge, EveryStoredByteOfEveryFieldRoundTrips) {
  std::size_t checked = 0;
  for (const std::vector<std::uint8_t>& bytes : {testing::rich_snapshot(), testing::blended_snapshot(), testing::world_snapshot()}) {
    ir::Diagnostics refused;
    const auto base = describe_snapshot(bytes, refused);
    ASSERT_TRUE(base) << messages(refused);
    EXPECT_EQ(to_snapshot(*base), bytes);

    std::vector<testing::StoredByte> positions;
    std::set<std::string> fields;
    testing::stored_bytes(ir::object_of<S::FrameSnapshot>(), *flatbuffers::GetRoot<flatbuffers::Table>(bytes.data()),
                          bytes.data(), "snapshot", positions, fields);
    checked += positions.size();
    for (const testing::StoredByte& at : positions) {
      std::vector<std::uint8_t> changed = bytes;
      changed[at.offset] ^= 0x01;
      ir::Diagnostics r;
      const auto d = describe_snapshot(changed, r);
      if (!d && testing::names_a_light(at.field)) continue;
      ASSERT_TRUE(d) << at.path << ": " << messages(r);
      EXPECT_EQ(to_snapshot(*d), changed) << at.path;
    }
  }
  EXPECT_GT(checked, 1000u);
}

// A base lies under draws that blend: where the only one is a stroke whose composed width is nothing, the snapshot
// holds neither, as production writes the frame.
TEST(SceneBridge, ABaseGoesWithTheLastDrawThatBlends) {
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32({0, 1}, {{0, 0}, {1, 0}}));
  d.place = Place::InView;
  d.placement = {1, 0, 0, 1, 0, 0};
  d.stroke = Stroke{0, S::LineJoin::Miter, S::LineCap::Butt, 4};
  d.width_in_view = 1;
  d.color = {1, 1, 1, 1};
  d.opacity = 1;
  d.blend = S::BlendMode::Plus;
  for (const double scale : {1.0, 0.0}) {
    DescriptionBuilder b;
    View v;
    v.frame_size = {16, 9};
    v.background = {0.25f, 0.5f, 0.75f};
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}});
    b.view(std::move(v));
    b.overlay_step({d}, OverlayHeader{{1, 0, 0, 1, 0, 0}, scale}, Vec3{0.25f, 0.5f, 0.75f});
    const auto bytes = to_snapshot(*b.finish());
    EXPECT_EQ(messages(ir::validate_snapshot(bytes, 1)), "");
    const auto* step = flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data())->overlay()->steps()->Get(0);
    EXPECT_EQ(step->draws() ? step->draws()->size() : 0u, scale == 1 ? 1u : 0u);
    EXPECT_EQ(step->base() != nullptr, scale == 1);
  }
}

TEST(SceneBridge, RecordsReferenceGeometryByContentHash) {
  const std::vector<std::uint8_t> bytes = testing::rich_snapshot();
  ir::Diagnostics r;
  const auto d = describe_snapshot(bytes, r);
  ASSERT_TRUE(d);
  const auto* snap = flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data());
  ASSERT_EQ(d->overlay.size(), 2u);
  const Draw2& fill = *d->overlay[0]->draws[0];
  const Draw2& stroke = *d->overlay[0]->draws[1];
  EXPECT_EQ(fill.geometry.kind, GeometryRef::Kind::Resource);
  EXPECT_EQ(fill.geometry.path, nullptr);
  const auto* resource = snap->overlay()->steps()->Get(0)->draws()->Get(0)->geometry_as_PathGeometry()->path();
  EXPECT_TRUE(std::equal(fill.geometry.hash.bytes.begin(), fill.geometry.hash.bytes.end(), resource->bytes()->begin()));
  EXPECT_EQ(stroke.geometry.kind, GeometryRef::Kind::Generated);
  ASSERT_NE(stroke.geometry.path, nullptr);
  EXPECT_EQ(stroke.geometry.hash, path32_hash(stroke.geometry.path->verbs, stroke.geometry.path->points, nullptr, stroke.geometry.path->widths));
  EXPECT_EQ(fill.entity, 21u);
  EXPECT_EQ(stroke.entity, 22u);

  // The sections, in their order, and the digest over them.
  const std::vector<Section> s = sections(*d);
  ASSERT_EQ(s.size(), 5u);  // view, 3D, one card's content, two overlay steps
  EXPECT_EQ(s[0].kind, SectionKind::View);
  EXPECT_EQ(s[1].kind, SectionKind::Scene3);
  EXPECT_EQ(s[2].kind, SectionKind::CardContent);
  EXPECT_EQ(s[2].hash, d->scene3->cards[0].content->hash);
  EXPECT_EQ(s[3].kind, SectionKind::Overlay);
  EXPECT_EQ(s[4].hash, d->overlay[1]->hash);
  EXPECT_EQ(sections_digest(*d),
            sections_digest(d->view->hash, d->scene3->hash, std::vector<Hash>{s[3].hash, s[4].hash}, nullptr, d->view->look));
}

TEST(SceneBridge, APathsWidthsGoThereAndBack) {
  const std::vector<std::uint8_t> plain = testing::rich_snapshot();
  const auto all = std::unique_ptr<S::FrameSnapshotT>(flatbuffers::GetRoot<S::FrameSnapshot>(plain.data())->UnPack());
  S::InlinePathT& path = *all->overlay->steps[0]->draws[1]->geometry.AsInlinePath();
  for (std::size_t i = 0; i < path.points.size(); ++i) path.widths.push_back(float(i) * .25f);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::FrameSnapshot::Pack(fbb, all.get()));
  ir::Diagnostics r;
  const auto d = describe_snapshot({fbb.GetBufferPointer(), fbb.GetSize()}, r), before = describe_snapshot(plain, r);
  ASSERT_TRUE(d && before);
  const Path32& got = *d->overlay[0]->draws[1]->geometry.path;
  EXPECT_TRUE(std::equal(got.widths.begin(), got.widths.end(), path.widths.begin(), path.widths.end()));
  EXPECT_NE(got.hash, before->overlay[0]->draws[1]->geometry.hash);
  EXPECT_NE(d->overlay[0]->hash, before->overlay[0]->hash);
  const std::vector<std::uint8_t> back = to_snapshot(*d);
  const auto* there = flatbuffers::GetRoot<S::FrameSnapshot>(back.data())->overlay()->steps()->Get(0)->draws()->Get(1)->geometry_as_InlinePath();
  ASSERT_TRUE(there && there->widths());
  EXPECT_TRUE(std::equal(there->widths()->begin(), there->widths()->end(), path.widths.begin(), path.widths.end()));
}

TEST(SceneBridge, ADescriptionOwnsWhatItReferences) {
  std::vector<std::uint8_t> expected = testing::rich_snapshot();
  std::shared_ptr<const FrameDescription> d;
  {
    auto bytes = std::make_unique<std::vector<std::uint8_t>>(expected);
    ir::Diagnostics r;
    d = describe_snapshot(*bytes, r);
  }  // the buffer is freed; the description reads nothing of it (the sanitize build checks)
  ASSERT_TRUE(d);
  EXPECT_EQ(to_snapshot(*d), expected);
  const std::shared_ptr<const OverlayStep> step = d->overlay[1];
  const Draw2* first = step->draws[0];
  d.reset();  // a step held alone keeps its records
  EXPECT_EQ(first->entity, 21u);
  EXPECT_EQ(step->list, overlay_list_hash(step->draws));
}

TEST(SceneBridge, RefusesWhatARecordCannotHold) {
  ir::Diagnostics r;
  const std::vector<std::uint8_t> junk = {1, 2, 3, 4, 5, 6, 7, 8};
  EXPECT_EQ(describe_snapshot(junk, r), nullptr);
  ASSERT_EQ(r.items().size(), 1u);
  EXPECT_EQ(r.items()[0].code->code, "SNAPSHOT_INVALID");
  EXPECT_EQ(r.items()[0].message, "buffer: not a FrameSnapshot FlatBuffer");

  const auto refused = [](S::FrameSnapshotT s, const std::string& message) {
    ir::Diagnostics d;
    EXPECT_EQ(describe_snapshot(pack(s), d), nullptr) << message;
    ASSERT_EQ(d.items().size(), 1u) << message;
    EXPECT_EQ(d.items()[0].message.substr(0, message.size()), message);
  };
  const auto rich = testing::rich_snapshot();
  {
    S::FrameSnapshotT s = unpacked(rich);
    s.view.reset();
    refused(std::move(s), "view: absent");
  }
  {
    S::FrameSnapshotT s = unpacked(rich);
    s.overlay->steps[1]->draws[0]->paint.Reset();
    refused(std::move(s), "overlay.steps[1].draws[0].paint: member 0 is not one a description holds");
  }
  {
    S::FrameSnapshotT s = unpacked(rich);
    s.tier1->cards[0]->draws[1]->transform.reset();
    refused(std::move(s), "tier1.cards[0].draws[1].transform: absent");
  }
  {
    S::FrameSnapshotT s = unpacked(rich);
    s.tier1->draws[0]->geometry.Reset();
    refused(std::move(s), "tier1.draws[0].geometry: member 0");
  }
  {
    S::FrameSnapshotT s = unpacked(rich);
    s.tier1->sky->values.clear();
    refused(std::move(s), "tier1.sky.values: none");
  }
  {  // two lights that are not of one shutter: no hash of their steps can be made
    S::FrameSnapshotT s = unpacked(rich);
    auto& fill = s.tier1->fill = std::make_unique<S::FillLightT>();
    fill->values = {{1, 0, 0}, {0, 1, 0}};
    fill->steps = {0, 1, 0};
    auto& sky = *s.tier1->sky;
    sky.values.push_back(sky.values[0]);
    sky.steps = {0, 1};
    refused(std::move(s), "tier1.fill.steps: 3 entries, and another light has 2");
  }
}

// A bool's stored byte above 1 reads as true through FlatBuffers' accessor; a record holding true
// would give back 1, so the bridge refuses it, as validate_snapshot does, rather than normalise it.
TEST(SceneBridge, RefusesABoolStoredAsAnythingBut0Or1) {
  const std::vector<std::uint8_t> bytes = testing::rich_snapshot();
  std::vector<testing::StoredByte> positions;
  std::set<std::string> fields;
  testing::stored_bytes(ir::object_of<S::FrameSnapshot>(), *flatbuffers::GetRoot<flatbuffers::Table>(bytes.data()),
                        bytes.data(), "snapshot", positions, fields);
  std::size_t checked = 0;
  for (const testing::StoredByte& at : positions) {
    if (at.field != "palladion.schema.Tier1Draw.translucent" && at.field != "palladion.schema.Tier1Draw.double_sided")
      continue;
    std::vector<std::uint8_t> changed = bytes;
    changed[at.offset] = 2;
    EXPECT_FALSE(ir::validate_snapshot(changed, 2).items().empty()) << at.path;
    ir::Diagnostics d;
    EXPECT_EQ(describe_snapshot(changed, d), nullptr) << at.path;
    ASSERT_EQ(d.items().size(), 1u) << at.path;
    EXPECT_EQ(d.items()[0].code->code, "SNAPSHOT_INVALID");
    const std::string field = at.path.substr(std::string("snapshot.").size(), at.path.find("[byte") - 9);
    EXPECT_EQ(d.items()[0].message, field + ": stored as 2; a bool is stored as 0 or 1");
    ++checked;
  }
  EXPECT_EQ(checked, 4u);  // two Tier-1 draws, two bools each
}

}  // namespace
}  // namespace palladion::scene
