// Opening a package (the plan's D8, without the cache and without laziness in M2): the bytes
// owned and verified, the evaluator created with default options (D11), the analysis of what
// varies (D5), the resident evaluation at the first instant, the paint order, and the records of
// every node that cannot vary, made once.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <span>

#include "palladion/ir/container.h"
#include "palladion/scene/frame_program.h"
#include "program.h"
#include "writer.h"

namespace palladion::scene {

namespace {

using Clock = std::chrono::steady_clock;
double ms_since(Clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

std::size_t scene_bytes(const eval::EvaluatedScene& s) {
  return s.nodes.capacity() * sizeof(eval::EvaluatedNode) + s.reads.capacity() * sizeof(double) +
         s.has_read.capacity() + s.in_frame.size() * (sizeof(eval::Mat4) + 32);
}

}  // namespace

OpenedScene::OpenedScene() : impl_(std::make_unique<Impl>()) {}
OpenedScene::~OpenedScene() = default;

const eval::SceneEvaluator& OpenedScene::evaluator() const { return *impl_->evaluator; }
std::int64_t OpenedScene::duration() const { return impl_->evaluator->duration(); }
const ir::Hash& OpenedScene::package_hash() const { return impl_->container.package_hash; }
const OpenStages& OpenedScene::stages() const { return impl_->stages; }
const OpenCounts& OpenedScene::counts() const { return impl_->counts; }

std::shared_ptr<const OpenedScene> OpenedScene::open_file(const std::filesystem::path& path,
                                                          ir::Diagnostics& diagnostics, const OpenOptions& options) {
  const auto t0 = Clock::now();
  std::string error;
  auto bytes = ir::read_file(path, error);
  if (!bytes) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), path.string() + ": " + error);
    return nullptr;
  }
  const double read_ms = ms_since(t0);
  auto out = open(std::move(*bytes), diagnostics, options);
  if (out) const_cast<OpenStages&>(out->impl_->stages).read_ms = read_ms;  // before anyone shares it
  return out;
}

std::shared_ptr<const OpenedScene> OpenedScene::open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics,
                                                     const OpenOptions& options) {
  std::shared_ptr<OpenedScene> out(new OpenedScene());
  Impl& o = *out->impl_;
  o.bytes = std::move(bytes);

  auto t = Clock::now();
  auto container = ir::parse_container(o.bytes, ir::Verify::Full, diagnostics);
  if (!container) return nullptr;
  o.container = std::move(*container);
  o.stages.verify_ms = ms_since(t);

  t = Clock::now();
  o.evaluator = eval::SceneEvaluator::create(o.container, diagnostics, options.inputs);
  if (!o.evaluator) return nullptr;
  o.stages.create_ms = ms_since(t);
  o.e = &eval::impl_of(*o.evaluator);
  const detail::EvalImpl& e = *o.e;
  if (!e.unbaked.empty()) {  // default options refuse a missing bake at creation; never reached
    diagnostics.add(ir::code("EVAL_UNSUPPORTED"), "a package with a bake missing is not opened by the frame program");
    return nullptr;
  }

  t = Clock::now();
  o.varies = std::make_unique<detail::Varies>(e, options.every_step_varies);
  o.stages.analysis_ms = ms_since(t);

  t = Clock::now();
  o.resident_time = o.evaluator->step_times(0, 1)[0];
  o.resident = e.evaluate(o.resident_time);
  o.resident.in_frame.clear();
  o.stages.resident_ms = ms_since(t);

  t = Clock::now();
  const std::size_t count = e.nodes.size();
  for (std::uint32_t i = 0; i < count; ++i) {
    const eval::NodePrep& p = e.nodes[i];
    if (p.kind == schema::NodeKind::Surface || p.card == std::int32_t(i)) o.tier1_nodes.push_back(i);
    if (p.kind == schema::NodeKind::Light) o.lights.push_back(i);
  }
  // The paint order is static when no ZIndex or PaintRank step can vary: the order paint() visits
  // at the resident instant, visibility aside.
  o.order_static = true;
  std::int32_t view_transform = -1;  // the view group's transform step
  for (std::uint32_t s = 0; s < e.order.size(); ++s) {
    const detail::EvalStep& step = e.order[s];
    if (step.kind == detail::EvalStep::Kind::Property &&
        (step.property == schema::PropertyId::ZIndex || step.property == schema::PropertyId::PaintRank) &&
        o.varies->step_ever(s))
      o.order_static = false;
    if (step.kind == detail::EvalStep::Kind::Transform && step.node == e.view_group) view_transform = std::int32_t(s);
  }
  if (o.order_static) {
    auto key = [&](std::uint32_t i) {
      auto z = [](double v) { return std::isnan(v) ? 0.0 : v; };
      const detail::EvaluatedNode& n = o.resident.nodes[i];
      return std::pair{z(n[schema::PropertyId::ZIndex][0]), z(n[schema::PropertyId::PaintRank][0])};
    };
    auto visit = [&](auto&& self, std::span<const std::uint32_t> siblings) -> void {
      std::vector<std::uint32_t> order(siblings.begin(), siblings.end());
      std::stable_sort(order.begin(), order.end(), [&](std::uint32_t a, std::uint32_t b) { return key(a) < key(b); });
      for (std::uint32_t i : order) {
        const std::size_t at = o.paint_list.size();
        o.paint_list.push_back({i, 0});
        self(self, e.nodes[i].children);
        o.paint_list[at].end = std::uint32_t(o.paint_list.size());
      }
    };
    visit(visit, e.roots);
  }
  // A node's overlay records are made once when none of its steps can vary, and, for a lattice,
  // the view group it measures its zoom by cannot move either.
  const bool view_moves = view_transform >= 0 && o.varies->step_ever(std::uint32_t(view_transform));
  o.record_resident.assign(count, 0);
  o.node_records.assign(count, {});
  bool overlay_resident = o.order_static;
  for (std::uint32_t i = 0; i < count; ++i) {
    const eval::NodePrep& p = e.nodes[i];
    if (!p.draws_2d() || p.embedding != schema::Embedding::Screen) continue;
    o.record_resident[i] = !o.varies->node_varies(i) && !(p.lattice && view_moves);
    overlay_resident = overlay_resident && o.record_resident[i];
  }
  {
    auto block = std::make_shared<std::vector<Draw2>>();
    detail::EvaluatedScene* scenes[1] = {&o.resident};
    const std::int64_t times[1] = {o.resident_time};
    detail::Writer w(o, scenes, times, false);
    for (std::uint32_t i = 0; i < count; ++i) {
      if (!o.record_resident[i]) continue;
      Impl::NodeRecords& r = o.node_records[i];
      r.first = std::uint32_t(block->size());
      const std::size_t unresolved = w.unresolved().size();
      w.overlay_draws(o.resident, i, *block);
      r.count = std::uint32_t(block->size() - r.first);
      r.unresolved = w.unresolved().size() > unresolved;
    }
    o.counts.resident_draws = std::uint32_t(block->size());
    o.counts.resident_record_bytes = block->capacity() * sizeof(Draw2);
    auto finite = [](std::span<const float> v) {
      return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); });
    };
    for (const Draw2& d : *block)
      o.resident_finite = o.resident_finite && finite(d.transform) && (!d.scene_map || finite(*d.scene_map));
    for (const Draw2& d : *block)
      if (d.geometry.path)
        o.counts.resident_record_bytes += d.geometry.path->verbs.size() + d.geometry.path->points.size() * sizeof(Vec2);
    o.resident_block = std::move(block);
  }
  if (overlay_resident) {
    detail::EvaluatedScene* scenes[1] = {&o.resident};
    const std::int64_t times[1] = {o.resident_time};
    detail::Writer w(o, scenes, times, false);
    o.resident_overlay = w.overlay_step(o.resident);
    for (const auto& [node, time] : w.unresolved()) o.resident_overlay_unresolved.push_back(node);
  }
  o.resident.in_frame.clear();  // the records' framed products: published empty (D6)
  o.stages.records_ms = ms_since(t);

  o.counts.nodes = std::uint32_t(count);
  o.counts.steps = std::uint32_t(e.order.size());
  o.counts.varying_steps = std::uint32_t(o.varies->ever().size());
  for (std::uint32_t i = 0; i < count; ++i) o.counts.varying_nodes += o.varies->node_varies(i);
  o.counts.paint_order_static = o.order_static;
  o.counts.overlay_resident = o.resident_overlay != nullptr;
  o.counts.resident_scene_bytes = scene_bytes(o.resident);
  return out;
}

bool OpenedScene::holds_between(std::int64_t a, std::int64_t b, std::uint32_t shutter_steps) const {
  const eval::SceneEvaluator& ev = *impl_->evaluator;
  if (shutter_steps == 0 || !ev.grid().frame_in_range(a) || !ev.grid().frame_in_range(b)) return false;
  if (a > b) std::swap(a, b);
  const std::vector<std::int64_t> ta = ev.step_times(a, shutter_steps), tb = ev.step_times(b, shutter_steps);
  if (ta.front() == tb.back()) return true;  // one instant: nothing can change inside it
  detail::Varies::Scratch scratch = impl_->varies->scratch();
  return !impl_->varies->any(detail::Span{ta.front(), tb.back()}, scratch);
}

}  // namespace palladion::scene
