// loop_request.h.
#include "loop_request.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <utility>

#include "frame_keys.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/render/coverage2d/frame_data.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace loop = palladion::render::loop;
namespace source = palladion::render::source;
using namespace std::chrono_literals;

// An engine has nothing left to do once its jobs ended, so one that has not settled by then never will.
constexpr auto kSettles = 60s;

std::string setting(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

// The folder under the first request's cache root for the pipelines of the daemons to come, made here. Every build's are in
// it, since most of one build's are the last one's too; past the bound all go, and the next daemon compiles once more.
// They are saved with a preset's, once a daemon as a rule: a file rewritten for each formula edited is worth less.
std::string pipelines_folder([[maybe_unused]] const std::filesystem::path& cache_root) {
#ifndef __APPLE__  // whose system keeps a program's by itself, and whose layer would save them only at a close
  constexpr std::uintmax_t kBound = 32u << 20;  // a preset's are 5 MB, and the driver reads all at a daemon's start
  if (cache_root.empty()) return {};
  namespace fs = std::filesystem;
  const fs::path dir = cache_root / "pipelines";
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) return {};
  std::uintmax_t bytes = 0;
  std::vector<fs::path> files;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code gone;  // another daemon's, moved to its place meanwhile
    if (const auto size = it->file_size(gone); !gone) bytes += size, files.push_back(it->path());
  }
  if (bytes > kBound)
    for (const fs::path& f : files) fs::remove(f, ec);
  return dir.string();
#else
  return {};
#endif
}

LoopGpu& loop_state() {
  static LoopGpu& g = *new LoopGpu;
  return g;
}

// The daemon's one device on this path. Never destroyed, as gpu()'s is not: the process's end releases it.
LoopGpu& loop_gpu(const std::filesystem::path& cache_root) {
  LoopGpu& g = loop_state();
  if (g.device) return g;
  gpu::DeviceOptions o;
#ifdef __APPLE__
  o.validation = setting("MTL_DEBUG_LAYER") == "1" && setting("MTL_SHADER_VALIDATION") == "1";
#else
  o.validation = setting("PALLADION_GPU_VALIDATION") == "1";
#endif
  // Part of a device's name. For the checks: the CPU's driver is taken only when it is asked for ("llvmpipe").
  o.adapter = setting("PALLADION_GPU_ADAPTER");
  // A machine's cap on what the frames of a job may take, in MB, where others need the device's memory too.
  if (const std::string mb = setting("PALLADION_LOOP_FRAMES_MB"); !mb.empty())
    o.budgets.frame = std::max<std::uint64_t>(1, std::strtoull(mb.c_str(), nullptr, 10)) << 20;
  o.pipelineCache = pipelines_folder(cache_root);
  std::string why;
  std::unique_ptr<gpu::Device> device = gpu::Device::create(o, &why);
  if (!device) throw LoopRefusal("the frame loop has no device on this host: " + why);
  end_at_once();  // palladiond.cpp says why
  const gpu::DeviceFacts& f = device->facts();
  std::fprintf(stderr, "palladiond: device: backend=%s adapter=%s driver=%s validation=%s\n",
               gpu::backendName(f.backend), f.adapter.c_str(), f.driver.c_str(),
               device->validationState().on() ? "on" : "off");
  if (device->errorCount())
    throw JobError("the device reported " + std::to_string(device->errorCount()) + " error(s) while it was created");
  g.device = std::move(device);
  g.kept_in = o.pipelineCache;
  return g;
}

// The request's 2D function, by its name in make_registry's Parts.
std::string overlay_of(const W::RenderSettings* s) {
  const std::string asked = overlay_name(s);
  return asked.empty() ? render::coverage2d::kGroup : asked;
}

// A registry names the epoch, so the frames and chunks of two functions never share a key.
Drawing& drawing_of(LoopGpu& g, const std::string& overlay) {
  if (const auto it = g.drawings.find(overlay); it != g.drawings.end()) return it->second;
  // Not one of N5's members either: the epoch does not tell them apart.
  if (overlay != ipc::kTodaysOverlay && overlay != render::coverage2d::kGroup)
    throw JobError(std::string(ipc::kOverlayVar) + "=" + overlay.substr(0, 40) + " names no 2D function: \"" +
                   render::coverage2d::kGroup + "\" is N5's, which unset is too, and \"" + ipc::kTodaysOverlay + "\" today's");
  source::Parts parts;
  parts.overlay = overlay;
  Drawing d;
  d.registry = source::make_registry(g.device->deviceClass(), parts);
  d.plain = source::add_kernels(*d.registry, std::make_shared<const render::exprnodes::Package>());
  return g.drawings.emplace(overlay, std::move(d)).first->second;
}

// Into the log: what the backend reported since it had counted `before` errors.
void tell_errors(const gpu::Device& device, std::uint64_t before) {
  int told = 0;
  for (const gpu::Incident& i : device.errors(before).incidents)
    if (told++ < 20) std::fprintf(stderr, "palladiond: backend error: %s: %s\n", i.codeName.c_str(), i.text.c_str());
}

// A preset's pipelines: started, or started again where that failed. The driver's reason is in the log, since the request
// that meets the failure may count its errors from after it.
Drawing::Pipelines pipelines_for(LoopGpu& g, Drawing& by, const std::shared_ptr<const graph::ResolvedPreset>& preset) {
  std::string groups;
  for (const auto& i : preset->table.implementations) groups += i->node + "=" + i->group + ";";
  // Where they are there; null while they are made, or where that failed.
  const auto made_by = [](const Drawing::Pipelines& p) -> std::shared_ptr<const graph::Pipelines> {
    if (p.wait_for(0s) == std::future_status::ready) try {
        return p.get();
      } catch (const std::exception&) {
      }
    return nullptr;
  };
  if (const auto it = by.pipelines.find(groups);
      it != by.pipelines.end() && (it->second.wait_for(0s) != std::future_status::ready || made_by(it->second)))
    return it->second;
  std::shared_ptr<const graph::Pipelines> base;  // another preset's, for what both use
  for (const auto& [_, other] : by.pipelines)
    if (!base) base = made_by(other);
  return by.pipelines[groups] = std::async(std::launch::async, [&g, plain = by.plain, preset, base] {
    const auto start = std::chrono::steady_clock::now();
    const std::uint64_t before = g.device->errorCount();
    try {
      auto made = source::warm_pipelines(*plain, *preset, *g.device, base.get());
      std::fprintf(stderr, "palladiond: the frame loop's %zu pipelines were ready in %.2f s, %zu of them made\n", made->size(),
                   seconds_since(start), made->created());
      tell_errors(*g.device, before);
      if (!g.kept_in.empty() && !g.device->savePipelines())
        std::fprintf(stderr, "palladiond: the pipelines could not be kept in %s\n", g.kept_in.c_str());
      return made;
    } catch (...) {
      tell_errors(*g.device, before);
      throw;
    }
  });
}

[[noreturn]] void end_daemon(const JobRequest& q, const std::string& why) {
  std::fprintf(stderr, "palladiond: %s\n", why.c_str());
  if (!q.hung) std::_Exit(EXIT_FAILURE);
  (*q.hung)(why);
  for (;;) std::this_thread::sleep_for(1h);  // the daemon ends with this thread still here
}

}  // namespace

void Running::settle() {
  if (!engine.settle(kSettles)) end_daemon(q_, "the frame loop did not settle after a job; the daemon ends");
}

LoopRequest::LoopRequest(const JobRequest& request, const char* name, const dl::PackageFrames& package,
                         const W::RenderSettings* settings, Laps* laps)
    : q(request), job(name), g(loop_gpu(q.roots.cache)), drawing(drawing_of(g, overlay_of(settings))), package_(package),
      settings_(settings), laps_(laps), errors_(g.device->errorCount()) {
  preset = preset_on(*drawing.plain);
  if (const std::string overlay = overlay_of(settings); preset->group("engine.overlay2d") != overlay)
    throw LoopRefusal("preset " + preset_name(settings) + " does not draw with the 2D function " + overlay);
  render_epoch = source::render_epoch(build_id(q), *drawing.registry, *g.device);
  device = gpu::backendName(g.device->facts().backend) + (" " + g.device->facts().adapter);
  shutter = eval::Shutter::of(*preset->table.settings);
  lap("preset");
}

std::shared_ptr<const graph::ResolvedPreset> LoopRequest::preset_on(const graph::RegistrySnapshot& registry) const {
  const std::uint32_t w = settings_ ? settings_->width() : 0, h = settings_ ? settings_->height() : 0;
  const std::string named = preset_name(settings_);
  try {
    return source::make_preset(named, registry, *g.device, [&](schema::PresetT& p) {
      std::uint32_t &width = p.settings->output_width, &height = p.settings->output_height;
      if (w && h) width = w, height = h;
      if (const std::uint32_t most = g.device->facts().limits.maxTextureExtent; !width || !height || width > most || height > most)
        throw std::runtime_error("output size " + std::to_string(width) + "x" + std::to_string(height) + " is outside this "
                                 "device's 2D texture limit: each side from 1 to " + std::to_string(most) + " pixels");
      set_shutter(*p.settings, settings_);
    });
  } catch (const std::runtime_error& e) {
    throw LoopRefusal("preset " + named + ": " + e.what());
  }
}

void LoopRequest::warm() { pipelines_for(g, drawing, preset); }

const std::shared_ptr<source::SceneWorkers>& LoopRequest::scene() {
  if (!scene_) scene_ = std::make_shared<source::SceneWorkers>(opened_scene(package_));
  return scene_;
}

LoopRequest::Making LoopRequest::make() {
  const Drawing::Pipelines pipelines = pipelines_for(g, drawing, preset);
  const source::SceneWorkers& from = *scene();
  lap("scene");
  Making out;
  out.pipelines = pipelines.get();  // throws what the compile threw
  lap("pipelines");
  out.store = std::make_shared<source::PreloadedStore>(*g.device);
  try {
    out.store->load(*from.scene);
    out.engine.core.residentLimit = out.store->seal();
  } catch (const std::runtime_error& e) {
    if (out.store->failed()) throw;
    throw LoopRefusal(e.what());
  }
  lap("meshes");
  out.registry = drawing.plain, out.preset = preset;
  if (preset->table.settings->expr_evaluator == schema::ExprEvaluator::Kernel && !from.formulas->surfaces().empty()) {
    const auto start = std::chrono::steady_clock::now();
    out.registry = source::add_kernels(*drawing.registry, from.formulas);
    out.preset = preset_on(*out.registry);  // the same key: a preset names the kernels' group, whichever scene's
    out.pipelines = source::warm_pipelines(*out.registry, *out.preset, *g.device, out.pipelines.get());
    std::fprintf(stderr, "palladiond: the formulas' %zu pipelines were ready in %.3f s\n", out.pipelines->created(),
                 seconds_since(start));
    lap("formulas");
  }
  out.engine.poolThreads = loop::defaultPoolThreads(loop::usableCpus());
  out.window = loop::defaultWindow(out.engine.poolThreads, 1);
  out.engine.onLoadGuard = [name = std::string(job)](bool held, double load) {
    std::fprintf(stderr, held ? "palladiond: %s waits: the host's load is %.1f, above PALLADION_LOAD_CEILING=%s\n"
                              : "palladiond: %s goes on: the host's load is %.1f (PALLADION_LOAD_CEILING=%s)\n",
                 name.c_str(), load, setting("PALLADION_LOAD_CEILING").c_str());
  };
  return out;
}

loop::EngineJob LoopRequest::job_of(const Making& by, std::shared_ptr<source::PackageSource> from,
                                    std::shared_ptr<loop::Sink> sink, loop::Class cls) const {
  loop::EngineJob out;
  out.registry = by.registry;
  out.preset = by.preset;
  out.pipelines = by.pipelines;
  out.renderEpoch = render_epoch;
  out.spec.cls = cls;
  out.spec.window = std::min(by.window, from->positions());
  out.spec.streams.push_back({from->positions(), 0});
  out.source = std::move(from);
  out.sinks.push_back(std::move(sink));
  return out;
}

void LoopRequest::refuse_on_errors() const {
  if (const std::uint32_t n = errors())
    throw JobError(std::string(job) + ": the GPU backend reported " + std::to_string(n) +
                   " error(s) during this job (see palladiond's log), so its frames are not trusted");
}

void LoopRequest::refuse_failure(const Making& by, loop::Engine& engine, loop::JobId id) const {
  const loop::Failure failure = engine.failure(id);
  if (failure == loop::Failure::None) return;
  if ((failure == loop::Failure::Impossible || failure == loop::Failure::Instantiation) && !engine.faulted() && !by.store->failed())
    throw LoopRefusal(engine.failureText(id));
  throw JobError(engine.failureText(id));
}

std::string LoopRequest::in_job(const std::runtime_error& e) const {
  const std::string why = e.what();
  return why.starts_with(job) ? why : std::string(job) + ": " + why;
}

void LoopRequest::refuse(const std::runtime_error& e) const {
  tell_errors(*g.device, errors_);
  throw JobError(in_job(e));
}

void drop_loop_memory() {
  LoopGpu& g = loop_state();
  if (!g.device) return;
#ifdef PLD_LOOP_ENCODER
  g.encoder.reset();  // and its ring of surfaces
#endif
  // Idle memory goes at once only for a lowered limit (gpu.h, Release).
  const std::array<gpu::Budget*, 3> budgets{&g.device->frameBudget(), &g.device->derivedBudget(), &g.device->residentBudget()};
  std::array<std::uint64_t, 3> limits;
  for (std::size_t i = 0; i < budgets.size(); ++i) limits[i] = budgets[i]->limit(), budgets[i]->setLimit(1);
  // The device's own thread may have the frees in hand: until they are done the memory is not another renderer's to take.
  const auto until = std::chrono::steady_clock::now() + 1s;
  while (g.device->reclaim(), g.device->outstanding().pendingFrees && std::chrono::steady_clock::now() < until)
    std::this_thread::sleep_for(1ms);
  for (std::size_t i = 0; i < budgets.size(); ++i) budgets[i]->setLimit(limits[i]);
}

}  // namespace palladion::daemon::jobs::detail
