// A package's frames through the frame loop, with their light from all round: for the tests and for pld-sky-frames.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "choose.h"
#include "exact.h"
#include "palladion/gpu/fills.h"
#include "palladion/graph/neighbours.h"
#include "palladion/render/kept/kept.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/graph/preset.h"
#include "palladion/render/sky/gather.h"
#include "palladion/render/sky/mirror.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/raster_outputs.h"

namespace palladion::render::sky::test {

struct FramesAsk {
  std::uint32_t width = 1920, height = 1080, steps = 1;
  std::string group{};  // choose.h's; or "exact.<rays>" (exact.h)
  std::uint32_t workers = 0, window = 0;        // 0: the engine's
  bool film = false;  // of more steps than one: blurred as a film's frames are, from two views and over half of each
  std::function<void(std::uint32_t at, std::span<const std::uint8_t> rgba)> deliver{};
  std::optional<float> edges{};  // one of view.h's kEdgeContrasts; else the engine's
  float angle = 180;  // of a film's shutter
  std::uint32_t overflow = ~0u;  // the frame, by the order they are begun in, whose every capacity is one: it overflows and is drawn again
  bool pictures = false;  // cards in the world are read as pictures, by N5's 2D function
  std::string mirror{};  // one of mirror.h's qualities; the engine's own where empty
  std::string gather{};  // one of gather.h's qualities, or of traced.h's paths; none where empty
  bool beside = true;    // what is mirrored is shared with the frames beside each
  bool keys = false;     // its light is read from key instants (render/kept)
  std::function<void(loop::EngineOptions&)> engine{};  // what else to set
};
struct FramesMade {
  std::string failure;            // "" where all came out
  double seconds = 0;             // from the job's start to its end
  std::vector<ir::Hash> bytes;    // of each frame
  std::uint32_t key_lights = 0;   // key views lit
  std::uint32_t light_keys = 0, read = 0;  // engine.light_key and engine.light_kept made
  std::uint64_t retries = 0, lost = 0;  // frames whose own pools were too small; lost with what they read of another's
  std::uint64_t room = 0;         // bytes of the frame pool that the largest of the frames took, all of its units
  std::uint64_t shared = 0;       // and of the queue's memory, which frames in flight share
  std::uint64_t least = ~0ull;    // of both together, what the frame took that took the least
  std::uint64_t taken = 0;        // the most that the frame budget had lent
  std::uint32_t again = 0;        // frames drawn again
  std::vector<std::uint32_t> again_at;  // and which, by their place in the list
};

inline FramesMade make_frames(gpu::Device& device, const std::shared_ptr<source::SceneWorkers>& workers, const std::vector<std::int64_t>& frames, const FramesAsk& ask) {
  using namespace std::chrono_literals;
  FramesMade out;
  const std::uint32_t many = ask.group.starts_with("exact.") ? std::uint32_t(std::stoul(ask.group.substr(6))) : 0;
  source::Parts parts;
  parts.mirrors = !std::getenv("QUICK");  // as --light quick
  parts.lit = true, parts.light_keys = ask.keys, parts.two_views = ask.film, parts.rows = workers->brought.rows, parts.shaders = workers->brought.shaders, parts.formulas = workers->brought.formulas;
  if (ask.pictures) parts.overlay = "coverage2d";
  const char* const named = std::getenv("PLD_PRESET");
  if (many)
    parts.outputs = [&](graph::Registry& r) {
      loop::register_output_kinds(r), loop::register_fused_outputs(r), view3d::register_raster_outputs(r);
      register_exact(r, many);
    };
  const std::function<void(schema::PresetT&)> change = [&](schema::PresetT& preset) {
    auto& s = *preset.settings;
    s.output_width = ask.width, s.output_height = ask.height, s.shutter_steps = ask.steps, s.shutter_angle = ask.film ? ask.angle : s.shutter_angle;
    for (auto& line : preset.class_preferences) {
      if (!ask.mirror.empty() && (line->node == kSkyMirror || line->node == kMirrorRays)) line->implementations = {ask.mirror};
      if (ask.edges && view3d::cleans(line->node)) line->implementations = {view3d::edge_group(*ask.edges)};
      if (line->node == graph::kRecord && !ask.beside) line->implementations.clear();
      if (line->node == graph::kRecord && ask.beside && !ask.mirror.empty()) line->implementations = {ask.mirror};
    }
    if (!ask.gather.empty()) {
      auto line = std::make_unique<schema::ClassPreferenceT>();
      line->node = ask.gather.starts_with("paths.") ? "engine.light_arrived" : kGather, line->device_class = graph::schema_class(device.deviceClass()), line->implementations = {ask.gather};
      std::erase_if(preset.class_preferences, [&](const auto& l) { return l->node == line->node; });
      preset.class_preferences.push_back(std::move(line));
    }
    if (!many) return choose(preset, ask.group);
    for (auto& line : preset.class_preferences)
      if (line->node == kSkyLight) line->implementations = {ask.group};
  };
  parts.rays = device.facts().rays.enabled;
  loop::EngineJob job;
  job.registry = source::make_registry(device.deviceClass(), parts);
  if (parts.formulas) job.registry = source::add_kernels(*job.registry, parts.formulas);
  if (workers->scene->may_finish()) job.registry = source::add_finish(*job.registry);
  if (parts.shaders) job.registry = source::add_shaders(*job.registry, parts.shaders);  // once, over the finish too
  job.renderEpoch = source::render_epoch(ir::blake3(std::span<const std::uint8_t>()), *job.registry, device);
  job.preset = source::make_preset(named ? named : "preview", *job.registry, device, change);
  // Only what its frames ask for: a test opens device after device, and the whole registry's take minutes on each.
  std::string why;
  job.pipelines = graph::Pipelines::begin(*job.registry, device, nullptr, &why, 0, &*job.preset);
  if (!job.pipelines) throw std::runtime_error(why);
  loop::EngineOptions options;
  options.poolThreads = ask.workers;
  std::mutex m;
  std::vector<graph::CapacityId> capacities;
  std::uint32_t begun = 0;
  if (ask.overflow != ~0u)
    options.onContext = [&](graph::InstanceContext& c) {
      const std::lock_guard lock(m);
      if (begun++ == ask.overflow)
        for (const graph::CapacityId& id : capacities) c.demands[id] = 1;
    };
  options.onInstance = [&](loop::JobId, std::uint32_t at, bool again, const graph::Instance& i) {
    std::uint32_t lit = 0, keyed = 0, read = 0;
    std::uint64_t room = 0, shared = 0;
    gpu::Reservation all;
    for (const graph::Unit& u : i.units) all.also(u.reservation);
    room = all.total(), shared = all.queueScratch + all.queueTextures;
    for (const graph::Unit& u : i.units)
      for (const std::uint32_t w : u.works) {
        if (i.works[w].nodes.empty()) continue;
        const std::string& id = i.works[w].nodes[0]->kind->id;
        lit += id == kKeyLight, keyed += id == kept::kLightKey, read += id == kept::kLightKept;
      }
    const std::lock_guard lock(m);
    // PLD_SIZES=<MB>: what of a frame's memory is that large, by the names of its slots, the largest first.
    if (const char* const least = std::getenv("PLD_SIZES")) {
      std::vector<std::pair<std::uint64_t, std::string>> large;
      for (const graph::Unit& u : i.units)
        for (std::size_t k = 0; k < u.graph.slots.size(); ++k)
          if (const auto& slot = u.graph.slots[k]; slot.bytes >= std::stoull(least) << 20) large.emplace_back(slot.bytes, k < u.labels.slots.size() ? u.labels.slots[k] : "");
      std::ranges::sort(large, std::greater());
      std::fprintf(stderr, "a frame of %.0f MB\n", double(room) / (1 << 20));
      for (const auto& [bytes, name] : large) std::fprintf(stderr, "  %.0f MB  %s\n", double(bytes) / (1 << 20), name.c_str());
    }
    out.key_lights += lit, out.light_keys += keyed, out.read += read, out.room = std::max(out.room, room), out.shared = std::max(out.shared, shared);
    out.least = std::min(out.least, room + shared);
    out.again += again;
    if (again) out.again_at.push_back(at);
    capacities = i.capacities;
  };
  if (ask.engine) ask.engine(options);
  loop::Engine engine(device, options);
  auto source = std::make_shared<source::PackageSource>(workers, frames, job.registry, job.preset, engine.residents(),
                                                        graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, ask.film}, source::ViewBounds::Whole, source::Positions::Frames);
  out.bytes.resize(frames.size());
  media::LoopRawSinkOptions raw;
  raw.format = {ask.width, ask.height, {60, 1}};
  raw.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> b) {
    if (at < out.bytes.size()) out.bytes[at] = ir::blake3(b);
    if (ask.deliver) ask.deliver(at, b);
    return true;
  };
  auto sink = media::createLoopRawSink(raw, &out.failure);
  if (!sink) return out;
  out.failure.clear();
  job.spec.id = 1;
  job.spec.streams.push_back({source->positions(), 0});
  if (ask.window) job.spec.window = ask.window;
  job.source = source;
  job.sinks.push_back(std::move(sink));
  std::jthread lent([&](std::stop_token end) {
    for (; !end.stop_requested(); std::this_thread::sleep_for(500us)) out.taken = std::max(out.taken, device.frameBudget().used());
  });
  const auto start = std::chrono::steady_clock::now();
  engine.add(std::move(job));
  if (!engine.wait(1, 3600s) || !engine.settle(60s)) {
    std::fprintf(stderr, "the job did not end\n");
    std::_Exit(2);
  }
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  lent.request_stop(), lent.join();
  engine.read([&](const loop::Core& c) {
    for (const auto& [id, a] : c.attemptRecords()) out.lost += a.cause == loop::Cause::LostSource;
    out.retries = loop::counters(c).retries;
  });
  if (engine.failure(1) != loop::Failure::None) out.failure = engine.failureText(1);
  return out;
}

/// Whether these frames show memory that nobody wrote, on a device opened with `fills.on` (palladion/gpu/fills.h).
inline gpu::FillsJudged judge_frames(const gpu::Fills& fills, gpu::Device& device, const std::shared_ptr<source::SceneWorkers>& workers, const std::vector<std::int64_t>& frames, const FramesAsk& ask) {
  return fills.judge([&] {
    const FramesMade made = make_frames(device, workers, frames, ask);
    if (!made.failure.empty()) throw std::runtime_error(made.failure);
    std::string all;
    for (const ir::Hash& h : made.bytes) all += h.hex();
    return all;
  });
}

}  // namespace palladion::render::sky::test
