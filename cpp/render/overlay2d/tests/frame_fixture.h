// A frame of today's graph with engine.overlay2d for the node's tests: the registry (today's kinds, the engine's forms,
// N3's tuning, the real composite and this node), the shared frame context (the stand-in for #393) with the node's
// FrameData, today's graph, its plan and an instance on a device.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

#include "fixtures.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::overlay2d::test {

inline std::shared_ptr<const graph::RegistrySnapshot> registry(const Options& o = {},
                                                               const std::function<void(graph::Registry&)>& composite = {}) {
  graph::Registry r;
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  if (composite) {
    ensure_overlay_form(r);
    composite(r);
  } else {
    regions::register_composite(r);
  }
  register_overlay2d(r, o);
  return r.freeze();
}

/// `d` with its 3D section emptied: the view, the overlay steps (and their entities) and the pins kept, `d` pinned. The
/// harness's capture graph is built from it, since its registry holds no engine.view3d implementation for a frame's 3D
/// to lower to; the frame context keeps `d` itself.
inline std::shared_ptr<const scene::FrameDescription> overlay_only(const std::shared_ptr<const scene::FrameDescription>& d) {
  const scene::Scene3& s3 = *d->scene3;
  if (s3.runs.empty() && s3.cards.empty() && !scene::lit(s3)) return d;
  auto p = std::make_shared<scene::FrameDescription>(*d);
  auto empty = std::make_shared<scene::Scene3>();
  empty->hash = scene::scene3_hash(*empty);
  p->scene3 = std::move(empty);
  std::vector<scene::Hash> steps;
  for (const auto& o : p->overlay) steps.push_back(o->hash);
  p->digest = scene::sections_digest(p->view->hash, p->scene3->hash, steps);
  p->pins.push_back(d);
  return p;
}

/// The pipeline warms FrameSetup made itself (none when its caller passes them in): the harness's arms read it.
inline std::uint64_t& setup_warms() {
  static std::uint64_t n = 0;
  return n;
}

/// What N3's over-count check (InstanceContext::count_dispatches) counted, one (unit, pass, dispatches) a record call:
/// FrameSetup's default InstanceContext::recorded_dispatches keeps it, so a test reads it against the declaration
/// (recorded_against_declared). Told on the recording threads.
struct RecordedDispatches {
  std::mutex lock;
  std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint64_t>> calls;
};

struct FrameSetup {
  gpu::Device& device;
  std::shared_ptr<const graph::RegistrySnapshot> reg;
  std::shared_ptr<const graph::Pipelines> pipelines;
  std::optional<graph::ResolvedPreset> preset;
  schema::PresetSettingsT settings;
  std::shared_ptr<const scene::FrameDescription> d;
  std::shared_ptr<const FrameData> data;
  std::unique_ptr<regions::FrameContext> ctx;
  std::optional<graph::Graph> graph;
  std::optional<graph::Canonical> canon;
  std::shared_ptr<const graph::Plan> plan;
  std::unique_ptr<graph::LocalResolver> resolver;
  graph::InstanceContext ic;
  std::shared_ptr<RecordedDispatches> recorded = std::make_shared<RecordedDispatches>();
  std::string error;

  /// Everything up to the instance. `answer` is the resolver's answer for every Shared product (the overlay's).
  FrameSetup(gpu::Device& dev, std::shared_ptr<const graph::RegistrySnapshot> r,
             std::shared_ptr<const scene::FrameDescription> desc, overlay2d::Resources paths, bool ids = true,
             graph::Answer answer = graph::Answer::Keep, std::uint32_t steps = 1, std::uint32_t width = 160,
             std::uint32_t height = 90, std::vector<std::pair<std::string, std::uint64_t>> tuning = {},
             std::shared_ptr<const graph::Pipelines> warmed = {}, int wide_w = 64,
             std::shared_ptr<const FrameData> held = {})
      : device(dev), reg(std::move(r)), d(std::move(desc)) {
    // `warmed`: the registry's pipelines on this device, warmed once by a caller that runs many frames.
    if (!warmed) ++setup_warms();
    pipelines = warmed ? std::move(warmed) : graph::Pipelines::warm(*reg, device, nullptr, &error);
    if (!pipelines) return;
    auto p = graph::builtin_preset("preview", *reg);
    if (!p) {
      error = "no preview preset";
      return;
    }
    p->settings->shutter_steps = steps;
    p->settings->output_width = width;
    p->settings->output_height = height;
    if (!tuning.empty() && !p->tuning) p->tuning = std::make_unique<schema::TuningT>();
    for (auto& [name, value] : tuning) {
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = name;
      t->value = value;
      p->tuning->entries.push_back(std::move(t));
    }
    settings = *p->settings;
    preset = graph::resolve_preset(*p, *reg, device.deviceClass(), device.facts(), &error);
    if (!preset) return;
    // D11's width; the harness's width sweep sets it, production runs at 64. `held`: the same frame's data from an
    // earlier setup, its strips already built.
    data = held ? std::move(held) : FrameData::make(*d, wide_w);
    ctx = std::make_unique<regions::FrameContext>(d, settings, std::move(paths), regions::Producers{data, nullptr, nullptr});
    // The capture registry (no view3d) lowers the overlay-only projection; the node's own tests use the real
    // composite's registry and the description as it is.
    const bool capture = std::none_of(reg->implementations().begin(), reg->implementations().end(),
                                      [](const auto& i) { return i->kind == "engine.view3d"; });
    auto built = graph::build_today(capture ? *overlay_only(d) : *d, *reg, {{}, false, ids});
    if (!built.graph) {
      error = built.errors.at(0).to_string();
      return;
    }
    graph.emplace(std::move(*built.graph));
    canon.emplace(graph::canonical(*graph));
    auto lowered = graph::lower(canon->shape, *preset, *reg);
    if (!lowered.plan) {
      error = lowered.error;
      return;
    }
    plan = lowered.plan;
    resolver = std::make_unique<graph::LocalResolver>(device, device.derivedBudget());
    resolver->policy = [answer](const graph::ProductRequest&) { return answer; };
    ic.graph = &*graph;
    ic.canonical = &*canon;
    ic.plan = plan.get();
    ic.registry = reg;
    ic.preset = &*preset;
    ic.resolver = resolver.get();
    ic.pipelines = pipelines;
    ic.device = &device;
    ic.frame = ctx->context();
    ic.count_dispatches = true;  // test-only: a record call over its Cost::dispatches fails by name
    ic.recorded_dispatches = [log = recorded](std::uint32_t u, std::uint32_t p, std::uint64_t n) {
      std::lock_guard<std::mutex> g(log->lock);
      log->calls.emplace_back(u, p, n);
    };
  }
};

/// The graph passes the overlay node's resolve recorded in `unit`, in order: one uncut, one per chunk when cut.
inline std::vector<std::uint32_t> overlay_passes(const graph::Unit& u) {
  std::vector<std::uint32_t> out;
  for (std::uint32_t p = 0; p < u.labels.passes.size(); ++p)
    if (u.labels.passes[p].find(kResolvePass) != std::string::npos) out.push_back(p);
  return out;
}

/// The recorded count against the declared one, for every resolve chunk of `unit` that declares a Cost (by name, each
/// finding): under the fused form and the boundary cut (declared 1) every chunk's record call was counted and made
/// exactly its declared dispatches, N3's rule for a Calibrated row (the coordinator's rule 17) held of every lowering;
/// under the Separate comparison arm (declared 2, Provisional) one or two, the lists the chunk
/// reaches. A chunk of an empty list recording 0 is let through by name in `awaiting` where given (the boundary cut's
/// complementary set emits none, so a case there is a regression the caller fails on). Reads FrameSetup's log (a test
/// that installs its own recorded_dispatches has none).
inline std::vector<std::string> recorded_against_declared(FrameSetup& f, const graph::Instance& in, std::uint32_t unit,
                                                          std::vector<std::string>* awaiting = nullptr) {
  std::vector<std::string> out;
  std::map<std::uint32_t, std::uint64_t> counted;
  {
    std::lock_guard<std::mutex> g(f.recorded->lock);
    for (const auto& [u, p, n] : f.recorded->calls)
      if (u == unit && !counted.emplace(p, n).second) out.push_back("pass " + std::to_string(p) + " counted twice");
  }
  const graph::Unit& un = in.units[unit];
  for (std::uint32_t p : overlay_passes(un)) {
    const graph::PassSite& s = un.passes[p];
    const graph::PassCut& cut = in.works[s.work].cuts[s.tmpl];
    if (!cut.estimated) continue;  // a class with no row: no Cost, so N3's check counts nothing
    const std::string where = un.labels.passes[p] + " (pass " + std::to_string(p) + ", chunk " +
                              std::to_string(s.chunk.index) + " of " + std::to_string(s.chunk.count) + ")";
    const auto it = counted.find(p);
    if (it == counted.end()) {
      out.push_back(where + ": not counted");
      continue;
    }
    const std::uint64_t n = it->second;
    if (n == 0 && cut.extent == 0 && in.works[s.work].fragment->passes[s.tmpl].name != kResolvePass) {
      if (awaiting) awaiting->push_back(where + ": an empty list's chunk, recorded 0 (the complementary set emits none)");
      continue;
    }
    if (cut.dispatches == 1 ? n != cut.dispatches : (n < 1 || n > cut.dispatches))
      out.push_back(where + ": recorded " + std::to_string(n) + ", declared " + std::to_string(cut.dispatches));
  }
  return out;
}

// Admits, prepares and records unit `u`, and submits its segments. Returns the recording, or null with the error.
struct Recorded {
  std::shared_ptr<gpu::Frame> frame;
  std::shared_ptr<gpu::Recording> rec;
  std::string error;
};
inline Recorded record_unit(FrameSetup& f, const graph::Instance& in, std::uint32_t u, bool submit = true,
                            std::vector<std::string>* awaiting = nullptr) {
  Recorded r;
  const graph::Unit& unit = in.units[u];
  auto a = f.device.admit(f.device.frameBudget(), unit.reservation);
  if (!a.frame) {
    r.error = "not admitted: " + a.what;
    return r;
  }
  r.frame = a.frame;
  if (!graph::prepare(in, u, *a.frame, f.ic, &r.error)) return r;
  r.rec = f.device.record(a.frame, unit.graph, unit.bindings, unit.labels);
  if (r.rec->state() != gpu::RecordingState::Recording) {
    r.error = "refused: " + r.rec->refusal();
    return r;
  }
  if (!graph::record(in, u, *r.rec, f.device, f.ic, &r.error)) return r;
  for (const std::string& why : recorded_against_declared(f, in, u, awaiting)) ADD_FAILURE() << why;
  if (submit)
    for (std::uint32_t s = 0; s < unit.graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{r.rec, s};
      if (f.device.submit({&seg, 1}) == 0) r.error = "submit refused: " + r.rec->refusal();
    }
  return r;
}

/// The first of them, or none.
inline std::optional<std::uint32_t> overlay_pass(const graph::Unit& u) {
  const auto all = overlay_passes(u);
  return all.empty() ? std::nullopt : std::optional<std::uint32_t>(all.front());
}

// A forced cut to the finest chunk through N3's lowering: STAND-INS, test inputs never taken by production. The
// fixture's row on both classes has no fixed term and a per-group term equal to the bound, so a chunk of one group is
// estimated at the bound (N3 holds an estimate at or under dispatch_ns) and two groups are over: every chunk is one
// workgroup. The case's preset sets dispatch_ns to that bound (vulkan_core holds none by default).
inline constexpr std::uint64_t kStandInBoundNs = 8'000'000;
inline Options finest_stand_in(Options o = {}) {
  graph::Cost c;
  c.unit = graph::Cost::Fs::fs(kStandInBoundNs * 1'000'000);
  // No fixed term to count; the form sets the declared dispatches (node.h's form_dispatches). The boundary cut's two
  // rows are the same row.
  o.costs = {{gpu::DeviceClass::AppleTile, c, c, c}, {gpu::DeviceClass::VulkanCore, c, c, c}};
  return o;
}
inline std::pair<std::string, std::uint64_t> stand_in_bound() { return {"dispatch_ns", kStandInBoundNs}; }

// A forced cut of `groups` groups a chunk (the same STAND-IN row at a `groups`-th of the bound a group, under the same
// bound).
inline Options cut_stand_in(std::uint32_t groups, Options o = {}) {
  graph::Cost c;
  c.unit = graph::Cost::Fs::fs(kStandInBoundNs * 1'000'000 / groups);
  o.costs = {{gpu::DeviceClass::AppleTile, c, c, c}, {gpu::DeviceClass::VulkanCore, c, c, c}};
  return o;
}

// A prime, so on a frame whose simple groups are not a multiple of it one chunk holds the simple list's tail and the
// complex list's head, which the fused form runs in its one dispatch (node.h's ResolveForm).
inline constexpr std::uint32_t kStraddleGroups = 7;
inline Options straddle_stand_in(Options o = {}) { return cut_stand_in(kStraddleGroups, std::move(o)); }

}  // namespace palladion::render::overlay2d::test
