// Conservative 8x8 exception proof over groups of existing PDL positions.
#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/thread_pool.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
using namespace palladion::render::tier0;
using N=uint64_t;
using Record=std::array<uint16_t,8>;
#include "pq-half.inc"
void check(bool ok,const char* msg) { if(!ok) throw std::runtime_error(msg); }

using U=uint32_t;
using Map=std::vector<uint8_t>; // one bit per 8x8
U span(U w) {
  U lo=(w>>4)&63,hi=(w>>10)&63;
  check(lo%4==0 && hi%4==3 && lo<=hi,"unaligned span");
  return (65535u<<(lo/4))&((1u<<(1+hi/4))-1);
}
uint8_t block(U cells) {
  // Pair horizontal 4x4s, compact the even bits into one byte.
  U m=(cells|(cells>>1))&0x5555;
  m=(m|(m>>1))&0x3333;
  m=(m|(m>>2))&0x0f0f;
  return uint8_t(m|(m>>4));
}
size_t byte(const StripBuffer& s,size_t t) {
  return (t/s.tiles_x/2)*s.tiles_x+t%s.tiles_x;
}
struct Scan {
  N groups=0,headers=0,first=0,second=0,refs=0,pops=0;
  N paint=0,data=0,offsets=0,post=0,pattern=0,peak=0;
  N resets=0,hidden=0;
  std::array<std::vector<U>,16> at;
  bool equal(const StripBuffer& a,const StripBuffer& b,const U* h,const U* g,
             U i,U j,U cell,U w,bool& reset) {
    ++pops;
    U v=a.commands[2*i],op=v&15;
    if(op!=(w&15)) return false;
    auto& p=a.paints[v>>16];
    auto& q=b.paints[w>>16];
    bool complex=(h[3]>>cell)&1;
    // p.color.a feeds point transmission even for fixed-point fragments.
    auto bits=[](float f){ return std::bit_cast<U>(f); };
    ++paint;
    if(p.flags!=q.flags) return false;
    ++paint;
    if(bits(p.color[3])!=bits(q.color[3])) return false;
    for(int k=0;k<(complex?4:3);++k) {
      ++paint;
      if(complex ? p.fixed[k]!=q.fixed[k] : bits(p.color[k])!=bits(q.color[k])) return false;
    }
    if(op==kOpFill) {
      reset=(p.flags&kPaintOpaque) && p.color[3]==1.f;
      return true;
    }
    U stride=op==kOpMask?8:2;
    offsets+=2;
    size_t l=N(h[2])+a.commands[2*i+1]+stride*(4*cell-((v>>4)&63));
    size_t r=N(g[2])+b.commands[2*j+1]+stride*(4*cell-((w>>4)&63));
    check(l+4*stride<=a.data.size() && r+4*stride<=b.data.size(),"payload bounds");
    for(U k=0;k<4*stride;++k) {
      ++data;
      if(a.data[l+k]!=b.data[r+k]) return false;
    }
    return true;
  }
  void compare(const StripBuffer& a,const StripBuffer& b,Map& hot,bool suffix=false) {
    check(a.width==b.width && a.height==b.height && a.wide_w==64 && b.wide_w==64 &&
          a.width%64==0 && a.height%8==0 && a.tiles.size()==b.tiles.size() &&
          a.tiles.size()==8*hot.size(),"grid");
    pattern+=9; // one sample-bits word and four pairs of position coordinates
    if(a.sample_bits!=b.sample_bits || a.positions!=b.positions) {
      std::fill(hot.begin(),hot.end(),255);
      return;
    }
    for(size_t t=0;t<a.tiles.size()/4;++t) {
      ++groups;
      auto& marked=hot[byte(a,t)];
      if(marked==255) continue;
      auto h=&a.tiles[4*t],g=&b.tiles[4*t];
      headers+=2;
      if(!(h[1]|g[1])) continue;
      marked|=block(h[3]^g[3]);
      if(marked==255) continue;
      U live=0;
      for(U k=0;k<8;++k) if(!(marked&(1u<<k))) live|=3u<<(2*k);
      for(auto& q:at) q.clear();
      for(U i=h[0];i<h[0]+h[1];++i) {
        ++first;
        for(U m=span(a.commands[2*i])&live;m;m&=m-1) {
          at[std::countr_zero(m)].push_back(i);
          ++refs;
        }
      }
      U read[16]{};
      auto reject=[&](U k) {
        marked|=1u<<(k/2);
        live&=~(3u<<(k&~1u));
      };
      for(U step=0;step<g[1] && live;++step) {
        U j=g[0]+(suffix?g[1]-1-step:step);
        ++second;
        U w=b.commands[2*j];
        U m=span(w)&live;
        while(m) {
          U k=std::countr_zero(m);
          m&=m-1;
          if(read[k]==at[k].size()) {
            reject(k);
            m&=live;
            continue;
          }
          auto rank=read[k]++;
          U i=at[k][suffix?at[k].size()-1-rank:rank];
          bool reset=false;
          if(!equal(a,b,h,g,i,j,k,w,reset)) {
            reject(k);
            m&=live;
          } else if(suffix && reset) {
            // The matched fill overwrites all 16 pixels and point
            // transmittances. Keep testing the other half of the pair.
            ++resets;
            hidden+=at[k].size()-read[k];
            live&=~(1u<<k);
          }
        }
      }
      for(U m=live;m;m&=m-1) {
        ++post;
        U k=std::countr_zero(m);
        if(read[k]!=at[k].size()) reject(k);
      }
    }
    N mem=0;
    for(auto& q:at) mem+=4*q.capacity();
    peak=std::max(peak,mem);
  }
};
#ifdef PQ_BLANK
#include "blank.h"
#elif defined(PQ_ANCHOR)
#include "anchor.h"
#else
void controls() {
  check(from_half(to_half(1.f))==1,"half conversion");
  for(U k=0;k<16;++k) check(block(1u<<k)==1u<<(k/2),"cell projection");
  StripBuffer a;
  a.width=64; a.height=8; a.tiles_x=1; a.tiles_y=2;
  auto& pat=standard_pattern();
  a.positions=pat.positions;
  for(int k=0;k<4;++k) a.sample_bits|=U(pat.bits[k])<<(8*k);
  a.tiles={0,2,0,0, 0,0,0,0};
  Paint p{};
  p.color[0]=p.color[3]=.5f; p.fixed[0]=p.fixed[3]=1u<<23;
  a.paints={p,p};
  a.paints[1].color[0]=0;
  a.paints[1].fixed[0]=0;
  a.commands={command_word(kOpAlpha,0,15,0),0,command_word(kOpFill,8,15,1),0};
  a.data.resize(32,0x01010101);
  auto expect=[&](const StripBuffer& x,const StripBuffer& y,U bits,const char* msg) {
    Map m(1);
    Scan s;
    s.compare(x,y,m);
    check(m[0]==bits,msg);
  };
  auto b=a;
  b.paints[0].entity=42;
  expect(a,b,0,"entity-only forced general");
  b.paints[0].color[0]=std::nextafter(.5f,0.f);
  expect(a,b,3,"active float bits");
  b=a; b.data[31]^=1;
  expect(a,b,2,"alpha point payload");
  b=a; std::swap(b.commands[0],b.commands[2]);
  expect(a,b,2,"order at overlap");
  b=a; b.tiles[3]=4;
  expect(a,b,2,"complexity");
  auto c=b;
  c.paints[1].fixed[2]=1;
  expect(b,c,2,"active fixed bits");
  c=b; c.paints[1].color[3]=std::nextafter(.5f,0.f);
  expect(b,c,2,"point alpha even in complex");
  b=a; b.paints[0].flags=kPaintOpaque;
  expect(a,b,3,"paint flags");
  b=a; b.tiles[1]=1;
  expect(a,b,2,"missing draw"); expect(b,a,2,"inserted draw");
  b=a; b.sample_bits^=1;
  expect(a,b,255,"sample bit change");
  b=a; std::swap(b.positions[0],b.positions[1]);
  expect(a,b,255,"sample position change");
  b=a; b.tiles[1]=3;
  b.commands={command_word(kOpAlpha,0,7,0),0,command_word(kOpAlpha,8,15,0),16,
              command_word(kOpFill,8,15,1),0};
  b.data.insert(b.data.begin(),8,0);
  b.tiles[2]=8;
  expect(a,b,0,"harmless span cuts and relocation");
  a.commands[0]=command_word(kOpMask,0,15,0);
  a.data.resize(128,~0u);
  b=a; b.data[127]^=1u<<31;
  expect(a,b,2,"last mask bit");
  b.data[32]^=1;
  expect(a,b,3,"odd-cell rejection cannot skip later cells");
  // Earlier mask differs in two blocks. The second is hidden by a
  // true opaque Fill; a near-one alpha which rounds to half one is not.
  a.tiles[3]=b.tiles[3]=15;
  auto suffix=[&](float alpha,U bits) {
    for(auto* v:{&a,&b}) {
      auto& paint=v->paints[1];
      paint.color[3]=alpha;
      paint.flags=alpha==1?kPaintOpaque:0;
      paint.fixed[3]=U(std::lround(alpha*(1u<<24)));
    }
    Map m(1);
    Scan s;
    s.compare(a,b,m,true);
    check(m[0]==bits,"opaque prefix proof");
  };
  suffix(std::nextafter(1.f,0.f),3);
  suffix(1,1);
  // Even under identical opaque cover the complexity guard survives.
  b.tiles[3]^=4;
  suffix(1,3);
  b.tiles[3]^=4;
  for(auto* v:{&a,&b}) {
    v->commands[2]=command_word(kOpAlpha,8,15,1);
    v->commands[3]=128;
    for(int col=8;col<16;++col) {
      v->data.push_back(~0u);
      v->data.push_back(0); // rounded full coverage, uncovered points
    }
  }
  suffix(1,3);
}
constexpr U W=1920,H=1080,pixels=W*H,blocks=pixels/64;
struct Trial {
  Map wide=Map(blocks/8),spans=wide,exact=wide,truth=wide;
  std::vector<Record> initial;
  std::vector<uint8_t> changed;
  Scan proof;
  N headers=0,commands=0,overflows=0,anchorBytes=0;
  void mark(const StripBuffer& s) {
    for(size_t t=0;t<s.tiles.size()/4;++t) {
      ++headers;
      auto h=&s.tiles[4*t];
      if(!h[1]) continue;
      auto i=byte(s,t);
      wide[i]=255;
      if(spans[i]==255) continue;
      U active=0;
      for(U j=h[0];j<h[0]+h[1];++j) {
        ++commands;
        active|=span(s.commands[2*j]);
        if(active==65535) break;
      }
      spans[i]|=block(active);
    }
  }
  // Only the oracle sees the result; it never feeds the decision.
  void observe(const Overlay& o,bool first) {
    overflows+=o.overflows;
    if(first) { initial.resize(pixels); changed.resize(pixels); }
    for(U i=0;i<pixels;++i) {
      Record r;
      for(U k=0;k<4;++k) {
        r[k]=to_half(o.rgba[i*4+k]);
        r[k+4]=to_half(o.alpha_at[i*4+k]);
      }
      if(first) initial[i]=r;
      else if(r!=initial[i]) {
        changed[i]=1;
        auto x=i%W,y=i/W;
        auto idx=y/8*(W/64)+x/64;
        U bit=1u<<((x%64)/8);
        check((wide[idx]&spans[idx]&exact[idx]&bit)!=0,"false negative");
        truth[idx]|=bit;
      }
    }
  }
  void report(const std::string& name,U start,U count) {
    N diff=0;
    for(auto c:changed) diff+=c;
    auto sum=[](const Map& m) {
      N n=0;
      for(auto b:m) n+=std::popcount(b);
      return n;
    };
    auto& p=proof;
    N reads=p.pattern*2+4*p.headers+p.first+p.second+p.pops+p.offsets+2*(p.paint+p.data);
    std::cout<<name<<'\t'<<start<<'\t'<<count;
    for(N n:{diff,sum(truth),sum(wide),sum(spans),sum(exact),headers,commands,
             p.groups,p.headers,p.first,p.second,p.refs,p.pops,p.paint,p.data,p.offsets,p.post,
             p.pattern,reads,p.peak,anchorBytes,overflows}) std::cout<<'\t'<<n;
    if(name=="suffix") std::cout<<'\t'<<p.resets<<'\t'<<p.hidden;
    std::cout<<std::endl;
  }
};
void run(const std::string& name,const char* path) {
  using namespace palladion::perf;
  auto file=pdl::read(path);
  check(name=="flat" || name=="math" || name=="fade" || name=="suffix","case");
  check(file.frame_count==((name=="flat" || name=="suffix")?60:120),"length");
  ThreadPool pool{1};
  StripBuilder builder{pool};
  StripBuffer anchor,now;
  Overlay o;
  for(U start=0;start<file.frame_count;start+=8) {
    U count=std::min(8u,file.frame_count-start);
    Trial p;
    for(U k=0;k<count;++k) {
      auto list=pdl::frame(file,start+k,1);
      check(list.width==int(W) && list.height==int(H),"extent");
      auto& s=k?now:anchor;
      builder.build(list,{},s);
      p.mark(s);
      if(k) p.proof.compare(anchor,s,p.exact,name=="suffix");
      else p.anchorBytes=4*(s.tiles.size()+s.commands.size()+s.data.size())+
                          sizeof(Paint)*s.paints.size()+sizeof(SamplePosition)*s.positions.size()+4;
      resolve(s,pool,o);
      p.observe(o,k==0);
    }
    p.report(name,start,count);
  }
}
}
int main(int argc,char** argv) {
  try {
    controls();
    check(argc==3,"expected math|flat|fade|suffix and corresponding PDL");
    run(argv[1],argv[2]);
  } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
#endif
