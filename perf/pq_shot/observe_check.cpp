// Standalone encoded fixtures. The expected streams are made from the
// original per-pixel paints, independently of the packed-buffer reader.
#include "observe.h"
#define PEEL_STUDY
#include "finite.cpp"

struct SampleInk { U flags; RGBA fixed; };
struct SampleBuffer {
  int width=19,height=7,tiles_x=3,tiles_y=2,wide_w=8;
  vector<U> tiles,commands,data;
  vector<SampleInk> paints;
};
int main() {
  SampleBuffer s;
  vector<Recipe> expected(19*7);
  vector<RGBA> palette;
  mt19937_64 rng(99);
  for(int tile=0;tile<6;++tile) {
    U first=s.commands.size()/2;
    U base=s.data.size();
    U flags=tile==0?2u:tile==3?0u:3u;
    s.tiles.insert(s.tiles.end(),{first,22,base,flags});
    s.data.insert(s.data.end(),4,0x900df00d);
    for(int j=0;j<22;++j) {
      U mode=j==0?1u:j==19?3u:2u;
      U x0=j==21?5u:0u,x1=j==20?3u:7u;
      U id=s.paints.size(),off=s.data.size()-base;
      s.commands.push_back((id<<16)|(x1<<10)|(x0<<4)|mode);
      s.commands.push_back(mode==1?0:off);
      L alpha=j==19||tile%2?one:one/2;
      RGBA c{U(rng()%alpha),U(rng()%alpha),U(rng()%alpha),U(alpha)};
      s.paints.push_back({alpha==one?256u:0u,c});
      for(U x=x0;x<=x1;++x) {
        U cover=0;
        for(U y=0;y<4;++y) {
          L m=mode==2?rng():full;
          if(j==5 && (x+y)%2) m=0;
          if(mode==2) s.data.insert(s.data.end(),{U(m),U(m>>32)});
          auto colour=c;
          if(mode==3) {
            U k=U(rng()%250);
            cover|=k<<(8*y);
            for(auto& v:colour) v=U((L(v)*k+127)/255);
          }
          int X=tile%3*8+int(x),Y=tile/3*4+int(y);
          if(X>=19 || Y>=7 || (flags>>(x/4)&1u)==0 || !m) continue;
          auto& q=expected[19*Y+X];
          q.push_back(palette.size()<<4); q.push_back(m);
          palette.push_back(colour);
        }
        if(mode==3) s.data.insert(s.data.end(),{cover,0x3333});
      }
    }
  }
  L total=0,spills=0,visited=0;
  vector<float> mirror(expected.size()*4,-1.f);
  for(size_t i=0;i<expected.size();++i) if(!expected[i].empty()) {
    ++visited;
    auto old=finite6(expected[i],palette);
    total+=old.overflow; spills+=old.overflow!=0;
    for(U k=0;k<4;++k) mirror[4*i+k]=float(old.colour[k])/float(one);
  }
  auto r=pq_shot::observe(s,mirror.data(),true);
  cout<<r<<endl;
  assert(r.checked==visited && r.complex_pixels==visited);
  assert(r.merges==total && r.spill_pixels==spills && r.opaque_first>0 && r.opaque_first<spills);
  assert(r.max_q24 && r.active_reads<r.tile_reads);
  auto fast=pq_shot::observe(s);
  assert(fast.checked==spills && fast.changed==r.changed && fast.max_q24==r.max_q24);
  mirror[4*4]=-1;
  try { (void)pq_shot::observe(s,mirror.data()); }
  catch(const logic_error& e) {
    cout<<e.what()<<endl;
    return string(e.what())=="six-slot result differs from CPU mirror"?0:1;
  }
  return 2;
}
