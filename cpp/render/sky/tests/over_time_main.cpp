// pld-light-over-time (study 16, a trial): the points that a film's frames show, and how much light arrives at the same
// points of the same things some frames later, by many rays.
//
//   pld-light-over-time PACKAGE OUT EVERY [LATER,LATER...] [FIRST-LAST]
//       Of one frame in EVERY: some blocks of 8 x 8 pixels, their first surfaces; and for each LATER (frames, 0 among them) the
//       light there. OUT.json has a line a frame, OUT.bin the records one after another (Kept, little endian).
//   PLD_SIZE=WxH, PLD_ACROSS=pixels between the blocks, PLD_RAYS=lamps',round's.
#include <cmath>
#include <fstream>
#include <iostream>
#include <map>

#include "../../shadows/src/frame.h"
#include "../src/frame.h"
#include "palladion/ir/container.h"
#include "palladion/render/light/lamps.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "world.h"

namespace palladion::render::sky::test {
namespace {
std::vector<std::string> args;

struct SeenAt { float at[3]; U triangle; float flat[3], depth, normal[3]; U word; float px[2], side, off; U colour[2], gloss[2]; };
struct Point { float at[3], off, flat[3], side, normal[3]; U used; float base[3], metal, rough; U faceless; float pad[2]; };
struct Light { U lamps[2], round[2]; float px[2]; U seen, open, colour[2], gloss[2], sharp[2], pad[2]; };
static_assert(sizeof(SeenAt) == 80 && sizeof(Point) == 80 && sizeof(Light) == 64);
struct StudyFrame {
  view3d::SurfaceCamera camera;
  float x[4], y[4], ahead[4];
  view3d::AroundLight round;
  U lamps, rays, round_rays, points, block[2], blocks[2], across, has_round;
  float reach;
  U mask;
  shadows::CastLamp cast[8];
  light::LampRecord lamp[8];
  float casts[8];
  shadows::CastPoint point[2][shadows::kPoints];
  float way[256][4];
};
struct StudyPush { A study, seen, points, light, lamp_scene, sky_scene, k, s, more, others, ow, radiance; U from, scenes; };
static_assert(sizeof(StudyPush) == check::push::study_light::g::size);

struct Ask {
  bool light = false;  // else points
  U width = 1920, height = 1080, across = 48, block[2] = {0, 0}, blocks[2] = {0, 0}, rays = 64, round_rays = 64, nonce = 0;
  bool lamp_scene = false, sky_scene = false;
  std::vector<Point> points;
  std::vector<std::uint8_t> got;
  StudyFrame frame;  // what it was asked with
  std::vector<U> chunks;
};
constexpr char kStudy[] = "study.light", kStudyForm[] = "study.words";
constexpr U kGroup = 1u << 13;  // points to a dispatch

void register_study(Registry& r, std::shared_ptr<Ask> ask) {
  NodeKind k;
  k.id = kStudy, k.stage = Stage::Frame, k.conversion = Conversion::Composite;
  PortDecl surfaces, scene, picture;
  surfaces.name = "surfaces", surfaces.list = true, surfaces.optional = true, scene.name = "scene", scene.structure = Structure::Records, scene.list = true, scene.optional = true;
  picture.name = "view", picture.domain = Domain::BackdropTriple, picture.structure = Structure::PerSample, picture.coverage = Coverage::TripleW;
  Raster places;
  places.grid = Grid::frame(), places.pattern = 0;
  picture.raster = places;
  k.inputs = {surfaces, scene, picture};
  ParamDecl nonce;
  nonce.name = "nonce", nonce.type = ParamType::U32;
  k.params = {nonce};
  Raster raster;
  raster.grid = Grid::frame();
  k.output = fixed({Domain::DisplayLinear, Structure::PerPixel, Coverage::None, raster});
  std::string why;
  ASSERT_TRUE(r.add_kind(std::move(k), &why)) << why;
  Component c;
  c.name = "words", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 4, c.memory = gpu::Memory::Readback;
  ASSERT_TRUE(r.add_form({kStudyForm, {c}, ""}, &why)) << why;
  Implementation i;
  i.kind = kStudy, i.id = "study", i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kStudyForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {rays::kSceneForm}, {graph::kStoredView}}};
  i.exec.modules = {check::study_light()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csPoints", "study"}, gpu::ComputePipelineDesc{i.exec.modules[0], "csLight", "study"}};
  i.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) {
    using enum gpu::Access;
    constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
    Fragment f;
    f.cpu = true;
    f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"points", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"found"}};
    PassTemplate p, q;
    p.name = "study";
    p.uses = {{SlotRef::own(0), Read, cs}, {SlotRef::own(1), Read, cs}, {SlotRef::own(2), Write, cs}};
    for (U e = 0; e < n[0].inputs[1].size(); ++e) p.uses.push_back({SlotRef::input(1, std::int32_t(e)), Read, cs});
    if (!n[0].inputs[0].empty())
      for (U k = 0; k < 4; ++k) p.uses.push_back({SlotRef::input(0, 0, k), Read, cs});
    for (U k = 0; k < 2; ++k) p.uses.push_back({SlotRef::input(2, 0, k), Read, cs});
    q.name = "back", q.kind = gpu::PassKind::Copy;
    q.uses = {{SlotRef::own(2), Read, copy}, {SlotRef::output(), Write, copy}};
    f.passes = {p, q};
    return f;
  };
  const auto bytes = [ask] { return ask->light ? A(std::max<std::size_t>(ask->points.size(), 1)) * sizeof(Light) : A(ask->blocks[0]) * ask->blocks[1] * 64 * sizeof(SeenAt); };
  i.exec.outputs = [bytes](const SizeContext&) { return std::vector<std::vector<A>>{{bytes()}}; };
  i.exec.sizes = [bytes, ask](const SizeContext&) {
    Sizes s;
    s.slots = {sizeof(StudyFrame), std::max<A>(ask->light ? ask->points.size() * sizeof(Point) : 0, 16), bytes()};
    return s;
  };
  i.exec.cpu = [ask](const CpuContext& c) {
    const auto& frame = regions::FrameContext::from(c.frame);
    const auto& d = *frame.description;
    const auto& view = *frame.producers.view;
    auto owned = std::make_unique<StudyFrame>();
    StudyFrame& f = *owned;
    f.camera = view3d::surface_camera(d.view->steps.at(0), ask->width, ask->height);
    const KeyPlace place = place_of(f.camera);
    std::ranges::copy(place.x, f.x), std::ranges::copy(place.y, f.y), std::ranges::copy(place.ahead, f.ahead);
    f.has_round = !view.view3d.around.empty();
    if (f.has_round) f.round = view.view3d.around.at(0);
    f.reach = d.around ? d.around->reach : 1.2f;
    const auto& step = view.view3d.steps.at(0);
    f.lamps = std::min(view.view3d.lights, 8u);
    for (U l = 0; l < f.lamps; ++l) {
      const auto& dir = step.lightDir[l];
      const auto& e = step.lightE[l];
      const scene::Lamp& of = d.scene3->lamps[l];
      f.lamp[l] = of.kind == schema::LightKind::Rectangle ? light::rectangle(of.value.at(0).place, of.width, of.height, of.two_sided, {e[0], e[1], e[2]}, 1, 1)
                                                          : light::directional({dir[0], dir[1], dir[2]}, {e[0], e[1], e[2]}, 1, of.angular_size, 1);
      f.cast[l] = shadows::cast_lamp(of, 0);
      f.casts[l] = of.casts_shadows ? 1.f : 0.f;
    }
    f.rays = ask->rays, f.round_rays = ask->round_rays, f.points = U(ask->points.size());
    std::ranges::copy(ask->block, f.block), std::ranges::copy(ask->blocks, f.blocks), f.across = ask->across;
    f.mask = 255;
    auto lamps = std::make_unique<shadows::Frame>();
    shadows::put_points(*lamps);
    std::memcpy(f.point, lamps->point, sizeof f.point);
    auto sky = std::make_unique<Frame>();
    put_points(*sky);
    for (U k = 0; k < 256; ++k) std::memcpy(f.way[k], sky->point[k].way, 12);
    std::memcpy(c.stream[0].data(), &f, sizeof f);
    ask->frame = f;
    if (ask->light) std::memcpy(c.stream[1].data(), ask->points.data(), ask->points.size() * sizeof(Point));
    else ask->chunks = view3d::chunk_draws(view);
  };
  i.exec.record = [ask](RecordContext& c) {
    if (c.template_index) return void(c.list.copy(c.pass, 0, 0, c.sizes.slots[2]));
    auto* e = c.open();
    if (!e) return;
    StudyPush p{};
    p.study = e->address(c.uses[0][0]), p.points = e->address(c.uses[1][0]), p.seen = p.light = e->address(c.uses[2][0]);
    U at = 3;
    if (ask->lamp_scene) p.lamp_scene = e->handle(c.uses[at++][0]), p.scenes |= 1;
    if (ask->sky_scene) p.sky_scene = e->handle(c.uses[at++][0]), p.scenes |= 2;
    p.k = e->handle(c.uses[at][0]), p.s = e->handle(c.uses[at + 1][0]), p.more = e->handle(c.uses[at + 2][0]), p.others = e->address(c.uses[at + 3][0]);
    p.ow = e->handle(c.uses[at + 4][0]), p.radiance = e->handle(c.uses[at + 5][0]);
    if (!ask->light) {
      e->dispatch(c.pipelines[0], &p, sizeof p, ask->blocks[0], ask->blocks[1]);
    } else {
      for (; p.from < ask->points.size(); p.from += kGroup) e->dispatch(c.pipelines[1], &p, sizeof p, kGroup / 64, 1);
    }
    e->end();
  };
  ASSERT_TRUE(r.add_implementation(std::move(i), &why)) << why;
  ASSERT_TRUE(r.prefer(kStudy, gpu::DeviceClass::VulkanCore, {"study"}, &why)) << why;
}

using D3 = std::array<double, 3>;
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
struct Space {  // a draw's: columns and place, in the world
  D3 c[3], at;
  explicit Space(const scene::Pose& p) {
    for (int k = 0; k < 3; ++k) for (int r = 0; r < 3; ++r) c[k][r] = p.turn[4 * k + r];
    for (int r = 0; r < 3; ++r) at[r] = p.at[r];
  }
  D3 point(const D3& v) const { D3 o = at; for (int k = 0; k < 3; ++k) for (int r = 0; r < 3; ++r) o[r] += c[k][r] * v[k]; return o; }
  D3 local(const D3& p) const {
    const D3 v{p[0] - at[0], p[1] - at[1], p[2] - at[2]}, x = cross(c[1], c[2]), y = cross(c[2], c[0]), z = cross(c[0], c[1]);
    const double whole = dot(c[0], x);
    return {dot(v, x) / whole, dot(v, y) / whole, dot(v, z) / whole};
  }
  D3 normal(const D3& n) const {  // from its own space, by the inverse's transpose
    const D3 x = cross(c[1], c[2]), y = cross(c[2], c[0]), z = cross(c[0], c[1]);
    const double side = dot(c[0], x) < 0 ? -1 : 1;
    D3 o{};
    for (int r = 0; r < 3; ++r) o[r] = side * (x[r] * n[0] + y[r] * n[1] + z[r] * n[2]);
    return unit(o);
  }
  D3 own(const D3& n) const { return unit({dot(c[0], n), dot(c[1], n), dot(c[2], n)}); }  // back
  static D3 unit(D3 v) { const double l = std::sqrt(dot(v, v)); if (l > 0) for (double& x : v) x /= l; return v; }
};
struct Which { U entity, ordinal; auto operator<=>(const Which&) const = default; };
std::map<Which, U> names(const scene::Scene3& s) {
  std::map<Which, U> out;
  std::map<U, U> had;
  s.each_draw([&](U i, const scene::Draw3& d) { out[{d.entity, had[d.entity]++}] = i; });
  return out;
}

struct Kept {  // of a point, 48 bytes; then for each LATER a Light
  float px[2];
  std::uint16_t draw, word;  // draw: 65535 none, 65534 a copy's; word: SeenAt's, and 512 it wears a shader, 1024 a painted one, 2048 has images
  float depth, side;
  std::uint16_t metal, rough;  // of 65535
  U normal, flat, colour[2], gloss[2];
};
static_assert(sizeof(Kept) == 48);

TEST(Package, LightOverTime) {
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true, options.validation = false;
  PLD_GPU_OPEN(dev, options);
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(args.at(0), diagnostics);
  ASSERT_TRUE(scene);
  std::ofstream says(args.at(1) + ".json"), out(args.at(1) + ".bin", std::ios::binary);
  const std::int64_t every = std::stoll(args.at(2));
  std::vector<std::int64_t> later;
  // Or the ends of the intervals of 2, 4, 8 .. frames, on a grid of the film's, that each frame lies in.
  const bool grid = args.size() <= 3 || args[3] == "grid";
  std::stringstream list(grid ? "0" : args[3]);
  for (std::string p; std::getline(list, p, ',');) later.push_back(std::stoll(p));
  std::int64_t first = every / 2, last = scene->duration() - 1;
  if (args.size() > 4) first = std::stoll(args[4]), last = std::stoll(args[4].substr(args[4].find('-') + 1));
  const auto text = [](const char* name, const std::string& otherwise) { const char* v = std::getenv(name); return v ? std::string(v) : otherwise; };
  auto ask = std::make_shared<Ask>();
  const std::string size = text("PLD_SIZE", "1920x1080"), asked = text("PLD_RAYS", "64,64");
  ask->width = U(std::stoul(size)), ask->height = U(std::stoul(size.substr(size.find('x') + 1)));
  ask->across = U(std::stoul(text("PLD_ACROSS", "48")));
  ask->rays = U(std::stoul(asked)), ask->round_rays = U(std::stoul(asked.substr(asked.find(',') + 1)));

  const source::Brought brought = source::brought_by(scene);
  source::Parts parts;
  parts.lit = true, parts.rays = true, parts.rows = brought.rows, parts.overlay = coverage2d::kGroup;
  auto registry = source::make_registry(dev->deviceClass(), parts);
  registry = source::add_kernels(*registry, brought.formulas);
  if (brought.finish) registry = source::add_finish(*registry);
  if (brought.shaders) registry = source::add_shaders(*registry, brought.shaders);
  {
    Registry r(*registry);
    ASSERT_NO_FATAL_FAILURE(register_study(r, ask));
    std::string why;
    registry = r.freeze(&why);
    ASSERT_TRUE(registry) << why;
  }
  const auto preset = source::make_preset("master-1080p", *registry, *dev, [&](schema::PresetT& p) {
    p.settings->output_width = ask->width, p.settings->output_height = ask->height, p.settings->shutter_steps = 1, p.settings->shutter_angle = 360;
    // As many rays as the engine's own passes have a form for.
    for (auto& line : p.class_preferences) {
      if (line->node == shadows::kLampSharesKind) line->implementations = {"shared_rays.4.32"};
      if (line->node == kSkyLight || line->node == kKeyLight) line->implementations = {"1080.32.256"};
    }
  });
  const auto pipelines = source::begin_pipelines(*registry, *preset, *dev);
  source::Study study;
  study.casters = [&](const std::shared_ptr<const scene::FrameDescription>& d, const std::function<std::size_t(const ir::Hash&)>& bytes) {
    std::vector<std::shared_ptr<const rays::Casters>> all;
    if (!d->scene3 || !d->scene3->shows()) return all;
    const U steps = U(scene::scene3_steps(*d));
    rays::Casters::Choice choice;
    choice.bytes = bytes, choice.kind = rays::Casters::Kind::Opaque;
    const auto lamps = rays::Casters::of(d, steps, rays::kMoments, choice);
    choice.blockers = true;
    const auto round = rays::Casters::of(d, steps, rays::kMoments, choice);
    ask->lamp_scene = lamps != nullptr, ask->sky_scene = round != nullptr;
    for (const auto& c : {lamps, round}) if (c) all.push_back(c);
    return all;
  };
  study.add = [&](GraphBuilder& b, const graph::Seen& seen, const std::shared_ptr<const scene::FrameDescription>& d) {
    std::vector<Input> scenes;
    for (const auto& c : study.casters(d, [&](const ir::Hash& mesh) { return scene->evaluator().resource(mesh).value_or(std::span<const std::uint8_t>{}).size(); })) scenes.push_back(Input::of(rays::add_scene(b, *c)));
    const std::vector<Input> surfaces{Input::of(b.add(view3d::kSurfaces, seen.what, {seen.surfaces}))};
    return b.add(kStudy, {Value::u32(++ask->nonce)}, {surfaces, scenes, {seen.view}});
  };
  source::study() = &study;
  const auto store = std::make_shared<view3d::TestStore>(*dev);
  const auto workers = std::make_shared<source::SceneWorkers>(scene, brought);
  LocalResolver resolver(*dev, dev->derivedBudget());
  LocalCapacityTable capacities;
  std::map<ir::Hash, U> last_asked;
  std::size_t known = 0;
  U turn = 0;
  std::shared_ptr<const scene::FrameDescription> shown;
  const auto draw = [&](std::int64_t frame) {
    source::PackageSource source(workers, {frame}, registry, preset, store, graph::TodayRoots{{}, false, false, false}, source::ViewBounds::Whole, source::Positions::Frames);
    const auto f = source.describe(0, 0);
    ASSERT_TRUE(f->refusal.empty()) << frame << ": " << f->refusal;
    shown = f->contexts.front()->description;
    InstanceContext ctx;
    ctx.graph = f->graph.get(), ctx.canonical = f->canonical.get(), ctx.plan = f->plan.get();
    ctx.registry = registry, ctx.preset = preset.get(), ctx.resolver = &resolver, ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = dev.get(), ctx.frame = f->contexts.front()->context();
    ctx.node_frame = [&](const ir::Hash& node) -> const void* { const auto it = f->others.find(node); return it == f->others.end() ? nullptr : it->second->context(); };
    ++turn;
    for (; known < resolver.asked().size(); ++known) last_asked[resolver.asked()[known]] = turn;
    std::erase_if(last_asked, [&](const auto& of) { return of.second + 40 < turn && (resolver.forget(of.first), true); });
    for (U tries = 0;; ++tries) {
      ASSERT_LT(tries, 4000u);
      if (tries) resolver.forget();
      const Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << made.error;
      ask->got.clear();
      bool again = false;
      ASSERT_NO_FATAL_FAILURE(run(*dev, *made.instance, ctx, capacities, ask->got, again));
      if (!again) return;
    }
  };
  const auto same_shape = [](const scene::Draw3& a, const scene::Draw3& b) {
    return a.kind == b.kind && a.mesh == b.mesh && a.kernel.params.size() == b.kernel.params.size() && std::ranges::equal(a.kernel.params, b.kernel.params);
  };
  U nth = 0;
  for (std::int64_t f = first; f <= last; f += every, ++nth) {
    if (grid) {
      later = {0};
      for (const std::int64_t of : {2, 4, 8, 16, 32})
        for (const std::int64_t n : {f / of * of - f, f / of * of + of - f}) if (std::ranges::find(later, n) == later.end()) later.push_back(n);
    }
    ask->light = false, ask->points.clear();
    // The blocks go about from frame to frame, a multiple of eight.
    ask->block[0] = 8 * (nth * 5 % (ask->across / 8)), ask->block[1] = 8 * (nth * 3 % (ask->across / 8));
    ask->blocks[0] = (ask->width - ask->block[0]) / ask->across, ask->blocks[1] = (ask->height - ask->block[1]) / ask->across;
    ASSERT_NO_FATAL_FAILURE(draw(f));
    const auto then = shown;
    if (!then->scene3 || ask->got.size() != std::size_t(ask->blocks[0]) * ask->blocks[1] * 64 * sizeof(SeenAt)) {
      says << "{\"f\":" << f << ",\"flat\":true}\n";
      continue;
    }
    std::vector<SeenAt> seen(ask->got.size() / sizeof(SeenAt));
    std::memcpy(seen.data(), ask->got.data(), ask->got.size());
    const scene::Scene3& s = *then->scene3;
    const auto& chunks = ask->chunks;
    std::vector<Kept> kept(seen.size());
    std::vector<U> draws(seen.size(), 65535);
    const bool copies_go = [&] { bool any = false; s.each_draw([&](U, const scene::Draw3& d) { any |= d.copied && scene::rows_move(d); }); return any; }();
    for (std::size_t k = 0; k < seen.size(); ++k) {
      const SeenAt& o = seen[k];
      Kept& to = kept[k];
      to = {{o.px[0], o.px[1]}, 65535, std::uint16_t(o.word), o.depth, o.side, 0, 0, 0, 0, {o.colour[0], o.colour[1]}, {o.gloss[0], o.gloss[1]}};
      if (!o.triangle) continue;
      const U draw = chunks[1 + std::min((o.triangle - 1) >> (chunks[0] & 31), chunks[0] >> 5)];
      draws[k] = draw >= s.draw_count ? 65534 : draw;
      to.draw = std::uint16_t(draws[k]);
      const auto packed = [](const float (&n)[3]) { U w = 0; for (int c = 0; c < 3; ++c) w |= U(std::lround((n[c] + 1) * 511)) << 10 * c; return w; };
      to.normal = packed(o.normal), to.flat = packed(o.flat);
      if (draw < s.draw_count) {
        const scene::Draw3& d = s.draw(draw);
        to.metal = std::uint16_t(std::clamp(d.material.metalness, 0.f, 1.f) * 65535), to.rough = std::uint16_t(std::clamp(d.material.roughness, 0.f, 1.f) * 65535);
        if (d.shader) to.word |= d.shader->point == schema::ShaderPoint::PaintedSurface ? 1024 : 512;
        if (!d.maps.empty()) to.word |= 2048;
      }
    }
    out.write(reinterpret_cast<const char*>(kept.data()), std::streamsize(kept.size() * sizeof(Kept)));
    says << "{\"f\":" << f << ",\"points\":" << kept.size() << ",\"blocks\":[" << ask->blocks[0] << "," << ask->blocks[1] << "],\"copies_go\":" << copies_go << ",\"draws\":" << s.draw_count << ",\"later\":[";
    const auto by_name = names(s);
    ask->light = true, ask->points.resize(seen.size());
    for (std::size_t n = 0; n < later.size(); ++n) {
      const std::int64_t at = f + later[n];
      // The things as they are then: the description alone first, for the points go up with the frame.
      ir::Diagnostics d;
      const auto now = at >= 0 && at < scene->duration() ? workers->describe(at, source::Blur{.shutter = {1, 360}}, d) : nullptr;
      if (n) says << ",";
      if (!now || !now->scene3) {
        std::vector<Light> none(seen.size());
        out.write(reinterpret_cast<const char*>(none.data()), std::streamsize(none.size() * sizeof(Light)));
        says << "{\"n\":" << later[n] << ",\"none\":true}";
        continue;
      }
      const auto theirs = names(*now->scene3);
      std::vector<std::int32_t> of(s.draw_count, -1);
      std::vector<std::uint8_t> how(s.draw_count, 0);  // 1 moved, 2 of another shape, 4 gone
      std::vector<Space> was, is;
      for (const auto& [name, i] : by_name) {
        const auto it = theirs.find(name);
        if (it != theirs.end()) of[i] = std::int32_t(it->second);
      }
      std::string moved, shaped, gone;
      s.each_draw([&](U i, const scene::Draw3& a) {
        was.emplace_back(a.model.at(0));
        if (of[i] < 0) { is.push_back(was.back()), how[i] = 4, gone += (gone.empty() ? "" : ",") + std::to_string(i); return; }
        const scene::Draw3& b = now->scene3->draw(U(of[i]));
        is.emplace_back(b.model.at(0));
        if (!(a.model.at(0) == b.model.at(0))) how[i] |= 1, moved += (moved.empty() ? "" : ",") + std::to_string(i);
        if (!same_shape(a, b)) how[i] |= 2, shaped += (shaped.empty() ? "" : ",") + std::to_string(i);
      });
      const auto& o0 = s.origin;
      const auto& o1 = now->scene3->origin;
      for (std::size_t k = 0; k < seen.size(); ++k) {
        const SeenAt& p = seen[k];
        Point& to = ask->points[k];
        to = {};
        if (draws[k] == 65535 || (draws[k] < 65534 && how[draws[k]] & 4)) continue;
        D3 at_world{p.at[0] + o0[0], p.at[1] + o0[1], p.at[2] + o0[2]}, flat{p.flat[0], p.flat[1], p.flat[2]}, normal{p.normal[0], p.normal[1], p.normal[2]};
        if (draws[k] < 65534 && how[draws[k]] & 1) {
          const Space &a = was[draws[k]], &b = is[draws[k]];
          at_world = b.point(a.local(at_world)), flat = b.normal(a.own(flat)), normal = b.normal(a.own(normal));
        }
        for (int c = 0; c < 3; ++c) to.at[c] = float(at_world[c] - o1[c]), to.flat[c] = float(flat[c]), to.normal[c] = float(normal[c]);
        to.off = p.off, to.side = p.side, to.used = 1;
        to.base[0] = to.base[1] = to.base[2] = .5f, to.rough = .5f;
        if (draws[k] < 65534) {
          const auto& m = s.draw(draws[k]).material;
          for (int c = 0; c < 3; ++c) to.base[c] = m.base_color[c];
          to.metal = m.metalness, to.rough = m.roughness;
        }
      }
      ASSERT_NO_FATAL_FAILURE(draw(at));
      ASSERT_EQ(ask->got.size(), seen.size() * sizeof(Light));
      out.write(reinterpret_cast<const char*>(ask->got.data()), std::streamsize(ask->got.size()));
      says << "{\"n\":" << later[n] << ",\"moved\":[" << moved << "],\"shaped\":[" << shaped << "],\"gone\":[" << gone << "],\"round\":[";
      const auto& r = ask->frame.round;
      for (const auto* v : {r.overhead, r.horizon, r.ground, r.fill, r.lean}) says << (v == r.overhead ? "" : ",") << "[" << v[0] << "," << v[1] << "," << v[2] << "]";
      says << "],\"lamps\":[";
      for (U l = 0; l < ask->frame.lamps; ++l) {
        const auto& v = ask->frame.lamp[l];
        says << (l ? "," : "") << "[" << v.kind << "," << ask->frame.casts[l];
        for (int c = 0; c < 3; ++c) says << "," << v.at[c] + (v.kind == light::kRectangle ? o1[c] : 0);
        for (int c = 0; c < 3; ++c) says << "," << v.light[c];
        says << "]";
      }
      says << "]}";
    }
    says << "]}\n";
    says.flush();
  }
  source::study() = nullptr;
}

}  // namespace
}  // namespace palladion::render::sky::test

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  for (int k = 1; k < argc; ++k) palladion::render::sky::test::args.emplace_back(argv[k]);
  if (palladion::render::sky::test::args.size() < 3) return std::cerr << "usage: pld-light-over-time PACKAGE OUT EVERY [LATER,...] [FIRST-LAST]\n", 2;
  return RUN_ALL_TESTS();
}
