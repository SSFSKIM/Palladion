// A frame of today's graph with N5's group for engine.overlay2d, for the
// node's tests: the registry, the frame's data, its plan and instance on a
// device. The composite is overlay2d's capture, which copies every step's
// Y5 and the ids of the first into Readback memory, so what is read back is
// the node's own bytes.
#pragma once
#include <gtest/gtest.h>

#include <chrono>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../../overlay2d/tests/capture.h"
#include "../../overlay2d/tests/fixtures.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/scene/hashes.h"
#include "palladion/shaders/pld_coverage2d_control_shaders.h"

namespace palladion::render::coverage2d::test {

using Frame = std::shared_ptr<const scene::FrameDescription>;
using Tuning = std::vector<std::pair<std::string, uint64_t>>;
using overlay2d::test::Fixture;
using overlay2d::test::fixtures;
using overlay2d::test::PathStore;

// A composite whose one pass takes the steps in turn into one slot, as the
// real one sums them, so `stream_steps` moves it. Every step must be there.
inline void register_stepped_capture(graph::Registry& r) {
  using namespace graph;
  std::string error;
  Component y5;
  y5.name = "records", y5.kind = gpu::SlotKind::Bytes, y5.record_bytes = 16, y5.memory = gpu::Memory::Readback;
  Implementation i;
  i.kind = "engine.composite";
  i.id = "check.coverage2d.stepped";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  if (!r.add_form({overlay2d::test::kCaptureY5, {y5}, "exact"}, &error)) throw std::logic_error(error);
  i.forms = {overlay2d::test::kCaptureY5, {}, {{}, {regions::kOverlay}}};
  i.exec.modules = {controls::coverage2d_fold()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{controls::coverage2d_fold(), "coverage_fold", "coverage2d.fold"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    PassTemplate p;
    p.name = "capture.fold";
    p.repeat = Axis::Step;
    p.cost = Cost{Cost::Fs::fs(1'000'000'000'000), {}, {}};
    p.uses.push_back({SlotRef::input(1, SlotRef::kStep), gpu::Access::Read, gpu::kStageCompute});
    UseTemplate sum{SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCompute};
    sum.accumulate = true;
    p.uses.push_back(sum);
    Fragment f;
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) {
    const auto& settings = regions::FrameContext::from(c.frame).settings;
    return std::vector<std::vector<uint64_t>>{{uint64_t(c.width) * c.height * 16 * settings.shutter_steps}};
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) {
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const uint32_t pixels = c.width * c.height;
    const struct {
      uint64_t step, kept;
      uint32_t pixels, first;
    } push{e->address(c.uses[0][0]), e->address(c.uses[1][0]), pixels, pixels * c.repetition};
    e->dispatch(c.pipelines[0], &push, sizeof push, (pixels + 255) / 256);  // to 65,535 groups: 4K
    e->end();
  };
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
  for (const auto cls : i.classes)
    if (!r.prefer(i.kind, cls, {i.id}, &error)) throw std::logic_error(error);
}

// `group`: which of the two a preset resolves to, N5's or today's.
inline std::shared_ptr<const graph::RegistrySnapshot> registry(const Options& o = {}, const char* group = kGroup,
                                                              bool stepped = false) {
  graph::Registry r;
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  overlay2d::ensure_overlay_form(r);
  if (stepped) register_stepped_capture(r);
  else overlay2d::test::register_capture(r);
  // Beside the overlay node of today, as S will find it.
  overlay2d::Options today;
  today.line = false;
  overlay2d::register_overlay2d(r, today);
  register_coverage2d(r, o);
  std::string error;
  for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kKind, c, {group}, &error)) throw std::logic_error(error);
  return r.freeze();
}

// The member by id; every other group takes its first.
struct Member final : graph::Chooser {
  std::string id;
  uint32_t asked = 0;
  explicit Member(std::string m) : id(std::move(m)) {}
  uint32_t choose(std::string_view kind, std::string_view, std::span<const std::string> members) override {
    if (kind != kKind || members.size() < 2) return 0;
    ++asked;
    for (uint32_t i = 0; i < members.size(); ++i)
      if (members[i] == id) return i;
    throw std::logic_error("no member " + id);
  }
};

// The capture's registry has no engine.view3d, so the graph is built from
// the overlay alone. The frame context keeps the description itself.
inline Frame overlay_only(const Frame& d) {
  const scene::Scene3& s3 = *d->scene3;
  if (s3.draws.empty() && s3.cards.empty() && s3.lights.empty() && s3.environment == scene::Vec3{0, 0, 0}) return d;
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

struct Size {
  uint32_t width = 160, height = 90;
};

struct NodeFrame {
  gpu::Device& device;
  Frame d;
  schema::PresetSettingsT settings;
  std::shared_ptr<const graph::Pipelines> pipelines;
  std::optional<graph::ResolvedPreset> preset;
  std::shared_ptr<const FrameData> data;
  std::unique_ptr<regions::FrameContext> context;
  std::optional<graph::Graph> graph;
  std::optional<graph::Canonical> canonical;
  std::shared_ptr<const graph::Plan> plan;
  std::unique_ptr<graph::LocalResolver> resolver;
  graph::InstanceContext ic;
  std::string error;
  bool ids;

  NodeFrame(gpu::Device& dev, std::shared_ptr<const graph::RegistrySnapshot> reg, Frame frame,
            regions::ResourceFn paths, Size size = {}, uint32_t steps = 1, const Tuning& tuning = {},
            graph::Chooser* chooser = nullptr, std::shared_ptr<const graph::Pipelines> warmed = {}, bool with_ids = true)
      : device(dev), d(std::move(frame)), pipelines(std::move(warmed)), ids(with_ids) {
    if (!pipelines) pipelines = graph::Pipelines::warm(*reg, device, nullptr, &error);
    if (!pipelines) return;
    auto p = graph::builtin_preset("preview", *reg);
    if (!p) {
      error = "no preview preset";
      return;
    }
    p->settings->shutter_steps = uint16_t(steps);
    p->settings->output_width = size.width;
    p->settings->output_height = size.height;
    if (!tuning.empty() && !p->tuning) p->tuning = std::make_unique<schema::TuningT>();
    for (const auto& [name, value] : tuning) {
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = name, t->value = value;
      p->tuning->entries.push_back(std::move(t));
    }
    settings = *p->settings;
    preset = graph::resolve_preset(*p, *reg, device.deviceClass(), device.facts(), &error);
    if (!preset) return;
    data = FrameData::make(d);
    regions::Producers producers;
    if (preset->group(kKind) == kGroup) producers.coverage = data;
    else producers.overlay = overlay2d::FrameData::make(*d);
    context = std::make_unique<regions::FrameContext>(d, settings, std::move(paths), std::move(producers));
    auto built = graph::build_today(*overlay_only(d), *reg, {{}, false, ids});
    if (!built.graph) {
      error = built.errors.at(0).to_string();
      return;
    }
    graph.emplace(std::move(*built.graph));
    canonical.emplace(graph::canonical(*graph));
    auto lowered = graph::lower(canonical->shape, *preset, *reg);
    if (!lowered.plan) {
      error = lowered.error;
      return;
    }
    plan = lowered.plan;
    resolver = std::make_unique<graph::LocalResolver>(device, device.derivedBudget());
    resolver->policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
    ic.graph = &*graph;
    ic.canonical = &*canonical;
    ic.plan = plan.get();
    ic.registry = std::move(reg);
    ic.preset = &*preset;
    ic.resolver = resolver.get();
    ic.chooser = chooser;
    ic.pipelines = pipelines;
    ic.device = &device;
    ic.frame = context->context();
    ic.count_dispatches = true;
  }
};

struct Pixels {
  uint32_t width = 0, height = 0, steps = 0;
  std::vector<uint32_t> y5;   // four words a pixel, step after step
  std::vector<uint32_t> ids;  // of the first step
  std::vector<std::vector<uint32_t>> found;  // the check build's, a slot each
  uint32_t passes = 0;        // of the node, all steps
  // Of a frame recorded with the graph's timing on: each bracket's passes,
  // by the first one's label, and its GPU time.
  std::vector<std::pair<std::string, uint64_t>> times;
  bool operator==(const Pixels& o) const { return y5 == o.y5 && ids == o.ids; }
};

// The graph passes of the node in `u`, by the name's start.
inline std::vector<uint32_t> node_passes(const graph::Unit& u, std::string_view name = "coverage2d.") {
  std::vector<uint32_t> out;
  for (uint32_t p = 0; p < u.labels.passes.size(); ++p)
    if (u.labels.passes[p].find(name) != std::string::npos) out.push_back(p);
  return out;
}

struct Recorded {
  std::shared_ptr<gpu::Frame> frame;
  std::shared_ptr<gpu::Recording> recording;
  std::string error;
};
// `on`: the frame a retry's unit continues; without one it is admitted.
inline Recorded record_unit(NodeFrame& f, const graph::Instance& in, uint32_t u, std::shared_ptr<gpu::Frame> on = {}) {
  Recorded r;
  const graph::Unit& unit = in.units[u];
  if (unit.continues.has_value() != bool(on)) {
    r.error = on ? "a frame for a unit that continues none" : "no frame for a unit that continues one";
    return r;
  }
  if (on) {
    r.frame = std::move(on);
    if (const auto more = graph::growth(unit, *r.frame))
      if (r.frame->grow(gpu::kWholeFrame, more, nullptr) != gpu::Grow::Granted) {
        r.error = "not grown";
        return r;
      }
  } else {
    auto a = f.device.admit(f.device.frameBudget(), unit.reservation);
    if (!a.frame) {
      r.error = "not admitted: " + a.what;
      return r;
    }
    r.frame = a.frame;
  }
  if (!graph::prepare(in, u, *r.frame, f.ic, &r.error)) return r;
  r.recording = f.device.record(r.frame, unit.graph, unit.bindings, unit.labels);
  if (r.recording->state() != gpu::RecordingState::Recording) r.error = "refused: " + r.recording->refusal();
  else graph::record(in, u, *r.recording, f.device, f.ic, &r.error);
  return r;
}

// Runs an instance to the end and gives what the node wrote. With `keep`,
// it records on that frame if there is one, and leaves the frame there for
// a retry instead of releasing it.
inline Pixels run(NodeFrame& f, const graph::Instance& in, std::string& error, std::shared_ptr<gpu::Frame>* keep = nullptr) {
  Pixels p{f.settings.output_width, f.settings.output_height, f.settings.shutter_steps, {}, {}, {}, 0, {}};
  if (in.units.size() != 1) {
    error = "expected one unit, not " + std::to_string(in.units.size());
    return p;
  }
  const graph::Unit& u = in.units[0];
  p.passes = uint32_t(node_passes(u).size());
  Recorded r = record_unit(f, in, 0, keep ? std::move(*keep) : nullptr);
  const auto release = [&] {
    if (keep) *keep = r.frame;
    else if (r.frame) r.frame->release();
  };
  if (!r.error.empty()) {
    error = r.error;
    release();
    return p;
  }
  const uint64_t plane = uint64_t(p.width) * p.height;
  const uint64_t tiles = uint64_t((p.width + 15) / 16) * ((p.height + 15) / 16);
  p.y5.assign(plane * 4 * p.steps, 0);
  p.ids.assign(plane, 0);
  int captured = 0;
  std::vector<uint8_t> taken(u.graph.slots.size(), 0);
  r.recording->onSegment([&, raw = r.recording.get()](gpu::SegmentEvent&) {
    for (uint32_t i = 0; i < u.graph.slots.size(); ++i) {
      if (taken[i] || u.graph.slots[i].memory != gpu::Memory::Readback) continue;
      const auto bytes = raw->readback(i);
      if (bytes.empty()) continue;
      taken[i] = 1;
      if (bytes.size() == p.y5.size() * 4) std::memcpy(p.y5.data(), bytes.data(), bytes.size()), captured |= 1;
      else if (bytes.size() == p.ids.size() * 4) std::memcpy(p.ids.data(), bytes.data(), bytes.size()), captured |= 2;
      else if (bytes.size() == tiles * kFoundWords * 4) {
        auto& w = p.found.emplace_back(tiles * kFoundWords);
        std::memcpy(w.data(), bytes.data(), bytes.size());
      }
    }
  });
  gpu::Serial last = 0;
  for (uint32_t s = 0; s < u.graph.segments.size(); ++s) {
    const gpu::SegmentRef seg{r.recording, s};
    last = f.device.submit({&seg, 1});
    if (!last) error = "submit refused: " + r.recording->refusal();
  }
  try {
    const gpu::Completion done = f.device.wait(last);
    if (done.outcome != gpu::Outcome::Completed) error = "not completed: " + done.what;
    else if (captured != (f.ids ? 3 : 1)) error = "not captured";
  } catch (const std::exception& e) {
    error = std::string("not completed: ") + e.what();
  }
  for (uint32_t q = 0, open = UINT32_MAX; error.empty() && q < u.passes.size(); ++q) {
    if (u.passes[q].kind != graph::PassSite::Kind::Timestamp) continue;
    if (open == UINT32_MAX) {
      open = q;
      continue;
    }
    const auto stamp = [&](uint32_t pass) {  // Metal may still be checking its bracket
      auto at = r.recording->timestamp(pass);
      for (int k = 0; k < 200 && at == gpu::kTimestampNotYet; ++k) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        at = r.recording->timestamp(pass);
      }
      return at == gpu::kTimestampNotYet ? std::nullopt : at;
    };
    const auto a = stamp(open), b = stamp(q);
    if (a && b) p.times.push_back({u.labels.passes[open + 1], *b - *a});
    else error = "no time for " + u.labels.passes[open + 1];
    open = UINT32_MAX;
  }
  release();
  return p;
}
inline Pixels run(NodeFrame& f, std::string& error) {
  if (!f.error.empty()) {
    error = f.error;
    return {};
  }
  const graph::Instantiated in = graph::instantiate(f.ic);
  if (!in.instance) {
    error = in.error;
    return {};
  }
  return run(f, *in.instance, error);
}

// The same pixels from P, which finishes every step without a GPU. An
// absent step is zero, and so are the ids of an absent first one.
inline Pixels finished(const NodeFrame& f) {
  Pixels p{f.settings.output_width, f.settings.output_height, f.settings.shutter_steps, {}, {}, {}, 0, {}};
  const uint64_t plane = uint64_t(p.width) * p.height;
  p.y5.assign(plane * 4 * p.steps, 0);
  p.ids.assign(plane, 0);  // and stay so if none are asked for
  for (uint32_t k = 0; k < p.steps && !f.d->overlay.empty(); ++k) {
    const auto& step = f.d->overlay[f.d->overlay.size() == 1 ? 0 : k];
    const Overlay* o = step ? f.data->finished(step->hash) : nullptr;
    if (!o) continue;
    std::memcpy(p.y5.data() + plane * 4 * k, o->pixels.data(), plane * sizeof(Y5));
    if (k == 0 && f.ids) p.ids = o->entity;
  }
  return p;
}

// A price that makes one unit of any axis the whole bound: every chunk is
// one tile. Test inputs, never taken by production.
inline constexpr uint64_t kFinestNs = 8'000'000;
inline Options finest(Options o = {}) {
  graph::Cost c;
  c.unit = graph::Cost::Fs::fs(kFinestNs * 1'000'000);
  o.costs = {{gpu::DeviceClass::AppleTile, c, c, c, c}, {gpu::DeviceClass::VulkanCore, c, c, c, c}};
  return o;
}
inline Tuning finest_bound() { return {{"dispatch_ns", kFinestNs}}; }

}  // namespace palladion::render::coverage2d::test
