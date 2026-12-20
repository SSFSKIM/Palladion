// Private broad-motion receiver. Consume one borrowed 4-pixel row at a
// time, with no inter-frame donor or snapshot of intermediate colours.
#include "motion_fold.h"
#include "motion_band.h"
#include "motion_gate.h"
#include "illustration_view.h"
#include "motion_damage.h"
#include <cpp/render/tier0/tests/snapshot_scene.h>

#include <gtest/gtest.h>
#include <iostream>
#include <limits>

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

  size_t verify(Word y,const Truth& truth,const Frame& f,std::span<const Word> labels) const {
    size_t pos=0;
    for (Word x=0;x<cols;++x) {
      const bool one=single[x/8]&(1u<<(x%8));
      check(pos+(one ? 1 : 16)<=used,"short band packet");
      for (Word i=0;i<16;++i) {
        const auto& v=data[pos+(one ? 0 : i)];
        const auto p=index(y*cols+x,i);
        check(labels.empty() || v.owner<=labels.size(),"short transmitted label map");
        const auto pick=!v.owner ? 0 :
            labels.empty() ? f.front().draws.at(v.owner-1).entity : labels[v.owner-1];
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
  size_t simple_sites=0, fixed_sites=0, pack_slots=0;
  size_t mask_tests=0, promotions=0;
  void begin(Pixel& s,bool simple) {
    // Preserve the arithmetic class. A single fixed fragment is
    // NOT the float simple path, even when the colours look equal.
    s.kf=1;
    s.entity=0;
    for (auto& t:s.t) t=1;
    if (simple) {
      std::memset(s.sc,0,sizeof s.sc);
      resets+=sizeof s.sc;
    } else {
      s.fm[0][0]=s.fm[0][1]=~0u;
      std::memset(s.fc[0],0,sizeof s.fc[0]);
      resets+=sizeof s.fc[0]+sizeof s.fm[0];
    }
  }
  void before_mask(Pixel& s,const Word* m) {
    ++mask_tests;
    if (!(m[0]|m[1]) || (m[0]&m[1])==~0u) return;
    // Before this first partial mask, fragment zero owns every
    // sample. Empty slots' previous colours cannot influence slot
    // choice; initialize them before any six-slot load, even a
    // multiply by zero at pack. Never coalesce by colour later.
    for (int f=1;f<kFragments;++f) {
      std::memset(s.fm[f],0,sizeof s.fm[f]);
      std::memset(s.fc[f],0,sizeof s.fc[f]);
    }
    s.kf=kFragments;
    resets+=(kFragments-1)*(sizeof s.fc[0]+sizeof s.fm[0]);
    ++promotions;
  }
  size_t payload=0, equal=0, detaches=0, adds=0;
  size_t adjacent=0, returned=0, saves=0, reads=0, map_bytes=0;
  size_t indexed=0, directories=0, flags=0, incidences=0, clears=0, fallback=0;
  size_t input_bytes() const {
    // Work charges one header per stream. An indexed stream borrows
    // the cached header; a long unresolved cell rereads its own.
    return source_bytes()+map_bytes+sizeof(Stream)*streams+sizeof(Word)*flags
           +16*directories-16*indexed;
  }
  size_t index_bytes() const { return 8*(clears+2*incidences+indexed); }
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
             <<" source_B="<<input_bytes()<<" reset_B="<<resets
             <<" simple_sites="<<simple_sites<<" fixed_sites="<<fixed_sites
             <<" pack_slots="<<pack_slots<<" mask_tests="<<mask_tests<<" promotions="<<promotions
             <<" index_headers="<<directories<<" flags_B="<<sizeof(Word)*flags
             <<" incidence_B="<<index_bytes()<<" index_clear_B="<<8*clears
             <<" long_fallback="<<fallback
             <<" scratch_B="<<scratch_bytes<<" packet_max_B="<<sizeof(Packet)
             <<" receiver_B="<<pixels*sizeof(Received)<<" labels_B="<<labels
             <<" payload_B="<<payload+labels<<" post_equal_B="
             <<labels+cells/8+(pixels-15*equal)*sizeof(Received)
             <<" executed_overflows="<<overflows<<std::endl;
  }
};

// Walk a wide header backwards once. The chronological incidence
// bits keep all commands through the last opaque reset of each cell.
// The class was selected before occlusion and must not change.
struct Directory {
  Word tile=UINT32_MAX, base, data, complex, varied, missing;
  uint64_t commands[16];
  void build(const StripBuffer& b,Word t,Cost& w,Word live=65535) {
    if (tile==t) return;
    tile=t;
    ++w.directories;
    const auto* h=b.tiles.data()+4*t;
    data=h[2];
    complex=h[3];
    const Word end=h[0]+h[1];
    base=end-std::min(64u,h[1]);
    varied=0;
    // Cells served by the preceding step neither need incidences
    // nor keep this scan alive behind the last wanted opaque fill.
    if (live==65535) std::fill_n(commands,16,0);
    else for (Word mask=live;mask;mask&=mask-1) commands[std::countr_zero(mask)]=0;
    w.clears+=std::popcount(live);
    for (Word ci=end;ci>base && live;) {
      const Word word=b.commands.at(2*--ci);
      ++w.proof_words;
      const Word lo=(word>>4)&63, hi=(word>>10)&63;
      const Word active=live&(65535u<<(lo/4))&(65535u>>(15-hi/4));
      if (!active) continue;
      for (Word mask=active;mask;mask&=mask-1) {
        commands[std::countr_zero(mask)]|=uint64_t{1}<<(ci-base);
        ++w.incidences;
      }
      if ((word&15)!=kOpFill) {
        varied|=active;
        continue;
      }
      const Word edges=(lo%4 ? 1u<<(lo/4) : 0) | (hi%4!=3 ? 1u<<(hi/4) : 0);
      varied|=active&edges;
      ++w.flags;
      if (b.paints.at(word>>16).flags&kPaintOpaque) live&=~(active&~edges);
    }
    // An unexamined prefix is safe only behind a proved full reset.
    // Unresolved cells in long headers use ordinary spatial replay.
    missing=base==h[0] ? 0 : live;
  }
};

// Adjacent duplicates extend the open run at zero replay cost. Only
// representatives that recur after an interruption need a saved value.
// At most four in eight steps can occur twice, regardless of order.
struct History {
  Roles first;
  Word keep,constant;
  Raw data[steps/2][16];

  void begin(const Roles& map,Cost& w) {
    first=map;
    w.map_bytes+=sizeof(first);
    keep=constant=0;
    for (Word k=0;k<steps;++k) {
      const Word rep=first[k];
      check(rep<=k && first[rep]==rep,"invalid band representative");
      if (rep!=k && rep!=first[k-1]) keep|=1u<<rep;
    }
    check(std::popcount(keep)<=int(steps/2),"repeat budget");
  }

  Raw* slot(Word k) {
    check(keep&(1u<<k),"unsaved return");
    return data[std::popcount(keep&((1u<<k)-1))];
  }
};

enum class Replay { Spatial, Temporal, Joint, Adjacent, IndexedSpatial, IndexedAdjacent, Wide };

template<Replay arm,bool Late=false,class Feed=std::nullptr_t>
void consume(const Band& band,const Frame& f,const Truth& truth,const Background& bg,Cost& w,
             std::span<const Word> labels={},Feed feed=nullptr) {
  constexpr bool Spatial=arm!=Replay::Temporal;
  constexpr bool Wide=arm==Replay::Wide;
  constexpr bool Indexed=Wide || arm==Replay::IndexedSpatial || arm==Replay::IndexedAdjacent;
  constexpr bool Adjacent=arm==Replay::Adjacent || arm==Replay::IndexedAdjacent;
  constexpr bool returning=arm==Replay::Temporal || arm==Replay::Joint;
  constexpr bool external=!std::is_same_v<Feed,std::nullptr_t>;
  static_assert(!external || Wide);
  // No cached pointer crosses even one roll callback.
  Batch<1,Spatial> batch;
  struct Held { Raw raw; };
  std::conditional_t<external,Held,Run> runs[16];
  Word owners[16];
  [[maybe_unused]] std::conditional_t<returning,History,NoProof> history;
  [[maybe_unused]] std::conditional_t<Indexed,std::array<Directory,steps>,NoProof> directories;
  [[maybe_unused]] std::conditional_t<Wide,std::array<uint16_t,steps>,NoProof> needed;
  [[maybe_unused]] std::conditional_t<external,NoProof,Packet> packet;
  std::vector<Received> unused;
  Observer oracle{truth,unused,false};
  w.scratch_bytes=sizeof(batch)+sizeof(runs)+sizeof(owners)+sizeof(Stream)+sizeof(Raw)
                  +sizeof(Paint)+4*sizeof(int)+2*sizeof(Word);
  if constexpr (returning) w.scratch_bytes+=sizeof(history);
  if constexpr (Indexed) w.scratch_bytes+=sizeof(directories);
  if constexpr (Wide) w.scratch_bytes+=sizeof(needed);
  for (Word x=0;x<cols;++x) {
    const Word id=band.y*cols+x, left=4*(x%16);
    bool uniform=Spatial;
    if constexpr (returning) history.begin(band.first[x],w);
    if constexpr (Adjacent) w.map_bytes+=sizeof(Roles);
    if constexpr (Wide) {
      if (x%16==0) {
        for (Word k=0;k<steps;++k) needed[k]=band.needed[k][x/16];
        check(needed[0]==65535,"missing opening replay");
        w.map_bytes+=sizeof(needed);
      }
    }
    auto verify=[&](Word k) {
      for (Word i=0;i<16;++i) oracle.step(index(id,i),k,runs[uniform ? 0 : i].raw);
      if constexpr (external) feed(id,k,uniform,runs,owners);
    };
    for (Word k=0;k<steps;++k) {
      if constexpr (Wide) {
        if (!(needed[k]&(1u<<(x%16)))) {
          ++w.adjacent;
          verify(k);
          continue;
        }
      } else if constexpr (Adjacent) {
        // No saved halves or slot map. Repeated neighbours extend
        // the existing open run, even in a long chain of repeats.
        if (band.first[x][k]!=k) {
          check(k && band.first[x][k]==band.first[x][k-1],"nonlocal predecessor");
          ++w.adjacent;
          verify(k);
          continue;
        }
      } else if constexpr (returning) {
        const Word rep=history.first[k];
        if (rep!=k) {
          if (rep==history.first[k-1]) {
            ++w.adjacent;
          } else {
            ++w.returned;
            const Raw* saved=history.slot(rep);
            const bool one=history.constant&(1u<<rep);
            check(one || !uniform,"detail before detachment");
            const Raw shared=one ? saved[0] : Raw{};
            w.reads+=one ? 1 : 16;
            for (Word i=0;i<(uniform ? 1u : 16u);++i) {
              runs[i].add(k,one ? shared : saved[i],bg);
              ++w.adds;
            }
          }
          verify(k);
          continue;
        }
      }
      const auto stream=band.streams[k];
      auto& cursor=batch.cursors[0];
      const Word bit=1u<<(x%16);
      bool single=false, indexed=false, simple=false;
      uint64_t visible=0;
      Word base=0;
      if constexpr (Indexed) {
        static_assert(Spatial);
        auto& d=directories[k];
        if constexpr (Wide) d.build(*stream.source,x/16,w,needed[k]);
        else d.build(*stream.source,x/16,w);
        if (!(d.missing&bit)) {
          indexed=true;
          ++w.indexed;
          ++w.streams;
          simple=!(d.complex&bit);
          single=!(d.varied&bit);
          cursor.stream=stream;
          cursor.roles=1;
          cursor.base=d.data;
          visible=d.commands[x%16];
          base=d.base;
        } else ++w.fallback;
      }
      if (!indexed) {
        batch.count=0;
        batch.add(stream,1,x,w);
        simple=!(stream.source->tiles.at(4*(x/16)+3)&bit);
        if constexpr (Spatial) single=batch.proof.constant(cursor,x,w);
      }
      oracle.classification(id,k,!simple,false,255);
      batch.simple[0]=simple;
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
      (simple ? w.simple_sites : w.fixed_sites)+=lanes;
      if constexpr (!Late) w.resets+=lanes*(sizeof(Pixel::fm)+sizeof(Pixel::fc)+sizeof(Pixel::sc));
      for (Word i=0;i<lanes;++i) {
        auto& state=batch.states[0][i];
        if constexpr (Late) w.begin(state,simple);
        else state.reset(simple ? 1 : kFragments);
        state.overflows=0;
      }
      if (indexed) {
        for (;visible;visible&=visible-1) {
          cursor.pos=base+std::countr_zero(visible);
          cursor.end=cursor.pos+1;
          cursor.advance(left,w);
          check(cursor.ordinal!=UINT32_MAX,"incorrect visible incidence");
          batch.template apply<Late>(cursor,left,single ? 1 : 0,w);
        }
      } else {
        while (cursor.ordinal!=UINT32_MAX) {
          batch.template apply<Late>(cursor,left,single ? 1 : 0,w);
          cursor.advance(left,w);
        }
      }
      if (!simple) for (Word i=0;i<lanes;++i) w.pack_slots+=batch.states[0][i].kf;
      const Raw first=single ? batch.pack(0,0,w) : Raw{};
      for (Word i=0;i<(uniform ? 1u : 16u);++i) {
        const auto raw=single ? first : batch.pack(0,i,w);
        if (!k) owners[i]=batch.states[0][single ? 0 : i].entity;
        if constexpr (external) runs[i].raw=raw;
        else runs[i].add(k,raw,bg);
        ++w.adds;
      }
      if constexpr (returning) {
        if (history.keep&(1u<<k)) {
          if (single) history.constant|=1u<<k;
          auto* saved=history.slot(k);
          for (Word i=0;i<lanes;++i) saved[i]=runs[i].raw;
          w.saves+=lanes;
        }
      }
      verify(k);
    }
    w.one_cell+=uniform;
    if constexpr (!external) {
      if (uniform) packet.single[x/8]|=1u<<(x%8);
      for (Word i=0;i<(uniform ? 1u : 16u);++i) {
        const auto sample=runs[i].finish(index(id,i),bg);
        ++w.folds;
        packet.data[packet.used++]={sample.rgba,owners[i]};
        oracle.pixel(index(id,i),owners[i],sample);
        if (uniform) for (Word j=1;j<16;++j) oracle.pixel(index(id,j),owners[i],sample);
      }
    }
  }
  check(oracle.checked==cols*16*steps,"incomplete band steps");
  if constexpr (!external) {
    check(oracle.written==cols*16,"incomplete band");
    w.equal+=oracle.equal_cells;
    w.payload+=packet.verify(band.y,truth,f,labels);
  }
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
    consume<Replay::Spatial>(band,f,truth,bg,spatial);
    consume<Replay::Temporal>(band,f,truth,bg,temporal);
    consume<Replay::Joint>(band,f,truth,bg,joint);
    ++next;
  },BandProof::ExactWords);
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
  // Separate roll: admission, geometry and discovery are paid anew.
  // The predecessor schedule can only miss interrupted returns. Stock
  // still verifies the independently replayed halves and the packet.
  Cost adjacent,indexed_spatial,indexed_adjacent,late;
  // Evidence only. The Wide producer and receiver see none of the
  // predecessor control's decisions until after the row is consumed.
  using Demand=std::array<uint16_t,steps>;
  std::vector<Demand> expected(cells/16);
  next=0;
  const auto local=roll(f,pool,[&](const Band& band) {
    check(band.y==next && next<rows && band.first.size()==cols,"unexpected adjacent band");
    consume<Replay::Adjacent>(band,f,truth,bg,adjacent);
    consume<Replay::IndexedSpatial>(band,f,truth,bg,indexed_spatial);
    consume<Replay::IndexedAdjacent>(band,f,truth,bg,indexed_adjacent);
    consume<Replay::IndexedAdjacent,true>(band,f,truth,bg,late);
    for (Word x=0;x<cols;++x)
      for (Word k=0;k<steps;++k) if (band.first[x][k]==k)
        expected[(band.y*cols+x)/16][k]|=1u<<(x%16);
    ++next;
  },BandProof::Adjacent);
  ASSERT_TRUE(local.accepted);
  ASSERT_EQ(next,rows);
  adjacent.report(position,"adjacent",labels);
  EXPECT_EQ(adjacent.streams,local.representatives);
  EXPECT_EQ(adjacent.streams,joint.streams+joint.returned);
  EXPECT_EQ(adjacent.adjacent,joint.adjacent);
  EXPECT_EQ(adjacent.saves+adjacent.reads+adjacent.returned,0u);
  EXPECT_EQ(adjacent.equal,joint.equal);
  EXPECT_LT(adjacent.scratch_bytes,joint.scratch_bytes);
  EXPECT_GE(adjacent.sites,joint.sites);
  EXPECT_LE(adjacent.sites,joint.sites+16*joint.returned);
  EXPECT_EQ(adjacent.sites+15*adjacent.one_pose+16*adjacent.adjacent,steps*pixels);

  Cost terminal;
  next=0;
  const auto cheap=roll(f,pool,[&](const Band& band) {
    check(band.y==next && next<rows && band.first.size()==cols,"unexpected terminal band");
    consume<Replay::Joint>(band,f,truth,bg,terminal);
    ++next;
  },BandProof::Terminal);
  ASSERT_TRUE(cheap.accepted);
  ASSERT_EQ(next,rows);
  EXPECT_EQ(cheap.coverage_bytes,0u);
  EXPECT_EQ(terminal.equal,joint.equal);
  EXPECT_EQ(terminal.streams,cheap.representatives);
  EXPECT_EQ(terminal.sites+15*terminal.one_pose+16*(terminal.adjacent+terminal.returned),steps*pixels);
  terminal.report(position,"terminal",labels);

  // Compare identical common geometry. Logical proof traffic, source
  // reads, and local replay copies are separate from blend/reset work
  // and the final packet. No equation translates these into time.
  auto totals=[&](const char* name,const BandCost& p,const Cost& c) {
    EXPECT_EQ(p.segments,producer.segments);
    EXPECT_EQ(p.command_words,producer.command_words);
    EXPECT_EQ(p.coverage_words,producer.coverage_words);
    EXPECT_EQ(p.repeats,c.returned);
    const auto copies=sizeof(Raw)*(c.saves+c.reads)+2*15*c.detaches*(sizeof(Run)+sizeof(Word));
    std::cout<<"flight frame="<<position<<" proof="<<name
             <<" extra_sites="<<int64_t(c.sites)-int64_t(joint.sites)
             <<" extra_applications="<<int64_t(c.applications)-int64_t(joint.applications)
             <<" proof_plus_source_B="<<p.proof_bytes()+c.input_bytes()
             <<" with_index_IO_B="<<p.proof_bytes()+c.input_bytes()+c.index_bytes()
             <<" local_copy_B="<<copies
             <<" named_roll_B="<<p.peak_bytes+c.scratch_bytes+sizeof(Packet)
             <<" "<<p<<std::endl;
  };
  totals("all_words",producer,joint);
  totals("adjacent",local,adjacent);
  totals("terminal",cheap,terminal);
  auto compare_index=[&](const char* name,const Cost& original,const Cost& indexed) {
    indexed.report(position,name,labels);
    EXPECT_EQ(indexed.streams,original.streams);
    EXPECT_EQ(indexed.adjacent,original.adjacent);
    EXPECT_EQ(indexed.equal,original.equal);
    EXPECT_LE(indexed.sites,original.sites);
    EXPECT_LE(indexed.payload,original.payload);
    EXPECT_LE(indexed.applications,original.applications);
    EXPECT_EQ(indexed.sites+15*indexed.one_pose+16*indexed.adjacent,steps*pixels);
    EXPECT_LT(indexed.scans,original.scans);
  };
  compare_index("indexed_spatial",spatial,indexed_spatial);
  compare_index("indexed_adjacent",adjacent,indexed_adjacent);
  totals("indexed_adjacent",local,indexed_adjacent);
  late.report(position,"late",labels);
  const auto& base=indexed_adjacent;
  EXPECT_EQ(late.sites,base.sites);
  EXPECT_EQ(late.applications,base.applications);
  EXPECT_EQ(late.input_bytes(),base.input_bytes());
  EXPECT_EQ(late.payload,base.payload);
  EXPECT_EQ(late.overflows,base.overflows);
  EXPECT_EQ(late.fixed_sites,base.fixed_sites);
  EXPECT_EQ(late.simple_sites+late.fixed_sites,late.sites);
  EXPECT_EQ(late.pack_slots,late.fixed_sites+(kFragments-1)*late.promotions);
  EXPECT_GT(late.promotions,0u);
  EXPECT_LT(late.resets,base.resets);
  EXPECT_LT(late.pack_slots,base.pack_slots);

  Cost wide;
  next=0;
  const auto pair=roll(f,pool,[&](const Band& band) {
    check(band.y==next && next<rows && band.first.empty(),"unexpected wide band");
    for (const auto& m:band.needed) check(m.size()==cols/16,"missing wide proof");
    consume<Replay::Wide,true>(band,f,truth,bg,wide);
    for (Word x=0;x<cols/16;++x) for (Word k=0;k<steps;++k) {
      const Word t=band.y*(cols/16)+x;
      const Word diff=band.needed[k][x]^expected[t][k];
      if (diff) mismatch("predecessor decision",index(16*t+std::countr_zero(diff),0),k);
    }
    ++next;
  },BandProof::Wide);
  ASSERT_TRUE(pair.accepted);
  ASSERT_EQ(next,rows);
  wide.report(position,"wide",labels);
  totals("wide",pair,wide);
  EXPECT_EQ(pair.head_clears+pair.head_reads+pair.head_writes,0u);
  EXPECT_EQ(pair.role_reads+pair.role_bytes,0u);
  EXPECT_EQ(pair.mask_bytes,wide.map_bytes);
  EXPECT_LE(pair.command_reads,pair.command_words);
  EXPECT_EQ(wide.streams,pair.representatives);
  EXPECT_EQ(wide.adjacent,late.adjacent);
  EXPECT_EQ(wide.sites,late.sites);
  EXPECT_EQ(wide.applications,late.applications);
  EXPECT_EQ(wide.payload,late.payload);
  EXPECT_EQ(wide.overflows,late.overflows);
  EXPECT_EQ(wide.pack_slots,late.pack_slots);
  EXPECT_EQ(wide.map_bytes,expected.size()*sizeof(Demand));
  EXPECT_EQ(wide.clears,wide.streams);
  EXPECT_LT(wide.incidences,late.incidences);
}
#include "illustration_gate.inc"
#include "illustration_view.inc"
} // namespace palladion::pq::motion
