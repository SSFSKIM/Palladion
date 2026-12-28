#include "palladion/render/source/setup.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "palladion/eval/shaders.h"
#include "palladion/gpu/gpu.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/key.h"
#include "palladion/graph/today.h"
#include "palladion/render/clear/clear.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/frame_parts.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/mix.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/package/node.h"
#include "palladion/render/pictures/map.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/shapes/shapes.h"
#include "palladion/render/materials/materials.h"
#include "palladion/render/materials/space.h"
#include "palladion/render/sky/mirror.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/strands/frame.h"
#include "palladion/render/traced/traced.h"
#include "palladion/render/view3d/bodies.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/glow.h"
#include "palladion/render/view3d/layers.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/lines_halo.h"
#include "palladion/render/view3d/lines_tiles.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/meter.h"
#include "palladion/render/view3d/raster_outputs.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/view.h"
#include "palladion/render/world2d/node.h"
#include "palladion/scene/math_identity.h"

namespace palladion::render::source {
namespace {

// A preset must also choose the makers added later, not just those registered with the base overlay, on each class that they run on.
void prefer_coverage(graph::Registry& r, const char* kind) {
  std::string why;
  for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (std::ranges::any_of(r.members(kind, coverage2d::kGroup), [&](const auto* m) { return m->runs_on(c); }) && !r.prefer(kind, c, {coverage2d::kGroup}, &why)) throw std::logic_error(why);
}

void register_overlay(graph::Registry& r, const std::string& name, bool layers, bool cards, bool soft) {
  overlay2d::Options today;
  today.line = name == overlay2d::kGroup;
  overlay2d::register_overlay2d(r, today);
  if (today.line) return;
  coverage2d::Options n5;
  if (name == coverage2d::kRecords) n5.members = coverage2d::Options::Members::Records;
  else if (name == coverage2d::kFront) n5.front_from = 0;
  else if (name != coverage2d::kGroup) throw std::runtime_error("no 2D function \"" + name + "\"");
  coverage2d::register_coverage2d(r, n5);
  if (layers || cards) coverage2d::register_layer2d(r, n5);
  if (layers) coverage2d::register_parts2d(r, n5);
  if (soft) coverage2d::register_soft2d(r, n5);
  if (cards) coverage2d::register_cards2d(r, n5);
  const std::pair<const char*, bool> kinds[] = {{coverage2d::kKind, true}, {coverage2d::kLayerKind, layers || cards}, {coverage2d::kPartsKind, layers}, {coverage2d::kSoftKind, soft}, {coverage2d::kCardsKind, cards}};
  for (const auto& [kind, there] : kinds)
    if (there) prefer_coverage(r, kind);
}

bool reads_cards(const graph::RegistrySnapshot& r) {
  const auto kinds = r.implemented_kinds();
  return std::ranges::find(kinds, coverage2d::kCardsKind) != kinds.end();
}

void register_two_views(graph::Registry& r, const view3d::ShutterOptions& with) {
  view3d::register_shutter(r, with);
  if (r.kind(view3d::kWideLit)) view3d::register_shutter_lookup(r, with);
}

// Strands are laid over what is looked up in two views (graph::TodayRoots::strands), and lit by rays.
bool draws_strands(const auto& r) { return r.kind(rays::kSceneRays) && r.kind(view3d::kShutterLookup) && r.kind(view3d::kLineTiles); }
void register_strands(graph::Registry& r) {
  strands::register_body(r), strands::register_strands(r), strands::register_strands_tiles(r), strands::register_strands_shade(r), strands::register_strands_around(r);
}

}  // namespace

std::shared_ptr<const graph::RegistrySnapshot> make_registry(gpu::DeviceClass cls, const Parts& parts) {
  const bool cards = parts.cards && parts.overlay != overlay2d::kGroup;
  graph::Registry r;
  graph::register_today_kinds(r);
  exprnodes::register_kind(r);
  exprnodes::register_tape(r);
  package::register_kinds(r);
  rows::register_kind(r);
  shapes::register_kind(r), shapes::register_shapes(r);
  view3d::register_copies_kind(r), view3d::register_copies(r);
  view3d::register_lines_kind(r), view3d::register_lines(r), view3d::register_lines_halo(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  view3d::register_bodies(r);
  view3d::register_view3d(r, parts.reads == regions::ViewReads::ActiveTiles ? view3d::ViewStorage::Recyclable
                                                                            : view3d::ViewStorage::Stored,
                          view3d::CountLinks::Granted, view3d::TileResolve::PerFrame, cards,
                          parts.tile_layers ? view3d::Layers::TileMemory : view3d::Layers::Lists);
  if (cls == gpu::DeviceClass::VulkanCore)
    view3d::register_clean(r, parts.reads == regions::ViewReads::ActiveTiles ? view3d::ViewStorage::Recyclable : view3d::ViewStorage::Stored, parts.cards);
  // A Mac's device that was not opened for rays draws the lamps without their shadows, by engine.view3d.
  if (parts.lit && (parts.rays || cls == gpu::DeviceClass::VulkanCore)) {
    view3d::register_surfaces_kind(r), view3d::register_surfaces(r);
    view3d::register_lit_kind(r), view3d::register_lit(r, view3d::ViewStorage::Stored, view3d::TileResolve::PerFrame, cards);
    if (parts.rays) rays::register_rays(r), shadows::register_shadows(r), view3d::register_key_surfaces(r), sky::register_sky(r);
    // Its kernels are not on Metal yet: there polished things mirror the sky and the lamps alone.
    if (parts.rays && parts.mirrors && cls == gpu::DeviceClass::VulkanCore) sky::register_mirror(r);
    if (parts.rays && cls == gpu::DeviceClass::VulkanCore) clear::register_clear(r, !parts.mirrors);
    if (parts.rays && parts.traced) traced::register_traced(r);
  }
  if (parts.folds) {
    parts.folds(r);
  } else {
    // Every fold on Vulkan, and the frame loop picks the one with the most views that fits the job's memory. On Apple's
    // class only the fold of one view, until the others have been timed on a Mac: they work there.
    regions::register_composite(r, parts.reads);
    if (cls != gpu::DeviceClass::AppleTile) regions::register_composite_views(r, parts.reads);
  }
  const view3d::ShutterOptions shutter{.under = parts.under, .cards = cards};
  const bool two_views = parts.two_views || (parts.strands && cls == gpu::DeviceClass::VulkanCore);
  if (two_views) register_two_views(r, shutter);
  if (parts.strands && draws_strands(r)) register_strands(r);
  register_overlay(r, parts.overlay, parts.layers, cards, parts.soft);
  if (parts.outputs) {
    parts.outputs(r);
  } else {
    loop::register_output_kinds(r);
    loop::register_fused_outputs(r);
    view3d::register_raster_outputs(r);
  }
  if (two_views) view3d::register_shutter_codes(r, shutter);
  if (parts.rows) rows::add_rows(r, parts.rows);
  pictures::register_map(r);
  loop::register_mix(r);  // for whom it mixes nothing too: a film's shot and its passages then share what is stored
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_kernels(const graph::RegistrySnapshot& base,
                                                           std::shared_ptr<const exprnodes::Package> formulas) {
  graph::Registry r(base);
  view3d::register_surfaces_kernels(r, *formulas);
  exprnodes::add_kernel_evaluator(r, std::move(formulas));
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_shaders(const graph::RegistrySnapshot& base,
                                                           std::shared_ptr<const package::Package> shaders) {
  graph::Registry r(base);
  package::add_shaders(r, shaders);
  materials::add_space(r, shaders);
  materials::add_materials(r, shaders, reads_cards(base));
  traced::add_materials(r, shaders);
  if (shaders && std::ranges::any_of(shaders->shaders(), [](const auto& s) { return eval::on_surface(s.point); })) sky::add_mirror_materials(r);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_rows(const graph::RegistrySnapshot& base, std::shared_ptr<const rows::Package> tables) {
  graph::Registry r(base);
  rows::add_rows(r, std::move(tables));
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_finish(const graph::RegistrySnapshot& base) {
  graph::Registry r(base);
  loop::register_finish(r);
  view3d::register_glow_light(r, reads_cards(base));
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_layers(const graph::RegistrySnapshot& base) {
  graph::Registry r(base);
  view3d::light_layers(r);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_meter(const graph::RegistrySnapshot& base) {
  graph::Registry r(base);
  view3d::register_meter(r);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_kept_layers(const graph::RegistrySnapshot& base) {
  graph::Registry r(base);
  if (!base.kind(coverage2d::kLayerKind)) coverage2d::register_layer2d(r), prefer_coverage(r, coverage2d::kLayerKind);  // cards have it
  coverage2d::register_parts2d(r), prefer_coverage(r, coverage2d::kPartsKind);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_world(const graph::RegistrySnapshot& base) {
  graph::Registry r(base);
  if (!base.kind(coverage2d::kLayerKind)) coverage2d::register_layer2d(r), prefer_coverage(r, coverage2d::kLayerKind);
  coverage2d::register_layers2d(r), prefer_coverage(r, coverage2d::kLayersKind);
  world2d::register_world2d(r);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_planes(const graph::RegistrySnapshot& base, bool quick) {
  graph::Registry r(base);
  if (!base.kind(coverage2d::kCardsKind)) coverage2d::register_cards2d(r), prefer_coverage(r, coverage2d::kCardsKind);
  world2d::register_planes2d(r, {.quick = quick});
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_two_views(const graph::RegistrySnapshot& base) {
  graph::Registry r(base);
  const view3d::ShutterOptions with{.cards = reads_cards(base)};
  register_two_views(r, with), view3d::register_shutter_codes(r, with);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_strands(const graph::RegistrySnapshot& base) {
  if (!draws_strands(base)) return nullptr;
  graph::Registry r(base);
  register_strands(r);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_all_light(const graph::RegistrySnapshot& base) {
  if (!base.kind(rays::kSceneRays)) return nullptr;
  graph::Registry r(base);
  traced::register_traced(r);
  return r.freeze();
}

std::shared_ptr<const graph::ResolvedPreset> make_preset(std::string_view name, const graph::RegistrySnapshot& registry,
                                                         gpu::Device& device,
                                                         const std::function<void(schema::PresetT&)>& change) {
  auto preset = graph::builtin_preset(name, registry);
  if (!preset) {
    std::string known;
    for (const std::string& n : graph::builtin_preset_names()) known += " " + n;
    throw std::runtime_error("no built-in preset \"" + std::string(name) + "\" (built-in:" + known + ")");
  }
  if (name == "preview" && device.deviceClass() == gpu::DeviceClass::AppleTile)
    for (auto& line : preset->class_preferences)
      for (const auto& [node, group] : {std::pair<std::string_view, std::string>{sky::kKeyLight, sky::group_of(sky::kQuickKeyQuality)},
                                        {sky::kSkyNow, sky::group_of(sky::kQuickNowQuality)},
                                        {sky::kSkyLight, sky::group_of(sky::kQuickQuality)},
                                        {shadows::kLampSharesKind, shadows::group_of(shadows::kQuickRays)}})
        if (line->node == node) line->implementations = {group};
  if (name == "master-4k")
    for (auto& line : preset->class_preferences)
      if (const std::vector film{clear::clear_group(clear::kClearQualities[0])}; line->node == clear::kClear && line->implementations == film) line->implementations = {clear::clear_group(clear::kClearQualities[2])};
  if (change) change(*preset);
  loop::choose_output(*preset);
  std::string why;
  auto resolved = graph::resolve_preset(*preset, registry, device.deviceClass(), device.facts(), &why);
  if (!resolved) throw std::runtime_error(why);
  return std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
}

namespace {
std::shared_ptr<const graph::Pipelines> there(std::shared_ptr<const graph::Pipelines> pipelines, const std::string& why) {
  if (!pipelines) throw std::runtime_error(why);
  return pipelines;
}
}  // namespace

std::shared_ptr<const graph::Pipelines> warm_pipelines(const graph::RegistrySnapshot& registry,
                                                       const graph::ResolvedPreset& preset, gpu::Device& device,
                                                       const graph::Pipelines* base, std::uint32_t threads) {
  // All of them from cold on an M2 Pro: 12.2 s on one thread, 5.1 on four, 3.9 on eight.
  std::string why;
  return there(graph::Pipelines::warm(registry, device, base, &why, threads ? threads : std::clamp(std::thread::hardware_concurrency(), 1u, 8u), &preset), why);
}

std::shared_ptr<const graph::Pipelines> begin_pipelines(const graph::RegistrySnapshot& registry,
                                                        const graph::ResolvedPreset& preset, gpu::Device& device,
                                                        const graph::Pipelines* base, std::uint32_t threads,
                                                        std::function<bool()> idle) {
  // Few, for the running frames lose them: on an L4's 16 processors a video drew 1% slower beside 2, and 7% beside 8.
  // More where they are made while none run: then only those under way are in the next frame's way.
  if (!threads) threads = std::max(std::thread::hardware_concurrency() / (idle ? 4 : 8), 1u);
  std::string why;
  return there(graph::Pipelines::begin(registry, device, base, &why, threads, &preset, std::move(idle)), why);
}

ir::Hash render_epoch(const ir::Hash& build, const graph::RegistrySnapshot& registry, gpu::Device& device) {
  return graph::render_epoch({build, registry.content_hash(), build, graph::device_fingerprint_hash(device.facts()),
                              scene::math_library_identity()});
}

loop::EngineJob make_job(gpu::Device& device, const ir::Hash& build, std::string_view preset,
                         const std::function<void(schema::PresetT&)>& change, const Parts& parts) {
  loop::EngineJob job;
  Parts with = parts;
  with.rays = device.facts().rays.enabled;
  job.registry = make_registry(device.deviceClass(), with);
  if (parts.formulas) job.registry = add_kernels(*job.registry, parts.formulas);
  if (parts.shaders) job.registry = add_shaders(*job.registry, parts.shaders);
  job.preset = make_preset(preset, *job.registry, device, change);
  job.pipelines = warm_pipelines(*job.registry, *job.preset, device);
  job.renderEpoch = render_epoch(build, *job.registry, device);
  return job;
}

}  // namespace palladion::render::source
