#define OCCLUSION_STUDY
#include "atlas.cpp"
namespace cam {
static void check(const Atlas& a,const Atlas& b) {
  assert(!a.pick && !b.pick);
  assert(a.winners==b.winners);
  assert(a.lines.size()==b.lines.size() && a.stream.size()==b.stream.size());
  for(size_t i=0;i<a.lines.size();++i) {
    auto [p,q]=a.lines[i];auto [r,t]=b.lines[i];
    assert(p.x==r.x && p.y==r.y && q.x==t.x && q.y==t.y);
  }
  for(size_t i=0;i<a.stream.size();++i) {
    auto x=a.stream[i],y=b.stream[i];
    assert(x.line==y.line && x.lo==y.lo && x.hi==y.hi && x.delta==y.delta);
  }
}
static void box(Source& s,Paint p,int left,int right) {
  U d=s.odd.size();
  s.odd.push_back(false);s.snap.ink.push_back(p);
  Edge v[]={{left*Q,-2*Q},{right*Q,-2*Q},{right*Q,9*Q},{left*Q,9*Q},{left*Q,-2*Q}};
  for(int i=0;i<4;++i) s.insert({v[i],v[i+1]},d);
}
static U winnerAt(const Source& s,const Atlas& a,int x,int y) {
  // At a point take the last crossed transition. The stored order is
  // spatially increasing on each individual scanline, not globally.
  U d=0;
  for(auto j:a.winners) if(j.lo<=y && y<=j.hi) {
    auto c=Atlas::at(s.all[j.id].l,j.id,y);
    if(c.num<I(x)*c.dy) d=j.winner;
  }
  return d;
}
static void run(const Source& s,const char* label,int witness=0) {
  cout<<"case="<<label<<endl;
  Atlas a(s);
  a.report();a.reportProof();
  for(int policy:{1,2}) {
    Atlas b(s,policy);
    check(a,b);
    b.report();b.reportProof();
    if(witness) {
      auto f=b.place(0);
      Directions dirs;
      auto out=render(s,f,dirs,{Q,0,0,"witness"},{});
      auto x=[&](int i){return int(out[i]&255);};
      if(witness==1) {
        assert(b.individual && b.transferred && x(4)==0 && x(7)==255 && x(10)==0);
      } else if(witness==2) {
        assert(x(1)==0 && x(4)==1);
        if(policy==2) assert(b.unsafe);
      } else if(witness==3) {
        assert(x(1)==0 && x(4)==0);
        if(policy==2) assert(b.proved);
      } else if(witness==4) {
        assert(b.equalRgb && x(1)==x(4) && x(4)==x(7));
        // Positive opacity below one Q24 step. Binding entity zero is
        // not permission to fall through to the lower nonzero ID.
        array<U,4> ids{0,17,23,0};
        auto query=[&](int i){return ids.at(winnerAt(s,b,i*Q+8*xs[8],sy(8)));};
        assert(query(1)==17 && query(4)==0 && query(7)==23);
        cout<<"currentIds="<<query(1)<<"/"<<query(4)<<"/"<<query(7)<<endl;
      }
    }
  }
}
static void witnesses() {
  Paint black{{},one},white{{one,one,one},one};
  {
    Source s(12,4);s.snap.bg={};
    box(s,white,2,9);box(s,black,1,6);
    run(s,"reveal",1);
  }
  // A synthetic premultiplied Q24 stack, not restricted to 8-bit input.
  // Each front layer has transmittance 1/8192. Rounding makes the
  // aggregate alpha one, but colour may still carry a one-unit residual.
  for(bool leaks:{true,false}) {
    Source s(12,4);s.snap.bg={};
    box(s,white,2,9);
    box(s,{{leaks?2048u:0u,0,0},one-2048},-1,13);
    box(s,{{},one-2048},-1,13);
    if(leaks) box(s,{{32896,0,0},one/2},-1,13);
    run(s,leaks?"roundedOnly":"constantStack",leaks?2:3);
  }
  {
    Source s(12,4);s.snap.bg={};
    box(s,white,0,12);box(s,white,2,9);
    float tiny=ldexp(1.f,-27);
    auto front=paint(0xffffffffu,tiny,false);
    assert(tiny>0 && !front.a);
    box(s,front,3,6);
    run(s,"equalRgb",4);
  }
  // Losing case: all partial, disjoint start and end coordinates, with
  // many higher draw ordinals active and no constant suffix.
  Source t(160,4);t.snap.bg={};
  for(int j=0;j<64;++j) box(t,{{one/128,0,0},one/64},j,90+j);
  run(t,"transparent");
}
} // namespace cam
int main(int argc,char** argv) {
  assert(argc==3);
  cam::witnesses();
  for(int arg:{1,2}) {
    cam::Source draw(1920,1080);
    draw.prepare(List(argv[arg]),51);
    cam::run(draw,arg==1?"math":"flat");
  }
  rusage usage{};getrusage(RUSAGE_SELF,&usage);
  cout<<"peakKiB="<<usage.ru_maxrss<<endl;
}
