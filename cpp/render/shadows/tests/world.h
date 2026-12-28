// A frame's soft shadows through the graph, drawn by nothing yet: the view's surfaces, the scene for rays, how much of each
// lamp arrives, and shaders/shadows/check.slang, which gives both that and the same asked with many rays. For the tests
// and measurements of shadows.h, on the trace device or a GPU.
#pragma once
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../src/frame.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/rays/parts.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shadows_check_shaders.h"
#include "scratch.h"
#include "some.h"
#include "store.h"

namespace palladion::render::shadows::test {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;

struct Seen {
  float picture[4], exact[4], arrives[4], arrived[4];
};
struct Looks {
  float fill[3];
  U exact;
  float behind[3];
  U draws;
  float light[8][4];
};
struct CheckPush {
  A frame, looks, seen, others, rest[2];
  U where, room, alone_room, at;
  A glass, scene, k, s, more, first[2], many;
};
static_assert(sizeof(CheckPush) <= 128 && sizeof(CheckPush) == check::push::check::gCheck::size);
inline constexpr char kCheck[] = "check.lamp_shares";
inline constexpr U kBand = 16;            // rows to a dispatch of many rays
inline constexpr U kMostRays = 1u << 22;  // and rays of one lamp or more: a dispatch that takes a second takes the card from everyone

/// Whether rays are asked about glass, and what of the frame moves meanwhile: which of the kernels.
struct Variant {
  view3d::Takes taken;
  Movers m;
  U index() const { return U(!taken.words.empty()) + 2 * U(m.any); }
};

/// What a frame is asked for beside its shares.
struct Ask {
  U width = 1920, height = 1080;
  U exact = 0;       // rays a surface to compare with; 0: none
  bool read = true;  // whether anything is computed and read back beside the shares
  U step = 0;
  bool whole = false;
  Rays rays = kRays[0];
  U node = 0;        // which of view3d::share_nodes the check looks at
  std::optional<U> from;  // the step of a first view, asked whole, that this one takes its light from
  std::vector<LightPlace> places;  // and which places are told theirs (engine.placed_light), with room at first for so many
  U expected = 0;
  std::shared_ptr<Left> left = std::make_shared<Left>();  // with any: the view is asked whole, and then goes on from that where some are left
  bool changes = false;  // whether what each lamp's share goes through within the shutter is read, too (engine.lamp_changes)
};
inline constexpr char kCheckPlaces[] = "check.places";

/// Where the check's node, one of view3d::share_nodes, is among scenes_of's: of many lamps those are fewer.
inline U scenes_at(const scene::FrameDescription& d, U node) {
  if (!view3d::many_lamps(*d.scene3)) return node;
  const U lamp = view3d::share_nodes(*d.scene3).at(node)[0];
  const auto sets = view3d::share_nodes(*d.scene3, 64);
  return U(std::ranges::find_if(sets, [&](const auto& s) { return std::ranges::find(s, lamp) != s.end(); }) - sets.begin());
}

inline Variant variant(const Ask& ask, const scene::FrameDescription& d, std::size_t scenes) {
  bool opaque = false;
  const auto in_way = view3d::share_casters(*d.scene3, view3d::share_nodes(*d.scene3).at(ask.node));
  d.scene3->each_draw([&](U k, const scene::Draw3& w) { opaque |= rays::Casters::blocks(w) && (in_way.empty() || in_way[k]) && !w.translucent && !scene::has_holes(w); });
  return {scenes == 2 || (scenes && !opaque) ? taken_by(*d.scene3) : view3d::Takes{}, ask.whole ? movers(d, ask.step) : Movers{}};
}

inline void register_check(Registry& r, std::shared_ptr<const Ask> ask) {
  NodeKind k;
  k.id = kCheck;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Ingest;
  PortDecl surfaces, scene, shares;
  surfaces.name = "surfaces", scene.name = "scene", scene.structure = Structure::Records;
  scene.list = true, shares.name = "shares", shares.list = true;
  PortDecl placed;
  placed.name = "placed", placed.structure = Structure::Records, placed.list = true;
  PortDecl changes;
  changes.name = "changes", changes.list = true;
  k.inputs = {surfaces, scene, shares, placed, changes};
  ParamDecl nonce;
  nonce.name = "nonce";
  nonce.type = ParamType::U32;
  k.params = {nonce};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  std::string why;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "seen", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({"check.seen", {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = kCheck, i.id = "check";
  i.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile};
  i.forms = {"check.seen", "", {{view3d::kSurfacesForm}, {rays::kSceneForm}, {kLampSharesForm, view3d::kManySharesForm}, {kPlacedLightForm}, {kLampChangesForm}}};
  i.exec.modules = {check::check(), check::check_glass(), check::check_moves(), check::check_glass_moves()};
  for (const auto& m : i.exec.modules) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{m, "csCheck", "check"});
  i.exec.plan = [](std::span<const NodeShape> n, const PlanContext& pc) {
    using enum gpu::Access;
    constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
    Fragment f;
    f.cpu = true;
    f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"looks", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"seen"}};
    PassTemplate p, q;
    p.name = "check";
    p.uses = {{SlotRef::own(0), Read, cs}, {SlotRef::own(1), Read, cs}, {SlotRef::own(2), Write, cs}};
    for (U k = 0; k < 4; ++k) p.uses.push_back({SlotRef::input(0, 0, k), Read, cs});
    for (U e = 0; e < n[0].inputs[2].size(); ++e)
      for (U k = 0; k < (n[0].inputs[2][e].form == view3d::kManySharesForm ? 3 : 2); ++k) p.uses.push_back({SlotRef::input(2, std::int32_t(e), k), Read, cs});
    for (U k = 0; k < n[0].inputs[1].size(); ++k) p.uses.push_back({SlotRef::input(1, std::int32_t(k)), Read, cs});
    if (rays::parts::held(pc.device_class)) p.cost = Cost{Cost::Fs::fs(20'000'000'000), {}, {}, 4096};  // not what it takes
    q.name = "back", q.kind = gpu::PassKind::Copy;
    q.uses = {{SlotRef::own(2), Read, copy}, {SlotRef::output(), Write, copy}};
    f.passes = {p, q};
    if (!n[0].inputs[4].empty()) {  // or places, or these
      f.slots.push_back({"changes", gpu::SlotKind::Bytes, gpu::Memory::Readback});
      for (U e = 0; e < n[0].inputs[4].size(); ++e) {
        q.name = "changes", q.uses = {{SlotRef::input(4, std::int32_t(e), 0), Read, copy}, {SlotRef::own(3), Write, copy}};
        f.passes.push_back(q);
      }
    }
    if (n[0].inputs[3].empty()) return f;
    f.slots.push_back({"placed", gpu::SlotKind::Bytes, gpu::Memory::Readback});
    for (U e = 0; e < n[0].inputs[3].size(); ++e) {
      q.name = "placed", q.uses = {{SlotRef::input(3, std::int32_t(e)), Read, copy}, {SlotRef::own(3), Write, copy}};
      f.passes.push_back(q);
    }
    return f;
  };
  const auto bytes = [ask](U width, U height) { return ask->read ? A(width) * height * sizeof(Seen) : A(64); };
  i.exec.outputs = [bytes](const SizeContext& c) { return std::vector<std::vector<A>>{{bytes(c.width, c.height)}}; };
  i.exec.sizes = [bytes, ask](const SizeContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    const A draws = f.description->scene3->draw_count, chunks = view3d::chunk_draws(*f.producers.view).size();
    const Variant v = variant(*ask, *f.description, c.nodes[0]->inputs.at(1).size());
    Sizes s;
    s.slots = {sizeof(Frame) + after_bytes(v.taken, v.m, chunks) + insides_bytes(U(draws)) + (4 * chunks + 15) / 16 * 16, sizeof(Looks) + 16 * draws + 4 * chunks, bytes(c.width, c.height)};
    if (const auto& placed = c.nodes[0]->inputs.at(3); !placed.empty()) s.slots.push_back(8 * ask->places.size() * placed.size());
    if (const auto& changes = c.nodes[0]->inputs.at(4); !changes.empty()) s.slots.push_back(A(8) * c.width * c.height * changes.size());
    return s;
  };
  i.exec.cpu = [ask](const CpuContext& c) {
    const auto& frame = regions::FrameContext::from(c.frame);
    const auto& d = *frame.description;
    const std::vector<U> lamps = view3d::share_nodes(*d.scene3).at(ask->node);
    Frame f{};
    f.camera = view3d::surface_camera(d.view->steps[std::min<std::size_t>(ask->step, d.view->steps.size() - 1)], ask->width, ask->height);
    put_lamps(d, {lamps, ask->step, ask->whole}, f);
    const Variant v = variant(*ask, d, c.nodes[0]->inputs.at(1).size());
    const auto chunks = view3d::chunk_draws(*frame.producers.view);
    std::ranges::fill(f.glass_lo, -1e30f), std::ranges::fill(f.glass_hi, 1e30f);  // asked everywhere: it is what the box is checked by
    const std::size_t scenes = c.nodes[0]->inputs.at(1).size();
    f.solid = scenes == 2 || (scenes && v.taken.words.empty());
    std::size_t more = put_after(d, frame.producers.view.get(), ask->step, v.taken, v.m, chunks, nullptr, f, c.stream[0].data());
    if (const auto in = insides(*d.scene3, lamps); !in.empty()) {
      f.insides = U(sizeof f + more);
      std::memset(c.stream[0].data() + f.insides, 0, insides_bytes(d.scene3->draw_count));
      put_insides(in, c.stream[0].data() + f.insides);
      more += insides_bytes(d.scene3->draw_count);
    }
    if (const auto lights = lights_of(*d.scene3, lamps, chunks); !lights.empty()) {
      f.reach = U(sizeof f + more);
      std::memcpy(c.stream[0].data() + f.reach, lights.data(), 4 * lights.size());
    }
    std::memcpy(c.stream[0].data(), &f, sizeof f);
    Looks l{};
    const double exposure = 1 / (1.2 * std::exp2(double(d.view->exposure_ev100)));
    const auto& fill = d.scene3->fill.at(ask->step).color;
    const auto& sky = d.scene3->sky.at(ask->step).overhead;
    for (int k = 0; k < 3; ++k) l.fill[k] = float((fill[k] + sky[k]) * exposure), l.behind[k] = d.view->background[k];
    l.exact = ask->exact, l.draws = d.scene3->draw_count;
    for (std::size_t j = 0; j < lamps.size() && j < 8; ++j) {
      const auto& lamp = d.scene3->lamps[lamps[j]];
      const auto& v = lamp.value.at(ask->step);
      const double area = lamp.kind == schema::LightKind::Rectangle ? double(lamp.width) * lamp.height * M_PI * (lamp.two_sided ? 2 : 1) : lamp.kind == schema::LightKind::Ball ? 4 * M_PI : 1;
      for (int k = 0; k < 3; ++k) l.light[j][k] = float(v.color[k] * v.strength * exposure / area);
    }
    std::byte* to = c.stream[1].data();
    std::memcpy(to, &l, sizeof l), to += sizeof l;
    d.scene3->each_draw([&](U, const scene::Draw3& w) { std::memcpy(to, w.material.base_color.data(), 16), to += 16; });
    std::memcpy(to, chunks.data(), chunks.size() * 4);
  };
  i.exec.record = [ask](RecordContext& c) {
    if (c.template_index == 1) return void(c.list.copy(c.pass, 0, 0, c.sizes.slots[2]));
    if (c.template_index && !c.nodes[0]->inputs.at(4).empty())
      return void(c.list.copy(c.pass, 0, A(8) * c.width * c.height * (c.template_index - 2), A(8) * c.width * c.height, 0, c.width * 8));
    if (c.template_index) {
      const A all = 8 * ask->places.size(), there = c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse].slot].bytes;  // fewer at first
      return void(c.list.copy(c.pass, 0, all * (c.template_index - 2), std::min(all, there)));
    }
    auto* e = c.open();
    if (!e) return;
    const auto& d = *regions::FrameContext::from(c.frame).description;
    const auto in = [&](U component) { return c.uses[3 + component][0]; };
    CheckPush p{};
    p.k = e->handle(in(view3d::SurfacesK)), p.s = e->handle(in(view3d::SurfacesS)), p.more = e->handle(in(view3d::SurfacesMore));
    p.others = e->address(in(view3d::SurfacesRest));
    const bool many = view3d::many_lamps(*d.scene3);
    const std::size_t at = 3 + 4 + (many ? 0 : 2 * ask->node), scenes = c.nodes[0]->inputs.at(1).size();
    p.first[0] = p.first[1] = p.many = e->handle(c.uses[at][0]), p.rest[0] = p.rest[1] = e->address(c.uses[at + 1][0]);
    const std::vector<U> asked = view3d::share_nodes(*d.scene3).at(ask->node);
    const std::size_t lamps_here = asked.size();
    for (U j = 0; j < lamps_here; ++j) p.where |= (many ? asked[j] : j + 1) << 8 * j;  // by the place in the node, which the kernel counts by
    if (many) p.rest[1] = e->address(c.uses[at + 2][0]), p.where |= 1u << 31;
    const auto bytes = [&](std::size_t use) { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes; };
    p.room = U(bytes(at + 1) / (many ? 8 : 4));
    if (many) p.alone_room = U((bytes(at + 2) - view3d::ManyPlaces::of(c.width, c.height).alone) / view3d::kManyAloneBytes);
    p.frame = e->address(c.uses[0][0]), p.looks = e->address(c.uses[1][0]), p.seen = e->address(c.uses[2][0]);
    if (scenes) p.scene = e->handle(c.uses[c.uses.size() - scenes][0]), p.glass = e->handle(c.uses.back()[0]);
    if (ask->read) {
      const U rows = ask->exact ? kBand : c.height, lamps = U(lamps_here);
      const U columns = ask->exact ? std::max(kMostRays / (rows * ask->exact * lamps), 8u) / 8 * 8 : c.width;
      gpu::Pipeline* pipeline = c.pipelines[variant(*ask, d, c.nodes[0]->inputs.at(1).size()).index()];
      for (U row = 0; row < c.height; row += rows)
        for (U column = 0; column < c.width; column += columns) {
          p.at = column | row << 16;
          e->dispatch(pipeline, &p, sizeof p, (std::min(columns, c.width - column) + 7) / 8, (rows + 7) / 8);
        }
    }
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer(kCheck, cls, {"check"}, &why)) << why;

  NodeKind given;
  given.id = kCheckPlaces, given.stage = Stage::Data;
  given.params = {nonce};
  given.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
  ASSERT_TRUE(r.add_kind(std::move(given), &why)) << why;
  Implementation g;
  g.kind = kCheckPlaces, g.id = "given", g.classes = {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}, g.forms = {kLightPlacesForm, "", {}};
  g.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"given", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "given", p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes = {p};
    return f;
  };
  const auto size = [ask] { return A(sizeof(LightPlacesHead) + sizeof(LightPlace) * ask->places.size()); };
  g.exec.outputs = [size](const SizeContext&) { return std::vector<std::vector<A>>{{size()}}; };
  g.exec.sizes = [size](const SizeContext&) {
    Sizes s;
    s.slots = {size()};
    return s;
  };
  g.exec.cpu = [ask](const CpuContext& c) {
    const U n = U(ask->places.size());
    const LightPlacesHead head{{std::min((n + 63) / 64, 1024u), (n + 65535) / 65536, 1}, n, {}};
    std::memcpy(c.stream[0].data(), &head, sizeof head), std::memcpy(c.stream[0].data() + sizeof head, ask->places.data(), n * sizeof(LightPlace));
  };
  g.exec.record = [size](RecordContext& c) { c.list.copy(c.pass, 0, 0, size()); };
  ASSERT_TRUE(r.add_implementation(std::move(g), &why)) << why;
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) ASSERT_TRUE(r.prefer(kCheckPlaces, cls, {"given"}, &why)) << why;
}

/// A device with what stays on it from frame to frame: the pipelines, the meshes and what is learned.
struct World {
  gpu::Device& d;
  std::shared_ptr<Ask> ask = std::make_shared<Ask>();
  std::shared_ptr<const RegistrySnapshot> registry;
  std::shared_ptr<const Pipelines> pipelines;
  view3d::TestStore store;
  LocalResolver resolver;
  LocalCapacityTable capacities;
  std::optional<ResolvedPreset> preset;
  std::shared_ptr<const schema::PresetSettingsT> settings;
  std::function<void(InstanceContext&)> change;  // of a frame's context
  std::function<void(Registry&)> more;           // what else the registry holds
  /// Of the last frame.
  std::vector<Seen> seen;
  std::vector<std::vector<float>> placed;  // of each of Ask::places, by lamp
  std::vector<U> changed;                  // of each pixel's first surface two words, one node's after another's
  U attempts = 0;
  std::vector<std::pair<std::string, A>> times;     // each pass's name and nanoseconds, where they were timed
  std::map<std::string, std::vector<U>> reports;    // the head of each node's list of those that ask for themselves

  explicit World(gpu::Device& device) : d(device), store(device), resolver(device, device.derivedBudget()) {}
  void open(U steps = 1) {
    Registry r;
    register_today_kinds(r);
    exprnodes::register_kind(r);
    exprnodes::register_tape(r);
    register_engine_forms(r);
    register_graph_tuning(r);
    view3d::register_surfaces_kind(r);
    view3d::register_surfaces(r);
    view3d::register_lit_kind(r);
    rays::register_rays(r);
    register_shadows(r);
    ASSERT_NO_FATAL_FAILURE(register_check(r, ask));
    register_some_kept(r, ask->left);
    if (more) more(r);
    std::string why;
    registry = r.freeze(&why);
    ASSERT_TRUE(registry) << why;
    auto p = builtin_preset("preview", *registry);
    ASSERT_TRUE(p);
    p->settings->shutter_steps = steps;
    p->settings->shutter_angle = steps > 1 ? 180 : p->settings->shutter_angle;
    p->settings->output_width = ask->width, p->settings->output_height = ask->height;
    p->settings->samples_3d = 4;
    for (auto& line : p->class_preferences)
      if (line->node == kLampSharesKind || line->node == kLampSharesFromFirst) line->implementations = {group_of(ask->rays)};
    settings = std::make_shared<const schema::PresetSettingsT>(*p->settings);
    preset = resolve_preset(*p, *registry, d.deviceClass(), d.facts(), &why);
    ASSERT_TRUE(preset) << why;
    pipelines = Pipelines::begin(*registry, d, nullptr, &why, 0);
    ASSERT_TRUE(pipelines) << why;
  }

  void frame(const std::shared_ptr<const scene::FrameDescription>& desc, const regions::ResourceFn& resources,
             std::shared_ptr<const exprnodes::Package> formulas) {
    times.clear(), reports.clear(), seen.clear(), placed.clear(), changed.clear();
    ASSERT_TRUE(casts(*desc));
    rays::Casters::Choice choice;
    choice.bytes = [&](const ir::Hash& mesh) { return resources(mesh).size(); };
    choice.between = ask->whole;
    const auto found = scenes_of(desc, U(scene::scene3_steps(*desc)), choice);
    std::vector<std::shared_ptr<const rays::Casters>> casters;
    for (const auto& s : found)
      for (const auto& c : s.all())
        if (std::ranges::find(casters, c) == casters.end()) casters.push_back(c);
    ASSERT_FALSE(casters.empty());
    GraphBuilder b(*registry);
    const std::vector<Input> products = formula_surfaces(b, *desc->scene3);
    const auto seen_at = [&](U step) {
      return b.add(view3d::kSurfaces, {Value::of(desc->view->hash), Value::of(desc->scene3->hash), Value::u32(step)}, {products});
    };
    const auto surfaces = seen_at(ask->step);
    std::vector<CastScenes> scenes;
    for (const auto& s : found) scenes.push_back(add_scenes(b, s));
    std::vector<Input> asked;
    const U among = scenes_at(*desc, ask->node);
    for (const auto& n : {scenes.at(among).opaque, scenes.at(among).translucent})
      if (n) asked.push_back(Input::of(*n));
    std::vector<Input> shares;
    const auto was = ask->from ? seen_at(*ask->from) : surfaces;
    auto made = add_shares(b, *desc, was, scenes, ask->from.value_or(ask->step), ask->whole || ask->from);
    if (ask->from) made = add_shares_from_first(b, *desc, surfaces, ask->step, was, made, *ask->from, scenes);
    if (ask->left->any()) {
      std::vector<Input> whole;
      for (const NodeRef n : made) whole.push_back(Input::of(n));
      made = add_shares(b, *desc, surfaces, scenes, ask->step, ask->whole, 1, b.add(kSomeKept, {}, {{Input::of(surfaces)}, whole}));
    }
    for (const NodeRef n : made) shares.push_back(Input::of(n));
    std::vector<Input> placed_light;
    if (!ask->places.empty())
      for (const NodeRef n : add_placed_light(b, *desc, b.add(kCheckPlaces, {Value::u32(0)}, {}), scenes, ask->step, ask->whole, ask->expected)) placed_light.push_back(Input::of(n));
    std::vector<Input> changes;
    if (ask->changes)
      for (const NodeRef n : add_changes(b, *desc, surfaces, made, scenes, ask->step)) changes.push_back(Input::of(n));
    b.picture(b.add(kCheck, {Value::u32(0)}, {{Input::of(surfaces)}, asked, shares, placed_light, changes}));
    drawn(b, desc, resources, std::move(formulas), casters);
  }
  /// A graph of a frame, its picture being one of `Seen`s.
  void drawn(GraphBuilder& b, const std::shared_ptr<const scene::FrameDescription>& desc, const regions::ResourceFn& resources,
             std::shared_ptr<const exprnodes::Package> formulas, const std::vector<std::shared_ptr<const rays::Casters>>& casters) {
    auto built = b.build();
    ASSERT_TRUE(built.graph) << built.errors.at(0).to_string();
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry);
    ASSERT_TRUE(lowered.plan) << lowered.error;

    regions::Producers producers;
    const auto view = std::make_shared<const view3d::FrameData>(desc, *settings, resources, store);
    producers.view = view;
    producers.expressions = exprnodes::FrameData::make(*desc, std::move(formulas));
    producers.rays = std::make_shared<const rays::FrameData>(casters, view->residents(), [&](U draw) {
      const auto& m = view->mesh(draw);
      return rays::FrameData::Mesh{m, m.place};
    });
    const regions::FrameContext data(desc, *settings, resources, producers);
    InstanceContext ctx;
    ctx.graph = &*built.graph, ctx.canonical = &canon, ctx.plan = lowered.plan.get();
    ctx.registry = registry, ctx.preset = &*preset, ctx.resolver = &resolver, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = &d, ctx.frame = data.context();
    if (change) change(ctx);
    Instantiated inst = instantiate(ctx);
    for (attempts = 1;; ++attempts) {
      ASSERT_TRUE(inst.instance) << inst.error;
      ASSERT_LT(attempts, 6u);
      Instance made = std::move(*inst.instance);
      std::vector<UnitOutcome> outcomes;
      ASSERT_NO_FATAL_FAILURE(run(made, ctx, outcomes));
      bool again = false;
      for (const UnitOutcome& u : outcomes) again |= cutoff(u).has_value();
      if (!again) break;
      for (const UnitOutcome& u : outcomes)
        for (const SegmentOutcome& s : u)
          for (const auto& [c, demand] : s.verdict.demands) capacities.learn(made.capacities[c], demand);
      times.clear();
      inst = instantiate(ctx);  // a retry would keep what the first attempt made, which lies in a frame that is gone here
    }
    if (ask->changes) changed = told;
    const std::size_t n = ask->places.size(), lamps = casting_lamps(*desc->scene3).size();
    for (std::size_t i = 0; i < n; ++i) {
      auto& to = placed.emplace_back();
      for (std::size_t j = 0; j < lamps; ++j) to.push_back(float(told.at(2 * (j / kNodeLamps * n + i) + j % kNodeLamps / 2) >> (16 * (j % kNodeLamps & 1)) & 0xffff) / 65535);
    }
  }

 private:
  std::vector<U> told;  // the placed light as it came
  void run(const Instance& inst, InstanceContext& ctx, std::vector<UnitOutcome>& outcomes) {
    std::string why;
    std::vector<std::uint8_t> bad(inst.units.size());
    for (U n = 0; n < inst.units.size(); ++n) {
      const Unit& unit = inst.units[n];
      outcomes.emplace_back(unit.graph.segments.size());
      if (std::ranges::any_of(unit.after, [&](U v) { return bad[v] != 0; })) {  // what it reads was not made
        for (SegmentOutcome& s : outcomes.back()) s.submitted = false;
        bad[n] = 1;
        continue;
      }
      auto a = view3d::testing::serial_admit(d, unit.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      ASSERT_TRUE(prepare(inst, n, *a.frame, ctx, &why)) << why;
      auto rec = d.record(a.frame, unit.graph, unit.bindings, unit.labels);
      ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
      ASSERT_TRUE(record(inst, n, *rec, d, ctx, &why)) << why;
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent& event) {
        SegmentOutcome& o = outcomes[n][event.segment()];
        if (event.completion().outcome != gpu::Outcome::Completed) return;  // the wait says why
        if (!unit.judged.empty()) o.verdict = judge(inst, n, event.segment(), *raw);
        if (o.verdict.reject) event.reject("to be made again");
        for (U s = 0; s < unit.slots.size(); ++s) {
          const SlotSite& site = unit.slots[s];
          if (unit.graph.slots[s].memory != gpu::Memory::Readback || unit.graph.slots[s].kind != gpu::SlotKind::Bytes) continue;
          const auto bytes = raw->readback(s);
          if (bytes.empty()) continue;
          if (site.role == SlotSite::Role::Product) {
            if (!ask->read) continue;
            seen.resize(bytes.size() / sizeof(Seen));
            std::memcpy(seen.data(), bytes.data(), seen.size() * sizeof(Seen));
          } else if (site.role == SlotSite::Role::Own && inst.works[site.index].implementation == "check") {
            told.resize(bytes.size() / 4), std::memcpy(told.data(), bytes.data(), told.size() * 4);
          } else if (site.role == SlotSite::Role::Own) {
            auto& to = reports[inst.works[site.index].implementation + "." + std::to_string(site.index)];
            to.resize(bytes.size() / 4);
            std::memcpy(to.data(), bytes.data(), to.size() * 4);
          }
        }
      });
      std::vector<gpu::SegmentRef> segs;
      for (U s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
      const auto serial = d.submit(segs);
      ASSERT_NE(serial, 0u) << rec->refusal();
      gpu::Outcome outcome = gpu::Outcome::Completed;
      std::string what;
      try {
        (void)d.wait(serial);
      } catch (const gpu::SubmissionFailed& e) {  // a rejected segment's too
        outcome = e.outcome, what = e.what();
      }
      for (SegmentOutcome& s : outcomes.back()) {
        s.outcome = outcome;
        if (s.verdict.retry) bad[n] = 1;
      }
      if (!bad[n]) ASSERT_EQ(outcome, gpu::Outcome::Completed) << what;
      if (outcome == gpu::Outcome::Completed && (ctx.time_each_dispatch || ctx.time_each_pass)) read_times(unit, *rec);
      a.frame->release();
      d.reclaim();
    }
  }
  void read_times(const Unit& unit, gpu::Recording& rec) {
    std::optional<U> open;
    std::string name;
    for (U p = 0; p < unit.passes.size(); ++p) {
      if (unit.passes[p].kind != PassSite::Kind::Timestamp) {
        if (open && unit.passes[p].kind == PassSite::Kind::Work) name = unit.labels.passes.at(p);
      } else if (!open) {
        open = p;
      } else {
        const auto from = rec.timestamp(*open), to = rec.timestamp(p);
        ASSERT_TRUE(from && to && *from != gpu::kTimestampNotYet && *to != gpu::kTimestampNotYet && *from <= *to);
        times.push_back({name, *to - *from});
        open.reset();
      }
    }
  }
};

}  // namespace palladion::render::shadows::test
