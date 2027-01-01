// loop_request.h.
#include "loop_request.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <set>
#include <system_error>
#include <thread>
#include <utility>

#include "loop_seam.h"
#include "saved_shaders.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/gpu/export.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/outline.h"
#include "palladion/ir/container.h"
#include "palladion/ir/look.h"
#include "palladion/render/materials/materials.h"
#include "palladion/render/package/package.h"
#include "palladion/render/traced/traced.h"
#include "palladion/render/view3d/lit.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace loop = palladion::render::loop;
namespace source = palladion::render::source;
using namespace std::chrono_literals;

// An engine has nothing left to do once its jobs ended, so one that has not settled by then never will.
constexpr auto kSettles = 60s;

// The last video's encoders, with their rings of surfaces.
void drop_encoders([[maybe_unused]] LoopGpu& g) {
#ifdef PLD_LOOP_ENCODER
  for (auto& encoder : g.encoders) encoder.reset();
#endif
}

// Has the engine and the device give back what nothing needs. False where a job does not let go of what it holds.
bool empty(LoopGpu& g) {
  if (g.engine) {
    if (!g.engine->settle(kSettles)) return false;  // the last request's frames hold what they read until then
    g.engine->letGoIdle();
    if (!g.engine->settle(kSettles)) return false;
  }
  // Idle memory goes at once only for a lowered limit (gpu.h, Release).
  const std::array<gpu::Budget*, 3> budgets{&g.device->frameBudget(), &g.device->derivedBudget(), &g.device->residentBudget()};
  std::array<std::uint64_t, 3> limits;
  for (std::size_t i = 0; i < budgets.size(); ++i) limits[i] = budgets[i]->limit(), budgets[i]->setLimit(1);
  // The device's own thread may have the frees in hand: until they are done the memory is not another's to take.
  const auto until = std::chrono::steady_clock::now() + 1s;
  while (g.device->reclaim(), g.device->outstanding().pendingFrees && std::chrono::steady_clock::now() < until)
    std::this_thread::sleep_for(1ms);
  for (std::size_t i = 0; i < budgets.size(); ++i) budgets[i]->setLimit(limits[i]);
  return true;
}

// After the time in which a device trims itself (gpu.h, Release), an engine that nobody asked gives all it can back. Until
// then an edit's frame finds its meshes, products and memory, which saves it some 40 ms. A thread of its own, which the
// process's end does not wait for.
void rest(LoopGpu& g) {
  const std::chrono::milliseconds kIdle(gpu::defaultReclaimIdleMs(g.device->deviceClass()));
  for (auto next = kIdle;;) {
    std::this_thread::sleep_for(next);
    next = kIdle;
    if (!g.presence.try_alone(false)) continue;
    const std::shared_ptr<void> over(nullptr, [&](void*) { g.presence.over(); });
    if (g.last_request == std::chrono::steady_clock::time_point{}) continue;
    const auto since = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g.last_request);
    if (since < kIdle) {
      next = kIdle - since;
      continue;
    }
    drop_encoders(g);
    if (!empty(g)) continue;
    g.last_request = {};
    std::fprintf(stderr, "palladiond: no request for %lld s: the frame loop gives its idle device memory back, and keeps %.1f MB "
                         "of outlines, paths and pictures\n", (long long)(kIdle / 1s),
                 double(g.overlay.bytes()) / 1e6);
  }
}

LoopGpu& loop_state() {
  static LoopGpu& g = *new LoopGpu;
  return g;
}

// The daemon's one device on this path. Never destroyed, as gpu()'s is not: the process's end releases it.
LoopGpu& loop_gpu() {
  LoopGpu& g = loop_state();
  const std::lock_guard l(g.m);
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
  o.pipelineCache = kept_pipelines();
  o.rays = true;  // where it has them
  // In bytes; also for the checks (cpp/media/tests/loop_check.py): a package whose meshes do not fit.
  o.budgets.resident = std::strtoull(setting("PALLADION_RESIDENT_LIMIT").c_str(), nullptr, 10);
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
  g.frames_limit = g.device->frameBudget().limit();
  std::thread([&g = g] { rest(g); }).detach();
  return g;
}

}  // namespace

bool loop_traces_rays() {
  try {
    return loop_gpu().device->facts().rays.enabled;
  } catch (const JobError&) {  // no device: the present renderer draws, or says why not
    return false;
  }
}

bool loop_draws_materials() {
  try {
    return loop_gpu().device->deviceClass() != gpu::DeviceClass::AppleTile;
  } catch (const JobError&) {
    return false;
  }
}

bool loop_bends_light() {
  try {
    const auto& device = *loop_gpu().device;
    return device.deviceClass() == gpu::DeviceClass::VulkanCore && device.facts().rays.enabled;  // as source::make_registry has the kind
  } catch (const JobError&) {
    return false;
  }
}

namespace {

// The request's 2D function, by its name in make_registry's Parts.
std::string overlay_of(const W::RenderSettings* s) {
  const std::string asked = overlay_name(s);
  return asked.empty() ? render::coverage2d::kGroup : asked;
}

// How a request's motion blur is drawn. An angle asks for it, however it is drawn best: from two views of a frame on
// Vulkan, and on a Mac as the mean of eight pictures. So does a video of a finished preset of which nothing is said (the owner, 2026-12-22, Phase 1 spec), by
// kFilmAngle and of 3D alone: a frame with nothing in the 3D pass stays sharp, and is drawn as ever. Every such video is
// one drawing's, with 3D or without, so that a film of both is one job. A number of steps is just that, and one step is no
// blur.
constexpr std::uint32_t kFilmAngle = 180;
LoopRequest::How blur_of(const gpu::Device& device, LoopRequest::For what, const W::RenderSettings* s) {
  if (all_light(s)) return {};  // every sample has a moment of its own
  if ((s && s->shutter_steps()) || what == LoopRequest::For::Openings) return {};
  const bool views = device.deviceClass() == gpu::DeviceClass::VulkanCore;
  if (s && s->shutter_angle()) return {.two_views = views};
  const bool film = what == LoopRequest::For::Video && blurred_unasked(s);
  return {.two_views = film && views, .only_3d = film};
}

// Whether what stands still in a space that moves is kept as a picture, which the preset decides and the size it is asked
// for, not the job. A finished video that keeps some is faster, up to 2.5 times, and one that keeps none within 3%. A
// preview is the exact drawing, in half the time that a picture with its layers takes
// (docs/doperpowers/specs/2026-12-23-n5-kept-layers-design.md).
bool keeps_layers(const gpu::Device& device, const W::RenderSettings* s) {
  if (device.deviceClass() != gpu::DeviceClass::VulkanCore || overlay_of(s) != render::coverage2d::kGroup) return false;
  const std::string preset = preset_name(s);
  const std::uint64_t most = preset == "master-1080p" ? 1920 * 1088 : preset == "master-4k" ? 4096 * 2176 : 0;
  return most && std::uint64_t(s->width()) * s->height() <= most;
}

// A registry names the epoch, so the frames and chunks of two functions never share a key.
// `world`: which layers in the world its nodes draw. `all_light`: with those of all the light, and none of the other two.
// `layers`: with those of the kept pictures of what stands still (keeps_layers).
// `quick`: without those of what polished surfaces mirror, and with fewer looks a pixel at planes that meet (quick_light). Every drawing of a request has the same one.
// `plain`: with a Mac's plain light too, which draws the scenes that it can (plain_light).
Drawing& drawing_of(LoopGpu& g, const std::string& overlay, bool layers, bool two_views, World world, bool all_light, bool quick, bool plain) {
  if (plain && g.device->deviceClass() != gpu::DeviceClass::AppleTile)
    throw JobError("PLAIN_LIGHT_UNSUPPORTED: plain light is a Mac's, where the full one is slow; `--light quick` is this machine's");
  if (all_light && g.device->deviceClass() != gpu::DeviceClass::VulkanCore)
    throw LoopRefusal("ALL_LIGHT_UNSUPPORTED: all the light is followed on Vulkan alone, by a device that traces rays; this Mac draws the picture without --light all");
  // Whose implementations the other shares, and so its pipelines.
  const Drawing* const base = plain ? &drawing_of(g, overlay, layers, two_views, world, all_light, quick, false)
                              : world == World::Planes ? &drawing_of(g, overlay, layers, two_views, World::Upright, false, quick, false)
                              : world == World::Upright ? &drawing_of(g, overlay, layers, two_views, World::None, false, quick, false)
                              : two_views || all_light ? &drawing_of(g, overlay, layers, false, World::None, false, quick, false)
                              : layers ? &drawing_of(g, overlay, false, false, World::None, false, quick, false) : nullptr;
  // One world's nodes for both forms of blur, or each would have pipelines of its own.
  const Drawing* const steps = !plain && world != World::None && two_views ? &drawing_of(g, overlay, layers, false, world, false, quick, false) : nullptr;
  const std::lock_guard l(g.m);
  const Drawing::Name name{overlay, layers, two_views, world, all_light, quick, plain};
  if (const auto it = g.drawings.find(name); it != g.drawings.end()) return it->second;
  if (base) {
    Drawing d;
    d.two_views = two_views;
    d.registry = plain ? source::add_plain(*base->registry)
                 : all_light ? source::add_all_light(*base->registry)
                 : steps ? source::add_two_views(*steps->registry)
                 : world == World::Planes ? source::add_planes(*base->registry, quick)
                 : world == World::Upright ? source::add_world(*base->registry)
                 : two_views ? source::add_two_views(*base->registry)
                 : source::add_kept_layers(*base->registry);
    if (!d.registry) throw LoopRefusal("ALL_LIGHT_UNSUPPORTED: all the light is followed on Vulkan alone, by a device that traces rays");
    d.plain = source::add_kernels(*d.registry, std::make_shared<const render::exprnodes::Package>());
    return g.drawings.emplace(name, std::move(d)).first->second;
  }
  // Not one of N5's members either: the epoch does not tell them apart.
  if (overlay != ipc::kTodaysOverlay && overlay != render::coverage2d::kGroup)
    throw JobError(std::string(ipc::kOverlayVar) + "=" + overlay.substr(0, 40) + " names no 2D function: \"" +
                   render::coverage2d::kGroup + "\" is N5's, which unset is too, and \"" + ipc::kTodaysOverlay + "\" today's");
  source::Parts parts;
  parts.overlay = overlay;
  parts.rays = g.device->facts().rays.enabled, parts.mirrors = !quick;
  if (loop_parts_edit()) loop_parts_edit()(parts);
  Drawing d;
  d.registry = source::make_registry(g.device->deviceClass(), parts);
  d.plain = source::add_kernels(*d.registry, std::make_shared<const render::exprnodes::Package>());
  return g.drawings.emplace(name, std::move(d)).first->second;
}

// Into the log: what the backend reported since it had counted `before` errors.
void tell_errors(const gpu::Device& device, std::uint64_t before) {
  int told = 0;
  for (const gpu::Incident& i : device.errors(before).incidents)
    if (told++ < 20) std::fprintf(stderr, "palladiond: backend error: %s: %s\n", i.codeName.c_str(), i.text.c_str());
}

// Has the log say so once a set is made, or that it can't be. The driver's reasons are there too, since the request that
// meets a failure may count its errors from after it: they are those after `before`.
void when_made(const LoopGpu& g, const graph::Pipelines& set, std::uint64_t before, std::function<void(double seconds)> well) {
  set.settled([&g, before, well = std::move(well),
               start = std::chrono::steady_clock::now()](const std::string& refused) {
    tell_errors(*g.device, before);
    if (refused.empty()) return well(seconds_since(start));
    std::fprintf(stderr, "palladiond: %s\n", refused.c_str());
  });
}

// Room in the store, once this daemon has added to it: what it made or took is then the last used, and stays. A daemon that finds all
// it needs takes nothing away. A build's sets for previews and masters are 70 MB on an L4, and two builds share most of theirs.
void make_room() {
  const std::string kept = kept_pipelines();
  if (kept.empty()) return;
  if (const std::size_t went = let_go_of_old(kept, std::uintmax_t(2) << 30, 24h * 14))
    std::fprintf(stderr, "palladiond: %zu kept pipelines were let go: longest not used where %s had more than 2 GB, or an older build's not used for "
                 "two weeks\n", went, kept.c_str());
}

// A preset's pipelines, on their way since the first request for them, and begun again where one of them was refused.
std::shared_ptr<const graph::Pipelines> pipelines_for(LoopGpu& g, Drawing& by, const graph::ResolvedPreset& preset) {
  const std::lock_guard l(g.m);
  std::string groups;
  for (const auto& i : preset.table.implementations) groups += i->node + "=" + i->group + ";";
  if (const auto it = by.pipelines.find(groups); it != by.pipelines.end() && !it->second->refused()) return it->second;
  // Beside those of every preset and drawing before: most of one's are another's too, made by now or not.
  const graph::Pipelines* base = nullptr;
  for (const auto& [_, drawing] : g.drawings)
    for (const auto& [__, other] : drawing.pipelines) base = other.get();
  const std::uint64_t before = g.device->errorCount();
  const gpu::Device::PipelineCounts first = g.device->pipelineCounts();
  auto set = source::begin_pipelines(*by.plain, preset, *g.device, base, 0, [&g] { return g.presence.idle(); });
  when_made(
      g, *set, before,
      [&g, first, size = set->size(), made = set->created(), overlay = std::string(preset.group("engine.overlay2d")),
       formulas = schema::EnumNameExprEvaluator(preset.table.settings->expr_evaluator)](double seconds) {
        // The counts are the device's, so what other sets made meanwhile is in them too.
        const gpu::Device::PipelineCounts now = g.device->pipelineCounts();
        std::fprintf(stderr,
                     "palladiond: the frame loop's %zu pipelines were ready in %.2f s, %zu of them made: %s, formulas by %s; the device compiled "
                     "%llu meanwhile and took %llu from the store\n",
                     size, seconds, made, overlay.c_str(), formulas, (unsigned long long)(now.compiled - first.compiled),
                     (unsigned long long)(now.kept - first.kept));
        if (const auto missed = now.missed - first.missed)
          std::fprintf(stderr, "palladiond: the store of pipelines doesn't work with this driver: it was given %llu as kept, and compiled them again\n",
                       (unsigned long long)missed);
        if (now.compiled != first.compiled) make_room();
      });
  return by.pipelines[groups] = std::move(set);
}

[[noreturn]] void end_daemon(const JobRequest& q, const std::string& why) {
  std::fprintf(stderr, "palladiond: %s\n", why.c_str());
  if (!q.hung) std::_Exit(EXIT_FAILURE);
  (*q.hung)(why);
  for (;;) std::this_thread::sleep_for(1h);  // the daemon ends with this thread still here
}

}  // namespace

std::string setting(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

LoopPartsEdit& loop_parts_edit() {
  static LoopPartsEdit edit;
  return edit;
}

void Presence::enter(bool video) {
  std::unique_lock l(m_);
  cv_.wait(l, [&] { return !alone_ && !wanted_; });
  ++in_, ++(video ? videos_ : pictures_);
}

void Presence::leave(bool video) {
  {
    const std::lock_guard l(m_);
    --in_, --(video ? videos_ : pictures_);
    left_ = std::chrono::steady_clock::now();
  }
  cv_.notify_all();
}

bool Presence::idle() const {
  constexpr auto kBetween = 500ms;
  const std::lock_guard l(m_);
  return !in_ && !wanted_ && std::chrono::steady_clock::now() - left_ >= kBetween;
}

bool Presence::try_alone(bool inside) {
  const std::lock_guard l(m_);
  if (alone_ || wanted_ || in_ != (inside ? 1u : 0u)) return false;
  return alone_ = true;
}

bool Presence::alone_but_for_videos() {
  std::unique_lock l(m_);
  ++wanted_;
  cv_.wait(l, [&] { return videos_ || (!alone_ && !in_); });
  --wanted_;
  const bool got = !videos_;
  if (got) alone_ = true;
  l.unlock();
  cv_.notify_all();  // where a video is in the way, for those who waited to come in
  return got;
}

void Presence::over() {
  {
    const std::lock_guard l(m_);
    alone_ = false;
  }
  cv_.notify_all();
}

void Presence::step_out() {
  std::unique_lock l(m_);
  --in_, ++wanted_;
  cv_.notify_all();
  cv_.wait(l, [&] { return !alone_ && !in_; });
  --wanted_, alone_ = true;
}

void Presence::step_in() {
  std::unique_lock l(m_);
  cv_.wait(l, [&] { return !alone_ && !wanted_; });
  ++in_;
}

Running::~Running() {
  if (jobs_.empty()) return;
  bool well = true;
  for (const loop::JobId id : jobs_) {
    const bool ended = engine.wait(id, 0ms);
    if (!ended) engine.cancel(id);
    well &= ended && engine.failure(id) == loop::Failure::None;
  }
  // Of a job that ended well nothing is left that could fail. Any other may have frames on the device yet, whose errors
  // would be the next request's.
  if (!well) settle();
  engine.requestEnded();
  const std::lock_guard l(by_.g.held.m);
  if (by_.g.held.request == &by_) by_.g.held.request = nullptr;
}

loop::JobId Running::add(loop::EngineJob job) {
  const bool guarded = job.spec.cls == loop::Class::Master;
  {
    const std::lock_guard l(by_.g.m);
    jobs_.push_back(job.spec.id = ++by_.g.last_job);
    for (const auto& s : job.spec.streams) by_.g.positions += s.positions;
  }
  bool first = false;  // of the request's that the guard may hold back: it is told once
  if (guarded) {
    const std::lock_guard l(by_.g.held.m);
    first = std::exchange(by_.g.held.request, &by_) != &by_;
    if (first) by_.g.held.told.reset();
  }
  bool paused = false;
  if (first) engine.read([&](const loop::Core& c) { paused = c.loadPaused(); });
  if (paused) {
    // What the guard has said since then is the later word.
    const std::lock_guard l(by_.g.held.m);
    if (!by_.g.held.told) {
      by_.g.held.told = true;
      by_.note("waits: the host's load is above PALLADION_LOAD_CEILING=" + setting("PALLADION_LOAD_CEILING"));
    }
  }
  engine.add(std::move(job));
  return jobs_.back();
}

void Running::extend(loop::JobId id, std::uint32_t had, loop::StreamMore more) {
  {
    const std::lock_guard l(by_.g.m);
    by_.g.positions += more.positions - had;
  }
  engine.extend(id, 0, std::move(more));
}

void Running::wait() {
  while (!engine.wait(jobs_.back(), 1s))
    if (!look()) engine.cancel(jobs_.back());
}

bool Running::look() {
  std::optional<Crowded::Wait> wait;
  for (const loop::JobId id : jobs_)
    if (const auto w = wait ? std::nullopt : engine.othersWait(id)) {
      wait = {w->refused, w->room.others, w->room.card,
              std::chrono::duration_cast<std::chrono::seconds>(std::chrono::nanoseconds(loop::Config{}.othersForNs))};
    }
  const auto who = [&] { return holders(gpu::exportFacts(*by_.g.device).deviceUuid); };
  if (const auto what = crowded_.look(wait, who, std::chrono::steady_clock::now())) by_.note(*what);
  if (wait) return !by_.q.waiting || (*by_.q.waiting)() != Waiting::Gone;  // the other's words say less of the same
  const gpu::Budget& frames = by_.g.device->frameBudget();
  if (const auto what = squeeze_.look(frames.limit(), frames.bound(), frames.used(), std::chrono::steady_clock::now())) by_.note(*what);
  return true;
}

void Running::settle() {
  for (const loop::JobId id : jobs_)
    if (!engine.settle(id, kSettles)) end_daemon(by_.q, "the frame loop did not settle after a job; the daemon ends");
}

void Running::refuse_failure(loop::JobId id) const {
  if (!id) id = jobs_.back();
  const loop::Failure failure = engine.failure(id);
  if (failure == loop::Failure::None) return;
  // Another renderer would find no more room.
  if (const std::string words = crowded_.gave_up(); failure == loop::Failure::OthersHold && !words.empty())
    throw JobError("gave up waiting for memory: " + words + ". Ask again once they have ended.");
  if ((failure == loop::Failure::Impossible || failure == loop::Failure::Instantiation) && !engine.faulted(id)) {
    LoopRefusal said(engine.failureText(id));
    engine.read([&](const loop::Core& c) { said.needs = c.failureNeeds(id); });
    throw said;
  }
  throw JobError(engine.failureText(id));
}

namespace {
template <class T>
T& timed(Laps* laps, const char* part, T& made) {
  if (laps) (*laps)(part);
  return made;
}
}  // namespace

LoopRequest::LoopRequest(const JobRequest& request, const char* name, const W::RenderSettings* settings, For what, Laps* laps,
                         bool draws_3d)
    : q(request), job(name), g(timed(laps, "device", loop_gpu())), in(g.presence, what), settings(settings),
      how(blur_of(*g.device, what, settings)), layers(keeps_layers(*g.device, settings)), light(all_light(settings)),
      quick(quick_light(settings)), plain(plain_light(settings)),
      drawing(timed(laps, "registry", drawing_of(g, overlay_of(settings), layers, how.two_views, World::None, bool(light), quick, plain))),
      laps_(laps), what_(what), draws_3d_(draws_3d), errors_(g.device->errorCount()) {
  preset = preset_on(*drawing.plain);
  if (const std::string overlay = overlay_of(settings); preset->group("engine.overlay2d") != overlay)
    throw LoopRefusal("preset " + preset_name(settings) + " does not draw with the 2D function " + overlay);
  render_epoch = source::render_epoch(build_id(q), *drawing.registry, *g.device);
  device = gpu::backendName(g.device->facts().backend) + (" " + g.device->facts().adapter);
  // Layers in the world are drawn by N5's 2D function; under today's a frame that shows one is refused by name.
  const bool worlds = preset->group("engine.overlay2d") == render::coverage2d::kGroup;
  blur = source::blur_of(*preset, *drawing.registry, how.only_3d,
                         source::keeps_layers(*preset) ? source::Kept::All : worlds ? source::Kept::Worlds : source::Kept::None, how.two_views);
  if (light) blur.all_light = true, blur.beside = false;  // as they are drawn, and so are their keys
  if (const std::uint32_t steps = settings ? settings->shutter_steps() : 0; what == For::Video && steps)
    in_steps->plainly({"`--shutter-steps " + std::to_string(steps) + "` asks for them",
                       g.device->deviceClass() == gpu::DeviceClass::VulkanCore ? "Without a number of steps the engine blurs from two pictures wherever it can." : "", {}});
  else if (what == For::Video && g.device->deviceClass() != gpu::DeviceClass::VulkanCore && !blurred_unasked(settings))  // of that the job says so before it begins
    in_steps->plainly({"a Mac has no quicker way yet", "`--shutter-steps 1` makes a sharp video to look at meanwhile.", {}});
  lap("preset");
}

namespace {
// How a request's sharp frames have the edges of solids drawn, as a group of the kinds that clean them. Without a word of it by samples: those
// kinds are left out, and none of their kernels made. Areas are asked for by name while the exposure's meter, the glow, and glass and cards
// that end at such an edge still read the light of the samples or a correction made for another picture; and on an L4 at 1080p they take
// .5 to .9 ms of a frame, where the rest takes 1.3 to 2.2, and every edge 1.1 to 1.5.
void set_edges(schema::PresetT& p, const W::RenderSettings* s) {
  const std::string asked = s && s->edges() ? s->edges()->str() : "";
  ir::Edges edges = ir::Edges::samples;
  if (!asked.empty()) {
    const ir::EdgesName* const named = ir::edges_of(asked);
    if (!named) throw JobError("no edges \"" + asked.substr(0, 40) + "\": " + std::string(ir::kEdgesNames));
    edges = named->id;
  }
  namespace view3d = palladion::render::view3d;
  for (auto& line : p.class_preferences) {
    if (!view3d::cleans(line->node)) continue;
    if (edges == ir::Edges::samples) line->implementations.clear();
    else line->implementations = {view3d::edge_group(edges == ir::Edges::every ? 2 : view3d::kEdgeContrasts[0])};
  }
}
/// How often the shaders on solids are asked at a pixel (render::materials::Often). `--edges every` asks for all of it in a film too.
void set_asking(schema::PresetT& p, const W::RenderSettings* s, bool video) {
  namespace materials = palladion::render::materials;
  const bool every = !video || (s && s->edges() && s->edges()->str() == "every");
  const std::string group = materials::group_of(every ? materials::Often::Every : finished(s) ? materials::Often::Film : materials::Often::Quick);
  for (auto& line : p.class_preferences)
    if (materials::asks(line->node)) line->implementations = {group};
}
}  // namespace

std::shared_ptr<const graph::ResolvedPreset> LoopRequest::preset_on(const graph::RegistrySnapshot& registry, bool flat) const {
  const std::uint32_t w = settings ? settings->width() : 0, h = settings ? settings->height() : 0;
  const std::string named = preset_name(settings);
  try {
    return source::make_preset(named, registry, *g.device, [&](schema::PresetT& p) {
      std::uint32_t &width = p.settings->output_width, &height = p.settings->output_height;
      if (w && h) width = w, height = h;
      if (const std::uint32_t most = g.device->facts().limits.maxTextureExtent; !width || !height || width > most || height > most)
        throw std::runtime_error("output size " + std::to_string(width) + "x" + std::to_string(height) + " is outside this "
                                 "device's 2D texture limit: each side from 1 to " + std::to_string(most) + " pixels");
      set_shutter(*p.settings, settings);
      if (what_ == For::Openings) eval::choose_shutter(*p.settings, 1, 0);
      if (how.only_3d) eval::choose_shutter(*p.settings, flat ? 1 : 0, kFilmAngle);
      set_look(*p.settings, settings);
      set_moving_places(*p.settings, settings);
      set_output(*p.settings, settings);
      set_edges(p, settings);
      set_asking(p, settings, what_ == For::Video);
      if (!kernels_) return;
      p.settings->expr_evaluator = schema::ExprEvaluator::Kernel;
      for (const auto& line : p.class_preferences)
        if (line->node == graph::kExprSurface || line->implementations == std::vector{std::string(graph::expr_group(schema::ExprEvaluator::Tape))})
          line->implementations = {std::string(graph::expr_group(p.settings->expr_evaluator))};
    });
  } catch (const std::runtime_error& e) {
    throw LoopRefusal("preset " + named + ": " + e.what());
  }
}

std::shared_ptr<const graph::Pipelines> LoopRequest::pipelines(World world) const {
  if (!how.only_3d || draws_3d_) {
    const bool own = world != World::None;
    Drawing& all = own ? drawing_of(g, overlay_of(settings), layers, how.two_views, world, false, quick, plain) : drawing;
    return pipelines_for(g, all, own ? *preset_on(*all.plain) : *preset);
  }
  // No frame of it is drawn from two views, whose pipelines are as many again and take longer than all the others.
  Drawing& steps = drawing_of(g, overlay_of(settings), layers, false, world, false, quick, plain);
  return pipelines_for(g, steps, *preset_on(*steps.plain, true));
}

void open_ahead(const std::filesystem::path& cache_root, std::string_view build_id) {
  if (ipc::renderer_from_env() == "present") return;
  end_at_once();  // the daemon may end while a driver's library is still being opened
  std::thread([roots = Roots{.cache = cache_root}, id = std::string(build_id)] {
    try {
      const JobRequest q{"the first job", roots, {}, {}, id};
      LoopRequest(q, "the first job", nullptr, LoopRequest::For::Pictures).warm();
    } catch (const std::exception&) {
    }
    end_at_once(false);  // a device that is open has said so for itself
  }).detach();
}

void LoopRequest::warm() { pipelines(); }

SavedShaders& saved_shaders() {
  // Made and let go of again: the device finds what it has made once when it is asked for the same code.
  static SavedShaders& all = *new SavedShaders([](const ir::BuiltPackage& built) {
    LoopGpu& g = loop_state();
    {
      const std::lock_guard l(g.m);
      if (!g.device) return;
    }
    ir::Diagnostics d;
    const auto c = ir::parse_container(built.file, ir::Verify::Structure, d);
    const auto package = c ? render::package::Package::open(*c) : nullptr;
    if (!package) return;
    std::vector<std::future<void>> made;
    for (const auto& s : package->shaders())
      made.push_back(std::async(std::launch::async, [&] { g.device->computePipeline({s.module, s.module->entries[0].name, "ahead." + s.name, true}); }));
    for (auto& m : made) m.get();
  }, true);
  static const bool once = (end_at_once(), true);  // its thread may be anywhere in a build
  (void)once;
  return all;
}

namespace {
// Lowers what the frames may take while a request draws layers in a world. The copies its lens makes lie in blocks of memory
// (cpp/gpu/vulkan/device_vk.cpp, TexBlock) that no budget counts whole: idle beside them were up to .9 GB in the films looked
// at, more above 1080p than up to it. These are the most seen and a margin, not a bound, for there is none; where the limit is
// small few frames are under way, and a quarter of it is the most that goes. A pool for
// products' memory in the GPU layer's core, charged by what it holds, takes this and the blocks out. From before the request's
// first frame to its end, so that no frame of a film has less than the one before it, but for a request beside it that
// lowers it by more.
std::shared_ptr<void> lower_frames(LoopGpu& g, std::uint32_t width, std::uint32_t height) {
  if (g.device->facts().backend != gpu::Backend::Vulkan) return {};
  const std::uint64_t by = std::uint64_t(width) * height <= 1920 * 1080 ? 1000ull << 20 : 1500ull << 20;
  const auto set = [&g] {
    const std::uint64_t less = g.lowered.empty() ? 0 : *g.lowered.rbegin();
    g.device->frameBudget().setLimit(g.frames_limit - std::min(less, g.frames_limit / 4));
  };
  {  // not held below: where that fails, it runs what undoes this
    const std::lock_guard l(g.m);
    g.lowered.insert(by);
    set();
  }
  return std::shared_ptr<void>(&g, [by, set](void* p) {
    LoopGpu& of = *static_cast<LoopGpu*>(p);
    const std::lock_guard l2(of.m);
    of.lowered.erase(of.lowered.find(by));
    set();
  });
}
}  // namespace

LoopRequest::Making LoopRequest::make(const source::Brought& brought) {
  Making out;
  const World world = !brought.world || blur.kept == source::Kept::None || light ? World::None : brought.planes ? World::Planes : World::Upright;
  const bool own = world != World::None;
  if (own && !lowered_) lowered_ = lower_frames(g, preset->table.settings->output_width, preset->table.settings->output_height);
  const auto engines = out.pipelines = pipelines(world);
  std::size_t brings = 0;
  lap("pipelines");
  const Drawing& by = own ? drawing_of(g, overlay_of(settings), layers, how.two_views, world, false, quick, plain) : drawing;
  out.registry = by.plain, out.preset = own ? preset_on(*by.plain) : preset;
  out.kept = blur.kept;
  // The interpreter has neither textures nor the registers for all that a field takes: a scene with a formula it can't run is
  // drawn by the kernels, whatever its preset says.
  const auto& formulas = brought.formulas->surfaces();
  kernels_ = std::ranges::any_of(formulas, [](const auto& s) { return s.error.empty() && !s.tape_error.empty(); });
  if ((kernels_ || preset->table.settings->expr_evaluator == schema::ExprEvaluator::Kernel) && !formulas.empty()) {
    out.registry = source::add_kernels(*by.registry, brought.formulas);
    out.preset = preset_on(*out.registry);  // the same key, but of such a scene: a preset names the kernels' group, whichever scene's
    const std::uint64_t before = g.device->errorCount();
    out.pipelines = source::begin_pipelines(*out.registry, *out.preset, *g.device, out.pipelines.get());
    brings += out.pipelines->created();
    if (out.pipelines->created()) when_made(g, *out.pipelines, before, [made = out.pipelines->created()](double seconds) {
      std::fprintf(stderr, "palladiond: the formulas' %zu pipelines were ready in %.3f s\n", made, seconds);
    });
    lap("formulas");
  }
  out.epoch = render::package::render_epoch(render_epoch, brought.shaders.get());
  if (kernels_ && preset->table.settings->expr_evaluator != schema::ExprEvaluator::Kernel) {  // another evaluator than the preset's: frames of their own
    std::vector<std::uint8_t> all(out.epoch.bytes.begin(), out.epoch.bytes.end());
    all.push_back('k');
    out.epoch = ir::blake3(all);
  }
  if (brought.finish || brought.shaders || brought.measured || brought.layers) {
    const auto with = [&](std::shared_ptr<const graph::RegistrySnapshot> registry) {
      if (brought.finish) registry = source::add_finish(*registry);
      if (brought.measured) registry = source::add_meter(*registry);
      if (brought.layers) registry = source::add_layers(*registry);
      return brought.shaders ? source::add_shaders(*registry, brought.shaders) : registry;
    };
    out.registry = with(out.registry);
    out.preset = preset_on(*out.registry);
    // As in pipelines(): for frames that are all flat, by a preset that names no two views.
    const auto drawn = how.only_3d && !draws_3d_ ? preset_on(*with(drawing_of(g, overlay_of(settings), layers, false, world, false, quick, plain).plain), true) : out.preset;
    const std::uint64_t before = g.device->errorCount();
    out.pipelines = source::begin_pipelines(*out.registry, *drawn, *g.device, out.pipelines.get());
    brings += out.pipelines->created();
    if (out.pipelines->created()) when_made(g, *out.pipelines, before, [made = out.pipelines->created()](double seconds) {
      std::fprintf(stderr, "palladiond: the package's own %zu pipelines were ready in %.3f s\n", made, seconds);
    });
    lap("shaders");
  }
  if (brought.shaders) {
    std::string names;
    std::set<std::string> had;
    for (const auto& s : brought.shaders->shaders())
      if (had.insert(s.name).second) names += (names.empty() ? "" : ", ") + s.name;
    std::fprintf(stderr, "palladiond: drawing with the package's shaders %s\n", names.c_str());  // the clients read it (lost_the_gpu)
  }
  if (brought.rows) {
    out.registry = source::add_rows(*out.registry, brought.rows);
    out.preset = preset_on(*out.registry);
    const std::uint64_t before = g.device->errorCount();
    out.pipelines = source::begin_pipelines(*out.registry, *out.preset, *g.device, out.pipelines.get());
    brings += out.pipelines->created();
    if (out.pipelines->created()) when_made(g, *out.pipelines, before, [made = out.pipelines->created()](double seconds) {
      std::fprintf(stderr, "palladiond: the tables' %zu pipelines were ready in %.3f s\n", made, seconds);
    });
    lap("tables");
  }
  if (how.only_3d) out.flat = preset_on(*out.registry, true);
  // 0 for another still of the same package: who waits for a driver sees here whether anything was new (loop_check.py).
  if (out.pipelines != engines) std::fprintf(stderr, "palladiond: the package brings %zu pipelines that the last ones didn't have\n", brings);
  return out;
}

loop::Engine& LoopRequest::engine() {
  // The engine remembers a little of every position it ever had: another in its place now and then costs less than that.
  constexpr std::uint64_t kPositions = 200'000;
  const auto old = [&] {
    const std::lock_guard l(g.m);
    return g.engine && g.positions > kPositions;
  };
  if (old() && g.presence.try_alone(true)) {
    const bool emptied = empty(g);
    if (emptied) g.engine.reset();
    g.presence.over();
    if (!emptied) end_daemon(q, "the frame loop did not settle; the daemon ends");
  }
  const std::lock_guard l(g.m);
  if (g.engine) return *g.engine;
  loop::EngineOptions o;
  o.poolThreads = loop::defaultPoolThreads(loop::usableCpus());
  o.onLoadGuard = [&g = g](bool held, double load) {
    const std::lock_guard l(g.held.m);
    if (!g.held.request) return;
    const bool waited = g.held.told.value_or(false);
    g.held.told = held;
    if (waited == held) return;
    char now[32];
    std::snprintf(now, sizeof now, "%.1f", load);
    const std::string ceiling = "PALLADION_LOAD_CEILING=" + setting("PALLADION_LOAD_CEILING");
    g.held.request->note(held ? "waits: the host's load is " + std::string(now) + ", above " + ceiling
                              : "goes on: the host's load is " + std::string(now) + " (" + ceiling + ")");
  };
  g.positions = 0;
  g.engine = std::make_unique<loop::Engine>(*g.device, std::move(o));
  return *g.engine;
}

bool LoopRequest::let_go() {
  const bool bakes = let_go_of_bakes();
  bool left = false;
  g.presence.alone([&] {
    if (!empty(g)) end_daemon(q, "the frame loop did not settle; the daemon ends");
    left = std::exchange(g.last_request, {}) != std::chrono::steady_clock::time_point{};
  });
  return left || bakes;
}

void LoopRequest::note(const std::string& what) const {
  std::fprintf(stderr, "palladiond: %s %s\n", job, what.c_str());
  if (q.note) (*q.note)(what);
}

LoopRequest::~LoopRequest() {
  const std::lock_guard l(g.m);
  bool keeps = g.engine != nullptr;
#ifdef PLD_LOOP_ENCODER
  keeps |= in.video && g.encoders[0] != nullptr;  // which a video's request alone may touch
#endif
  if (keeps) g.last_request = std::chrono::steady_clock::now();
}

std::uint32_t LoopRequest::widest_window() { return loop::defaultWindow(loop::defaultPoolThreads(loop::usableCpus()), 1); }
std::uint32_t LoopRequest::window() const {
  const auto& of = *preset->table.settings;
  if (light) return std::max(1u, render::traced::at_once(of.output_width, of.output_height, g.device->derivedBudget().limit()));
  return widest_window();
}
std::uint32_t LoopRequest::begun() const {
  // A bound of memory, not of speed. The loop's own count (Event::enough) would begin more of these, and they fill the
  // frame pool: from there on the driver makes and frees chunks for each. It goes once the frames of a queue use one
  // scratch in turn (N4's plan, "Open rows").
  constexpr std::uint32_t kBlurred = 4;
  return (how.two_views || how.only_3d) && (!how.only_3d || draws_3d_) ? kBlurred : 0;
}

std::uint32_t LoopRequest::steps() const { return how.two_views ? 1 : std::max(1u, preset->table.settings->shutter_steps); }

std::string LoopRequest::less(std::uint64_t needs) const {
  const double most = double(g.device->frameBudget().limit()), all = double(needs);
  // By pixels: a Mac's frames of eight steps need .8 GB at 1080p and 4.9 at 4K. Fewer steps save little, since one is drawn after another.
  const std::uint32_t w = preset->table.settings->output_width, h = preset->table.settings->output_height;
  std::string out;
  for (const std::uint32_t side : {1440u, 1080u, 720u, 540u, 360u}) {
    const double by = double(side) / std::min(w, h);
    if (by >= 1 || all * by * by > .95 * most) continue;
    const auto even = [&](std::uint32_t n) { return std::to_string(2 * std::uint32_t(std::lround(n * by / 2))); };
    out = "--size " + even(w) + "x" + even(h) + " should have room for it";
    break;
  }
  return out;
}

loop::EngineJob LoopRequest::job_of(const Making& by, std::shared_ptr<loop::JobSource> from, std::uint32_t positions,
                                    std::shared_ptr<loop::Sink> sink, loop::Class cls) const {
  loop::EngineJob out;
  out.registry = by.registry;
  out.preset = by.preset;
  out.pipelines = by.pipelines;
  out.renderEpoch = by.epoch;
  out.spec.cls = cls;
  out.spec.window = std::min(window(), positions);
  out.spec.begun = begun();
  out.spec.streams.push_back({positions, 0});
  out.source = std::move(from);
  out.sinks.push_back(std::move(sink));
  return out;
}

std::shared_ptr<source::SumsSource> LoopRequest::by_sums(const Making& by, std::function<std::shared_ptr<loop::JobSource>(std::uint32_t)> of,
                                                         std::vector<bool> has, loop::Engine& engine, std::function<void(std::uint32_t, std::uint32_t)> whole) const {
  const std::uint32_t width = preset->table.settings->output_width, height = preset->table.settings->output_height;
  if (!render::traced::at_once(width, height, g.device->derivedBudget().limit()))
    throw LoopRefusal("ALL_LIGHT_UNSUPPORTED: this device has no room to keep the light of a picture of " + std::to_string(width) + "x" + std::to_string(height));
  const auto standing = [&engine, preset = by.preset, registry = by.registry, epoch = by.epoch](const loop::Described& d) { return engine.standing(d, *preset, *registry, epoch); };
  return std::make_shared<source::SumsSource>(source::SumsSource::With{
      .of = std::move(of), .has = std::move(has), .enough = light, .most = render::traced::most_sums(width, height, kMostLightSamples, by.registry->kind(render::traced::kLightSumMaterials) != nullptr),
      .most_samples = float(kMostLightSamples), .standing = standing, .whole = std::move(whole)});
}

ir::Hash LoopRequest::as_good(const ir::Hash& name) const {
  // The registry that names a request's epoch holds no world, and without rays nothing that quick light leaves out of it.
  if (quick || plain) {
    const std::string text = name.hex() + (quick ? " quick light" : " plain light");
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
  }
  if (!light) return name;
  const std::string text = name.hex() + " light within " + std::to_string(std::bit_cast<std::uint32_t>(light.codes)) + " or by samples " + std::to_string(light.samples);
  return ir::blake3({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

void LightGrain::add(const source::SumsSource& of, std::uint32_t frames) {
  for (std::uint32_t k = 0; k < frames; ++k) {
    const auto light = of.state(k);
    if (!light) continue;
    worst = std::max(worst, light->worst), samples = std::max(samples, light->samples);
    const auto met = of.met(k);
    if (met == source::SumsSource::Met::Yes) continue;
    Left& l = met == source::SumsSource::Met::Ended ? ended_ : found_late_;
    l.samples = l.frames++ ? std::min(l.samples, light->samples) : light->samples, l.worst = std::max(l.worst, light->worst);
  }
}
void LightGrain::tell(ir::Diagnostics& d, const render::traced::Enough& asked, const std::string& what) const {
  const auto tenth = [](float x) {
    char t[32];
    std::snprintf(t, sizeof t, "%.1f", x);
    return std::string(t);
  };
  const auto left = [&](const Left& l, const std::string& why) {
    if (!l.frames) return;
    const std::string codes = tenth(asked.codes) + " codes", samples = std::to_string(asked.samples) + " samples a pixel";
    d.add(ir::code("LIGHT_GRAIN_LEFT"), std::to_string(l.frames) + " " + what + (l.frames == 1 ? " was" : "s were") + " given out with places that are off by up to " + tenth(l.worst) + " codes, after " +
                                            std::to_string(std::lround(l.samples)) + " samples a pixel" + (l.frames == 1 ? "" : " at the least") + ", where " +
                                            (asked.codes > 0 && asked.samples ? codes + " or " + samples : asked.codes > 0 ? codes : samples) + " were asked for: " + why);
  };
  left(ended_, "a " + what + " of this size gets no more");
  left(found_late_, "the last of them met light that none before had; asked for with less grain, it goes on from there");
}

void LoopRequest::refuse_on_errors() const {
  if (const std::uint32_t n = errors())
    throw JobError(std::string(job) + ": the GPU backend reported " + std::to_string(n) +
                   " error(s) during this job (see palladiond's log), so its frames are not trusted");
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
  if (!g.presence.alone_but_for_videos()) return;  // it draws, and needs what it holds
  if (g.last_request != std::chrono::steady_clock::time_point{}) {
    drop_encoders(g);
    if (empty(g)) g.last_request = {};
  }
  g.presence.over();
}

bool loop_draws_for_authors() { return loop_state().presence.pictures() != 0; }

bool loop_draws_pictures() {
  // One command asks for its video in several requests, with work of its own between them.
  constexpr auto kBetween = 5s;
  const LoopGpu& g = loop_state();
  if (g.presence.videos()) return true;
  const auto last = g.last_video.load();
  return last != std::chrono::steady_clock::duration{} && std::chrono::steady_clock::now().time_since_epoch() - last < kBetween;
}

namespace {
std::atomic<bool> next_video{true};  // whether it is expected to be the loop's
}
void loop_makes_videos(bool so) { next_video = so; }

namespace {
std::atomic<std::uint32_t> computing{0};
}  // namespace
Computing::Computing()
    : device(*loop_gpu().device),
      name(std::string(gpu::backendName(device.facts().backend)) + " " + device.facts().adapter + " " + device.facts().driver) {
  ++computing;
}
Computing::~Computing() { --computing; }

Beside loop_beside() { return loop_state().presence.videos() || computing ? Beside::Now : next_video ? Beside::Soon : Beside::No; }

}  // namespace palladion::daemon::jobs::detail
