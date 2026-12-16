#pragma once
#include "precheck.h"
#include "support.h"

namespace palladion::pq {
inline void support_check() {
  using namespace tier0_test;
  SnapshotScene scene(16,9);
  auto& step = scene.step();
  auto item = [](float x,unsigned id) {
    return inline_draw(tier0_test::Outline().move(x,0).line(x+.25f,0)
                       .line(x+.25f,.25f).line(x,.25f).close(), {1,0,0,1},1,id);
  };
  step.draws.push_back(item(-6,1));
  step.draws.push_back(item(-6,2));
  step.draws.push_back(item(5,3));
  auto get = [&](const schema::Hash256& h) { return scene.resource(h); };
  Expanded old;
  old.make(scene.pack(),get,1080,nullptr);
  auto key = ir::frame_key(old.snapshot());
  SupportBook book(1920,1080,3,132), tiny(1920,1080,3,131);
  Charges c;
  require(book.add(0,old.snapshot(),key,old.frame.list,c), "seed bound unavailable");
  require(!book.add(0,old.snapshot(),key,old.frame.list,c), "mutable original");
  require(book.hold(1,key,c) && book.bytes() == 132 && book.used() == 132, "hold reused bytes");
  require(!book.add(2,old.snapshot(),key,old.frame.list,c), "exceeded budget");
  require(!tiny.add(0,old.snapshot(),key,old.frame.list,c), "undersized arena accepted");
  ThreadPool pool(1);
  StripBuilder builder(pool);
  const auto base = fresh(builder,old.frame.list);
  auto check = [&](bool admitted) {
    Expanded now;
    now.make(scene.pack(),get,1080,nullptr);
    auto next = ir::frame_key(now.snapshot());
    auto test = [&](unsigned pos, const ir::Hash* src, const ir::Hash& dst, unsigned extent, bool pick) {
      return book.patch(pos,old.snapshot(),now.snapshot(),get,src,dst,extent,c,pick);
    };
    require(!test(0,nullptr,next,16384,false), "no checked source");
    require(!test(0,&next,next,16384,false), "wrong checked source");
    require(!test(0,&key,key,16384,false), "wrong revision key");
    require(!test(0,&key,next,16384,true), "pick request");
    require(!test(2,&key,next,16384,false), "unstored original");
    require(!test(0,&key,next,1,false), "override extent");
    auto p = test(1,&key,next,16384,false);
    require(bool(p) == admitted, "unexpected support admission");
    if (!p) return;
    require(!p->dirty.empty(), "no override");
    Rank rank(base.tiles.size()/4,p->dirty);
    auto strip = compact(fresh(builder,p->selected),p->dirty);
    verify(fresh(builder,now.frame.list),base,strip,&rank,true,pool,true);
  };
  step.draws[1] = item(-1.00001f,2);
  check(true);  // subpixel change, reveal earlier draw
  step.draws.erase(step.draws.begin()+1);
  check(true);
  step.draws.insert(step.draws.begin()+1,item(-5.95f,9));
  std::swap(step.draws[0],step.draws[1]);
  check(true);
  step.draws[2] = item(-5.9f,3);
  check(false);  // all slots changed
  step.draws[0] = item(-6,1);
  check(false);  // retained active slot touched by damage: all selected
  step.draws[2] = item(5,3);
  scene.f.view->background = std::make_unique<schema::Vec3f>(1,0,0);
  check(false);
}
}  // namespace palladion::pq
