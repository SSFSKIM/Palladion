// Complexity via ordered spans of uniform interiors and touched pixels.
// Classify once forward with saturating states 0, 1, 2 and count extra
// speculative alternatives vs an oracle that knows the last reset.
namespace late {
struct Acc {
  U n=0,last=0;
};
struct Cost {
  L incidence=0,drawPixel=0,first=0,second=0,later=0,discard1=0,discard2=0;
  L interior=0,opaque=0,blend1=0,blend2=0,crossings=0,active=0;
  L visible1=0,visible2=0,visibleMixed=0;
  L operations=0,rows=0,boundaries=0,flags=0,peak=0,peakRanges=0;
};
static void test(const Census& census,const Drawing& art,const char* name) {
  int w=census.w,h=census.h;
  vector<Acc> state(w*h);
  vector<U> touched;
  Cost c;
  for(U d=1;d<=art.size();++d) {
    const auto& shape=art[d-1];
    touched.clear();
    for(auto l:shape.segments) census.each(l,[&](int x,int y,I,I) {
      ++c.incidence;
      if(!hit(l,x,y,true,true)) return;
      auto& a=state[y*w+x];
      if(a.last==d) return;
      a.last=d; touched.push_back(U(y*w+x));
    });
    c.peak=max<L>(c.peak,touched.size());
    for(auto pos:touched) {
      auto& a=state[pos];
      ++c.drawPixel;
      if(a.n==0) ++c.first;
      else if(a.n==1) ++c.second;
      else ++c.later;
      a.n=min(a.n+1,2u);
      if(d>census.c[pos].cut) {
        ++c.active;
        if(census.c[pos].open.prior<=census.c[pos].cut) ++c.visible1;
        else ++c.visible2;
      }
    }
    int prev=-2;
    L ranges=0;
    spans(shape,Q,512,w,h,0,0,c.crossings,[&](int x,int y) {
      int pos=y*w+x;
      auto& a=state[pos];
      if(a.last==d) return;
      ++c.interior;
      if(pos!=prev+1 || x==0) ++ranges;
      prev=pos;
      if(shape.opaque) {
        ++c.opaque;
        c.discard1+=a.n==1; c.discard2+=a.n==2; a.n=0;
      } else {
        c.blend1+=a.n==1; c.blend2+=a.n==2;
        if(d>census.c[pos].cut && a.n==1) ++c.visibleMixed;
      }
    });
    c.peakRanges=max(c.peakRanges,ranges);
    c.operations+=ranges;
  }
  L active1=0,active2=0;
  for(U i=0;i<state.size();++i) {
    const auto& v=census.c[i];
    U n=(v.open.latest>v.cut)+(v.open.prior>v.cut);
    assert(state[i].n==n);
    active1+=n==1; active2+=n==2;
  }
  assert(c.visible1==active1 && c.first==c.discard1+c.discard2+active1+active2);
  assert(c.second==c.discard2+active2);
  cout<<name<<" late incidences="<<c.incidence<<" openDrawPx="<<c.drawPixel
      <<" first="<<c.first<<" second="<<c.second<<" later="<<c.later
      <<" reset1="<<c.discard1<<" reset2="<<c.discard2<<" peakOpen="<<c.peak<<endl;
  cout<<name<<" late centerCross="<<c.crossings<<" uniform="<<c.interior<<" opaque="<<c.opaque
      <<" ranges="<<c.operations<<" peakRanges="<<c.peakRanges<<" waitBlend="<<c.blend1
      <<" complexBlend="<<c.blend2<<" aboveCut="<<c.active<<" simpleSole="<<c.visible1
      <<" complexOpen="<<c.visible2<<" finalWaitBlend="<<c.visibleMixed<<endl;
}
} // namespace late
