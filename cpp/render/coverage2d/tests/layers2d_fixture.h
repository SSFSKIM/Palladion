// engine.layers2d alone in a graph (drawn_layers.h): its product copied to where the host reads it, and each picture as an
// Overlay's pixels, for the tests on a device and on the trace.
#pragma once
#include <cstring>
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
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"

namespace palladion::render::coverage2d::test {

inline constexpr char kPicturesCapture[] = "check.layers2d.capture", kPicturesFrame[] = "check.layers2d.frame";

inline void register_pictures_check(graph::Registry& r) {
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
  Form words = r.form(kLayersForm) ? *r.form(kLayersForm) : throw std::logic_error("no form of the layers' pictures");
  words.id = "check.layers2d.words";
  for (Component& c : words.components) c.memory = gpu::Memory::Readback, c.defined_by.clear();  // read whole
  require(r.add_form(std::move(words), &error));
  Component one;
  one.name = "words", one.kind = gpu::SlotKind::Bytes, one.record_bytes = 4;
  require(r.add_form({"check.layers2d.picture", {one}, ""}, &error));
  Implementation c;
  c.kind = c.id = kPicturesCapture;
  c.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  c.forms = {"check.layers2d.words", "", {{kLayersForm}}};
  static constexpr uint64_t kEach[] = {4096, 16};
  c.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    for (uint32_t part = 0; part < 2; ++part) {
      PassTemplate p;
      p.name = part ? "tiles" : "pixels", p.kind = gpu::PassKind::Copy;
      p.uses = {{SlotRef::input(0, 0, part), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(Port::Main, part), gpu::Access::Write, gpu::kStageCopy}};
      if (!part) p.uses.push_back({SlotRef::input(0, 0, 1), gpu::Access::Read, gpu::kStageCopy});  // which says where they are defined
      f.passes.push_back(std::move(p));
    }
    return f;
  };
  c.exec.outputs = [](const SizeContext& s) {
    const uint64_t n = s.nodes.front()->params[0].u;
    return std::vector<std::vector<uint64_t>>{{n * kEach[0], n * kEach[1]}};
  };
  c.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  c.exec.record = [](RecordContext& rc) { rc.list.copy(rc.pass, 0, 0, rc.nodes.front()->params[0].u * kEach[rc.tmpl.name == "tiles"]); };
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
  p.exec.outputs = {};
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

  PicturesWorld(gpu::Device& d, const Options& options) : device(d) {
    graph::Registry r;
    graph::register_graph_tuning(r);
    register_layer2d(r);
    register_layers2d(r, options);
    register_pictures_check(r);
    std::string error;
    for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
      for (const char* kind : {kLayerKind, kLayersKind})
        if (std::ranges::any_of(r.members(kind, kGroup), [&](const auto* m) { return m->runs_on(cls); }) && !r.prefer(kind, cls, {kGroup}, &error)) throw std::logic_error(error);
    reg = r.freeze();
    pipelines = graph::Pipelines::warm(*reg, device, nullptr, &error);
    if (!pipelines) throw std::runtime_error(error);
    auto p = graph::builtin_preset("preview", *reg);
    if (!p) throw std::runtime_error("no preview preset");
    p->settings->shutter_steps = 1, p->settings->output_width = 16, p->settings->output_height = 16;
    settings = *p->settings;
    preset = graph::resolve_preset(*p, *reg, device.deviceClass(), device.facts(), &error);
    if (!preset) throw std::runtime_error(error);
  }
};

// What a run made: the pictures' words, and which member drew them. `run`: off, it is only instantiated.
struct PicturesRun {
  std::vector<uint32_t> pixels, tiles;
  std::vector<std::vector<Y5>> want;  // the pictures as the CPU draws them
  std::string error, member;
  uint64_t layer_words = 0;  // a kept layer took more than its first size had: it is run again with this many
  // A picture's pixels, as a reader takes them.
  std::vector<Y5> picture(const DrawnLayers::Picture& p) const {
    std::vector<Y5> out(size_t(p.width) * p.height);
    for (uint32_t y = 0; y < p.height; ++y)
      for (uint32_t x = 0; x < p.width; ++x) {
        const uint32_t* t = &tiles.at(4 * (p.tile + uint64_t(y / 16) * ((p.width + 15) / 16) + x / 16));
        std::array<uint32_t, 4> v{t[0], t[1], t[2], t[3]};
        const uint32_t in = y % 16 * 16 + x % 16;
        const uint64_t from = 4 * 256 * p.tile;
        if (t[0] == regions::kOverlayStored) std::memcpy(v.data(), &pixels.at(from + 4 * (uint64_t(t[1]) + in)), 16);
        else if (t[0] == regions::kOverlayOpaque) {
          const uint32_t* two = &pixels.at(from + 4 * (uint64_t(t[1]) + in / 2) + 2 * (in & 1));
          v = {two[0], two[1], 0x3C003C00u, 0x3C003C00u};
        }
        static_assert(sizeof(Y5) == 16);
        std::memcpy(&out[size_t(y) * p.width + x], v.data(), 16);
      }
    return out;
  }
};

inline PicturesRun run_pictures(PicturesWorld& w, const std::shared_ptr<const DrawnLayers>& drawn, const CpuResources& resources,
                                std::shared_ptr<LayerStore> store = {}, bool run = true, uint64_t room = 0) {
  PicturesRun out;
  scene::DescriptionBuilder empty;
  scene::View view;
  view.frame_size = {16, 16};
  view.steps.assign(1, scene::CameraStep{});
  empty.view(view);
  const auto frame = empty.finish();
  regions::Producers producers;
  producers.layers = LayerData::make(drawn->contents(), store);
  producers.coverage = FrameData::make(frame, nullptr, nullptr, nullptr, LightSteps::Cpu, nullptr, nullptr, nullptr, drawn);
  const regions::FrameContext context(frame, w.settings, resources, producers);
  graph::GraphBuilder b(*w.reg);
  std::vector<graph::Input> read;
  for (const LayerName& n : drawn->names()) read.push_back(graph::Input::of(b.add(kLayerKind, layer_params(n))));
  const auto made = b.add(kLayersKind, layers2d_params(*drawn), {std::move(read)});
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
  ic.count_dispatches = true;
  if (room)
    for (const char* member : {"coverage2d.layer", "coverage2d.layer.groups"}) ic.demands[{kLayerKind, member, "words", w.preset->key}] = room;
  const auto in = graph::instantiate(ic);
  if (!in.instance) return out.error = in.error, out;
  for (const graph::Work& work : in.instance->works)
    if (work.implementation.starts_with("coverage2d.layers")) out.member = work.implementation;
  if (!run) return out;
  if (!room)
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
    a.frame->release();
    if (!out.error.empty()) return out;
  }
  if (out.layer_words && !room) {
    PicturesRun again = run_pictures(w, drawn, resources, store, true, out.layer_words);
    again.want = std::move(out.want);
    return again;
  }
  if (out.layer_words) out.error = "a kept layer needs more room";
  return out;
}

}  // namespace palladion::render::coverage2d::test
