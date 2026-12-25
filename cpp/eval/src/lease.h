// The scenes an evaluator keeps for what runs a part of one (SceneEvaluator::Impl::scratch): what a clip takes once
// (captures.cpp) and what a domain sees of the scene (own_time.h).
#pragma once
#include <algorithm>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "scene_impl.h"

namespace palladion::eval {

/// A scratch scene for a computation's steps (SceneEvaluator::Impl::scratch): taken
/// from the free list, or made; on release, every node its steps touched is blank
/// again and no read is taken.
class Lease {
 public:
  /// At instant `t` of `domain`'s own time, in `activation`'s state (Impl::stand_at).
  Lease(const SceneEvaluator::Impl& e, std::int64_t t, const Activation& activation, std::uint32_t domain)
      : e_(e), scene_(take(e, t, activation, domain)) {}
  ~Lease() { give(e_, std::move(scene_), touched_); }

  /// A blank scene there, a free one when there is one.
  static std::unique_ptr<EvaluatedScene> take(const SceneEvaluator::Impl& e, std::int64_t t, const Activation& activation,
                                              std::uint32_t domain) {
    std::unique_ptr<EvaluatedScene> out;
    {
      std::lock_guard lock(e.scratch.mutex);
      if (!e.scratch.free.empty()) {
        out = std::move(e.scratch.free.back());
        e.scratch.free.pop_back();
      }
    }
    if (!out) out = std::make_unique<EvaluatedScene>(e.blank_scene(t));
    e.stand_at(*out, t, activation, domain);
    return out;
  }
  /// Back to the free list, blank again: the nodes in `touched` reset.
  static void give(const SceneEvaluator::Impl& e, std::unique_ptr<EvaluatedScene> scene,
                   std::vector<std::uint32_t>& touched) {
    std::sort(touched.begin(), touched.end());
    touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
    for (std::uint32_t i : touched) scene->nodes[i] = e.blank;
    std::fill(scene->reads.begin(), scene->reads.end(), 0.0);
    std::fill(scene->has_read.begin(), scene->has_read.end(), 0);
    scene->in_frame.clear();
    for (DomainState& d : scene->domains) std::fill(d.reads.begin(), d.reads.end(), 0.0);
    scene->views.reset();
    std::lock_guard lock(e.scratch.mutex);
    e.scratch.free.push_back(std::move(scene));
  }
  Lease(const Lease&) = delete;
  Lease& operator=(const Lease&) = delete;

  EvaluatedScene& scene() { return *scene_; }
  void touch(std::uint32_t node) { touched_.push_back(node); }

 private:
  const SceneEvaluator::Impl& e_;
  std::unique_ptr<EvaluatedScene> scene_;
  std::vector<std::uint32_t> touched_;
};

}  // namespace palladion::eval
