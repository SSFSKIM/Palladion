#include "palladion/render/source/setup.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/key.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/package/node.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/raster_outputs.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/math_identity.h"

namespace palladion::render::source {
namespace {

void register_overlay(graph::Registry& r, const std::string& name) {
  overlay2d::Options today;
  today.line = name == overlay2d::kGroup;
  overlay2d::register_overlay2d(r, today);
  if (today.line) return;
  coverage2d::Options n5;
  if (name == coverage2d::kRecords) n5.members = coverage2d::Options::Members::Records;
  else if (name == coverage2d::kFront) n5.front_from = 0;
  else if (name != coverage2d::kGroup) throw std::runtime_error("no 2D function \"" + name + "\"");
  coverage2d::register_coverage2d(r, n5);
  std::string why;
  for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(coverage2d::kKind, c, {coverage2d::kGroup}, &why)) throw std::logic_error(why);
}

void register_two_views(graph::Registry& r, bool under = true) {
  view3d::register_shutter(r, 64, under);
  if (r.kind(view3d::kWideLit)) view3d::register_shutter_lookup(r);
}

}  // namespace

std::shared_ptr<const graph::RegistrySnapshot> make_registry(gpu::DeviceClass cls, const Parts& parts) {
  graph::Registry r;
  graph::register_today_kinds(r);
  exprnodes::register_kind(r);
  exprnodes::register_tape(r);
  package::register_kinds(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  view3d::register_view3d(r, parts.reads == regions::ViewReads::ActiveTiles ? view3d::ViewStorage::Recyclable
                                                                            : view3d::ViewStorage::Stored);
  if (parts.lit && cls == gpu::DeviceClass::VulkanCore) {
    view3d::register_surfaces_kind(r), view3d::register_surfaces(r);
    view3d::register_lit_kind(r), view3d::register_lit(r);
    if (parts.rays) rays::register_rays(r), shadows::register_shadows(r), view3d::register_key_surfaces(r), sky::register_sky(r);
  }
  if (parts.folds) {
    parts.folds(r);
  } else {
    // Every fold on Vulkan, and the frame loop picks the one with the most views that fits the job's memory. On Apple's
    // class only the fold of one view, until the others have been timed on a Mac: they work there.
    regions::register_composite(r, parts.reads);
    if (cls != gpu::DeviceClass::AppleTile) regions::register_composite_views(r, parts.reads);
  }
  if (parts.two_views) register_two_views(r, parts.under);
  register_overlay(r, parts.overlay);
  if (parts.outputs) {
    parts.outputs(r);
  } else {
    loop::register_output_kinds(r);
    loop::register_fused_outputs(r);
    view3d::register_raster_outputs(r);
  }
  if (parts.two_views && std::getenv("PLD_FOLD")) view3d::register_shutter_fold(r);
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_kernels(const graph::RegistrySnapshot& base,
                                                           std::shared_ptr<const exprnodes::Package> formulas) {
  graph::Registry r(base);
  exprnodes::add_kernel_evaluator(r, std::move(formulas));
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_shaders(const graph::RegistrySnapshot& base,
                                                           std::shared_ptr<const package::Package> shaders) {
  graph::Registry r(base);
  package::add_shaders(r, std::move(shaders));
  return r.freeze();
}

std::shared_ptr<const graph::RegistrySnapshot> add_two_views(const graph::RegistrySnapshot& base) {
  graph::Registry r(base);
  register_two_views(r);
  if (std::getenv("PLD_FOLD")) view3d::register_shutter_fold(r);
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
  if (change) change(*preset);
  // Where a pixel is that small two shared rays are as near the truth as four (shadows.h's kRays), whatever a preset's name.
  if (std::uint64_t(preset->settings->output_width) * preset->settings->output_height > 2560 * 1440)
    for (auto& line : preset->class_preferences)
      if ((line->node == shadows::kLampSharesKind || line->node == shadows::kLampSharesFromFirst) &&
          line->implementations == std::vector{shadows::group_of(shadows::kRays[0])})
        line->implementations = {shadows::group_of({2, 16})};
  std::string why;
  auto resolved = graph::resolve_preset(*preset, registry, device.deviceClass(), device.facts(), &why);
  if (!resolved) throw std::runtime_error(why);
  return std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
}

std::shared_ptr<const graph::Pipelines> warm_pipelines(const graph::RegistrySnapshot& registry,
                                                       const graph::ResolvedPreset& preset, gpu::Device& device,
                                                       const graph::Pipelines* base, std::uint32_t threads) {
  // All of them from cold on an M2 Pro: 12.2 s on one thread, 5.1 on four, 3.9 on eight.
  if (!threads) threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
  std::string why;
  auto pipelines = graph::Pipelines::warm(registry, device, base, &why, threads, &preset);
  if (!pipelines) throw std::runtime_error(why);
  return pipelines;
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
  job.preset = make_preset(preset, *job.registry, device, change);
  job.pipelines = warm_pipelines(*job.registry, *job.preset, device);
  job.renderEpoch = render_epoch(build, *job.registry, device);
  return job;
}

}  // namespace palladion::render::source
