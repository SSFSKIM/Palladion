// One fresh ordinary control per exposure, not a synthetic hit trace.
#include "motion.h"
#include "motion_fold.h"
#include <gtest/gtest.h>

#include <iostream>
#include <stdexcept>

namespace palladion::pq::motion {
namespace {
using render::tier0::Draw;
using render::tier0::ThreadPool;
using Colour=std::array<float,4>;

// Borrow an artboard only until build returns. Slots, not path pointers,
// determine paint order. No plate/tile bits are supplied by the fixture.
struct Art {
  curve::Path box,leaf;
  Frame frame;
  std::vector<uint8_t> moving;
  Art() {
    box.move_to({0,0}).line_to({1,0}).line_to({1,1}).line_to({0,1}).close();
    leaf.move_to({0,.5f}).cubic_to({.1f,-.4f},{.9f,-.1f},{1,.5f})
        .cubic_to({.9f,1.1f},{.1f,1.4f},{0,.5f}).close();
    for (auto& d:frame) { d.width=width; d.height=height; }
  }
  void add(bool mobile,const Draw& draw) {
    moving.push_back(mobile);
    for (auto& d:frame) d.draws.push_back(draw);
  }
  Draw rect(float x,float y,float w,float h,Colour colour,uint32_t id) const {
    return {&box,{w,0,0,h,x,y},colour,render::tier0::FillRule::NonZero,id};
  }
  void paint(unsigned pose,bool held=false,bool relabel=false) {
    add(false,rect(-4,-4,264,152,{.08f,.15f,.25f,1},1));
    for (unsigned i=0;i<96;++i) {
      if (i==46 || i==83) {
        add(true,rect(0,0,26,17,{.75f,.3f,.08f,.875f},900+i));
        for (unsigned k=0;k<steps;++k) {
          auto& d=frame[k].draws.back();
          const float phase=float(pose*8+k);
          d.transform.e=(i==46 ? 15.5f : 187.f)+(i==46 ? .875f : -.625f)*phase;
          d.transform.f=(i==46 ? 23.f : 77.5f)+.125f*phase;
          if (i==83) {
            d.path=&leaf;
            d.transform.b=.25f*k;
            d.transform.c=-.375f*k;
            d.color={.05f,.34f,.18f,.5f};
          }
          if (held || (i==83 && k==3)) d.color={};
        }
      }
      auto art=rect(1.25f+21.f*(i%12),1.375f+17.f*(i/12),17.375f,13.875f,
                    {.125f+.0625f*(i%6),.5f,.375f,.625f},i+2);
      if (i%3) art.path=&leaf;
      add(false,art);
    }
    // Independent foreground static occluder, label zero is a real hit.
    add(false,rect(99.25f,10,12,96,{.25f,.125f,.25f,.5f},relabel ? 0 : 999));
  }
  void hidden(bool sliver) {
    // Same coordinates as hidden.cpp. The moving edge lies *behind*
    // opaque paint but changes classification at a foreground edge.
    add(true,rect(sliver ? 102.5f : 102.f,41,sliver ? 1.f/16384 : 13.f,68,
                  {.5f,.125f,0,.625f},23));
    for (unsigned k:{0u,3u,4u,7u}) frame[k].draws.front().color={};
    add(false,rect(-4,-4,264,152,{.125f,.25f,.25f,1},700));
    add(false,rect(100.f+11.f/32,7,19,124,{.875f,.625f,.75f,1},701));
  }
};

struct MotionTrial {
  ThreadPool pool{1};
  Producer producer;
  explicit MotionTrial(Producer::Repair mode=Producer::Repair::ResidentRows):producer(pool,mode) {}
  Witness check;
  auto visit(const char* name,const Art& a,Route route) {
    const bool accepted=producer.build(a.frame,a.moving);
    const auto& w=producer.cost();
    EXPECT_EQ(w.route,route)<<name;
    EXPECT_EQ(accepted,route==Route::Accepted)<<name;
    Exposure e{};
    if (accepted) e=producer.exposure();
    else EXPECT_THROW((void)producer.exposure(),std::logic_error);
    auto c=check.compare(a.frame,accepted ? &e : nullptr,pool);
    std::cout<<"motion "<<name<<' '<<w<<' '<<c<<'\n';
    if (accepted) {
      EXPECT_EQ(c.emitted,w.cold ? size_t(cols*rows) : w.dirty);
      EXPECT_EQ(c.restored,w.restore);
      EXPECT_EQ(c.reclassified,w.flips);
    }
    return c;
  }
};

TEST(Motion,SparseColdHotSeekAndRestore) {
  MotionTrial r;
  for (unsigned pose:{0u,1u,13u,0u}) {
    SCOPED_TRACE(pose);
    Art a;
    a.paint(pose);
    const auto c=r.visit("local",a,Route::Accepted);
    const auto& w=r.producer.cost();
    EXPECT_LT(w.segments,c.fresh_segments);
    EXPECT_LT(w.commands+w.coverage+w.headers,c.fresh_words);
    EXPECT_LT(w.new_cells,cols*rows/4);
    if (!w.cold) {
      EXPECT_EQ(w.stationary,0u);
      EXPECT_GT(w.restore,0u);
      EXPECT_LT(c.sites,size_t(width)*height*steps/4);
    }
  }
  Art gone;
  gone.paint(0,true);
  const auto restore=r.visit("leave",gone,Route::Accepted);
  EXPECT_GT(restore.restored,0u);
  EXPECT_EQ(restore.restored,restore.emitted);
  Art label;
  label.paint(0,true,true);
  EXPECT_EQ(r.visit("label",label,Route::Accepted).emitted,0u);
  EXPECT_EQ(r.producer.cost().edge_visits,0u);
  EXPECT_EQ(r.producer.cost().span_headers,0u);
}

// A class change does not always require a static alternate. Two
// moving edges meet over an interior with no stationary edge.
TEST(Motion,MobileOnlyClass) {
  MotionTrial r;
  Art a;
  a.add(false,a.rect(-4,-4,264,152,{.125f,.25f,.25f,1},42));
  a.add(true,a.rect(9.25f,8.5f,7,9,{.5f,.125f,0,.5f},7));
  a.add(true,a.rect(11.25f,9.5f,9,10,{0,.5f,.25f,.75f},0));
  for (unsigned k=0;k<steps;++k) {
    a.frame[k].draws[1].transform.e+=.0625f*k;
    if (k%2) a.frame[k].draws[2].color={};
  }
  const auto c=r.visit("two",a,Route::Accepted);
  EXPECT_GT(c.reclassified,0u);
  const auto e=r.producer.exposure();
  for (unsigned k=0;k<steps;++k) EXPECT_EQ(e.cell(k,3*cols+2).complex,k%2==0);
  const auto& w=r.producer.cost();
  EXPECT_EQ(w.switched,0u);
  EXPECT_EQ(w.repairs,0u);
  EXPECT_LT(w.edge_visits,steps*cols*rows/4);
  EXPECT_LT(w.span_headers,steps*width/64*rows/4);
}

TEST(Motion,ClassBeforeCulling) {
  MotionTrial r;
  for (bool thin:{false,true,false}) {
    Art a;
    a.hidden(thin);
    const auto c=r.visit(thin ? "silent" : "covered",a,Route::Accepted);
    const auto& w=r.producer.cost();
    EXPECT_GT(w.switched,0u);
    EXPECT_GT(c.class_delta,0u);
    if (thin) {
      EXPECT_GT(w.silent,0u);
      EXPECT_EQ(w.repairs,0u); // same rows as the first visit
    }
    constexpr unsigned id=16*cols+25;
    const auto e=r.producer.exposure();
    EXPECT_FALSE(e.cell(0,id).complex);
    EXPECT_TRUE(e.cell(1,id).reclassified);
    EXPECT_TRUE(e.current[id]&2u);
  }
}

TEST(Motion,PanAndBroadRefuseAndInvalidate) {
  MotionTrial r;
  Art base;
  base.paint(0);
  r.visit("seed",base,Route::Accepted);
  Art pan;
  pan.paint(2);
  for (unsigned k=0;k<steps;++k)
    for (auto& d:pan.frame[k].draws) d.transform.e+=.25f*k;
  r.visit("pan",pan,Route::Mismatch);
  EXPECT_EQ(r.producer.cost().segments,0u);
  r.visit("return",base,Route::Accepted);
  EXPECT_TRUE(r.producer.cost().cold);
  Art wide;
  wide.paint(0);
  for (auto& d:wide.frame)
    d.draws[47]=wide.rect(-8,-8,272,160,{.125f,.25f,.5f,.5f},55);
  r.visit("broad",wide,Route::Broad);
  EXPECT_EQ(r.producer.cost().new_cells,cols*rows);
  EXPECT_GT(r.producer.cost().segments,0u);
  // Mutating a path in place must not key-hit on its address, even if
  // every step within the new exposure agrees.
  r.visit("again",base,Route::Accepted);
  base.leaf.move_to({0,0}).line_to({1,1});
  r.visit("mutation",base,Route::Mismatch);
}

TEST(Motion,NoIdleRepairDonor) {
  MotionTrial r(Producer::Repair::OnDemand);
  for (unsigned pose:{0u,1u,13u,0u,99u}) {
    Art a;
    a.paint(pose,pose==99);
    const auto c=r.visit("demand",a,Route::Accepted);
    const auto& w=r.producer.cost();
    EXPECT_EQ(w.buckets,0u);
    EXPECT_EQ(w.standby,0u);
    EXPECT_LT(w.segments,c.fresh_segments);
    if (pose==99) {
      EXPECT_EQ(w.repairs,0u);
      EXPECT_EQ(w.mask_bytes,0u);
    } else {
      EXPECT_GT(w.switched,0u);
      EXPECT_GT(w.selected,0u);
      EXPECT_LT(w.selected,a.moving.size()/2);
    }
  }
  MotionTrial hidden(Producer::Repair::OnDemand);
  for (bool thin:{false,true}) {
    Art a;
    a.hidden(thin);
    const auto c=hidden.visit("demand-hidden",a,Route::Accepted);
    EXPECT_GT(c.class_delta,0u);
    EXPECT_EQ(hidden.producer.cost().standby,0u);
  }
}
} // namespace
} // namespace palladion::pq::motion
