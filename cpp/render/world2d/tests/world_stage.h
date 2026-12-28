// Frames with layers in the world, described by hand and drawn whole, for the node's tests: the registry with the real
// kinds and an output that keeps the picture itself, in light; what a render keeps from frame to frame; and frames run to
// their pixels and their times.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/drawn_cards.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/world2d/node.h"
#include "palladion/scene/pictures.h"

namespace palladion::render::world2d::test {

using Frame = std::shared_ptr<const scene::FrameDescription>;
using Content = std::shared_ptr<const scene::PictureContent>;

/// A frame's picture: light, four floats a pixel.
struct Picture {
  int width = 0, height = 0;
  std::vector<float> at;
  std::vector<std::byte> raw;  // as it was read back
  const float* operator()(int x, int y) const { return &at[4 * (std::size_t(y) * std::size_t(width) + std::size_t(x))]; }
  float* operator()(int x, int y) { return &at[4 * (std::size_t(y) * std::size_t(width) + std::size_t(x))]; }
};
inline float encoded(float v) {
  const float x = std::max(v, 0.f);
  return x <= .0031308f ? 12.92f * x : 1.055f * std::pow(x, 1 / 2.4f) - .055f;
}
inline float half_float(std::uint32_t h) {
  const std::uint32_t e = h >> 10 & 31, m = h & 1023;
  const float v = e ? std::ldexp(float(1024 + m), int(e) - 25) : std::ldexp(float(m), -24);
  return h & 0x8000 ? -v : v;
}
inline float decoded(float x) { return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f); }

/// An engine.out.rgba8 that copies the picture as it is.
inline void register_capture(graph::Registry& r) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(error);
  };
  Component c;
  c.name = "light", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 16, c.memory = gpu::Memory::Readback;
  require(r.add_form({"check.world2d.picture", {c}, "exact"}, &error));
  Implementation i;
  i.kind = output_kind_id(OutputKind::Rgba8), i.id = "check.world2d.capture";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {"check.world2d.picture", "", {regions::picture_forms()}};
  i.exec.plan = [](std::span<const NodeShape> s, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = s.front().inputs[0][0].form == regions::kPicture ? "capture.floats" : "capture.halves";
    p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) {
    const std::uint32_t pitch = c.width * (c.tmpl.name == "capture.floats" ? 16 : 8);
    c.list.copy(c.pass, 0, 0, std::uint64_t(pitch) * c.height, 0, pitch);
  };
  require(r.add_implementation(i, &error));
  for (const auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

class Stage {
 public:
  std::unique_ptr<gpu::Device> device;
  std::shared_ptr<const graph::RegistrySnapshot> registry, exact;  // the second: every pixel by itself, at many instants
  std::shared_ptr<const graph::Pipelines> pipelines, exact_pipelines;
  std::unique_ptr<graph::LocalResolver> products, exact_products;
  std::shared_ptr<coverage2d::LayerStore> store = std::make_shared<coverage2d::LayerStore>();
  std::map<graph::CapacityId, std::uint64_t> demands;
  coverage2d::CpuResources resources = [](const ir::Hash&) -> std::span<const std::uint8_t> { throw std::runtime_error("no resource of that name"); };
  bool keep_copies = true;              // for the next frames, as a render does
  std::uint64_t made = 0;               // cells of the lens's copies that the last frame made
  std::map<std::string, double> times;  // of the last frame, by pass, us; those of a frame's first passes alone where it has many
  double whole = 0;                     // us from its submission until it was done, its picture's copy for the host included

  /// `room`: Options::room, for what pixels ask of their looks. PLD_WORLD_ROOM says another, to see or to time a frame with more or less;
  /// and PLD_WORLD_QUICK that it is Options::quick.
  explicit Stage(std::uint32_t instants = 128, double room = 0) {
    std::string why;
    auto options = gpu::testkit::options();
    options.timestampsPerList = 4096;  // two of each pass, and a film's frame has hundreds
    device = gpu::testkit::open(options, &why);
    if (!device) throw std::runtime_error("no device: " + why);
    store->draw_on(device->deviceClass());
    if (const char* other = std::getenv("PLD_WORLD_ROOM"); other && *other) room = std::stod(other);
    registry = make({.alone = std::getenv("PLD_WORLD_ALONE") != nullptr, .room = room, .quick = std::getenv("PLD_WORLD_QUICK") != nullptr}), exact = make({.exact = instants});
    pipelines = graph::Pipelines::begin(*registry, *device, nullptr, &why, 0);
    if (!pipelines) throw std::runtime_error(why);
    exact_pipelines = graph::Pipelines::begin(*exact, *device, nullptr, &why, 0);
    if (!exact_pipelines) throw std::runtime_error(why);
    products = resolver(), exact_products = resolver();
  }
  ~Stage() {
    products.reset(), exact_products.reset();
    if (device) device->wait(device->mark());
  }

  void forget() { products->forget(), exact_products->forget(); }
  /// All that no frame asked for between the last sixteen such calls: about what a render's store keeps.
  void forget_old() {
    const auto& asked = products->asked();
    for (; seen_ < asked.size(); ++seen_) asked_[asked[seen_]] = turn_;
    ++turn_;
    std::erase_if(asked_, [&](const auto& a) {
      if (a.second + 16 >= turn_) return false;
      products->forget(a.first);
      return true;
    });
  }
  /// `apart`: each pass of the world's nodes has a time of its own.
  Picture draw(const Frame& d, int width, int height, bool by_instants = false, bool apart = false) {
    std::string why;
    made = 0;
    const auto& reg = by_instants ? exact : registry;
    const auto must = [&](bool ok, const std::string& what) {
      if (!ok) throw std::runtime_error(what);
    };
    auto p = graph::builtin_preset("preview", *reg);
    must(p.has_value(), "no preview preset");
    p->settings->shutter_steps = 1;
    p->settings->output_width = std::uint32_t(width), p->settings->output_height = std::uint32_t(height);
    if (!p->tuning) p->tuning = std::make_unique<schema::TuningT>();
    auto timed = std::make_unique<schema::TuningEntryT>();
    timed->name = "timed", timed->value = apart;
    p->tuning->entries.push_back(std::move(timed));
    const auto preset = graph::resolve_preset(*p, *reg, device->deviceClass(), device->facts(), &why);
    must(preset.has_value(), why);

    const auto world = frame_world(*d, width, height, resources, store->cells());
    const auto layers = coverage2d::frame_layers(*d, width, height, resources, store->cells());
    std::vector<graph::LayeredStep> read;
    if (layers) read = coverage2d::layered_steps(*layers);
    std::vector<Content> contents;
    if (layers) contents = layers->contents;
    if (world) contents.insert(contents.end(), world->contents.begin(), world->contents.end());
    regions::Producers data;
    data.layers = coverage2d::LayerData::make(contents, store);
    data.coverage = coverage2d::FrameData::make(d, nullptr, nullptr, nullptr, coverage2d::LightSteps::Gpu, nullptr, nullptr, layers, world ? world->drawn : nullptr);
    data.world = world;
    if (world) data.drawn = world->planes.cards;
    const regions::FrameContext context(d, *p->settings, resources, std::move(data));
    std::optional<graph::WorldInputs> inputs;
    if (world) inputs = world_inputs(*world);
    auto built = graph::build_today(*d, *reg, {{graph::OutputKind::Rgba8}, false, false}, read, {}, {}, {}, inputs ? &*inputs : nullptr);
    must(built.graph.has_value(), built.errors.empty() ? "" : built.errors[0].to_string());
    const auto canonical = graph::canonical(*built.graph);
    const auto lowered = graph::lower(canonical.shape, *preset, *reg);
    must(lowered.plan != nullptr, lowered.error);

    graph::InstanceContext ic;
    ic.graph = &*built.graph, ic.canonical = &canonical, ic.plan = lowered.plan.get(), ic.registry = reg, ic.preset = &*preset;
    ic.resolver = by_instants ? exact_products.get() : products.get();
    ic.pipelines = by_instants ? exact_pipelines : pipelines;
    ic.device = device.get(), ic.frame = context.context(), ic.time_each_pass = apart;
    for (int turn = 0;; ++turn) {
      ic.demands = demands;
      const auto in = graph::instantiate(ic);
      must(in.instance.has_value(), in.error);
      std::uint64_t room = 0;
      Picture out;
      times.clear(), whole = 0;
      for (std::uint32_t u = 0; u < in.instance->units.size() && !room; ++u) run(*in.instance, u, ic, width, height, room, apart, out);
      if (!room) return out;
      must(turn < 4, "a kept picture finds no room");
      static_cast<graph::LocalResolver*>(ic.resolver)->forget();
      for (const graph::CapacityId& c : in.instance->capacities)
        if (c.kind == coverage2d::kLayerKind) demands[c] = std::max(demands[c], room);
    }
  }

 private:
  std::map<ir::Hash, std::size_t> asked_;  // by product, at which of forget_old's calls last
  std::size_t seen_ = 0, turn_ = 0;
  std::unique_ptr<graph::LocalResolver> resolver() {
    auto r = std::make_unique<graph::LocalResolver>(*device, device->derivedBudget());
    r->policy = [this](const graph::ProductRequest& q) {
      if (q.label.starts_with(kCopyForm))
        for (const auto& c : q.components) made += c.bytes / 8;
      return q.label.starts_with(coverage2d::kLayerForm) || (keep_copies && q.label.starts_with(kCopyForm)) ? graph::Answer::Publish : graph::Answer::Keep;
    };
    r->own_unit = [](const graph::ProductRequest&) { return false; };
    return r;
  }
  static std::shared_ptr<const graph::RegistrySnapshot> make(const Options& options) {
    graph::Registry r;
    graph::register_today_kinds(r);
    graph::register_engine_forms(r);
    graph::register_graph_tuning(r);
    regions::register_composite(r);
    coverage2d::Options o;
    coverage2d::register_coverage2d(r, o);
    coverage2d::register_layer2d(r, o);
    coverage2d::register_layers2d(r, o);
    coverage2d::register_cards2d(r, o);
    register_world2d(r, options), register_planes2d(r, options);
    register_capture(r);
    std::string why;
    for (const auto c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
      for (const char* kind : {coverage2d::kKind, coverage2d::kLayerKind, coverage2d::kLayersKind, coverage2d::kCardsKind})
        if (!r.prefer(kind, c, {coverage2d::kGroup}, &why)) throw std::logic_error(why);
    auto out = r.freeze(&why);
    if (!out) throw std::logic_error(why);
    return out;
  }

  /// One of the frame's units, in their order: where it makes more parts than a verdict has room for, each has its own.
  void run(const graph::Instance& in, std::uint32_t unit, const graph::InstanceContext& ic, int width, int height, std::uint64_t& room, bool apart, Picture& out) {
    const graph::Unit& u = in.units[unit];
    std::string error;
    auto a = device->admit(device->frameBudget(), u.reservation);
    if (!a.frame) throw std::runtime_error("not admitted: " + a.what);
    const std::shared_ptr<gpu::Frame> frame = a.frame;
    if (!graph::prepare(in, unit, *frame, ic, &error)) throw std::runtime_error(error);
    auto recording = device->record(frame, u.graph, u.bindings, u.labels);
    if (recording->state() != gpu::RecordingState::Recording) throw std::runtime_error("refused: " + recording->refusal());
    if (!graph::record(in, unit, *recording, *device, ic, &error)) throw std::runtime_error(error);
    out.width = width, out.height = height;
    std::vector<std::uint8_t> taken(u.graph.slots.size(), 0);
    recording->onSegment([&, raw = recording.get()](gpu::SegmentEvent&) {
      for (std::uint32_t i = 0; i < u.graph.slots.size(); ++i) {
        if (taken[i] || u.graph.slots[i].memory != gpu::Memory::Readback) continue;
        const auto bytes = raw->readback(i);
        if (bytes.empty()) continue;
        taken[i] = 1;
        if (u.labels.slots[i].starts_with(coverage2d::kLayerKind)) {
          if (bytes.size() != 4 * LAYER_REPORT_WORDS) continue;
          gpu::BumpCounterWords pack;
          std::memcpy(&pack, bytes.data(), sizeof pack);
          if (pack.overflowed(gpu::BumpForm::Unguarded)) room = std::max(room, pack.demand(gpu::BumpForm::Unguarded));
        } else {
          out.raw.assign(bytes.begin(), bytes.end());
        }
      }
    });
    gpu::Serial last = 0;
    const auto begin = std::chrono::steady_clock::now();
    for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{recording, s};
      last = device->submit({&seg, 1});
      if (!last) throw std::runtime_error("submit refused: " + recording->refusal());
    }
    const gpu::Completion done = device->wait(last);
    whole += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count();
    if (done.outcome != gpu::Outcome::Completed) throw std::runtime_error("not completed: " + done.what);
    if (apart) {
      for (std::uint32_t q = 0, open = UINT32_MAX; q < u.passes.size(); ++q) {
        if (u.passes[q].kind != graph::PassSite::Kind::Timestamp) continue;
        if (open == UINT32_MAX) {
          open = q;
          continue;
        }
        const auto from = recording->timestamp(open), to = recording->timestamp(q);
        if (from && to) times[u.labels.passes[open + 1]] += double(*to - *from) / 1000;
        open = UINT32_MAX;
      }
    }
    frame->release();
    if (out.raw.empty()) return;
    bool floats = false;
    for (const auto& name : u.labels.passes) floats = floats || name.find("capture.floats") != std::string::npos;
    const std::size_t n = std::size_t(width) * std::size_t(height) * 4;
    out.at.resize(n);
    if (floats) std::memcpy(out.at.data(), out.raw.data(), 4 * n), out.raw.resize(4 * n);
    else {
      std::vector<std::uint16_t> halves(n);
      std::memcpy(halves.data(), out.raw.data(), 2 * n), out.raw.resize(2 * n);
      for (std::size_t i = 0; i < n; ++i) out.at[i] = half_float(halves[i]);
    }
    recording.reset();
    device->wait(device->mark());
  }
};

}  // namespace palladion::render::world2d::test
