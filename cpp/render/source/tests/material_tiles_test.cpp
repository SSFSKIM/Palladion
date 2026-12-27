// engine.materials.tiles on a GPU: the texels of painted copies that a list asks for (view3d/crowd_tiles.h), read back and held
// against what their shaders say of each texel's place. The list is the test's own; the rows' values are engine.rows', and what
// the node reads of the frame is made as a film's frame is.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/materials/materials.h"
#include "palladion/render/package/node.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/crowd_tiles.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"
#include "store.h"
#include "table_build.h"

namespace palladion::render::source::test {
namespace {

namespace tk = gpu::testkit;
using P = schema::PropertyId;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using eval::test::constant;
using eval::test::Kind;
using Place3 = std::array<double, 3>;
using Record = std::array<U, 4>;  // Answer::packed

// Print shows where on its card a texel is, beside numbers of the row. Mark shows what its place is told of the lamp; no texel
// of these tests lies nearer to a mark's border than a thousandth of its size.
const std::string kLook = R"(import palladion.shader;
struct Print : IPaintedSurface {
    struct Params { float2 ink; float share; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        // Gradients run along the tile, not screen axes. A small tile and a turned
        // one disagree with the projected pixel footprint in both size and direction.
        if (abs(at.ownX.x * .4 - at.uvX.x) > .001 || abs(at.ownY.y * .6 - at.uvY.y) > .001 ||
            abs(at.ownX.y) + abs(at.ownY.x) > .002 || any(at.normalX != 0.0) || any(at.normalY != 0.0)) return shown(float3(1.0, 0.0, 1.0));
        return shown(float3(at.own.x + p.ink.x, at.own.y + p.ink.y, at.uv.x + 4.0 * at.uv.y)).withOpacity(p.share);
    }
};
struct Mark : ILitAtPlace {
    struct Params { float size; float ink; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static LightPlace place(Params p, PlacePoint at) {
        LightPlace o;
        o.own = float3((floor(at.own.xy / p.size + 0.13) + 0.37) * p.size, 0.0), o.normal = at.normal, o.clear = 0.0;
        return o;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        return shown(float3(light.lamps[0].facing.value, light.lamps[0].arrives.value, p.ink));
    }
};
struct Gleam : ILitAtPlace {
    struct Params { float size; float ink; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static LightPlace place(Params p, PlacePoint at) {
        LightPlace o;
        o.own = 0.0, o.normal = at.normal, o.clear = 0.0;
        return o;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        // The stated place is outside the only unnamed lamp's cone. Even
        // where the pixel would straddle its rim the mark sees none of it.
        return shown(float3(light.highlight.xy, light.unshaded.x + light.rest.x));
    }
};
)";

// ---- The scene: cards that lie flat, one for each row, which wear Print or Mark ----------------------------------------------

enum class Probe { Ordinary, Turning, Gleam };
enum Child : U { Print, Mark };
struct Row {
  Child child;
  Place3 at;
  double size, roll;
  std::array<double, 2> ink;
  double share;           // Print's
  double mark, mark_ink;  // Mark's
  bool thin = false;      // zero thickness, but both sides still have length
};
constexpr std::array<Row, 5> kRows{{{Print, {-1.5, 0.8, 0}, 0.5, 0.3, {2, 3}, 0.25, 0.5, 9, true},
                                    {Mark, {1.5, 0.7, 0.1}, 0.6, -0.5, {8, 8}, 0.9, 0.5, 0.25},
                                    {Print, {-1.4, -0.8, 0.2}, 0.7, 1.1, {5, 7}, 1, 0.5, 9},
                                    {Mark, {1.6, -0.9, 0}, 0.5, 2, {8, 8}, 0.9, 0.4, 0.75},
                                    {Mark, {0, -0.3, 0}, 0.9, 0.4, {8, 8}, 0.9, 0.3, 0.5, true}}};
constexpr Place3 kLamp{0.3, 0.2, 1.6};
constexpr double kLampSide = 0.4, kSheet = 0.8;  // the panel's side; how high a sheet lies that covers all of x < 0

// The card, 2 by 1 about its middle, by shares of its sides.
Place3 own_at(double u, double v) { return {-1 + 2 * u, -0.5 + v, 0}; }
std::array<double, 2> uv_at(double u, double v) { return {0.1 + 0.8 * u, 0.2 + 0.6 * v}; }
Place3 in_scene(const Row& r, const Place3& own) {
  const double c = std::cos(r.roll) * r.size, s = std::sin(r.roll) * r.size;
  return {r.at[0] + c * own[0] - s * own[1], r.at[1] + s * own[0] + c * own[1], r.at[2] + r.size * own[2]};
}
std::vector<std::uint8_t> mesh_of(const std::vector<double>& positions, const std::vector<double>& uvs) {
  schema::MeshDataT m;
  m.positions = positions;
  m.indices = {0, 1, 2, 0, 2, 3};
  for (const double x : uvs) m.uvs.push_back(decltype(m.uvs)::value_type(x));
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  return eval::test::finish(b, schema::MeshData::Pack(b, &m));
}

struct Cards : eval::test::Rows {
  U flat(U parent, std::vector<std::uint8_t> bytes) {
    const U n = mesh(parent);
    resources.back() = std::move(bytes);
    return n;
  }
  std::shared_ptr<const scene::OpenedScene> open(bool shadows, Probe probe) {
    t().root = frames(2);
    base(camera(), P::Translation, constant({0, 0, 7}));
    // Put the named panel after an entire group of unused shadow casters. Pruning
    // rays by the shader's reads must retain its share, in the correct group.
    if (shadows)
      for (U k = 0; k < view3d::kNodeLamps; ++k) {
        const U other = light();
        pkg->composition->nodes[other]->kind.AsLight()->casts_shadows = true;
        base(other, P::Illuminance, constant({double(k + 1)}));
      }
    const U lamp = light(0, schema::LightKind::Rectangle);
    auto& panel = *pkg->composition->nodes[lamp]->kind.AsLight();
    panel.width = panel.height = kLampSide, panel.casts_shadows = shadows;
    base(lamp, P::Power, constant({100})), base(lamp, P::LightColor, constant({1, 1, 1}));
    base(lamp, P::Translation, constant({kLamp[0], kLamp[1], kLamp[2]}));

    if (probe == Probe::Gleam) {
      const U ball = light(0, schema::LightKind::Ball);
      base(ball, P::Translation, constant({kRows[4].at[0] + .501, kRows[4].at[1], 1}));
      base(ball, P::Power, constant({100})), base(ball, P::ConeAngle, constant({2 * std::atan(.5)}));
    }
    const U of = table(U(kRows.size()));
    std::vector<double> places;
    std::vector<float> turns;
    for (const Row& r : kRows) {
      places.insert(places.end(), r.at.begin(), r.at.end());
      for (const double x : {0., 0., std::sin(r.roll / 2), std::cos(r.roll / 2)}) turns.push_back(float(x));
    }
    column(of, "place", Kind::Place, 3, schema::ColumnSource::Constant).data = std::make_unique<schema::ResourceRef>(ref(eval::test::numbers({}, places)));
    constants(of, "turn", Kind::Turn, 4, turns);
    const auto numbers = [&](const char* name, std::uint8_t width, auto&& value) {
      std::vector<float> all;
      for (const Row& r : kRows)
        for (U k = 0; k < width; ++k) all.push_back(float(value(r, k)));
      constants(of, name, Kind::Number, width, all);
      return U(this->of(of).columns.size() - 1);
    };
    schema::CopiesT c;
    c.table = of, c.place = 0, c.turn = 1;
    c.size = numbers("size", 3, [](const Row& r, U k) { return k == 2 && r.thin ? 0.0 : r.size; });
    if (probe == Probe::Turning) {
      // At 1/4 and 3/4 of the frame the row is just shy of half a turn apart.
      const U angle = numbers("angle", 1, [](const Row& r, U) { return r.roll; });
      const auto half = .5 * b.column(reads(of, angle)) + (b.time() * 60. - .5) * (std::acos(-1.) - .0004);
      c.turn = U(this->of(of).columns.size());
      formula(of, "swing", {b.constant(0), b.constant(0), sin(half), cos(half)}, Kind::Turn);
    }
    c.which = numbers("which", 1, [](const Row& r, U) { return double(r.child); });
    const U ink = numbers("ink", 2, [](const Row& r, U k) { return r.ink[k]; }), share = numbers("share", 1, [](const Row& r, U) { return r.share; });
    const U mark = numbers("mark", 1, [](const Row& r, U) { return r.mark; }), mark_ink = numbers("tone", 1, [](const Row& r, U) { return r.mark_ink; });
    schema::NodeKindUnion kind;
    kind.Set(std::move(c));
    const U copies = add(std::move(kind), 0, "Copies");

    const U print = shader(schema::ShaderPoint::PaintedSurface, "Print", kLook), marks = shader(schema::ShaderPoint::PaintedSurface, probe == Probe::Gleam ? "Gleam" : "Mark", kLook);
    shader_of(marks).lamps = {lamp};
    // With Probe::Turning what is told of the ink changes too, and is the row's own at 3/4 of the frame, the step that a tile is lit at.
    const auto by_row = [&](U shader, const char* field, U column, U width, bool changes = false) {
      const U v = shader_value(shader, field, std::vector<double>(width, 0));
      pkg->composition->nodes[v]->properties.clear();
      std::vector<U> out;
      for (U k = 0; k < width; ++k) {
        const auto v = b.column(reads(of, column, k));
        out.push_back((changes ? v * (b.time() * 80.) : v).id);
      }
      while (out.size() < 4) out.push_back(b.constant(0).id);
      base(v, P::ShaderElement, eval::test::expr(out));
    };
    by_row(print, "ink", ink, 2, probe == Probe::Turning), by_row(print, "share", share, 1);
    by_row(marks, "size", mark, 1), by_row(marks, "ink", mark_ink, 1, probe == Probe::Turning);
    std::vector<double> corners, uvs;
    for (const auto& [u, v] : {std::pair{0., 0.}, {1., 0.}, {1., 1.}, {0., 1.}}) {
      const auto own = own_at(u, v);
      const auto uv = uv_at(u, v);
      corners.insert(corners.end(), own.begin(), own.end()), uvs.insert(uvs.end(), uv.begin(), uv.end());
    }
    for (const U look : {print, marks}) {  // Child's order
      const U n = flat(copies, mesh_of(corners, uvs));
      auto& card = *pkg->composition->nodes[n]->kind.AsSurface();
      if (probe == Probe::Gleam && look == marks) {
        const auto red = b.column(reads(of, mark_ink)), green = 1. - red;
        base(n, P::BaseColor, eval::test::expr({red.id, green.id, b.constant(0).id}));
        base(n, P::Metalness, eval::test::expr({(red + green).id}));
        base(n, P::Roughness, eval::test::expr({b.column(reads(of, mark)).id}));
      }
      card.shader = look, card.casts_shadows = false;
    }
    if (shadows) flat(0, mesh_of({-6, -6, kSheet, 0, -6, kSheet, 0, 6, kSheet, -6, 6, kSheet}, {0, 0, 1, 0, 1, 1, 0, 1}));

    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> out;
    if (auto package = daemon::jobs::build_package(wire(), d)) out = scene::OpenedScene::open(std::move(package->file), d);
    EXPECT_TRUE(out) << eval::test::messages(d);
    return out;
  }
};

// ---- The node between a list from the CPU and a reader ------------------------------------------------------------------------

struct Asked {
  std::vector<view3d::abi::CrowdTile> tiles;
  U texels = 0;
  Bytes list_bytes() const { return sizeof(view3d::abi::CrowdTiles) + std::max<Bytes>(tiles.size(), 1) * sizeof(view3d::abi::CrowdTile); }
  Bytes block_bytes() const { return std::max<Bytes>(blocks(), 1) * sizeof(U); }
  U blocks() const { return (texels + view3d::abi::kTileBlock - 1) / view3d::abi::kTileBlock; }
  Bytes answer_bytes() const { return std::max<Bytes>(texels, 1) * sizeof(Record); }
};
constexpr char kGiven[] = "check.tiles.given", kRead[] = "check.tiles.read", kWords[] = "check.tiles.words";

/// The kinds of the test: `asked` as a crowd_tiles.v1, and the answers read back as a picture.
void register_ends(graph::Registry& r, std::shared_ptr<const Asked> asked) {
  using namespace graph;
  std::string why;
  ASSERT_TRUE(view3d::ensure_crowd_tiles_form(r, &why)) << why;
  NodeKind given;
  given.id = kGiven;
  given.stage = Stage::Data;
  given.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(given), &why)) << why;
  Implementation g;
  g.kind = g.id = g.group = kGiven;
  g.classes = {gpu::DeviceClass::VulkanCore};
  g.forms = {view3d::kCrowdTilesForm, "", {}};
  g.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"list", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"blocks", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    for (const U k : {view3d::CrowdTilesList, view3d::CrowdTilesBlocks}) {
      PassTemplate p;
      p.name = "give", p.kind = gpu::PassKind::Copy;
      p.uses = {{SlotRef::own(k), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main, k), gpu::Access::Write, gpu::kStageCopy}};
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  g.exec.outputs = [asked](const SizeContext&) { return std::vector<std::vector<Bytes>>{{asked->list_bytes(), asked->block_bytes()}}; };
  g.exec.sizes = [asked](const SizeContext&) {
    Sizes s;
    s.slots = {asked->list_bytes(), asked->block_bytes()};
    return s;
  };
  g.exec.cpu = [asked](const CpuContext& c) {
    for (const auto& to : c.stream) std::memset(to.data(), 0, to.size());
    const view3d::abi::CrowdTiles head{{asked->blocks(), 1, 1}, U(asked->tiles.size()), asked->texels, {}};
    std::memcpy(c.stream[0].data(), &head, sizeof head);
    if (!asked->tiles.empty()) std::memcpy(c.stream[0].data() + sizeof head, asked->tiles.data(), std::span(asked->tiles).size_bytes());
    for (U block = 0, tile = 0; block < asked->blocks(); ++block) {
      while (tile + 1 < asked->tiles.size() && asked->tiles[tile + 1].first <= block * view3d::abi::kTileBlock) ++tile;
      std::memcpy(c.stream[1].data() + block * sizeof(U), &tile, sizeof tile);
    }
  };
  g.exec.record = [asked](RecordContext& c) { c.list.copy(c.pass, 0, 0, c.template_index == 0 ? asked->list_bytes() : asked->block_bytes()); };
  ASSERT_TRUE(r.add_implementation(std::move(g), &why)) << why;
  ASSERT_TRUE(r.prefer(kGiven, gpu::DeviceClass::VulkanCore, {kGiven}, &why)) << why;

  NodeKind read;
  read.id = kRead;
  read.stage = Stage::Frame;
  PortDecl in;
  in.name = "answers", in.domain = Domain::Data, in.structure = Structure::Records;
  read.inputs = {in};
  read.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(read), &why)) << why;
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = sizeof(Record), words.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kWords, {words}, ""}, &why)) << why;
  Implementation i;
  i.kind = i.id = i.group = kRead;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kWords, "", {{materials::kAnswersForm}}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "read", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  i.exec.outputs = [asked](const SizeContext&) { return std::vector<std::vector<Bytes>>{{asked->answer_bytes()}}; };
  i.exec.record = [asked](RecordContext& c) { c.list.copy(c.pass, 0, 0, asked->answer_bytes()); };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kRead, gpu::DeviceClass::VulkanCore, {kRead}, &why)) << why;
}

/// One tile that is asked for: the card of a row, so many texels wide and high.
struct Tile {
  U row, wide, high;
};
/// As crowd_tiles.h.slang has it.
double share_of(U x, U n) { return n < 3 ? (x + 0.5) / n : std::clamp((x - 0.5) / (n - 2.0), 0., 1.); }

class MaterialTiles : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions options = tk::options();
    options.rays = true;  // for the shadows, where it has them
    device = tk::open(options).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device && tk::required()) FAIL() << "no device";
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
    PLD_GPU_COMPARES_KERNEL_BYTES(*device);
    errors_ = device->errorCount();
  }
  void TearDown() override {
    if (!device) return;
    for (const gpu::Incident& i : device->errors(errors_).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
  }

  /// The scene's one frame, prepared as a film's is.
  void prepare(bool shadows, Probe probe = Probe::Ordinary) {
    shadows_ = shadows;
    const auto opened = Cards().open(shadows, probe);
    ASSERT_TRUE(opened);
    workers_ = std::make_shared<SceneWorkers>(opened);
    ASSERT_TRUE(workers_->brought.shaders && workers_->brought.rows);
    Parts parts;
    parts.rays = shadows;
    const auto engines = add_rows(*add_shaders(*make_registry(device->deviceClass(), parts), workers_->brought.shaders), workers_->brought.rows);
    graph::Registry r(*engines);
    ASSERT_NO_FATAL_FAILURE(register_ends(r, asked_));
    std::string why;
    registry_ = r.freeze(&why);
    ASSERT_TRUE(registry_) << why;
    preset_ = make_preset("preview", *registry_, *device, [probe](schema::PresetT& p) {
      p.settings->output_width = 160, p.settings->output_height = 90, p.settings->shutter_steps = probe == Probe::Turning ? 2 : 1;
      p.settings->shutter_angle = 360;
    });
    pipelines_ = begin_pipelines(*registry_, *preset_, *device);
    store_ = std::make_shared<view3d::TestStore>(*device);
    PackageSource source(workers_, {0}, registry_, preset_, store_);
    const auto described = source.describe(0, 0);
    ASSERT_TRUE(described);
    ASSERT_EQ(described->refusal, "");
    ASSERT_FALSE(described->contexts.empty());
    const regions::FrameContext& frame = *described->contexts[0];
    ASSERT_TRUE(frame.producers.view && frame.producers.shaders && frame.producers.rows);

    const scene::Scene3& s3 = *frame.description->scene3;
    std::vector<materials::TileShape> shapes(s3.draw_count);
    U found = 0;
    s3.each_draw([&](U i, const scene::Draw3& d) {
      if (!d.copied) return;
      ASSERT_LT(d.copied->child, draws_.size());
      draws_[d.copied->child] = i, ++found;
      const auto side = [](const auto& to, const auto& from, bool whole) {
        std::array<float, std::tuple_size_v<std::remove_cvref_t<decltype(to)>>> out;
        for (std::size_t k = 0; k < out.size(); ++k) out[k] = float(whole ? to[k] : to[k] - from[k]);
        return out;
      };
      materials::TileShape& shape = shapes[i];
      const auto own = own_at(0, 0);
      const auto uv = uv_at(0, 0);
      shape = {};
      shape.place = {side(own, own, true), side(own_at(1, 0), own, false), side(own_at(0, 1), own, false)};
      shape.uv[0] = {side(uv, uv, true), side(uv_at(1, 0), uv, false), side(uv_at(0, 1), uv, false)};
    });
    ASSERT_EQ(found, draws_.size());
    regions::Producers producers = frame.producers;
    producers.materials = std::make_shared<const materials::FrameData>(producers.view, producers.shaders, 0, shapes);
    frame_ = std::make_shared<const regions::FrameContext>(frame.description, frame.settings, frame.resources, std::move(producers));
  }

  /// What the lamp's light meets on its way to the places, as a film's frame has it (FrameMaker::make).
  graph::TodayRoots::Placed placed(graph::GraphBuilder& b) const {
    graph::TodayRoots::Placed out;
    out.how = view3d::PlacesStated;
    if (!shadows_) return out;
    const scene::FrameDescription& d = *frame_->description;
    rays::Casters::Choice choice;
    choice.bytes = [&](const ir::Hash& mesh) { return frame_->resources(mesh).size(); };
    std::vector<shadows::CastScenes> scenes;
    for (const rays::Scenes& s : shadows::scenes_of(frame_->description, U(scene::scene3_steps(d)), choice)) scenes.push_back(shadows::add_scenes(b, s));
    out.how |= view3d::PlacesInShadow;
    std::vector<graph::NodeRef> each;
    const auto named = [&](const std::optional<graph::NodeRef>& n) {
      if (!n) return view3d::kNoScene;
      const auto at = std::ranges::find(each, *n);
      if (at != each.end()) return U(at - each.begin());
      each.push_back(*n), out.casts.push_back(graph::Input::of(*n));
      return U(each.size() - 1);
    };
    out.opaque = out.sheer = 0;
    for (std::size_t k = 0; k < scenes.size(); ++k) out.opaque |= named(scenes[k].opaque) << 4 * k, out.sheer |= named(scenes[k].translucent) << 4 * k;
    EXPECT_FALSE(out.casts.empty()) << "nothing casts";
    return out;
  }

  /// The answers to `tiles`, one after another, with room for as many texels, or for `room`.
  void run(std::span<const Tile> tiles, std::vector<Record>& out, U room = 0) {
    out.clear();
    asked_->tiles.clear(), asked_->texels = 0;
    const auto& origin = frame_->description->scene3->origin;
    for (const Tile& t : tiles) {
      const Row& row = kRows.at(t.row);
      const auto corner = in_scene(row, own_at(0, 0)), right = in_scene(row, own_at(1, 0)), top = in_scene(row, own_at(0, 1));
      view3d::abi::CrowdTile to{};
      for (std::size_t k = 0; k < 3; ++k) to.corner[k] = float(corner[k] - origin[k]), to.across[k] = float(right[k] - corner[k]), to.up[k] = float(top[k] - corner[k]);
      to.draw = draws_[row.child], to.row = t.row, to.child = row.child, to.first = asked_->texels, to.size = t.wide | t.high << 16;
      asked_->tiles.push_back(to), asked_->texels += t.wide * t.high;
    }
    graph::GraphBuilder b(*registry_);
    std::vector<graph::Input> values;
    for (const auto& w : rows::works_of(*frame_->description->scene3)) values.push_back(graph::Input::of(b.add(rows::kKind, {graph::Value::of(w->hash)})));
    const graph::NodeRef list = b.add(kGiven, {});
    const graph::NodeRef answers = materials::add_tiles(b, *frame_->description, list, values, {}, placed(b), room ? room : asked_->texels);
    b.picture(b.add(kRead, {}, {{graph::Input::of(answers)}}));
    auto built = b.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
    const graph::Canonical canonical = graph::canonical(*built.graph);
    const graph::Lowered lowered = graph::lower(canonical.shape, *preset_, *registry_);
    ASSERT_TRUE(lowered.plan) << lowered.error;

    graph::LocalResolver resolver(*device, device->derivedBudget());
    resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
    graph::LocalCapacityTable capacities;
    graph::InstanceContext ic;
    ic.graph = &*built.graph, ic.canonical = &canonical, ic.plan = lowered.plan.get(), ic.registry = registry_, ic.preset = preset_.get();
    ic.resolver = &resolver, ic.capacities = &capacities, ic.pipelines = pipelines_, ic.device = device;
    ic.count_dispatches = true, ic.lifetime_fill = 0xA5A5A5A5u;
    ic.frame = frame_->context();
    for (int attempt = 0; attempt < 4; ++attempt) {
      const graph::Instantiated in = graph::instantiate(ic);
      ASSERT_TRUE(in.instance) << in.error;
      bool again = false;
      for (U unit = 0; unit < in.instance->units.size() && !again; ++unit) ASSERT_NO_FATAL_FAILURE(submit(*in.instance, unit, ic, capacities, again, out));
      if (again) continue;  // with the room that it said it needs
      ASSERT_EQ(out.size() * sizeof(Record), asked_->answer_bytes()) << "nothing was read back";
      out.resize(asked_->texels);
      return;
    }
    FAIL() << "its room is never enough";
  }

  /// Every texel of `tiles` against its shader's own words. `out`: run's.
  static void check(std::span<const Tile> tiles, const std::vector<Record>& out, bool shadows) {
    std::size_t first = 0, wrong = 0;
    std::map<int, std::size_t> lit;  // marks in the dark, in full light and in between
    for (const Tile& t : tiles) {
      SCOPED_TRACE("row " + std::to_string(t.row) + ", " + std::to_string(t.wide) + " x " + std::to_string(t.high));
      const Row& row = kRows.at(t.row);
      std::map<std::array<int, 2>, Record> marks;
      ASSERT_LE(first + t.wide * t.high, out.size());
      for (U y = 0; y < t.high; ++y)
        for (U x = 0; x < t.wide; ++x) {
          const Record& w = out[first + y * t.wide + x];
          const double u = share_of(x, t.wide), v = share_of(y, t.high);
          const auto own = own_at(u, v);
          const auto uv = uv_at(u, v);
          std::array<double, 3> want{};
          double cover = 1, off = 1e-5;
          bool half_lit = false;
          if (row.child == Print) {
            want = {own[0] + row.ink[0], own[1] + row.ink[1], uv[0] + 4 * uv[1]}, cover = row.share;
          } else {
            const std::array cell{int(std::floor(own[0] / row.mark + 0.13)), int(std::floor(own[1] / row.mark + 0.13))};
            const auto& same = marks.try_emplace(cell, w).first->second;
            if (same != w && wrong++ < 4) ADD_FAILURE() << "texel " << x << ", " << y << " has another answer than the first of its mark";
            const auto middle = in_scene(row, {(cell[0] + 0.37) * row.mark, (cell[1] + 0.37) * row.mark, 0});
            const double dx = kLamp[0] - middle[0], dy = kLamp[1] - middle[1], dz = kLamp[2] - middle[2];
            want = {dz / std::sqrt(dx * dx + dy * dy + dz * dz), 1, row.mark_ink}, off = 2e-3;  // of 16 bits each
            if (shadows) {
              // Where the lines from the panel's two edges go through the sheet's height.
              const double up = (kSheet - middle[2]) / dz, least = middle[0] + up * (dx - kLampSide / 2), most = middle[0] + up * (dx + kLampSide / 2);
              half_lit = least < 0.02 && most > -0.02, want[1] = least > 0;
              ++lit[half_lit ? 2 : int(want[1])];
            }
          }
          const bool covers = !(w[0] >> 29 & 1);
          const double is = covers ? 1 : (w[0] & 0xFFFF) / 65535.;
          bool ok = w[0] >> 30 == 3 && std::abs(is - cover) < 1e-5;
          for (std::size_t k = 0; k < 3; ++k) {
            const double c = std::bit_cast<float>(w[k + 1]);
            ok = ok && (k == 1 && half_lit ? c >= 0 && c <= 1 : std::abs(c - want[k]) < off);
          }
          if (!ok && wrong++ < 4)
            ADD_FAILURE() << "texel " << x << ", " << y << ": " << std::bit_cast<float>(w[1]) << " " << std::bit_cast<float>(w[2]) << " " << std::bit_cast<float>(w[3]) << " over " << is
                          << " (kind " << (w[0] >> 30) << "), not " << want[0] << " " << want[1] << " " << want[2] << " over " << cover;
        }
      if (row.child == Mark && t.wide > 3) EXPECT_GT(marks.size(), 6u);
      first += t.wide * t.high;
    }
    EXPECT_EQ(wrong, 0u) << "of " << out.size() << " texels";
    if (shadows) EXPECT_TRUE(lit[0] > 50 && lit[1] > 50) << lit[0] << " texels in the dark and " << lit[1] << " in the light";
  }

  static inline gpu::Device* device = nullptr;

 private:
  static void submit(const graph::Instance& instance, U unit, const graph::InstanceContext& ic, graph::CapacityTable& capacities, bool& again, std::vector<Record>& out) {
    const graph::Unit& u = instance.units[unit];
    std::string why;
    auto a = device->admit(device->frameBudget(), u.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(graph::prepare(instance, unit, *a.frame, ic, &why)) << why;
    const auto rec = device->record(a.frame, u.graph, u.bindings, u.labels);
    ASSERT_TRUE(graph::record(instance, unit, *rec, *device, ic, &why)) << why;
    std::vector<graph::Verdict> verdicts(u.graph.segments.size());
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent& event) {
      if (!u.judged.empty()) verdicts[event.segment()] = graph::judge(instance, unit, event.segment(), *raw);
      if (verdicts[event.segment()].reject) event.reject("to be made again");
      for (U s = 0; s < u.slots.size(); ++s) {
        if (u.graph.slots[s].memory != gpu::Memory::Readback || u.slots[s].role != graph::SlotSite::Role::Product) continue;
        if (const auto bytes = raw->readback(s); !bytes.empty()) out.resize(bytes.size() / sizeof(Record)), std::memcpy(out.data(), bytes.data(), out.size() * sizeof(Record));
      }
    });
    std::vector<gpu::SegmentRef> segments;
    for (U s = 0; s < u.graph.segments.size(); ++s) segments.push_back({rec, s});
    const gpu::Serial serial = device->submit(segments);
    ASSERT_NE(serial, 0u) << rec->refusal();
    std::string failed;
    try {
      const gpu::Completion done = device->wait(serial);
      if (done.outcome != gpu::Outcome::Completed) failed = "not completed: " + done.what;
    } catch (const gpu::SubmissionFailed& e) {  // a rejected segment's too
      failed = e.what();
    }
    device->wait(device->mark());
    a.frame->release();
    for (const graph::Verdict& v : verdicts) {
      ASSERT_FALSE(v.broken_fit) << v.broken_fit->what << ": " << v.broken_fit->reported << " of " << v.broken_fit->promised;
      ASSERT_FALSE(v.stray) << "a demand of no capacity";
      if (v.retry)
        for (const auto& [at, demand] : v.demands) capacities.learn(instance.capacities[at], demand);
      again = again || v.retry;
    }
    if (!again) ASSERT_EQ(failed, "");
  }

  const std::shared_ptr<Asked> asked_ = std::make_shared<Asked>();
  std::shared_ptr<SceneWorkers> workers_;
  std::shared_ptr<const graph::RegistrySnapshot> registry_;
  std::shared_ptr<const graph::ResolvedPreset> preset_;
  std::shared_ptr<const graph::Pipelines> pipelines_;
  std::shared_ptr<view3d::TestStore> store_;
  std::shared_ptr<const regions::FrameContext> frame_;
  std::array<U, 2> draws_{};
  bool shadows_ = false;
  std::uint64_t errors_ = 0;
};

// Of both shaders in turn, tiles of one texel, of whole sides' middles and with a border; none but the first begins with a block.
constexpr std::array<Tile, 5> kTiles{{{2, 1, 1}, {1, 3, 3}, {0, 40, 17}, {4, 40, 17}, {3, 2, 5}}};

TEST_F(MaterialTiles, EachTexelIsWhatItsShaderSaysThere) {
  ASSERT_NO_FATAL_FAILURE(prepare(false));
  std::vector<Record> all, other;
  ASSERT_NO_FATAL_FAILURE(run(kTiles, all));
  ASSERT_NO_FATAL_FAILURE(check(kTiles, all, false));

  // In another order, with room to spare: the same answers, each at its tile's own place.
  std::vector<Tile> turned(kTiles.rbegin(), kTiles.rend());
  ASSERT_NO_FATAL_FAILURE(run(turned, other, 4096));
  ASSERT_EQ(all.size(), other.size());
  std::size_t first = 0, end = other.size();
  for (const Tile& t : kTiles) {
    const std::size_t n = std::size_t(t.wide) * t.high;
    end -= n;
    EXPECT_TRUE(std::equal(all.begin() + first, all.begin() + first + n, other.begin() + end)) << "row " << t.row;
    first += n;
  }

  // And a frame may ask for none.
  ASSERT_NO_FATAL_FAILURE(run({}, other, 64));
  EXPECT_TRUE(other.empty());
}

TEST_F(MaterialTiles, TheTileSurvivesHalfATurn) {
  ASSERT_NO_FATAL_FAILURE(prepare(false, Probe::Turning));
  std::vector<Record> all;
  ASSERT_NO_FATAL_FAILURE(run(kTiles, all));
  check(kTiles, all, false);
}

TEST_F(MaterialTiles, APolishedMarkSeesItsOwnFinishAndNoLightOutsideACone) {
  ASSERT_NO_FATAL_FAILURE(prepare(false, Probe::Gleam));
  std::vector<Record> all;
  constexpr std::array<Tile, 3> tiles{{{1, 1, 1}, {3, 1, 1}, {4, 1, 1}}};
  ASSERT_NO_FATAL_FAILURE(run(tiles, all));
  const auto at = [&](U i, U channel) { return std::bit_cast<float>(all.at(i)[1 + channel]); };
  EXPECT_GT(at(0, 1), 1.5 * at(0, 0));  // green metal
  EXPECT_GT(at(1, 0), 1.5 * at(1, 1));  // red metal
  EXPECT_EQ(at(2, 2), 0.0f);             // just beyond the rim
}

TEST_F(MaterialTiles, AMarkIsToldTheShadowAtItsPlace) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  ASSERT_NO_FATAL_FAILURE(prepare(true));
  std::vector<Record> all;
  ASSERT_NO_FATAL_FAILURE(run(kTiles, all));
  check(kTiles, all, true);
}

}  // namespace
}  // namespace palladion::render::source::test
