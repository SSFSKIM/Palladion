// engine.layers2d alone in a graph (drawn_layers.h): its pictures read as a reader of overlays finds them, by the first tile
// of each, for the tests on a device and on the trace.
#pragma once
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "node_fixture.h"

namespace palladion::render::coverage2d::test {

inline constexpr char kPicturesCapture[] = "check.layers2d.capture", kPicturesFrame[] = "check.layers2d.frame";

using DrawnNow = std::shared_ptr<std::shared_ptr<const DrawnLayers>>;

// `drawn`: whose pictures the frame that is being recorded has.
inline void register_pictures_check(graph::Registry& r, const DrawnNow& drawn) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(error);
  };
  const ProductType table{Domain::Data, Structure::Records, graph::Coverage::None, {}};
  PortDecl in;
  in.name = "pictures", in.domain = Domain::Data, in.structure = Structure::Records;
  ParamDecl tiles;
  tiles.name = "tiles", tiles.type = ParamType::U32;
  NodeKind capture;
  capture.id = kPicturesCapture, capture.stage = Stage::Data, capture.inputs = {in}, capture.params = {tiles}, capture.output = fixed(table);
  require(r.add_kind(std::move(capture), &error));
  NodeKind picture;
  picture.id = kPicturesFrame, picture.stage = Stage::Frame, picture.inputs = {in};
  picture.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, graph::Coverage::None, {}});
  require(r.add_kind(std::move(picture), &error));
  Component pixels;
  pixels.name = "pixels", pixels.kind = gpu::SlotKind::Bytes, pixels.record_bytes = 16, pixels.memory = gpu::Memory::Readback;
  Component records = pixels;
  records.name = "tiles";
  require(r.add_form({"check.layers2d.words", {pixels, records}, ""}, &error));
  Component one;
  one.name = "words", one.kind = gpu::SlotKind::Bytes, one.record_bytes = 4;
  require(r.add_form({"check.layers2d.picture", {one}, ""}, &error));
  Implementation c;
  c.kind = c.id = kPicturesCapture;
  c.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  c.forms = {"check.layers2d.words", "", {{kLayersForm}}};
  c.exec.modules = {controls::coverage2d_expand()};
  c.exec.pipelines = {gpu::ComputePipelineDesc{controls::coverage2d_expand(), "coverage_expand", "coverage2d.expand"}};
  c.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    using enum gpu::Access;
    Fragment f;
    PassTemplate p;
    p.name = "expand", p.cost = Cost{Cost::Fs::fs(1'000'000'000'000), {}, {}}, p.cost->dispatches = 64;
    for (uint32_t part = 0; part < 2; ++part) p.uses.push_back({SlotRef::input(0, 0, part), Read, gpu::kStageCompute});
    for (uint32_t part = 0; part < 2; ++part) p.uses.push_back({SlotRef::output(Port::Main, part), Write, gpu::kStageCompute});
    f.passes.push_back(std::move(p));
    return f;
  };
  c.exec.outputs = [](const SizeContext& s) {
    const uint64_t n = s.nodes.front()->params[0].u;
    return std::vector<std::vector<uint64_t>>{{n * 4096, n * 16}};
  };
  c.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  // Each picture is found as a reader finds it: by its first tile alone.
  c.exec.record = [drawn](RecordContext& rc) {
    gpu::PassEncoder* e = rc.open();
    if (!e) return;
    for (const DrawnLayers::Picture& p : (*drawn)->pictures()) {
      const struct {
        uint64_t pixels, tiles, kept, records;
        uint32_t width, height, step = 0, pad = 0;
      } push{e->address(rc.uses[0][0]) + 4096 * p.tile, e->address(rc.uses[1][0]) + 16 * p.tile,
             e->address(rc.uses[2][0]) + 4096 * p.tile, e->address(rc.uses[3][0]) + 16 * p.tile, p.width, p.height};
      e->dispatch(rc.pipelines[0], &push, sizeof push, (p.width + 15) / 16, (p.height + 15) / 16);
    }
    e->end();
  };
  require(r.add_implementation(c, &error));
  Implementation p = c;
  p.kind = p.id = kPicturesFrame;
  p.forms = {"check.layers2d.picture", "", {{"check.layers2d.words"}}};
  p.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate q;
    q.name = "picture", q.kind = gpu::PassKind::Fill;
    q.uses = {{SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(q));
    return f;
  };
  p.exec.modules = {}, p.exec.pipelines = {}, p.exec.outputs = {};
  p.exec.record = [](RecordContext& rc) { rc.list.fill(rc.pass, 0, uint64_t(rc.width) * rc.height * 4, 0); };
  require(r.add_implementation(p, &error));
  for (const auto cls : c.classes)
    require(r.prefer(kPicturesCapture, cls, {kPicturesCapture}, &error)), require(r.prefer(kPicturesFrame, cls, {kPicturesFrame}, &error));
}

struct PicturesWorld {
  gpu::Device& device;
  std::shared_ptr<const graph::RegistrySnapshot> reg;
  std::shared_ptr<const graph::Pipelines> pipelines;
  std::optional<graph::ResolvedPreset> preset;
  schema::PresetSettingsT settings;
  DrawnNow now = std::make_shared<std::shared_ptr<const DrawnLayers>>();
  std::function<void(const graph::Instance&, const FrameData&)> look;  // of each run, once it is instantiated

  PicturesWorld(gpu::Device& d, const Options& options, bool timed = false, std::vector<std::pair<std::string, uint64_t>> tuning = {}) : device(d) {
    graph::Registry r;
    graph::register_graph_tuning(r);
    register_layer2d(r, options);
    register_layers2d(r, options);
    register_soft2d(r, options);
    register_pictures_check(r, now);
    std::string error;
    for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
      for (const char* kind : {kLayerKind, kLayersKind, kSoftKind})
        if (std::ranges::any_of(r.members(kind, kGroup), [&](const auto* m) { return m->runs_on(cls); }) && !r.prefer(kind, cls, {kGroup}, &error)) throw std::logic_error(error);
    reg = r.freeze();
    pipelines = graph::Pipelines::warm(*reg, device, nullptr, &error);
    if (!pipelines) throw std::runtime_error(error);
    auto p = graph::builtin_preset("preview", *reg);
    if (!p) throw std::runtime_error("no preview preset");
    p->settings->shutter_steps = 1, p->settings->output_width = 16, p->settings->output_height = 16;
    if (timed) tuning.emplace_back("timed", 1);
    for (const auto& [name, value] : tuning) {
      if (!p->tuning) p->tuning = std::make_unique<schema::TuningT>();
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = name, t->value = value;
      p->tuning->entries.push_back(std::move(t));
    }
    settings = *p->settings;
    preset = graph::resolve_preset(*p, *reg, device.deviceClass(), device.facts(), &error);
    if (!preset) throw std::runtime_error(error);
  }
};

// What a run made: the pictures' words, and which member drew them. `run`: off, it is only instantiated. `soft`: the blurred
// pictures that paint their draws change with every frame, so the frame draws them for itself (drawn_soft.h).
struct PicturesRun {
  std::vector<uint32_t> pixels, tiles;
  std::vector<std::vector<Y5>> want;  // the pictures as the CPU draws them
  std::string error, member;
  std::map<std::string, uint64_t> ns;  // of a timed world: by pass, what the node's took; one entry where they are timed together
  uint64_t layer_words = 0;  // a kept layer took more than its first size had: it is run again with this many
  size_t soft = 0;           // blurred pictures that the frame drew for itself, for the pictures' draws
  std::vector<Y5> picture(const DrawnLayers::Picture& p) const {
    std::vector<Y5> out(size_t(p.width) * p.height);
    std::memcpy(out.data(), &pixels.at(1024 * p.tile), 16 * out.size());
    return out;
  }
};

inline PicturesRun run_pictures(PicturesWorld& w, const std::shared_ptr<const DrawnLayers>& drawn, const CpuResources& resources,
                                std::shared_ptr<LayerStore> store = {}, bool run = true, uint64_t room = 0, bool each_pass = false, bool wanted = true, loop::ResidentStore* soft = nullptr) {
  PicturesRun out;
  *w.now = drawn;
  scene::DescriptionBuilder empty;
  scene::View view;
  view.frame_size = {16, 16};
  view.steps.assign(1, scene::CameraStep{});
  empty.view(view);
  const auto frame = empty.finish();
  regions::Producers producers;
  if (!store) store = std::make_shared<LayerStore>();
  store->draw_on(w.device.deviceClass());
  producers.layers = LayerData::make(drawn->contents(), store);
  std::vector<graph::BlurredNode> blurred;
  PictureHistory history;
  if (soft) {
    std::vector<std::pair<PictureHistory::Draw, ir::Hash>> before;  // as if the frame before had shown others in their places
    for (uint32_t i = 0; i < drawn->pictures().size(); ++i)
      for (const scene::Draw2* x : drawn->pictures()[i].frame->overlay[0]->draws)
        for (uint32_t k = 0; k < 64; ++k) before.push_back({{1u << 31 | i, x->entity, k / 4, k % 4}, {}});
    history.standing(before);
    const KeepPictures keep{*soft, history, 16, 16, resources};
    const auto own = FrameData::open(frame, nullptr, nullptr, nullptr, nullptr, &keep, nullptr, drawn, true);
    own->settle(LightSteps::Cpu, &keep);
    if (own->soft()) blurred = soft2d_nodes(*own->soft()), out.soft = own->soft()->pictures().size();
    producers.coverage = own;
  } else {
    producers.coverage = FrameData::make(frame, nullptr, nullptr, nullptr, LightSteps::Cpu, nullptr, nullptr, nullptr, drawn);
  }
  const regions::FrameContext context(frame, w.settings, resources, producers);
  graph::GraphBuilder b(*w.reg);
  std::vector<graph::Input> read;
  for (const LayerName& n : drawn->names()) read.push_back(graph::Input::of(b.add(kLayerKind, layer_params(n))));
  const auto made = b.add(kLayersKind, layers2d_params(*drawn), {std::move(read), {}, {}, graph::blurred_nodes(b, blurred)});
  const auto kept = b.add(kPicturesCapture, {graph::Value::u32(uint32_t(drawn->tiles()))}, {{graph::Input::of(made)}});
  b.picture(b.add(kPicturesFrame, {}, {{graph::Input::of(kept)}}));
  auto built = b.build();
  if (!built.graph) return out.error = built.errors.at(0).to_string(), out;
  const auto canonical = graph::canonical(*built.graph);
  const auto lowered = graph::lower(canonical.shape, *w.preset, *w.reg);
  if (!lowered.plan) return out.error = lowered.error, out;
  graph::LocalResolver resolver(w.device, w.device.derivedBudget());
  resolver.policy = [](const graph::ProductRequest&) { return graph::Answer::Keep; };
  graph::InstanceContext ic;
  ic.graph = &*built.graph, ic.canonical = &canonical, ic.plan = lowered.plan.get(), ic.registry = w.reg, ic.preset = &*w.preset;
  ic.resolver = &resolver, ic.pipelines = w.pipelines, ic.device = &w.device, ic.frame = context.context();
  ic.count_dispatches = true, ic.time_each_pass = each_pass;
  if (room) room_for_layers(ic, room);
  const auto in = graph::instantiate(ic);
  if (!in.instance) return out.error = in.error, out;
  if (w.look) w.look(*in.instance, *producers.coverage);
  for (const graph::Work& work : in.instance->works)
    if (work.implementation.starts_with("coverage2d.layers")) out.member = work.implementation;
  if (!run) return out;
  if (!room && wanted)
    for (size_t i = 0; i < drawn->pictures().size(); ++i) {
      const StepData& step = producers.coverage->build_picture(i, context);
      if (!step.error.empty()) return out.error = step.error, out;
      out.want.push_back(step.drawn->finish().pixels);
    }
  for (uint32_t ui = 0; ui < in.instance->units.size(); ++ui) {
    const graph::Unit& u = in.instance->units[ui];
    auto a = w.device.admit(w.device.frameBudget(), u.reservation);
    if (!a.frame) return out.error = "not admitted: " + a.what, out;
    std::shared_ptr<gpu::Recording> rec;
    if (graph::prepare(*in.instance, ui, *a.frame, ic, &out.error)) {
      rec = w.device.record(a.frame, u.graph, u.bindings, u.labels);
      if (rec->state() != gpu::RecordingState::Recording) out.error = "refused: " + rec->refusal();
      else graph::record(*in.instance, ui, *rec, w.device, ic, &out.error);
    }
    std::vector<uint8_t> taken(u.graph.slots.size(), 0);
    if (rec)
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
        for (uint32_t s = 0; s < u.graph.slots.size(); ++s) {
          if (taken[s] || u.graph.slots[s].memory != gpu::Memory::Readback) continue;
          const auto got = raw->readback(s);
          if (got.empty()) continue;
          taken[s] = 1;
          const bool own = u.labels.slots[s].starts_with(kLayersKind) && u.slots[s].role == graph::SlotSite::Role::Own;
          if (own) {
            const auto said = w.reg->implementation(kLayersKind, out.member)->exec.judge(0, std::span(&got, 1));
            if (said.broken) out.error = std::string(said.broken->what.text());
          }
          if (u.labels.slots[s].starts_with(kLayerKind) && got.size() == 4 * LAYER_REPORT_WORDS) {
            gpu::BumpCounterWords pack;
            std::memcpy(&pack, got.data(), sizeof pack);
            if (pack.overflowed(gpu::BumpForm::Unguarded)) out.layer_words = std::max(out.layer_words, pack.demand(gpu::BumpForm::Unguarded));
          }
          if (!u.labels.slots[s].starts_with(kPicturesCapture)) continue;
          auto& to = got.size() == drawn->tiles() * 4096 ? out.pixels : out.tiles;
          to.resize(got.size() / 4);
          std::memcpy(to.data(), got.data(), got.size());
        }
      });
    for (uint32_t s = 0; s < u.graph.segments.size() && out.error.empty(); ++s) {
      const gpu::SegmentRef seg{rec, s};
      const gpu::Serial last = w.device.submit({&seg, 1});
      if (!last) out.error = "submit refused: " + rec->refusal();
      else if (const auto done = w.device.wait(last); done.outcome != gpu::Outcome::Completed) out.error = "not completed: " + done.what;
    }
    w.device.wait(w.device.mark());
    for (uint32_t q = 0, open = UINT32_MAX; rec && q < u.passes.size(); ++q) {
      if (u.passes[q].kind != graph::PassSite::Kind::Timestamp) continue;
      if (open == UINT32_MAX) {
        open = q;
        continue;
      }
      const auto x = rec->timestamp(open), y = rec->timestamp(q);
      const std::string& label = u.labels.passes[open + 1];
      if (x && y && !label.starts_with("check.")) out.ns[label] += *y - *x;
      open = UINT32_MAX;
    }
    a.frame->release();
    if (!out.error.empty()) return out;
  }
  if (out.layer_words && !room) {
    PicturesRun again = run_pictures(w, drawn, resources, store, true, out.layer_words, each_pass, wanted, soft);
    again.want = std::move(out.want);
    return again;
  }
  if (out.layer_words) out.error = "a kept layer needs more room";
  return out;
}

}  // namespace palladion::render::coverage2d::test
