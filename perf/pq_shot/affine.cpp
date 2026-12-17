// Complete a scalar horizontal derivative into a directed planar field.
// Positions are rational, jumps are signed Q24, and all transforms are
// applied to the original carriers, not rounded endpoints of subsegments.
#define AFFINE_STUDY
#define ZOOM_STUDY
#define OCCLUSION_STUDY
#include "atlas.cpp"
namespace cam {
struct Coord {
  int whole;
  I n,d;
  bool operator<(Coord b) const {
    return whole!=b.whole?whole<b.whole:Exact(n)*b.d<Exact(b.n)*d;
  }
  bool operator==(Coord b) const {return whole==b.whole && Exact(n)*b.d==Exact(b.n)*d;}
};
struct Arc {
  U id;
  int lo,hi;
  Vec delta;
};
struct Vertex {
  Coord x;
  int y;
  Vec flux;
};
struct Planar {
  RGB bg;
  vector<Line> lines;
  vector<Arc> arcs;
  vector<Coord> fractions;
  size_t vertical=0;
  L fractionQueries=0,orderTests=0,vertexTests=0,endpoints=0,joined=0;
  Coord get(int tok) const {return tok%2==0?Coord{tok/2,0,1}:fractions.at(tok/2);}
  static int integer(int v) {assert(abs(I(v))<INT32_MAX/2);return 2*v;}
  explicit Planar(const Atlas& a):bg(a.s.snap.bg),lines(a.lines) {
    for(auto& l:lines) {
      if(l.a.y>l.b.y) swap(l.a,l.b);
      assert(l.a.y<l.b.y);
    }
    map<Coord,int> ids;
    auto intern=[&](Coord p) {
      if(!p.n) return integer(p.whole);
      if(p.n==p.d) return integer(p.whole+1);
      assert(0<p.n && p.n<p.d);
      ++fractionQueries;
      auto [it,added]=ids.emplace(p,2*int(ids.size())+1);
      if(added) fractions.push_back(p);
      return it->second;
    };
    arcs.reserve(a.stream.size()+a.pieces.size());
    for(auto j:a.stream) arcs.push_back({j.line,integer(j.lo),integer(j.hi+1),j.delta});
    for(auto j:a.pieces) {
      auto id=[&](Atlas::Cut t){return intern({j.y,t.n,t.d});};
      arcs.push_back({j.id,id(j.lo),id(j.hi),j.delta});
    }
    sort(arcs.begin(),arcs.end(),[&](const auto& p,const auto& q) {
      ++orderTests;
      return p.id!=q.id?p.id<q.id:get(p.lo)<get(q.lo);
    });
    size_t count=0;
    for(auto r:arcs) {
      if(count && arcs[count-1].id==r.id) {
        auto& p=arcs[count-1];
        assert(!(get(r.lo)<get(p.hi)));
        if(p.hi==r.lo && p.delta==r.delta) {p.hi=r.hi;++joined;continue;}
      }
      arcs[count++]=r;
    }
    arcs.resize(count);vertical=count;
    vector<Vertex> at;
    for(auto r:arcs) {
      auto add=[&](int t,int sign){
        // A horizontal source edge has integer y. All flux at a
        // fractional crossing cancels within that crossing group.
        if(t%2!=0) return;
        int y=t/2;
        auto q=Atlas::at(lines.at(r.id),r.id,y);
        int x=down(q.num,q.dy);
        Vec v;
        for(int j=0;j<3;++j) v[j]=sign*r.delta[j];
        at.push_back({{x,q.num-I(x)*q.dy,q.dy},y,v});
      };
      add(r.lo,1);add(r.hi,-1);
    }
    endpoints=at.size();
    sort(at.begin(),at.end(),[&](auto& a,auto& b) {
      ++vertexTests;
      return a.y!=b.y?a.y<b.y:a.x<b.x;
    });
    for(size_t i=0;i<at.size();) {
      int y=at[i].y;
      Total flux{};
      U id=UINT32_MAX;
      while(i<at.size() && at[i].y==y) {
        Coord start=at[i].x;
        do {
          for(int j=0;j<3;++j) flux[j]-=at[i].flux[j];
          ++i;
        } while(i<at.size() && at[i].y==y && at[i].x==start);
        if(flux==Total{}) continue;
        assert(i<at.size() && at[i].y==y);
        if(id==UINT32_MAX) {
          // Just a carrier equation. The endpoints of its support
          // can be rational where a boundary crosses the horizontal.
          id=U(lines.size());lines.push_back({{0,y},{1,y}});
        }
        Vec v{};
        for(int j=0;j<3;++j) {assert(abs(flux[j])<=one);v[j]=int(flux[j]);}
        arcs.push_back({id,intern(start),intern(at[i].x),v});
      }
    }
    vector<bool> used(fractions.size());
    for(auto r:arcs) for(int t:{r.lo,r.hi}) if(t%2) used[t/2]=true;
    cout<<"input="<<a.stream.size()+a.pieces.size()<<" joined="<<joined
        <<" nonhorizontal="<<vertical<<" horizontal="<<arcs.size()-vertical
        <<" endpoints="<<endpoints<<" order="<<orderTests<<" vertexSort="<<vertexTests
        <<" lookups="<<fractionQueries<<" rational="<<fractions.size()
        <<" liveRational="<<std::count(used.begin(),used.end(),true)<<" carriers="<<lines.size()
        <<" retainedB="<<size()<<" capacityB="<<arcs.capacity()*sizeof(Arc)
          +fractions.capacity()*sizeof(Coord)+lines.capacity()*sizeof(Line)<<endl;
  }
  L size() const {
    return arcs.size()*sizeof(Arc)+fractions.size()*sizeof(Coord)+lines.size()*sizeof(Line)+sizeof(bg);
  }
};
struct Affine {
  int a,b,c,d,den,tx,ty;
  const char* name;
  Affine(int aa,int bb,int cc,int dd,int D,int w,int h,const char* label):
    a(aa),b(bb),c(cc),d(dd),den(D),tx(((D-aa)*w-bb*h)*Q/2),
    ty(((D-dd)*h-cc*w)*Q/2),name(label) {assert(a*d!=b*c);}
  int sign() const {return a*d>b*c?1:-1;}
  Line map(Line l) const {
    auto f=[&](Edge p){return Edge{a*p.x+b*p.y+tx,c*p.x+d*p.y+ty};};
    return {f(l.a),f(l.b)};
  }
  int ceiling(Line src,Line dst,Coord p) const {
    int origin=src.a.y==src.b.y?src.a.x:src.a.y;
    int span=src.a.y==src.b.y?src.b.x-src.a.x:src.b.y-src.a.y;
    assert(span>0);
    Exact top=(Exact(p.whole-origin)*p.d+p.n)*(dst.b.y-dst.a.y);
    Exact bottom=Exact(span)*p.d;
    return dst.a.y+int(top/bottom+(top%bottom>0));
  }
};
struct Target {U arc;int lo,hi;};
static L range(int lo,int hi,int row,int den) {
  auto first=[&](int v){
    v-=row*Q*den;
    int k=clamp(down(v,16*den),0,64);
    return k+int(k<64 && sy(k)*den<v);
  };
  return low(first(hi))&~low(first(lo));
}
static Pixels query(const Source& s,const Planar& mesh,const Directions& atlas,Affine m,bool witness,
                    vector<uint8_t>* same=nullptr) {
  int w=s.w,h=s.h;
  Source moved(w,h);moved.grid=m.den;moved.snap=s.snap;moved.odd=s.odd;
  for(auto e:s.all) moved.insert(m.map(e.l),e.draw);
  Camera cam{Q,0,0,m.name};
  Fresh fresh(moved,atlas,cam);
  Project emit(atlas,cam,w,h,mesh.lines.size(),m.den);
  vector<vector<Target>> starts(h);
  L binned=0,horizontal=0,absent=0,binCapacity=0;
  for(U i=0;i<mesh.arcs.size();++i) {
    auto& arc=mesh.arcs[i];auto p=mesh.lines[arc.id],l=m.map(p);
    if(l.a.y==l.b.y) {++horizontal;continue;}
    int lo=m.ceiling(p,l,mesh.get(arc.lo)),hi=m.ceiling(p,l,mesh.get(arc.hi));
    if(lo>hi) swap(lo,hi);
    // Clip the query support, not the carrier equation. In particular,
    // all entries must retire by the last visible row even after rotation.
    lo=max(lo,0);hi=min(hi,h*Q*m.den);
    if(lo>=hi) {++absent;continue;}
    starts[down(lo,Q*m.den)].push_back({i,lo,hi});++binned;
  }
  for(auto& v:starts) binCapacity+=sizeof(Target)*v.capacity();
  vector<Target> active;
  vector<Total> delta(w+1),cap(w+1);
  Pixels dest(w*h);
  Diff missing,mirror;
  L visits=0,peak=0,leak=0,saturated=0,raw=0,capRecords=0;
  for(int y=0;y<h;++y) {
    fresh.run(y);
    if(same) copy(fresh.same.begin(),fresh.same.end(),same->begin()+y*w);
    active.insert(active.end(),starts[y].begin(),starts[y].end());
    peak=max<L>(peak,active.size());
    fill(delta.begin(),delta.end(),Total{});
    fill(cap.begin(),cap.end(),Total{});
    size_t keep=0;
    for(auto r:active) {
      ++visits;
      if(r.hi>(y+1)*Q*m.den) active[keep++]=r;
      L bits=range(r.lo,r.hi,y,m.den);
      if(!bits) continue;
      auto& arc=mesh.arcs[r.arc];auto l=m.map(mesh.lines[arc.id]);
      int sign=(l.a.y<l.b.y?1:-1)*m.sign();
      emit.scatter(l,arc.id,bits,y,[&](int x,L lanes){
        bool h=r.arc>=mesh.vertical;
        capRecords+=h;
        for(int j=0;j<3;++j) {
          I v=I(popcount(lanes))*sign*arc.delta[j];
          delta[x][j]+=v;
          if(h) cap[x][j]+=v;
        }
      });
    }
    active.resize(keep);
    Total sum{},extra{};
    for(int j=0;j<3;++j) sum[j]=I(mesh.bg[j])*64;
    for(int x=0;x<=w;++x) {
      Sums exact{},naive{},wrongSign{};
      bool outside=false;
      for(int j=0;j<3;++j) {
        sum[j]+=delta[x][j];extra[j]+=cap[x][j];
        assert(0<=sum[j] && sum[j]<=I(one)*64);
        exact[j]=sum[j];
        I omit=sum[j]-extra[j];
        outside|=omit<0 || omit>I(one)*64;
        naive[j]=clamp<I>(omit,0,I(one)*64);
        I bg=I(mesh.bg[j])*64;
        wrongSign[j]=clamp<I>(bg+m.sign()*(sum[j]-bg),0,I(one)*64);
      }
      if(x==w) {
        for(int j=0;j<3;++j) assert(sum[j]==I(mesh.bg[j])*64);
        leak+=extra!=Total{};
        continue;
      }
      assert(exact==fresh.row[x]);
      U value=pack(exact);
      dest[y*w+x]=value;
      raw+=extra!=Total{};saturated+=outside;
      missing.add(value,pack(naive));mirror.add(value,pack(wrongSign));
    }
  }
  assert(active.empty());
  if(witness) assert(missing.changed);
  cout<<"affine="<<m.name<<" binned="<<binned<<" horizontal="<<horizontal<<" absent="<<absent
      <<" visits="<<visits<<" peak="<<peak<<" binsB="<<binCapacity<<" liveB="<<active.capacity()*sizeof(Target)
      <<" capRecords="<<capRecords<<" leakRows="<<leak<<" outside="<<saturated<<" wrongSums="<<raw;
  missing.show("omit");mirror.show("orientation");
  fresh.proj.report("fresh");emit.report("jump");
  cout<<" blends="<<fresh.proj.z.blends<<" outputB="<<dest.size()*4<<endl;
  return dest;
}
#ifndef BOX_STUDY
static void studyAffine(const Source& s,const char* name,bool tiny=false) {
  cout<<"case="<<name<<endl;
  // The compiler and its ordered scratch must not contribute to
  // the hot reader's retained payload.
  auto compile=[&]() {
    Atlas a(s,1);
    a.report();a.reportProof();
    cout<<"subPackets="<<a.ambiguous<<" pairs="<<a.pairs<<" changes="<<a.inversions
        <<" cutSort="<<a.cutSort<<" pieces="<<a.pieces.size()<<endl;
    return Planar(a);
  };
  auto mesh=compile();
  Directions atlas;
  query(s,mesh,atlas,{0,-1,1,0,1,s.w,s.h,"quarter"},tiny);
  query(s,mesh,atlas,{-4,3,3,4,5,s.w,s.h,"mirror"},tiny);
  query(s,mesh,atlas,{5,1,-2,5,5,s.w,s.h,"skew"},tiny);
}
} // namespace cam
int main(int argc,char** argv) {
  assert(argc==3);
  cam::Source t(8,8);t.snap.bg={};
  t.odd={false};t.snap.ink={paint(0xffffffff,1,false)};
  Edge p[]={{1024,2048},{6144,2048},{6144,4096},{1024,4096},{1024,2048}};
  for(int i=0;i<4;++i) t.insert({p[i],p[i+1]},0);
  cam::studyAffine(t,"rectangle",true);
  for(int arg:{1,2}) {
    cam::Source s(1920,1080);s.prepare(List(argv[arg]),51);
    cam::studyAffine(s,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
#else
} // namespace cam
#endif
