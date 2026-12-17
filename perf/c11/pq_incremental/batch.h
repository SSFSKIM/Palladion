// Cold selection research, evaluated against the full stock overlay.
struct Batch {
  bool skip=true;
  N scanned=0,skipped=0;
  N draws=0,controls=0,flats=0,segs=0,rows=0,buckets=0,pieces=0,events=0;
  N comparisons=0,intervals=0,visits=0,wins=0,workspace=0;
  std::vector<U> pick(const DisplayList& list,Config cfg,ThreadPool& pool,std::span<const XY> q) {
    *this=Batch{skip}; // All counters, including retirement, are per request.
    if(list.width<1 || list.width>16384 || list.height<1 || list.height>16384 ||
       q.size()>65536 || cfg.mode==Mode::Analytic) throw std::invalid_argument("batch domain");
    const int wa=(list.width+cfg.wide_w-1)/cfg.wide_w*cfg.wide_w;
    const int ha=(list.height+3)/4*4;
    const curve::Bounds view{-1,-1,float(wa+1),float(ha+1)};
    Probe probe(pool);
    auto& sp=cfg.pattern?*cfg.pattern:standard_pattern();
    probe.set_pattern(sp);
    probe.WA=wa; probe.HA=ha;
    const int k=sp.bits[0];

    // Original query index breaks no geometric ties. Duplicate and
    // zero-ID winners are retired individually, in one direction.
    struct Entry { int x,y; U id; };
    struct Lane { U start=0,end=0; };
    std::vector<U> out(q.size()),next(q.size()+1);
    std::vector<Entry> order;
    order.reserve(q.size());
    std::vector<Lane> lines(ha);
    std::vector<U> pending(ha/4);
    for(auto [x,y]:q) {
      if(x<0 || x>=list.width || y<0 || y>=list.height) throw std::invalid_argument("off canvas");
      order.push_back({x,y,U(order.size())});
      ++pending[y/4];
    }
    std::sort(order.begin(),order.end(),[&](Entry a,Entry b) {
      ++comparisons;
      return a.y!=b.y ? a.y<b.y : a.x<b.x;
    });
    for(U i=0;i<order.size();++i) {
      auto& l=lines[order[i].y];
      if(!l.end) l.start=i;
      l.end=i+1;
      next[i]=i;
    }
    next.back()=U(q.size());
    auto find=[&](U i) {
      while(next[i]!=i) { ++visits; next[i]=next[next[i]]; i=next[i]; }
      return i;
    };
    auto place=[&](int y,int left,int right,U id) {
      auto [a,b]=lines[y];
      if(!pending[y/4] || a==b || order[a].x>=right || order[b-1].x<left) return;
      ++intervals;
      U start=U(std::lower_bound(order.begin()+a,order.begin()+b,left,[&](Entry e,int x) {
        ++comparisons;
        return e.x<x;
      })-order.begin());
      for(U i=find(start);i<b && order[i].x<right;i=next[i]) {
        out[order[i].id]=id;
        next[i]=find(i+1);
        --pending[y/4];
        ++wins;
      }
    };

    // Event lanes 0..3 are position-zero winding. Lane four is the
    // gap winding and lane five counts all pieces touching the tile.
    struct Change { int x,lane; U delta; };
    std::vector<Change> changes;
    Item it;
    Scratch scratch;
    std::vector<U> fill;
    auto bounds=[&](float v) { return floor_clamped(v,-1,ha)>>2; };
    for(auto j=list.draws.rbegin();j!=list.draws.rend() && wins<q.size();++j) {
      ++draws;
      if(j->color[3]==0 || j->path->empty()) continue;
      curve::Bounds bb;
      for(auto p:j->path->points()) {
        auto v=j->transform.apply(p);
        bb.add(v.x,v.y); ++controls;
      }
      int lo=std::max(0,bounds(bb.y0)),hi=std::min(ha/4-1,bounds(bb.y1));
      while(lo<=hi && !pending[lo]) ++lo;
      while(lo<=hi && !pending[hi]) --hi;
      if(hi<lo) continue;
      ++flats;
      it.segs.clear();
      curve::flatten(*j->path,j->transform,cfg.tolerance,it.segs,{nullptr,&view,nullptr});
      segs+=it.segs.size();
      it.row0=lo;
      it.bucket_off.assign(size_t(hi-lo+2),0);
      auto each=[&](auto f) {
        for(U z=0;z<it.segs.size();++z) {
          auto& s=it.segs[z];
          int first=std::max(lo,bounds(std::min(s.y0,s.y1)));
          int last=std::min(hi,bounds(std::max(s.y0,s.y1)));
          for(int r=first;r<=last;++r) if(pending[r]) f(r-lo,z);
        }
      };
      each([&](int i,U) { ++it.bucket_off[i+1]; });
      for(size_t i=1;i<it.bucket_off.size();++i) it.bucket_off[i]+=it.bucket_off[i-1];
      it.bucket.resize(it.bucket_off.back());
      buckets+=it.bucket.size();
      fill=it.bucket_off;
      each([&](int i,U z) { it.bucket[fill[i]++]=z; });
      for(int R=lo;R<=hi;++R) {
        if(it.bucket_off[R-lo]==it.bucket_off[R-lo+1]) continue;
        ++rows;
        scratch.pieces.clear();
        probe.make_pieces(it,R,scratch);
        pieces+=scratch.pieces.size();
        // A pending point outside the entire touched band either has
        // no left deltas, or sees their final gap winding. Reject the
        // band only after checking both that winding and every lane.
        if(skip) {
          int left=wa,right=0;
          U carry=0;
          for(auto& p:scratch.pieces) {
            ++scanned;
            if(p.j0>=wa) continue;
            if(!p.r && !p.k0 && p.k1) carry+=U(p.dir);
            if(p.j1<0) { left=0; continue; }
            left=std::min(left,std::max(0,p.j0)&~3);
            right=std::max(right,(p.j1&~3)+4);
          }
          // Offscreen-left pieces can put us inside even on the left
          // of the visible touched band. Extend that bound to x=0.
          bool need=carry!=0;
          if(!need) {
            for(int y=4*R;y<4*R+4 && !need && left<right;++y) {
              auto [a,b]=lines[y];
              if(a==b || order[a].x>=right || order[b-1].x<left) continue;
              U from=U(std::lower_bound(order.begin()+a,order.begin()+b,left,[&](Entry e,int x) {
                ++comparisons;
                return e.x<x;
              })-order.begin());
              U v=find(from);
              need=v<b && order[v].x<right;
            }
          }
          if(!need) { ++skipped; continue; }
        }
        changes.clear();
        auto emit=[&](int x,int lane,int delta) {
          if(x<list.width) changes.push_back({std::max(x,0),lane,U(delta)});
        };
        for(auto& p:scratch.pieces) {
          if(p.j0>=wa) continue;
          if(p.j1>=0) {
            emit(std::max(0,p.j0)&~3,5,1);
            emit((p.j1&~3)+4,5,-1);
          }
          if(!p.dir) continue;
          if(!p.r && !p.k0 && p.k1) emit(p.j1+1,4,p.dir);
          if(k<p.k0 || k>=p.k1) continue;
          const auto& pat=probe.pat;
          float t=p.near?(p.x0f+(pat.sy[k]-p.la)*p.slopef)-pat.sx[k]
                        :float(p.x0+(double(pat.sy[k])-double(p.la))*p.slope)-pat.sx[k];
          // In [j0,j1] the test is strictly t < float(x). Beyond
          // j1, the stock delta supplies the crossing unconditionally.
          int first=std::isnan(t)?p.j1+1:std::clamp(floor_clamped(t,-1,wa)+1,p.j0,p.j1+1);
          emit(first,p.r,p.dir);
        }
        events+=changes.size();
        std::sort(changes.begin(),changes.end(),[&](Change a,Change b) {
          ++comparisons;
          return a.x<b.x;
        });
        U lane[6]{};
        for(size_t i=0;i<changes.size() && pending[R];) {
          int left=changes[i].x;
          do {
            auto e=changes[i++];
            lane[e.lane]+=e.delta;
          } while(i<changes.size() && changes[i].x==left);
          int right=i==changes.size()?list.width:changes[i].x;
          for(int r=0;r<4;++r) {
            U w=lane[5]?lane[r]:lane[4];
            if(j->rule==FillRule::EvenOdd ? w&1 : w) place(4*R+r,left,right,j->entity);
          }
        }
      }
    }
    workspace=(next.capacity()+pending.capacity()+it.bucket.capacity()+it.bucket_off.capacity()+fill.capacity())*sizeof(U)
      +order.capacity()*sizeof(Entry)+lines.capacity()*sizeof(Lane)+it.segs.capacity()*sizeof(curve::Segment)
      +scratch.pieces.capacity()*sizeof(Piece)+changes.capacity()*sizeof(Change);
    return out;
  }
  void print(const char* name,const StripBuffer& b,N count) const {
    std::cout<<(skip?"batch":"plain")<<'\t'<<name<<'\t'<<mode_name(b.mode)<<'\t'<<b.wide_w<<'\t'<<(b.sample_bits&255);
    for(auto n:{b.stats.segments,b.stats.commands,count,draws,controls,flats,segs,rows,buckets,pieces,
                events,comparisons,intervals,visits,wins,workspace,scanned,skipped}) std::cout<<'\t'<<n;
    std::cout<<std::endl;
  }
};
