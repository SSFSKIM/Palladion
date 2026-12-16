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
  SupportBook blocks(1920,1080,1,212,1);
  require(blocks.add(0,old.snapshot(),key,old.frame.list,c),"block seed");
  // 120 directory bytes, 3 records at 80 bytes + 32 per group fit
  // with two groups apiece. A hold frees the last entry to use three.
  SupportBook variable(1920,1080,3,552,16,true);
  Charges a0,a1;
  require(variable.add(0,old.snapshot(),key,old.frame.list,a0) && a0.groups==2,
          "did not fit two groups");
  require(variable.hold(1,key,c) && variable.add(2,old.snapshot(),key,old.frame.list,a1) &&
          a1.groups==3 && variable.used()==440, "held bytes not reclaimed");
  SupportBook quartet(1920,1080,1,4096,16,true,4);
  Charges q0;
  require(quartet.add(0,old.snapshot(),key,old.frame.list,q0) && q0.groups==1 &&
          quartet.stride(0)==4, "split a required group of four");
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
    auto q = blocks.witness(0,now.snapshot(),get,&key,next,16384,c);
    require(bool(q) == admitted, "unavailable or stale block admission");
    auto tail = variable.witness(2,now.snapshot(),get,&key,next,16384,c);
    require(bool(tail) == admitted && (!tail || tail->dirty == q->dirty),
            "lost recorded witness stride");
    if (!p) return;
    require(!p->dirty.empty(), "no override");
    Rank other(base.tiles.size()/4,q->dirty);
    auto qstrip = compact(fresh(builder,q->selected),q->dirty);
    verify(fresh(builder,now.frame.list),base,qstrip,&other,true,pool,true);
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
  Expanded packed;
  packed.make(scene.pack(),get,1080,nullptr);
  Charges extra;
  auto all = book.patch(0,old.snapshot(),packed.snapshot(),get,&key,
                        ir::frame_key(packed.snapshot()),16384,extra,false,true);
  require(all && extra.full_prep == 1, "full selection small output not separated");
  auto tile = compact(fresh(builder,all->selected),all->dirty);
  Rank directory(8100,all->dirty);
  verify(fresh(builder,packed.frame.list),base,tile,&directory,true,pool,true);
  step.draws[2] = item(5,3);
  scene.f.view->background = std::make_unique<schema::Vec3f>(1,0,0);
  check(false);
  // Equal counts can conceal simultaneous insertion and deletion. The
  // unchanged, full-size draw in between must survive in paint order.
  scene.f.view->background = std::make_unique<schema::Vec3f>(.25f,.25f,.25f);
  step.draws.clear();
  step.draws.push_back(item(-5,1));
  step.draws.push_back(inline_draw(tier0_test::Outline().move(-8,-4).line(8,-4)
      .line(8,4).line(-8,4).close(), {0,0,1,.5f},1,7));
  step.draws.push_back(item(2,8));
  step.draws.push_back(item(4,9));
  step.draws.push_back(item(-2,11));
  Expanded before;
  before.make(scene.pack(),get,1080,nullptr);
  auto before_key = ir::frame_key(before.snapshot());
  SupportBook align(1920,1080,1,60);
  require(align.add(0,before.snapshot(),before_key,before.frame.list,c), "align seed");
  // An old thin rectangular frame covers the window only in bounding
  // box terms. It exceeds one packed strip but its edges fit easily.
  SnapshotScene outline_scene(16,9);
  auto& page = outline_scene.step();
  page.draws.push_back(item(0,2));
  auto window = inline_draw(tier0_test::Outline().move(-7,-3.9f).line(7,-3.9f)
      .line(7,3.9f).line(-7,3.9f).close()
      .move(-6.9f,-3.8f).line(-6.9f,3.8f).line(6.9f,3.8f).line(6.9f,-3.8f),
      {1,0,0,1},1,42);
  page.draws.push_back(std::move(window));
  Expanded one,two;
  one.make(outline_scene.pack(),get,1080,nullptr);
  page.draws.back()->transform = affine2f(1,0,0,1,.0125f,-.008f);
  two.make(outline_scene.pack(),get,1080,nullptr);
  auto first = ir::frame_key(one.snapshot()), second = ir::frame_key(two.snapshot());
  SupportBook outlines(1920,1080,1,48);
  require(outlines.add(0,one.snapshot(),first,one.frame.list,c),"large outline seed");
  PathResource source = get;
  require(!outlines.patch(0,one.snapshot(),two.snapshot(),get,&first,second,16384,c),
          "baseline shouldn't fit");
  auto rim = outlines.patch(0,one.snapshot(),two.snapshot(),get,&first,second,16384,c,false,false,&source);
  require(rim && !rim->dirty.empty() && c.old_expanded==1,"large outline not recovered");
  Rank map(8100,rim->dirty);
  auto edge = compact(fresh(builder,rim->selected),rim->dirty);
  verify(fresh(builder,two.frame.list),fresh(builder,one.frame.list),edge,&map,true,pool,true);

  step.draws.pop_back();
  step.draws.insert(step.draws.begin(),item(6,23));
  Expanded after;
  after.make(scene.pack(),get,1080,nullptr);
  auto shift = align.patch(0,before.snapshot(),after.snapshot(),get,&before_key,
                           ir::frame_key(after.snapshot()),16384,c);
  require(shift && !shift->dirty.empty(), "lost unchanged interior sequence");
  SupportBook refined(1920,1080,1,4096,16,true,4,true);
  require(refined.add(0,before.snapshot(),before_key,before.frame.list,c),"refined seed");
  auto fixed = refined.witness(0,after.snapshot(),get,&before_key,
                               ir::frame_key(after.snapshot()),16384,c,false,true);
  require(fixed && !fixed->dirty.empty(), "oversize neighbor lost to block mismatch");
  Rank matched(8100,fixed->dirty);
  auto few = compact(fresh(builder,fixed->selected),fixed->dirty);
  verify(fresh(builder,after.frame.list),fresh(builder,before.frame.list),few,&matched,true,pool,true);
  Rank ranks(8100,shift->dirty);
  auto compacted = compact(fresh(builder,shift->selected),shift->dirty);
  verify(fresh(builder,after.frame.list),fresh(builder,before.frame.list),compacted,&ranks,true,pool,true);
}
}  // namespace palladion::pq
