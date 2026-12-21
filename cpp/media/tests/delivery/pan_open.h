#pragma once
// MID only. A draw crossing the real opening tap contributes a signed
// suffix, as in beam_opening.h. Memoize those suffixes, not the colour,
// a midpoint label or an unrequested site's answer.
namespace pan_trial {
namespace lift=t::lift;
struct Direct {
  struct Event { int x,sum; };
  struct Strip {
    bool ready=false;
    std::array<std::vector<Event>,4> rows;
  };
  struct Layer {
    U ordinal=0,owner=0;
    bool odd=false;
    lift::Item item;
    std::vector<Strip> strips;
  };
  std::vector<Layer> layers;
  size_t segments=0,links=0,prepared=0,pieces=0,crossings=0,tests=0,claims=0,zero=0,scratch=0;
  static int row(float y){return int(std::clamp(y,0.f,float(H)))/4;}

  void admit(const pn::Post& post) {
    const auto& d=post.draw;
    if (!d.color[3] || d.path->empty()) return;
    const auto at=std::lower_bound(layers.begin(),layers.end(),post.ordinal,
                                   [](const Layer& a,U b){return a.ordinal<b;});
    if (at!=layers.end() && at->ordinal==post.ordinal) return;
    auto& l=*layers.emplace(at);
    l.ordinal=post.ordinal;
    l.owner=d.entity;
    l.odd=d.rule==t::FillRule::EvenOdd;
    auto& item=l.item;
    const curve::Bounds view{-1,-1,W+1,H+1};
    curve::flatten(*d.path,d.transform,t::kFlattenTolerance,item.segs,{&item.bb,&view,nullptr});
    segments+=item.segs.size();
    if (item.segs.empty()) return;
    item.row0=row(item.bb.y0);
    item.row1=std::min(H/4-1,row(item.bb.y1));
    if (item.row0>item.row1) return;
    l.strips.resize(item.row1-item.row0+1);
    item.bucket_off.resize(l.strips.size()+1);
    auto visit=[&](auto append) {
      for (U i=0;i<item.segs.size();++i) {
        const auto& s=item.segs[i];
        int a=std::max(item.row0,row(std::min(s.y0,s.y1)));
        int b=std::min(item.row1,row(std::max(s.y0,s.y1)));
        for (int r=a;r<=b;++r) append(r-item.row0,i);
      }
    };
    visit([&](int i,U){++item.bucket_off[i+1];});
    for (size_t i=1;i<item.bucket_off.size();++i) item.bucket_off[i]+=item.bucket_off[i-1];
    item.bucket.resize(item.bucket_off.back());
    links+=item.bucket.size();
    auto next=item.bucket_off;
    visit([&](int i,U k){item.bucket[next[i]++]=k;});
    scratch=std::max(scratch,bytes(next));
  }
  Strip& fetch(Layer& l,int r,lift::MotionEngine& engine,lift::Scratch& temp) {
    const int i=r-l.item.row0;
    auto& strip=l.strips.at(i);
    if (strip.ready) return strip;
    strip.ready=true; ++prepared;
    if (l.item.bucket_off[i]==l.item.bucket_off[i+1]) return strip;
    temp.pieces.clear();
    engine.make_pieces(l.item,r,temp);
    pieces+=temp.pieces.size();
    const int bit=t::standard_pattern().bits[0];
    const auto sx=engine.pat.sx[bit],sy=engine.pat.sy[bit];
    for (const auto& p:temp.pieces) {
      if (!p.dir || bit<p.k0 || bit>=p.k1 || p.j0>=W) continue;
      int x=0;
      if (p.j1>=0) {
        const float edge=p.near ? (p.x0f+(sy-p.la)*p.slopef)-sx
                                : float(p.x0+(double(sy)-double(p.la))*p.slope)-sx;
        need(!std::isnan(edge),"opening intersection");
        const int after=edge<0 ? 0 : edge>=W ? W : int(edge)+1;
        x=std::clamp(after,p.j0,p.j1+1);
      }
      if (x<W) { strip.rows.at(p.r).push_back({x,p.dir}); ++crossings; }
    }
    for (auto& v:strip.rows) {
      std::sort(v.begin(),v.end(),[](auto a,auto b){return a.x<b.x;});
      int prefix=0;
      for (auto& e:v) { prefix+=e.sum; e.sum=prefix; }
    }
    return strip;
  }
  std::vector<U> pick(const Query& q,std::span<const pn::Post> fresh) {
    if (q.xy.empty()) { need(fresh.empty(),"unrequested postings"); return {}; }
    for (const auto& p:fresh) admit(p);
    t::ThreadPool pool(1);
    lift::MotionEngine engine(pool);
    engine.set_pattern(t::standard_pattern());
    engine.W=engine.WA=W; engine.H=engine.HA=H;
    lift::Scratch temp;
    std::vector<U> labels(q.xy.size());
    for (size_t k=0;k<q.xy.size();++k) {
      const auto [x,y]=q.xy[k];
      for (auto it=layers.rbegin();it!=layers.rend();++it) {
        if (y/4<it->item.row0 || y/4>it->item.row1) continue;
        const auto& row=fetch(*it,y/4,engine,temp).rows[y%4];
        ++tests;
        const auto j=std::upper_bound(row.begin(),row.end(),x,[](int a,auto b){return a<b.x;});
        const int n=j==row.begin() ? 0 : (j-1)->sum;
        if (it->odd ? n%2!=0 : n!=0) {
          labels[k]=it->owner;
          ++claims; zero+=!it->owner;
          break; // zero is a covering owner too
        }
      }
    }
    scratch=std::max(scratch,sizeof(pool)+sizeof(engine)+sizeof(temp)+bytes(temp.pieces));
    return labels;
  }
  size_t report() const {
    size_t n=sizeof(*this)+bytes(layers);
    for (const auto& l:layers) {
      n+=bytes(l.item.segs)+bytes(l.item.bucket)+bytes(l.item.bucket_off)+bytes(l.strips);
      for (const auto& s:l.strips) for (const auto& r:s.rows) n+=bytes(r);
    }
    std::cout<<"panOpening flattened="<<layers.size()<<" segments="<<segments<<" links="<<links
             <<" prepared="<<prepared<<" pieces="<<pieces<<" crossings="<<crossings
             <<" tests="<<tests<<" claimed="<<claims<<" claimed_zero="<<zero
             <<" retained_B="<<n<<" scratch_B="<<scratch<<'\n';
    return n;
  }
};
} // namespace pan_trial
