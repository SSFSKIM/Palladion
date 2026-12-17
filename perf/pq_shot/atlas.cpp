// A y-grid visibility compiler. Refine only connected packets whose
// crossing order is not provably invariant over an integer interval.
#define ATLAS_STUDY
#include "camera.cpp"
namespace cam {
struct Range {int lo,hi;U id;};
struct SliceJump {U line;int lo,hi;Vec delta;};
struct Query {
  RGB bg;
  vector<Line> lines;
  vector<vector<Jump>> rows;
  L visits=0,empty=0,active=0;
};
struct Atlas {
  const Source& s;
  vector<int> wind,last;
  vector<U> log,compact;
  vector<Line> lines;
  vector<SliceJump> stream;
  set<U> live;
  RGB cur;
  L examined=0,refs=0,packets=0,sorts=0,order=0,refine=0,undos=0,leaves=0,
    applied=0,blends=0,visible=0,merged=0,peakLog=0,activeMax=0;
#ifdef OCCLUSION_STUDY
#include "shield.h"
#endif
#ifdef ZOOM_STUDY
#include "rational.h"
  static constexpr int continuous=1;
#else
  static constexpr int continuous=0;
#endif
  explicit Atlas(const Source& src,[[maybe_unused]] int mode=0):s(src),wind(s.odd.size()),last(s.all.size(),-1),
        compact(s.all.size(),UINT32_MAX),cur(s.snap.bg) {
#ifdef OCCLUSION_STUDY
    policy=mode;
#endif
    constexpr int height=8*Q;
    int bottom=-Q,top=s.h*Q;
#ifdef AFFINE_STUDY
    // The transformed view may expose arbitrary parts of the plate.
    // An open crop would also create spurious horizontal caps.
    for(auto e:s.all) {
      bottom=min({bottom,e.l.a.y,e.l.b.y});
      top=max({top,e.l.a.y,e.l.b.y});
    }
#endif
    vector<vector<U>> bands((top-bottom+height-1)/height);
    for(U i=0;i<s.all.size();++i) {
      auto [a,b]=s.all[i].l;
      if(a.y>b.y) swap(a,b);
      int end=a.y==b.y?b.y:b.y-1;
      for(int j=max(0,down(a.y-bottom,height));j<int(bands.size()) && j*height+bottom<=end;++j) {
        bands[j].push_back(i);++refs;
      }
    }
    for(int j=0;j<int(bands.size());++j) {
      int y=j*height+bottom;
      split(y,min(top-1,y+height-1),bands[j]);
      assert(live.empty() && cur==s.snap.bg);
      for(U i:log) assert(wind[s.all[i].draw]==0);
      log.clear();
    }
  }
  void change(U id,int mult) {
    auto [l,d]=s.all[id];
    assert(l.a.y!=l.b.y);
    int& v=wind[d];
    auto filled=[&](){return s.odd[d]?(v&1)!=0:v!=0;};
    bool before=filled();
    v+=mult*(l.a.y<l.b.y?1:-1);
    if(before!=filled()) {
      if(before) live.erase(d);else live.insert(d);
    }
  }
  RGB color() {
    auto start=live.begin();
    for(auto it=live.rbegin();it!=live.rend();++it)
      if(s.snap.ink[*it].a==one) {start=std::prev(it.base());break;}
    RGB z=s.snap.bg;
    for(auto it=start;it!=live.end();++it) {z=over(z,s.snap.ink[*it]);++blends;}
    return z;
  }
  static Crossing at(Line l,U id,int y) {
    auto [a,b]=l;
    if(a.y>b.y) swap(a,b);
    I dy=b.y-a.y;
    assert(dy>0);
    return {I(a.x)*dy+I(y-a.y)*(b.x-a.x),int(dy),id,0};
  }
  void record(U id,int lo,int hi,RGB next) {
#ifdef OCCLUSION_STUDY
    winner(id,lo,hi,cur==next);
#endif
    if(cur==next) return;
    ++visible;
    Vec diff;
    for(int k=0;k<3;++k) diff[k]=int(next[k])-int(cur[k]);
    cur=next;
#ifdef ZOOM_STUDY
    if(partial) {
      if(compact[id]==UINT32_MAX) {compact[id]=U(lines.size());lines.push_back(s.all[id].l);}
      pieces.push_back({compact[id],lo,leftCut,rightCut,diff});
      return;
    }
#endif
    int& j=last[id];
    if(j>=0 && stream[j].hi+1==lo && stream[j].delta==diff) {
      stream[j].hi=hi;++merged;return;
    }
    auto& u=compact[id];
    if(u==UINT32_MAX) {u=U(lines.size());lines.push_back(s.all[id].l);}
    j=int(stream.size());stream.push_back({u,lo,hi,diff});
  }
  void split(int lo,int hi,const vector<U>& ids) {
    assert(lo<=hi);
    vector<Range> v;
    for(U i:ids) {
      ++examined;
      auto l=s.all[i].l;
      auto [a,b]=l;
      if(a.y>b.y) swap(a,b);
      if(a.y==b.y) {
        // Horizontal links are required across an interior vertex,
        // but never contribute a ray crossing at the lower endpoint.
        if(lo<a.y && a.y<=hi) v.push_back({min(a.x,b.x),max(a.x,b.x),i});
      } else if(a.y<=hi && b.y>lo) {
        auto x=[&](int y){auto p=at(l,i,y);return down(p.num,p.dy);};
        int x0=x(max(lo,a.y)),x1=x(min(hi+continuous,b.y));
        v.push_back({min(x0,x1),max(x0,x1),i});
      }
    }
    activeMax=max<L>(activeMax,v.size());
    sort(v.begin(),v.end(),[&](auto a,auto b){ ++sorts;return a.lo<b.lo; });
    vector<Crossing> group;
    vector<U> sub;
    for(size_t i=0;i<v.size();) {
      size_t j=i+1;
      int high=v[i].hi;
      while(j<v.size() && v[j].lo<=high) {high=max(high,v[j].hi);++j;}
      ++packets;
#ifdef OCCLUSION_STUDY
      if(policy && shield(v,i,j,lo)) { i=j;continue; }
#endif
      group.clear();
      bool stable=true;
      for(size_t k=i;k<j;++k) {
        U u=v[k].id;
        auto l=s.all[u].l;
        if(min(l.a.y,l.b.y)>lo || max(l.a.y,l.b.y)<=hi) {stable=false;break;}
        group.push_back(at(l,u,lo));
      }
#ifdef ZOOM_STUDY
      if(stable) stable=certify(group,hi+1);
      if(stable) {++leaves;walk(group,lo,hi);}
      else if(lo==hi) {resolveUnit(group,lo);}
      else {
#else
      if(stable) {
        sort(group.begin(),group.end(),[&](auto a,auto b){
          ++sorts;
          Exact x=Exact(a.num)*b.dy,y=Exact(b.num)*a.dy;
          return x==y?a.id<b.id:x<y;
        });
        for(size_t k=1;k<group.size() && hi!=lo;++k) {
          ++order;
          auto a=group[k-1],b=group[k];
          auto x=at(s.all[a.id].l,a.id,hi),y=at(s.all[b.id].l,b.id,hi);
          if(Exact(x.num)*y.dy>Exact(y.num)*x.dy || equal(a,b)!=equal(x,y)) {stable=false;break;}
        }
      }
      if(stable) {
        ++leaves;
        for(size_t k=0;k<group.size();) {
          size_t begin=k;
          do {
            U u=group[k++].id;
            change(u,1);log.push_back(u);++applied;
          } while(k<group.size() && equal(group[begin],group[k]));
          record(group[begin].id,lo,hi,color());
        }
        peakLog=max<L>(peakLog,log.size());
      } else {
#endif
        assert(lo<hi);
        ++refine;
        sub.clear();
        for(size_t k=i;k<j;++k) sub.push_back(v[k].id);
        size_t saved=log.size();
        RGB initial=cur;
#ifdef OCCLUSION_STUDY
        U initialPick=pick;
#endif
        int mid=lo+(hi-lo)/2;
        split(lo,mid,sub);
        RGB expected=cur;
#ifdef OCCLUSION_STUDY
        U expectedPick=pick;
        pick=initialPick;
#endif
        while(log.size()>saved) {change(log.back(),-1);log.pop_back();++undos;}
        cur=initial;
        split(mid+1,hi,sub);
        assert(cur==expected);
#ifdef OCCLUSION_STUDY
        assert(pick==expectedPick);
#endif
      }
      i=j;
    }
  }
  Query place(int shift) const {
    assert(shift>=0 && shift<=Q);
    Query f{s.snap.bg,lines,vector<vector<Jump>>(s.h)};
    for(auto& [a,b]:f.lines) {a.y+=shift;b.y+=shift;}
    for(auto [id,lo,hi,d]:stream) {
      lo+=shift;hi+=shift;
      for(int y=max(0,down(lo,Q));y<s.h && y*Q<=hi;++y) {
        ++f.visits;
        auto first=[&](int v){
          int k=clamp(down(v,16),0,64);
          return k+int(k<64 && sy(k)<v);
        };
        L bits=low(first(hi+1-y*Q))&~low(first(lo-y*Q));
        if(!bits) {++f.empty;continue;}
        f.rows[y].push_back({id,d,bits});++f.active;
      }
    }
    return f;
  }
  void report() const {
    cout<<"edges="<<s.all.size()<<" bandRefs="<<refs<<" visits="<<examined<<" packets="<<packets
        <<" sort="<<sorts<<" order="<<order<<" refine="<<refine<<" undo="<<undos
        <<" leaves="<<leaves<<" applied="<<applied<<" blends="<<blends<<" visible="<<visible
        <<" merged="<<merged<<" spans="<<stream.size()<<" carriers="<<lines.size()
        <<" peakLog="<<peakLog<<" peakPacketInput="<<activeMax
        <<" bytes="<<stream.size()*sizeof(SliceJump)+lines.size()*sizeof(Line)+sizeof(RGB)
        <<" capacity="<<stream.capacity()*sizeof(SliceJump)+lines.capacity()*sizeof(Line)<<endl;
  }
};
#ifndef OCCLUSION_STUDY
static void test(const Source& s,const char* name,bool stress=false) {
  cout<<"study="<<name<<" w="<<s.w<<" h="<<s.h<<endl;
  Atlas a(s);a.report();
  Directions atlas;
  auto view=[&](Camera m,const Pixels& base){
    Source moved(s.w,s.h);
    moved.odd=s.odd;moved.snap=s.snap;
    for(auto [l,d]:s.all) {
      l.a.y+=m.shiftY;l.b.y+=m.shiftY;
      moved.insert(l,d);
    }
    auto f=a.place(m.shiftY);
    cout<<"placement shift="<<m.shiftY<<" visits="<<f.visits<<" empty="<<f.empty
        <<" active="<<f.active<<" srcRefs="<<moved.incidence<<endl;
    return render(moved,f,atlas,m,base);
  };
  auto base=view({Q,0,0,"base",0},{});
  if(stress) {
    auto out=view({Q,0,0,"verticalTie",1},base);
    assert(out!=base);
    for(int y=0;y<s.h;y+=16) for(int x=0;x<s.w;x+=16)
      assert(base[y*s.w+x]!=out[y*s.w+x]);
    return;
  }
  auto q=view({1152,-97,-I(s.w)*64*Q+381*Q,"affine",779},base);
  auto r=view({Q,0,0,"verticalTie",1},base);
  auto p=view({Q,0,512*Q,"halfBoth",512},base);
  assert(q!=base && r!=base && p!=base);
}
static void rectangle(Source& s,int l,int t,int r,int b) {
  Edge p[]={{l,t},{r,t},{r,b},{l,b},{l,t}};
  for(int i=0;i<4;++i) s.insert({p[i],p[i+1]},0);
}
} // namespace cam
int main(int argc,char** argv) {
  assert(argc==3);
  cam::Source s(1920,1080);s.snap.bg={};
  s.odd={false};s.snap.ink={paint(0xffffffff,1,false)};
  for(int y=0;y<s.h;y+=16)
    cam::rectangle(s,-1,y*1024+127,s.w*1024+1,y*1024+128);
  cam::test(s,"allTiles",true);
  for(int arg:{1,2}) {
    cam::Source draw(1920,1080);
    draw.prepare(List(argv[arg]),51);
    cam::test(draw,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#else
} // namespace cam
#endif
