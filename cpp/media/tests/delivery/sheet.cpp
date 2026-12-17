// Private synthetic comparison. No daemon, no renderer; stock encoder as the oracle.
#include "../../../daemon/jobs/src/png.cpp"
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <memory>
#include <string>
#include <unistd.h>
#include <zlib.h>
extern "C" {
#include <libavutil/sha.h>
#include <libavutil/mem.h>
}

using Byte = std::uint8_t;
using Bytes = std::vector<Byte>;
using Digest = std::array<Byte,32>;
using Book = std::vector<Digest>;
using Plan = std::vector<int>; // old cell ordinal, or -1 for fresh
struct Grid {
  int n, cols, cw, ch; // post-admission, 4-pixel gaps
  int w() const { return cols*(cw+4)+4; }
  int h() const { return ((n+cols-1)/cols)*(ch+4)+4; }
  int stride() const { return 3*w()+1; }
  int raw() const { return stride()*h(); }
};
struct Cost {
  int fresh=0, read=0, reads=0, wrote=0, writes=0, jumps=0, staged=0, hashed=0;
  size_t scratch=0;
};
enum class Fault { none, write, close, backend, rename, sidecar, short_io };
struct Failed {};
static void need(bool b) { if (!b) throw Failed{}; }

// A cell callback lends one row at a time. The same synthetic identity always
// gives the same RGB, irrespective of its location in either sheet.
static void row(Byte* p, int id, int y, int w) {
  unsigned s = (id+1)*0x91e10da5u + (y+1)*0x9e3779b9u;
  for (int x=0;x<3*w;++x) {
    s = 1664525*s + 1013904223;
    p[x] = Byte(s>>24);
  }
}

#include "sheet.inc"

static Bytes stock(Grid g, const Plan& ids) {
  Bytes rgb(g.w()*g.h()*3,48);
  for (int i=0;i<g.n;i++)
    for (int r=0;r<g.ch;r++)
      row(&rgb[3*((4+i/g.cols*(4+g.ch)+r)*g.w()+4+i%g.cols*(g.cw+4))],ids[i],r,g.cw);
  return palladion::daemon::jobs::encode_png(rgb,g.w(),g.h(),3);
}
static Bytes file(const char* path) {
  std::ifstream f(path,std::ios::binary|std::ios::ate);
  assert(f);
  Bytes bytes(static_cast<size_t>(f.tellg()));
  f.seekg(0);
  f.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
  assert(f);
  return bytes;
}

// Independent parser on a closed file: each chunk, stored block header,
// filter and pixel. No full-sheet allocation even at 64 Mpx.
static void audit(Grid g, const Plan& ids) {
  std::ifstream f("out",std::ios::binary);
  auto take=[&](int n) {
    Bytes b(n);
    f.read(reinterpret_cast<char*>(b.data()),n);
    assert(f);
    return b;
  };
  auto u32=[&] {
    unsigned v=0;
    for (auto c:take(4)) v=(v<<8)|c;
    return v;
  };
  assert(take(8)==Bytes({137,80,78,71,13,10,26,10}));
  assert(u32()==13);
  auto hdr=take(17);
  assert(hdr==Bytes({'I','H','D','R',0,0,Byte(g.w()>>8),Byte(g.w()),0,0,Byte(g.h()>>8),Byte(g.h()),8,2,0,0,0}));
  assert(u32()==crc32(0,hdr.data(),17));
  unsigned len=u32();
  assert(take(6)==Bytes({'I','D','A','T',120,1}));
  auto crc=crc32(0,reinterpret_cast<const Byte*>("IDAT\x78\x01"),6);
  unsigned long ad=1;
  int remain=0;
  for (int y=0;y<g.h();y++) {
    Bytes expected(g.stride(),48);
    expected[0]=0;
    int r=y%(4+g.ch)-4;
    if (r>=0)
      for (int c=0;c<g.cols;c++) {
        int k=(y/(4+g.ch))*g.cols+c;
        if (k<g.n) row(&expected[13+3*c*(g.cw+4)],ids[k],r,g.cw);
      }
    for (int j=0;j<g.stride();) {
      if (!remain) {
        auto h=take(5);
        int left=(g.h()-y)*g.stride()-j;
        remain=h[1]+256*h[2];
        assert(h[0]==(left<=65535) && remain==std::min(65535,left));
        assert((h[3]+256*h[4])+remain==65535);
        crc=crc32(crc,h.data(),5);
      }
      int n=std::min(remain,g.stride()-j);
      auto b=take(n);
      assert(std::equal(b.begin(),b.end(),expected.begin()+j));
      ad=adler32(ad,b.data(),n);
      crc=crc32(crc,b.data(),n);
      remain-=n;
      j+=n;
    }
  }
  assert(u32()==ad && static_cast<unsigned>(f.tellg())==41+len);
  for (int s=24;s>=0;s-=8) {
    Byte b=Byte(ad>>s);
    crc=crc32(crc,&b,1);
  }
  assert(u32()==crc && u32()==0 && u32()==0x49454e44 && u32()==0xae426082);
  assert(f.peek()==EOF);
}

static void clean() {
  assert(access("tmp",F_OK)<0 && access("meta.tmp",F_OK)<0);
}
static void run(const char* name, Grid g, int budget, Plan ids, Plan from, const Book& book={}, bool verify=true) {
  Cost c;
  const auto next=deliver(g,budget,ids,from,book,c,Fault::none);
  clean();
  assert(next.size()==ids.size() && file("meta")==Bytes({'N'}));
  audit(g,ids);
  if (verify) assert(stock(g,ids)==file("out"));
  assert(c.wrote==int(57+6+g.raw()+5*((g.raw()+65534)/65535)));
  assert(c.hashed==g.n*g.cw*g.ch*3);
  if (budget>=0) assert(c.read+c.fresh==c.hashed);
  std::printf("%s %dx%d raw=%d budget=%d stock_floor=%d scratch=%zu stage=%d fresh=%d old=%d/%d hash=%d png=%d/%d jump=%d audit=%d stock=%d\n",
    name,g.w(),g.h(),g.raw(),budget,3*g.w()*g.h()+g.raw()+2*c.wrote-57,c.scratch,c.staged,c.fresh,c.read,c.reads,c.hashed,
    c.wrote,c.writes,c.jumps,c.wrote,verify);
}

int main() {
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  assert(chdir(std::getenv("PALLADION_RUNTIME_DIR"))==0);
  Grid d{12,4,480,270};
  Plan ids, fresh(d.n,-1);
  for (int i=0;i<d.n;i++) ids.push_back(i);
  constexpr int band=2<<20;
  for (int budget:{0,400000,band}) run("default",d,budget,ids,fresh);
  Cost seed;
  auto book=deliver(d,0,ids,fresh,{},seed,Fault::short_io);
  assert(file("out")==stock(d,ids));
  assert(rename("out","old")==0);
  std::printf("short_io bytes=%d writes=%d\n",seed.wrote,seed.writes);
  Plan edit=ids, source=ids, rev=ids;
  edit[7]=88;
  source[7]=-1;
  std::reverse(rev.begin(),rev.end());
  run("edit",d,band,edit,source,book);
  run("reverse",d,band,rev,rev,book);
  Grid ragged{11,4,480,270};
  Plan repeats{0,0,1,1,2,2,3,3,4,4,4};
  run("repeat",ragged,band,repeats,repeats,book);
  run("pull_edit",d,-1,edit,source,book);
  run("pull_reverse",d,-1,rev,rev,book);
  run("pull_repeat",ragged,-1,repeats,repeats,book);
  Plan striped{0,4,8,1,5,9,2,6,10,3,7,11};
  run("scatter_striped",d,band,striped,striped,book);
  run("pull_striped",d,-1,striped,striped,book);
  Plan lie=ids;
  std::swap(lie[9],lie[11]);
  Cost wrong;
  try {
    deliver(d,-1,ids,lie,book,wrong,Fault::none);
    assert(false);
  } catch (Failed&) {
    clean();
    assert(file("out")==stock(d,striped) && file("meta")==Bytes({'N'}));
    std::printf("bad mapping refused old=%d wrote=%d\n",wrong.read,wrong.wrote);
  }

  for (Grid g:{Grid{1,1,1552,6},Grid{1,1,420,43},Grid{1,1,333,56},
               Grid{1,1,420,145},Grid{5,3,8,1},Grid{17,6,621,349},Grid{2,2,8,16376},
               Grid{1024,32,17,9},Grid{8,4,1920,1080}}) {
    Plan many(g.n), all(g.n,-1);
    for (int i=0;i<g.n;i++) many[i]=17+i;
    run("boundary",g,0,many,all);
    run("boundary",g,band,many,all);
  }
  run("limit",{1,1,16376,4088},band,{76},{-1},{},false);

  for (Fault fault:{Fault::write,Fault::close,Fault::backend,Fault::rename,Fault::sidecar,Fault::none}) {
    std::ofstream("out")<<"O";
    std::ofstream("meta")<<"M";
    if (fault==Fault::none) {
      // Last reused cell: late wrong content after substantial candidate output.
      std::fstream donor("old",std::ios::in|std::ios::out);
      int raw=(d.h()-5)*d.stride()+1+3*(d.w()-5);
      int at=48+raw+5*(raw/65535);
      donor.seekg(at);
      int v=donor.get();
      assert(v>=0);
      donor.seekp(at);
      donor.put(char(v^1));
      assert(donor);
    }
    Cost c;
    try {
      deliver(d,0,edit,source,book,c,fault);
      assert(false);
    } catch (Failed&) {
      clean();
      if (fault==Fault::sidecar) assert(file("out")==stock(d,edit));
      else assert(file("out")==Bytes({'O'}));
      if (fault==Fault::sidecar || fault==Fault::rename) assert(access("meta",F_OK)<0);
      else assert(file("meta")==Bytes({'M'}));
      std::printf("refused %d old=%d fresh=%d hashed=%d wrote=%d\n",int(fault),c.read,c.fresh,c.hashed,c.wrote);
    }
  }
  std::puts("sheet checks pass");
}
