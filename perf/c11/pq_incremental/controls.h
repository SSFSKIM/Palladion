#pragma once
#include "oracle.h"

namespace palladion::pq {
// Catch stale pixels after insertion/removal, lost edge-only neighbors,
// repaint with a changed active set, and returning relative to a prior patch.
inline void controls() {
  ThreadPool pool(1);
  StripBuilder builder(pool);
  curve::Path box;
  box.move_to({0,0}).line_to({17,0}).line_to({17,10}).line_to({0,10}).close();
  auto at = [&](float x, float y, unsigned id) {
    return Draw{&box, Affine::translate(x,y), {.25f,.2f,.1f,.5f}, FillRule::NonZero, id};
  };
  Frame a{{1920,1080,{}}, {}};
  for (unsigned i=0; i<100; ++i) a.list.draws.push_back(at(64*(i%25), 24*(i/25), i+1));
  auto run = [&](const Frame& old, const Frame& next, Route expected) {
    auto base = fresh(builder, old.list);
    auto p = decide(old, base, next, 16384);
    require(p && p->route == expected, "unexpected control admission");
    require(!decide(old, base, next, 16384, true), "pick admitted");
    StripBuffer patch;
    std::optional<Rank> rank;
    if (!p->dirty.empty()) {
      patch = override_tiles(builder, *p, base, next.list);
      rank.emplace(base.tiles.size()/4, p->dirty);
    }
    verify(fresh(builder, next.list), base, patch, rank ? &*rank : nullptr, true, pool, true);
  };
  auto b = a;
  b.list.draws.insert(b.list.draws.begin()+12, at(63.9999f, 3.9999f, 501));
  run(a,b,Route::Local);
  run(b,a,Route::Local);
  run(a,a,Route::Same);
  b = a;
  for (unsigned i=0; i<45; ++i) b.list.draws[i].transform.e += .125f;
  run(a,b,Route::Local);
  b = a;
  b.list.draws[4].color = {};
  run(a,b,Route::Local);
  b = a;
  std::swap(b.list.draws[0], b.list.draws[5]);
  run(a,b,Route::Local);
  for (auto& d : b.list.draws) d.transform.e += .375f;
  require(!decide(a, fresh(builder, a.list), b, 16384), "all-moving control");
}
}  // namespace palladion::pq
