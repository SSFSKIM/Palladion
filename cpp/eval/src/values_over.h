// The values of some trackers of a scene at any instant of the film, with nothing else of the scene evaluated: for what the
// build works out from how something goes over time (upright.h, followed.h).
#pragma once
#include <algorithm>
#include <cstdint>
#include <set>
#include <span>
#include <thread>
#include <vector>

#include "palladion/eval/scene.h"
#include "scene_impl.h"

namespace palladion::eval {

class ValuesOver {
 public:
  ValuesOver(const SceneEvaluator::Impl& e, std::vector<std::uint32_t> of) : e_(e), of_(std::move(of)) {
    constexpr auto value = schema::PropertyId::Value;
    if (!e.clip_graph) {  // nothing reads anything
      for (std::uint32_t s = 0; s < e.order.size(); ++s)
        if (e.order[s].property == value && std::ranges::find(of_, e.order[s].node) != of_.end()) steps_.push_back(s);
    } else {
      const ReadGraph& graph = e.clip_graph->steps();
      std::vector<char> seen(graph.order.size(), 0);
      std::vector<std::uint32_t> stack;
      for (const std::uint32_t n : of_) stack.push_back(graph.position[step_index(n, EvalStep::Kind::Property, value)]);
      while (!stack.empty()) {
        const std::uint32_t s = stack.back();
        stack.pop_back();
        if (seen[s]) continue;
        seen[s] = 1;
        waits_.push_back(graph.order[s]);
        if (e.order_of[s] >= 0) steps_.push_back(std::uint32_t(e.order_of[s]));
        stack.insert(stack.end(), graph.waits[s].begin(), graph.waits[s].end());
      }
      std::ranges::sort(steps_);
    }
    scene_ = e.blank_scene(0);
  }

  /// The value of each at `t`, in `out`; `left`: as it was up to there, before what starts at `t`.
  void at(std::int64_t t, std::span<double> out, bool left = false) { at(scene_, t, out, left); }
  /// At each of many moments, one after another, on several threads where they are many: each is a value of its moment alone.
  std::vector<double> at(std::span<const std::int64_t> times) const {
    const std::size_t n = of_.size();
    std::vector<double> out(times.size() * n);
    const std::size_t threads = std::clamp<std::size_t>(times.size() / 1000, 1, std::clamp(std::thread::hardware_concurrency(), 1u, 16u));
    const auto run = [&](std::size_t k) {
      EvaluatedScene scene = e_.blank_scene(0);
      for (std::size_t i = times.size() * k / threads; i < times.size() * (k + 1) / threads; ++i) at(scene, times[i], std::span(out).subspan(i * n, n), false);
    };
    std::vector<std::thread> pool;
    for (std::size_t k = 1; k < threads; ++k) pool.emplace_back(run, k);
    run(0);
    for (std::thread& t : pool) t.join();
    return out;
  }

  /// The frames at which a clip starts or ends that any of it follows, sorted.
  std::vector<std::int64_t> turns() const {
    std::set<std::int64_t> out;
    for (const EvalStep& s : waits_)
      if (const std::int32_t t = s.kind == EvalStep::Kind::Property ? e_.clip_graph->track_of(s.node, s.property) : -1; t >= 0)
        for (const auto& c : e_.clip_graph->tracks()[std::size_t(t)].clips) out.insert({c.start, c.end});
    return {out.begin(), out.end()};
  }
  /// Whether all that it follows is there before the layout.
  bool goes_by_no_layout() const {
    return std::ranges::all_of(waits_, [&](const EvalStep& s) {
      if (s.kind == EvalStep::Kind::Property) return true;
      if (s.kind != EvalStep::Kind::Transform) return false;
      const auto& nodes = *e_.pkg->composition()->nodes();
      for (std::int32_t i = std::int32_t(s.node); i >= 0; i = nodes.Get(std::uint32_t(i))->parent()) {
        const schema::Node& n = *nodes.Get(std::uint32_t(i));
        const auto kind = n.kind_type();
        if (n.layout_item() || n.avoid() || !(kind == schema::NodeKind::Group || kind == schema::NodeKind::Surface || kind == schema::NodeKind::Light))
          return false;
      }
      return true;
    });
  }

 private:
  void at(EvaluatedScene& scene, std::int64_t t, std::span<double> out, bool left) const {
    for (const std::uint32_t s : steps_) scene.nodes[e_.order[s].node] = e_.blank;
    std::ranges::fill(scene.has_read, 0);
    scene.in_frame.clear();
    const Activation activation = left ? Activation{t, nullptr, true} : Activation{};
    e_.stand_at(scene, t, activation);  // in every time that some of it is in
    const StepScene view(scene);
    for (const std::uint32_t s : steps_) e_.run_step(view, s, t, activation);
    for (std::size_t k = 0; k < of_.size(); ++k) out[k] = scene.nodes[of_[k]][schema::PropertyId::Value][0];
  }

  const SceneEvaluator::Impl& e_;
  std::vector<std::uint32_t> of_;
  std::vector<EvalStep> waits_;
  std::vector<std::uint32_t> steps_;
  EvaluatedScene scene_;
};

}  // namespace palladion::eval
