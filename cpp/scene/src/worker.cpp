// A worker (the plan's D6): one EvaluatedScene per shutter step it has needed, copied from the
// resident scene at first need and kept between frames. A frame runs again, in each scene, the
// steps that can vary between that scene's previous instant and its new one (D5.4), and writes
// its description (writer.h). A frame whose shutter interval holds uses one scene whatever the
// preset's step count; a package in which nothing varies gives a worker no copy at all.
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "palladion/ir/self_check.h"
#include "palladion/ir/snapshot.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/frame_program.h"
#include "program.h"
#include "writer.h"

namespace palladion::scene {

namespace {

using detail::EvaluatedScene;

/// Node i of a scene a worker holds: the one accessor of a worker's scene's nodes outside the
/// evaluator's run_step (the writer has the other, writer.h), so that a scene holding only the nodes
/// that can vary is a change at these two places and in the steps the evaluator runs.
const eval::EvaluatedNode& node(const EvaluatedScene& sc, std::size_t i) { return sc.nodes[i]; }

[[noreturn]] void defect(std::int64_t frame, std::uint32_t steps, const std::string& what) {
  std::fprintf(stderr, "palladion: N1 frame %lld at %u shutter steps: %s\n", static_cast<long long>(frame), steps,
               what.c_str());
  std::abort();
}

/// The first difference between a scene a worker ran steps in (`a`) and the scene evaluated in
/// full at its instant (`b`), every value by its bits (read_varies_test.cpp's scene_difference,
/// with every read the full evaluation took compared, taken again or not: a kernel reads them). The
/// resident scene, which a worker of a package where nothing varies uses at every instant, holds
/// the first instant's time.
std::string scene_difference(const EvaluatedScene& a, const EvaluatedScene& b, bool resident) {
  auto bits = [](const auto& x, const auto& y) {
    return x.size() == y.size() && std::memcmp(x.data(), y.data(), sizeof(x[0]) * x.size()) == 0;
  };
  auto same = [](double x, double y) { return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y); };
  auto same_bounds = [&](const eval::Bounds& x, const eval::Bounds& y) { return bits(x.min, y.min) && bits(x.max, y.max); };
  if (a.time != b.time && !resident) return "time";  // the resident scene serves every instant
  if (a.nodes.size() != b.nodes.size()) return "node count";
  for (std::size_t i = 0; i < a.nodes.size(); ++i) {
    const eval::EvaluatedNode &x = a.nodes[i], &y = b.nodes[i];
    const std::string at = "node " + std::to_string(i) + ": ";
    for (std::size_t k = 0; k < eval::kPropertyCount; ++k)
      if (!bits(x.properties[k], y.properties[k])) return at + "property " + std::to_string(k);
    if (!bits(x.world, y.world) || !bits(x.local, y.local)) return at + "transform";
    if (x.visible != y.visible || !same(x.opacity, y.opacity) || !same(x.stroke_scale, y.stroke_scale))
      return at + "paint";
    if (x.embedding != y.embedding || x.domain != y.domain) return at + "embedding";
    if (!same_bounds(x.bounds, y.bounds) || !same_bounds(x.local_bounds, y.local_bounds)) return at + "bounds";
    if (x.geometry.kind != y.geometry.kind || x.geometry.resource != y.geometry.resource ||
        !x.geometry.path != !y.geometry.path)
      return at + "geometry";
    if (x.geometry.path && x.geometry.path != y.geometry.path &&
        (x.geometry.path->verbs != y.geometry.path->verbs || !bits(x.geometry.path->points, y.geometry.path->points) ||
         x.geometry.path->complete != y.geometry.path->complete))
      return at + "points";
  }
  if (a.reads.size() != b.reads.size()) return "read count";
  for (std::size_t r = 0; r < b.reads.size(); ++r)
    if (b.has_read[r] && !same(a.reads[r], b.reads[r])) return "read " + std::to_string(r);
  return {};
}

std::string messages(const ir::Diagnostics& d) {
  std::string out;
  for (const ir::Diagnostic& x : d.items()) out += std::string(x.code->code) + ": " + x.message + "\n";
  return out;
}

bool finite(std::span<const float> v) {
  for (float x : v)
    if (!std::isfinite(x)) return false;
  return true;
}

}  // namespace

struct Worker::State {
  std::shared_ptr<const OpenedScene> scene;
  const OpenedScene::Impl& o;
  detail::Varies::Scratch scratch;
  std::vector<std::unique_ptr<EvaluatedScene>> scenes;  // by shutter step index, made at first need
  std::vector<std::uint32_t> rerun;
  WorkerCounts counts;

  explicit State(std::shared_ptr<const OpenedScene> s)
      : scene(std::move(s)), o(scene->impl()), scratch(o.varies->scratch()) {}

  /// Scene k at instant t: made from the resident scene with every step that can vary run, or
  /// moved from its previous instant by the steps that can vary between the two.
  EvaluatedScene& advance(std::size_t k, std::int64_t t) {
    // Nothing can vary: every record and the whole overlay were made at open, so nothing writes
    // into the scene (the framed products are written only for a node that can vary; the writer
    // aborts on a write to the shared resident scene) and it serves every frame uncopied.
    if (o.varies->ever().empty()) return const_cast<EvaluatedScene&>(o.resident);
    if (scenes.size() <= k) scenes.resize(k + 1);
    std::unique_ptr<EvaluatedScene>& sc = scenes[k];
    const std::vector<std::uint32_t>* run = &rerun;
    if (!sc) {
      sc = std::make_unique<EvaluatedScene>(o.resident);
      ++counts.scene_copies;
      run = &o.varies->ever();
    } else if (sc->time == t) {
      return *sc;
    } else {
      o.varies->steps(detail::Span::between(sc->time, t), scratch, rerun);
    }
    sc->time = t;
    if (!run->empty()) {
      // As evaluate_steps: each step that runs again takes its reads anew, and no framed product
      // of the previous instant is kept.
      std::fill(sc->has_read.begin(), sc->has_read.end(), 0);
      sc->in_frame.clear();
      for (std::uint32_t s : *run) o.e->run_step(*sc, s, t, {});
      counts.steps_run += run->size();
    }
    return *sc;
  }
};

Worker::Worker(std::shared_ptr<const OpenedScene> scene) : s_(std::make_unique<State>(std::move(scene))) {}
Worker::~Worker() = default;
Worker::Worker(Worker&&) noexcept = default;
Worker& Worker::operator=(Worker&&) noexcept = default;
const WorkerCounts& Worker::counts() const { return s_->counts; }

std::size_t Worker::state_bytes() const {
  std::size_t out = 0;
  const EvaluatedScene& resident = s_->o.resident;
  for (const auto& sc : s_->scenes) {
    if (!sc) continue;
    out += sizeof(EvaluatedScene) + sc->nodes.capacity() * sizeof(eval::EvaluatedNode) +
           sc->reads.capacity() * sizeof(double) + sc->has_read.capacity() +
           sc->in_frame.size() * (sizeof(eval::Mat4) + 32);
    for (std::size_t i = 0; i < sc->nodes.size(); ++i) {
      const auto& p = node(*sc, i).geometry.path;
      if (p && p != node(resident, std::uint32_t(i)).geometry.path)
        out += sizeof(eval::EvaluatedPath) + p->verbs.capacity() + p->points.capacity() * sizeof(double);
    }
  }
  const detail::Varies::Scratch& x = s_->scratch;
  out += x.properties.capacity() * sizeof(std::uint32_t) + x.transform.capacity() + x.paint.capacity() +
         x.step.capacity() + x.read.capacity() + s_->rerun.capacity() * sizeof(std::uint32_t);
  return out;
}

std::shared_ptr<const FrameDescription> Worker::describe(std::int64_t frame, std::uint32_t shutter_steps,
                                                         ir::Diagnostics& diagnostics) {
  State& s = *s_;
  const OpenedScene::Impl& o = s.o;
  const eval::SceneEvaluator& ev = *o.evaluator;
  ir::Diagnostics own;
  std::shared_ptr<const FrameDescription> out;
  std::vector<std::int64_t> times;
  std::vector<EvaluatedScene*> scenes;
  // SceneEvaluator::snapshot's refusals before any evaluation, with its messages (D15).
  if (shutter_steps == 0) {
    own.add(ir::code("SNAPSHOT_INVALID"), "shutter_steps: 0; a preset has at least one shutter step");
  } else if (!ev.grid().frame_in_range(frame)) {
    own.add(ir::code("SNAPSHOT_INVALID"),
            "frame " + std::to_string(frame) + " is outside the Flicks range: its span does not fit in int64");
  } else {
    ++s.counts.frames;
    times = ev.step_times(frame, shutter_steps);
    const bool held = times.size() == 1 || !o.varies->any(detail::Span{times.front(), times.back()}, s.scratch);
    const std::size_t m = held ? 1 : times.size();
    for (std::size_t k = 0; k < m; ++k) scenes.push_back(&s.advance(k, times[k]));
    if (ir::self_check())
      for (std::size_t k = 0; k < m; ++k)
        if (const std::string d = scene_difference(*scenes[k], o.e->evaluate(times[k]), scenes[k] == &o.resident);
            !d.empty())
          defect(frame, shutter_steps,
                 "the scene of shutter step " + std::to_string(k) + " differs from the full evaluation at " +
                     std::to_string(times[k]) + " Flicks: " + d);
    detail::Writer w(o, scenes, times, true);
    auto d = w.run(s.scene);
    s.counts.records_made += w.records_made();
    for (const auto& [node, time] : w.unresolved())
      own.add(ir::code("PLOT_UNRESOLVED"), "frame " + std::to_string(frame) + ", node " + std::to_string(node) +
                                               ": its curve was not resolved within the sampling limits at t = " +
                                               std::to_string(time) + " Flicks");
    if (d) {
      // Every transform finite (validate_snapshot's rule); where one is not, the snapshot's own
      // check names it, with its message.
      bool ok = true;
      for (const CameraStep& c : d->view->steps) ok = ok && finite(c.view_from_world);
      for (const Draw3& x : d->scene3->draws)
        for (const Mat4& m4 : x.model) ok = ok && finite(m4);
      for (const Card& c : d->scene3->cards) {
        for (const Mat4& m4 : c.plane) ok = ok && finite(m4);
        for (const Draw2& x : c.content->draws) ok = ok && finite(x.transform);
      }
      const Draw2* rb = o.resident_block && !o.resident_block->empty() ? o.resident_block->data() : nullptr;
      const Draw2* re = rb ? rb + o.resident_block->size() : nullptr;
      for (const auto& step : d->overlay)
        for (const Draw2* x : step->draws)
          if (!(rb && x >= rb && x < re && o.resident_finite))
            ok = ok && finite(x->transform) && (!x->scene_map || finite(*x->scene_map));
      if (!ok) {
        const std::vector<std::uint8_t> bytes = to_snapshot(*d);
        const ir::Diagnostics invalid = ir::validate_snapshot(bytes, shutter_steps, ir::producer_snapshot_checks());
        for (const ir::Diagnostic& x : invalid.items())
          own.add(*x.code, "frame " + std::to_string(frame) + ": " + x.message);
      }
      if (!own.has_errors()) out = std::move(d);
    }
  }
  if (ir::self_check()) {
    // The oracle (D4): the opened scene's own evaluator, its bytes and its refusal.
    ir::Diagnostics want_d;
    const auto want = ev.snapshot(frame, shutter_steps, want_d);
    if (!want != !out || messages(want_d) != messages(own))
      defect(frame, shutter_steps,
             std::string("refused ") + (out ? "by the snapshot only" : (want ? "by N1 only" : "by both, differently")) +
                 "\nN1:\n" + messages(own) + "snapshot:\n" + messages(want_d));
    if (out && to_snapshot(*out) != *want) defect(frame, shutter_steps, "the description's bytes differ from the snapshot's");
  }
  for (const ir::Diagnostic& x : own.items()) diagnostics.add(*x.code, x.message);
  return out;
}

}  // namespace palladion::scene
