#pragma once
#include "oracle.h"
#include "rows.h"

namespace palladion::pq {
// Catch stale pixels after insertion/removal, lost edge-only neighbors,
// repaint with a changed active set, and returning relative to a prior patch.
inline void controls() {
  ThreadPool pool(1);
  StripBuilder builder(pool);
  LocalRows direct(pool);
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
      auto full = override_tiles(builder, *p, base, next.list);
      Rows stats;
      patch = direct.assemble(*p, stats);
      require(patch.same_content(full), "direct packing changed strip bytes");
      require(stats.grid == p->dirty.size(), "built CPU headers outside patch");
      require(stats.strips < size_t(base.tiles_y), "swept rows outside patch");
      rank.emplace(base.tiles.size()/4, p->dirty);
    }
    verify(fresh(builder, next.list), base, patch, rank ? &*rank : nullptr, true, pool, true);
  };
  // A thin ring crossing the viewport. Its bounding box alone exceeds
  // strip capacity. Stale interior and edge-only complexity are both bugs.
  curve::Path ring;
  ring.move_to({-30,10}).line_to({1900,10}).line_to({1900,1020})
      .line_to({-30,1020}).close()
      .move_to({-28,12}).line_to({-28,1018}).line_to({1898,1018})
      .line_to({1898,12});  // implicit close
  Frame c = a;
  c.list.draws.push_back({&ring, {}, {.5f,0,0,.5f}, FillRule::NonZero, 700});
  auto d = c;
  d.list.draws.back().transform = Affine::translate(.25f,3.9999f);
  run(c,d,Route::Local);
  c.list.draws.back().rule = FillRule::EvenOdd;
  d.list.draws.back().rule = FillRule::EvenOdd;
  run(c,d,Route::Local);
  auto thin = decide(c,fresh(builder,c.list),d,16384);
  require(thin && thin->dirty.size() < 1024, "hollow support did not shrink");
  curve::Path solid;
  solid.move_to({1,10}).line_to({1900,10}).line_to({1900,1020})
       .line_to({1,1020});  // would be mistaken for a hollow centre if winding were lost
  d.list.draws.back().path = &solid;
  require(!decide(c, fresh(builder,c.list), d, 16384), "missing filled interior");
  Frame off{{1920,1080,{at(100,120,1)}},{}};
  off.list.draws[0].color = {};
  Frame on = off;
  on.list.draws.push_back(at(0,0,2));
  Change note;
  auto dark = fresh(builder,off.list);
  auto small = decide(off,dark,on,16384,false,&note);
  require(small && std::string(note.reason) == "full_prep", "inactive hides full prep");
  curve::Path panel;
  panel.move_to({0,0}).line_to({1600,0}).line_to({1600,400}).line_to({0,400}).close();
  on.list.draws.back().path = &panel;
  require(!decide(off,dark,on,16384), "inactive bypasses full-prep limit");
  auto b = a;
  b.list.draws.insert(b.list.draws.begin()+12, at(63.9999f, 3.9999f, 501));
  run(a,b,Route::Local);
  run(b,a,Route::Local);
  run(a,a,Route::Same);
  b = a;
  for (unsigned i=0; i<45; ++i) b.list.draws[i].transform.e += .125f;
  run(a,b,Route::Local);
  b = a;
  b.list.draws[4].color[0] = .125f;
  auto without = decide(a,{},b,16384);
  require(!without || (without->route == Route::Local && !without->dirty.empty()),
          "missing paint recipe treated as zero incidence");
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
