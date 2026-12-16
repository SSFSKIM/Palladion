// Test the list itself, not just the pixels it happens to cover.
#pragma once
#include "../../../cpp/render/tier0/tests/snapshot_scene.h"
#include "prefilter.h"

namespace palladion::pq {
inline void compare_expansion(const DisplayList& a, const DisplayList& b) {
  require(a.width == b.width && a.height == b.height && a.draws.size() == b.draws.size(), "list shape");
  for (size_t i=0; i<a.draws.size(); ++i) {
    auto& x = a.draws[i];
    auto& y = b.draws[i];
    if (x.rule != y.rule || x.entity != y.entity || !same_path(x.path,y.path) ||
        std::memcmp(&x.transform,&y.transform,sizeof(Affine)) ||
        std::memcmp(x.color.data(),y.color.data(),4*sizeof(float)))
      throw std::runtime_error("expanded draw mismatch " + std::to_string(i));
  }
}

inline void precheck() {
  using namespace tier0_test;
  SnapshotScene scene(16,9);
  auto& step = scene.step();
  populate(scene,step,0);
  auto get = [&](const schema::Hash256& h) { return scene.resource(h); };
  auto control = [&]() {
    auto old = std::make_unique<Expanded>();
    old->make(scene.pack(),get,1080,nullptr);
    step.draws[0]->opacity = .125f;
    step.draws[1]->transform = affine2f(1,0,0,1,2.25f,-1);
    step.draws[1]->entity = 392;
    step.draws[2]->stroke->width = .625f;
    step.draws[3]->fill_rule = schema::FillRule::EvenOdd;
    auto current = std::make_unique<Expanded>();
    current->make(scene.pack(),get,1080,old.get());
    Expanded fresh;
    fresh.make(scene.pack(),get,1080,nullptr);
    compare_expansion(current->frame.list,fresh.frame.list);
    require(current->reused == 3 && current->frame.list.draws[1].path == old->frame.list.draws[1].path,
            "unchanged local path not reused");
    current->detach();
    for (auto& list : current->lists.steps)
      require(!list.draws.capacity(),"retained subset draws outside charge");
    old.reset();
    compare_expansion(current->frame.list,fresh.frame.list);
    return current;
  };
  auto old = control();
  step.draws[2]->scene_map = affine2f(1,0,0,1,4,4);
  Expanded next;
  next.make(scene.pack(),get,1080,old.get());
  require(next.reused == 3, "ignored stroke scene map");
  next.detach();
  step.draws[0]->geometry.AsInlinePath()->points.at(1) = schema::Vec2f(5,3);
  Expanded changed;
  changed.make(scene.pack(),get,1080,&next);
  Expanded stock;
  stock.make(scene.pack(),get,1080,nullptr);
  compare_expansion(changed.frame.list,stock.frame.list);
  require(changed.reused == 3, "ignored inline point change");
  changed.detach();
  step.draws[2]->transform = affine2f(1,0,0,1,.01f,.02f);
  Expanded moved;
  moved.make(scene.pack(),get,1080,&changed);
  require(moved.reused == 3, "stroke placement does not commute with expansion");
  moved.detach();
  step.draws[2]->stroke->join = schema::LineJoin::Bevel;
  step.draws[2]->stroke->cap = schema::LineCap::Square;
  Expanded ends;
  ends.make(scene.pack(),get,1080,&moved);
  require(ends.reused == 3, "stroke style dependency");
  Expanded check;
  check.make(scene.pack(),get,1080,nullptr);
  compare_expansion(ends.frame.list,check.frame.list);
}
} // namespace palladion::pq
