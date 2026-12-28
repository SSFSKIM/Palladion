// What M2's tests share: a world (a registry, a trace device, a preset), graph builders over the test kinds, instance
// contexts and lookups by label.
#pragma once
#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "exec_kinds.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "test_kinds.h"

namespace palladion::graph::test {

inline Graph built(BuildResult b) {
  if (!b.graph) {
    ADD_FAILURE() << "the graph did not build: " << (b.errors.empty() ? "" : b.errors[0].rule + ": " + b.errors[0].message);
    return Graph{};
  }
  return std::move(*b.graph);
}

/// The canonical index of the only node of `kind` in a planned graph (its plan may have been refused).
inline std::uint32_t node_of(const Planned& p, const std::string& kind) {
  std::uint32_t found = ~0u, n = 0;
  for (std::uint32_t v = 0; v < p.canonical.shape.nodes.size(); ++v)
    if (p.canonical.shape.nodes[v].kind == kind) found = v, ++n;
  EXPECT_EQ(n, 1u) << kind;
  return found;
}
/// A lowering refused with a typed Defect naming `node` (Refusal::kUnknown: none).
inline void defect_at(const Planned& p, std::uint32_t node, const std::string& where) {
  EXPECT_FALSE(p.plan) << where;
  ASSERT_TRUE(p.refusal) << where;
  EXPECT_EQ(p.refusal->kind, Refusal::Kind::Defect) << where;
  EXPECT_EQ(p.refusal->node, node) << where;
}

/// A device that forwards every call and counts the ones that create a driver object or device memory: what a steady
/// frame's path must never call (the threading model: Recording creates and frees nothing).
class CountingDevice : public gpu::Device {
 public:
  explicit CountingDevice(gpu::Device& d) : d_(&d) {}
  std::atomic<std::uint64_t> created = 0;
  std::uint64_t pad = 0;  // added to need's textures per texture slot: a backend that pads (the trace device does not)
  gpu::DeviceClass deviceClass() const override { return d_->deviceClass(); }
  std::uint64_t samplerHandle(const gpu::SamplerDesc& s) const override { return d_->samplerHandle(s); }
  const gpu::DeviceFacts& facts() const override { return d_->facts(); }
  const gpu::DeviceOptions& options() const override { return d_->options(); }
  gpu::Budget& residentBudget() override { return d_->residentBudget(); }
  gpu::Budget& derivedBudget() override { return d_->derivedBudget(); }
  gpu::Budget& frameBudget() override { return d_->frameBudget(); }
  gpu::Budget& surfaceBudget() override { return d_->surfaceBudget(); }
  gpu::Admission admit(gpu::Budget& b, const gpu::Reservation& r) override { return d_->admit(b, r); }
  std::uint64_t frameCharge(const gpu::Reservation& r) const override { return d_->frameCharge(r); }
  std::array<std::uint64_t, 2> queueCharge(const gpu::Reservation& r) const override { return d_->queueCharge(r); }
  std::uint64_t growCharge(std::uint64_t n) const override { return d_->growCharge(n); }
  std::uint64_t stagingCharge(std::uint64_t n) const override { return d_->stagingCharge(n); }
  gpu::Reservation need(const gpu::PassGraph& g) override {
    gpu::Reservation r = d_->need(g);
    for (const gpu::SlotDecl& s : g.slots)
      if (s.own == gpu::Ownership::FrameLocal && !s.carried && s.kind == gpu::SlotKind::Texture) r.textures += pad;
    return r;
  }
  std::shared_ptr<gpu::Recording> record(const std::shared_ptr<gpu::Frame>& f, const gpu::PassGraph& g,
                                         const gpu::Bindings& b, const gpu::GraphLabels& l) override {
    return d_->record(f, g, b, l);
  }
  gpu::Serial submit(std::span<const gpu::SegmentRef> s) override { return d_->submit(s); }
  void onComplete(gpu::Serial s, std::function<void(const gpu::Completion&)> fn) override { d_->onComplete(s, std::move(fn)); }
  gpu::Serial mark() override { return d_->mark(); }
  gpu::Completion wait(gpu::Serial s) override { return d_->wait(s); }
  gpu::Serial finished() const override { return d_->finished(); }
  using gpu::Device::allocate;
  std::shared_ptr<gpu::ResidentRange> allocate(gpu::Budget& b, std::uint64_t n, std::string l,
                                               gpu::Lineage retryOf, gpu::ResidentUsage usage) override {
    ++created;
    return d_->allocate(b, n, std::move(l), retryOf, usage);
  }
  std::shared_ptr<gpu::ResidentRange> allocateTexture(gpu::Budget& b, const gpu::TextureDesc& t, std::string l,
                                                      gpu::Lineage retryOf = {}) override {
    ++created;
    return d_->allocateTexture(b, t, std::move(l), retryOf);
  }
  std::shared_ptr<gpu::ResidentGroup> group(std::span<const std::shared_ptr<gpu::ResidentRange>> r, std::string* why = nullptr) override {
    return d_->group(r, why);
  }
  std::unique_ptr<gpu::Staged> stage(const std::shared_ptr<gpu::ResidentRange>& r, gpu::Lineage retryOf = {}) override {
    return d_->stage(r, retryOf);
  }
  gpu::Serial flushUploads() override { return d_->flushUploads(); }
  std::shared_ptr<gpu::Product> product(gpu::Budget& b, std::vector<gpu::ComponentDesc> c, std::string l,
                                        gpu::Lineage retryOf = {}) override {
    ++created;
    return d_->product(b, std::move(c), std::move(l), retryOf);
  }
  gpu::StructureSizes structureSizes(const gpu::StructureDesc& d) const override { return d_->structureSizes(d); }
  std::shared_ptr<gpu::Pipeline> computePipeline(const gpu::ComputePipelineDesc& d) override {
    ++created;
    return d_->computePipeline(d);
  }
  std::shared_ptr<gpu::Pipeline> renderPipeline(const gpu::RenderPipelineDesc& d) override {
    ++created;
    return d_->renderPipeline(d);
  }
  std::shared_ptr<gpu::Pipeline> tilePipeline(const gpu::TilePipelineDesc& d) override {
    ++created;
    return d_->tilePipeline(d);
  }
  gpu::Reclaimed reclaim() override { return d_->reclaim(); }
  void onMemoryShort(std::function<void()> fn) override { d_->onMemoryShort(std::move(fn)); }
  gpu::Outstanding outstanding() const override { return d_->outstanding(); }
  std::uint64_t errorCount() const override { return d_->errorCount(); }
  PipelineCounts pipelineCounts() const override { return d_->pipelineCounts(); }
  gpu::IncidentRead errors(std::uint64_t sinceId) const override { return d_->errors(sinceId); }
  std::uint64_t tableAddress() const override { return d_->tableAddress(); }
  gpu::ValidationState validationState() const override { return d_->validationState(); }

 private:
  gpu::Device* d_;
};

/// A counting device that holds each creation of a pipeline until its label is let through, and can refuse one.
class HoldingDevice final : public CountingDevice {
 public:
  using CountingDevice::CountingDevice;
  bool throws = false;  // in place of a refusal
  void let(const std::set<std::string>& labels) { change([&] { let_.insert(labels.begin(), labels.end()); }); }
  void let_all() { change([&] { all_ = true; }); }
  void hold_all() { change([&] { all_ = false, let_.clear(), made_.clear(); }); }
  void refuse(const std::string& label) { change([&] { refused_ = label; }); }  // and no other
  std::set<std::string> made() const {
    const std::lock_guard l(m_);
    return made_;
  }
  std::multiset<std::string> await_held(std::size_t n) {  // those held, once there are `n`: a failure if they don't come
    std::unique_lock l(m_);
    if (!cv_.wait_for(l, std::chrono::seconds(60), [&] { return held_.size() >= n; }))
      ADD_FAILURE() << "of " << n << " pipelines " << held_.size() << " are being made after a minute";
    return held_;
  }
  std::shared_ptr<gpu::Pipeline> computePipeline(const gpu::ComputePipelineDesc& d) override {
    return passes(d.label) ? CountingDevice::computePipeline(d) : nullptr;
  }
  std::shared_ptr<gpu::Pipeline> renderPipeline(const gpu::RenderPipelineDesc& d) override {
    return passes(d.label) ? CountingDevice::renderPipeline(d) : nullptr;
  }

 private:
  void change(const std::function<void()>& f) {
    const std::lock_guard l(m_);
    f();
    cv_.notify_all();
  }
  bool passes(const std::string& label) {
    std::unique_lock l(m_);
    const auto held = held_.insert(label);
    cv_.notify_all();
    cv_.wait(l, [&] { return all_ || let_.contains(label); });
    held_.erase(held);
    if (label == refused_) {
      if (throws) throw std::runtime_error("the driver gave up");
      return false;
    }
    made_.insert(label);
    return true;
  }
  mutable std::mutex m_;
  std::condition_variable cv_;
  std::set<std::string> let_, made_;
  std::multiset<std::string> held_;
  std::string refused_;
  bool all_ = false;
};

inline Params tint(float v) { return {Value::f32s(std::array<float, 3>{v, 0.5f, 0.25f})}; }
inline Params amount(float v) { return {Value::f32(v)}; }
inline Params seed(std::uint32_t v) { return {Value::u32(v)}; }
inline Params den1() { return {Value::u32(1)}; }

struct World {
  Registry r;
  gpu::DeviceClass cls;
  std::unique_ptr<gpu::trace::TraceDevice> td;
  std::uint32_t width = 64, height = 64;

  /// `shares`: the device's slots share memory (gpu.h). Off for what is measured of the graph's own storage.
  explicit World(bool standins = false, gpu::DeviceClass c = gpu::DeviceClass::VulkanCore, const ExecOptions& o = {}, bool shares = true)
      : cls(c) {
    if (standins) register_standins(r, true, o.wrap);
    else register_exec(r, o);
    gpu::DeviceOptions d;
    d.shareMemory = shares;
    td = gpu::trace::TraceDevice::create(c, d);
  }
  ResolvedPreset preset(const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {}, std::uint32_t steps = 1) const {
    std::string e;
    std::optional<ResolvedPreset> p = preset_for(r, cls, tuning, steps, width, height, &e);
    if (!p) {
      ADD_FAILURE() << "the preset did not resolve: " << e;
      return {};
    }
    return std::move(*p);
  }
  /// The registry as frames read it now (frozen again only when what it holds changed), and its warmed pipelines on the
  /// trace device, made from the previous set.
  std::shared_ptr<const RegistrySnapshot> snapshot() const {
    if (!frozen_ || frozen_->content_hash() != r.content_hash()) {
      frozen_ = r.freeze();
      history_.push_back(frozen_);  // a graph built against an earlier one keeps it
      std::string e;
      warmed_ = Pipelines::warm(*frozen_, td->device(), warmed_.get(), &e);
      if (!warmed_) ADD_FAILURE() << "the pipelines were not warmed: " << e;
    }
    return frozen_;
  }
  std::shared_ptr<const Pipelines> pipelines() const {
    snapshot();
    return warmed_;
  }
  InstanceContext context(const Graph& g, const Canonical& c, const Plan& p, const ResolvedPreset& pr, Resolver& res,
                          Chooser* ch = nullptr, CapacityTable* t = nullptr) const {
    InstanceContext x;
    x.graph = &g;
    x.canonical = &c;
    x.plan = &p;
    x.registry = snapshot();
    x.pipelines = pipelines();
    x.device = &td->device();
    x.preset = &pr;
    x.resolver = &res;
    x.chooser = ch;
    x.capacities = t;
    return x;
  }

 private:
  mutable std::shared_ptr<const RegistrySnapshot> frozen_;
  mutable std::shared_ptr<const Pipelines> warmed_;
  mutable std::vector<std::shared_ptr<const RegistrySnapshot>> history_;
};

/// A chain over the test kinds: t.fill, then each (kind, params) reading the one before, then t.encode on the last,
/// which is the picture; with the cache root on it when asked.
inline Graph chain(const RegistrySnapshot& r, const std::vector<std::pair<std::string, Params>>& mids, bool cache = false) {
  GraphBuilder b(r);
  NodeRef last = b.add("t.fill", den1());
  for (const auto& [k, p] : mids) last = b.add(k, p, {{Input::of(last)}});
  b.picture(last);
  const NodeRef out = b.add("t.encode", {}, {{Input::of(last)}});
  b.root(RootKind::Output, out);
  if (cache) b.root(RootKind::CacheWrite, out);
  return built(b.build());
}

/// The three-segment graph: fill -> tint (A) -> pool (B, judged); stack [A, B] (S, an accumulator); pool (C, judged,
/// the picture) -> encode. Its frame unit's segments: [fill, tint, stack step 0, B's pool to its report], [B's consume,
/// stack step 1, C's pool to its report], [C's consume, the encode].
inline Graph three_segments(const RegistrySnapshot& r) {
  GraphBuilder b(r);
  const NodeRef f = b.add("t.fill", den1());
  const NodeRef a = b.add("t.tint", tint(0.3f), {{Input::of(f)}});
  const NodeRef pb = b.add("t.pool", seed(1), {{Input::of(a)}});
  const NodeRef s = b.add("t.stack", {}, {{Input::of(a), Input::of(pb)}});
  const NodeRef pc = b.add("t.pool", seed(2), {{Input::of(s)}});
  b.picture(pc);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(pc)}}));
  return built(b.build());
}

/// Today's 3D frame over the stand-ins at `steps` distinct views, each with its step selector; one overlay node on each
/// step `overlay_on` marks (every step when empty) and absent elsewhere; an ids root on the composite when
/// `composite_ids`, and one on the view of each step in `ids_on`; an output root.
inline Graph views(const RegistrySnapshot& r, std::uint32_t steps, std::vector<bool> overlay_on = {},
                   std::vector<std::uint32_t> ids_on = {}, bool composite_ids = true) {
  const auto section = [](const std::string& s) {
    return ir::blake3({reinterpret_cast<const std::uint8_t*>(s.data()), s.size()});
  };
  GraphBuilder b(r);
  const std::array<float, 2> size{64, 64};
  const NodeRef ov = b.add("engine.overlay2d", {Value::of(section("overlay step")), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
  std::vector<Input> vs, os;
  std::vector<NodeRef> view;
  for (std::uint32_t k = 0; k < steps; ++k) {
    view.push_back(b.add("engine.view3d", {Value::of(section("view")), Value::of(section("scene3")), Value::u32(k)}, {{}}));
    vs.push_back(Input::of(view.back()));
    os.push_back(overlay_on.empty() || overlay_on[k] ? Input::of(ov) : Input::absent());
  }
  const NodeRef comp = b.add("engine.composite", {Value::f32s(std::array<float, 3>{0, 0, 0}), Value::f32s(size), Value::u32(0)},
                             {std::move(vs), std::move(os)});
  b.picture(comp);
  b.root(RootKind::Output, b.add("engine.out.rgba8", {}, {{Input::of(comp)}}));
  if (composite_ids) b.root(RootKind::Ids, comp);
  for (std::uint32_t k : ids_on) b.root(RootKind::Ids, view[k]);
  return built(b.build());
}

/// The steps of the views whose ids a graph's shape demands (each view's step selector).
inline std::set<std::uint32_t> demanded_views(const Graph& g, const Canonical& c) {
  std::set<std::uint32_t> out;
  for (std::size_t i = 0; i < c.shape.nodes.size(); ++i)
    if (c.shape.nodes[i].kind == "engine.view3d" && c.shape.nodes[i].ids) out.insert(g.nodes()[c.graph_node[i]].params[2].u);
  return out;
}

/// Whether the shape demands the ids of its node of `kind` (one such node).
inline bool demanded(const Canonical& c, std::string_view kind) {
  for (const ShapeNode& n : c.shape.nodes)
    if (n.kind == kind) return n.ids;
  ADD_FAILURE() << "no " << kind;
  return false;
}

inline std::vector<std::string> chain_ids(const Plan& p) {
  std::vector<std::string> out;
  for (const PlanChain& c : p.chains) out.push_back(c.id);
  return out;
}

/// The graph slot of a unit whose label contains `part`, or -1.
inline std::int64_t slot_of(const Unit& u, const std::string& part) {
  for (std::size_t s = 0; s < u.labels.slots.size(); ++s)
    if (u.labels.slots[s].find(part) != std::string::npos) return std::int64_t(s);
  return -1;
}

/// The labels of a unit's passes, in order.
inline std::vector<std::string> pass_labels(const Unit& u) { return u.labels.passes; }

/// The fills of a unit (InstanceContext::lifetime_fill), per slot.
inline std::map<std::uint32_t, std::uint32_t> lifetime_fills(const Unit& u) {
  std::map<std::uint32_t, std::uint32_t> out;
  for (std::size_t p = 0; p < u.passes.size(); ++p)
    if (u.passes[p].kind == PassSite::Kind::LifetimeFill) ++out[u.graph.uses[u.graph.passes[p].firstUse].slot];
  return out;
}

/// The texture slots a fill has to reach however many lifetimes they hold: the frame-local ones, but those carried in
/// and the transient ones.
inline std::set<std::uint32_t> textures_to_fill(const Unit& u) {
  std::set<std::uint32_t> out;
  for (std::uint32_t s = 0; s < u.graph.slots.size(); ++s) {
    const gpu::SlotDecl& d = u.graph.slots[s];
    if (d.kind == gpu::SlotKind::Texture && d.own == gpu::Ownership::FrameLocal && !d.carried &&
        !(d.texture.usage & gpu::kTexTransient))
      out.insert(s);
  }
  return out;
}

/// The labels of a unit's carried slots.
inline std::set<std::string> carried(const Unit& u) {
  std::set<std::string> out;
  for (std::size_t s = 0; s < u.graph.slots.size(); ++s)
    if (u.graph.slots[s].carried) out.insert(u.labels.slots[s]);
  return out;
}

/// The access of a slot's first use in a unit.
inline std::optional<gpu::Access> first_access(const Unit& u, std::uint32_t slot) {
  for (const gpu::PassDecl& p : u.graph.passes)
    for (std::uint32_t k = 0; k < p.useCount; ++k)
      if (u.graph.uses[p.firstUse + k].slot == slot) return u.graph.uses[p.firstUse + k].access;
  return std::nullopt;
}

class PickChooser final : public Chooser {
 public:
  explicit PickChooser(std::uint32_t p) : p_(p) {}
  std::uint32_t choose(std::string_view, std::string_view, std::span<const std::string> m) override {
    return std::min<std::uint32_t>(p_, std::uint32_t(m.size() - 1));
  }

 private:
  std::uint32_t p_;
};

}  // namespace palladion::graph::test
