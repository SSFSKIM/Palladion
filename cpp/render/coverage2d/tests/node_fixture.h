// A frame of today's graph with N5's group for engine.overlay2d, for the
// node's tests: the registry, the frame's data, its plan and instance on a
// device. The composite is overlay2d's capture, which copies every step's
// Y5 and the ids of the first into Readback memory, so what is read back is
// the node's own bytes.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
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
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/frame_parts.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/loop/residency.h"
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

// A composite that reads the overlay as the real one does, by the tiles'
// records, and keeps every step's pixels and records. `stepped`: one pass
// takes the steps in turn into one slot, as the real one sums them, so
// `stream_steps` moves it; then every step must be there, and no ids are kept.
inline void register_tiled_capture(graph::Registry& r, bool stepped) {
  using namespace graph;
  using overlay2d::test::kCaptureIds;
  static constexpr char kForm[] = "check.coverage2d.expanded.v1";
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(error);
  };
  Component y5;
  y5.name = "pixels", y5.kind = gpu::SlotKind::Bytes, y5.record_bytes = 16, y5.memory = gpu::Memory::Readback;
  Component records = y5, ids = y5;
  records.name = "records", ids.name = "ids", ids.record_bytes = 4;
  Implementation i;
  i.kind = "engine.composite";
  i.id = "check.coverage2d.capture";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  require(r.add_form({kForm, {y5, records}, "exact"}, &error));
  require(r.add_form({kCaptureIds, {ids}, "exact"}, &error));
  i.forms = {kForm, kCaptureIds, {{}, {regions::kOverlayTiled}}};
  i.exec.modules = {controls::coverage2d_expand()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{controls::coverage2d_expand(), "coverage_expand", "coverage2d.expand"}};
  i.exec.plan = [stepped](std::span<const NodeShape> shapes, const PlanContext& pc) {
    using enum gpu::Access;
    const NodeShape& n = shapes.front();
    const auto& overlay = n.inputs[1];
    const auto absent = [&](size_t e) { return overlay.empty() || overlay[e].from == InputShape::From::Absent; };
    Fragment f;
    PassTemplate p;
    p.cost = Cost{Cost::Fs::fs(1'000'000'000'000), {}, {}};
    if (stepped) {
      p.name = "capture.fold";
      p.repeat = Axis::Step;
      for (const uint32_t part : {regions::OverlayPixels, regions::OverlayTiles})
        p.uses.push_back({SlotRef::input(1, SlotRef::kStep, part), Read, gpu::kStageCompute});
      UseTemplate sum{SlotRef::output(Port::Main), Write, gpu::kStageCompute};
      sum.accumulate = true;
      p.uses.push_back(sum);
      f.passes.push_back(std::move(p));
      return f;
    }
    for (uint32_t k = 0; k < pc.shutter_steps; ++k) {
      const uint32_t e = overlay.size() == 1 ? 0 : k;
      PassTemplate q = p;
      q.name = "capture.step" + std::to_string(k);
      const uint32_t stage = absent(e) ? gpu::kStageCopy : gpu::kStageCompute;
      if (absent(e)) q.kind = gpu::PassKind::Fill, q.cost.reset();
      else
        for (const uint32_t part : {regions::OverlayPixels, regions::OverlayTiles})
          q.uses.push_back({SlotRef::input(1, int32_t(e), part), Read, stage});
      q.uses.push_back({SlotRef::output(Port::Main, 0), Write, stage, uint16_t(k), uint16_t(pc.shutter_steps)});
      if (absent(e)) {  // a Fill writes one slot
        f.passes.push_back(q);
        q.name += ".records", q.uses.clear();
      }
      q.uses.push_back({SlotRef::output(Port::Main, 1), Write, stage, uint16_t(k), uint16_t(pc.shutter_steps)});
      f.passes.push_back(std::move(q));
    }
    if (n.ids) {
      PassTemplate q;
      q.name = "capture.ids";
      q.kind = absent(0) ? gpu::PassKind::Fill : gpu::PassKind::Copy;
      if (!absent(0)) q.uses.push_back({SlotRef::input(1, 0, 0, Port::Ids), Read, gpu::kStageCopy});
      q.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCopy});
      f.passes.push_back(std::move(q));
    }
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) {
    const uint64_t steps = regions::FrameContext::from(c.frame).settings.shutter_steps, pixels = uint64_t(c.width) * c.height;
    return std::vector<std::vector<uint64_t>>{{pixels * 16 * steps, regions::overlay_tile_bytes(c.width, c.height) * steps},
                                              {pixels * 4}};
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [stepped](RecordContext& c) {
    const uint64_t pixels = uint64_t(c.width) * c.height, records = regions::overlay_tile_bytes(c.width, c.height);
    if (c.tmpl.name == "capture.ids") {
      if (c.tmpl.kind == gpu::PassKind::Fill) c.list.fill(c.pass, 0, pixels * 4, 0);
      else c.list.copy(c.pass, 0, 0, pixels * 4, 0, c.width * 4);
      return;
    }
    const uint32_t step = stepped ? c.repetition : uint32_t(std::stoul(c.tmpl.name.substr(sizeof "capture.step" - 1)));
    if (c.tmpl.kind == gpu::PassKind::Fill) {
      const uint64_t bytes = c.tmpl.name.ends_with(".records") ? records : pixels * 16;
      c.list.fill(c.pass, bytes * step, bytes, 0);
      return;
    }
    gpu::PassEncoder* e = c.open();
    if (!e) return;
    const uint32_t kept = c.uses[2][0], kept_records = stepped ? c.uses[2][1] : c.uses[3][0];
    const struct {
      uint64_t pixels, tiles, kept, records;
      uint32_t width, height, step, pad = 0;
    } push{e->address(c.uses[0][0]), e->address(c.uses[1][0]),
           e->address(kept), e->address(kept_records), c.width, c.height, step};
    e->dispatch(c.pipelines[0], &push, sizeof push, (c.width + 15) / 16, (c.height + 15) / 16);
    e->end();
  };
  require(r.add_implementation(i, &error));
  for (const auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

// Most checks are of one member at a time, and to the bit.
inline Options records(Options o = {}) {
  o.members = Options::Members::Records, o.exact = true;
  return o;
}
// Both, the front passes wherever they fit.
inline Options fronted(Options o = {}) {
  o.members = Options::Members::Both, o.exact = true;
  o.front_from = 0;
  return o;
}
// With the overlay's other group registered beside it, as in production.
inline std::shared_ptr<const graph::RegistrySnapshot> registry(const Options& o = records(), bool stepped = false) {
  graph::Registry r;
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  graph::register_graph_tuning(r);
  overlay2d::ensure_overlay_form(r);
  std::string error;
  for (graph::Form f : {regions::overlay_tiled_form(), regions::picture_form()})
    if (!r.add_form(std::move(f), &error)) throw std::logic_error(error);
  register_tiled_capture(r, stepped);
  overlay2d::Options other;
  other.line = false;
  overlay2d::register_overlay2d(r, other);
  register_coverage2d(r, o);
  register_layer2d(r, o), register_parts2d(r, o), register_soft2d(r, o);
  for (const char* kind : {kLayerKind, kPartsKind, kSoftKind, kSoftenKind})
    for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
      if (std::ranges::any_of(r.members(kind, kGroup), [&](const auto* m) { return m->runs_on(c); }) && !r.prefer(kind, c, {kGroup}, &error)) throw std::logic_error(error);
  for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (std::ranges::any_of(r.members(kKind, kGroup), [&](const auto* m) { return m->runs_on(c); }) && !r.prefer(kKind, c, {kGroup}, &error)) throw std::logic_error(error);
  return r.freeze();
}

// The capture's registry has no engine.view3d, so the graph is built from
// the overlay alone. The frame context keeps the description itself.
inline Frame overlay_only(const Frame& d) {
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
  std::shared_ptr<LayerStore> kept;
  size_t parts = 0;  // of kept layers that its steps read
  size_t layer_ranges = 0;  // of resident memory, that hold the pictures which paint those parts
  size_t makers = 0;  // the nodes that make them where they are for this frame alone (frame_parts.h)
  // Whether the front passes drew it (all steps have one pick here or fail), or any run of a step that is cut.
  bool fronted(const graph::Instance& in) const;

  void share_fields() {
    resolver->policy=[](const auto& ask){return ask.label.starts_with(kFieldForm) ? graph::Answer::Publish : graph::Answer::Keep;};
    resolver->own_unit=[](const auto&){return false;};
  }

  NodeFrame(gpu::Device& dev, std::shared_ptr<const graph::RegistrySnapshot> reg, Frame frame,
            regions::ResourceFn paths, Size size = {}, uint32_t steps = 1, const Tuning& tuning = {},
            graph::Chooser* chooser = nullptr, std::shared_ptr<const graph::Pipelines> warmed = {}, bool with_ids = true,
            LightSteps light = LightSteps::Cpu, loop::ResidentStore* store = nullptr, std::shared_ptr<LayerStore> layer_store = {},
            bool alone = false, bool drawn_soft = false, bool fields = true)
      : device(dev), d(std::move(frame)), pipelines(std::move(warmed)), ids(with_ids),
        kept(layer_store ? std::move(layer_store) : std::make_shared<LayerStore>()) {
    kept->draw_on(device.deviceClass());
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
    FrameReads reads;  // where the class makes any, else they are drawn as others are
    if (preset->group(kLayerKind) == kGroup) reads = read_layers(*d, int(size.width), int(size.height), paths, kept, nullptr, nullptr, kMostLayerBytes, alone);
    const auto& layers = reads.layers;
    std::vector<graph::LayeredStep> read;
    PictureHistory history;
    std::optional<KeepPictures> keep;
    if (store) keep.emplace(*store, history, int(size.width), int(size.height), paths);
    regions::Producers producers;
    if (layers) {
      read = layered_steps(*layers, reads.parts.get()), parts = layers->parts();
      if (reads.parts) producers.parts = reads.parts, makers = reads.parts->makers().size();
      if (std::ranges::any_of(layers->steps, [](const auto& s) { return s.stack != nullptr; })) ids = false;  // such a step has none
      producers.layers = reads.data;
      if (store && reads.data) {
        std::vector<LayerName> names;
        const auto add = [&](const StepLayers& s) { names.insert(names.end(), s.names.begin(), s.names.end()); };
        for (const StepLayers& s : layers->read) add(s);
        for (const FrameLayers::Step& s : layers->steps) add(s.laid);
        const LayerResidents lie{*store, uint64_t(1) << 30, names};
        producers.layers = LayerData::make(layers->contents, kept, nullptr, nullptr, {&reads.data, 1}, &lie);
        if (const auto& set = producers.layers->residents()) layer_ranges = set->size();
      }
    }
    auto blurs = std::make_shared<SoftStore>();
    auto receivers = fields && preset->group(kKind)==kGroup ? field_inputs(*d,layers.get(),read,int(size.width),int(size.height),paths,*blurs) : nullptr;
    if (drawn_soft) {  // as if the frame before had shown others in their places
      std::vector<std::pair<PictureHistory::Draw, ir::Hash>> before;
      for (uint32_t s = 0; s < d->overlay.size(); ++s)
        for (const scene::Draw2* x : d->overlay[s]->draws)
          for (uint32_t k = 0; k < 64; ++k) before.push_back({{s, x->entity, k / 4, k % 4}, {}});
      history.standing(before);
    }
    const auto own = FrameData::open(d, nullptr, nullptr, nullptr, blurs, keep ? &*keep : nullptr, layers, nullptr, drawn_soft && preset->group(kSoftKind) == kGroup, UINT64_MAX, receivers);
    own->settle(light, keep ? &*keep : nullptr);
    data = own;
    const std::vector<graph::BlurredNode> soft = own->soft() ? soft2d_nodes(*own->soft()) : std::vector<graph::BlurredNode>{};
    if (preset->group(kKind) == kGroup) producers.coverage = data;
    else producers.overlay = overlay2d::FrameData::make(*d);
    context = std::make_unique<regions::FrameContext>(d, settings, std::move(paths), std::move(producers));
    auto built = graph::build_today(*overlay_only(d), *reg, {{}, false, ids}, read, {}, {}, {}, nullptr, {}, soft);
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
  std::vector<uint32_t> records;  // and a tile, of N5's: motion.overlay.v2's; none where a step reads kept layers
  std::vector<uint32_t> ids;  // of the first step
  std::vector<std::vector<uint32_t>> found;  // the check build's, a slot each
  uint64_t layer_words = 0;  // a kept layer took more words than its first size had: this many, and the frame is to be run again
  uint64_t dear = 0;         // paints of tiles that front passes could make before the tiles (B_MADE)
  std::array<uint64_t, 2> rooms{};  // the same of a step whose cover slot was too small (bin::Upload::rough): its capacities
  uint32_t passes = 0;        // of the node, all steps
  // Of a frame recorded with the graph's timing on: each bracket's passes,
  // by the first one's label, and its GPU time.
  std::vector<std::pair<std::string, uint64_t>> times;
  bool operator==(const Pixels& o) const { return y5 == o.y5 && records == o.records && ids == o.ids; }
};

// The graph passes of the node in `u`, by the name's start. A kept layer is made by the same passes, as its own node.
inline std::vector<uint32_t> node_passes(const graph::Unit& u, std::string_view name = "coverage2d.") {
  std::vector<uint32_t> out;
  for (uint32_t p = 0; p < u.labels.passes.size(); ++p)
    if (u.labels.passes[p].find(name) != std::string::npos && !u.labels.passes[p].starts_with(kLayerKind) && !u.labels.passes[p].starts_with(kPartsKind) && !u.labels.passes[p].starts_with(kSoftKind)) out.push_back(p);
  return out;
}

inline bool NodeFrame::fronted(const graph::Instance& in) const {
  const size_t front = node_passes(in.units.at(0), "coverage2d.draws").size(), other = node_passes(in.units[0], kComposePass).size();
  if (front && other && node_passes(in.units[0], kStackPass).empty()) throw std::logic_error("two members drew one frame");
  return front != 0;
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
    // Where the system leaves the pool less, a large frame has to wait for the memory of the frames before it to be freed.
    auto a = f.device.admit(f.device.frameBudget(), unit.reservation);
    for (int i = 0; i < 1000 && !a.frame && a.refused.waits(); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
      a = f.device.admit(f.device.frameBudget(), unit.reservation);
    }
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
  Pixels p{f.settings.output_width, f.settings.output_height, f.settings.shutter_steps, {}, {}, {}, {}, 0, {}};
  if (in.units.size() != 1) {
    error = "expected one unit, not " + std::to_string(in.units.size());
    return p;
  }
  const graph::Unit& u = in.units[0];
  p.passes = uint32_t(node_passes(u).size());
  const bool stack = !node_passes(u, kStackPass).empty();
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
  p.records.assign(tiles * 4 * p.steps, 0);
  p.ids.assign(plane, 0);
  int captured = 0;
  std::string judged;  // a promise of the front passes that did not hold
  std::vector<uint8_t> taken(u.graph.slots.size(), 0);
  r.recording->onSegment([&, raw = r.recording.get()](gpu::SegmentEvent&) {
    for (uint32_t i = 0; i < u.graph.slots.size(); ++i) {
      if (taken[i] || u.graph.slots[i].memory != gpu::Memory::Readback) continue;
      const auto bytes = raw->readback(i);
      if (bytes.empty()) continue;
      taken[i] = 1;
      const bool of_layer = u.labels.slots[i].starts_with(kLayerKind);
      if (of_layer && bytes.size() == 4 * LAYER_REPORT_WORDS) {
        gpu::BumpCounterWords pack;
        std::memcpy(&pack, bytes.data(), sizeof pack);
        if (pack.overflowed(gpu::BumpForm::Unguarded)) p.layer_words = std::max(p.layer_words, pack.demand(gpu::BumpForm::Unguarded));
      } else if (u.slots[i].role == graph::SlotSite::Role::Own && bytes.size() == 4 * K_WORDS && (of_layer || f.fronted(in))) {
        const gpu::BumpCounterWords fits{};  // a layer's judge asks for the pack pass's report too, which is read above
        const std::array words{bytes, std::as_bytes(std::span(&fits, 1))};
        const auto said = of_layer ? f.ic.registry->implementation(kLayerKind, "coverage2d.layer")->exec.judge(0, words)
                                   : f.ic.registry->implementation(kKind, kFront)->exec.judge(0, std::span(&bytes, 1));
        if (!of_layer)
          for (uint32_t k = 0; k < said.count; ++k) {  // of a frame's steps the one that asks for most
            uint64_t& most = p.rooms.at(said.overflows[k].capacity);
            most = std::max(most, uint64_t(said.overflows[k].demand));
          }
        uint32_t dear = 0;
        std::memcpy(&dear, bytes.data() + 4 * (K_PAIRS + 2 * B_MADE + 1), 4);
        p.dear += dear;
        if (said.broken)
          judged = std::string(said.broken->what.text()) + ": " + std::to_string(said.broken->reported) + " for " +
                   std::to_string(said.broken->promised);
      } else if (u.slots[i].role == graph::SlotSite::Role::Own) {
        auto& w = p.found.emplace_back(tiles * kFoundWords);
        if (bytes.size() == w.size() * 4) std::memcpy(w.data(), bytes.data(), bytes.size());
      } else if (bytes.size() == p.y5.size() * 4) std::memcpy(p.y5.data(), bytes.data(), bytes.size()), captured |= 1;
      else if (bytes.size() == p.ids.size() * 4) std::memcpy(p.ids.data(), bytes.data(), bytes.size()), captured |= 2;
      else if (bytes.size() == p.records.size() * 4) {
        std::memcpy(p.records.data(), bytes.data(), bytes.size());
        // Where a stored tile's pixels lie is the member's own matter: `y5` was read through it.
        for (size_t i = 0; i < p.records.size(); i += 4)
          if (p.records[i] >= regions::kOverlayOpaque) p.records[i + 1] = 0;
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
    else if (!judged.empty()) error = judged;
    else if (p.layer_words) error = "a kept layer needs more room";
    else if (p.rooms[0] || p.rooms[1]) error = "a step needs more room";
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
    if (a && b) {
      if (u.empty_bracket>=0 && open==uint32_t(u.empty_bracket)) {
        p.times.push_back({"empty",*b-*a});
        // Program order under timed: a leading run of unbracketed field
        // producers, then the opening of the overlay bracket.
        uint32_t end=q+1;
        while (end<u.passes.size() && u.passes[end].kind==graph::PassSite::Kind::Work &&
               in.works[u.passes[end].work].implementation=="coverage2d.gather") ++end;
        if (end>q+1 && end<u.passes.size() && u.passes[end].kind==graph::PassSite::Kind::Timestamp) {
          const auto last=stamp(end);
          if (last) p.times.push_back({"coverage2d.field_group",*last-*b});
          else error="no closing time for the field group";
        }
      } else p.times.push_back({u.labels.passes[open + 1], *b - *a});
    }
    else error = "no time for " + u.labels.passes[open + 1];
    open = UINT32_MAX;
  }
  // The pass of kept layers says more of a tile than the CPU's records do; the pixels above were read by its own.
  if (stack) p.records.clear();
  release();
  // The thread that delivers a completion may hold the recording a little longer, and a test closes its device next.
  try {
    f.device.wait(f.device.mark());
  } catch (const std::exception& e) {
    if (error.empty()) error = std::string("not settled: ") + e.what();
  }
  return p;
}
inline void room_for_layers(graph::InstanceContext& ic, uint64_t words) {  // each part's own
  for (const graph::Node& n : ic.graph->nodes())
    if (n.kind->id == kLayerKind)
      for (const char* member : {"coverage2d.layer", "coverage2d.layer.groups"}) ic.demands[{kLayerKind, member, "words", ic.preset->key, n.hash}] = words;
}
inline void room_for_layers(NodeFrame& f, uint64_t words) { room_for_layers(f.ic, words); }
inline void room_for_step(NodeFrame& f, const std::array<uint64_t, 2>& rooms) {
  for (size_t k = 0; k < 2; ++k)
    if (rooms[k]) f.ic.demands[{kKind, kFrontGroups, k ? "cover_chunks" : "cover_pixels", f.preset->key}] = rooms[k];
}
inline Pixels run(NodeFrame& f, std::string& error) {
  if (!f.error.empty()) {
    error = f.error;
    return {};
  }
  for (bool again = false;; again = true) {
    const graph::Instantiated in = graph::instantiate(f.ic);
    if (!in.instance) {
      error = in.error;
      return {};
    }
    Pixels p = run(f, *in.instance, error);
    if (!p.layer_words || again) return p;
    room_for_layers(f, p.layer_words);
    error.clear();
  }
}

// The same pixels from P, which finishes every step without a GPU. An
// absent step is zero, and so are the ids of an absent first one. A tile's
// record is its one value, or where a tile with an edge has its pixels.
inline Pixels finished(const NodeFrame& f) {
  Pixels p{f.settings.output_width, f.settings.output_height, f.settings.shutter_steps, {}, {}, {}, {}, 0, {}};
  const uint64_t plane = uint64_t(p.width) * p.height;
  p.y5.assign(plane * 4 * p.steps, 0);
  const uint64_t tiles = regions::overlay_tiles(p.width, p.height);
  p.records.assign(tiles * 4 * p.steps, 0);
  p.ids.assign(plane, 0);  // and stay so if none are asked for
  for (uint32_t k = 0; k < p.steps && !f.d->overlay.empty(); ++k) {
    const auto& step = f.d->overlay[f.d->overlay.size() == 1 ? 0 : k];
    if (step && f.data->cut(step->hash)) {
      const auto o = f.data->laid(step->hash, *f.context);
      if (o) std::memcpy(p.y5.data() + plane * 4 * k, o->pixels.data(), plane * sizeof(Y5));
      continue;
    }
    if (step) f.data->build(step->hash, *f.context);  // the member that ran may not have
    const Overlay* o = step ? f.data->finished(step->hash) : nullptr;
    if (!o) continue;
    std::memcpy(p.y5.data() + plane * 4 * k, o->pixels.data(), plane * sizeof(Y5));
    const CpuStep& drawn = *f.data->find(step->hash)->drawn;
    for (uint32_t t = 0, n = uint32_t(tiles); t < n; ++t) {
      uint32_t* to = p.records.data() + 4 * (tiles * k + t);
      if (!one_value(drawn, t)) {
        const auto r = drawn.view().tile(t);
        const bool opaque = !f.data->find(step->hash)->lists.plain && (drawn.paints().base || (r[r[1] & kHasComplex ? 10 : 2] & (kEdged | kOpaqueSolid)) == kOpaqueSolid);
        to[0] = opaque ? regions::kOverlayOpaque : regions::kOverlayStored, to[1] = 0;
      } else {
        const uint32_t across = (p.width + 15) / 16;
        std::memcpy(to, p.y5.data() + 4 * (plane * k + uint64_t(t / across * 16) * p.width + t % across * 16), 16);
      }
    }
    if (k == 0 && f.ids) p.ids = o->entity;
  }
  return p;
}

// Lines of `points` that turn about inside 40 pixels of a 1080p frame.
inline std::vector<scene::Draw2> knot_draws(uint32_t points, uint32_t copies) {
  std::vector<uint8_t> verbs(points, uint8_t(curve::Verb::Line));
  std::vector<scene::Vec2> at(points);
  verbs.at(0) = uint8_t(curve::Verb::Move);
  for (uint32_t i = 0; i < points; ++i)  // far apart one after the other, and never the same
    at[i] = {20 * std::sin(2.4f * float(i)) * std::cos(.013f * float(i)), 20 * std::cos(2.4f * float(i) + .0007f * float(i % 977))};
  const auto path = scene::make_path32(std::move(verbs), std::move(at));
  std::vector<scene::Draw2> draws;
  for (uint32_t k = 0; k < copies; ++k)
    draws.push_back(overlay2d::test::fill(path, {1, 0, 0, 1, 64.f * float(k % 28) - 900, 64.f * float(k / 28 % 16) - 480},
                                          {.9f, .5f, .2f, 1}, .7f, k + 1, schema::FillRule::EvenOdd));
  return draws;
}
inline Frame knots(uint32_t points, uint32_t copies = 1, bool held = false) {
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view(1920, 1080));  // a pixel a unit
  std::vector<scene::DrawGroup> groups;
  if (held) groups.push_back({.first = 0, .last = copies, .opacity = .6f});
  b.overlay_step(knot_draws(points, copies), std::nullopt, std::nullopt, std::move(groups));
  return b.finish();
}

// A heap in each of `tiles` tiles of a 1080p frame: `depth` draws there, each a polygon of `points` corners that lies in the
// tile (at most `radius` from its middle), and all of a draw's one path. `held`: in a group whose tiles the passes of steps
// that fold take the coverage of. `heavy`: under them one of 300 corners in each tile, more than the batches take. Of no
// corners each draw covers the whole frame.
struct Heaps {
  uint32_t depth = 1, points = 4, tiles = 1;
  float radius = 7;
  bool held = false, heavy = false;
};
inline Frame heaps(const Heaps& h) {
  const auto [depth, corners, tiles, radius, held, heavy] = h;
  std::vector<scene::Draw2> draws;
  for (uint32_t k = 0; k < depth + heavy; ++k) {
    const uint32_t points = heavy && !k ? 300 : corners;
    if (!points) {
      draws.push_back(overlay2d::test::fill(scene::make_path32({0, 1, 1, 1, 4}, {{-999, -999}, {999, -999}, {999, 999}, {-999, 999}}), {1, 0, 0, 1, 0, 0}, {.9f, .5f, .01f * float(k % 100), .5f}, .1f, k + 1));
      continue;
    }
    std::vector<uint8_t> verbs;
    std::vector<scene::Vec2> at;
    for (uint32_t t = 0; t < tiles; ++t) {
      const float x = 16.f * float(t % 120) - 952, y = 532 - 16.f * float(t / 120), r = radius * (.4f + .6f * std::abs(std::sin(.7f * float(k) + float(t))));
      for (uint32_t i = 0; i < points; ++i) {
        const float a = 6.2831853f * float(i) / float(points) + .3f * float(k);
        verbs.push_back(uint8_t(i ? curve::Verb::Line : curve::Verb::Move));
        at.push_back({x + r * std::cos(a) + .4f * std::sin(3.f * float(k)), y + r * std::sin(a)});
      }
      verbs.push_back(uint8_t(curve::Verb::Close));
    }
    draws.push_back(overlay2d::test::fill(scene::make_path32(std::move(verbs), std::move(at)), {1, 0, 0, 1, 0, 0}, {.9f, .5f, .01f * float(k % 100), .5f}, .7f, k + 1));
  }
  std::vector<scene::DrawGroup> groups;
  if (held) groups.push_back({.first = 0, .last = uint32_t(draws.size()), .opacity = .6f});
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view(1920, 1080));
  b.overlay_step(std::move(draws), std::nullopt, std::nullopt, std::move(groups));
  return b.finish();
}

// A price that makes one unit of any axis the whole bound: every chunk is
// one tile. Test inputs, never taken by production.
inline constexpr uint64_t kFinestNs = 8'000'000;
inline Options finest(Options o = {}) {
  graph::Cost c;
  c.unit = graph::Cost::Fs::fs(kFinestNs * 1'000'000);
  c.dispatches = kComposeDispatches;
  o.costs = {{gpu::DeviceClass::AppleTile, c}, {gpu::DeviceClass::VulkanCore, c}};
  return records(std::move(o));
}
inline Tuning finest_bound() { return {{"dispatch_ns", kFinestNs}}; }

}  // namespace palladion::render::coverage2d::test
