// The expression nodes' test world (C12 N4's 2D nodes, M3), shared by the trace-device tests and the identity harness:
// the registry (N3's tuning, engine.expr_surface, the Tape evaluator or a package's Kernel evaluator, and a test-only
// consumer), a frame of kernel draws and its graph, its instance on a device, and the product read back.
//
// The consumer is test-only and computes nothing. check.expr.capture (stage Data) reads one engine.expr_surface
// product, a table read whole, and copies it into a Readback product of the bytes the layout header gives
// (layout.h: the consumer knows the product only through it, as view3d will); check.expr.picture (stage Frame) lists
// the captures and fills its own picture with zeros. engine.view3d's list port is the advisor's and does not exist yet.
#pragma once
#include <functional>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "frame_admit.h"  // graph/check: HeldOthers
#include "palladion/eval/expr_graph.h"
#include "palladion/graph/check/keep_awake.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/plan.h"
#include "palladion/graph/preset.h"
#include "palladion/render/exprnodes/node.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"

namespace palladion::render::exprnodes::test {

inline constexpr char kCapture[] = "check.expr.capture";
inline constexpr char kPicture[] = "check.expr.picture";
inline constexpr char kCaptureForm[] = "check.expr.readback.v1";
inline constexpr char kPictureForm[] = "check.expr.picture.v1";

/// The test-only consumer's kinds, forms, implementations and lines.
inline void register_check(graph::Registry& r) {
  using namespace graph;
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error(error);
  };
  NodeKind cap;
  cap.id = kCapture;
  cap.stage = Stage::Data;
  PortDecl in;
  in.name = "surface";
  in.domain = Domain::Data;
  in.structure = Structure::Records;
  cap.inputs = {in};
  ParamDecl bytes;
  bytes.name = "bytes";
  bytes.type = ParamType::U32;
  cap.params = {bytes};
  cap.output = fixed(ProductType{Domain::Data, Structure::Records, Coverage::None, {}});
  require(r.add_kind(std::move(cap), &error));
  NodeKind pic;
  pic.id = kPicture;
  pic.stage = Stage::Frame;
  PortDecl list = in;
  list.name = "captures";
  list.list = true;
  pic.inputs = {list};
  pic.output = fixed(ProductType{Domain::DisplayLinear, Structure::PerPixel, Coverage::None, {}});
  require(r.add_kind(std::move(pic), &error));

  Component rb;
  rb.name = "words";
  rb.kind = gpu::SlotKind::Bytes;
  rb.record_bytes = 4;
  rb.memory = gpu::Memory::Readback;
  require(r.add_form({kCaptureForm, {rb}, ""}, &error));
  Component px = rb;
  px.name = "pixels";
  px.memory = gpu::Memory::Scratch;
  require(r.add_form({kPictureForm, {px}, ""}, &error));

  const std::vector<gpu::DeviceClass> classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  Implementation c;
  c.kind = kCapture;
  c.id = kCapture;
  c.classes = classes;
  c.forms = {kCaptureForm, "", {{kForm}}};
  c.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "capture";
    p.kind = gpu::PassKind::Copy;
    p.uses = {{SlotRef::input(0), gpu::Access::Read, gpu::kStageCopy},
              {SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(p));
    return f;
  };
  c.exec.outputs = [](const SizeContext& s) {
    return std::vector<std::vector<std::uint64_t>>{{std::uint64_t(s.nodes.front()->params[0].u)}};
  };
  c.exec.record = [](RecordContext& rc) { rc.list.copy(rc.pass, 0, 0, rc.nodes.front()->params[0].u); };
  require(r.add_implementation(c, &error));
  Implementation p;
  p.kind = kPicture;
  p.id = kPicture;
  p.classes = classes;
  p.forms = {kPictureForm, "", {{kCaptureForm}}};
  p.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate q;
    q.name = "picture";
    q.kind = gpu::PassKind::Fill;
    q.uses = {{SlotRef::output(Port::Main), gpu::Access::Write, gpu::kStageCopy}};
    f.passes.push_back(std::move(q));
    return f;
  };
  p.exec.record = [](RecordContext& rc) { rc.list.fill(rc.pass, 0, std::uint64_t(rc.width) * rc.height * 4, 0); };
  require(r.add_implementation(p, &error));
  for (auto cls : classes) {
    require(r.prefer(kCapture, cls, {kCapture}, &error));
    require(r.prefer(kPicture, cls, {kPicture}, &error));
  }
}

/// The registry's own line for engine.expr_surface, on both classes: no preset reads it (graph/preset.h), so a test's
/// registry says by it which evaluator its frames are for (preset_for).
inline void prefer(graph::Registry& r, Evaluator e) {
  std::string error;
  for (gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    if (!r.prefer(kKind, c, {e == Evaluator::Tape ? kTapeGroup : kKernelGroup}, &error)) throw std::logic_error(error);
}

/// The built-in preset whose evaluator is the one `reg` was made for (prefer).
inline std::optional<schema::PresetT> preset_for(const graph::RegistrySnapshot& reg) {
  bool kernel = false;
  for (const schema::ClassPreferenceT& line : reg.preferences())
    if (line.node == kKind) kernel |= !line.implementations.empty() && line.implementations.front() == kKernelGroup;
  return graph::builtin_preset(kernel ? "master-1080p" : "preview", reg);
}

/// The engine's registry as a test composes it: N3's tuning, the kind, the Tape evaluator (with the line on `tape`
/// when `line`) and the consumer.
inline graph::Registry base_registry(const Options& o = {}, bool line = true) {
  graph::Registry r;
  graph::register_graph_tuning(r);
  register_kind(r);
  register_tape(r, o);
  if (line) prefer(r, Evaluator::Tape);
  register_check(r);
  return r;
}

inline std::shared_ptr<const graph::RegistrySnapshot> tape_registry(const Options& o = {}) {
  return base_registry(o).freeze();
}

/// The package hook as a composer runs it: Registry(base) + the Kernel evaluator + the line on `kernel` + freeze.
/// From `base`, the engine's snapshot: what the hook adds is the only thing a set warmed with `base`'s does not share.
inline std::shared_ptr<const graph::RegistrySnapshot> kernel_registry_from(const graph::RegistrySnapshot& base,
                                                                           std::shared_ptr<const Package> pkg,
                                                                           const Options& o = {}) {
  graph::Registry r(base);
  add_kernel_evaluator(r, std::move(pkg), o);
  prefer(r, Evaluator::Kernel);
  return r.freeze();
}
inline std::shared_ptr<const graph::RegistrySnapshot> kernel_registry(std::shared_ptr<const Package> pkg,
                                                                      const Options& o = {}) {
  return kernel_registry_from(*base_registry(o, false).freeze(), std::move(pkg), o);
}

/// A surface of the corpus: an ExprGraph and the draw's fields.
struct SurfaceCase {
  std::string name;
  eval::Graph graph;
  std::vector<std::uint32_t> outputs;
  std::uint32_t u = 2, v = 2;
  std::array<float, 4> domain{0, 1, 0, 1};
  std::vector<float> leaves;  // leaf_count per step, step-major (KernelGeometry.params)
};

/// ExprGraph resources by hash.
struct Resources {
  std::map<ir::Hash, std::vector<std::uint8_t>> bytes;
  ir::Hash add(const eval::Graph& g) {
    std::vector<std::uint8_t> b = eval::serialize(g);
    const ir::Hash h = ir::blake3(b);
    bytes.emplace(h, std::move(b));
    return h;
  }
  regions::ResourceFn fn() const {
    return [this](const ir::Hash& h) -> std::span<const std::uint8_t> {
      auto it = bytes.find(h);
      return it == bytes.end() ? std::span<const std::uint8_t>() : std::span<const std::uint8_t>(it->second);
    };
  }
};

/// A described kernel draw of `c`, its graph added to `res`.
inline scene::Draw3 kernel_draw(const SurfaceCase& c, Resources& res, std::uint32_t leaf_count) {
  scene::Draw3 d;
  d.kind = scene::Draw3::Kind::Kernel;
  d.kernel.kernel = res.add(c.graph);
  d.kernel.outputs = c.outputs;
  d.kernel.leaf_count = leaf_count;
  d.kernel.params = c.leaves;
  d.kernel.u_samples = c.u;
  d.kernel.v_samples = c.v;
  d.kernel.domain = c.domain;
  d.model = {scene::Mat4{}};
  return d;
}

/// A frame whose 3D section holds `draws`.
inline std::shared_ptr<const scene::FrameDescription> frame_of(std::vector<scene::Draw3> draws, std::uint32_t steps = 1) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {64, 36};
  v.steps.assign(1, scene::CameraStep{});
  b.view(v);
  for (scene::Draw3& d : draws) {
    scene::seal(d);
    b.draw3(std::move(d));
  }
  (void)steps;
  return b.finish();
}

/// One frame's graph, plan and instance context on a device.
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
  /// Per node of `data`, in its order: the capture's canonical index and the product's layout.
  std::vector<std::uint32_t> capture_canonical;
  std::vector<StreamsLayout> layouts;
  std::string error;

  FrameSetup(gpu::Device& dev, std::shared_ptr<const graph::RegistrySnapshot> r,
             std::shared_ptr<const scene::FrameDescription> desc, std::shared_ptr<const Package> pkg,
             const Resources& res, std::uint32_t steps = 1, graph::Answer answer = graph::Answer::Keep,
             std::shared_ptr<const graph::Pipelines> warmed = {},
             std::vector<std::pair<std::string, std::uint64_t>> tuning = {}, graph::LocalResolver* shared = nullptr)
      : device(dev), reg(std::move(r)), d(std::move(desc)) {
    pipelines = warmed ? std::move(warmed) : graph::Pipelines::warm(*reg, device, nullptr, &error);
    if (!pipelines) return;
    auto p = preset_for(*reg);
    if (!p) {
      error = "no built-in preset";
      return;
    }
    p->settings->shutter_steps = steps;
    p->settings->output_width = 16;
    p->settings->output_height = 8;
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
    data = FrameData::make(*d, std::move(pkg));
    ctx = std::make_unique<regions::FrameContext>(d, settings, res.fn(), regions::Producers{nullptr, data, nullptr});
    graph::GraphBuilder b(*reg);
    std::vector<graph::NodeRef> caps;
    for (const FrameData::Node& n : data->nodes()) {
      const Values v = values_of(n.params);
      const StreamsLayout l = streams_layout(v.u, v.v, v.leaf_steps);
      layouts.push_back(l);
      const graph::NodeRef e = b.add(kKind, n.params);
      // At least 4 bytes, as the node's own placeholder for a node it refuses in sizes: the capture must not be the
      // first refusal.
      caps.push_back(b.add(kCapture, {graph::Value::u32(std::uint32_t(std::max<std::uint64_t>(4, l.bytes())))},
                           {{graph::Input::of(e)}}));
    }
    std::vector<graph::Input> list;
    for (graph::NodeRef c : caps) list.push_back(graph::Input::of(c));
    const graph::NodeRef pic = b.add(kPicture, {}, {list});
    b.picture(pic);
    auto built = b.build();
    if (!built.graph) {
      error = built.errors.at(0).to_string();
      return;
    }
    graph.emplace(std::move(*built.graph));
    canon.emplace(graph::canonical(*graph));
    for (graph::NodeRef c : caps) {
      const std::uint32_t g = graph->resolved(c);
      std::uint32_t k = 0;
      while (k < canon->graph_node.size() && canon->graph_node[k] != g) ++k;
      capture_canonical.push_back(k);
    }
    auto lowered = graph::lower(canon->shape, *preset, *reg);
    if (!lowered.plan) {
      error = lowered.error;
      return;
    }
    plan = lowered.plan;
    if (!shared) {
      resolver = std::make_unique<graph::LocalResolver>(device, device.derivedBudget());
      resolver->policy = [answer](const graph::ProductRequest&) { return answer; };
    }
    ic.graph = &*graph;
    ic.canonical = &*canon;
    ic.plan = plan.get();
    ic.registry = reg;
    ic.preset = &*preset;
    ic.resolver = shared ? shared : resolver.get();
    ic.pipelines = pipelines;
    ic.device = &device;
    ic.count_dispatches = true;  // N3's over-count check: a chunk records at most its Cost::dispatches (cost.h)
    ic.frame = ctx->context();
  }
};

/// What one frame's run read back: per node of FrameData, the product's words.
struct Products {
  std::vector<std::vector<std::uint32_t>> words;
  std::string error;
};

/// Called after each unit's last submission completed, before its frame is released (the sweep reads its timestamps).
using Waited = std::function<void(const graph::Instance&, std::uint32_t unit, const gpu::Recording&)>;

/// Instantiates, prepares, records and submits every unit of `f`, and reads back each capture.
/// With `awake` (the calibration's queue form, N3's keep_awake.h): each unit's one segment submitted behind the
/// unbracketed filler; a unit of more than one segment is refused, as N3's harness refuses it. `measured`, where given,
/// holds each unit's last (with `awake` its measured, the filler's apart) serial while `waited` runs for it.
inline Products run_frame(FrameSetup& f, const Waited& waited = {}, const graph::check::KeepAwake* awake = nullptr,
                          gpu::Serial* measured = nullptr) {
  // On every return, failures included: wait(last) returns before a delivery's onComplete callbacks have run, and they
  // may still hold a recording, so a test closing its device after this frame would race the delivery thread
  // ("recordings still alive", seen once on eng1). The close contract (gpu.h, Device) asks for wait(mark()) first.
  struct Marked {
    gpu::Device& d;
    ~Marked() {
      try {
        d.wait(d.mark());
      } catch (const std::exception& x) {
        ADD_FAILURE() << "the closing mark: " << x.what();
      }
    }
  } marked{f.device};
  Products out;
  out.words.resize(f.capture_canonical.size());
  if (!f.error.empty()) {
    out.error = f.error;
    return out;
  }
  const graph::Instantiated in = graph::instantiate(f.ic);
  if (!in.instance) {
    out.error = in.error;
    return out;
  }
  std::vector<std::uint8_t> got(f.capture_canonical.size(), 0);
  for (std::uint32_t ui = 0; ui < in.instance->units.size(); ++ui) {
    const graph::Unit& u = in.instance->units[ui];
    auto a = f.device.admit(f.device.frameBudget(), u.reservation);
    if (!a.frame) {
      out.error = "not admitted: " + a.what;
      return out;
    }
    if (!graph::prepare(*in.instance, ui, *a.frame, f.ic, &out.error)) return out;
    auto rec = f.device.record(a.frame, u.graph, u.bindings, u.labels);
    if (rec->state() != gpu::RecordingState::Recording) {
      out.error = "refused: " + rec->refusal();
      return out;
    }
    if (!graph::record(*in.instance, ui, *rec, f.device, f.ic, &out.error)) return out;
    rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
      for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
        if (u.graph.slots[s].memory != gpu::Memory::Readback || s >= u.labels.slots.size()) continue;
        const std::string& label = u.labels.slots[s];
        for (std::size_t k = 0; k < f.capture_canonical.size(); ++k) {
          const std::string prefix = std::string(kCapture) + "#" + std::to_string(f.capture_canonical[k]) + ".";
          if (label.rfind(prefix, 0) != 0) continue;
          const auto bytes = raw->readback(s);
          out.words[k].assign(bytes.size() / 4, 0);
          if (!bytes.empty()) std::memcpy(out.words[k].data(), bytes.data(), bytes.size() / 4 * 4);
          got[k] = 1;
        }
      }
    });
    gpu::Serial last = 0;
    if (awake && u.graph.segments.size() != 1) {
      out.error = "keep-awake requires one measured submission per unit, unit " + std::to_string(ui) + " holds " +
                  std::to_string(u.graph.segments.size());
      a.frame->release();
      return out;
    }
    for (std::uint32_t s = 0; s < u.graph.segments.size(); ++s) {
      const gpu::SegmentRef seg{rec, s};
      if (awake) {
        std::string e;
        std::uint64_t waits = 0;
        last = awake->execute({&seg, 1}, graph::check::HeldOthers{1, a.frame->reserved()}, e, &waits);
        if (!last) out.error = e;
        else if (waits) out.error = "void: the filler waited for room, so the measured submission ran without it";
      } else {
        last = f.device.submit({&seg, 1});
        if (!last) out.error = "submit refused: " + rec->refusal();
      }
    }
    try {
      const gpu::Completion done = f.device.wait(last);
      if (done.outcome != gpu::Outcome::Completed) out.error = "not completed: " + done.what;
      else if (waited && out.error.empty()) {  // a void sample tells its caller nothing
        if (measured) *measured = last;
        waited(*in.instance, ui, *rec);
      }
    } catch (const std::exception& x) {
      out.error = std::string("not completed: ") + x.what();
    }
    a.frame->release();
    if (!out.error.empty()) return out;
  }
  for (std::size_t k = 0; k < got.size(); ++k)
    if (!got[k] && out.error.empty()) out.error = "capture " + std::to_string(k) + " was not read back";
  return out;
}

}  // namespace palladion::render::exprnodes::test
