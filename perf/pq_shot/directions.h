// Alternative to slab packets: compile the exact order of sample projections
// as a function of edge direction. Change points are pairwise pattern slopes.
struct Ratio { I x,y; };
static bool less_s(Ratio a,Ratio b){return a.x*b.y<b.x*a.y;}
struct Direction {
  array<unsigned char,64> order;
  array<L,65> prefix{};
};
struct Directions {
  vector<Ratio> knots;
  vector<Direction> table;
  L orderCompares=0,lookups=0;
  Directions() {
    for(int j=0;j<64;++j) for(int k=0;k<j;++k)
      knots.push_back({8*(xs[j]-xs[k]),sy(j)-sy(k)});
    sort(knots.begin(),knots.end(),less_s);
    knots.erase(unique(knots.begin(),knots.end(),[](Ratio a,Ratio b){return a.x*b.y==b.x*a.y;}),knots.end());
    for(size_t i=0;i<=knots.size();++i) {
      Ratio d=i?knots[i-1]:Ratio{-1024,1};
      Direction t;
      iota(t.order.begin(),t.order.end(),0);
      auto score=[&](U j){return d.x*sy(j)-8*xs[j]*d.y;};
      sort(t.order.begin(),t.order.end(),[&](U a,U b){
        ++orderCompares;
        return pair(score(a),a)<pair(score(b),b);
      });
      for(int k=0;k<64;++k) t.prefix[k+1]=t.prefix[k]|(L(1)<<t.order[k]);
      table.push_back(t);
    }
  }
  uint16_t locate(Line l) {
    I dx=l.b.x-l.a.x,dy=l.b.y-l.a.y;
    if(!dy) return 0;
    if(dy<0){dy=-dy;dx=-dx;}
    auto pos=upper_bound(knots.begin(),knots.end(),Ratio{dx,dy},
      [&](Ratio a,Ratio b){ ++lookups; return less_s(a,b); });
    return uint16_t(pos-knots.begin());
  }
};
struct Rank {
  L rowEdges=0,direct=0,ranked=0,projections=0,tests=0,queries=0,accepted=0,fallbackTests=0;
  void query(Bundle& out,const EdgeRef& e,const Direction& t,Transform m,L lanes,int y) {
    ++rowEdges;
    auto [a,b]=e.l;
    int sign=a.y<b.y?1:-1;
    if(sign<0) swap(a,b);
    auto lower=[&](I v) {
      int k=clamp(down(v,16*den),0,64);
      return k+int(k<64 && sy(k)*den<v);
    };
    I top=m.scale*a.y+m.y-I(y)*pixel;
    lanes&=low(lower(m.scale*b.y+m.y-I(y)*pixel))&~low(lower(top));
    if(!lanes) return;
    ++accepted;
    I dy=b.y-a.y,dx=b.x-a.x;
    Exact base=Exact(m.x+m.scale*a.x)*dy-Exact(top)*dx;
    Exact unit=Exact(pixel)*dy;
    auto cross=[&](int k) {
      ++projections;
      U j=t.order[k]; return base+Exact(den)*(dx*sy(j)-8*xs[j]*dy);
    };
    auto col=[&](Exact b){return b<=0?0:b>=out.w*unit?out.w:int((b+unit-1)/unit);};
    int first=col(cross(0)),last=col(cross(63));
    assert(last>=first);
    // Refuse if the worst-case binary-search cost exceeds direct enumeration.
    if(7*(last-first)+2>=popcount(lanes)) {
      ++direct;
      fallbackTests+=popcount(lanes);
      out.all(e,m,lanes,y);
      return;
    }
    ++ranked;
    for(int x=first;x<last && lanes;++x) {
      ++queries;
      int l=0,r=64;
      while(l<r) {
        ++tests;
        int k=(l+r)/2;
        if(cross(k)<=unit*x) l=k+1;
        else r=k;
      }
      out.push(x,e.d,sign,lanes&t.prefix[l]);
      lanes&=~t.prefix[l];
    }
    out.push(last,e.d,sign,lanes);
  }
};
