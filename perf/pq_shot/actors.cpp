// Actor-space transfer strips, sampled on a moving screen grid.
// Independent from the per-position snapped geometry of shot.cpp.
#define FINITE_STUDY
#ifndef FRONT_STUDY
#include "shot.cpp"
#endif
#include <unordered_map>
using I=int64_t;
using Exact=__int128;
constexpr I den=1<<20, pixel=den*1024;
constexpr int band=1024; // object coordinates 1/1024
constexpr int xs[64]={11,109,61,125,85,41,31,67,48,79,99,21,9,117,91,33,
   45,63,1,101,119,73,27,87,112,55,43,23,107,71,83,13,
   47,123,103,5,29,89,69,53,16,105,75,35,57,127,93,3,
   15,77,37,115,51,95,25,111,80,59,65,7,121,19,97,39};
static int sy(int k){return 16*k+(k%16==8?0:8);}
static int down(I a,I b) { return int(a/b-(a%b<0)); }
static L low(int n) { return n==64?full:(L(1)<<n)-1; }
struct EdgeRef { Line l; U d; };
struct Slice { int lo,hi; U index; };
struct Delta { U draw; int direction; };
struct Packet { int lo,hi; U start,end,from,to; };
struct Strip {
  vector<Slice> pieces;
  vector<Packet> ranges;
  vector<Delta> net;
};
struct Build {
  L edges=0, copies=0, packets=0, singles=0, delta=0, strips=0, sorts=0;
  L controlB=0, programB=0;
};
struct Actor {
  U group;
  vector<EdgeRef> edges;
  vector<uint16_t> rank;
  map<int,Strip> strips;
  explicit Actor(U g):group(g){}
  void add(Line l,U draw) {
    U index=edges.size();
    edges.push_back({l,draw});
    auto [a,b]=l; if(a.y>b.y) swap(a,b);
    for(int j=down(a.y,band);j<=down(b.y,band);++j) {
      int start=max(j*band,a.y),end=min((j+1)*band,b.y);
      int lo=min(a.x,b.x),hi=max(a.x,b.x);
      if(a.y!=b.y) {
        auto x=[&](I y) {return a.x+down((y-a.y)*(b.x-a.x),b.y-a.y);};
        int left=x(start),right=x(end);
        lo=min(left,right); hi=max(left,right)+1; // enclosure, integer units
      }
      strips[j].pieces.push_back({lo,hi,index});
    }
  }
  void assemble(Build& c) {
    c.edges+=edges.size();
    for(auto& [j,s]:strips) {
      auto& v=s.pieces;
      ++c.strips; c.copies+=v.size(); c.sorts+=v.size()*bit_width(v.size());
      sort(v.begin(),v.end(),[](auto a,auto b){return a.lo<b.lo;});
      for(U begin=0;begin<v.size();) {
        int hi=v[begin].hi;
        U end=begin+1;
        while(end<v.size() && v[end].lo<=hi) { hi=max(hi,v[end].hi); ++end; }
        // Entire contours may move through this slab, but a vertex in the
        // slab joins its two incident edges into one connected packet. Their
        // changes in signed crossing therefore cancel at that vertex.
        map<U,int> acc;
        for(U k=begin;k<end;++k) {
          auto [l,d]=edges[v[k].index];
          acc[d]+=int(l.a.y<=j*band)-int(l.b.y<=j*band);
        }
        U first=s.net.size();
        for(auto [d,count]:acc) if(count) s.net.push_back({d,count});
        s.ranges.push_back({v[begin].lo,hi,begin,end,first,U(s.net.size())});
        ++c.packets; c.singles+=end==begin+1; c.delta+=s.net.size()-first;
        begin=end;
      }
    }
  }
};
struct Transform {
  I scale,x,y;
  Transform(Matrix m,int w,bool edit) {
    assert(m.a==m.d && m.a>0 && m.b==0 && m.c==0);
    double r=w/1920.;
    scale=llround(r*m.a*den);
    x=llround((m.e+(edit?38.375:0.))*r*pixel);
    y=llround((m.f+(edit?-14.625:0.))*r*pixel);
    assert(scale>0);
  }
};
struct Change {
  U draw; int x,dir; L lanes;
};
struct CrossingCost {
  L probes=0, found=0, packets=0, edges=0, laneTests=0, crossings=0;
  L records=0, residual=0, skipped=0, active=0, stable=0, same=0;
};
struct Bundle {
  vector<Change> list;
  CrossingCost c;
  int w;
  vector<L> buckets;
  vector<int> touched;
  explicit Bundle(int width):w(width),buckets(w+1){}
  void push(int x,U d,int dir,L mask) {
    if(!mask) return;
    list.push_back({d,clamp(x,0,w),dir,mask}); ++c.records;
  }
  void all(const EdgeRef& E,Transform m,L bits,int y) {
    ++c.edges;
    auto [l,d]=E;
    auto [a,b]=l;
    int sign=a.y<b.y?1:-1;
    if(a.y==b.y) return;
    if(sign<0) swap(a,b);
    I top=m.y+m.scale*a.y,bot=m.y+m.scale*b.y;
    I y0=I(y)*pixel;
    // Reject range of whole lanes before any exact intersection.
    int lo=clamp(down(top-y0,16*den),0,64),hi=clamp(down(bot-y0+16*den-1,16*den),0,64);
    bits&=low(hi)&~low(lo);
    I dy=b.y-a.y,dx=b.x-a.x;
    c.laneTests+=popcount(bits);
    touched.clear();
    while(bits) {
      int k=countr_zero(bits); bits&=bits-1;
      I yy=y0+sy(k)*den;
      if(yy<top || yy>=bot) continue;
      ++c.crossings;
      Exact q=Exact(m.x+m.scale*a.x-xs[k]*8*den)*dy+Exact(yy-top)*dx;
      Exact unit=Exact(pixel)*dy;
      int col=q<=0?0:q>=unit*w?w:int((q+unit-1)/unit);
      if(!buckets[col]) touched.push_back(col);
      buckets[col]|=L(1)<<k;
    }
    for(int col:touched) {
      push(col,d,sign,buckets[col]);
      buckets[col]=0;
    }
  }
};
struct Bound { int x; L left; }; // first covered column is x or x+1
struct Grid {
  L ge[129]={};
  Grid() {
    for(int t=0;t<=128;++t) for(int k=0;k<64;++k) if(xs[k]>=t) ge[t]|=L(1)<<k;
  }
  Bound bound(I p) const {
    int x=down(p,pixel);
    return {x,ge[(p-I(x)*pixel+8*den-1)/(8*den)]};
  }
  void single(Bundle& out,const Actor& a,Slice segment,Transform m,L mask,int y) const {
    auto e=a.edges[segment.index];
    auto [p,q]=e.l;
    int sign=p.y<q.y?1:-1;
    if(sign<0) swap(p,q);
    auto index=[&](int v) {
      I pos=m.y+m.scale*v-I(y)*pixel;
      int k=clamp(down(pos,16*den),0,64);
      if(k<64 && sy(k)*den<pos) ++k;
      return k;
    };
    mask&=low(index(q.y))&~low(index(p.y));
    ++out.c.packets;
    if(!mask) return;
    auto left=bound(m.x+m.scale*segment.lo),right=bound(m.x+m.scale*segment.hi);
    if(left.x==right.x) {
      out.push(left.x,e.d,sign,mask&right.left);
      out.push(left.x+1,e.d,sign,mask&~left.left);
      mask&=left.left&~right.left;
    } else if(left.x+1==right.x) {
      out.push(right.x,e.d,sign,mask&~left.left&right.left);
      mask&=left.left|~right.left;
    }
    if(mask) out.all(e,m,mask,y);
  }
  // Which sample lanes give the same screen column for both endpoints?
  void packet(Bundle& out,const Actor& a,const Strip& s,Packet p,Transform m,L mask,int y) const {
    ++out.c.packets;
    auto left=bound(m.x+m.scale*p.lo),right=bound(m.x+m.scale*p.hi);
    L yes=0;
    auto store=[&](int x,L bits) {
      if(!bits) return;
      yes|=bits;
      for(U i=p.from;i<p.to;++i) out.push(x,s.net[i].draw,s.net[i].direction,bits);
    };
    if(left.x==right.x) {
      store(left.x,mask&right.left); store(left.x+1,mask&~left.left);
    } else if(left.x+1==right.x) store(right.x,mask&~left.left&right.left);
    out.c.stable+=popcount(yes);
    out.c.active+=popcount(mask);
    if(yes==mask) { ++out.c.skipped; return; }
    ++out.c.residual;
    for(U i=p.start;i<p.end;++i) out.all(a.edges[s.pieces[i].index],m,mask&~yes,y);
  }
};
#include "directions.h"
static Grid grid;
struct Compiled {
  Build c;
  Directions atlas;
  vector<Actor> actors;
  Stats flatten;
  explicit Compiled(const List& l) {
    vector<Line> lines;
    Sweep s(1920,1080,flatten);
    s.capture=&lines;
    for(U d=0;d<l.draws.size();++d) {
      Draw draw=l.draws[d];
      if(actors.empty() || actors.back().group!=draw.group) actors.emplace_back(draw.group);
      lines.clear(); s.flatten(l,draw,{1,0,0,1,0,0});
      for(auto line:lines) actors.back().add(line,d);
    }
    for(auto& a:actors) {
      a.assemble(c);
      for(auto e:a.edges) a.rank.push_back(atlas.locate(e.l));
    }
    c.controlB=20*c.edges+4*c.copies+8*c.strips;
    c.programB=c.controlB+24*c.packets+8*c.delta+8*c.strips;
    cout<<"actors="<<actors.size()<<" edges="<<c.edges<<" refs="<<c.copies
        <<" strips="<<c.strips<<" sortScale="<<c.sorts<<" packets="<<c.packets
        <<" single="<<c.singles<<" delta="<<c.delta<<" controlB="<<c.controlB
        <<" fieldB="<<c.programB<<" singleB="<<c.controlB+8*c.copies<<endl;
    cout<<"orders="<<atlas.table.size()<<" tablesB="<<atlas.table.size()*sizeof(Direction)
        <<" buildCmps="<<atlas.orderCompares<<" directionCmps="<<atlas.lookups
        <<" rankB="<<c.controlB+2*c.edges+atlas.table.size()*sizeof(Direction)
        +sizeof(Ratio)*atlas.knots.size()<<endl;
  }
};
// Build sparse per-draw transitions. Validate complete signed winding in each
// lane, not only the final packed code. Derive the fill mask from the fresh arm.
static void compare(Bundle& reference,Bundle& test,const List& list,vector<Event>& result,bool reused=false) {
  auto order=[](Change a,Change b){return tie(a.draw,a.x)<tie(b.draw,b.x);};
  if(!reused) sort(reference.list.begin(),reference.list.end(),order);
  sort(test.list.begin(),test.list.end(),order);
  size_t l=0,r=0;
  auto key=[](const vector<Change>& v,size_t i) {
    return i<v.size()?pair(v[i].draw,v[i].x):pair(UINT32_MAX,0);
  };
  auto accumulate=[](const vector<Change>& v,size_t& i,pair<U,int> at,int* wind) {
    while(i<v.size() && v[i].draw==at.first && v[i].x==at.second) {
      auto z=v[i++];
      for(L b=z.lanes;b;b&=b-1) wind[countr_zero(b)]+=z.dir;
    }
  };
  int wa[64]{},wb[64]{};
  L prev=0;
  while(l<reference.list.size() || r<test.list.size()) {
    auto at=min(key(reference.list,l),key(test.list,r));
    accumulate(reference.list,l,at,wa); accumulate(test.list,r,at,wb);
    L mask=0;
    bool odd=list.draws[at.first].rule;
    for(int k=0;k<64;++k) {
      assert(wa[k]==wb[k]);
      if(odd?(wa[k]&1):wa[k]) mask|=L(1)<<k;
    }
    if(!reused && mask!=prev) result.push_back({at.second,at.first,mask});
    prev=mask;
    if(min(key(reference.list,l),key(test.list,r)).first!=at.first) {
      for(int v:wa) assert(!v);
      assert(!prev);
    }
  }
  test.list.clear();
}
[[maybe_unused]] static void run(const List& l,const Compiled& compiled,int w,U f,bool edit) {
  int h=w*9/16;
  Bundle fresh(w),query(w),single(w),angle(w);
  Rank rank;
  Stats stats;
  Sweep result(w,h,stats);
  Snapshot s;
  s.bg=paint(l.h.bg,1,false).c;
  for(auto& d:l.draws) s.ink.push_back(paint(l.inks[d.paint].rgba,d.alpha,false));
  L setup=0;
  for(int y=0;y<h;++y) {
    for(auto& a:compiled.actors) {
      Group g=l.groups.at(f*l.h.ng+a.group);
      assert(g.alpha==1);
      Transform m(g.m,w,edit);
      // Shared y directory. Compute the 64-stratum range once per slab.
      for(int k=0;k<64;) {
        ++setup;
        int j=down(I(y)*pixel+sy(k)*den-m.y,band*m.scale);
        I stop=m.y+I(j+1)*band*m.scale-I(y)*pixel;
        int end=clamp(down(stop+16*den-1,16*den),k+1,64);
        if(end>k+1 && I(sy(end-1))*den>=stop) --end;
        L mask=low(end)&~low(k);
        auto it=a.strips.find(j);
        if(it!=a.strips.end()) {
          ++fresh.c.found;
          auto& strip=it->second;
          for(auto e:strip.pieces) {
            fresh.all(a.edges[e.index],m,mask,y);
            grid.single(single,a,e,m,mask,y);
            rank.query(angle,a.edges[e.index],compiled.atlas.table[a.rank[e.index]],m,mask,y);
          }
          for(auto p:strip.ranges) grid.packet(query,a,strip,p,m,mask,y);
        }
        k=end;
      }
    }
    compare(fresh,query,l,result.rows[y]);
    compare(fresh,single,l,result.rows[y],true);
    compare(fresh,angle,l,result.rows[y],true);
    fresh.list.clear();
  }
  Pixels pixels(w*h);
  L spans=0;
  Grammar::visit(result,[&](int y,int x,int end,const Active& active){
    ++spans; U word=pack(direct(s,active));
    fill(pixels.begin()+y*w+x,pixels.begin()+y*w+end,word);
  });
  L checksum=0;
  for(U v:pixels) checksum=(checksum^v)*1099511628211ull;
  auto& a=fresh.c; auto& b=query.c;
  cout<<"w="<<w<<" f="<<f<<" pan="<<edit<<" directory="<<setup<<" hit="<<a.found
      <<" packets="<<b.packets<<" skip="<<b.skipped<<" stable="<<b.stable<<"/"<<b.active
      <<" edges="<<a.edges<<"/"<<b.edges<<" tests="<<a.laneTests<<"/"<<b.laneTests
      <<" crosses="<<a.crossings<<"/"<<b.crossings<<" records="<<a.records<<"/"<<b.records
      <<" singleCross="<<single.c.crossings<<" singleRecords="<<single.c.records
      <<" spans="<<spans<<" rgbaB="<<pixels.size()*4<<" checksum="<<checksum<<endl;
  cout<<"rank edges="<<rank.rowEdges<<" nonempty="<<rank.accepted<<" direct="<<rank.direct
      <<" ranked="<<rank.ranked<<" fallback="<<rank.fallbackTests<<" queries="<<rank.queries
      <<" tests="<<rank.tests<<" projections="<<rank.projections<<" records="<<angle.c.records<<endl;
}
#ifndef LATTICE_STUDY
int main(int argc,char** argv) {
  assert(argc==3);
  List art(argv[2]); Compiled field(art);
  run(art,field,1920,51,false);
  run(art,field,320,17,false);
  run(art,field,320,51,true);
  run(art,field,1920,17,false);
  run(art,field,1920,51,true);
  rusage usage{}; getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#endif
