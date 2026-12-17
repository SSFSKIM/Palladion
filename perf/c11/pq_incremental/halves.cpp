// Adjacent captured frames, not samples inside an exposure.
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/thread_pool.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace palladion::render::tier0;
using N=uint64_t;
using Record=std::array<uint16_t,8>;
#include "pq-half.inc"
void check(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }

enum { Same, Single, Several, Small, Large };
enum { Fixed, A, B, AB };
struct Cell {
  N count=0,complex=0,open=0,both=0,opaque=0,allOne=0,allSmall=0,red=0;
  N pairs=0,peak=0,alphaOne=0,alphaSmall=0,binaryPoint=0;
  void merge(const Cell& c) {
    count+=c.count; complex+=c.complex; open+=c.open; both+=c.both; opaque+=c.opaque;
    allOne+=c.allOne; allSmall+=c.allSmall; red+=c.red;
    alphaOne+=c.alphaOne; alphaSmall+=c.alphaSmall; binaryPoint+=c.binaryPoint;
    pairs+=c.count!=0; peak=std::max(peak,c.count);
  }
};
struct Table {
  Cell cells[4][5]{};
  void add(const Record& x,const Record& y,bool bothComplex) {
    // Nonnegative finite halves are in increasing order as u16.
    bool a=x[3]!=y[3],b=false,one=true,small=true,binary=false;
    int channels=0;
    auto close=[&](int k) {
      return std::abs(double(from_half(x[k]))-double(from_half(y[k])))*255<=1;
    };
    auto unit=[&](int k) { return std::abs(int(x[k])-int(y[k]))==1; };
    for(int k=0;k<3;++k) if(x[k]!=y[k]) {
      ++channels;
      one&=unit(k);
      small&=close(k);
    }
    int rgb=!channels?Same:one?(channels==1?Single:Several):small?Small:Large;
    for(int k=3;k<8;++k) if(x[k]!=y[k]) {
      if(k>3) {
        b=true;
        binary|=std::min(x[k],y[k])==0 && std::max(x[k],y[k])==0x3c00;
      }
      one&=unit(k);
      small&=close(k);
    }
    auto& c=cells[(a?A:0)|(b?B:0)][rgb];
    auto open=[](const Record& r) {
      return r[3]!=0x3c00 && (r[4]!=0x3c00 || r[5]!=0x3c00 || r[6]!=0x3c00 || r[7]!=0x3c00);
    };
    bool visible=open(x)&&open(y);
    ++c.count;
    c.complex+=bothComplex;
    c.open+=visible;
    c.both+=visible&&bothComplex;
    c.opaque+=x[3]==0x3c00 && y[3]==0x3c00;
    c.allOne+=one && (channels || a || b);
    c.allSmall+=small && (channels || a || b);
    c.red+=channels==1 && x[0]!=y[0];
    c.alphaOne+=a&&unit(3);
    c.alphaSmall+=a&&close(3);
    c.binaryPoint+=binary;
  }
};
void controls() {
  auto h=to_half(.625f);
  Record r={0x2800,0,0,h,h,h,h,h};
  Table t;
  auto change=[&](Record v){ t.add(r,v,true); };
  change(r);
  auto q=r;
  ++q[0]; change(q);
  check(t.cells[Fixed][Single].count==1,"adjacent red split missing");
  check(t.cells[Fixed][Single].both==1 && t.cells[Fixed][Single].red==1,"open complex");
  q[2]=1; change(q);
  q=r; q[1]=to_half(1.f/256); change(q);
  q[1]=to_half(1.f/255);
  check(double(from_half(q[1]))*255<1,"half below boundary");
  change(q);
  ++q[1]; change(q);
  check(t.cells[Fixed][Same].count==1 && t.cells[Fixed][Several].count==1 &&
        t.cells[Fixed][Small].count==2 && t.cells[Fixed][Large].count==1,"one code boundary");
  q=r; ++q[7]; change(q);
  ++q[3]; change(q);
  q[7]=h; change(q);
  check(t.cells[A][Same].count==1 && t.cells[B][Same].allOne==1 &&
        t.cells[AB][Same].count==1,"point or alpha masked");
  q=r; q[3]=0x3c00;
  auto p=q; ++p[0]; t.add(q,p,false);
  check(t.cells[Fixed][Single].open==1 && t.cells[Fixed][Single].opaque==1,"opaque");
  q=r; q[4]=q[5]=q[6]=q[7]=0x3c00; p=q; ++p[0]; t.add(q,p,true);
  check(t.cells[Fixed][Single].open==1,"all points covered");
}
void census(const std::string& name,const char* path) {
  using namespace palladion::perf;
  auto file=pdl::read(path);
  check(name=="flat" || name=="math" || name=="fade","case");
  check(file.frame_count==(name=="flat"?60:120),"length");
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer strips;
  Overlay o;
  Table totals;
  N changed=0,overflow=0,fadeGroups=0,fadePairs=0,toggles=0;
  constexpr int W=1920,H=1080;
  constexpr N pixels=W*H;
  std::vector<Record> prev(pixels);
  std::vector<uint32_t> oldTiles;
  for(uint32_t frame=0;frame<file.frame_count;++frame) {
    auto list=pdl::frame(file,frame,1);
    check(list.width==W && list.height==H,"extent");
    builder.build(list,{},strips);
    resolve(strips,pool,o);
    overflow+=o.overflows;
    Table pair;
    if(frame) {
      bool fade=false;
      for(uint32_t g=0;g<file.n_groups;++g) {
        size_t k=size_t(frame)*file.n_groups+g;
        auto x=file.groups[k-file.n_groups].opacity,y=file.groups[k].opacity;
        if(x==y) continue;
        if((x==0 && y==1)||(x==1 && y==0)) ++toggles;
        else { ++fadeGroups; fade=true; }
      }
      fadePairs+=fade;
    }
    for(int y=0;y<H;++y) for(int x=0;x<W;++x) {
      size_t i=size_t(y)*W+x;
      Record now;
      for(int k=0;k<4;++k) {
        float colour=o.rgba[4*i+k],point=o.alpha_at[4*i+k];
        check(colour>=0 && colour<=1 && point>=0 && point<=1,"mirror range");
        now[k]=to_half(colour); now[k+4]=to_half(point);
        check(now[k]<=0x3c00 && now[k+4]<=0x3c00,"signed half");
      }
      if(frame) {
        size_t h=4*((y/4)*strips.tiles_x+x/64)+3;
        bool complex=((oldTiles[h]&strips.tiles[h])>>((x%64)/4))&1;
        pair.add(prev[i],now,complex);
        changed+=prev[i]!=now; // independent raw split count
      }
      prev[i]=now;
    }
    if(frame) for(int i=0;i<4;++i) for(int j=0;j<5;++j)
      totals.cells[i][j].merge(pair.cells[i][j]);
    oldTiles=strips.tiles;
  }
  constexpr const char* abNames[]={"fixed","a","b","ab"};
  constexpr const char* rgbNames[]={"same","single","several","small","large"};
  N sum=0;
  for(int i=0;i<4;++i) for(int j=0;j<5;++j) {
    auto& c=totals.cells[i][j];
    sum+=c.count;
    check(c.both<=c.complex && c.both<=c.open && c.open+c.opaque<=c.count &&
          c.alphaOne<=c.alphaSmall && c.allOne<=c.allSmall && c.allSmall<=c.count,"subsets");
    std::cout<<name<<'\t'<<abNames[i]<<'\t'<<rgbNames[j];
    for(N n:{c.count,c.pairs,c.peak,c.opaque,c.open,c.complex,c.both,c.red,
             c.allOne,c.allSmall,c.alphaOne,c.alphaSmall,c.binaryPoint}) std::cout<<'\t'<<n;
    std::cout<<'\n';
  }
  check(sum==pixels*(file.frame_count-1) && sum-totals.cells[Fixed][Same].count==changed,"partition");
  check((name=="fade")==(fadePairs!=0),"opacity schedule");
  std::cout<<name<<"\tall\t"<<file.frame_count<<'\t'<<sum<<'\t'<<changed<<'\t'<<overflow
           <<'\t'<<fadePairs<<'\t'<<fadeGroups<<'\t'<<toggles<<'\n';
}
}
int main(int argc,char** argv) {
  try {
    controls();
    check(argc==3,"expected math|flat|fade and the matching PDL path");
    census(argv[1],argv[2]);
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
