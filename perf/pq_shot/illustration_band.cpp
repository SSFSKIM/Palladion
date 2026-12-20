// Private broad-motion receiver. Consume one borrowed 4-pixel row at a
// time, with no inter-frame donor or snapshot of intermediate colours.
#include "motion_fold.h"
#include "motion_band.h"

#include <gtest/gtest.h>
#include <iostream>

namespace palladion::pq::motion {
namespace {
using namespace shutter;

// On a full refresh, order is implicit. A bit selects between one and
// sixteen RGBA/ordinal pairs. Send opening labels just once per frame.
struct Packet {
  static_assert(cols%8==0 && sizeof(Received)==8);
  uint8_t single[cols/8]{};
  Received data[cols*16];
  size_t used=0;

  size_t verify(Word y,const Truth& truth,const Frame& f) const {
    size_t pos=0;
    for (Word x=0;x<cols;++x) {
      const bool one=single[x/8]&(1u<<(x%8));
      check(pos+(one ? 1 : 16)<=used,"short band packet");
      for (Word i=0;i<16;++i) {
        const auto& v=data[pos+(one ? 0 : i)];
        const auto p=index(y*cols+x,i);
        const auto pick=v.owner ? f.front().draws.at(v.owner-1).entity : 0;
        if (v.rgba!=truth.result[p].rgba || v.owner!=truth.owner[p] || pick!=truth.pick[p])
          mismatch("band receiver",p,0);
      }
      pos+=one ? 1 : 16;
    }
    check(pos==used,"trailing band payload");
    return sizeof(single)+used*sizeof(Received);
  }
};

struct Cost : Work {
  size_t payload=0, equal=0, detaches=0, adds=0;
  size_t adjacent=0, returned=0, saves=0, reads=0, map_bytes=0;
  void report(int frame,const char* name,size_t labels) const {
    std::cout<<"flight frame="<<frame<<" arm="<<name<<" sites="<<sites
             <<" applications="<<applications<<" folds="<<folds<<" adds="<<adds
             <<" uniform_poses="<<one_pose<<" uniform_cells="<<one_cell
             <<" adjacent="<<adjacent<<" returned="<<returned
             <<" raw_save_B="<<saves*sizeof(Raw)<<" raw_read_B="<<reads*sizeof(Raw)
             <<" detach_IO_B="<<2*15*detaches*(sizeof(Run)+sizeof(Word))
             <<" map_B="<<map_bytes<<" streams="<<streams<<" scans="<<scans
             <<" hits="<<hits<<" coverage="<<coverage<<" proof_words="<<proof_words
             <<" proof_tests="<<proof_tests<<" proof_builds="<<proof_builds
             <<" source_B="<<source_bytes()+map_bytes<<" reset_B="<<resets
             <<" scratch_B="<<scratch_bytes<<" packet_max_B="<<sizeof(Packet)
             <<" receiver_B="<<pixels*sizeof(Received)<<" labels_B="<<labels
             <<" payload_B="<<payload+labels<<" post_equal_B="
             <<labels+cells/8+(pixels-15*equal)*sizeof(Received)
             <<" executed_overflows="<<overflows<<std::endl;
  }
};

template<bool Spatial>
void consume(const Band& band,const Frame& f,const Truth& truth,const Background& bg,Cost& w) {
  // No cached pointer crosses even one roll callback.
  Batch<1,Spatial> batch;
  Run runs[16];
  Word owners[16];
  Packet packet;
  std::vector<Received> unused;
  Observer oracle{truth,unused,false};
  w.scratch_bytes=sizeof(batch)+sizeof(runs)+sizeof(owners)+sizeof(Paint)+4*sizeof(int)+2*sizeof(Word);
  for (Word x=0;x<cols;++x) {
    const Word id=band.y*cols+x, left=4*(x%16);
    bool uniform=Spatial;
    for (Word k=0;k<steps;++k) {
      const auto stream=band.streams[k];
      batch.count=0;
      batch.add(stream,1,x,w);
      auto& cursor=batch.cursors[0];
      const auto flags=stream.source->tiles.at(4*(x/16)+3);
      const bool simple=!(flags&(1u<<(x%16)));
      oracle.classification(id,k,!simple,false,255);
      batch.simple[0]=simple;
      bool single=false;
      if constexpr (Spatial) single=batch.proof.constant(cursor,x,w);
      if (!single && uniform) {
        // All earlier poses were uniform. Copy their complete ordered
        // run state only when the first detailed pose is encountered.
        if (k) {
          std::fill(runs+1,runs+16,runs[0]);
          std::fill(owners+1,owners+16,owners[0]);
          ++w.detaches;
        }
        uniform=false;
      }
      const Word lanes=single ? 1 : 16;
      w.one_pose+=single;
      w.sites+=lanes;
      w.resets+=lanes*(sizeof(Pixel::fm)+sizeof(Pixel::fc)+sizeof(Pixel::sc));
      for (Word i=0;i<lanes;++i) {
        auto& state=batch.states[0][i];
        state.reset(simple ? 1 : kFragments);
        state.overflows=0;
      }
      while (cursor.ordinal!=UINT32_MAX) {
        batch.apply(cursor,left,single ? 1 : 0,w);
        cursor.advance(left,w);
      }
      const Raw first=single ? batch.pack(0,0,w) : Raw{};
      for (Word i=0;i<(uniform ? 1u : 16u);++i) {
        const auto raw=single ? first : batch.pack(0,i,w);
        if (!k) owners[i]=batch.states[0][single ? 0 : i].entity;
        runs[i].add(k,raw,bg);
        ++w.adds;
      }
      for (Word i=0;i<16;++i) oracle.step(index(id,i),k,runs[uniform ? 0 : i].raw);
    }
    if (uniform) packet.single[x/8]|=1u<<(x%8);
    w.one_cell+=uniform;
    for (Word i=0;i<(uniform ? 1u : 16u);++i) {
      const auto sample=runs[i].finish(index(id,i),bg);
      ++w.folds;
      packet.data[packet.used++]={sample.rgba,owners[i]};
      oracle.pixel(index(id,i),owners[i],sample);
      if (uniform) for (Word j=1;j<16;++j) oracle.pixel(index(id,j),owners[i],sample);
    }
  }
  check(oracle.checked==cols*16*steps && oracle.written==cols*16,"incomplete band");
  w.equal+=oracle.equal_cells;
  w.payload+=packet.verify(band.y,truth,f);
}
} // namespace

void verify_band(const Frame& f,render::tier0::ThreadPool& pool,const shutter::Background& bg,int position) {
  using namespace shutter;
  Truth truth;
  Result stock;
  truth.build(f,pool,stock,bg,steps);
  Cost spatial,temporal,joint;
  Word next=0;
  const auto producer=roll(f,pool,[&](const Band& band) {
    check(band.y==next && next<rows && band.first.size()==cols,"unexpected band");
    for (const auto& s:band.streams)
      check(s.source && s.source->tiles.size()==4*(width/64),"not a local header");
    consume<true>(band,f,truth,bg,spatial);
    consume<false>(band,f,truth,bg,temporal);
    consume<true>(band,f,truth,bg,joint);
    ++next;
  });
  ASSERT_TRUE(producer.accepted);
  ASSERT_EQ(next,rows);
  const size_t labels=f[0].draws.size()*sizeof(Word);
  std::cout<<"flight frame="<<position<<" fresh_sites="<<steps*pixels
           <<" fresh_B="<<stock.fresh_bytes<<" fresh_peak_B="<<stock.fresh_peak
           <<" dense_payload_B="<<pixels*sizeof(Received)+labels
           <<" fresh_segments="<<stock.fresh_segments<<" oracle_B="<<stock.oracle_bytes
           <<" joint_roll_B="<<producer.peak_bytes+joint.scratch_bytes+sizeof(Packet)
           <<" "<<producer<<std::endl;
  spatial.report(position,"spatial",labels);
  temporal.report(position,"temporal",labels);
  joint.report(position,"joint",labels);
  // Only the all-pose control reproduces diagnostics of occluded
  // prefixes; temporal equivalence protects results, not those counters.
  EXPECT_EQ(spatial.overflows,stock.fresh_overflows);
  for (const auto* w:{&spatial,&temporal,&joint}) {
    EXPECT_EQ(w->equal,spatial.equal);
    EXPECT_LE(w->one_cell,w->equal);
    EXPECT_EQ(w->folds+15*w->one_cell,pixels);
    EXPECT_EQ(w->sites+15*w->one_pose+16*(w->adjacent+w->returned),steps*pixels);
    EXPECT_EQ(w->payload,cells/8+sizeof(Received)*w->folds);
  }
  EXPECT_LT(joint.sites,spatial.sites);
  EXPECT_LT(joint.sites,temporal.sites);
  EXPECT_GT(joint.adjacent+joint.returned,0u);
  EXPECT_EQ(joint.streams,producer.representatives);
  EXPECT_EQ(temporal.streams,producer.representatives);
}
} // namespace palladion::pq::motion
