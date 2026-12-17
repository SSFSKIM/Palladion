// Frozen geometry, affine camera on x. Bake signed jumps of *resolved*
// colour on sample rows, then transport visibility rather than pixels.
#define LATTICE_STUDY
#include "actors.cpp"
#include <set>
namespace cam {
constexpr int Q=1024;
using Vec=array<int,3>;
using Total=array<I,3>;
struct Camera {
  I a,b,t; // X'=(a X + b (Y-mid) + t)/Q, Y'=Y. Grid units.
  const char* name;
  int shiftY=0; // apply before X, geometry and carriers shifted by caller
};
struct EdgeData {Line l;U draw;};
struct Piece {U id;L lanes;};
struct Source {
  int w,h;
  int grid=1; // units per original snapped grid interval in fresh geometry
  Snapshot snap;
  vector<bool> odd;
  vector<EdgeData> edges;
#ifdef ATLAS_STUDY
  vector<EdgeData> all;
#endif
  vector<vector<Piece>> bands;
  L incidence=0;
  Source(int width,int height):w(width),h(height),bands(h) {}
  void insert(Line l,U d) {
    auto [a,b]=l;
#ifdef ATLAS_STUDY
    all.push_back({l,d});
#endif
    if(a.y==b.y) return;
    if(a.y>b.y) swap(a,b);
    U id=edges.size();
    edges.push_back({l,d});
    for(int y=max(0,down(a.y,grid*Q));y<h && y*Q*grid<b.y;++y) {
      auto first=[&](int v){
        int k=clamp(down(v,16*grid),0,64);
        return k+int(k<64 && sy(k)*grid<v);
      };
      L m=low(first(b.y-y*Q*grid))&~low(first(a.y-y*Q*grid));
      if(m) { bands[y].push_back({id,m});++incidence; }
    }
  }
  void prepare(const List& l,U frame) {
    Stats st;
    vector<Line> lines;
    Sweep sweep(w,h,st);sweep.capture=&lines;
    snap.bg=paint(l.h.bg,1,false).c;
    for(auto d:l.draws) {
      U id=odd.size();
      auto g=l.groups.at(frame*l.h.ng+d.group);
      auto p=paint(l.inks.at(d.paint).rgba,g.alpha*d.alpha,false);
      odd.push_back(d.rule);snap.ink.push_back(p);
#ifdef OCCLUSION_STUDY
      // A positive source alpha can round to zero in the colour model.
      if(!(l.inks.at(d.paint).rgba>>24) || !(g.alpha*d.alpha>0)) continue;
#else
      if(!p.a) continue;
#endif
      lines.clear();sweep.flatten(l,d,g.m);
      for(auto l:lines) insert(l,id);
    }
  }
};
struct Work {
  bool unanimous=false;
  L edgeRows=0,cross=0,tests=0,direct=0,records=0,sorts=0,blends=0,intervals=0,visits=0;
};
struct Crossing {
  I num;int dy;U id,slot;
};
static bool equal(const Crossing& a,const Crossing& b) {
  return Exact(a.num)*b.dy==Exact(b.num)*a.dy;
}
struct Jump {U id;Vec delta;L lanes;};
struct Film {
  int w,h;
  RGB bg;
  vector<Line> lines;
  vector<vector<Jump>> rows;
  L jumps=0,visible=0,changes=0,peak=0,capacity=0;
  Work c;
  explicit Film(const Source& s):w(s.w),h(s.h),bg(s.snap.bg),rows(h) {
    vector<U> compact(s.edges.size(),UINT32_MAX);
    vector<int> winding(s.odd.size());
    vector<Crossing> events[64];
    set<U> live;
    for(int y=0;y<h;++y) {
      auto& out=rows[y];
      auto& band=s.bands[y];
      vector<int> last(band.size(),-1);
      for(U i=0;i<band.size();++i) {
        auto [id,bits]=band[i];
        auto [a,b]=s.edges[id].l;
        if(a.y>b.y) swap(a,b);
        int dy=b.y-a.y;
        while(bits) {
          int k=countr_zero(bits);bits&=bits-1;
          int v=y*Q+sy(k);
          assert(a.y<=v && v<b.y);
          I num=I(a.x)*dy+I(v-a.y)*(b.x-a.x);
          events[k].push_back({num,dy,id,i});++c.cross;
        }
      }
      for(int k=0;k<64;++k) {
        auto& v=events[k];
        peak=max<L>(peak,v.size());
        sort(v.begin(),v.end(),[&](auto& a,auto& b){
          ++c.sorts;
          Exact x=Exact(a.num)*b.dy,z=Exact(b.num)*a.dy;
          return x!=z?x<z:a.id<b.id;
        });
        RGB prev=bg;
        for(size_t i=0;i<v.size();) {
          auto start=i;
          do {
            auto [l,d]=s.edges[v[i].id];
            int& n=winding[d];
            auto inside=[&](){return s.odd[d]?(n&1)!=0:n!=0;};
            bool before=inside();
            n+=l.a.y<l.b.y?1:-1;
            if(inside()!=before) {
              ++changes;
              if(before) live.erase(d);else live.insert(d);
            }
            ++i;
          } while(i<v.size() && equal(v[start],v[i]));
          ++c.intervals;
          auto begin=live.begin();
          for(auto r=live.rbegin();r!=live.rend();++r) {
            ++c.visits;
            if(s.snap.ink[*r].a==one) {begin=std::prev(r.base());break;}
          }
          RGB cur=bg;
          for(auto p=begin;p!=live.end();++p) {cur=over(cur,s.snap.ink[*p]);++c.blends;}
          if(cur!=prev) {
            ++visible;
            Vec diff;
            for(int j=0;j<3;++j) diff[j]=int(cur[j])-int(prev[j]);
            // All tied edges stay tied on this sample row. Any one is
            // a valid coordinate carrier, including a hidden contour.
            auto [num,dy,id,slot]=v[start];
            int& idx=last[slot];
            if(idx<0 || out[idx].delta!=diff) {
              idx=int(out.size());++jumps;
              if(compact[id]==UINT32_MAX) {
                compact[id]=U(lines.size());lines.push_back(s.edges[id].l);
              }
              out.push_back({compact[id],diff,0});
            }
            out[idx].lanes|=L(1)<<k;
          }
          prev=cur;
        }
        assert(live.empty() && prev==bg);
        v.clear();
      }
      capacity+=out.capacity()*sizeof(Jump);
    }
    for(int n:winding) assert(!n);
    capacity+=lines.capacity()*sizeof(Line)+rows.capacity()*sizeof(vector<Jump>);
  }
  void report(const Source& s) const {
    cout<<"sourceEdges="<<s.edges.size()<<" edgeRows="<<s.incidence<<" drawn="<<s.odd.size()
        <<" srcB="<<s.edges.size()*20+s.incidence*12+(h+1)*4+s.odd.size()*17
        <<" crossings="<<c.cross<<" sort="<<c.sorts<<" buckets="<<c.intervals
        <<" liveChanges="<<changes<<" suffixTests="<<c.visits<<" blends="<<c.blends
        <<" peakCross="<<peak<<" visible="<<visible<<" jumps="<<jumps<<" usedLines="<<lines.size()
        <<" filmB="<<lines.size()*16+jumps*24+4*(h+1)+12<<" capacity="<<capacity<<endl;
  }
};
struct Project {
  const Directions& atlas;
  Camera cam;
  int w,mid,grid;
  Work z;
  vector<int> dirs;
  vector<L> buckets;
  vector<int> touched;
  L lookups=0,assigned=0;
  Project(const Directions& a,Camera m,int width,int height,size_t count,int unit=1)
    :atlas(a),cam(m),w(width),mid(height*Q*unit/2),grid(unit),dirs(count,-1),buckets(w+1){}
  template<class Emit> void scatter(Line l,U id,L bits,int y,Emit emit) {
    ++z.edgeRows;z.cross+=popcount(bits);
    auto [a,b]=l;
    if(a.y>b.y) swap(a,b);
    I dy=b.y-a.y,dx=cam.a*(b.x-a.x)+cam.b*dy;
    I left=cam.a*a.x+cam.b*(a.y-mid)+cam.t;
    I base=left*dy+I(y*Q*grid-a.y)*dx;
    I unit=I(Q)*Q*dy*grid;
    auto p=[&](int k) {return base+grid*(sy(k)*dx-8*I(xs[k])*Q*dy);};
    auto col=[&](I v) {return v<0?0:v>=w*unit?w:1+int(v/unit);};
    auto send=[&](int x,L m){if(m){++z.records;emit(x,m);}};
    if(popcount(bits)>3) {
      int& j=dirs[id];
      if(j<0) {
        ++assigned;
        j=upper_bound(atlas.knots.begin(),atlas.knots.end(),Ratio{dx,Q*dy},
          [&](Ratio a,Ratio b){ ++lookups;return less_s(a,b); })-atlas.knots.begin();
      }
      auto& t=atlas.table[j];
      int lo=col(p(t.order[0])),hi=col(p(t.order[63]));
      z.tests+=2;
      assert(lo<=hi);
      if(7*(hi-lo)+2<popcount(bits)) {
        for(int x=lo;x<hi && bits;++x) {
          int l=0,r=64;
          while(l<r) {
            int m=(l+r)/2;++z.tests;
            if(p(t.order[m])<I(x)*unit) l=m+1;else r=m;
          }
          send(x,bits&t.prefix[l]);bits&=~t.prefix[l];
        }
        send(hi,bits);return;
      }
    }
    touched.clear();
    while(bits) {
      int k=countr_zero(bits);bits&=bits-1;++z.direct;
      int x=col(p(k));
      if(!buckets[x]) touched.push_back(x);
      buckets[x]|=L(1)<<k;
    }
    for(int x:touched) {send(x,buckets[x]);buckets[x]=0;}
  }
  void report(const char* label) {
    cout<<" "<<label<<"="<<z.edgeRows<<"/"<<z.cross<<"/"<<z.tests<<"/"<<z.direct
        <<"/"<<z.records<<"/"<<assigned<<"/"<<lookups;
  }
};
static Sums compose(const Snapshot& s,const Active& live,Work& c) {
  struct Item {RGB rgb;L bits;};
  Item parts[64]={{s.bg,full}};
  int n=1;
  auto first=live.begin();
  for(auto it=live.rbegin();it!=live.rend();++it) {
    ++c.visits;
    if(it->second==full && s.ink[it->first].a==one) {first=std::prev(it.base());break;}
  }
  for(auto it=first;it!=live.end();++it) {
    auto [d,mask]=*it;
    int end=n;
    for(int k=0;k<end;++k) {
      auto [color,bits]=parts[k];
      if(!(mask&bits)) continue;
      if(bits&~mask) {assert(n<64);parts[n++]={color,bits&~mask};}
      parts[k]={over(color,s.ink[d]),mask&bits};
      ++c.blends;
    }
  }
  Sums sum{};
  c.unanimous=true;
  for(int k=1;k<n;++k) c.unanimous&=parts[k].rgb==parts[0].rgb;
  for(int k=0;k<n;++k) for(int j=0;j<3;++j)
    sum[j]+=L(popcount(parts[k].bits))*parts[k].rgb[j];
  return sum;
}
struct Fresh {
  const Source& s;
  Project proj;
  vector<vector<Change>> at;
  vector<array<int,64>> winding;
  vector<L> masks;
  vector<Sums> row;
  vector<uint8_t> same;
  Fresh(const Source& source,const Directions& atlas,Camera m)
      :s(source),proj(atlas,m,s.w,s.h,s.edges.size(),s.grid),at(s.w+1),
       winding(s.odd.size()),masks(s.odd.size()),row(s.w),same(s.w){}
  void run(int y) {
    for(auto [id,bits]:s.bands[y]) {
      auto [l,d]=s.edges[id];
      int dir=l.a.y<l.b.y?1:-1;
      L covered=0;
      proj.scatter(l,id,bits,y,[&](int x,L lanes){
        assert(!(lanes&covered));covered|=lanes;
        // Independent control transforms both endpoints first and tests
        // the exact side at adjacent columns, not the projection table.
        auto a=l.a,b=l.b;
        if(dir<0) swap(a,b);
        auto mapX=[&](Edge q)->I {
          return proj.cam.a*q.x+proj.cam.b*(q.y-proj.mid)+proj.cam.t;
        };
        for(L v=lanes;v;v&=v-1) {
          int k=countr_zero(v),yy=s.grid*(y*Q+sy(k));
          assert(a.y<=yy && yy<b.y);
          Exact pos=Exact(mapX(a))*(b.y-yy)+Exact(mapX(b))*(yy-a.y);
          auto right=[&](int j){return Exact(j*Q+8*xs[k])*s.grid*Q*(b.y-a.y)>pos;};
          assert((x==0 || !right(x-1)) && (x==s.w || right(x)));
        }
        at[x].push_back({d,x,dir,lanes});
      });
      assert(bits==covered);
    }
    Active live;
    int last=0;
    for(int x=0;x<=s.w;++x) {
      if(at[x].empty() && x!=s.w) continue;
      if(last!=x) {
        auto v=compose(s.snap,live,proj.z);
        fill(row.begin()+last,row.begin()+x,v);
        fill(same.begin()+last,same.begin()+x,proj.z.unanimous);
        ++proj.z.intervals;
      }
      for(auto [d,col,dir,v]:at[x]) {
        while(v) {
          int k=countr_zero(v);L bit=L(1)<<k;v&=v-1;
          int n=(winding[d][k]+=dir);
          if(s.odd[d]?(n&1):n) masks[d]|=bit;else masks[d]&=~bit;
        }
        if(masks[d]) live[d]=masks[d];else live.erase(d);
      }
      at[x].clear();last=x;
    }
    assert(live.empty());
  }
};
struct Diff {
  L changed=0,gt1=0,gt4=0;
  int peak=0;
  void add(U a,U b) {
    int d=0;
    for(int j=0;j<3;++j) d=max(d,abs(int((a>>(j*8))&255)-int((b>>(j*8))&255)));
    changed+=d!=0;gt1+=d>1;gt4+=d>4;peak=max(peak,d);
  }
  void show(const char* what) const {cout<<" "<<what<<"="<<changed<<"/"<<gt1<<"/"<<gt4<<"/"<<peak;}
};
struct Metrics {
  Diff here,near,linear;
  L interior=0,edge=0,aligned=0;
  vector<bool> tiles;
  Metrics(int w,int h):tiles(((w+15)/16)*((h+15)/16)){}
  void pixel(const Pixels& base,int w,int y,int x,U out,const Project& p) {
    auto get=[&](int i){return base[y*w+i];};
    here.add(out,get(x));
    if(out!=get(x)) tiles[(y/16)*((w+15)/16)+x/16]=true;
    auto m=p.cam;
    // Inverse warp of pixel centres, linear filtering in encoded values.
    I n=I(x*Q+512)*Q-m.b*(y*Q+512-p.mid)-m.t-512*m.a;
    I den=m.a*Q;
    int i=down(n,den);
    I f=n-I(i)*den;
    if(i<0 || i+bool(f)>=w || (m.shiftY && !y)) {++edge;return;}
    ++interior;
    auto a=get(i),b=get(i+bool(f));
    U z=0xff000000u;
    auto top=[&](int k){return base[(y-int(m.shiftY!=0))*w+k];};
    U c=top(i),d=top(i+bool(f));
    for(int j=0;j<24;j+=8) {
      auto blend=[&](U u,U v){return (den-f)*((u>>j)&255)+f*((v>>j)&255);};
      I value=blend(a,b)*(Q-m.shiftY)+blend(c,d)*m.shiftY;
      z|=U((value+den*Q/2)/(den*Q))<<j;
    }
    near.add(out,m.shiftY*2>Q?(f*2>=den?d:c):(f*2>=den?b:a));linear.add(out,z);
    if(!m.shiftY && !f && m.a==Q && m.b==0) {assert(a==out);++aligned;}
  }
};
static Pixels render(const Source& s,const auto& film,const Directions& atlas,Camera cam,const Pixels& base) {
  Project emit(atlas,cam,s.w,s.h,film.lines.size(),s.grid);
  Fresh fresh(s,atlas,cam);
  Metrics stats(s.w,s.h);
  Pixels out(s.w*s.h);
  vector<Total> delta(s.w+1);
  L runs=0;
  for(int y=0;y<s.h;++y) {
    fresh.run(y);
    fill(delta.begin(),delta.end(),Total{});
    for(auto [id,d,bits]:film.rows[y]) {
      emit.scatter(film.lines[id],id,bits,y,[&](int x,L lanes){
        for(int j=0;j<3;++j) delta[x][j]+=I(popcount(lanes))*d[j];
      });
    }
    Total sum{};
    for(int j=0;j<3;++j) sum[j]=64*I(film.bg[j]);
    for(int x=0;x<=s.w;++x) {
      Sums exact{};
      for(int j=0;j<3;++j) {
        sum[j]+=delta[x][j];assert(0<=sum[j] && sum[j]<=64*I(one));
        exact[j]=sum[j];
      }
      if(x==s.w) {
        for(int j=0;j<3;++j) assert(exact[j]==64*L(s.snap.bg[j]));
        break;
      }
      assert(exact==fresh.row[x]);
      U result=pack(exact);
      out[y*s.w+x]=result;
      runs+=x==0 || result!=out[y*s.w+x-1];
      if(!base.empty()) stats.pixel(base,s.w,y,x,result,emit);
    }
  }
  cout<<"camera="<<cam.name;
  fresh.proj.report("fresh");emit.report("jump");
  cout<<" suffix="<<fresh.proj.z.visits<<" blends="<<fresh.proj.z.blends
      <<" intervals="<<fresh.proj.z.intervals<<" packedRuns="<<runs<<" outputB="<<out.size()*4;
  if(!base.empty()) {
    stats.here.show("fixed");
    cout<<" dirty16="<<count(stats.tiles.begin(),stats.tiles.end(),true)<<"/"<<stats.tiles.size()
        <<" interior="<<stats.interior<<" new="<<stats.edge<<" scrollExact="<<stats.aligned;
    stats.near.show("near");stats.linear.show("linear");
  }
  cout<<endl;
  return out;
}
#ifndef ATLAS_STUDY
static void study(const Source& s,const char* label,bool tiny=false) {
  cout<<"study="<<label<<" w="<<s.w<<" h="<<s.h<<endl;
  Directions atlas;
  Film film(s);film.report(s);
  auto base=render(s,film,atlas,{Q,0,0,"identity"},{});
  if(tiny) {
    auto out=render(s,film,atlas,{Q,0,1*Q,"oneGrid"},base);
    assert(out!=base);
    cout<<"tie="<<int(base[2]&255)<<"->"<<int(out[2]&255)<<endl;
    return;
  }
  auto scroll=render(s,film,atlas,{Q,0,37*Q*Q,"pan37"},base);
  auto half=render(s,film,atlas,{Q,0,37*Q*Q+512*Q,"pan37.5"},base);
  auto shear=render(s,film,atlas,{1152,-97,-I(s.w)*64*Q+381*Q,"shear"},base);
  auto sub=render(s,film,atlas,{Q,0,1*Q,"oneGrid"},base);
  assert(scroll!=half && shear!=base && sub!=base);
}
} // namespace cam
int main(int argc,char** argv) {
  assert(argc==3);
  {
    cam::Source s(5,1);
    s.odd={false};s.snap.bg={};s.snap.ink={paint(0xffffffff,1,false)};
    // Lane 8 has x=384. Moving a white half-plane's left edge from
    // 383 to 384 takes that point away under strict winding.
    for(int x:{2*1024+383,6*1024}) {
      Line l{{x,-10},{x,1040}};
      if(x>5*1024) swap(l.a,l.b);
      s.insert(l,0);
    }
    cam::study(s,"tie",true);
  }
  for(int arg:{1,2}) {
    List l(argv[arg]);
    cam::Source s(1920,1080);
    s.prepare(l,51);
    cam::study(s,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#else
} // namespace cam
#endif
