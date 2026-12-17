// Private Linux CPU comparison. One frame, no threads. Files stay inside
// a disposable directory. The reference images are not candidate storage.
#include <blake3.h>
#include <zlib.h>
#define ZSTD_STATIC_LINKING_ONLY
#include "codec.h"
#include "../../../daemon/jobs/src/png.cpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>

using Bytes=std::vector<unsigned char>;
using Data=std::span<const unsigned char>;
using palladion::ir::Hash;
using palladion::ir::blake3;
using Cache=palladion::render::delegate::FrameCache;
using palladion::daemon::jobs::encode_png;
namespace fs=std::filesystem;
constexpr size_t step=65536;

struct Frame {
  unsigned w,h;
  Hash key;
  size_t size() const {return size_t(w)*4*h;}
};
struct Truth {
  Frame f;
  Bytes pixels,png,entry;
  Hash digest;
  Truth(unsigned w,unsigned h,int mode):f{w,h,{}},pixels(f.size()) {
    unsigned x=0x4712;
    for (size_t i=0;i<pixels.size();++i) {
      x=x*1664525u+1013904223u;
      if (mode==0) pixels[i]=i%4==3?255:(i/512)%7;
      if (mode==1) pixels[i]=i%4==3?255:x>>24;
      if (mode==2) pixels[i]=x>>24;
    }
    f.key.bytes[0]=42; // synthetic key in a fresh isolated cache namespace
    digest=blake3(pixels);
    png=encode_png(pixels,w,h,4);
    entry=Cache(".",{}).encode(f.key,w,h,pixels);
    assert(Cache::decode(entry,f.key,w,h,true)==pixels);
  }
};

static Bytes file(const char* path) {
  std::ifstream in(path,std::ios::binary|std::ios::ate);
  assert(in);
  Bytes bytes(size_t(in.tellg()));
  in.seekg(0);
  in.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
  assert(in);
  return bytes;
}
static void save(const char* path,Data b) {
  std::ofstream out(path,std::ios::binary);
  out.write(reinterpret_cast<const char*>(b.data()),b.size());
  out.close();
  assert(out);
}
enum Path {Shared,Detached,Early,Tee,Replay,Stable};
enum Fault {Ok,CacheIO,PngIO,Gate,AfterCache,Stop,ReplayDamage};
static const char* names[]={"shared","detached","early","tee","replay","stable"};

#include "frame_file.inc"

static void trial(const Truth& t,Path route,bool late,Fault fault=Ok) {
  const Bytes old{0,1,2};
  save("frame",old);
  save("cache",old);
  Cost c;
  candidate(t,route,late,fault,c);
  assert(!fs::exists("p.tmp") && !fs::exists("z.tmp"));
  auto p=file("frame"),z=file("cache");
  bool image=fault==Ok || fault==CacheIO;
  bool published=fault==Ok || fault==PngIO || fault==AfterCache;
  assert(p==(image?t.png:old));
  if (published) assert(Cache::decode(z,t.f.key,t.f.w,t.f.h,true)==t.pixels);
  else assert(z==old);
  if (published && (route==Shared || route==Detached || route==Early)) assert(z==t.entry);
  if (fault==Ok) {
    assert(c.png==p.size() && c.cache==z.size());
    assert(c.reads==(route==Replay ? 1+int(late) : 0));
    assert(c.checked==late);
    assert(c.disk && c.tail && !c.live && !c.cpu);
    bool holds=route!=Detached && route!=Replay;
    bool doneBeforeIO=route==Early || (route==Stable && c.firstWasFinal);
    assert(c.onDisk==(holds && (!doneBeforeIO || late)?c.chunk:0));
    assert(c.atTail==(late && holds?c.chunk:0));
    assert(c.copied==(route==Detached?t.f.size():0));
    assert(c.onDiskCPU==(route==Detached?t.f.size():0));
    assert(c.atTailCPU==(late && route==Detached?t.f.size():0));
    assert(c.atTail+c.atTailCPU==0 || late);
  }
  std::cout<<names[route]<<" late="<<late<<" fault="<<fault<<" PNG="<<c.png
           <<" cache="<<c.cache<<" stock_cache="<<(published?(z==t.entry?"same":"different"):"-")
           <<" held_disk="<<c.onDisk<<"+"<<c.onDiskCPU<<" held_tail="<<c.atTail<<"+"<<c.atTailCPU
           <<" detached="<<c.copied<<" png_reread="<<c.old<<" extra_raw="<<c.extra
           <<" cctx="<<c.cctx<<" raw_hashed="<<c.hashed<<" warned="<<c.warned<<'\n';
}

static void hits(const Truth& t,bool damage) {
  auto f=t.f;
  auto check=[&](Bytes z,bool ok) {
    save("cache",z);
    const Bytes old{9};
    save("frame",old);
    bool stock=Cache::decode(z,f.key,f.w,f.h,true).has_value();
    Cost c;
    bool accepted=hit(f,c);
    assert(accepted==ok && stock==ok);
    assert(file("frame")== (ok?t.png:old));
    assert(!fs::exists("p.tmp") && file("cache")==z);
    std::cout<<"hit="<<accepted<<" cache_read="<<c.input<<" PNG="<<c.png
             <<" decoded="<<c.decoded<<" dctx="<<c.dctx<<'\n';
  };
  check(t.entry,true);
  if (!damage) return;
  Bytes z=t.entry;
  z.back()^=1; // torn final checksum
  check(z,false);
  z=t.entry;
  z[64]^=1; // structurally valid, wrong digest
  fix_check(z);
  assert(Cache::decode(z,f.key,f.w,f.h,false)==t.pixels);
  check(z,false);
  z=t.entry;
  z[32]^=1;
  fix_check(z);
  check(z,false);
  z=t.entry;
  z.push_back(0);
  finish_header(z,z.size()-128);
  check(z,false);
  z=t.entry;
  z.resize(127);
  check(z,false);
}

int main(int argc,char** argv) {
  assert(std::getenv("PALLADION_RUNTIME_DIR"));
  assert(chdir(std::getenv("PALLADION_RUNTIME_DIR"))==0);
  std::cout<<std::unitbuf<<"zstd "<<ZSTD_versionString()<<" blake3 "<<blake3_version()<<'\n';
  if (argc==2 && std::string(argv[1])=="--stable-file") {
    for (auto [w,h,mode]:std::array<std::array<int,3>,7>{{
        {64,255,2},{512,64,1},{512,65,1},{1919,1079,2},{1920,1080,0},{1920,1080,1},{3840,2160,1}}}) {
      Truth t(w,h,mode);
      std::cout<<"frame "<<w<<"x"<<h<<" mode="<<mode<<" RGBA="<<t.f.size()
               <<" PNG="<<t.png.size()<<" entry="<<t.entry.size()
               <<" scratch="<<128+ZSTD_compressBound(t.f.size())<<'\n';
      for (Path p:{Early,Tee,Stable}) trial(t,p,false);
      trial(t,Stable,true);
      if (w==1920) {
        for (Fault fault:{CacheIO,PngIO,Gate,AfterCache,Stop}) trial(t,Stable,false,fault);
      }
      if (w==3840) hits(t,false);
    }
    std::puts("stable-file checks pass");
    return 0;
  }
  for (auto [w,h,mode]:std::array<std::array<int,3>,6>{{
      {1,1,2},{64,255,2},{512,64,1},{1919,1079,2},{1920,1080,0},{1920,1080,1}}}) {
    Truth t(w,h,mode);
    std::cout<<"frame "<<w<<"x"<<h<<" mode="<<mode<<" RGBA="<<t.f.size()
             <<" PNG="<<t.png.size()<<" entry="<<t.entry.size()
             <<" scratch="<<128+ZSTD_compressBound(t.f.size())<<'\n';
    for (Path p:{Shared,Detached,Early,Tee,Replay}) {
      trial(t,p,false);
      trial(t,p,true);
    }
    bool damage=mode==0;
    hits(t,damage);
    if (damage) {
      for (Path p:{Shared,Detached,Early,Tee,Replay})
        for (Fault fault:{CacheIO,PngIO,Gate,AfterCache,Stop}) trial(t,p,true,fault);
      trial(t,Replay,true,ReplayDamage);
    }
  }
  std::puts("frame-file checks pass");
}
