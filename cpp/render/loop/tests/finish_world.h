// A frame with a finish on a device, for its tests and its timing (finish_gpu_test.cpp, finish_run.cpp): a composed light from
// memory, engine.finish and an output. The output kinds are the production ones over planes that are read back
// (output_planes.h), and one of the tests' own that reads the finished picture as it is.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "finish_reference.h"
#include "output_planes.h"
#include "palladion/gpu/testkit.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/today.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/regions/composite.h"
#include "palladion/scene/description.h"

namespace palladion::render::loop::test {

inline constexpr char kLightRead[] = "loop.check.light";

/// What is drawn. `records`: the small picture as the drawing step gives it; without, engine.finish.source makes it.
/// `fixed`: motion.overlay.v1's four words a pixel; and `over`, of what lies over the light, whose lamps the small picture is
/// made from too.
struct FinishShot {
  const reference::Light* light = nullptr;
  std::vector<std::uint32_t> records, fixed, over;
  Finish finish;
  FinishFrame frame;
  bool halves = false;      // an author's effect that changes nothing stands between the finish's halves
  bool finished = true;     // false: the outputs read the light itself
  std::vector<std::uint32_t> pixels;  // the light in halves; prepare() makes it
  void prepare() { pixels = reference::halves_of(*light); }
};

struct FinishFrameData : regions::CompositeFrame {
  FinishFrameData(const scene::FrameDescription& d, const schema::PresetSettingsT& s, const FinishShot& of) : CompositeFrame(d, s), shot(&of) {}
  const FinishShot* shot;
};
inline const FinishShot& shot_of(const void* frame) { return *static_cast<const FinishFrameData*>(static_cast<const regions::CompositeFrame*>(frame))->shot; }

inline void must(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

struct LightPush {
  std::uint64_t pixels, records, to;
  std::uint32_t width, height, words, pad;
  std::uint64_t light;
};
static_assert(sizeof(LightPush) == check::push::finish_check::gLight::size);
struct ReadPush {
  std::uint64_t to;
  std::uint32_t width, height, row0, rows;
  std::uint64_t picture;
};
static_assert(sizeof(ReadPush) == check::push::finish_check::gRead::size);

// The composite's place: the light, and its small picture where `joined`.
inline graph::Implementation light_fixture(bool joined) {
  using namespace graph;
  Implementation i;
  i.kind = "engine.composite";
  i.id = "check.light";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {joined ? kFinishLight : regions::kPackagePicture, "", {}};
  const auto m = check::finish_check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csLight", i.id}, gpu::ComputePipelineDesc{m, "csRecords", i.id + ".records"}};
  i.exec.plan = [joined](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"pixels", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "light";
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::own(1), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(Port::Main, 0), gpu::Access::Write, gpu::kStageCompute}};
    if (joined) p.uses.push_back({SlotRef::output(Port::Main, 1), gpu::Access::Write, gpu::kStageCompute});
    p.cost = fixture_cost(pc);
    p.cost->dispatches = 2;
    f.passes.push_back(std::move(p));
    return f;
  };
  if (joined) i.exec.outputs = [](const SizeContext& c) -> std::vector<std::vector<std::uint64_t>> { return {{0, glow_source_bytes(c.width, c.height)}, {}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {std::uint64_t(c.width) * c.height * 8, std::max<std::uint64_t>(shot_of(c.frame).records.size() * 4, 4)};
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const FinishShot& s = shot_of(c.frame);
    std::memcpy(c.stream[0].data(), s.pixels.data(), s.pixels.size() * 4);
    if (!s.records.empty()) std::memcpy(c.stream[1].data(), s.records.data(), s.records.size() * 4);
  };
  i.exec.record = [joined](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const std::uint32_t words = joined ? std::uint32_t(shot_of(c.frame).records.size()) : 0;
    const LightPush p{e->address(c.uses[0][0]), e->address(c.uses[1][0]), joined ? e->address(c.uses[3][0]) : 0, c.width, c.height, words, 0, e->handle(c.uses[2][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    for (std::uint32_t done = 0; done < words;) {  // no more groups than a dispatch may have
      LightPush q = p;
      q.records += 4ull * done, q.to += 4ull * done;
      q.words = std::min(words - done, 64u * 60'000);
      e->dispatch(c.pipelines[1], &q, sizeof q, (q.words + 63) / 64);
      done += q.words;
    }
    e->end();
  };
  return i;
}
inline const ir::Hash kOver = {1};  // of the two overlays' nodes
inline const std::vector<std::uint32_t>& overlay_of(const graph::Node& n, const void* frame) {
  return n.params[0] == graph::Value::of(kOver) ? shot_of(frame).over : shot_of(frame).fixed;
}
// What is fixed to the frame, and what lies over the light.
inline graph::Implementation fixed_fixture() {
  using namespace graph;
  Implementation i;
  i.kind = "engine.overlay2d";
  i.id = "check.fixed";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kOverlay, kIds, {}};
  const auto m = check::finish_check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csRecords", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = {{"words", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "fixed";
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    p.cost = fixture_cost(pc);
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    s.slots = {overlay_of(*c.nodes[0], c.frame).size() * 4};
    return s;
  };
  i.exec.cpu = [](const CpuContext& c) {
    const auto& words = overlay_of(*c.nodes[0], c.frame);
    std::memcpy(c.stream[0].data(), words.data(), words.size() * 4);
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const std::uint32_t words = std::uint32_t(overlay_of(*c.nodes[0], c.frame).size());
    const LightPush p{0, e->address(c.uses[0][0]), e->address(c.uses[1][0]), c.width, c.height, words, 0, 0};
    e->dispatch(c.pipelines[0], &p, sizeof p, (words + 63) / 64);
    e->end();
  };
  return i;
}
// The same place with check.slang's pattern, as motion.overlay.v1 or as v2.
inline graph::Implementation pattern_fixture(bool tiled) {
  using namespace graph;
  struct Push {
    std::uint64_t records;
    std::uint32_t width, height;
    std::uint64_t tiles;
    std::uint32_t shift, grey;
  };
  static_assert(sizeof(Push) == check::push::check::gOverlay::size);
  Implementation i = fixed_fixture();
  i.id = tiled ? "check.pattern.tiled" : "check.pattern";
  i.forms.main = tiled ? regions::kOverlayTiled : regions::kOverlay;
  const auto m = check::check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, tiled ? "csOverlayTiled" : "csOverlay", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "fixed";
    p.uses = {{SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    p.cost = fixture_cost(pc);
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.sizes = {};
  i.exec.cpu = {};
  if (tiled) i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{regions::overlay_pixel_bytes(c.width, c.height), regions::overlay_tile_bytes(c.width, c.height)}}; };
  i.exec.record = [tiled](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const auto& u = c.uses[0];
    const std::uint32_t of = tiled ? regions::kOverlayTile : 8;
    const Push p{e->address(u[tiled ? std::uint32_t(regions::OverlayPixels) : 0]), c.width, c.height, tiled ? e->address(u[regions::OverlayTiles]) : 0, 0, 0};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + of - 1) / of, (c.height + of - 1) / of);
    e->end();
  };
  return i;
}
// The finished picture as it is, in engine.out.rgba8's place.
inline graph::Implementation light_read() {
  using namespace graph;
  Implementation i;
  i.kind = output_kind_id(OutputKind::Rgba8);
  i.id = "check.out.light";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kLightRead, "", {{regions::kPackagePicture}}};
  const auto m = check::finish_check();
  i.exec.modules = {m};
  i.exec.pipelines = {gpu::ComputePipelineDesc{m, "csRead", i.id}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "read";
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}};
    p.cost = fixture_cost(pc);
    f.passes.push_back(std::move(p));
    return f;
  };
  i.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const ReadPush p{e->address(c.uses[1][0]), c.width, c.height, 0, c.height, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  };
  return i;
}

/// The outputs of a world: each kind's bytes in readable memory, over two planes or over one; or the picture itself.
struct FinishOutputs {
  bool light = false, one_plane = false, wide = false;
  enum class Fixed { Words, Pattern, Tiled } fixed = Fixed::Words;  // what FinishShot::fixed says, or, where it says anything, check.slang's pattern
};

inline std::shared_ptr<const graph::RegistrySnapshot> finish_registry(const FinishOutputs& o, bool joined) {
  using namespace graph;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_output_forms(r);
  register_readback_forms(r);
  std::string why;
  Component c;
  c.name = "pixels", c.kind = gpu::SlotKind::Bytes, c.record_bytes = 16, c.memory = gpu::Memory::Readback;
  must(r.add_form({regions::kPicture, {{"picture", gpu::SlotKind::Texture, gpu::Format::RGBA32Float, gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc}}, "exact"}, &why), why);
  must(r.add_form({kLightRead, {c}, "", false}, &why), why);
  c.memory = gpu::Memory::Scratch;
  must(r.add_form({regions::kOverlay, {c}, "", false}, &why), why);
  must(r.add_form(regions::overlay_tiled_form(), &why), why);
  const auto add = [&](const Implementation& i) {
    must(r.add_implementation(i, &why), why);
    for (auto cls : i.classes) must(r.prefer(i.kind, cls, {i.id}, &why), why);
  };
  // The output kinds, over what a test can read.
  add(o.light ? light_read() : output_implementation_of(OutputKind::Rgba8));
  add(output_implementation_of(OutputKind::Nv12));
  std::map<std::string, std::string> stands;  // the production implementation -> the one here
  for (OutputKind k : {OutputKind::Surface, OutputKind::Surface10}) {
    const bool wide = o.wide && k == OutputKind::Surface10;
    Implementation real = wide ? wide_surface_implementation(o.one_plane) : o.one_plane ? linear_surface_implementation(k == OutputKind::Surface10 ? 10 : 8) : output_implementation_of(k);
    Implementation here = o.one_plane ? linear_check(k, wide) : planes_check(k, wide);
    stands[real.id] = here.id;
    add(here);
  }
  register_finish(r, [&](FusedForm& f) {
    ChainLink& out = f.chain.back();
    if (out.kind == output_kind_id(OutputKind::Rgba8)) return !o.light;
    if (out.kind == output_kind_id(OutputKind::Nv12)) return true;
    const auto at = stands.find(out.group);
    if (at == stands.end()) return false;
    f.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    if (!o.one_plane) f.exec = captured(std::move(f.exec), f.id, out.kind == output_kind_id(OutputKind::Surface10) ? 10 : 8, std::uint32_t(f.chain.size() - 1));
    out.group = at->second;
    return true;
  });
  // After the finish's forms, one of which the light may have.
  add(light_fixture(joined));
  add(o.fixed == FinishOutputs::Fixed::Words ? fixed_fixture() : pattern_fixture(o.fixed == FinishOutputs::Fixed::Tiled));
  return r.freeze();
}

struct FinishTimes {
  std::vector<std::pair<std::string, std::uint64_t>> passes;  // each bracket's first pass and its time, ns
};

/// Runs one frame and gives the bytes of the output `kind`.
struct FinishRun {
  gpu::Device& dev;
  std::shared_ptr<const graph::RegistrySnapshot> registry;
  std::shared_ptr<const graph::Pipelines> pipelines;

  FinishRun(gpu::Device& d, const FinishOutputs& o, bool joined = false) : dev(d), registry(finish_registry(o, joined)) {
    std::string why;
    pipelines = graph::Pipelines::begin(*registry, dev, nullptr, &why, 0);
    must(bool(pipelines), why);
  }

  struct Options {
    bool fused = true;
    std::uint64_t dispatch_ns = 0;
    bool timed = false, each = false;  // the passes from the light on, in one bracket or each in its own
  };

  std::vector<std::uint8_t> operator()(const FinishShot& shot, graph::OutputKind kind) { return (*this)(shot, kind, Options{}); }
  std::vector<std::uint8_t> operator()(const FinishShot& shot, graph::OutputKind kind, const Options& how, FinishTimes* times = nullptr) {
    using namespace graph;
    const std::uint32_t width = shot.light->width, height = shot.light->height;
    must(shot.pixels.size() == std::size_t(width) * height * 2, "a shot that prepare() has not seen");
    auto p = builtin_preset("preview", *registry);
    must(bool(p), "no preview preset");
    p->settings->output_width = width;
    p->settings->output_height = height;
    p->settings->shutter_steps = 1;
    p->settings->output_transform = std::string(ir::kOutputTransforms[std::size_t(shot.frame.output)].name);
    const auto tune = [&](const char* name, std::uint64_t value) {
      std::erase_if(p->tuning->entries, [&](const auto& e) { return e->name == name; });
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = name, t->value = value;
      p->tuning->entries.push_back(std::move(t));
    };
    if (how.dispatch_ns) tune("dispatch_ns", how.dispatch_ns);
    tune("unfused", !how.fused);
    if (how.timed) tune("timed", 1);
    std::string why;
    const auto preset = resolve_preset(*p, *registry, dev.deviceClass(), dev.facts(), &why);
    must(bool(preset), why);

    GraphBuilder b(*registry);
    const std::array<float, 2> size{float(width), float(height)};
    const NodeRef light = b.add("engine.composite", {Value::f32s(std::array<float, 3>{}), Value::f32s(size), Value::u32(0)}, {{Input::absent()}, {Input::absent()}});
    NodeRef shown = light;
    if (shot.finished) {
      std::optional<NodeRef> source, fixed;
      if ((shot.finish.spreads() || shot.finish.veils()) && shot.records.empty())
        source = add_finish_source(b, light, shot.finish, shot.over.empty() ? Input::absent() : Input::of(b.add("engine.overlay2d", {Value::of(kOver), Value::f32s(size), Value::f32s(std::array<float, 2>{})})));
      if (!shot.fixed.empty()) fixed = b.add("engine.overlay2d", {Value::of(ir::Hash{}), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
      shown = add_finish(b, light, source, fixed, shot.finish, shot.frame, shot.halves ? [](NodeRef x) { return x; } : std::function<NodeRef(NodeRef)>{});
    }
    b.picture(shown);
    b.root(RootKind::Output, b.add(output_kind_id(kind), {}, {{Input::of(shown)}}));
    const BuildResult built = b.build();
    must(bool(built.graph), built.errors.empty() ? "no graph" : built.errors[0].to_string());
    const Canonical canon = canonical(*built.graph);
    const Lowered lowered = lower(canon.shape, *preset, *registry);
    must(bool(lowered.plan), lowered.error);
    LocalResolver resolver(dev, dev.derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    const auto description = scene::DescriptionBuilder{}.finish();
    const FinishFrameData data(*description, *p->settings, shot);
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = lowered.plan.get();
    ctx.registry = registry;
    ctx.preset = &*preset;
    ctx.resolver = &resolver;
    ctx.pipelines = pipelines;
    ctx.device = &dev;
    ctx.frame = static_cast<const regions::CompositeFrame*>(&data);
    ctx.count_dispatches = true;
    ctx.time_each_pass = how.each;
    const Instantiated inst = instantiate(ctx);
    must(bool(inst.instance), inst.error);
    ran.clear();
    std::vector<std::uint8_t> out;
    if (times) times->passes.clear();
    for (std::uint32_t u = 0; u < inst.instance->units.size(); ++u) {
      const Unit& unit = inst.instance->units[u];
      for (const PassSite& s : unit.passes)
        if (s.kind == PassSite::Kind::Work) ran.insert(inst.instance->works[s.work].implementation);
      auto a = dev.admit(dev.frameBudget(), unit.reservation);
      must(bool(a.frame), a.what);
      must(graph::prepare(*inst.instance, u, *a.frame, ctx, &why), why);
      auto rec = dev.record(a.frame, unit.graph, unit.bindings, unit.labels);
      must(rec->state() == gpu::RecordingState::Recording, rec->refusal());
      must(graph::record(*inst.instance, u, *rec, dev, ctx, &why), why);
      rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
        for (std::uint32_t i = 0; i < unit.slots.size(); ++i) {
          if (unit.graph.slots[i].memory != gpu::Memory::Readback || unit.slots[i].role != SlotSite::Role::Product) continue;
          const auto bytes = raw->readback(i);
          out.assign(reinterpret_cast<const std::uint8_t*>(bytes.data()), reinterpret_cast<const std::uint8_t*>(bytes.data()) + bytes.size());
        }
      });
      std::vector<gpu::SegmentRef> segs;
      for (std::uint32_t s = 0; s < unit.graph.segments.size(); ++s) segs.push_back({rec, s});
      const auto serial = dev.submit(segs);
      must(serial != 0, rec->refusal());
      dev.wait(serial);
      if (times) {
        std::optional<std::uint32_t> open;
        for (std::uint32_t q = 0; q < unit.passes.size(); ++q) {
          if (unit.passes[q].kind != PassSite::Kind::Timestamp) continue;
          if (!open) {
            open = q;
            continue;
          }
          const auto stamp = [&](std::uint32_t pass) {
            auto at = rec->timestamp(pass);
            for (int k = 0; k < 200 && at == gpu::kTimestampNotYet; ++k) {
              std::this_thread::sleep_for(std::chrono::milliseconds(1));
              at = rec->timestamp(pass);
            }
            return at == gpu::kTimestampNotYet ? std::nullopt : at;
          };
          const auto from = stamp(*open), to = stamp(q);
          if (from && to) times->passes.push_back({unit.labels.passes[*open + 1], *to - *from});
          open.reset();
        }
      }
      a.frame->release();
    }
    return out;
  }
  std::set<std::string> ran;  // the implementations of the last frame
};

}  // namespace palladion::render::loop::test
