// A package built by hand for the build-stage tests: nodes, an expression graph,
// timing and tracks, packed with every default stored as every builder does.
#pragma once
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/time.h"
#include "palladion/ir/schema.h"

namespace palladion::eval::test {

namespace S = palladion::schema;

inline constexpr std::int64_t kUnboundedLo = std::numeric_limits<std::int64_t>::min();
inline constexpr std::int64_t kUnboundedHi = std::numeric_limits<std::int64_t>::max();

inline S::TimeAnchor start(std::uint32_t i) { return S::TimeAnchor(S::TimeAnchorKind::IntervalStart, i); }
inline S::TimeAnchor end(std::uint32_t i) { return S::TimeAnchor(S::TimeAnchorKind::IntervalEnd, i); }
inline S::TimeAnchor scene_start() { return S::TimeAnchor(S::TimeAnchorKind::SceneStart, 0); }
inline S::TimeAnchor cue_at(std::uint32_t j) { return S::TimeAnchor(S::TimeAnchorKind::Cue, j); }

inline std::unique_ptr<S::ProvenanceT> at_line(std::uint32_t line) {
  auto p = std::make_unique<S::ProvenanceT>();
  p->file = "scene.py";
  p->line = line;
  return p;
}

inline S::ValueUnion constant(std::vector<double> v) {
  S::ValueUnion u;
  S::ConstantT c;
  c.values = std::move(v);
  u.Set(std::move(c));
  return u;
}
inline S::ValueUnion expr(std::vector<std::uint32_t> outputs) {
  S::ValueUnion u;
  S::ExprRefT r;
  r.outputs = std::move(outputs);
  u.Set(std::move(r));
  return u;
}
inline S::ValueUnion from_current() {
  S::ValueUnion u;
  u.Set(S::FromCurrentT{});
  return u;
}

struct Scene {
  std::unique_ptr<S::ScenePackageT> pkg = std::make_unique<S::ScenePackageT>();
  std::int64_t frame;  // Flicks per frame
  Builder b;           // the scene's expression graph

  explicit Scene(std::int64_t fps = 60) : frame(kFlicksPerSecond / fps) {
    pkg->schema_version = ir::kSchemaVersion;
    pkg->frame_rate = std::make_unique<S::Rational>(fps, 1);
    pkg->composition = std::make_unique<S::CompositionT>();
    pkg->composition->timing = std::make_unique<S::TimingT>();
  }
  S::TimingT& t() { return *pkg->composition->timing; }

  // -- nodes and inputs
  std::uint32_t node(std::string type_name = "Circle", std::uint64_t id = 0) {
    auto n = std::make_unique<S::NodeT>();
    const auto i = std::uint32_t(pkg->composition->nodes.size());
    n->id = id ? id : 0x5000 + i;
    n->parent = i == 0 ? -1 : 0;
    n->type_name = std::move(type_name);
    n->kind.Set(S::GroupT{});
    n->provenance = at_line(10 + i);
    pkg->composition->nodes.push_back(std::move(n));
    return i;
  }
  void base(std::uint32_t node, S::PropertyId id, S::ValueUnion v) {
    auto p = std::make_unique<S::PropertyT>();
    p->id = id;
    p->value = std::move(v);
    pkg->composition->nodes[node]->properties.push_back(std::move(p));
  }
  E slider(std::string name) {
    auto slot = std::make_unique<S::RuntimeInputSlotT>();
    slot->name = std::move(name);
    slot->max = 1;
    pkg->runtime_inputs.push_back(std::move(slot));
    return b.runtime_input(std::uint32_t(pkg->runtime_inputs.size() - 1));
  }

  // -- timing
  std::uint32_t interval(std::int64_t min, std::int64_t pref, std::int64_t max, double weight = 1.0,
                         S::IntervalGroup group = S::IntervalGroup::Leaf, std::vector<std::uint32_t> children = {},
                         std::string label = {}) {
    auto iv = std::make_unique<S::IntervalT>();
    iv->min = min;
    iv->preferred = pref;
    iv->max = max;
    iv->weight = weight;
    iv->group = group;
    iv->children = std::move(children);
    iv->label = std::move(label);
    iv->provenance = at_line(100 + std::uint32_t(t().intervals.size()));
    t().intervals.push_back(std::move(iv));
    return std::uint32_t(t().intervals.size() - 1);
  }
  std::uint32_t fixed(std::int64_t flicks, std::string label = {}) {
    return interval(flicks, flicks, flicks, 1.0, S::IntervalGroup::Leaf, {}, std::move(label));
  }
  std::uint32_t frames(std::int64_t n, std::string label = {}) { return fixed(n * frame, std::move(label)); }
  std::uint32_t elastic(std::int64_t pref, std::string label = {}, double weight = 1.0) {
    return interval(0, pref, kUnboundedHi, weight, S::IntervalGroup::Leaf, {}, std::move(label));
  }
  std::uint32_t seq(std::vector<std::uint32_t> children, std::string label = {}) {
    return interval(0, 0, kUnboundedHi, 0.0, S::IntervalGroup::Sequential, std::move(children), std::move(label));
  }
  std::uint32_t par(std::vector<std::uint32_t> children, std::string label = {}) {
    return interval(0, 0, kUnboundedHi, 0.0, S::IntervalGroup::Parallel, std::move(children), std::move(label));
  }
  void constrain(S::TimeAnchor a, S::TimeAnchor b, std::int64_t lo, std::int64_t hi, std::string label = {},
                 std::uint32_t line = 7) {
    auto c = std::make_unique<S::ConstraintT>();
    c->a = std::make_unique<S::TimeAnchor>(a);
    c->b = std::make_unique<S::TimeAnchor>(b);
    c->lo = lo;
    c->hi = hi;
    c->label = std::move(label);
    c->provenance = at_line(line);
    t().constraints.push_back(std::move(c));
  }
  std::uint32_t cue(std::string name, std::int64_t time) {
    auto c = std::make_unique<S::CueT>();
    c->name = std::move(name);
    c->time = time;
    pkg->composition->cues.push_back(std::move(c));
    return std::uint32_t(pkg->composition->cues.size() - 1);
  }

  // -- tracks: one per (node, property), clips in the order added
  S::TrackT& track(std::uint32_t node, S::PropertyId property) {
    for (auto& tr : pkg->composition->tracks)
      if (tr->node == node && tr->property == property) return *tr;
    auto tr = std::make_unique<S::TrackT>();
    tr->node = node;
    tr->property = property;
    pkg->composition->tracks.push_back(std::move(tr));
    return *pkg->composition->tracks.back();
  }
  std::uint32_t clip(std::uint32_t node, S::PropertyId property, std::uint32_t interval, S::ClipContentUnion content,
                     S::ClipMode mode = S::ClipMode::Absolute, std::uint32_t line = 0) {
    S::TrackT& tr = track(node, property);
    auto c = std::make_unique<S::ClipT>();
    c->interval = interval;
    c->mode = mode;
    c->content = std::move(content);
    c->provenance = at_line(line ? line : 200 + std::uint32_t(tr.clips.size()));
    tr.clips.push_back(std::move(c));
    return std::uint32_t(tr.clips.size() - 1);
  }
  std::uint32_t tween(std::uint32_t node, S::PropertyId property, std::uint32_t interval, S::ValueUnion from,
                      S::ValueUnion to, S::ClipMode mode = S::ClipMode::Absolute, std::uint32_t line = 0,
                      std::uint32_t rate = kNone) {
    S::ClipContentUnion u;
    S::TweenT tw;
    tw.from = std::move(from);
    tw.to = std::move(to);
    tw.rate = rate;
    u.Set(std::move(tw));
    return clip(node, property, interval, std::move(u), mode, line);
  }
  std::uint32_t spring(std::uint32_t node, S::PropertyId property, std::uint32_t interval, S::ValueUnion target,
                       double stiffness, double damping, double mass = 1.0, std::uint32_t line = 0) {
    S::ClipContentUnion u;
    S::SpringT sp;
    sp.target = std::move(target);
    sp.stiffness = stiffness;
    sp.damping = damping;
    sp.mass = mass;
    u.Set(std::move(sp));
    return clip(node, property, interval, std::move(u), S::ClipMode::Absolute, line);
  }

  /// A StepClip (C3 AD13): `step`'s outputs, Param 0 progress, 1..n the previous sample,
  /// n+1 elapsed seconds, n+2 the frame period.
  std::uint32_t step(std::uint32_t node, S::PropertyId property, std::uint32_t interval,
                     std::vector<std::uint32_t> outputs, std::uint32_t order = 0,
                     S::ClipMode mode = S::ClipMode::Absolute, std::uint32_t line = 0) {
    S::ClipContentUnion u;
    S::StepClipT st;
    st.step = std::make_unique<S::ExprRefT>();
    st.step->outputs = std::move(outputs);
    st.order = order;
    u.Set(std::move(st));
    return clip(node, property, interval, std::move(u), mode, line);
  }

  /// The packed IR (the graph built so far included).
  const S::ScenePackage& pack() {
    pkg->composition->expr = to_schema(b.graph);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::ScenePackage::Pack(fbb, pkg.get()));
    bytes.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    return *S::GetScenePackage(bytes.data());
  }
  std::vector<std::uint8_t> bytes;
};

}  // namespace palladion::eval::test
