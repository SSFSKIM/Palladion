// What M2's tests share: a world (a registry, a trace device, a preset), graph builders over the test kinds, instance
// contexts and lookups by label.
#pragma once
#include <gtest/gtest.h>

#include <array>
#include <map>
#include <memory>
#include <set>
#include <string>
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

inline Params tint(float v) { return {Value::f32s(std::array<float, 3>{v, 0.5f, 0.25f})}; }
inline Params amount(float v) { return {Value::f32(v)}; }
inline Params seed(std::uint32_t v) { return {Value::u32(v)}; }
inline Params den1() { return {Value::u32(1)}; }

struct World {
  Registry r;
  gpu::DeviceClass cls;
  std::unique_ptr<gpu::trace::TraceDevice> td;
  std::uint32_t width = 64, height = 64;

  explicit World(bool standins = false, gpu::DeviceClass c = gpu::DeviceClass::VulkanCore, const ExecOptions& o = {})
      : cls(c) {
    if (standins) register_standins(r, true, o.wrap);
    else register_exec(r, o);
    td = gpu::trace::TraceDevice::create(c);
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
  const NodeRef ov = b.add("engine.overlay2d", {Value::of(section("overlay step")), Value::f32s(size)});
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
