// Standalone numerical experiment. PDL1 as documented in tests/reference/PDL-FORMAT.md.
// Only for the two pinned, trusted inputs. W-illus is flattened as in flat_illus.py.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <vector>
namespace model {
using namespace std;
using U = uint32_t;
using L = uint64_t;
using RGB = array<U,3>;
constexpr U one = 1<<24;
constexpr L full = ~L(0);

struct P { float x,y; };
struct Matrix {
  float a,b,c,d,e,f;
  P operator()(P p) const { return {a*p.x+c*p.y+e,b*p.x+d*p.y+f}; }
};
struct Header {
  U magic, ver; float w,h; U frames; float fps;
  U nv,np,npath,ns,npaint,nn,ng,flags,bg,pad;
};
struct Path { U v,n,p,count; float box[4]; };
struct Stop { float offset; U rgba; };
struct Ink { U kind,rgba; float misc[12]; U s,n,spread,pad; };
struct Draw { U type,path,paint,rule,group; Matrix local; float alpha; U unused[4]; };
struct Group { Matrix m; float alpha; };
static_assert(sizeof(Header)==64 && sizeof(Draw)==64 && sizeof(Ink)==72 && sizeof(Group)==28);
template<class T> vector<T> read(ifstream& f, size_t n) {
  vector<T> out(n);
  if(n) f.read(reinterpret_cast<char*>(out.data()),n*sizeof(T));
  assert(f); return out;
}
struct List {
  Header h;
  vector<uint8_t> verbs;
  vector<P> points;
  vector<Path> paths;
  vector<Ink> inks;
  vector<Draw> draws;
  vector<Group> groups;
  explicit List(const char* file) {
    ifstream f(file,ios::binary);
    h=read<Header>(f,1).front();
    assert(h.magic==0x314c4450 && h.ver==1 && h.w==1920 && h.h==1080);
    verbs=read<uint8_t>(f,(h.nv+3)&~3u);
    points=read<P>(f,h.np);
    paths=read<Path>(f,h.npath);
    auto stops=read<Stop>(f,h.ns);
    inks=read<Ink>(f,h.npaint);
    for(auto& p:inks) if(p.kind) {
      p.rgba=0;
      for(U b=0;b<32;b+=8) {
        double sum=0;
        for(U i=p.s;i<p.s+p.n;++i) sum+=(stops.at(i).rgba>>b)&255;
        p.rgba |= (p.n ? U(nearbyint(sum/p.n)) : U(b==24)*255)<<b;
      }
    }
    vector<float> opacity;
    for(auto d:read<Draw>(f,h.nn)) {
      if(d.type==1) opacity.push_back(bit_cast<float>(d.paint));
      else if(d.type==2) { assert(!opacity.empty()); opacity.pop_back(); }
      else {
        assert(!d.type && d.rule<2);
        double a=d.alpha;
        for(float v:opacity) a*=v;
        d.alpha=float(a);
        draws.push_back(d);
      }
    }
    groups=read<Group>(f,L(h.ng)*h.frames);
    assert(opacity.empty() && f.peek()==EOF);
  }
};

struct Stats {
  L draws=0, scanned=0, segments=0, crossings=0, sortBound=0, runs=0, events=0, peakEvents=0;
};
struct Event { int x; U draw; L mask; };
using Rows=vector<vector<Event>>;
struct Edge { int x,y; };
struct Line { Edge a,b; };
struct Sweep {
  int w,h;
  Stats& st;
  Rows rows;
  vector<vector<Line>> bands;
  vector<int> ys,changes;
  vector<Line>* capture=nullptr;
  Sweep(int width,int height, Stats& s): w(width),h(height),st(s),rows(h),bands(h) {}
  void line(P p,P q) {
    ++st.segments;
    auto snap=[](P z) { return Edge{int(lround(z.x*1024)),int(lround(z.y*1024))}; };
    Edge a=snap(p),b=snap(q);
    if(capture) { capture->push_back({a,b}); return; }
    if(a.y==b.y) return;
    int lo=max(0,min(a.y,b.y)), hi=min(h*1024,max(a.y,b.y));
    if(lo>=hi) return;
    for(int y=lo/1024;y<=(hi-1)/1024;++y) {
      if(bands[y].empty()) ys.push_back(y);
      bands[y].push_back({a,b});
    }
  }
  // Bound deviation from the straight chord via degree-elevated linear controls.
  void cubic(P a,P b,P c,P d,int depth=0) {
    auto flat=[](P p,P r,P q) {
      float x=3*r.x-2*p.x-q.x,y=3*r.y-2*p.y-q.y;
      return x*x+y*y<=.15f*.15f;
    };
    if(flat(a,b,d) && flat(d,c,a)) return line(a,d);
    assert(depth<24);
    auto mid=[](P x,P y){ return P{(x.x+y.x)/2,(x.y+y.y)/2}; };
    P ab=mid(a,b),bc=mid(b,c),cd=mid(c,d),u=mid(ab,bc),v=mid(bc,cd),m=mid(u,v);
    cubic(a,ab,u,m,depth+1); cubic(m,v,cd,d,depth+1);
  }
  void flatten(const List& l,Draw d,Matrix m) {
    auto path=l.paths.at(d.path);
    U pos=path.p;
    auto point=[&]() {
      P p=m(d.local(l.points.at(pos++)));
      return P{p.x*w/l.h.w,p.y*h/l.h.h};
    };
    P start{},p{}; bool open=false;
    auto close=[&](){ if(open) line(p,start); open=false; p=start; };
    for(U i=path.v;i<path.v+path.n;++i) {
      auto v=l.verbs.at(i);
      if(v==0){ close(); p=start=point(); open=true; }
      else if(v==4) close();
      else {
        open=true;
        if(v==1) { auto q=point(); line(p,q); p=q; }
        else if(v==2) {
          auto q=point(),r=point();
          cubic(p,{(p.x+2*q.x)/3,(p.y+2*q.y)/3},{(r.x+2*q.x)/3,(r.y+2*q.y)/3},r); p=r;
        } else {
          assert(v==3);
          auto q=point(),r=point(),s=point(); cubic(p,q,r,s); p=s;
        }
      }
    }
    close(); assert(pos==path.p+path.count);
  }
  void finish(U draw,U rule) {
    // S1 standard pattern, order by y; 4 point positions on stratum boundaries.
    constexpr int sx[64]={11,109,61,125,85,41,31,67,48,79,99,21,9,117,91,33,
      45,63,1,101,119,73,27,87,112,55,43,23,107,71,83,13,
      47,123,103,5,29,89,69,53,16,105,75,35,57,127,93,3,
      15,77,37,115,51,95,25,111,80,59,65,7,121,19,97,39};
    for(int y:ys) {
      changes.clear();
      for(auto [a,b]:bands[y]) {
        int dir=a.y<b.y;
        if(!dir) swap(a,b);
        int64_t dy=b.y-a.y,dx=b.x-a.x;
        int lo=clamp((a.y-1024*y)/16,0,64),hi=clamp((b.y-1024*y+15)/16,0,64);
        for(int k=lo;k<hi;++k) {
          int yy=1024*y+16*k+(k%16==8?0:8);
          if(yy<a.y || yy>=b.y) continue;
          int64_t num=(a.x-8*sx[k])*dy+dx*(yy-a.y);
#ifdef FRONT_STUDY
          int x=num<0?0:int(min<int64_t>(w,1+num/(1024*dy)));
#else
          int x=num<=0?0:int(min<int64_t>(w,(num+1024*dy-1)/(1024*dy)));
#endif
          changes.push_back(x*128+2*k+dir);
        }
      }
      bands[y].clear(); st.crossings+=changes.size();
      st.sortBound+=changes.size()*bit_width(changes.size());
      sort(changes.begin(),changes.end());
      int winding[64]={};
      L mask=0;
      for(size_t i=0;i<changes.size();) {
        int x=changes[i]/128;
        L prev=mask;
        do {
          int e=changes[i++], k=(e/2)%64;
          winding[k]+=(e&1)?1:-1;
          if(rule?(winding[k]&1):winding[k]) mask|=L(1)<<k;
          else mask&=~(L(1)<<k);
        } while(i<changes.size() && changes[i]/128==x);
        if(prev!=mask) {
          rows[y].push_back({x,draw,mask});
          st.runs+=(mask!=0);
        }
      }
      assert(!mask);
    }
    ys.clear();
  }
};
struct Paint { RGB c; U a; };
inline Paint paint(U rgba,float alpha,bool edit) {
  Paint p;
  p.a=U(lround(double(rgba>>24)*alpha*one/255));
  for(int i=0;i<3;i++) {
    U ch=(rgba>>(i*8))&255;
    if(edit) ch=255-ch;
    p.c[i]=U((L(ch)*p.a+127)/255);
  }
  return p;
}
inline RGB over(RGB back,Paint p) {
  for(int i=0;i<3;++i) back[i]=p.c[i]+U((L(back[i])*(one-p.a)+one/2)/one);
  return back;
}
inline U pack(array<L,3> sums) {
  U word=0xff000000;
  for(int i=0;i<3;++i) word |= U((255*sums[i]+32*one)/(64*one))<<(8*i);
  return word;
}
} // namespace model
