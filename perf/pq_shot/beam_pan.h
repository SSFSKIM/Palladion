#pragma once
// Private fixed-time, fixed-view pan. The outer owner binds this object
// to one exact pose, viewport and preset, and owns immutable paths.
// No pointers to caller Draw records or transient lists are retained.
#include "beam_clock.h"
#include "cpp/media/tests/delivery/geometry_local.h"
#include <numeric>

namespace pqbeam::pan {
namespace t=palladion::render::tier0;
namespace l=t::lift;
using U=uint32_t;
struct Tile { U id; std::array<uint64_t,4> rows; };
struct Post { U ordinal; t::Draw draw; };

class Pose {
  static constexpr U cols=30,rows=270;
  struct Entry {
    Tile paid{};
    // Original order is independent of the time the slot was added.
    // Includes silent contacts, entire interiors and buried draws.
    std::vector<U> contributors;
    std::vector<U> commands,data;
    U complex=0;
  };
  bool retain;
  std::vector<Entry> directory; // ascending tile ID
  std::vector<Post> posts;
  std::vector<U> order; // indices into posts, ascending ordinal
  std::vector<l::Item> items;
  std::vector<t::Paint> paints;
  lane_detail::Cost lanes;
  struct Bill {
    size_t calls=0,requests=0,posted=0,skipped=0,hits=0,segments=0,links=0;
    size_t virgin=0,partial=0,completed=0,saved=0,replayed=0;
    size_t sweeps=0,drawRows=0,emitted=0,packed=0,payload=0;
    size_t bins=0,visits=0,legs=0,tests=0,fans=0,checks=0;
    size_t peak=0,peakPacket=0,scratch=0;
  } cost;

  auto find(U id) const {
    return std::lower_bound(directory.begin(),directory.end(),id,
                            [](const auto& e,U key){return e.paid.id<key;});
  }
  auto rank(U id) const {
    return std::lower_bound(order.begin(),order.end(),id,
                            [&](U k,U key){return posts[k].ordinal<key;});
  }
  static bool same(const t::Draw& a,const t::Draw& b) {
    return a.path==b.path && a.transform==b.transform && a.color==b.color &&
           a.entity==b.entity && a.rule==b.rule;
  }
  static bool complete(const Entry& e) {
    return std::all_of(e.paid.rows.begin(),e.paid.rows.end(),[](uint64_t bits){return bits==~0ull;});
  }
  static bool reaches(const l::Item& it,U id) {
    if (it.segs.empty()) return false;
    const auto& b=it.bb;
    if (!(b.x0>=-16384 && b.y0>=-16384 && b.x1<=16384 && b.y1<=16384)) return true;
    const int x=int(id%cols)*64,y=int(id/cols)*4;
    return !(b.x1+1<x || b.x0-1>x+64 || b.y1+1<y || b.y0-1>y+4);
  }
  size_t packetBytes() const {
    size_t n=0;
    for (const auto& e:directory) n+=history_detail::bytes(e.commands)+history_detail::bytes(e.data);
    return n;
  }
  size_t geometryBytes() const {
    size_t n=history_detail::bytes(items)+history_detail::bytes(posts)+history_detail::bytes(order)+history_detail::bytes(paints);
    for (const auto& i:items)
      n+=history_detail::bytes(i.segs)+history_detail::bytes(i.contours)+history_detail::bytes(i.bucket)+history_detail::bytes(i.bucket_off);
    return n;
  }

  // Prepare only never-admitted whole draws. Keep contour breaks and
  // original stock row buckets too, not cropped or translated paths.
  std::vector<U> admit(l::MotionEngine& z,std::span<const Post> source) {
    t::DisplayList list{1920,1080,{}};
    std::vector<U> slots,newRanks;
    cost.posted+=source.size();
    for (size_t i=0;i<source.size();++i) {
      const auto& s=source[i];
      const auto& d=s.draw;
      demand(d.path && (!i || source[i-1].ordinal<s.ordinal));
      const auto k=rank(s.ordinal);
      if (k!=order.end() && posts[*k].ordinal==s.ordinal) {
        demand(same(d,posts[*k].draw));
        ++cost.hits;
        slots.push_back(*k);
      } else if (!d.color[3] || d.path->empty()) ++cost.skipped;
      else {
        slots.push_back(U(posts.size()+newRanks.size()));
        newRanks.push_back(s.ordinal);
        list.draws.push_back(d);
      }
    }
    if (newRanks.empty()) return slots;
    demand(posts.size()+newRanks.size()<=t::kMaxPaints);
    t::StripBuffer palette;
    z.prepare(list,palette);
    demand(z.n_items==newRanks.size());
    z.flatten_all();
    z.bucket_all();
    for (size_t k=0;k<z.n_items;++k) {
      auto& item=z.items[k];
      const U index=U(posts.size());
      item.paint=index;
      item.draw=nullptr; // the stock sweep needs only geometry + paint rank
      cost.segments+=item.segs.size();
      cost.links+=item.bucket.size();
      posts.push_back({newRanks[k],list.draws[k]});
      items.push_back(std::move(item));
      paints.push_back(palette.paints[k]);
      order.push_back(index);
    }
    std::sort(order.begin(),order.end(),[&](U a,U b){return posts[a].ordinal<posts[b].ordinal;});
    cost.scratch=std::max(cost.scratch,history_detail::bytes(list.draws)+history_detail::bytes(newRanks)+history_detail::bytes(slots)+
                          history_detail::bytes(palette.paints)+history_detail::bytes(z.items));
    return slots;
  }

  // Materialize T only for requested lanes, in original draw order.
  // Scan the actual strip bucket for each requested pixel row. If rounded
  // vertices escape the control-clamped strip range, inspect the
  // full segment set for that fringe. No class inferred from alpha.
  void resolve(Entry& e,const Tile& q,const l::MotionEngine& z,t::StripBuffer& fb,auto& emit) {
    namespace s=pqfilm::direct;
    using Seg=palladion::curve::Segment;
    const int left=int(q.id%cols)*64,strip=int(q.id/cols);
    const lane_detail::Program program(fb,lanes);
    std::vector<Seg> bin;
    std::vector<s::Pixel> pixels;
    size_t maxStorage=0;
    for (int r=0;r<4;++r) {
      const uint64_t mask=q.rows[r];
      if (!mask) continue;
      const int y=strip*4+r;
      pixels.clear();
      pixels.resize(std::popcount(mask));
      for (U index:e.contributors) {
        const auto& it=z.items[index];
        const auto& b=it.bb;
        if (b.y1<=0 || b.y0>=1080 || b.x1<=0 || b.x0>=1920) continue;
        bin.clear();
        auto take=[&](const Seg& leg) {
          ++cost.bins;
          auto at=[](float v){return int(std::clamp(v,0.f,1079.f));};
          if (at(std::min(leg.y0,leg.y1))<=y && y<=at(std::max(leg.y0,leg.y1)))
            bin.push_back(leg);
        };
        if (it.row0<=strip && strip<=it.row1) {
          const int j=strip-it.row0;
          for (U k=it.bucket_off[j];k<it.bucket_off[j+1];++k) take(it.segs[it.bucket[k]]);
        } else for (const auto& g:it.segs) take(g);
        if (bin.empty()) continue;
        const auto& d=posts[index].draw;
        size_t lane=0;
        for (auto bits=mask;bits;bits&=bits-1,++lane) {
          const int x=left+std::countr_zero(bits);
          if (x+1<=b.x0 || x>=b.x1) continue;
          pixels[lane].add(bin,d.color[3],d.rule,x,y);
        }
      }
      size_t lane=0,storage=history_detail::bytes(pixels)+history_detail::bytes(bin);
      for (auto bits=mask;bits;bits&=bits-1,++lane) {
        const U x=std::countr_zero(bits);
        auto& p=pixels[lane];
        p.finish(s::Fans::ChangesOnly);
        const auto record=history_detail::record(p,program,64*r+x);
        cost.visits+=p.cost.visits;
        cost.legs+=p.cost.legs;
        cost.tests+=p.cost.tests;
        cost.fans+=record.edges.size();
        storage+=p.dynamicBytes();
        emit(left+int(x),y,record);
      }
      maxStorage=std::max(maxStorage,storage);
      e.paid.rows[r]|=mask;
    }
    cost.scratch=std::max(cost.scratch,maxStorage);
    if (complete(e)) {
      ++cost.completed;
      std::vector<U>().swap(e.contributors);
      std::vector<U>().swap(e.commands);
      std::vector<U>().swap(e.data);
    }
  }

 public:
  Pose():Pose(true) {}
  explicit Pose(bool keep):retain(keep) {}
  bool known(U id) const {
    const auto i=find(id);
    return i!=directory.end() && i->paid.id==id;
  }
  size_t bytes() const {
    size_t n=sizeof(*this)+geometryBytes()+packetBytes()+history_detail::bytes(directory);
    for (const auto& e:directory) n+=history_detail::bytes(e.contributors);
    return n;
  }

  void gather(std::span<const Tile> missing,std::span<const Post> fresh,auto emit) {
    ++cost.calls;
    bool virgin=false;
    for (size_t i=0;i<missing.size();++i) {
      const auto& q=missing[i];
      demand(q.id<cols*rows && (!i || missing[i-1].id<q.id));
      demand(q.rows[0] || q.rows[1] || q.rows[2] || q.rows[3]);
      const auto it=find(q.id);
      if (it==directory.end() || it->paid.id!=q.id) virgin=true;
      else for (int j=0;j<4;++j) demand(!(q.rows[j]&it->paid.rows[j]));
    }
    demand(virgin || fresh.empty());
    if (missing.empty()) return;
    cost.requests+=missing.size();
    t::ThreadPool pool(1);
    l::LocalRows worker(pool);
    auto& z=worker.engine;
    const auto& pattern=t::standard_pattern();
    z.set_pattern(pattern);
    z.cfg={}; z.ww=64; z.W=z.WA=1920; z.H=z.HA=1080;
    const auto slots=admit(z,fresh);
    z.items.clear();
    z.items.swap(items);
    z.n_items=z.items.size();
    z.row_items.resize(rows);
    z.scratch.resize(1);
    t::StripBuffer fb;
    fb.width=64; fb.height=4; fb.tiles_x=fb.tiles_y=1;
    fb.paints.swap(paints);
    for (int i=0;i<4;++i) fb.sample_bits|=U(pattern.bits[i])<<(8*i);
    std::vector<U> identity(fb.paints.size());
    std::iota(identity.begin(),identity.end(),0u);
    l::RowOut out;
    std::vector<std::pair<size_t,bool>> work;
    for (size_t begin=0;begin<missing.size();) {
      const U row=missing[begin].id/cols;
      auto& active=z.row_items[row];
      active.clear();
      work.clear();
      size_t end=begin;
      bool sweep=false;
      while (end<missing.size() && missing[end].id/cols==row) {
        const auto id=missing[end++].id;
        const auto pos=find(id);
        const size_t k=size_t(pos-directory.cbegin());
        const bool cold=pos==directory.end() || pos->paid.id!=id;
        if (cold) {
          ++cost.virgin;
          Entry entry;
          entry.paid.id=id;
          for (auto s:slots) {
            ++cost.checks;
            if (reaches(z.items[s],id)) entry.contributors.push_back(s);
          }
          directory.insert(pos,std::move(entry));
        } else ++cost.partial;
        // Insertions are sorted, so earlier indices stay valid.
        const bool build=cold || !retain;
        work.emplace_back(k,build);
        if (!build) { ++cost.saved; continue; }
        if (!cold) ++cost.replayed;
        sweep=true;
        for (U s:directory[k].contributors) {
          const auto& it=z.items[s];
          if (int(row)>=it.row0 && int(row)<=it.row1) active.push_back(int(s));
        }
      }
      if (sweep) {
        // The same draw may have been first admitted by several
        // different requests. Restore global order before classifying.
        std::sort(active.begin(),active.end(),[&](int a,int b){return posts[a].ordinal<posts[b].ordinal;});
        active.erase(std::unique(active.begin(),active.end()),active.end());
        ++cost.sweeps;
        cost.drawRows+=active.size();
        z.process_row(int(row),z.scratch.front(),out);
        demand(!out.gap_violations);
        cost.emitted+=out.cmds.size()/2;
      }
      auto at=out.entries.begin();
      for (size_t i=begin;i<end;++i) {
        auto [index,build]=work[i-begin];
        auto& e=directory[index];
        fb.tiles.clear(); fb.commands.clear(); fb.data.clear();
        fb.simple.clear(); fb.complex.clear();
        if (build) {
          const int col=int(missing[i].id%cols);
          while (at!=out.entries.end() && at->wt<col) ++at;
          U h[4]{};
          if (at!=out.entries.end() && at->wt==col) {
            h[0]=at->start; h[1]=at->count; h[3]=at->complex;
          }
          l::append_tile(fb,identity,h,out.cmds,out.data,fb.paints);
          cost.packed+=fb.commands.size()/2;
          cost.payload+=4*(fb.tiles.size()+fb.commands.size()+fb.data.size());
          e.complex=h[3];
        } else {
          fb.tiles={0,U(e.commands.size()/2),0,e.complex};
          fb.commands.swap(e.commands);
          fb.data.swap(e.data);
        }
        resolve(e,missing[i],z,fb,emit);
        if (retain && !complete(e)) {
          e.commands.swap(fb.commands);
          e.data.swap(fb.data);
        }
      }
      begin=end;
    }
    z.items.swap(items);
    fb.paints.swap(paints);
    cost.scratch=std::max(cost.scratch,worker.workspace()+history_detail::bytes(identity)+
       history_detail::bytes(slots)+history_detail::bytes(work)+history_detail::bytes(out.cmds)+
       history_detail::bytes(out.data)+history_detail::bytes(out.entries));
    cost.peak=std::max(cost.peak,bytes());
    cost.peakPacket=std::max(cost.peakPacket,packetBytes());
  }
  void report() const {
    const auto& c=cost;
    std::cout<<"panGeometry retain="<<retain<<" calls="<<c.calls<<" tiles="<<c.requests
             <<" virgin="<<c.virgin<<" partial="<<c.partial<<" completed="<<c.completed
             <<" saved="<<c.saved<<" replayed="<<c.replayed<<" posted="<<c.posted
             <<" inactive="<<c.skipped<<" geom_hits="<<c.hits<<" flattened="<<posts.size()
             <<" segments="<<c.segments<<" links="<<c.links<<" checks="<<c.checks
             <<" sweeps="<<c.sweeps<<" draw_rows="<<c.drawRows<<" emitted="<<c.emitted
             <<" packed="<<c.packed<<" payload_B="<<c.payload<<" lanes="<<lanes.calls
             <<" commands="<<lanes.commands<<" mask="<<lanes.mask<<" alpha="<<lanes.alpha
             <<" overflows="<<lanes.overflows<<" bin_tests="<<c.bins<<" visits="<<c.visits
             <<" open_legs="<<c.legs<<" ray_tests="<<c.tests<<" fans="<<c.fans
             <<" geom_B="<<geometryBytes()<<" packets_B="<<packetBytes()
             <<" peak_packets_B="<<c.peakPacket<<" retained_B="<<bytes()
             <<" peak_retained_B="<<c.peak<<" scratch_component_B="<<c.scratch<<std::endl;
  }
};
} // namespace pqbeam::pan
#include "beam_pan_test.h"
