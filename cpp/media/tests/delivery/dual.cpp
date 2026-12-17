// Private CPU numerical and lifetime control. No timing, GPU, graph or codec.
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cfenv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>
#include <random>
#include <span>
#include <vector>
#include "palladion/media/video.h"

using U=std::uint32_t;
using Q=std::uint64_t;
using Byte=std::uint8_t;
using Bytes=std::vector<Byte>;
using Input=std::span<const Byte>;
using RGB=std::array<int,3>;
using Block=std::array<RGB,4>;
using namespace palladion::media;

// Unmodified arithmetic from csBuffer under two alternative UNORM models.
namespace stock {
using std::clamp;
using std::floor;
using uint=U;
struct uint2 { uint x,y; };
struct uint3 { uint x,y,z; };
struct float3 {
  float x,y,z;
  float3 operator+(float3 b) const { return {x+b.x,y+b.y,z+b.z}; }
  float3 operator*(float s) const { return {x*s,y*s,z*s}; }
  void operator+=(float3 b) { *this=*this+b; }
};
static float dot(float3 v,const float* r) { return v.x*r[0]+v.y*r[1]+v.z*r[2]; }
#include "rows.inc"
struct { Rows u; const Byte* src; size_t pitch; bool reciprocal; } gSource;
struct { U* nv12; } gBuffer;
static float3 texel(uint x,uint y) {
  auto p=gSource.src+y*gSource.pitch+4*x;
  auto value=[](Byte b){return gSource.reciprocal?b*(1.f/255.f):b/255.f;};
  return {value(p[0]),value(p[1]),value(p[2])};
}
#include "buffer.inc"
static Bytes convert(Input src,U w,U h,size_t pitch,bool reciprocal) {
  static_assert(std::endian::native==std::endian::little);
  gSource={rows(VideoFormat{w,h,{30,1}},w),src.data(),pitch,reciprocal};
  std::vector<U> words(w*h*3/8,0xeeeeeeee);
  gBuffer.nv12=words.data();
  for (U y=0;y<h/2;y++) for (U x=0;x<w/4;x++) csBuffer({x,y,0});
  Bytes out(w*h*3/2);
  std::memcpy(out.data(),words.data(),out.size());
  return out;
}
}

static const auto matrix=stock::rows(VideoFormat{4,2,{30,1}},4);
static const float* const rows[]={matrix.y,matrix.cb,matrix.cr};
enum Channel { Y,Cb,Cr };
constexpr int unit=1<<23, half=unit/2, radius=unit/2048;
struct Affine {
  int q[3],offset;
  Affine(int k):offset(int(rows[k][3])*unit) {
    for (int j=0;j<3;j++)
      q[j]=int(std::lround(double(rows[k][j])*unit/(k?1020:255)));
  }
  int operator()(RGB v) const {
    int z=offset+v[0]*q[0]+v[1]*q[1]+v[2]*q[2];
    assert(z>=0 && z<=255*unit-half);
    return z;
  }
};
static const Affine fixed[]={Y,Cb,Cr};
static int fast(int z) { return (z+half)>>23; }
static bool guarded(int z) { return std::abs((z&(unit-1))-half)<=radius; }

static RGB totals(const Block& b) {
  RGB v{};
  for (auto p:b) for (int j=0;j<3;j++) v[j]+=p[j];
  return v;
}

struct Profile {
  float norm[256];
  explicit Profile(bool reciprocal) {
    for (int i=0;i<256;i++) norm[i]=reciprocal?i*(1.f/255.f):i/255.f;
  }
  static int eval(int k,const float* c,bool reassociate=false) {
    auto r=rows[k];
    float x=c[0]*r[0],y=c[1]*r[1],z=c[2]*r[2];
    float v=(reassociate?x+(y+z):(x+y)+z)+r[3];
    return int(v+0.5f);
  }
  int luma(RGB p,bool other=false) const {
    float c[]={norm[p[0]],norm[p[1]],norm[p[2]]};
    return eval(Y,c,other);
  }
  int chroma(int k,const Block& b,bool sequential=false) const {
    float c[3];
    for (int j=0;j<3;j++) {
      float x=norm[b[0][j]],y=norm[b[1][j]],z=norm[b[2][j]],w=norm[b[3][j]];
      c[j]=(sequential?((x+y)+z)+w : (x+z)+(y+w))*.25f;
    }
    return eval(k,c);
  }
};
static const Profile div255(false),mul255(true);

// Count the complete sum lattice, not the much larger space of blocks.
// For each red+green residue, count blue values in a circular interval
// by searching in two adjacent periods of the sorted blue residues.
static Q countGuard(int k) {
  int n=k?1021:256;
  auto f=fixed[k];
  auto residue=[](int x) { return int(U(x)&(unit-1)); };
  std::vector<int> blue;
  for (int b=0;b<n;b++) {
    int x=residue(b*f.q[2]);
    blue.push_back(x);
    blue.push_back(x+unit);
  }
  std::sort(blue.begin(),blue.end());
  Q total=0;
  for (int r=0;r<n;r++) for (int g=0;g<n;g++) {
    int left=residue(half-radius-r*f.q[0]-g*f.q[1]);
    auto a=std::lower_bound(blue.begin(),blue.end(),left);
    auto b=std::upper_bound(a,blue.end(),left+2*radius);
    total+=b-a;
  }
  return total;
}
static void census() {
  Q flagged=0,miss=0,alternate=0,reordered=0;
  for (int i=0;i<(1<<24);i++) {
    RGB p{i>>16,(i>>8)&255,i&255};
    int z=fixed[Y](p),a=div255.luma(p),b=mul255.luma(p),c=div255.luma(p,true);
    miss+=a!=fast(z);
    alternate+=a!=b;
    reordered+=a!=c;
    flagged+=guarded(z);
    if (!guarded(z)) assert(fast(z)==a && b==a && c==a);
  }
  assert(flagged==countGuard(Y) && miss && alternate && reordered);
  std::printf("Y total=16777216 guard=%llu rawMiss=%llu reciprocal=%llu regroup=%llu\n",
              1ull*flagged,1ull*miss,1ull*alternate,1ull*reordered);
  std::printf("sum triples=%llu guardCb=%llu guardCr=%llu\n",
              1021ull*1021*1021,1ull*countGuard(Cb),1ull*countGuard(Cr));
}

// A rearrangement with the exact same RGB channel sums but a different
// rounded result defeats every converter keyed by the integer sums alone.
static Block permutedTie() {
  const Block seed={RGB{45,116,103},RGB{166,147,28},RGB{165,180,171},RGB{19,220,122}};
  int a=div255.chroma(Cb,seed,true),b=div255.chroma(Cb,seed);
  assert(a==108 && b==109);
  assert(div255.luma({9,198,149})==148 && mul255.luma({9,198,149})==149);
  std::mt19937 rng(17);
  Block p=seed;
  for (int i=0;i<1000000;i++) {
    auto alt=p;
    std::swap(alt[1],alt[2]);
    for (int k:{Cb,Cr}) {
      int x=div255.chroma(k,p),y=div255.chroma(k,alt);
      if (x==y) continue;
      int z=fixed[k](totals(p));
      assert(guarded(z) && totals(p)==totals(alt));
      std::printf("transpose k=%d original=%d transposed=%d fast=%d at=%d",k,x,y,fast(z),i);
      for (auto pixel:p) std::printf(" (%d,%d,%d)",pixel[0],pixel[1],pixel[2]);
      std::puts("");
      return p;
    }
    if (i<4096) {
      // Rearrange channels at the known near-half sums, biasing the
      // search but not the two profile comparisons on the full images.
      for (int c=0;c<3;c++) {
        int first=rng()%4,second=(first+1+rng()%3)%4;
        int sum=p[first][c]+p[second][c];
        int lo=std::max(0,sum-255),hi=std::min(255,sum);
        p[first][c]=lo+rng()%(hi-lo+1);
        p[second][c]=sum-p[first][c];
      }
    } else for (auto& pixel:p) for (int& v:pixel) v=rng()&255;
  }
  std::abort();
}

struct Work {
  Q calls=0,source=0,delivered=0,peak=0,blocks=0,ambiguous=0;
  Q guard[3]{},wrong[3]{},profile[3]{},sequential[3]{};
};
struct Abort {};
// Emulate the tight pipe order. An accepted prefix on failure remains
// charged. No partial CPU result is offered to a second sink.
struct Audit {
  Input want;
  size_t fail;
  void put(Input data,Work& s) {
    assert(s.delivered+data.size()<=want.size());
    size_t n=std::min(data.size(),fail-s.delivered);
    assert(std::equal(data.begin(),data.begin()+n,want.begin()+s.delivered));
    s.delivered+=n;
    ++s.calls;
    if (n!=data.size()) throw Abort{};
  }
};

enum Policy {Table,Guard,Unknown};
enum class Status {Ok,Invalid,Unproven,Stopped};
static Status run(Input src,U w,U h,size_t pitch,const Profile& fp,Policy policy,
                  bool band,Audit sink,Work& s) {
  if (!w || !h || w%4 || h%2 || w>16384 || h>16384 || pitch<4*w ||
      pitch>src.size()/h) return Status::Invalid;
  // Unknown is a discovery-only control; it may not deliver even a
  // partial prefix if a profile-specific rounding decision is needed.
  bool probe=policy==Unknown;
  const size_t ySize=probe?0:(band?2u:h)*w;
  Bytes staged(probe?0:ySize+w*h/2);
  s.peak=staged.size();
  const auto& alt=&fp==&div255?mul255:div255;
  try {
    for (U y=0;y<h;y+=2) {
      for (U x=0;x<w;x+=2) {
        Block b;
        for (U i=0;i<4;i++) {
          auto p=src.data()+(y+i/2)*pitch+(x+i%2)*4;
          b[i]={p[0],p[1],p[2]};
        }
        ++s.blocks;
        s.source+=16;
        bool near=false;
        auto emit=[&](int k,RGB values,size_t dst) {
          // Float table alone, or a guarded integer lane. The additional
          // candidate/profile comparisons are oracle accounting only.
          int value;
          if (policy==Table) value=k?fp.chroma(k,b):fp.luma(values);
          else {
            int z=fixed[k](values);
            bool needs=guarded(z);
            near|=needs;
            if (needs && probe) throw Status::Unproven;
            if (probe) return;
            int reference=k?fp.chroma(k,b):fp.luma(values);
            int other=k?alt.chroma(k,b):alt.luma(values);
            int planes=k?fp.chroma(k,b,true):reference;
            s.guard[k]+=needs;
            s.wrong[k]+=reference!=fast(z);
            s.profile[k]+=reference!=other;
            s.sequential[k]+=reference!=planes;
            value=needs?reference:fast(z);
            assert(value==reference);
            if (!needs) assert(other==value && planes==value);
          }
          staged.at(dst)=Byte(value);
        };
        for (U i=0;i<4;i++) emit(Y,b[i],((band?0:y)+i/2)*w+x+i%2);
        auto v=policy==Table?RGB{}:totals(b);
        emit(Cb,v,ySize+y/2*w+x);
        emit(Cr,v,ySize+y/2*w+x+1);
        s.ambiguous+=near;
      }
      if (band && !probe) sink.put(Input(staged).first(ySize),s);
    }
    if (!probe) sink.put(Input(staged).subspan(band?ySize:0),s);
    return Status::Ok;
  } catch (Abort&) { return Status::Stopped; }
    catch (Status outcome) { return outcome; }
}
static void triple(const char* label,const Q* n) {
  std::printf(" %s=%llu/%llu/%llu",label,1ull*n[0],1ull*n[1],1ull*n[2]);
}

static void frame(const char* label,U w,U h,int kind,Block tie,bool padded=false) {
  size_t pitch=padded?(w*4+255)/256*256:4*w;
  Bytes src(pitch*h,0xcc);
  std::mt19937 rng(354);
  for (U y=0;y<h;y++) for (U x=0;x<w;x++) {
    RGB c{};
    switch (kind) {
      case 0: c={113,105,105}; break;
      case 1: for (int& v:c) v=rng()&255; break;
      case 2: c={9,198,149}; break;
      case 3: {
        U j=(y%2)*2+(x%2);
        if ((x%4)>=2 && (j==1 || j==2)) j=3-j;
        c=tie[j]; break;
      }
      case 4: c={int(x%256),int(y%256),int((x/3+y*2)%256)}; break;
      default: std::abort();
    }
    auto p=src.data()+y*pitch+4*x;
    for (int j=0;j<3;j++) p[j]=Byte(c[j]);
    p[3]=255;
  }
  auto untouched=src;
  auto a=stock::convert(src,w,h,pitch,false);
  auto b=stock::convert(src,w,h,pitch,true);
  auto check=[&](Policy policy,bool band,const Profile& fp,const Bytes& reference) {
    Work s;
    auto outcome=run(src,w,h,pitch,fp,policy,band,{reference,SIZE_MAX},s);
    assert(outcome==Status::Ok && s.delivered==reference.size() && s.source==4ull*w*h);
    return s;
  };
  auto table=check(Table,false,div255,a);
  auto guardedDiv=check(Guard,true,div255,a);
  auto guardedMul=check(Guard,true,mul255,b);
  Work discovery;
  auto proof=run(src,w,h,pitch,div255,Unknown,false,{a,SIZE_MAX},discovery);
  assert(!discovery.delivered && !discovery.peak);
  assert(proof==(guardedDiv.ambiguous?Status::Unproven:Status::Ok));
  Q diff=0;
  for (size_t i=0;i<a.size();i++) diff+=a[i]!=b[i];
  assert(diff==std::accumulate(guardedDiv.profile,guardedDiv.profile+3,Q(0)));
  if (kind==2) assert(guardedDiv.profile[Y]==Q(w)*h);
  if (kind==3) assert(guardedDiv.ambiguous==guardedDiv.blocks);
  if (kind==0) assert(!guardedDiv.ambiguous);
  assert(src==untouched && table.peak==a.size());
  std::printf("%s %ux%u pitch=%zu rgba=%llu whole=%llu/%llu band=%llu/%llu uncertain=%llu/%llu prescan_B=%llu",
      label,w,h,pitch,1ull*table.source,1ull*table.peak,1ull*table.calls,1ull*guardedDiv.peak,
      1ull*guardedDiv.calls,1ull*guardedDiv.ambiguous,1ull*guardedDiv.blocks,1ull*discovery.source);
  triple("guard",guardedDiv.guard);
  triple("Q23vsDiv",guardedDiv.wrong);
  triple("Q23vsMul",guardedMul.wrong);
  triple("divVsMul",guardedDiv.profile);
  triple("bufferVsPlanes",guardedDiv.sequential);
  std::puts("");
}

static void failures() {
  Bytes src(8*4*4,105);
  auto yuv=stock::convert(src,8,4,32,false);
  for (bool band:{false,true}) for (size_t stop:{0,5,17,32,39,47}) {
    Work s;
    auto r=run(src,8,4,32,div255,Guard,band,{yuv,stop},s);
    assert(r==Status::Stopped && s.delivered==stop);
    if (stop<16) assert(s.source==(band?64:128));
  }
  Work s;
  for (auto [w,h,p]:std::array<std::array<U,3>,5>{{{0,4,32},{7,4,32},{8,3,32},{8,4,31},{8,4,33}}})
    assert(run(src,w,h,p,div255,Table,true,{yuv,SIZE_MAX},s)==Status::Invalid);
  assert(!s.source && !s.delivered);
  std::puts("12 stopped-prefix + 5 admission controls pass");
}

int main() {
  static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float)==4);
  assert(std::fegetround()==FE_TONEAREST);
  std::setvbuf(stdout,nullptr,_IOLBF,0);
  for (auto r:fixed)
    std::printf("Q23 %d %d %d offset=%d\n",r.q[0],r.q[1],r.q[2],r.offset);
  census();
  auto tie=permutedTie();
  failures();
  frame("flat",1920,1080,0,tie);
  frame("noise",1920,1080,1,tie);
  frame("everyY",1920,1080,2,tie);
  frame("everyUV",1920,1080,3,tie);
  frame("ramp",1916,1078,4,tie,true);
  frame("4k",3840,2160,1,tie);
  std::puts("dual checks pass");
}
