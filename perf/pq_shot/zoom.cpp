// Positive uniform zoom on frozen polygons. Scale before fresh binning,
// without snapping back. Stream activations through the destination rows.
#define OCCLUSION_STUDY
#define ZOOM_STUDY
#include "atlas.cpp"
namespace cam {
struct Zoom {
  static constexpr int D=8;
  int n,tx,ty;
  Line map(Line l) const {
    for(auto p:{&l.a,&l.b}) {
      p->x=p->x*n+tx;p->y=p->y*n+ty;
    }
    return l;
  }
  int threshold(int y,Atlas::Cut t) const {
    return y*n+ty+int((Exact(n)*t.n+t.d-1)/t.d);
  }
};
struct Window {
  U index;
  int lo,end,other;
};
struct Schedule {
  const Atlas& a;
  vector<U> starts;
  L sorts=0;
  explicit Schedule(const Atlas& src):a(src) {
    starts.resize(a.stream.size()+a.pieces.size());
    iota(starts.begin(),starts.end(),0u);
    sort(starts.begin(),starts.end(),[&](U x,U y){++sorts;return start(x)<start(y);});
  }
  int start(U i) const {
    return i<a.stream.size()?a.stream[i].lo:a.pieces[i-a.stream.size()].y;
  }
  Window place(U i,Zoom m) const {
    if(i<a.stream.size()) {
      auto& t=a.stream[i];
      int end=(t.hi+1)*m.n+m.ty;
      return {i,t.lo*m.n+m.ty,end,end};
    }
    auto& t=a.pieces[i-a.stream.size()];
    // Diagnostic control: extend only the first interval to fill the
    // whole grid unit. Don't snap x or the geometry used by the projector.
    int lo=m.threshold(t.y,t.lo);
    int other=t.lo.n?lo:(t.y+1)*m.n+m.ty;
    return {i,lo,m.threshold(t.y,t.hi),other};
  }
  pair<U,Vec> payload(U i) const {
    if(i<a.stream.size()) return {a.stream[i].line,a.stream[i].delta};
    auto& p=a.pieces[i-a.stream.size()];return {p.id,p.delta};
  }
};
static L bits(int a,int b,int y) {
  auto first=[&](int v){
    v-=y*Q*Zoom::D;
    int k=clamp(down(v,16*Zoom::D),0,64);
    return k+int(k<64 && sy(k)*Zoom::D<v);
  };
  return low(first(b))&~low(first(a));
}
static void solve(const Schedule& order,const Directions& atlas,Zoom m,const char* name,bool requireFail) {
  auto& a=order.a;
  int w=a.s.w,h=a.s.h;
  assert(m.n>=Zoom::D && -Q*m.n+m.ty<=0 && h*Q*m.n+m.ty>=h*Q*Zoom::D);
  Camera c{Q,0,0,name};
  Source direct(w,h);direct.grid=Zoom::D;direct.odd=a.s.odd;direct.snap=a.s.snap;
  for(auto e:a.s.all) direct.insert(m.map(e.l),e.draw);
  Fresh fresh(direct,atlas,c);
  Project emit(atlas,c,w,h,a.lines.size(),Zoom::D),repair(atlas,c,w,h,a.lines.size(),Zoom::D);
  vector<Window> active;
  vector<Total> delta(w+1),residual(w+1);
  Pixels dest(w*h);
  U next=0;
  L scans=0,peak=0,partial=0,rawError=0,badRange=0,naiveChanges=0;
  Diff error;
  for(int y=0;y<h;++y) {
    fresh.run(y);
    fill(delta.begin(),delta.end(),Total{});
    fill(residual.begin(),residual.end(),Total{});
    int lo=y*Q*Zoom::D,end=lo+Q*Zoom::D;
    while(next<order.starts.size() && m.n*order.start(order.starts[next])+m.ty<end) {
      auto r=order.place(order.starts[next++],m);
      if(max(r.end,r.other)>lo) active.push_back(r);
    }
    peak=max<L>(peak,active.size());
    size_t keep=0;
    for(auto r:active) {
      ++scans;
      if(max(r.end,r.other)>end) active[keep++]=r;
      L exact=bits(r.lo,r.end,y),coarse=bits(r.lo,r.other,y);
      if(!(exact|coarse)) continue;
      partial+=r.index>=a.stream.size() && exact;
      auto [id,d]=order.payload(r.index);
      auto l=m.map(a.lines[id]);
      auto put=[&](auto& target,int x,L lanes,int sign) {
        for(int j=0;j<3;++j) target[x][j]+=sign*I(popcount(lanes))*d[j];
      };
      if(exact) emit.scatter(l,id,exact,y,[&](int x,L lanes){put(delta,x,lanes,1);});
      if(coarse!=exact) {
        ++naiveChanges;
        repair.scatter(l,id,exact^coarse,y,[&](int x,L lanes){
          put(residual,x,lanes&exact,-1);put(residual,x,lanes&coarse,1);
        });
      }
    }
    active.resize(keep);
    Total sum{},err{};
    for(int j=0;j<3;++j) sum[j]=I(a.s.snap.bg[j])*64;
    for(int x=0;x<=w;++x) {
      Sums v{},est{};
      bool invalid=false;
      for(int j=0;j<3;++j) {
        sum[j]+=delta[x][j];err[j]+=residual[x][j];
        assert(0<=sum[j] && sum[j]<=I(one)*64);
        v[j]=sum[j];
        I guess=sum[j]+err[j];
        invalid|=guess<0 || guess>I(one)*64;
        est[j]=clamp<I>(guess,0,I(one)*64);
      }
      if(x==w) {
        for(int j=0;j<3;++j) assert(!err[j] && sum[j]==I(a.s.snap.bg[j])*64);
        continue;
      }
      assert(v==fresh.row[x]);
      dest[y*w+x]=pack(v);
      rawError+=v!=est || invalid;badRange+=invalid;
      error.add(dest[y*w+x],pack(est));
    }
  }
  if(requireFail) assert(error.changed>0);
  cout<<"view="<<name<<" schedule="<<next<<" scans="<<scans<<" peak="<<peak
      <<" activeB="<<active.capacity()*sizeof(Window)<<" fractional="<<partial
      <<" changedSupports="<<naiveChanges<<" naiveSum="<<rawError<<" outOfRange="<<badRange;
  error.show("naivePacked");fresh.proj.report("fresh");emit.report("jump");
  cout<<" blends="<<fresh.proj.z.blends<<" outputB="<<dest.size()*4<<endl;
}
static void runZoom(const Source& s,const char* name,int example=0) {
  cout<<"case="<<name<<endl;
  Atlas a(s,1);a.report();a.reportProof();
  Schedule order(a);
  cout<<"units="<<a.ambiguous<<" pairs="<<a.pairs<<" inversions="<<a.inversions
      <<" pieces="<<a.pieces.size()<<" intervals="<<a.segments<<" peakPacket="<<a.maxPacket
      <<" peakCuts="<<a.maxCuts<<" cutSort="<<a.cutSort<<" sortIndex="<<order.sorts
      <<" pieceB="<<a.pieces.size()*sizeof(Atlas::PartialJump)<<" indexB="<<order.starts.size()*4<<endl;
  Directions dirs;
  if(example) {
    solve(order,dirs,{9,0,0},"corner",example==1);
    return;
  }
  for(int n:{11,9}) {
    int x=(8-n)*s.w*Q/2,y=(8-n)*s.h*Q/2;
    solve(order,dirs,{n,x+8*379,y+8*129},n==11?"11/8":"9/8",false);
  }
}
static void stripe(Source& s,Edge a,Edge b,Paint p) {
  U d=s.odd.size();s.odd.push_back(false);s.snap.ink.push_back(p);
  Edge v[]={a,b,{4096,b.y},{4096,a.y},a};
  for(int i=0;i<4;++i) s.insert({v[i],v[i+1]},d);
}
} // namespace cam
int main(int argc,char** argv) {
  assert(argc==3);
  cam::Source tie(1,1);tie.snap.bg={};
  cam::stripe(tie,{455,0},{-569,1024},paint(0xffffffff,1,false));
  cam::stripe(tie,{228,0},{1252,1024},paint(0xff000000,1,false));
  cam::runZoom(tie,"subgrid",1);
  cam::Source loss(1,1);loss.snap.bg={};
  for(int j=0;j<24;++j) cam::stripe(loss,{10+27*j,113},{900-27*j-j*j/3,114},
    paint((j&1)?0xffffffff:0xff000000,.25f,false));
  cam::runZoom(loss,"adverse",2);
  for(int arg:{1,2}) {
    cam::Source draw(1920,1080);
    draw.prepare(List(argv[arg]),51);
    cam::runZoom(draw,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
