// What a kernel is told of the things that its rays meet: of a copied one the draw's chunk, and what each copy has of its own.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <map>

#include "palladion/gpu/trace.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/scene/description.h"
#include "store.h"
#include "table_build.h"

namespace palladion::render::rays {
namespace {

namespace table = eval::test;
namespace S = schema;
using U = std::uint32_t;

/// Rows with a tint and a share, and Copies of one thing over them.
struct Field : table::Rows {
  static constexpr U kPlace = 0, kTint = 1, kShare = 2;
  U table, copies;
  Field() {
    using eval::test::Kind;
    table = table::Rows::table(3);
    constants(table, "place", Kind::Place, 3, {0, 0, 0, 2, 0, 0, 4, 0, 0});
    constants(table, "tint", Kind::Color, 3, {1, 0, 0, 0, 1, 0, 0, 0, 1});
    constants(table, "share", Kind::Number, 1, {.2f, .5f, 1});
    S::CopiesT c;
    c.table = table, c.place = kPlace;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    copies = add(std::move(k), 0, "Copies");
    camera(), mesh(copies);
  }
};

/// The words of a frame with a thing and copies of it whose own these are: the last of them, after the copies' chunk.
std::array<U, 13> own_of(std::array<U, 5> own) {
  std::array<U, 13> out{};
  Field field;
  const auto built = table::build(field);
  const ir::Container& container = *built->container;
  const eval::PackageResources from{[&](U i) { return container.resource(i); }, U(container.resources.size())};
  std::string why;
  auto opened = eval::RowTables::open(*container.package(), eval::package_graph(*container.package(), from), from, why);
  EXPECT_TRUE(opened) << why;
  if (!opened) return out;
  const auto tables = std::make_shared<const eval::RowTables>(std::move(*opened));
  const auto* node = container.package()->composition()->nodes()->Get(field.copies)->kind_as_Copies();
  const std::vector<eval::RowTables::Instant> at(1);
  const auto work = [&](eval::RowAsk ask) {
    return std::make_shared<const eval::RowWork>(eval::RowTables::work(tables, std::make_shared<const eval::RowAsk>(std::move(ask)), at));
  };

  flatbuffers::FlatBufferBuilder fb;
  const std::vector<double> corners{0, 0, 0, 1, 0, 0, 0, 1, 0};
  const std::vector<U> triangle{0, 1, 2};
  fb.Finish(S::CreateMeshDataDirect(fb, &corners, nullptr, nullptr, &triangle));
  const std::vector<std::uint8_t> bytes(fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize());
  constexpr scene::Mat4 here{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  scene::DescriptionBuilder b;
  scene::View view;
  view.frame_size = {16, 9};
  view.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -6, 1}, S::Projection::Perspective, .8f, 0, .1f, 100.f});
  b.view(view);
  scene::Draw3 d;
  d.mesh = ir::blake3(bytes), d.model = {here}, d.domain = S::RadiometricDomain::SceneReferred, d.material = {{.5f, .5f, .5f, 1}, 0, .4f, {}}, d.entity = 1;
  b.draw3(d);
  auto copied = std::make_shared<scene::Copied>();
  copied->places = work(tables->placing(*node, 1)), copied->below = {here};
  copied->looks = work(tables->keeping(field.table, std::array{Field::kTint, Field::kShare})), copied->own = own;
  d.copied = copied, d.translucent = own[4] != eval::kNone, d.entity = 2;
  b.draw3(d);
  b.overlay_step({});
  const auto desc = b.finish();

  const auto trace = gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore);
  view3d::TestStore store(trace->device());
  S::PresetSettingsT settings;
  settings.output_width = 64, settings.output_height = 36, settings.shutter_steps = 1, settings.samples_3d = 4;
  const regions::ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(bytes); };
  regions::Producers data;
  data.view = std::make_shared<const view3d::FrameData>(desc, settings, resources, store);
  data.copies = view3d::Copies::of(data.view, 0);
  const regions::FrameContext frame(desc, settings, resources, data);
  Casters::Choice choice;
  choice.seen = true;
  const auto seen = Casters::of(desc, 1, kMoments, choice);
  EXPECT_TRUE(seen);
  if (!seen) return out;
  const auto words = met::things(frame.context(), *data.view, *seen);
  EXPECT_LE(words.size() * sizeof(U), met::bytes(*data.view));
  EXPECT_EQ(words.at(3), 0u) << "a copied one has no triangles of its own in the scene's list";
  EXPECT_EQ(words.at(4) + sizeof(view3d::abi::Chunk) / sizeof(U) + out.size(), words.size());
  // Copies of a thing that goes on between two steps: each moment has its own, or the nearer step's.
  const std::array<scene::Mat4, 2> way{here, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 2, 0, 0, 1}};
  d.model.assign(way.begin(), way.end());
  auto goes = std::make_shared<scene::FrameDescription>();
  auto things = std::make_shared<scene::Scene3>();
  things->add(scene::make_run3({d}));
  goes->scene3 = things;
  for (const bool each : {true, false}) {
    const auto stand = Casters::of(goes, 2, kMoments, {.between = true, .copies = each, .seen = true});
    EXPECT_TRUE(stand);
    if (!stand) return out;
    EXPECT_EQ(stand->copies.size(), each ? 8u : 2u);
    for (const CopiesOf& c : stand->copies) EXPECT_EQ(c.alone, each ? 0u : 1u);
  }
  if (words.size() >= out.size()) std::copy(words.end() - out.size(), words.end(), out.begin());
  return out;
}

TEST(Met, ACopyIsToldWithWhatItHasOfItsOwn) {
  constexpr U none = eval::kNone;
  const auto tinted = own_of({0, none, none, none, none});
  EXPECT_EQ(tinted[1], 3u);
  EXPECT_NE(tinted[3], none);
  EXPECT_EQ((std::array{tinted[4], tinted[5], tinted[6]}), (std::array{none, none, none}));
  EXPECT_EQ(tinted[7], 0u) << "one form that they all have";
  EXPECT_EQ((std::array{tinted[10], tinted[11], tinted[12]}), (std::array{0u, 0u, 0u})) << "and all of its triangles";
  // Its opacity is the fifth, which no ray asks for: it is written nowhere (an address sanitizer says where it would go).
  EXPECT_EQ(own_of({0, none, none, none, 1}), tinted);
  const auto rough = own_of({none, none, 1, none, 1});
  EXPECT_EQ((std::array{rough[3], rough[4], rough[6]}), (std::array{none, none, none}));
  EXPECT_NE(rough[5], none);
}

}  // namespace
}  // namespace palladion::render::rays
