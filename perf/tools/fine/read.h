#pragma once
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cmath>

// Per pass: count events, not durations. Join with the uninstrumented time of
// that pass on that frame, never with the times of this recording.
namespace fine {
enum Type { Weak, Full, Dark, Level, Plane, Cells, Blur, Hard, Other, Count };
using Row = std::array<unsigned long long, Count>;
using U10 = std::uint32_t;

inline Type test(const U10* p) {
  U10 l = 0, h = 0;
  for (int i=0; i<32; i+=2) {
    l = std::max(l,p[i]); h = std::max(h,p[i+1]);
    if (p[i]+p[i+1]>65535u) return Hard;
  }
  if (!l && !h) return Weak;
  if (!h) return Full;
  if (!l) return Dark;
  if (l+h<=65535u) return Level;
  // Alternating projections onto the 16 slabs for a single affine field.
  // A witness counts only if the field really is in every interval.
  double a=32768., b=0., c=0.;
  for (int k=0; k<12; ++k) {
    bool fits=true;
    for (int i=0; i<16; ++i) {
      double x=(i%4)-1.5,y=(i/4)-1.5;
      const double f=a+b*x+c*y;
      double d=std::clamp(f,double(p[2*i]),65535.-double(p[2*i+1]))-f;
      if (std::abs(d)<=.5) continue;
      fits=false;
      d/=1.+x*x+y*y;
      a+=d; b+=x*d; c+=y*d;
    }
    if (fits) return Plane;
  }
  return Cells;
}
inline Type add(Type x, Type y) {
  if (x==Weak) return y;
  if (y==Weak || x==y) return x;
  return std::max({x,y,Level});
}
inline void report(long long frame) {
  const U10* things = data + tiles*stride;
  if (things[draws*24]) {std::fprintf(stderr,"probe beyond grid\n"); std::abort();}
  static FILE* out = std::fopen(std::getenv("PLD_FINE"), "w");
  if (!out) std::abort();
  std::array<Row,64> stats{};
  for (unsigned t=0; t<tiles; ++t) {
    const U10* p=data+t*stride;
    const bool blur=p[48] && !p[49];
    const bool mixed=p[51] && (p[448]!=~p[449] || p[450]);
    bool bends=false;
    for (int j=0; j<3; ++j) bends |= p[451+2*j]+p[452+2*j]>65535u+572u;
    Type group=Weak;
    for (unsigned i=0; i<8; ++i) {
      auto cls = test(p+64+32*i);
      if (cls==Hard && blur) cls=Blur;
      group=add(group,cls);
      for (unsigned q=0;q<4;++q) {
        stats[q][cls]+=p[i*4+q];
        stats[30+i][cls]+=p[i*4+q];
      }
      if (p[56+i]) {
        const auto kind=p[457+i];
        const unsigned rays=p[i*4]+p[i*4+1]+p[i*4+2]+p[i*4+3];
        // Overlapping evidence. 49/50 are multiple draws or partial cover;
        // 51/52 partial visibility; 53/54 small source; 55/56 glossy bend.
        const bool flags[4]={mixed, bool(kind&1u), (kind&6u)==2u, bends && bool(kind&8u)};
        for (int q=0; q<4;++q) if (flags[q]) {
          ++stats[49+2*q][cls]; stats[50+2*q][cls]+=rays;
        }
        if (p[51] && !mixed) {
          ++stats[bends?57:58][cls];
          for (int q=0;q<4;++q) stats[59+q][cls]+=p[i*4+q];
        }
        ++stats[4][cls]; ++stats[20+i][cls];
        if (blur) ++stats[28][cls];
      }
    }
    for (unsigned q=0; q<2; ++q) stats[5+q][group]+=p[38+q];
    stats[7][group]+=p[54];
    stats[8][group]+=p[55];
    Type sky=Weak;
    for (unsigned i=8; i<12; ++i) sky=add(sky,test(p+64+32*i));
    if (sky==Hard && blur) sky=Blur;
    if (p[50]) {++stats[9][sky]; if (blur) ++stats[29][sky];}
    for (unsigned q=0; q<6; ++q) {
      // A key has another camera: do not grant any sharing there.
      stats[10+q][q>=4 ? Other : p[50] ? sky : Other]+=p[32+q];
    }
    for (unsigned q=0; q<6; ++q) stats[16+q+(q>=4?18:0)][sky]+=p[40+q];
    for (unsigned q=0; q<2; ++q) stats[40+q][p[50]?sky:Other]+=p[46+q];
    if (p[51]) {
      ++stats[42][group];
      if (p[48]) ++stats[43][group];
      if (blur) ++stats[44][group];
      if (p[50]) ++stats[45][sky];
    }
    if (p[49]) ++stats[46][group];
    if (p[50]) ++stats[47][group];
    if (p[54]) ++stats[48][group];
  }
  for (unsigned i=0; i<stats.size(); ++i) {
    if (stats[i]==Row{}) continue;
    std::fprintf(out,"%lld %u",frame,i);
    for (auto n:stats[i]) std::fprintf(out," %llu",n);
    std::fprintf(out,"\n");
  }
  for (unsigned i=0; i<draws*8; ++i) {
    const U10* p=things+3*i;
    if (p[0]) std::fprintf(out,"%lld d %u %u %u %u\n",frame,i,p[0],p[1],p[2]);
  }
  std::fflush(out);
}
}
