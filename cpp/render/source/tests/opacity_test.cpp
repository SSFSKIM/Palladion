// render/opacity on a GPU: a ray through the middle of each of a view's pixels, which asks all that it goes through how much it covers,
// against what the same shaders say in engine.materials.through, where the view shows those surfaces. Of one frame made as a film's is.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/opacity/opacity.h"
#include "palladion/render/package/node.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/frame_program.h"
#include "palladion/shaders/pld_opacity_check_shaders.h"
#include "scene_build.h"
#include "store.h"
#include "table_build.h"

namespace palladion::render::source::test {
namespace {

namespace tk = gpu::testkit;
using P = schema::PropertyId;
using At = schema::ShaderPoint;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using eval::test::constant;
using eval::test::Kind;

constexpr U kWide = 240, kHigh = 135;

const std::string kLook = R"(import palladion.shader;
struct Leaf : ISurfaceMaterial {
    struct Params { Tex2D shape; Sampler smooth; float3 base; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.base * at.uv.x, 0.0, 0.5).withOpacity(0.05 + 0.9 * at.sample(p.shape, p.smooth).x); }
};
struct Paper : IDataTexel {
    struct Params { float cells; };
    typedef float4 Texel;
    static Texel eval(Params p, uint2 at, uint2 size, uint seed) { return float4(0.5 + 0.5 * sin(p.cells * (float2(at) + 0.5) / float2(size)), 0.0, 1.0); }
};
// By all that a point is told of its place and of who sees it.
struct Placed : ISurfaceMaterial {
    struct Params { float often, share; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        const float place = 0.5 + 0.5 * sin(p.often * at.own.x) * cos(p.often * at.own.y), high = saturate(0.5 + 0.3 * at.position.z);
        const float turned = saturate(dot(at.normal, at.toEye)), wide = saturate(0.08 * at.frame), pixel = saturate(at.pixel * 10.0);
        return metalRough(0.5, 0.0, 0.5).withOpacity(0.02 + p.share * (0.3 * place + 0.2 * high + 0.2 * turned + 0.1 * wide + 0.1 * pixel) + (at.front ? 0.05 : 0.0));
    }
};
struct Row : ISurfaceMaterial {
    struct Params { float share; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(0.5, 0.0, 0.5).withOpacity(p.share * (0.4 + 0.6 * at.base.x)); }
};
struct Stone : ISurfaceMaterial {
    struct Params { float3 base; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(p.base, 0.0, 0.5).withOpacity(at.cut ? saturate(0.5 + 0.4 * at.own.x + 0.2 * at.own.y) : 0.1 + 0.2 * saturate(at.own.z + 0.5));
    }
};
struct Brushed : IPaintedSurface {
    struct Params { float3 ink; };
    static const uint reads = kReadsUv;
    static const uint lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.ink * light.lamps[0].lit.value).withOpacity(0.1 + 0.8 * at.uv.x * at.uv.y); }
};
)";

std::vector<std::uint8_t> mesh_of(const std::vector<double>& positions, const std::vector<double>& uvs, const std::vector<U>& indices) {
  schema::MeshDataT m;
  m.positions = positions, m.indices = indices;
  for (const double x : uvs) m.uvs.push_back(decltype(m.uvs)::value_type(x));
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  return eval::test::finish(b, schema::MeshData::Pack(b, &m));
}
// A quarter's own opacity and a colour, by the row.
constexpr U kRows = 5;
double share_of(U k) { return 0.3 + 0.12 * k; }
double base_of(U k) { return 0.2 + 0.15 * k; }
double own_of(U k) { return 1 - 0.13 * k; }
std::array<double, 3> place_of(U k) { return {-3.4 + 0.5 * k, -1.2, 0.2 * k}; }

struct Things : eval::test::Rows {
  bool moves = false, own = false;  // own: the copies alone, each as clear as its row says
  U card(U parent, std::vector<double> at, double lean) {
    const U n = mesh(parent);
    resources.back() = mesh_of({-1, -0.5, 0, 1, -0.5, 0, 1, 0.5, 0, -1, 0.5, 0}, {0.1, 0.1, 0.9, 0.1, 0.9, 0.9, 0.1, 0.9}, {0, 1, 2, 0, 2, 3});
    if (!parent || !own) base(n, P::Scale, constant({0.8, 0.8, 0.8})), base(n, P::Rotation, constant({0, std::sin(lean / 2), 0, std::cos(lean / 2)})), base(n, P::Translation, constant(at));
    return n;
  }
  void wear(U n, U shader) {
    auto& of = *pkg->composition->nodes[n]->kind.AsSurface();
    of.shader = shader, of.casts_shadows = false, of.double_sided = true;
  }
  std::shared_ptr<const scene::OpenedScene> open() {
    const U span = frames(2);
    t().root = span;
    base(camera(), P::Translation, constant({0.3, 0.2, 7}));
    const U lamp = light();
    pkg->composition->nodes[lamp]->kind.AsLight()->casts_shadows = false;
    base(lamp, P::Rotation, constant({std::sin(0.3), 0.1, 0, std::cos(0.3)}));
    if (!own) things(span, lamp);
    copies();
    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> out;
    if (auto package = daemon::jobs::build_package(wire(), d)) out = scene::OpenedScene::open(std::move(package->file), d);
    EXPECT_TRUE(out) << eval::test::messages(d);
    return out;
  }
  void things(U span, U lamp) {
    // Two leaves of one shader, one with a picture of the package's and one with a shader's, the first over a part of the second.
    std::vector<std::uint8_t> texels;
    for (U y = 0; y < 8; ++y)
      for (U x = 0; x < 8; ++x)
        for (const int c : {int(20 + 12 * x + 16 * y), 128, 128, 255}) texels.push_back(std::uint8_t(c));
    const U painted = shader(At::SurfaceMaterial, "Leaf", kLook), woven = shader(At::SurfaceMaterial, "Leaf", kLook), paper = shader(At::DataTexel, "Paper", kLook);
    shader_texture(painted, "shape", eval::test::image_data(8, 8, texels)), shader_value(painted, "base", {0.2, 0.6, 0.1});
    shader_value(paper, "cells", {5}), shader_texture(woven, "shape", {}, paper), shader_value(woven, "base", {0.6, 0.2, 0.1});
    wear(card(0, {-2.6, 1.1, 0.6}, 0.4), painted), wear(card(0, {-1.9, 0.9, 0}, -0.3), woven);
    const U placed = shader(At::SurfaceMaterial, "Placed", kLook), leaning = card(0, {0.2, 1.1, 0}, 0.9);
    shader_value(placed, "often", {3});
    const U share = shader_value(placed, "share", {0.9});
    if (moves) tween(leaning, P::Translation, span, constant({0.2, 1.1, 0}), constant({0.9, 1.0, 0.4})), tween(share, P::ShaderElement, span, constant({0.9, 0, 0, 0}), constant({0.2, 0, 0, 0}));
    wear(leaning, placed);
    const U brushed = shader(At::PaintedSurface, "Brushed", kLook);
    shader_of(brushed).lamps = {lamp}, shader_value(brushed, "ink", {0.7, 0.4, 0.1});
    wear(card(0, {2.5, 1.0, 0.2}, -0.5), brushed);
    // A surface given as a formula, which bends more and more where things move.
    const auto u = b.param(0), v = b.param(1);
    const auto high = 0.3 * sin(u * 4.0 + (moves ? b.time() * 40. : b.constant(0)));
    const U sheet = surface(0, u * 1.6 - 0.4, v * 0.7 - 1.9, high, 12), wavy = shader(At::SurfaceMaterial, "Placed", kLook);
    shader_value(wavy, "often", {5}), shader_value(wavy, "share", {0.7});
    wear(sheet, wavy);
    // A box that is cut open, all of whose sides and whose cut face let something through. What the cutter takes away is among the view's
    // fragments too, which whoever shades them leaves out, as whoever follows rays does.
    std::vector<double> corners;
    std::vector<U> sides;
    for (U k = 0; k < 8; ++k)
      for (const double x : {k & 1 ? .7 : -.7, k & 2 ? .5 : -.5, k & 4 ? .5 : -.5}) corners.push_back(x);
    for (const auto& q : {std::array<U, 4>{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}})
      for (const U k : {0, 1, 2, 0, 2, 3}) sides.push_back(q[k]);
    const U box = mesh(0);
    resources.back() = mesh_of(corners, {}, sides);
    const U stone = shader(At::SurfaceMaterial, "Stone", kLook);
    shader_value(stone, "base", {0.5, 0.45, 0.4});
    base(box, P::Rotation, constant({std::sin(0.2), 0.15, 0, std::cos(0.2)})), base(box, P::Translation, constant({2.4, -1.1, 0}));
    schema::NodeKindUnion k;
    k.Set(schema::CutterT{});
    const U cutter = add(std::move(k), 0, "HalfSpace");
    base(cutter, P::Rotation, constant({0.3, 0, 0, std::sqrt(1 - 0.09)})), base(cutter, P::Translation, constant({2.4, -1.1, 0.1}));
    pkg->composition->nodes[box]->cut_by = {cutter};
    wear(box, stone);
    pkg->composition->nodes[box]->kind.AsSurface()->body = true;
  }
  void copies() {
    const U of = table(kRows);
    std::vector<double> places;
    for (U k = 0; k < kRows; ++k)
      for (const double x : place_of(k)) places.push_back(x);
    column(of, "place", Kind::Place, 3, schema::ColumnSource::Constant).data = std::make_unique<schema::ResourceRef>(ref(eval::test::numbers({}, places)));
    std::vector<float> turns, shares, bases, clears;
    for (U k = 0; k < kRows; ++k) {
      for (const double x : {0., 0., std::sin(0.1 * k), std::cos(0.1 * k)}) turns.push_back(float(x));
      shares.push_back(float(share_of(k))), clears.push_back(float(own_of(k)));
      for (const double x : {base_of(k), 0.5, 0.5}) bases.push_back(float(x));
    }
    constants(of, "turn", Kind::Turn, 4, turns), constants(of, "share", Kind::Number, 1, shares), constants(of, "base", Kind::Light, 3, bases), constants(of, "clear", Kind::Number, 1, clears);
    schema::CopiesT c;
    c.table = of, c.place = 0, c.turn = 1;
    schema::NodeKindUnion kind;
    kind.Set(std::move(c));
    const U all = add(std::move(kind), 0, "Copies");
    const U row = shader(At::SurfaceMaterial, "Row", kLook), v = shader_value(row, "share", {0});
    pkg->composition->nodes[v]->properties.clear();
    const U zero = b.constant(0).id;
    base(v, P::ShaderElement, eval::test::expr({b.column(reads(of, 2, 0)).id, zero, zero, zero}));
    const U n = mesh(all);
    resources.back() = mesh_of({-0.2, -0.3, 0, 0.2, -0.3, 0, 0.2, 0.3, 0, -0.2, 0.3, 0}, {}, {0, 1, 2, 0, 2, 3});
    base(n, P::BaseColor, eval::test::expr({b.column(reads(of, 3, 0)).id, b.column(reads(of, 3, 1)).id, b.column(reads(of, 3, 2)).id}));
    if (own) base(n, P::Opacity, eval::test::expr({b.column(reads(of, 4, 0)).id}));
    wear(n, row);
  }
};

// ---- The node that follows the rays ----------------------------------------------------------------------------------------------

struct Entry {
  U pixel, triangle, samples, next;
};
struct Record {
  U w[4];
  double opacity() const {
    if (w[0] >> 31) return w[0] >> 29 & 1 ? (w[0] & 0xffff) / 65535. : 1;
    return w[3] >> 31 ? (w[3] & 0xffff) / 65535. : 1;
  }
};
constexpr Bytes kMostEntries = 1 << 17;
struct Asking {
  std::shared_ptr<const rays::Casters> casters;
  U step = 0, moment = 0, waves = 1;
  Bytes entries = 0;  // the lists' room at first; 0: the helper's
  std::vector<std::vector<std::uint8_t>> out;  // heads, entries, looks and words
};
constexpr char kAsk[] = "check.opacity", kRead[] = "check.opacity.read";
enum Port_ : U { Through, Scene, Surfaces, Rows, Textures };
enum Own : U { Camera, Words, First };
constexpr U kWork = U(First) + U(opacity::Asked::Work), kReported = U(First) + U(opacity::Asked::Reported);

void register_ask(graph::Registry& r, std::shared_ptr<const package::Package> package, std::shared_ptr<const Asking> asking) {
  using namespace graph;
  std::string why;
  NodeKind kind;
  kind.id = kAsk;
  kind.stage = Stage::Frame;
  const char* names[] = {"through", "scene", "surfaces", "rows", "textures"};
  for (U k = 0; k <= Textures; ++k) {
    PortDecl p;
    p.name = names[k], p.domain = Domain::Data, p.structure = k == Textures ? Structure::PerPixel : Structure::Records, p.list = k >= Surfaces;
    if (k == Through) p.structure = r.kind(view3d::kThroughMaterials)->output(TypeArgs{}).structure, p.domain = r.kind(view3d::kThroughMaterials)->output(TypeArgs{}).domain;
    if (k == Textures) p = r.kind(view3d::kThroughMaterials)->inputs.back(), p.name = names[k];
    kind.inputs.push_back(p);
  }
  kind.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(kind), &why)) << why;
  std::vector<Component> read(4);
  for (U k = 0; k < 4; ++k) read[k].name = std::string("read") + std::to_string(k), read[k].kind = gpu::SlotKind::Bytes, read[k].record_bytes = 4, read[k].memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kRead, read, ""}, &why)) << why;
  Implementation i;
  i.kind = i.id = i.group = kAsk;
  i.classes = {gpu::DeviceClass::VulkanCore};
  const auto& through = r.implementation(view3d::kThroughMaterials, "materials.points")->forms;
  i.forms = {kRead, "", {{view3d::kThroughForm}, {rays::kSceneForm}, through.inputs.front(), {rows::kForm}, package::texel_forms()}};
  const auto asked = std::make_shared<const opacity::Asked>(package, i.exec, gpu::DeviceClass::VulkanCore, First, opacity::Asked::Ports{Surfaces, Rows, Textures});
  const auto rays = opacity::check::check();
  i.exec.modules.push_back(rays);
  const U ask = U(i.exec.pipelines.size());
  i.exec.pipelines.push_back(gpu::ComputePipelineDesc{rays, "csAsk", "check.opacity.rays"});
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const auto room = [asking](Bytes entries) {
    return [asking, scenes = std::array{asking->casters.get()}, entries](auto&& f) { return f(opacity::Asked::Room{scenes, entries}); };
  };
  const auto room_of = [](const Sizes& s) { return std::ranges::find(s.counts, "check entries", &Count::name)->total; };
  i.exec.plan = [asked, asking](std::span<const NodeShape> nodes, const PlanContext&) {
    const NodeShape& n = nodes.front();
    Fragment f;
    f.cpu = true;
    f.capacities = {"list"};
    f.slots = {{"camera", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"words"}};
    for (auto& s : opacity::Asked::slots()) f.slots.push_back(std::move(s));
    f.passes = asked->begin(n);
    f.passes.push_back({"clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Words), gpu::Access::Write, copy}}, {}, {}});
    for (U w = 0; w < asking->waves; ++w) {
      PassTemplate p{"rays", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::own(kWork), gpu::Access::ReadWrite, cs}, {SlotRef::own(Camera), gpu::Access::Read, cs}, {SlotRef::own(Words), gpu::Access::Read, cs}, {SlotRef::input(Scene), gpu::Access::Read, cs}}, {}, {}};
      f.passes.push_back(std::move(p));
      f.passes.push_back(asked->groups()), f.passes.push_back(asked->answers(n, SlotRef::own(Words)));
    }
    f.passes.push_back(asked->report());
    for (U k = 0; k < 4; ++k)
      f.passes.push_back({"read", gpu::PassKind::Copy, 0, Axis::None, {{k < 3 ? SlotRef::input(Through, 0, k) : SlotRef::own(Words), gpu::Access::Read, copy}, {SlotRef::output(Port::Main, k), gpu::Access::Write, copy}}, {}, {}});
    f.judged = {{"lists", {kReported}}};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Bytes>>{{Bytes(c.width) * c.height * 4, kMostEntries * 16, kMostEntries * 16, Bytes(c.width) * c.height * 4}}; };
  i.exec.sizes = [=](const SizeContext& c) {
    Sizes s;
    s.slots = {sizeof(view3d::SurfaceCamera), Bytes(c.width) * c.height * 4};
    const Bytes entries = c.learned[0].value_or(asking->entries ? asking->entries : opacity::Asked::kFirstEntries);
    s.counts = {{"check entries", entries, 1}};
    room(entries)([&](opacity::Asked::Room r) { asked->sizes(c, r, s); });
    return s;
  };
  i.exec.fits = [=](const FitContext& c) { return room(opacity::Asked::kFirstEntries)([&](opacity::Asked::Room r) { return asked->fits(c, r); }); };
  i.exec.cpu = [=](const CpuContext& c) {
    const auto& view = *regions::FrameContext::from(c.frame).producers.view;
    const auto& steps = view.source->view->steps;
    const auto camera = view3d::surface_camera(steps[std::min<std::size_t>(asking->step, steps.size() - 1)], view.width, view.height, 0);
    std::memcpy(c.stream[Camera].data(), &camera, sizeof camera);
    room(room_of(c.sizes))([&](opacity::Asked::Room r) { asked->put(c, r, asking->step); });
  };
  i.exec.record = [=](RecordContext& c) {
    room(room_of(c.sizes))([&](opacity::Asked::Room r) -> void {
      const std::string& name = c.tmpl.name;
      if (name == "clear") return void(c.list.fill(c.pass, 0, c.sizes.slots[Words], 0));
      if (name == "read") {
        const auto bytes = [&](U use) { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + c.uses[use][0]].slot].bytes; };
        return void(c.list.copy(c.pass, 0, 0, std::min(bytes(0), bytes(1))));
      }
      if (name == "opacity.groups") return asked->record_groups(c, r);
      if (name == "opacity.answers") return asked->record_answers(c, r, 0);
      if (name == "opacity.report") return asked->record_report(c);
      if (name != "rays") return asked->record_begin(c, r, c.template_index);
      auto* e = c.open();
      if (!e) return;
      U wave = 0;
      for (U k = 0; k < c.template_index; ++k) wave += c.fragment->passes[k].name == "rays";
      const struct {
        Bytes seen, asks, words;
        U moment, wave, waves, first;
        Bytes scene;
      } push{e->address(c.uses[1][0]), e->address(c.uses[0][0]), e->address(c.uses[2][0]), asking->moment, wave, asking->waves, 0, e->handle(c.uses[3][0])};
      static_assert(sizeof push == opacity::check::push::check::gAsk::size);
      e->dispatch(c.pipelines[ask], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
      e->end();
    });
  };
  i.exec.judge = [](U, std::span<const std::span<const std::byte>> words) {
    Judgement j;
    opacity::Asked::judge(j, 0, words[0]);
    return j;
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kAsk, gpu::DeviceClass::VulkanCore, {kAsk}, &why)) << why;
}

class OpacityAlone : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions options = tk::options();
    options.rays = true;
    device = tk::open(options).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device && tk::required()) FAIL() << "no device";
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "what it is held against is drawn on Vulkan alone";
    if (!device->facts().rays.enabled) GTEST_SKIP() << "no rays";
    errors_ = device->errorCount();
  }
  void TearDown() override {
    if (!device) return;
    for (const gpu::Incident& i : device->errors(errors_).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
  }

  void prepare(Things& things, U steps) {
    const auto opened = things.open();
    ASSERT_TRUE(opened);
    workers_ = std::make_shared<SceneWorkers>(opened);
    ASSERT_TRUE(workers_->brought.shaders && workers_->brought.rows);
    Parts parts;
    parts.rays = true;
    engines_ = add_rows(*add_shaders(*make_registry(device->deviceClass(), parts), workers_->brought.shaders), workers_->brought.rows);
    const auto preset = make_preset("preview", *engines_, *device, [&](schema::PresetT& p) { shape(p, steps); });
    store_ = std::make_shared<view3d::TestStore>(*device);
    PackageSource source(workers_, {0}, engines_, preset, store_);
    described_ = source.describe(0, 0);
    ASSERT_TRUE(described_);
    ASSERT_EQ(described_->refusal, "");
    steps_ = steps;
    const regions::FrameContext& frame = *described_->contexts.at(0);
    rays::Casters::Choice choice;
    choice.seen = true, choice.kind = rays::Casters::Kind::Translucent;
    casters_ = rays::Casters::of(frame.description, U(scene::scene3_steps(*frame.description)), rays::kMoments, choice);
    ASSERT_TRUE(casters_);
    regions::Producers producers = frame.producers;
    producers.rays = std::make_shared<const rays::FrameData>(std::vector{casters_}, producers.view->residents(), [view = producers.view](U draw) {
      const auto& m = view->mesh(draw);
      return rays::FrameData::Mesh{m, m.place};
    });
    frame_ = std::make_shared<const regions::FrameContext>(frame.description, frame.settings, frame.resources, std::move(producers));
  }
  static void shape(schema::PresetT& p, U steps) { p.settings->output_width = kWide, p.settings->output_height = kHigh, p.settings->shutter_steps = steps, p.settings->shutter_angle = 360; }

  /// Both answers of step `ask->step`: what the view's fragments have, and the rays' words.
  void run(std::shared_ptr<Asking> ask) {
    ask->casters = casters_, ask->out.clear();
    graph::Registry r(*engines_);
    ASSERT_NO_FATAL_FAILURE(register_ask(r, workers_->brought.shaders, ask));
    std::string why;
    const auto registry = r.freeze(&why);
    ASSERT_TRUE(registry) << why;
    const auto preset = make_preset("preview", *registry, *device, [&](schema::PresetT& p) { shape(p, steps_); });
    const auto pipelines = begin_pipelines(*registry, *preset, *device);
    // The frame's own node, with all that it reads.
    graph::GraphBuilder b(*registry);
    const auto& nodes = described_->graph->nodes();
    std::map<U, graph::NodeRef> made;
    const std::function<graph::NodeRef(U)> again = [&](U k) -> graph::NodeRef {
      if (const auto had = made.find(k); had != made.end()) return had->second;
      auto inputs = nodes[k].inputs;
      for (auto& port : inputs)
        for (graph::Input& i : port)
          if (i.from == graph::Input::From::Node) i.node = again(i.node.index);
      return made[k] = b.again(nodes[k], nodes[k].params, std::move(inputs), nodes[k].place);
    };
    const auto at = std::ranges::find_if(nodes, [&](const graph::Node& n) { return n.kind->id == view3d::kThroughMaterials && n.params[2].u == ask->step; });
    ASSERT_NE(at, nodes.end()) << "the frame shows nothing see-through that wears a shader";
    const graph::NodeRef through = again(U(at - nodes.begin()));
    opacity::Inputs in = opacity::add_inputs(b, *frame_->description);
    b.picture(b.add(kAsk, {}, {{graph::Input::of(through)}, {graph::Input::of(rays::add_scene(b, *casters_))}, std::move(in.surfaces), std::move(in.rows), std::move(in.textures)}));
    auto built = b.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
    const graph::Canonical canonical = graph::canonical(*built.graph);
    const graph::Lowered lowered = graph::lower(canonical.shape, *preset, *registry);
    ASSERT_TRUE(lowered.plan) << lowered.error;
    graph::LocalResolver resolver(*device, device->derivedBudget());
    resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
    graph::LocalCapacityTable capacities;
    graph::InstanceContext ic;
    ic.graph = &*built.graph, ic.canonical = &canonical, ic.plan = lowered.plan.get(), ic.registry = registry, ic.preset = preset.get();
    ic.resolver = &resolver, ic.capacities = &capacities, ic.pipelines = pipelines, ic.device = device;
    ic.count_dispatches = true, ic.lifetime_fill = 0xA5A5A5A5u;
    ic.frame = frame_->context();
    for (int attempt = 0; attempt < 6; ++attempt) {
      const graph::Instantiated made_now = graph::instantiate(ic);
      ASSERT_TRUE(made_now.instance) << made_now.error;
      bool retry = false;
      ask->out.assign(4, {});
      for (U unit = 0; unit < made_now.instance->units.size() && !retry; ++unit) ASSERT_NO_FATAL_FAILURE(submit(*made_now.instance, unit, ic, capacities, retry, ask->out));
      if (retry) continue;
      ASSERT_FALSE(ask->out[3].empty()) << "nothing was read back";
      attempts_ = attempt + 1;
      return;
    }
    FAIL() << "its room is never enough";
  }
  static double lets(U word) { return std::exp2(-double(std::min(word, 1u << 30)) / (1 << 20)); }
  static U word(const Asking& a, U pixel) {
    U w;
    std::memcpy(&w, a.out[3].data() + 4 * pixel, 4);
    return w;
  }

  /// Every pixel whose fragments all cover it whole: what they let through together. How many, by how many fragments.
  std::map<U, U> check(const Asking& a, double off) {
    std::map<U, U> counted;
    const auto of = [&](U part, Bytes k, auto v) {
      std::memcpy(&v, a.out[part].data() + k * sizeof v, sizeof v);
      return v;
    };
    U wrong = 0;
    double most = 0;
    for (U p = 0; p < kWide * kHigh; ++p) {
      double through = 1;
      U n = 0;
      bool whole = true;
      std::string which;
      for (U at = of(0, p, U(0)); at && n < 64; ++n) {
        const Entry e = of(1, at - 1, Entry{});
        whole = whole && e.samples == 15 && e.pixel == (p % kWide | p / kWide << 16);
        const double covers = of(2, at - 1, Record{}).opacity();
        through *= 1 - covers, which += " " + std::to_string(e.triangle) + ": " + std::to_string(covers);
        at = e.next;
      }
      if (!whole) continue;
      const double is = lets(word(a, p)), away = std::abs(is - through);
      ++counted[n], most = std::max(most, away);
      if (away > off && wrong++ < 6) ADD_FAILURE() << "pixel " << p % kWide << ", " << p / kWide << ": rays go through " << is << ", and its " << n << " fragments let " << through << " through (triangle: opacity," << which << ")";
    }
    EXPECT_EQ(wrong, 0u);
    ::testing::Test::RecordProperty("most", std::to_string(most));
    std::printf("the most that a ray and a pixel are apart: %.6f\n", most);
    return counted;
  }

  static inline gpu::Device* device = nullptr;
  int attempts_ = 0;
  std::shared_ptr<const regions::FrameContext> frame_;

 private:
  static void submit(const graph::Instance& instance, U unit, const graph::InstanceContext& ic, graph::CapacityTable& capacities, bool& again, std::vector<std::vector<std::uint8_t>>& out) {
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
        if (const auto bytes = raw->readback(s); !bytes.empty()) out[u.slots[s].component].assign(reinterpret_cast<const std::uint8_t*>(bytes.data()), reinterpret_cast<const std::uint8_t*>(bytes.data()) + bytes.size());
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
    } catch (const gpu::SubmissionFailed& e) {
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

  std::shared_ptr<SceneWorkers> workers_;
  std::shared_ptr<const graph::RegistrySnapshot> engines_;
  std::shared_ptr<view3d::TestStore> store_;
  std::shared_ptr<const loop::Described> described_;
  std::shared_ptr<const rays::Casters> casters_;
  U steps_ = 1;
  std::uint64_t errors_ = 0;
};

TEST_F(OpacityAlone, IsWhatThePictureShows) {
  Things things;
  ASSERT_NO_FATAL_FAILURE(prepare(things, 1));
  const auto once = std::make_shared<Asking>();
  ASSERT_NO_FATAL_FAILURE(run(once));
  const auto counted = check(*once, 3e-3);
  U some = 0, several = 0;
  for (const auto& [n, pixels] : counted) (n == 1 ? some : several) += n ? pixels : 0;
  EXPECT_GT(some, 2000u);
  EXPECT_GT(several, 300u);  // one leaf behind another, and the box
  U cut = 0;
  frame_->description->scene3->each_draw([&](U, const scene::Draw3& d) { cut += d.inside_of && d.shader && d.translucent; });
  EXPECT_EQ(cut, 1u) << "the box has no cut face that wears its shader";

  // In waves, and from lists that are far too small at first: the same bits.
  const auto waves = std::make_shared<Asking>(), small = std::make_shared<Asking>();
  waves->waves = 3, small->entries = 100;
  ASSERT_NO_FATAL_FAILURE(run(waves));
  EXPECT_EQ(once->out[3], waves->out[3]);
  ASSERT_NO_FATAL_FAILURE(run(small));
  EXPECT_GT(attempts_, 1);
  EXPECT_EQ(once->out[3], small->out[3]);
}

TEST_F(OpacityAlone, IsOfItsMomentWhereThingsMove) {
  Things things;
  things.moves = true;
  ASSERT_NO_FATAL_FAILURE(prepare(things, 4));
  std::vector<std::vector<std::uint8_t>> all;
  for (const U step : {0u, 3u}) {
    SCOPED_TRACE("step " + std::to_string(step));
    const auto ask = std::make_shared<Asking>();
    ask->step = step, ask->moment = 2 * step + 1;
    ASSERT_NO_FATAL_FAILURE(run(ask));
    U some = 0;
    for (const auto& [n, pixels] : check(*ask, 3e-3)) some += n ? pixels : 0;
    EXPECT_GT(some, 2000u);
    all.push_back(ask->out[3]);
  }
  EXPECT_NE(all[0], all[1]);
}

TEST_F(OpacityAlone, ACopysOwnOpacityMultipliesItsShaders) {
  Things things;
  things.own = true;
  ASSERT_NO_FATAL_FAILURE(prepare(things, 1));
  const auto ask = std::make_shared<Asking>();
  ASSERT_NO_FATAL_FAILURE(run(ask));
  const auto& view = *frame_->producers.view;
  const auto camera = view3d::surface_camera(view.source->view->steps[0], view.width, view.height, 0);
  for (U k = 0; k < kRows; ++k) {
    // The pixel in which its middle lies.
    const auto at = place_of(k);
    double d[3], m[3][3];
    for (int r = 0; r < 3; ++r) d[r] = at[std::size_t(r)] - view.source->scene3->origin[std::size_t(r)] - camera.origin[r], m[r][0] = camera.ahead[r], m[r][1] = camera.across[r], m[r][2] = camera.down[r];
    const auto det = [](const double (&a)[3][3]) { return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]); };
    double x[3];
    for (int c = 0; c < 3; ++c) {
      double q[3][3];
      for (int r = 0; r < 3; ++r)
        for (int s = 0; s < 3; ++s) q[r][s] = s == c ? d[r] : m[r][s];
      x[c] = det(q) / det(m);
    }
    const U px = U(x[1] / x[0]), py = U(x[2] / x[0]);
    ASSERT_TRUE(px < kWide && py < kHigh);
    EXPECT_NEAR(1 - lets(word(*ask, py * kWide + px)), own_of(k) * share_of(k) * (0.4 + 0.6 * base_of(k)), 1e-3) << "row " << k;
  }
}

}  // namespace
}  // namespace palladion::render::source::test
